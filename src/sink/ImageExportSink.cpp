#include "veyra/sink/ImageExportSink.h"
#include "veyra/gfx/D3D12DeviceContext.h"
#include "veyra/gfx/CommandSlotRing.h"
#include "veyra/Log.h"
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cstring>
#include <cwctype>
#include <filesystem>
#include <limits>
#include <DirectXPackedVector.h>
#include <cmath>
#include <format>
#include <utility>
namespace veyra::sink {
using Microsoft::WRL::ComPtr;
namespace {
unsigned imageBytesPerPixel(DXGI_FORMAT format) {
    switch (format) {
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R10G10B10A2_UNORM: return 4;
    case DXGI_FORMAT_R16G16B16A16_FLOAT: return 8;
    default: return 0;
    }
}
bool checkHdrScreenshot(HRESULT hr, const char* stage) {
    if (SUCCEEDED(hr)) return true;
    log::error("hdr-screenshot", std::format("stage={} hr=0x{:08X}", stage, unsigned(hr)));
    return false;
}
// Shared 10-bit ST.2084 PQ EOTF LUT in scRGB units (1.0 = 80 nits; multiply by 80 for nits)
// and BT.2020 -> BT.709 linear matrix.
const std::array<double, 1024>& pqCodeToScRgb() {
    static const auto table = [] {
        std::array<double, 1024> values{};
        for (size_t code = 0; code < values.size(); ++code) {
            const double p = std::pow(double(code) / 1023.0, 32.0 / 2523.0);
            values[code] = 125.0 * std::pow(std::max(p - 3424.0 / 4096.0, 0.0) /
                (2413.0 / 128.0 - 2392.0 / 128.0 * p), 16384.0 / 2610.0);
        }
        return values;
    }();
    return table;
}
constexpr double kBt2020ToBt709[3][3] = {
    { 1.660491, -0.587641, -0.072850},
    {-0.124550,  1.132900, -0.008349},
    {-0.018151, -0.100579,  1.118730}
};
bool isJpegFilePath(const std::wstring& path) {
    auto ext = std::filesystem::path(path).extension().wstring();
    for (auto& c : ext) c = std::towlower(c);
    return ext == L".jpg" || ext == L".jpeg";
}
// Exact CPU port of shaders/HdrToSdr.hlsli (ITU-R BT.2390 EETF + neutral-ray gamut compression).
double tonePq(double nits) {
    const double p = std::pow(std::clamp(nits / 10000.0, 0.0, 1.0), 2610.0 / 16384.0);
    return std::pow((3424.0 / 4096.0 + (2413.0 / 128.0) * p) / (1.0 + (2392.0 / 128.0) * p), 2523.0 / 32.0);
}
double toneNits(double code) {
    const double p = std::pow(std::clamp(code, 0.0, 1.0), 32.0 / 2523.0);
    return 10000.0 * std::pow(std::max(p - 3424.0 / 4096.0, 0.0) /
        std::max(2413.0 / 128.0 - (2392.0 / 128.0) * p, 1e-6), 16384.0 / 2610.0);
}
double linearToSrgbFast(double v) {
    if (v <= 0.0) return 0.0;
    if (v >= 1.0) return 1.0;
    if (v <= 0.0031308) return v * 12.92;
    constexpr size_t kBins = 8192;
    static const auto lut = [] {
        std::array<double, kBins + 1> t{};
        for (size_t i = 0; i <= kBins; ++i) {
            const double x = double(i) / double(kBins);
            t[i] = x <= 0.0031308 ? x * 12.92 : 1.055 * std::pow(x, 1.0 / 2.4) - 0.055;
        }
        return t;
    }();
    const double pos = v * double(kBins);
    const size_t idx = std::min(size_t(pos), kBins - 1);
    const double frac = pos - double(idx);
    return lut[idx] + (lut[idx + 1] - lut[idx]) * frac;
}
}
bool prepareImageReadback(ID3D12Device* device, ID3D12Resource* texture, ImageReadback& result) {
    const auto desc = texture->GetDesc();
    if (!imageBytesPerPixel(desc.Format)) return false;
    ImageReadback readback;
    readback.format = desc.Format;
    device->GetCopyableFootprints(&desc, 0, 1, 0, &readback.footprint, nullptr, nullptr, &readback.bytes);
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC buffer{};
    buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    buffer.Width = readback.bytes;
    buffer.Height = 1;
    buffer.DepthOrArraySize = 1;
    buffer.MipLevels = 1;
    buffer.SampleDesc.Count = 1;
    buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    const HRESULT created = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &buffer,
        D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&readback.buffer));
    if (FAILED(created)) {
        log::warn("image-save", std::format("image readback allocation {}x{} hr=0x{:08X}", desc.Width, desc.Height, unsigned(created)));
        return false;
    }
    result = std::move(readback);
    return true;
}
void recordImageReadback(ID3D12GraphicsCommandList* list, ID3D12Resource* texture, const ImageReadback& readback) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {texture, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE};
    list->ResourceBarrier(1, &barrier);
    D3D12_TEXTURE_COPY_LOCATION source{}, destination{};
    source.pResource = texture;
    source.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    destination.pResource = readback.buffer.Get();
    destination.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    destination.PlacedFootprint = readback.footprint;
    list->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
    std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
    list->ResourceBarrier(1, &barrier);
}
bool readImagePixels(const ImageReadback& readback, RgbaImage& image) {
    const auto& footprint = readback.footprint.Footprint;
    const auto rowBytes = size_t(footprint.Width) * imageBytesPerPixel(readback.format);
    if (!readback.buffer || !rowBytes) return false;
    image.width = footprint.Width;
    image.height = footprint.Height;
    image.pixels.resize(rowBytes * image.height);
    const D3D12_RANGE range{0, static_cast<SIZE_T>(readback.bytes)};
    void* mapped = nullptr;
    if (FAILED(readback.buffer->Map(0, &range, &mapped))) return false;
    const auto* data = static_cast<const uint8_t*>(mapped) + readback.footprint.Offset;
    for (UINT y = 0; y < image.height; ++y)
        std::memcpy(image.pixels.data() + size_t(y) * rowBytes, data + size_t(y) * footprint.RowPitch, rowBytes);
    const D3D12_RANGE empty{0, 0};
    readback.buffer->Unmap(0, &empty);
    return true;
}
static bool readPixels(gfx::D3D12DeviceContext& ctx, gfx::CommandSlotRing& ring, ID3D12Resource* texture, RgbaImage& image) {
    ImageReadback readback;
    if (!texture || !prepareImageReadback(ctx.device(), texture, readback)) return false;
    Status status = Status::Ok;
    const auto slot = ring.slotCount() - 1;
    auto* list = ring.acquire(slot, status);
    if (!list) return false;
    recordImageReadback(list, texture, readback);
    return ring.submitAndSignal(slot) && ring.waitIdle() && readImagePixels(readback, image);
}
bool readRgba8(gfx::D3D12DeviceContext& ctx, gfx::CommandSlotRing& ring, ID3D12Resource* texture, RgbaImage& image) {
    return texture && texture->GetDesc().Format == DXGI_FORMAT_R8G8B8A8_UNORM && readPixels(ctx, ring, texture, image);
}
bool saveHdrScreenshot(const std::wstring& path, gfx::D3D12DeviceContext& ctx, gfx::CommandSlotRing& ring, ID3D12Resource* texture) {
    if (!texture) return checkHdrScreenshot(E_POINTER, "source-texture");
    if (std::filesystem::exists(path)) return checkHdrScreenshot(HRESULT_FROM_WIN32(ERROR_FILE_EXISTS), "destination");
    const auto format = texture->GetDesc().Format;
    if (format != DXGI_FORMAT_R10G10B10A2_UNORM && format != DXGI_FORMAT_R16G16B16A16_FLOAT)
        return checkHdrScreenshot(E_INVALIDARG, "source-format");
    RgbaImage raw;
    if (!readPixels(ctx, ring, texture, raw)) return checkHdrScreenshot(E_FAIL, "gpu-readback");
    return saveHdrScreenshot(path, raw, format);
}
bool saveHdrScreenshot(const std::wstring& path, const RgbaImage& raw, DXGI_FORMAT format) {
    const auto check = checkHdrScreenshot;
    const bool pq = format == DXGI_FORMAT_R10G10B10A2_UNORM;
    if (!pq && format != DXGI_FORMAT_R16G16B16A16_FLOAT) return check(E_INVALIDARG, "source-format");
    const uint64_t bytes = uint64_t(raw.width) * raw.height * (pq ? 4 : 8);
    if (!raw.width || !raw.height || bytes != raw.pixels.size() || uint64_t(raw.width) * raw.height > UINT_MAX / 8)
        return check(E_INVALIDARG, "source-size");
    if (std::filesystem::exists(path)) return check(HRESULT_FROM_WIN32(ERROR_FILE_EXISTS), "destination");
    log::info("hdr-screenshot", std::format("source format={} extent={}x{}", unsigned(format), raw.width, raw.height));
    const size_t count=size_t(raw.width)*raw.height;
    // FP16 readback is already the half-float image WIC writes. PQ is the
    // conversion that needs a second buffer.
    std::vector<uint16_t> pixels;
    const BYTE* imageBytes=raw.pixels.data();
    if (!pq) {
        imageBytes=raw.pixels.data();
    } else {
        pixels.resize(count*4);
        imageBytes=reinterpret_cast<const BYTE*>(pixels.data());
        // RGB10 is already quantized. Evaluate the same PQ curve once per
        // possible code and keep the original double-precision color matrix.
        const auto& linearByCode = pqCodeToScRgb();
        const auto opaque = DirectX::PackedVector::XMConvertFloatToHalf(1.0f);
        for (size_t i = 0; i < count; ++i) {
            uint32_t packed;
            std::memcpy(&packed, raw.pixels.data() + i * 4, sizeof(packed));
            const double r = linearByCode[packed & 1023u];
            const double g = linearByCode[(packed >> 10) & 1023u];
            const double b = linearByCode[(packed >> 20) & 1023u];
            for (unsigned c = 0; c < 3; ++c) {
                pixels[i * 4 + c] = DirectX::PackedVector::XMConvertFloatToHalf(
                    float(kBt2020ToBt709[c][0] * r + kBt2020ToBt709[c][1] * g + kBt2020ToBt709[c][2] * b));
            }
            pixels[i * 4 + 3] = opaque;
        }
    }
    const auto partial=path+L".partial";HANDLE file=CreateFileW(partial.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);if(file==INVALID_HANDLE_VALUE)return check(HRESULT_FROM_WIN32(GetLastError()),"create-partial");CloseHandle(file);
    struct Guard{std::wstring path;bool active=true;~Guard(){if(active)DeleteFileW(path.c_str());}} guard{partial};
    ComPtr<IWICImagingFactory> factory;ComPtr<IWICStream> stream;ComPtr<IWICBitmapEncoder> encoder;ComPtr<IWICBitmapFrameEncode> frame;ComPtr<IPropertyBag2> options;
    if(!check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)),"wic-factory")||!check(factory->CreateStream(&stream),"wic-stream")||!check(stream->InitializeFromFilename(partial.c_str(),GENERIC_WRITE),"open-stream")||!check(factory->CreateEncoder(GUID_ContainerFormatWmp,nullptr,&encoder),"create-jxr")||!check(encoder->Initialize(stream.Get(),WICBitmapEncoderNoCache),"init-encoder")||!check(encoder->CreateNewFrame(&frame,&options),"create-frame"))return false;
    PROPBAG2 property{};property.pstrName=const_cast<wchar_t*>(L"Lossless");VARIANT lossless{};lossless.vt=VT_BOOL;lossless.boolVal=VARIANT_TRUE;
    if(!check(options->Write(1,&property,&lossless),"lossless-option")||!check(frame->Initialize(options.Get()),"init-frame")||!check(frame->SetSize(raw.width,raw.height),"frame-size"))return false;
    auto pixelFormat=GUID_WICPixelFormat64bppRGBAHalf;
    if(!check(frame->SetPixelFormat(&pixelFormat),"set-format"))return false;
    if(pixelFormat!=GUID_WICPixelFormat64bppRGBAHalf||count>UINT_MAX/8)return check(E_INVALIDARG,"negotiated-format-or-size");
    if(!check(frame->WritePixels(raw.height,raw.width*8,UINT(count*8),const_cast<BYTE*>(imageBytes)),"write-pixels")||!check(frame->Commit(),"frame-commit")||!check(encoder->Commit(),"encoder-commit"))return false;
    frame.Reset();encoder.Reset();stream.Reset();
    // Check file integrity and floating-point format. Pixel fidelity is tested
    // independently; representational differences must not discard a saved image.
    ComPtr<IWICBitmapDecoder> decoder;ComPtr<IWICBitmapFrameDecode> decoded;
    if(!check(factory->CreateDecoderFromFilename(partial.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnLoad,&decoder),"reopen")||!check(decoder->GetFrame(0,&decoded),"decode-frame"))return false;
    WICPixelFormatGUID decodedFormat;UINT width=0,height=0;
    if(!check(decoded->GetPixelFormat(&decodedFormat),"decoded-format")||!check(decoded->GetSize(&width,&height),"decoded-size"))return false;
    if(decodedFormat!=pixelFormat||width!=raw.width||height!=raw.height)return check(E_FAIL,"decoded-contract");
    std::vector<uint16_t> verify(count*4);
    if(!check(decoded->CopyPixels(nullptr,width*8,UINT(count*8),reinterpret_cast<BYTE*>(verify.data())),"decode-pixels"))return false;
    decoded.Reset();decoder.Reset();
    if(!MoveFileExW(partial.c_str(),path.c_str(),MOVEFILE_WRITE_THROUGH))return check(HRESULT_FROM_WIN32(GetLastError()),"publish-file");guard.active=false;
    log::info("hdr-screenshot","saved scRGB FP16 JPEG XR with lossless encoding and decode integrity check; 1=80 nits, includes software processing only");return true;
}
bool toneMapHdrToSdr(const RgbaImage& raw, DXGI_FORMAT format, RgbaImage& sdrOut,
                     float sourcePeakNits, float targetPeakNits) {
    const bool pq = format == DXGI_FORMAT_R10G10B10A2_UNORM;
    if (!pq && format != DXGI_FORMAT_R16G16B16A16_FLOAT) return false;
    const uint64_t pixelCount = uint64_t(raw.width) * raw.height;
    const uint64_t expectedBytes = pixelCount * (pq ? 4 : 8);
    if (!raw.width || !raw.height || pixelCount > SIZE_MAX / 4 || expectedBytes != raw.pixels.size()) return false;

    const double targetPeak = (std::isfinite(targetPeakNits) && targetPeakNits > 0.0f) ? double(targetPeakNits) : 203.0;
    const double sourcePeak = (std::isfinite(sourcePeakNits) && sourcePeakNits > 0.0f)
        ? std::clamp(double(sourcePeakNits), targetPeak, 10000.0)
        : 1000.0;

    constexpr double kTonePqZero = 7.309558896e-7;
    const bool compress = sourcePeak > targetPeak;
    const double span = compress ? (tonePq(sourcePeak) - kTonePqZero) : 1.0;
    const double top = compress ? ((tonePq(targetPeak) - kTonePqZero) / span) : 1.0;
    const double knee = 1.5 * top - 0.5;
    const double invOneMinusKnee = compress && (1.0 - knee) > 1e-9 ? (1.0 / (1.0 - knee)) : 0.0;

    // Zero-mean 4x4 Bayer ordered dither in [-0.46875, +0.46875] LSB: prevents
    // dark-gradient banding while preserving every exact 8-bit integer level.
    static constexpr double kBayer4x4[4][4] = {
        { ( 0.5 / 16.0) - 0.5, ( 8.5 / 16.0) - 0.5, ( 2.5 / 16.0) - 0.5, (10.5 / 16.0) - 0.5 },
        { (12.5 / 16.0) - 0.5, ( 4.5 / 16.0) - 0.5, (14.5 / 16.0) - 0.5, ( 6.5 / 16.0) - 0.5 },
        { ( 3.5 / 16.0) - 0.5, (11.5 / 16.0) - 0.5, ( 1.5 / 16.0) - 0.5, ( 9.5 / 16.0) - 0.5 },
        { (15.5 / 16.0) - 0.5, ( 7.5 / 16.0) - 0.5, (13.5 / 16.0) - 0.5, ( 5.5 / 16.0) - 0.5 },
    };

    const auto& linearByCode = pqCodeToScRgb();
    sdrOut.width = raw.width;
    sdrOut.height = raw.height;
    sdrOut.pixels.resize(size_t(pixelCount) * 4);

    for (uint32_t row = 0; row < raw.height; ++row) {
        const size_t rowOffset = size_t(row) * raw.width;
        const auto& bayerRow = kBayer4x4[row & 3u];
        for (uint32_t col = 0; col < raw.width; ++col) {
            const size_t i = rowOffset + col;
            double rNits = 0.0, gNits = 0.0, bNits = 0.0;
            if (pq) {
                uint32_t packed = 0;
                std::memcpy(&packed, raw.pixels.data() + i * 4, sizeof(packed));
                const double r2020 = linearByCode[packed & 1023u] * 80.0;
                const double g2020 = linearByCode[(packed >> 10) & 1023u] * 80.0;
                const double b2020 = linearByCode[(packed >> 20) & 1023u] * 80.0;
                rNits = kBt2020ToBt709[0][0] * r2020 + kBt2020ToBt709[0][1] * g2020 + kBt2020ToBt709[0][2] * b2020;
                gNits = kBt2020ToBt709[1][0] * r2020 + kBt2020ToBt709[1][1] * g2020 + kBt2020ToBt709[1][2] * b2020;
                bNits = kBt2020ToBt709[2][0] * r2020 + kBt2020ToBt709[2][1] * g2020 + kBt2020ToBt709[2][2] * b2020;
            } else {
                uint16_t h[4]{};
                std::memcpy(h, raw.pixels.data() + i * 8, sizeof(h));
                const float rf = DirectX::PackedVector::XMConvertHalfToFloat(h[0]);
                const float gf = DirectX::PackedVector::XMConvertHalfToFloat(h[1]);
                const float bf = DirectX::PackedVector::XMConvertHalfToFloat(h[2]);
                rNits = std::isfinite(rf) ? double(rf) * 80.0 : 0.0;
                gNits = std::isfinite(gf) ? double(gf) * 80.0 : 0.0;
                bNits = std::isfinite(bf) ? double(bf) * 80.0 : 0.0;
            }

            const double y = 0.212639 * rNits + 0.715169 * gNits + 0.072192 * bNits;
            double rOut = 0.0, gOut = 0.0, bOut = 0.0;
            if (y > 0.0) {
                double mapped = 0.0;
                if (!compress) {
                    mapped = std::min(y / targetPeak, 1.0);
                } else {
                    double x = std::clamp((tonePq(y) - kTonePqZero) / span, 0.0, 1.0);
                    if (x >= knee) {
                        const double t = (x - knee) * invOneMinusKnee;
                        const double t2 = t * t, t3 = t2 * t;
                        x = (2.0 * t3 - 3.0 * t2 + 1.0) * knee + (t3 - 2.0 * t2 + t) * (1.0 - knee) + (-2.0 * t3 + 3.0 * t2) * top;
                    }
                    mapped = std::clamp(toneNits(x * span + kTonePqZero) / targetPeak, 0.0, 1.0);
                }
                if (mapped >= 1.0) {
                    rOut = gOut = bOut = 1.0;
                } else if (mapped > 0.0) {
                    const double gain = mapped / y;
                    double cr = rNits * gain - mapped;
                    double cg = gNits * gain - mapped;
                    double cb = bNits * gain - mapped;
                    const double posDenom = std::max(1.0 - mapped, 1e-7);
                    const double negDenom = std::max(mapped, 1e-7);
                    const double orr = cr >= 0.0 ? cr / posDenom : -cr / negDenom;
                    const double og = cg >= 0.0 ? cg / posDenom : -cg / negDenom;
                    const double ob = cb >= 0.0 ? cb / posDenom : -cb / negDenom;
                    const double extent = std::max({orr, og, ob});
                    if (extent > 0.9) {
                        const double compressed = 0.9 + 0.1 * (1.0 - std::exp(-(extent - 0.9) / 0.1));
                        const double chromaScale = compressed / extent;
                        cr *= chromaScale;
                        cg *= chromaScale;
                        cb *= chromaScale;
                    }
                    rOut = std::clamp(mapped + cr, 0.0, 1.0);
                    gOut = std::clamp(mapped + cg, 0.0, 1.0);
                    bOut = std::clamp(mapped + cb, 0.0, 1.0);
                }
            }

            const double dither = bayerRow[col & 3u];
            auto encode8 = [dither](double linear) -> uint8_t {
                const long q = std::lround(linearToSrgbFast(linear) * 255.0 + dither);
                return static_cast<uint8_t>(std::clamp(q, 0L, 255L));
            };
            uint8_t* dst = sdrOut.pixels.data() + i * 4;
            dst[0] = encode8(rOut);
            dst[1] = encode8(gOut);
            dst[2] = encode8(bOut);
            dst[3] = 255;
        }
    }
    return true;
}
HdrScreenshotResult saveHdrFrame(const std::wstring& requestedPath, const RgbaImage& raw, DXGI_FORMAT format,
                                 HdrScreenshotMode mode, float sourcePeakNits) {
    const auto jxrPath = std::filesystem::path(requestedPath).replace_extension(L".jxr").wstring();
    if (mode == HdrScreenshotMode::HdrOnly) {
        const bool ok = saveHdrScreenshot(jxrPath, raw, format);
        return {jxrPath, {}, ok, false};
    }
    if (mode == HdrScreenshotMode::Both &&
        (std::filesystem::exists(requestedPath) || std::filesystem::exists(jxrPath))) {
        checkHdrScreenshot(HRESULT_FROM_WIN32(ERROR_FILE_EXISTS), "destination-dual");
        return {requestedPath, jxrPath, false, false};
    }
    RgbaImage sdr;
    if (!toneMapHdrToSdr(raw, format, sdr, sourcePeakNits)) {
        log::error("hdr-screenshot", std::format("BT.2390 HDR->SDR tone-map failed format={} extent={}x{}",
            unsigned(format), raw.width, raw.height));
        return {requestedPath, {}, false, false};
    }
    const bool sdrOk = saveImage(requestedPath, sdr, isJpegFilePath(requestedPath), ImageAlpha::Opaque);
    if (!sdrOk) return {requestedPath, {}, false, false};
    if (mode == HdrScreenshotMode::AutoSdr) {
        log::info("hdr-screenshot", std::format("saved BT.2390 tone-mapped SDR screenshot extent={}x{} peakNits={:.1f}",
            raw.width, raw.height, sourcePeakNits));
        return {requestedPath, {}, true, true};
    }
    const bool hdrOk = saveHdrScreenshot(jxrPath, raw, format);
    if (!hdrOk) {
        // Keep dual-save atomic: do not leave an unannounced SDR file behind if HDR write failed.
        DeleteFileW(requestedPath.c_str());
        return {requestedPath, jxrPath, false, false};
    }
    log::info("hdr-screenshot", std::format("saved dual SDR+HDR screenshots extent={}x{} peakNits={:.1f}",
        raw.width, raw.height, sourcePeakNits));
    return {requestedPath, jxrPath, true, true};
}
HdrScreenshotResult saveHdrFrame(const std::wstring& requestedPath, gfx::D3D12DeviceContext& ctx,
                                 gfx::CommandSlotRing& ring, ID3D12Resource* texture,
                                 HdrScreenshotMode mode, float sourcePeakNits) {
    const auto jxrPath = std::filesystem::path(requestedPath).replace_extension(L".jxr").wstring();
    if (!texture) {
        checkHdrScreenshot(E_POINTER, "source-texture");
        return {mode == HdrScreenshotMode::HdrOnly ? jxrPath : requestedPath, {}, false, false};
    }
    const auto format = texture->GetDesc().Format;
    if (format != DXGI_FORMAT_R10G10B10A2_UNORM && format != DXGI_FORMAT_R16G16B16A16_FLOAT) {
        checkHdrScreenshot(E_INVALIDARG, "source-format");
        return {mode == HdrScreenshotMode::HdrOnly ? jxrPath : requestedPath, {}, false, false};
    }
    RgbaImage raw;
    if (!readPixels(ctx, ring, texture, raw)) {
        checkHdrScreenshot(E_FAIL, "gpu-readback");
        return {mode == HdrScreenshotMode::HdrOnly ? jxrPath : requestedPath, {}, false, false};
    }
    return saveHdrFrame(requestedPath, raw, format, mode, sourcePeakNits);
}
bool loadImage(const std::wstring& path,RgbaImage& img) {
    ComPtr<IWICImagingFactory> fac;ComPtr<IWICBitmapDecoder> dec;ComPtr<IWICBitmapFrameDecode> frame;ComPtr<IWICFormatConverter> conv;
    if(FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&fac)))||
       FAILED(fac->CreateDecoderFromFilename(path.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnLoad,&dec))||
       FAILED(dec->GetFrame(0,&frame))||FAILED(fac->CreateFormatConverter(&conv))||
       FAILED(conv->Initialize(frame.Get(),GUID_WICPixelFormat32bppRGBA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom))||
       FAILED(conv->GetSize(&img.width,&img.height))||img.width==0||img.height==0) return false;
    // WIC CopyPixels has a UINT byte-count contract. Do not substitute an
    // arbitrary 4K/8K edge limit for checked byte arithmetic.
    if(uint64_t(img.width)*img.height>std::numeric_limits<UINT>::max()/4){
        log::error("image","decoded RGBA exceeds WIC CopyPixels buffer capacity");return false;
    }
    ComPtr<IWICMetadataQueryReader> metadata;
    UINT orientation=1;
    if(SUCCEEDED(frame->GetMetadataQueryReader(&metadata))){PROPVARIANT value{};
        if(SUCCEEDED(metadata->GetMetadataByName(L"/app1/ifd/{ushort=274}",&value))&&value.vt==VT_UI2)orientation=value.uiVal;
        PropVariantClear(&value);
    }
    const WICBitmapTransformOptions transforms[9]={WICBitmapTransformRotate0,WICBitmapTransformRotate0,WICBitmapTransformFlipHorizontal,WICBitmapTransformRotate180,WICBitmapTransformFlipVertical,
        static_cast<WICBitmapTransformOptions>(WICBitmapTransformRotate90|WICBitmapTransformFlipHorizontal),WICBitmapTransformRotate90,
        static_cast<WICBitmapTransformOptions>(WICBitmapTransformRotate270|WICBitmapTransformFlipHorizontal),WICBitmapTransformRotate270};
    ComPtr<IWICBitmapFlipRotator> oriented;
    if(FAILED(fac->CreateBitmapFlipRotator(&oriented))||FAILED(oriented->Initialize(conv.Get(),transforms[orientation<=8?orientation:1]))||FAILED(oriented->GetSize(&img.width,&img.height)))return false;
    img.pixels.resize(size_t(img.width)*img.height*4);
    return SUCCEEDED(oriented->CopyPixels(nullptr,img.width*4,static_cast<UINT>(img.pixels.size()),img.pixels.data()));
}
bool saveImage(const std::wstring& path,const RgbaImage& img,bool jpeg,ImageAlpha alpha) {
    const uint64_t pixelCount=uint64_t(img.width)*img.height;
    if(!img.width||!img.height||pixelCount>SIZE_MAX/4||img.pixels.size()!=pixelCount*4||std::filesystem::exists(path))return false;
    const auto temp=path+L".partial";
    // Own the partial file exclusively; clean it on failure/exception after
    // WIC releases its handles. Never remove an existing caller's partial.
    HANDLE file=CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE)return false;
    CloseHandle(file);
    struct Partial {const std::wstring& path;bool active=true;~Partial(){if(active)DeleteFileW(path.c_str());}} partial{temp};
    ComPtr<IWICImagingFactory> fac;ComPtr<IWICStream> stream;ComPtr<IWICBitmapEncoder> enc;ComPtr<IWICBitmapFrameEncode> frame;ComPtr<IPropertyBag2> opts;
    if(FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&fac)))||
       FAILED(fac->CreateStream(&stream))||FAILED(stream->InitializeFromFilename(temp.c_str(),GENERIC_WRITE))||
       FAILED(fac->CreateEncoder(jpeg?GUID_ContainerFormatJpeg:GUID_ContainerFormatPng,nullptr,&enc))||
       FAILED(enc->Initialize(stream.Get(),WICBitmapEncoderNoCache))||FAILED(enc->CreateNewFrame(&frame,&opts))||
       FAILED(frame->Initialize(opts.Get()))||FAILED(frame->SetSize(img.width,img.height)))return false;
    const bool bgrOnly=jpeg||alpha==ImageAlpha::Opaque;
    auto format=bgrOnly?GUID_WICPixelFormat24bppBGR:GUID_WICPixelFormat32bppBGRA;
    if(FAILED(frame->SetPixelFormat(&format)))return false;
    if(format!=(bgrOnly?GUID_WICPixelFormat24bppBGR:GUID_WICPixelFormat32bppBGRA)){
        log::error("image","encoder negotiated an unsupported pixel format");return false;
    }
    const UINT channels=bgrOnly?3:4;
    if(!img.width||!img.height||img.width>UINT_MAX/channels)return false;
    const UINT stride=img.width*channels;
    const UINT bandHeight=std::min(img.height,std::max(1u,(8u*1024*1024)/stride));
    std::vector<uint8_t> bgr(size_t(stride)*bandHeight);
    for(UINT row=0;row<img.height;){
        const UINT rows=std::min(bandHeight,img.height-row);
        const auto* pixels=img.pixels.data()+size_t(row)*img.width*4;
        for(size_t i=0;i<size_t(rows)*img.width;++i){bgr[i*channels]=pixels[i*4+2];bgr[i*channels+1]=pixels[i*4+1];bgr[i*channels+2]=pixels[i*4];if(!bgrOnly)bgr[i*4+3]=pixels[i*4+3];}
        if(FAILED(frame->WritePixels(rows,stride,stride*rows,bgr.data())))return false;
        static LONG saveFaultInjected=0;
        if(GetEnvironmentVariableW(L"VEYRA_TEST_LARGE_IMAGE_SAVE_THROW",nullptr,0)&&InterlockedCompareExchange(&saveFaultInjected,1,0)==0)throw std::bad_alloc();
        row+=rows;
    }
    if(FAILED(frame->Commit())||FAILED(enc->Commit()))return false;
    frame.Reset();enc.Reset();stream.Reset();RgbaImage check;
    if(!loadImage(temp,check)||check.width!=img.width||check.height!=img.height)return false;
    const bool moved=MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_WRITE_THROUGH)!=FALSE;
    if(moved)partial.active=false;
    return moved;
}
}
