#include "OrtDmlShared.h"

#include "veyra/Log.h"
#include "veyra/RuntimePaths.h"

#include <wincodec.h>
#include <objbase.h>
#include <DirectXPackedVector.h>

#include <array>
#include <cmath>
#include <format>
#include <limits>
#include <mutex>

namespace veyra::beauty::detail {
using Microsoft::WRL::ComPtr;

namespace {
float srgbU8ToLinear(uint8_t c) {
    const float s = float(c) / 255.0f;
    return s <= 0.04045f ? s / 12.92f : std::pow((s + 0.055f) / 1.055f, 2.4f);
}
} // namespace

std::filesystem::path executableDirectory() {
    wchar_t exe[32768]{};
    const DWORD length = GetModuleFileNameW(nullptr, exe, DWORD(std::size(exe)));
    return length && length < std::size(exe) ? std::filesystem::path(exe).parent_path() : std::filesystem::current_path();
}

std::vector<std::filesystem::path> candidateModelDirectories() {
    const auto exeDir = executableDirectory();
    const auto root = runtime::applicationRoot();
    return {root / "runtime" / "models", root / "runtime_local" / "models", exeDir / "models"};
}

ComPtr<ID3D12Resource> makeD3D12Buffer(
    ID3D12Device* device, UINT64 bytes, D3D12_HEAP_TYPE heap,
    D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES state) {
    D3D12_HEAP_PROPERTIES hp{};
    hp.Type = heap;
    D3D12_RESOURCE_DESC d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    d.Width = bytes; d.Height = 1; d.DepthOrArraySize = 1; d.MipLevels = 1;
    d.SampleDesc.Count = 1; d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR; d.Flags = flags;
    ComPtr<ID3D12Resource> r;
    if (FAILED(device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, state, nullptr, IID_PPV_ARGS(&r))))
        return nullptr;
    return r;
}

bool loadRgbaImageWic(const std::filesystem::path& path, uint32_t& outW, uint32_t& outH,
                      std::vector<uint8_t>& outRgba) {
    outW = outH = 0;
    outRgba.clear();
    const HRESULT comInit = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool needUninit = (comInit == S_OK || comInit == S_FALSE);
    struct ComGuard {
        bool uninit = false;
        ~ComGuard() { if (uninit) CoUninitialize(); }
    } guard{needUninit};

    ComPtr<IWICImagingFactory> fac;
    ComPtr<IWICBitmapDecoder> dec;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> conv;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&fac))) ||
        FAILED(fac->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &dec)) ||
        FAILED(dec->GetFrame(0, &frame)) ||
        FAILED(fac->CreateFormatConverter(&conv)) ||
        FAILED(conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) ||
        FAILED(conv->GetSize(&outW, &outH)) || outW == 0 || outH == 0) {
        return false;
    }

    ComPtr<IWICMetadataQueryReader> metadata;
    UINT orientation = 1;
    if (SUCCEEDED(frame->GetMetadataQueryReader(&metadata))) {
        PROPVARIANT value{};
        if (SUCCEEDED(metadata->GetMetadataByName(L"/app1/ifd/{ushort=274}", &value)) && value.vt == VT_UI2)
            orientation = value.uiVal;
        PropVariantClear(&value);
    }
    const WICBitmapTransformOptions transforms[9] = {
        WICBitmapTransformRotate0, WICBitmapTransformRotate0, WICBitmapTransformFlipHorizontal,
        WICBitmapTransformRotate180, WICBitmapTransformFlipVertical,
        static_cast<WICBitmapTransformOptions>(WICBitmapTransformRotate90 | WICBitmapTransformFlipHorizontal),
        WICBitmapTransformRotate90,
        static_cast<WICBitmapTransformOptions>(WICBitmapTransformRotate270 | WICBitmapTransformFlipHorizontal),
        WICBitmapTransformRotate270};
    ComPtr<IWICBitmapFlipRotator> oriented;
    if (FAILED(fac->CreateBitmapFlipRotator(&oriented)) ||
        FAILED(oriented->Initialize(conv.Get(), transforms[orientation <= 8 ? orientation : 1])) ||
        FAILED(oriented->GetSize(&outW, &outH))) {
        return false;
    }
    if (uint64_t(outW) * outH > (std::numeric_limits<UINT>::max() / 4)) return false;
    outRgba.resize(size_t(outW) * outH * 4);
    return SUCCEEDED(oriented->CopyPixels(nullptr, outW * 4, UINT(outRgba.size()), outRgba.data()));
}

void l2Normalize(std::vector<float>& v) {
    double sumSq = 0.0;
    for (float x : v) sumSq += double(x) * double(x);
    if (sumSq <= 1e-12) return;
    const float inv = float(1.0 / std::sqrt(sumSq));
    for (float& x : v) x *= inv;
}

ComPtr<ID3D12Resource> uploadPaddedLinearTexture(
    ID3D12Device* device, ID3D12GraphicsCommandList* list,
    const std::vector<uint8_t>& rgba, uint32_t imgW, uint32_t imgH,
    uint32_t padX, uint32_t padY, ComPtr<ID3D12Resource>& uploadBuf) {
    const uint32_t texW = imgW + padX * 2u;
    const uint32_t texH = imgH + padY * 2u;
    auto tex = pipeline::makeTexture(device, texW, texH, DXGI_FORMAT_R16G16B16A16_FLOAT, false);
    if (!tex) return nullptr;

    const auto desc = tex->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT64 totalBytes = 0;
    device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &totalBytes);
    uploadBuf = pipeline::makeUploadBuffer(device, totalBytes);
    if (!uploadBuf) return nullptr;

    static const std::array<uint16_t, 256> halfLut = [] {
        std::array<uint16_t, 256> lut{};
        for (size_t i = 0; i < 256; ++i)
            lut[i] = DirectX::PackedVector::XMConvertFloatToHalf(srgbU8ToLinear(uint8_t(i)));
        return lut;
    }();
    const uint16_t halfZero = DirectX::PackedVector::XMConvertFloatToHalf(0.02f);
    const uint16_t halfOne = DirectX::PackedVector::XMConvertFloatToHalf(1.0f);

    void* mapped = nullptr;
    if (FAILED(uploadBuf->Map(0, nullptr, &mapped)) || !mapped) return nullptr;
    auto* base = static_cast<uint8_t*>(mapped) + footprint.Offset;
    for (uint32_t y = 0; y < texH; ++y) {
        auto* row = reinterpret_cast<uint16_t*>(base + size_t(y) * footprint.Footprint.RowPitch);
        const bool inY = y >= padY && y < padY + imgH;
        const uint32_t sy = inY ? (y - padY) : 0;
        for (uint32_t x = 0; x < texW; ++x) {
            if (inY && x >= padX && x < padX + imgW) {
                const size_t idx = (size_t(sy) * imgW + (x - padX)) * 4;
                row[x * 4 + 0] = halfLut[rgba[idx + 0]];
                row[x * 4 + 1] = halfLut[rgba[idx + 1]];
                row[x * 4 + 2] = halfLut[rgba[idx + 2]];
                row[x * 4 + 3] = halfOne;
            } else {
                row[x * 4 + 0] = halfZero;
                row[x * 4 + 1] = halfZero;
                row[x * 4 + 2] = halfZero;
                row[x * 4 + 3] = halfOne;
            }
        }
    }
    uploadBuf->Unmap(0, nullptr);

    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition = {tex.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST};
    list->ResourceBarrier(1, &b);

    D3D12_TEXTURE_COPY_LOCATION dst{}, src{};
    dst.pResource = tex.Get();
    dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    src.pResource = uploadBuf.Get();
    src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src.PlacedFootprint = footprint;
    list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);

    b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    list->ResourceBarrier(1, &b);
    return tex;
}

#ifdef VEYRA_HAS_FACE_ID_DML
const OrtDmlRuntime& sharedOrtRuntime() {
    static OrtDmlRuntime r;
    static std::once_flag once;
    std::call_once(once, [] {
        std::vector<std::filesystem::path> dirs;
        wchar_t envBuf[1024]{};
        if (GetEnvironmentVariableW(L"VEYRA_ORT_RUNTIME_DIR", envBuf, DWORD(std::size(envBuf))) > 0)
            dirs.emplace_back(envBuf);
        const auto root = runtime::applicationRoot();
        const auto exeDir = executableDirectory();
        dirs.push_back(root / "runtime" / "faceid");
        dirs.push_back(root / "runtime" / "rife");
        dirs.push_back(root / "runtime");
        dirs.push_back(exeDir / "runtime" / "faceid");
        dirs.push_back(exeDir / "runtime");
        dirs.push_back(exeDir);

        std::filesystem::path chosen;
        std::error_code ec;
        for (const auto& d : dirs) {
            if (std::filesystem::is_regular_file(d / L"DirectML.dll", ec) &&
                std::filesystem::is_regular_file(d / L"onnxruntime.dll", ec)) {
                chosen = d;
                break;
            }
        }
        if (chosen.empty()) {
            r.error = "DirectML.dll / onnxruntime.dll not found in runtime/faceid, runtime/rife, or executable directory";
            return;
        }
        HMODULE dmlMod = LoadLibraryExW((chosen / L"DirectML.dll").c_str(), nullptr,
                                        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        HMODULE ortMod = dmlMod ? LoadLibraryExW((chosen / L"onnxruntime.dll").c_str(), nullptr,
                                                 LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32)
                                : nullptr;
        if (!dmlMod || !ortMod) {
            r.error = std::format("failed loading DirectML/onnxruntime from {} (Win32 {})", chosen.string(), GetLastError());
            return;
        }
        r.createDevice = reinterpret_cast<decltype(&DMLCreateDevice)>(GetProcAddress(dmlMod, "DMLCreateDevice"));
        auto base = reinterpret_cast<const OrtApiBase*(ORT_API_CALL*)()>(GetProcAddress(ortMod, "OrtGetApiBase"));
        r.api = base ? base()->GetApi(ORT_API_VERSION) : nullptr;
        if (!r.createDevice || !r.api) {
            r.error = "DMLCreateDevice / OrtGetApiBase missing or ORT version mismatch";
            r.api = nullptr;
            return;
        }
        if (auto* st = r.api->GetExecutionProviderApi("DML", ORT_API_VERSION, reinterpret_cast<const void**>(&r.dml))) {
            r.error = r.api->GetErrorMessage(st);
            r.api->ReleaseStatus(st);
            r.api = nullptr;
            return;
        }
        if (auto* st = r.api->CreateEnv(ORT_LOGGING_LEVEL_WARNING, "veyra-faceid", &r.env)) {
            r.error = r.api->GetErrorMessage(st);
            r.api->ReleaseStatus(st);
            r.api = nullptr;
            return;
        }
        log::info("face-id", std::format("ORT DirectML runtime loaded from {} ({})", chosen.string(), base()->GetVersionString()));
    });
    return r;
}

bool checkOrt(const OrtDmlRuntime* rt, const char* domain, OrtStatus* st, const char* what) {
    if (!st) return true;
    log::error(domain, std::format("{} failed: {}", what, rt->api->GetErrorMessage(st)));
    rt->api->ReleaseStatus(st);
    return false;
}

bool allocDmlTensor(const OrtDmlRuntime* rt, ID3D12Device* device, OrtMemoryInfo* memory,
                    DmlTensor& t, const int64_t* shape, size_t dims) {
    size_t elems = 1;
    for (size_t i = 0; i < dims; ++i) elems *= size_t(shape[i]);
    t.bytes = elems * sizeof(float);
    t.buffer = makeD3D12Buffer(device, t.bytes, D3D12_HEAP_TYPE_DEFAULT,
                               D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                               D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    if (!t.buffer) return false;
    if (!checkOrt(rt, "face-dml", rt->dml->CreateGPUAllocationFromD3DResource(t.buffer.Get(), &t.allocation),
                  "CreateGPUAllocationFromD3DResource"))
        return false;
    return checkOrt(rt, "face-dml",
                    rt->api->CreateTensorWithDataAsOrtValue(memory, t.allocation, t.bytes, shape, dims,
                                                           ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &t.value),
                    "CreateTensorWithDataAsOrtValue");
}

void freeDmlTensor(const OrtDmlRuntime* rt, DmlTensor& t) {
    if (rt && rt->api && t.value) rt->api->ReleaseValue(t.value);
    if (rt && rt->dml && t.allocation) rt->dml->FreeGPUAllocation(t.allocation);
    t = {};
}
#endif

} // namespace veyra::beauty::detail
