#include "veyra/gfx/FsrFgPresenter.h"

#include "veyra/Log.h"
#include "veyra/RuntimePaths.h"
#include "veyra/gfx/D3D12DeviceContext.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>
#include <mutex>
#include <string>
#include <vector>

#ifdef VEYRA_HAS_FSR
#include "FidelityFxModule.h"
#include <ffx_api_loader.h>
#include <ffx_framegeneration.h>
#include <dx12/ffx_api_framegeneration_dx12.h>
#endif

namespace veyra::gfx {

#ifdef VEYRA_HAS_FSR
namespace {

// Opt-in Windows 10 experimental FSR 4 ML unlock (#210): AMD's frame-generation
// DLL checks RtlGetVersion via GetProcAddress for a Windows 11 build (>= 22000).
// Patch only that provider DLL's GetProcAddress IAT slot when explicitly opted
// in on Windows 10 (never on Windows 11; disabled by VEYRA_NO_WIN11_SHIM=1).
using RtlGetVersionFn = LONG(WINAPI*)(PRTL_OSVERSIONINFOW);
std::atomic<RtlGetVersionFn> g_realRtlGetVersion{nullptr};

LONG WINAPI shimRtlGetVersion(PRTL_OSVERSIONINFOW info) {
    const auto realFn = g_realRtlGetVersion.load(std::memory_order_acquire);
    const LONG status = realFn ? realFn(info) : -1;
    if (status == 0 && info && info->dwMajorVersion == 10 && info->dwBuildNumber < 22000) {
        info->dwBuildNumber = 22631; // Windows 11 23H2, scoped to AMD's FSR FG provider only
    }
    return status;
}

FARPROC WINAPI shimGetProcAddress(HMODULE module, LPCSTR name) {
    FARPROC proc = ::GetProcAddress(module, name);
    if (proc && name && !IS_INTRESOURCE(name) && _stricmp(name, "RtlGetVersion") == 0 &&
        module == GetModuleHandleW(L"ntdll.dll")) {
        g_realRtlGetVersion.store(reinterpret_cast<RtlGetVersionFn>(proc), std::memory_order_release);
        return reinterpret_cast<FARPROC>(&shimRtlGetVersion);
    }
    return proc;
}

bool realBuildIsBeforeWin11() {
    const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (!ntdll) return false;
    const auto fn = reinterpret_cast<RtlGetVersionFn>(::GetProcAddress(ntdll, "RtlGetVersion"));
    RTL_OSVERSIONINFOW info{};
    info.dwOSVersionInfoSize = sizeof(info);
    return fn && fn(&info) == 0 && info.dwMajorVersion == 10 && info.dwBuildNumber < 22000;
}

bool patchGetProcAddressImport(HMODULE module) {
    if (!module) return false;
    auto* const base = reinterpret_cast<BYTE*>(module);
    const auto* const dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    if (dos->e_lfanew < static_cast<LONG>(sizeof(IMAGE_DOS_HEADER)) || dos->e_lfanew > 0x100000) return false;

    const auto* const nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;
    if (nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR_MAGIC) return false;
    const DWORD imageSize = nt->OptionalHeader.SizeOfImage;
    if (imageSize < static_cast<DWORD>(dos->e_lfanew) + sizeof(IMAGE_NT_HEADERS)) return false;
    if (nt->OptionalHeader.NumberOfRvaAndSizes <= IMAGE_DIRECTORY_ENTRY_IMPORT) return false;

    const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (dir.VirtualAddress == 0 || dir.Size < sizeof(IMAGE_IMPORT_DESCRIPTOR)) return false;
    if (dir.VirtualAddress > imageSize || dir.Size > imageSize - dir.VirtualAddress) return false;

    const auto inImage = [imageSize](DWORD rva, size_t bytes) -> bool {
        return rva != 0 && rva <= imageSize && bytes <= static_cast<size_t>(imageSize - rva);
    };

    bool patched = false;
    const size_t maxDescriptors = dir.Size / sizeof(IMAGE_IMPORT_DESCRIPTOR);
    const auto* const descriptors = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress);
    for (size_t i = 0; i < maxDescriptors; ++i) {
        const auto& desc = descriptors[i];
        if (desc.Name == 0 && desc.FirstThunk == 0 && desc.OriginalFirstThunk == 0) break;
        if (!inImage(desc.Name, 1) || !inImage(desc.FirstThunk, sizeof(IMAGE_THUNK_DATA))) continue;

        const char* const dllName = reinterpret_cast<const char*>(base + desc.Name);
        if (std::memchr(dllName, '\0', static_cast<size_t>(imageSize - desc.Name)) == nullptr) continue;
        if (_stricmp(dllName, "KERNEL32.dll") != 0 &&
            _stricmp(dllName, "api-ms-win-core-libraryloader-l1-2-0.dll") != 0) {
            continue;
        }

        const DWORD namesRva = desc.OriginalFirstThunk ? desc.OriginalFirstThunk : desc.FirstThunk;
        if (!inImage(namesRva, sizeof(IMAGE_THUNK_DATA))) continue;

        for (size_t slotIndex = 0;; ++slotIndex) {
            const size_t offsetBytes = slotIndex * sizeof(IMAGE_THUNK_DATA);
            if (!inImage(namesRva, offsetBytes + sizeof(IMAGE_THUNK_DATA)) ||
                !inImage(desc.FirstThunk, offsetBytes + sizeof(IMAGE_THUNK_DATA))) {
                break;
            }
            const auto* const nameThunk = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + namesRva + offsetBytes);
            auto* const iatSlot = reinterpret_cast<IMAGE_THUNK_DATA*>(base + desc.FirstThunk + offsetBytes);
            if (nameThunk->u1.AddressOfData == 0) break;
            if (IMAGE_SNAP_BY_ORDINAL(nameThunk->u1.Ordinal)) continue;
            if (nameThunk->u1.AddressOfData > imageSize) continue;

            const DWORD hintRva = static_cast<DWORD>(nameThunk->u1.AddressOfData);
            static constexpr char kGetProcAddressName[] = "GetProcAddress";
            if (!inImage(hintRva, sizeof(WORD) + sizeof(kGetProcAddressName))) continue;
            const auto* const byName = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + hintRva);
            if (std::memcmp(byName->Name, kGetProcAddressName, sizeof(kGetProcAddressName)) != 0) continue;

            DWORD oldProtect = 0;
            if (!VirtualProtect(&iatSlot->u1.Function, sizeof(iatSlot->u1.Function), PAGE_READWRITE, &oldProtect)) {
                return patched;
            }
            iatSlot->u1.Function = reinterpret_cast<ULONG_PTR>(&shimGetProcAddress);
            DWORD restoreUnused = 0;
            VirtualProtect(&iatSlot->u1.Function, sizeof(iatSlot->u1.Function), oldProtect, &restoreUnused);
            FlushInstructionCache(GetCurrentProcess(), &iatSlot->u1.Function, sizeof(iatSlot->u1.Function));
            patched = true;
        }
    }
    return patched;
}

FfxApiSurfaceFormat surfaceFormatFromDxgi(DXGI_FORMAT format) {
    switch (format) {
    case DXGI_FORMAT_R8G8B8A8_UNORM: return FFX_API_SURFACE_FORMAT_R8G8B8A8_UNORM;
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: return FFX_API_SURFACE_FORMAT_R8G8B8A8_SRGB;
    case DXGI_FORMAT_R10G10B10A2_UNORM: return FFX_API_SURFACE_FORMAT_R10G10B10A2_UNORM;
    case DXGI_FORMAT_R16G16B16A16_FLOAT: return FFX_API_SURFACE_FORMAT_R16G16B16A16_FLOAT;
    case DXGI_FORMAT_R16G16_FLOAT: return FFX_API_SURFACE_FORMAT_R16G16_FLOAT;
    case DXGI_FORMAT_R32_FLOAT: return FFX_API_SURFACE_FORMAT_R32_FLOAT;
    default: return FFX_API_SURFACE_FORMAT_UNKNOWN;
    }
}

FfxApiResource makeResource(ID3D12Resource* resource, uint32_t state) {
    FfxApiResource api{};
    if (resource == nullptr) return api;
    const D3D12_RESOURCE_DESC desc = resource->GetDesc();
    api.resource = resource;
    api.description.type = FFX_API_RESOURCE_TYPE_TEXTURE2D;
    api.description.format = surfaceFormatFromDxgi(desc.Format);
    api.description.width = uint32_t(desc.Width);
    api.description.height = desc.Height;
    api.description.depth = desc.DepthOrArraySize;
    api.description.mipCount = desc.MipLevels;
    api.description.flags = 0;
    api.description.usage = FFX_API_RESOURCE_USAGE_READ_ONLY;
    if ((desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS) != 0) {
        api.description.usage = FfxApiResourceUsage(api.description.usage | FFX_API_RESOURCE_USAGE_UAV);
    }
    api.state = state;
    return api;
}

const char* returnName(ffxReturnCode_t code) {
    switch (code) {
    case FFX_API_RETURN_OK: return "OK";
    case FFX_API_RETURN_ERROR: return "ERROR";
    case FFX_API_RETURN_ERROR_UNKNOWN_DESCTYPE: return "ERROR_UNKNOWN_DESCTYPE";
    case FFX_API_RETURN_ERROR_RUNTIME_ERROR: return "ERROR_RUNTIME_ERROR";
    case FFX_API_RETURN_NO_PROVIDER: return "NO_PROVIDER";
    case FFX_API_RETURN_ERROR_MEMORY: return "ERROR_MEMORY";
    case FFX_API_RETURN_ERROR_PARAMETER: return "ERROR_PARAMETER";
    case FFX_API_RETURN_PROVIDER_NO_SUPPORT_NEW_DESCTYPE: return "PROVIDER_NO_SUPPORT_NEW_DESCTYPE";
    default: return "OTHER";
    }
}

} // namespace
#endif

struct FsrFgPresenter::Impl {
    uint64_t frameId = 0;
    uint32_t width = 0, height = 0, backBufferFormat = 0;
    bool failed = false, available = false;
    std::string providerVersion;
#ifdef VEYRA_HAS_FSR
    HMODULE loader = nullptr;
    ffxFunctions functions{};
    ffxContext fgContext = nullptr;
#endif
};

FsrFgPresenter::FsrFgPresenter() : p_(std::make_unique<Impl>()) {}

bool FsrFgPresenter::initializeIndependent(ID3D12Device* device, uint32_t width, uint32_t height,
                                         DXGI_FORMAT format, bool requireMl) {
#ifdef VEYRA_HAS_FSR
    auto& p = *p_;
    if (!device || !width || !height || p.fgContext) return false;
    const auto root = std::filesystem::absolute(runtime::localDataDirectory() / "amd" / "fidelityfx");
    const auto loaderPath = root / "amd_fidelityfx_loader_dx12.dll";
    const auto providerPath = root / "amd_fidelityfx_framegeneration_dx12.dll";
    // Absolute preloading makes provider discovery deterministic. Modules stay
    // resident, as in the existing integration; contexts are independently freed.
    p.loader = loadResidentFidelityFxModule(loaderPath, "fsr-fg");
    const auto provider = loadResidentFidelityFxModule(providerPath, "fsr-fg");
    if (!p.loader || !provider) {
        log::error("fsr-fg", std::format("independent runtime load failed root={}", veyra::runtime::pathUtf8(root)));
        p.failed = true; return false;
    }
    if (realBuildIsBeforeWin11() && win10Fsr4UnlockOptIn() &&
        GetEnvironmentVariableW(L"VEYRA_NO_WIN11_SHIM", nullptr, 0) == 0) {
        static std::once_flag shimOnce;
        std::call_once(shimOnce, [provider]() {
            const bool patched = patchGetProcAddressImport(provider);
            log::info("fsr-fg", std::format("Windows 10 experimental FSR 4 ML unlock: patched={}", patched));
        });
    }
    ffxLoadFunctions(&p.functions, p.loader);
    if (!p.functions.CreateContext || !p.functions.DestroyContext || !p.functions.Query ||
        !p.functions.Configure || !p.functions.Dispatch) {
        log::error("fsr-fg", "required loader API missing"); p.failed = true; return false;
    }

    uint64_t count = 0;
    ffxQueryDescGetVersions versions{};
    versions.header.type = FFX_API_QUERY_DESC_TYPE_GET_VERSIONS;
    versions.createDescType = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION;
    versions.device = device; versions.outputCount = &count;
    auto result = p.functions.Query(nullptr, &versions.header);
    if (result != FFX_API_RETURN_OK || count == 0 || count > 64) {
        log::error("fsr-fg", std::format("provider inventory result={} count={}", returnName(result), count));
        p.failed = true; return false;
    }
    std::vector<uint64_t> ids(size_t(count), 0);
    std::vector<const char*> names(size_t(count), nullptr);
    versions.versionIds = ids.data(); versions.versionNames = names.data();
    result = p.functions.Query(nullptr, &versions.header);
    if (result != FFX_API_RETURN_OK || count > ids.size()) {
        log::error("fsr-fg", std::format("provider inventory read result={} count={} capacity={}", returnName(result), count, ids.size()));
        p.failed = true; return false;
    }
    uint64_t selected = 0;
    const char* family = requireMl ? "4." : "3.1.";
    for (size_t i = 0; i < size_t(count); ++i) {
        const std::string_view name = names[i] ? names[i] : "unknown";
        log::info("fsr-fg", std::format("inventory id=0x{:X} name={} request={}", ids[i], name, family));
        if (name.find(family) != std::string_view::npos && (!selected || ids[i] > selected)) selected = ids[i];
    }
    if (!selected) {
        log::error("fsr-fg", std::format("requested FSR {} provider unavailable on this adapter; no version fallback", family));
        p.failed = true; return false;
    }
    ffxOverrideVersion overrideVersion{};
    overrideVersion.header.type = FFX_API_DESC_TYPE_OVERRIDE_VERSION;
    overrideVersion.versionId = selected;
    ffxCreateContextDescFrameGenerationVersion apiVersion{};
    apiVersion.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION_VERSION;
    apiVersion.version = FFX_FRAMEGENERATION_VERSION;
    apiVersion.header.pNext = &overrideVersion.header;
    ffxCreateBackendDX12Desc backend{};
    backend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;
    backend.device = device; backend.header.pNext = &apiVersion.header;
    ffxCreateContextDescFrameGeneration desc{};
    desc.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION;
    desc.header.pNext = &backend.header;
    desc.flags = FFX_FRAMEGENERATION_ENABLE_DISPLAY_RESOLUTION_MOTION_VECTORS |
        ((format == DXGI_FORMAT_R16G16B16A16_FLOAT || format == DXGI_FORMAT_R10G10B10A2_UNORM)
            ? FFX_FRAMEGENERATION_ENABLE_HIGH_DYNAMIC_RANGE : 0);
    desc.displaySize = desc.maxRenderSize = {width, height};
    desc.backBufferFormat = surfaceFormatFromDxgi(format);
    result = p.functions.CreateContext(&p.fgContext, &desc.header, nullptr);
    if (result == FFX_API_RETURN_ERROR_PARAMETER) {
        // PR #412 (issues #404/#434): a provider older than the compiled headers (SDK 2.4
        // headers request 4.0.2, a 2.3 runtime ships 4.0.1) rejects the API version
        // descriptor. Retry with only the provider override: the selected id is kept,
        // and the actual-provider check below still refuses any other provider.
        log::warn("fsr-fg", std::format("CreateContext id=0x{:X} rejected header version 0x{:X} (provider older than SDK headers); retrying without it",
            selected, unsigned(FFX_FRAMEGENERATION_VERSION)));
        if (p.fgContext) { p.functions.DestroyContext(&p.fgContext, nullptr); p.fgContext = nullptr; }
        backend.header.pNext = &overrideVersion.header;
        result = p.functions.CreateContext(&p.fgContext, &desc.header, nullptr);
    }
    if (result != FFX_API_RETURN_OK || !p.fgContext) {
        log::error("fsr-fg", std::format("independent CreateContext id=0x{:X} result={} code=0x{:X}", selected, returnName(result), unsigned(result)));
        p.failed = true; return false;
    }
    ffxQueryGetProviderVersion actual{};
    actual.header.type = FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION;
    result = p.functions.Query(&p.fgContext, &actual.header);
    p.providerVersion = actual.versionName ? actual.versionName : "unknown";
    if (result != FFX_API_RETURN_OK || actual.versionId != selected ||
        p.providerVersion.find(family) == std::string::npos) {
        log::error("fsr-fg", std::format("actual provider rejected query={} requested=0x{:X} actual=0x{:X} name={}", returnName(result), selected, actual.versionId, p.providerVersion));
        if (p.fgContext) { p.functions.DestroyContext(&p.fgContext, nullptr); p.fgContext = nullptr; }
        p.failed = true; return false;
    }
    p.width = width; p.height = height; p.backBufferFormat = desc.backBufferFormat;
    p.available = true;
    log::info("fsr-fg", std::format("independent context provider={} id=0x{:X} extent={}x{} format={} swapchainContexts=0 generatedPerPair=1 guidance=estimated-video virtualCamera=1",
        p.providerVersion, actual.versionId, width, height, int(format)));
    return true;
#else
    (void)device; (void)width; (void)height; (void)format; (void)requireMl;
    log::error("fsr-fg", "FSR SDK headers unavailable"); return false;
#endif
}

bool FsrFgPresenter::generate(ID3D12GraphicsCommandList* list, ID3D12Resource* color,
                            ID3D12Resource* motion, ID3D12Resource* depth, ID3D12Resource* output,
                            bool reset, float elapsedMs) {
#ifdef VEYRA_HAS_FSR
    auto& p = *p_;
    if (!p.available || p.failed || !list || !color || !motion || !depth || !output ||
        color == output) return false;
    const auto c = color->GetDesc(), m = motion->GetDesc(), d = depth->GetDesc(), o = output->GetDesc();
    if (c.Width != p.width || c.Height != p.height || o.Width != c.Width || o.Height != c.Height ||
        c.Format != o.Format || uint32_t(surfaceFormatFromDxgi(c.Format)) != p.backBufferFormat ||
        m.Width != c.Width || m.Height != c.Height || m.Format != DXGI_FORMAT_R16G16_FLOAT ||
        d.Width != c.Width || d.Height != c.Height || d.Format != DXGI_FORMAT_R32_FLOAT ||
        !(o.Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS)) return false;
    const auto check = [&](ffxReturnCode_t result, const char* stage) {
        if (result == FFX_API_RETURN_OK) return true;
        log::error("fsr-fg", std::format("independent {} result={} code=0x{:X} frameId={}", stage, returnName(result), unsigned(result), p.frameId));
        p.failed = true; return false;
    };
    ffxConfigureDescFrameGeneration configure{};
    configure.header.type = FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION;
    configure.flags = FFX_FRAMEGENERATION_FLAG_NO_SWAPCHAIN_CONTEXT_NOTIFY;
    configure.frameGenerationEnabled = true; configure.frameID = p.frameId;
    configure.generationRect = {0, 0, int32_t(p.width), int32_t(p.height)};
    if (!check(p.functions.Configure(&p.fgContext, &configure.header), "Configure")) return false;
    ffxDispatchDescFrameGenerationPrepareV2 prepare{};
    prepare.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE_V2;
    prepare.commandList = list; prepare.frameID = p.frameId;
    prepare.renderSize = {p.width, p.height}; prepare.motionVectorScale = {1, 1};
    prepare.frameTimeDelta = std::isfinite(elapsedMs) && elapsedMs > 0 ? elapsedMs : 16.6667f;
    prepare.reset = reset; prepare.cameraNear = 0.1f; prepare.cameraFar = 1000.0f;
    prepare.cameraFovAngleVertical = 1.0f; prepare.viewSpaceToMetersFactor = 1.0f;
    // Video has estimated depth/motion, no engine camera. Use a stable virtual
    // right-handed basis, not zero-length vectors, and label this limitation.
    prepare.cameraUp[1] = prepare.cameraRight[0] = prepare.cameraForward[2] = 1.0f;
    prepare.depth = makeResource(depth, FFX_API_RESOURCE_STATE_COMMON);
    prepare.motionVectors = makeResource(motion, FFX_API_RESOURCE_STATE_COMMON);
    if (!check(p.functions.Dispatch(&p.fgContext, &prepare.header), "PrepareV2")) return false;
    ffxDispatchDescFrameGeneration dispatch{};
    dispatch.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION;
    dispatch.commandList = list; dispatch.frameID = p.frameId; dispatch.reset = reset;
    dispatch.presentColor = makeResource(color, FFX_API_RESOURCE_STATE_COMMON);
    dispatch.outputs[0] = makeResource(output, FFX_API_RESOURCE_STATE_COMMON);
    dispatch.numGeneratedFrames = 1; dispatch.generationRect = configure.generationRect;
    dispatch.backbufferTransferFunction = c.Format == DXGI_FORMAT_R16G16B16A16_FLOAT
        ? FFX_API_BACKBUFFER_TRANSFER_FUNCTION_SCRGB : c.Format == DXGI_FORMAT_R10G10B10A2_UNORM
        ? FFX_API_BACKBUFFER_TRANSFER_FUNCTION_PQ : FFX_API_BACKBUFFER_TRANSFER_FUNCTION_SRGB;
    dispatch.minMaxLuminance[0] = 0; dispatch.minMaxLuminance[1] = 1000;
    if (!check(p.functions.Dispatch(&p.fgContext, &dispatch.header), "Generate")) return false;
    if (p.frameId < 3 || log::verboseFrameLogs())
        log::info("fsr-fg", std::format("independent dispatch frameId={} reset={} elapsedMs={} outputs=1 transfer={} extent={}x{}",
            p.frameId, reset, prepare.frameTimeDelta, dispatch.backbufferTransferFunction, p.width, p.height));
    ++p.frameId;
    return true;
#else
    (void)list; (void)color; (void)motion; (void)depth; (void)output; (void)reset; (void)elapsedMs;
    return false;
#endif
}

void FsrFgPresenter::shutdown() {
#ifdef VEYRA_HAS_FSR
    auto& p = *p_;
    // The graph owner drains its queue and all texture consumers first.
    // No swapchain context or provider present thread exists on this path.
    if (p.fgContext) {
        const auto result = p.functions.DestroyContext(&p.fgContext, nullptr);
        log::info("fsr-fg", std::format("independent context destroyed result={}", returnName(result)));
        p.fgContext = nullptr;
    }
    p.available = false;
#endif
}
FsrFgPresenter::~FsrFgPresenter() { shutdown(); }
uint32_t FsrFgPresenter::maxGeneratedFrames() const { return p_->available ? 1u : 0u; }
bool FsrFgPresenter::available() const { return p_->available; }
bool FsrFgPresenter::failed() const { return p_->failed; }
const char* FsrFgPresenter::providerVersion() const { return p_->providerVersion.c_str(); }
} // namespace veyra::gfx
