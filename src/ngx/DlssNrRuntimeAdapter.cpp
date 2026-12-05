#include "veyra/ngx/DlssNrRuntimeAdapter.h"

#include <windows.h>

#include <format>
#include <atomic>
#include <cstring>
#include <mutex>

#include "veyra/FileIdentity.h"
#include "veyra/Log.h"
#include "veyra/NgxResult.h"
#include "veyra/ngx/NrArchitecturePolicy.h"
#include "veyra/ngx/NvapiLifetime.h"

namespace veyra::ngx {

namespace {

constexpr const char* kExportNames[] = {
    "NVSDK_NGX_D3D12_Init_Ext",
    "NVSDK_NGX_D3D12_CreateFeature",
    "NVSDK_NGX_D3D12_EvaluateFeature",
    "NVSDK_NGX_D3D12_ReleaseFeature",
    "NVSDK_NGX_D3D12_Shutdown1",
};

// ---------------------------------------------------------------------------
// Caller-name compatibility shim (Playbook 8.3). The signed snippet queries
// the calling module's file name via GetModuleFileNameW; when asked about the
// Veyra caller module it must observe the literal L"nvngx.dll". The shim is
// installed on the snippet's own IAT slot only - never a global Kernel32
// hook - and only one adapter session may own the slot.
// ---------------------------------------------------------------------------
using GetModuleFileNameWFn = DWORD(WINAPI*)(HMODULE, LPWSTR, DWORD);

GetModuleFileNameWFn g_realGetModuleFileNameW = nullptr;
HMODULE g_callerModule = nullptr;
bool g_shimOwnerActive = false;

// 9 characters + NUL, matching what the snippet expects to observe.
constexpr wchar_t kShimModuleName[] = L"nvngx.dll";
constexpr DWORD kShimModuleNameChars = 9;

__declspec(noinline) DWORD WINAPI SnippetGetModuleFileNameW(HMODULE module, LPWSTR filename, DWORD size)
{
    if (g_callerModule == nullptr) {
        // Resolve the Veyra caller module from this shim function's own
        // address; never guess by executable file name.
        HMODULE caller = nullptr;
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                reinterpret_cast<LPCWSTR>(&SnippetGetModuleFileNameW), &caller) != FALSE) {
            g_callerModule = caller;
        }
    }

    if (module == g_callerModule) {
        if (size == 0) {
            // No buffer access, no last-error change, return 0.
            return 0;
        }
        if (size <= kShimModuleNameChars) {
            // Too small: copy size-1 characters, NUL at [size-1], return size
            // and set ERROR_INSUFFICIENT_BUFFER (real API semantics).
            for (DWORD i = 0; i + 1 < size; ++i) {
                filename[i] = kShimModuleName[i];
            }
            filename[size - 1] = L'\0';
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
            return size;
        }
        for (DWORD i = 0; i <= kShimModuleNameChars; ++i) {
            filename[i] = kShimModuleName[i];
        }
        return kShimModuleNameChars;
    }

    // Everything else (nullptr, other modules) forwards to the saved real
    // function pointer with untouched semantics.
    if (g_realGetModuleFileNameW == nullptr) {
        SetLastError(ERROR_INVALID_FUNCTION);
        return 0;
    }
    return g_realGetModuleFileNameW(module, filename, size);
}

// Walks the in-memory PE import table of `module` and returns the IAT slot
// (address of the thunk function pointer) importing `functionName` from a
// KERNEL32 or API-set DLL. Returns nullptr when no such import exists.
void** FindImportedFunctionSlot(HMODULE module, const char* functionName)
{
    auto* base = reinterpret_cast<uint8_t*>(module);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
        return nullptr;
    }
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) {
        return nullptr;
    }
    const IMAGE_DATA_DIRECTORY& directory = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (directory.VirtualAddress == 0) {
        return nullptr;
    }

    const auto* descriptor = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + directory.VirtualAddress);
    for (; descriptor->Name != 0; ++descriptor) {
        const char* dllName = reinterpret_cast<const char*>(base + descriptor->Name);
        const bool isKernel32 = _stricmp(dllName, "kernel32.dll") == 0;
        const bool isApiSet = _strnicmp(dllName, "api-ms-", 7) == 0 || _strnicmp(dllName, "ext-ms-", 7) == 0;
        if (!isKernel32 && !isApiSet) {
            continue;
        }

        // Without OriginalFirstThunk the names are gone: once loaded, FirstThunk holds bound addresses, not RVAs.
        if (descriptor->OriginalFirstThunk == 0 || descriptor->FirstThunk == 0) {
            continue;
        }
        const auto* lookup = reinterpret_cast<const ULONGLONG*>(base + descriptor->OriginalFirstThunk);
        auto* iat = reinterpret_cast<IMAGE_THUNK_DATA*>(base + descriptor->FirstThunk);
        for (size_t i = 0; lookup[i] != 0; ++i) {
            if (IMAGE_SNAP_BY_ORDINAL64(lookup[i])) {
                continue;
            }
            const auto* byName = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + static_cast<size_t>(lookup[i]));
            if (strcmp(reinterpret_cast<const char*>(byName->Name), functionName) == 0) {
                return reinterpret_cast<void**>(&iat[i].u1.Function);
            }
        }
    }
    return nullptr;
}

// Independently implemented against the NVAPI public query ABI. This is scoped
// to the selected NR DLL's import table, not a patch to the process-wide driver.
// All state is immutable between installation and the drained NR teardown.
using QueryNvApi = void* (__cdecl*)(unsigned);
struct NvArchInfo { unsigned version, architecture, implementation, revision; };
using GetNvArch = int (__cdecl*)(void*, NvArchInfo*);
struct LogicalGpuData {
    unsigned version;
    void* osAdapterId;
    unsigned physicalGpuCount;
    void* physicalGpuHandles[64];
    unsigned reserved[8];
};
struct AmpereContext {
    HMODULE nvapi = nullptr;
    QueryNvApi query = nullptr;
    GetNvArch getArch = nullptr;
    decltype(&GetProcAddress) getProc = nullptr;
    void* selected[64]{};
    unsigned count = 0;
    std::atomic_uint64_t lookups{0}, queries{0}, rewrites{0};
};
AmpereContext g_ampere;
constexpr unsigned kArchQuery = 0xD8265D24u;

int __cdecl AmpereGetArch(void* gpu, NvArchInfo* info)
{
    g_ampere.queries.fetch_add(1, std::memory_order_relaxed);
    const int result = g_ampere.getArch(gpu, info);
    if(result != 0 || !info) return result;
    // Unknown handles are never treated as the selected adapter.
    bool selected=false;
    for(unsigned i=0;i<g_ampere.count;++i)selected|=gpu==g_ampere.selected[i];
    if(rewriteNrAmpereArchitecture(info->architecture,selected,result)) {
        g_ampere.rewrites.fetch_add(1, std::memory_order_relaxed);
    }
    return result;
}
void* __cdecl AmpereQuery(unsigned id)
{
    if(id==kArchQuery)return reinterpret_cast<void*>(&AmpereGetArch);
    return g_ampere.query(id);
}
FARPROC WINAPI AmpereGetProc(HMODULE module, LPCSTR name)
{
    // GetProcAddress also accepts integer ordinals.
    if(module==g_ampere.nvapi && reinterpret_cast<uintptr_t>(name)>0xFFFF &&
       std::strcmp(name,"nvapi_QueryInterface")==0) {
        g_ampere.lookups.fetch_add(1, std::memory_order_relaxed);
        return reinterpret_cast<FARPROC>(&AmpereQuery);
    }
    return g_ampere.getProc(module,name);
}

bool ExchangeImport(void** slot, void* replacement, void*& previous)
{
    DWORD old=0;
    if(!VirtualProtect(slot,sizeof(void*),PAGE_READWRITE,&old))return false;
    previous=InterlockedExchangePointer(slot,replacement);
    DWORD ignored=0;
    if(VirtualProtect(slot,sizeof(void*),old,&ignored))return true;
    // The page is still writable. Roll back before reporting failure.
    InterlockedExchangePointer(slot,previous);
    VirtualProtect(slot,sizeof(void*),old,&ignored);
    return false;
}

// These runtimes look up same-size RT_RCDATA resources through their own
// LockResource imports. Each substitution stays within its loaded module.
struct WeightRuntimeIdentity {
    uint64_t bytes;
    const char* digest;
    unsigned modelMask;
};
constexpr WeightRuntimeIdentity kWeightRuntimes[]{
    {276162560, "CDFA6C1EC784867182164C7836F324F087B5C9F374D0C9FE46F54999FEABF3ED", 0b11},
    {165840496, "E16BCF15E16E13F527491CDF7845B2FE6521A738D8F7C9C721866A8496E1FC8E", 0b01},
};
struct WeightResourceIdentity {
    const char* name;
    size_t bytes;
    const char* digest;
};
constexpr WeightResourceIdentity kWeightResources[]{
    {"WEIGHTS_HT", 147695410,
        "836F445D06ECD2E59BB9F17B84B91C143396FD76CCDA1C9DC7FE81D5EDD548F4"},
    {"WEIGHTS_CC_SMALL_FP8", 113893343,
        "F743E8EB320F42BC9BDC992EE2BF51F7BB7C8688CED4ECF5CE6807EC4EEF7962"},
};
struct FreeWeightPages {
    void operator()(uint8_t* address) const noexcept
    {
        if (address != nullptr) VirtualFree(address, 0, MEM_RELEASE);
    }
};
using WeightPages = std::unique_ptr<uint8_t, FreeWeightPages>;
struct WeightOverrideSlot {
    HGLOBAL stockHandle = nullptr;
    WeightPages bytes;
    size_t size = 0;
    bool active = false;
    bool initialized = false;
    uint64_t reads = 0;
};
struct WeightOverrides {
    std::mutex mutex;
    HMODULE module = nullptr;
    std::array<WeightOverrideSlot, std::size(kWeightResources)> slots;
    bool quarantined = false;
};
WeightOverrides g_weightOverrides;

struct AuditedDllCache {
    std::mutex mutex;
    std::wstring path;
    uint64_t fileSize = 0;
    uint64_t writeTime = 0;
    unsigned modelMask = 0;
    uint8_t verifiedResourcesMask = 0;
};
AuditedDllCache g_auditedDllCache;

bool readFileStamp(const std::wstring& path, uint64_t& sizeOut, uint64_t& writeTimeOut)
{
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) return false;
    sizeOut = (static_cast<uint64_t>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
    writeTimeOut = (static_cast<uint64_t>(data.ftLastWriteTime.dwHighDateTime) << 32) | data.ftLastWriteTime.dwLowDateTime;
    return true;
}

LPVOID WINAPI SnippetLockWeightResource(HGLOBAL resource)
{
    if (resource != nullptr) {
        std::lock_guard lock(g_weightOverrides.mutex);
        for (auto& entry : g_weightOverrides.slots) {
            if (!entry.active || entry.stockHandle != resource || !entry.bytes) continue;
            ++entry.reads;
            // The API's pointer type is writable, but these private pages
            // have the same read-only protection as the original resource.
            return entry.bytes.get();
        }
    }
    return ::LockResource(resource);
}

void ClearAmpereContext()
{
    // Borrowed from processNvapi(); only the compatibility state is per graph.
    g_ampere.nvapi=nullptr;g_ampere.query=nullptr;g_ampere.getArch=nullptr;
    g_ampere.getProc=nullptr;g_ampere.count=0;
}

} // namespace

DWORD WINAPI DlssNrRuntimeAdapter::testShimGetModuleFileNameW(HMODULE module, LPWSTR filename, DWORD size)
{
    return SnippetGetModuleFileNameW(module, filename, size);
}

HMODULE DlssNrRuntimeAdapter::testCallerModule()
{
    if (g_callerModule == nullptr) {
        (void)SnippetGetModuleFileNameW(nullptr, nullptr, 0); // force lazy resolution
    }
    return g_callerModule;
}

// ---------------------------------------------------------------------------
// SEH-guarded snippet calls. Each outer method is noexcept-friendly: no C++
// objects with destructors inside the __try frame.
// ---------------------------------------------------------------------------
namespace {

__declspec(noinline) NVSDK_NGX_Result CallSnippetInitExt(
    DlssNrRuntimeAdapter::InitExtFn fn, unsigned long long appId, const wchar_t* runtimeDir,
    ID3D12Device* device, NVSDK_NGX_Version version, const NVSDK_NGX_Parameter* parameters,
    uint32_t& sehCode)
{
    sehCode = 0;
    NVSDK_NGX_Result result = NVSDK_NGX_Result_Fail;
    __try {
        result = fn(appId, runtimeDir, device, version, parameters);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        sehCode = static_cast<uint32_t>(GetExceptionCode());
        result = NVSDK_NGX_Result_FAIL_PlatformError;
    }
    return result;
}

__declspec(noinline) NVSDK_NGX_Result CallSnippetCreateFeature(
    DlssNrRuntimeAdapter::CreateFeatureFn fn, ID3D12GraphicsCommandList* cmdList,
    NVSDK_NGX_Feature feature, NVSDK_NGX_Parameter* parameters, NVSDK_NGX_Handle** handle,
    uint32_t& sehCode)
{
    sehCode = 0;
    NVSDK_NGX_Result result = NVSDK_NGX_Result_Fail;
    __try {
        result = fn(cmdList, feature, parameters, handle);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        sehCode = static_cast<uint32_t>(GetExceptionCode());
        result = NVSDK_NGX_Result_FAIL_PlatformError;
    }
    return result;
}

__declspec(noinline) NVSDK_NGX_Result CallSnippetEvaluateFeature(
    DlssNrRuntimeAdapter::EvaluateFeatureFn fn, ID3D12GraphicsCommandList* cmdList,
    const NVSDK_NGX_Handle* handle, const NVSDK_NGX_Parameter* parameters,
    PFN_NVSDK_NGX_ProgressCallback callback, uint32_t& sehCode)
{
    sehCode = 0;
    NVSDK_NGX_Result result = NVSDK_NGX_Result_Fail;
    __try {
        result = fn(cmdList, handle, parameters, callback);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        sehCode = static_cast<uint32_t>(GetExceptionCode());
        result = NVSDK_NGX_Result_FAIL_PlatformError;
    }
    return result;
}

__declspec(noinline) NVSDK_NGX_Result CallSnippetReleaseFeature(
    DlssNrRuntimeAdapter::ReleaseFeatureFn fn, NVSDK_NGX_Handle* handle, uint32_t& sehCode)
{
    sehCode = 0;
    NVSDK_NGX_Result result = NVSDK_NGX_Result_Fail;
    __try {
        result = fn(handle);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        sehCode = static_cast<uint32_t>(GetExceptionCode());
        result = NVSDK_NGX_Result_FAIL_PlatformError;
    }
    return result;
}

__declspec(noinline) NVSDK_NGX_Result CallSnippetShutdown1(
    DlssNrRuntimeAdapter::ShutdownFn fn, ID3D12Device* device, uint32_t& sehCode)
{
    sehCode = 0;
    NVSDK_NGX_Result result = NVSDK_NGX_Result_Fail;
    __try {
        result = fn(device);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        sehCode = static_cast<uint32_t>(GetExceptionCode());
        result = NVSDK_NGX_Result_FAIL_PlatformError;
    }
    return result;
}

} // namespace

bool DlssNrRuntimeAdapter::snippetInitExt(ID3D12Device* device, const std::wstring& runtimeDir,
    uint64_t& result, uint32_t& sehCode)
{
    result = 0;
    sehCode = 0;
    if (module_ == nullptr || exports_.initExt == nullptr) {
        return false;
    }
    initAttempted_ = true;
    result = static_cast<uint64_t>(CallSnippetInitExt(exports_.initExt, kSignedSnippetAppId,
        runtimeDir.c_str(), device, NVSDK_NGX_Version_API, nullptr, sehCode));
    veyra::log::info("ngx", std::format("snippet Init_Ext appId=0x{:X} result={} seh={}",
        kSignedSnippetAppId, veyra::ngxResultString(result), sehCode));
    return sehCode == 0;
}

bool DlssNrRuntimeAdapter::snippetCreateFeature(ID3D12GraphicsCommandList* cmdList,
    NVSDK_NGX_Parameter* parameters, NVSDK_NGX_Handle** handle, uint64_t& result, uint32_t& sehCode)
{
    result = 0;
    sehCode = 0;
    *handle = nullptr;
    if (module_ == nullptr || exports_.createFeature == nullptr) {
        return false;
    }
    result = static_cast<uint64_t>(CallSnippetCreateFeature(exports_.createFeature, cmdList,
        kFeatureId, parameters, handle, sehCode));
    veyra::log::info("ngx", std::format("snippet CreateFeature id={} result={} handle={} seh={}",
        static_cast<uint32_t>(kFeatureId), veyra::ngxResultString(result),
        *handle != nullptr ? "non-null" : "null", sehCode));
    return sehCode == 0;
}

bool DlssNrRuntimeAdapter::snippetEvaluateFeature(ID3D12GraphicsCommandList* cmdList,
    const NVSDK_NGX_Handle* handle, const NVSDK_NGX_Parameter* parameters,
    uint64_t& result, uint32_t& sehCode)
{
    result = 0;
    sehCode = 0;
    if (module_ == nullptr || exports_.evaluateFeature == nullptr) {
        return false;
    }
    result = static_cast<uint64_t>(CallSnippetEvaluateFeature(exports_.evaluateFeature, cmdList,
        handle, parameters, nullptr, sehCode));
    return sehCode == 0;
}

bool DlssNrRuntimeAdapter::snippetReleaseFeature(NVSDK_NGX_Handle* handle, uint64_t& result, uint32_t& sehCode)
{
    result = 0;
    sehCode = 0;
    if (module_ == nullptr || exports_.releaseFeature == nullptr) {
        return false;
    }
    result = static_cast<uint64_t>(CallSnippetReleaseFeature(exports_.releaseFeature, handle, sehCode));
    veyra::log::info("ngx", std::format("snippet ReleaseFeature result={} seh={}",
        veyra::ngxResultString(result), sehCode));
    return sehCode == 0;
}

bool DlssNrRuntimeAdapter::snippetShutdown1(ID3D12Device* device, uint64_t& result, uint32_t& sehCode)
{
    result = 0;
    sehCode = 0;
    if (module_ == nullptr || exports_.shutdown1 == nullptr) {
        return false;
    }
    result = static_cast<uint64_t>(CallSnippetShutdown1(exports_.shutdown1, device, sehCode));
    veyra::log::info("ngx", std::format("snippet Shutdown1 result={} seh={}",
        veyra::ngxResultString(result), sehCode));
    return sehCode == 0;
}

NVSDK_NGX_Result NVSDK_CONV DlssNrRuntimeAdapter::scalingRatioCallback(NVSDK_NGX_Parameter* parameters)
{
    if (parameters != nullptr) {
        parameters->Set("DLSSNR.ScalingRatio", 1.0f);
    }
    return NVSDK_NGX_Result_Success;
}

DlssNrRuntimeAdapter::~DlssNrRuntimeAdapter()
{
    unload();
}

bool DlssNrRuntimeAdapter::load(const std::wstring& runtimeDir, Status& status)
{
    if (module_ != nullptr) {
        status = Status::InvalidArgument;
        veyra::log::error("ngx", "nr-adapter: load called twice");
        return false;
    }

    wchar_t resolved[MAX_PATH * 2]{};
    if (GetFullPathNameW(runtimeDir.c_str(), static_cast<DWORD>(std::size(resolved)), resolved, nullptr) == 0) {
        status = Status::InvalidArgument;
        veyra::log::error("ngx", "nr-adapter: GetFullPathNameW failed");
        return false;
    }
    dllPath_ = std::wstring(resolved) + L"\\nvngx_dlssnr.dll";

    // Development staging and the explicitly named experimental Release pack.
    const auto allowed=[&](const wchar_t* suffix){const size_t n=wcslen(suffix);return dllPath_.size()>n&&_wcsicmp(dllPath_.c_str()+dllPath_.size()-n,suffix)==0;};
    if (!allowed(L"\\runtime_local\\nvidia\\nvngx_dlssnr.dll")&&!allowed(L"\\runtime\\experimental\\nvngx_dlssnr.dll")&&!allowed(L"\\runtime_local\\nvidia\\nr-community\\nvngx_dlssnr.dll")&&!allowed(L"\\runtime\\experimental\\nr-community\\nvngx_dlssnr.dll")&&!allowed(L"\\runtime_local\\nvidia\\nr-ampere\\nvngx_dlssnr.dll")&&!allowed(L"\\runtime\\experimental\\nr-ampere\\nvngx_dlssnr.dll")
        &&!allowed(L"\\runtime_local\\nvidia\\nr-original\\nvngx_dlssnr.dll")&&!allowed(L"\\runtime\\experimental\\nr-original\\nvngx_dlssnr.dll")) {
        status = Status::InvalidArgument;
        veyra::log::error("ngx", "nr-adapter: resolved runtime path is outside approved staging/experimental directory; refusing to load");
        return false;
    }

    const DWORD attributes = GetFileAttributesW(dllPath_.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        status = Status::FileNotFound;
        veyra::log::error("ngx", "nr-adapter: staged DLL missing");
        return false;
    }

    // Also covers SF builds that bypass installAmpereCompatibility. A retained
    // module prevents a runtime's own FreeLibrary from causing driver detach.
    if (!processNvapi()) {
        status = Status::LoadLibraryFailure;
        return false;
    }
    const HMODULE previousMapping = GetModuleHandleW(dllPath_.c_str());
    wasAlreadyMapped_ = previousMapping != nullptr;
    if (wasAlreadyMapped_) {
        std::lock_guard lock(g_weightOverrides.mutex);
        if (g_weightOverrides.quarantined && g_weightOverrides.module == previousMapping) {
            status = Status::DeviceFailure;
            veyra::log::error("nr-lab-weights", "previous edited module is still mapped; restart required for this runtime");
            return false;
        }
    }
    module_ = LoadLibraryExW(dllPath_.c_str(), nullptr,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (module_ == nullptr) {
        const DWORD lastError = GetLastError();
        status = Status::LoadLibraryFailure;
        veyra::log::error("ngx", std::format("nr-adapter: LoadLibraryExW failed lastError={}", lastError));
        return false;
    }
    veyra::log::info("ngx", "EXPERIMENTAL LOCAL-ONLY DLSSNR ADAPTER ENABLED");

    void* addresses[5] = {};
    for (size_t i = 0; i < 5; ++i) {
        addresses[i] = reinterpret_cast<void*>(GetProcAddress(module_, kExportNames[i]));
        veyra::log::info("ngx", std::format("nr-adapter: export {} {} address=0x{:016X}",
            kExportNames[i], addresses[i] != nullptr ? "present" : "MISSING",
            reinterpret_cast<uintptr_t>(addresses[i])));
    }
    if (addresses[0] == nullptr || addresses[1] == nullptr || addresses[2] == nullptr ||
        addresses[3] == nullptr || addresses[4] == nullptr) {
        status = Status::MissingExport;
        FreeLibrary(module_);
        module_ = nullptr;
        return false;
    }

    exports_.initExt = reinterpret_cast<InitExtFn>(addresses[0]);
    exports_.createFeature = reinterpret_cast<CreateFeatureFn>(addresses[1]);
    exports_.evaluateFeature = reinterpret_cast<EvaluateFeatureFn>(addresses[2]);
    exports_.releaseFeature = reinterpret_cast<ReleaseFeatureFn>(addresses[3]);
    exports_.shutdown1 = reinterpret_cast<ShutdownFn>(addresses[4]);
    return true;
}

std::span<const uint8_t> DlssNrRuntimeAdapter::stockWeightBytes(WeightModel model, Status& status)
{
    const size_t index = static_cast<unsigned>(model) - 1u;
    if (module_ == nullptr || index >= std::size(kWeightResources)) {
        status = Status::InvalidArgument;
        return {};
    }
    uint64_t fSize = 0, fTime = 0;
    const bool haveStamp = readFileStamp(dllPath_, fSize, fTime);
    if (!weightRuntimeChecked_) {
        bool cacheHit = false;
        if (haveStamp) {
            std::lock_guard lock(g_auditedDllCache.mutex);
            if (g_auditedDllCache.path == dllPath_ && g_auditedDllCache.fileSize == fSize && g_auditedDllCache.writeTime == fTime) {
                weightRuntimeModels_ = g_auditedDllCache.modelMask;
                cacheHit = true;
            }
        }
        if (!cacheHit) {
            std::string digest;
            uint64_t bytes = 0;
            if (computeFileSha256(dllPath_, digest, bytes)) {
                for (const auto& profile : kWeightRuntimes) {
                    if (bytes == profile.bytes && digest == profile.digest) {
                        weightRuntimeModels_ = profile.modelMask;
                        break;
                    }
                }
                if (haveStamp && weightRuntimeModels_ != 0) {
                    std::lock_guard lock(g_auditedDllCache.mutex);
                    g_auditedDllCache.path = dllPath_;
                    g_auditedDllCache.fileSize = fSize;
                    g_auditedDllCache.writeTime = fTime;
                    g_auditedDllCache.modelMask = weightRuntimeModels_;
                    g_auditedDllCache.verifiedResourcesMask = 0;
                }
            }
        }
        weightRuntimeChecked_ = true;
    }
    if ((weightRuntimeModels_ & (1u << index)) == 0) {
        status = Status::VersionInfoFailure;
        veyra::log::warn("nr-lab-weights", std::format("resource {} is outside the loaded runtime's audited Model Lab profile",
            kWeightResources[index].name));
        return {};
    }

    auto& weight = stockWeights_[index];
    if (weight.handle == nullptr) {
        const auto& expected = kWeightResources[index];
        const HRSRC resource = FindResourceA(module_, expected.name, MAKEINTRESOURCEA(10));
        const HGLOBAL memory = resource ? LoadResource(module_, resource) : nullptr;
        const auto* data = memory ? static_cast<const uint8_t*>(::LockResource(memory)) : nullptr;
        const size_t bytes = resource ? SizeofResource(module_, resource) : 0;
        bool resVerified = false;
        if (haveStamp) {
            std::lock_guard lock(g_auditedDllCache.mutex);
            if (g_auditedDllCache.path == dllPath_ && g_auditedDllCache.fileSize == fSize &&
                g_auditedDllCache.writeTime == fTime &&
                (g_auditedDllCache.verifiedResourcesMask & (1u << index)) != 0) {
                resVerified = true;
            }
        }
        if (data == nullptr || bytes != expected.bytes ||
            (!resVerified && sha256Hex(data, bytes) != expected.digest)) {
            status = Status::VersionInfoFailure;
            veyra::log::warn("nr-lab-weights", std::format("resource {} did not match its audited size and identity", expected.name));
            return {};
        }
        if (!resVerified && haveStamp) {
            std::lock_guard lock(g_auditedDllCache.mutex);
            if (g_auditedDllCache.path == dllPath_ && g_auditedDllCache.fileSize == fSize && g_auditedDllCache.writeTime == fTime)
                g_auditedDllCache.verifiedResourcesMask |= static_cast<uint8_t>(1u << index);
        }
        weight = {memory, {data, bytes}};
    }
    status = Status::Ok;
    return weight.bytes;
}

bool DlssNrRuntimeAdapter::prepareWeightOverrideHook(Status& status)
{
    if (weightLockSlot_ != nullptr) {
        status = Status::Ok;
        return true;
    }
    if (!shimInstalled_ || initAttempted_ || wasAlreadyMapped_ || module_ == nullptr) {
        status = Status::InvalidArgument;
        return false;
    }
    std::lock_guard lock(g_weightOverrides.mutex);
    if (g_weightOverrides.quarantined ||
        (g_weightOverrides.module != nullptr && g_weightOverrides.module != module_)) {
        status = Status::InvalidArgument;
        return false;
    }
    auto** const slot = FindImportedFunctionSlot(module_, "LockResource");
    if (slot == nullptr || *slot != reinterpret_cast<void*>(&::LockResource)) {
        status = Status::MissingExport;
        return false;
    }
    void* previous = nullptr;
    if (!ExchangeImport(slot, reinterpret_cast<void*>(&SnippetLockWeightResource), previous)) {
        status = Status::DeviceFailure;
        return false;
    }
    g_weightOverrides.module = module_;
    weightLockSlot_ = slot;
    status = Status::Ok;
    return true;
}

bool DlssNrRuntimeAdapter::updateWeightOverrideInPlace(WeightModel model, bool active,
    const InPlaceWeightPatcher& patcher, Status& status)
{
    if (!shimInstalled_ || wasAlreadyMapped_ || module_ == nullptr) {
        status = Status::InvalidArgument;
        return false;
    }
    if (weightLockSlot_ == nullptr) {
        if (initAttempted_ || !prepareWeightOverrideHook(status)) {
            status = Status::InvalidArgument;
            return false;
        }
    }
    const size_t index = static_cast<unsigned>(model) - 1u;
    if (index >= std::size(kWeightResources)) {
        status = Status::InvalidArgument;
        return false;
    }
    if (!active) {
        std::lock_guard lock(g_weightOverrides.mutex);
        if (g_weightOverrides.module == module_) {
            g_weightOverrides.slots[index].active = false;
        }
        status = Status::Ok;
        return true;
    }
    if (!patcher) {
        status = Status::InvalidArgument;
        return false;
    }
    const auto stock = stockWeightBytes(model, status);
    if (stock.empty()) return false;

    std::lock_guard lock(g_weightOverrides.mutex);
    if (g_weightOverrides.quarantined || g_weightOverrides.module != module_) {
        status = Status::InvalidArgument;
        return false;
    }
    auto& slot = g_weightOverrides.slots[index];
    if (!slot.bytes || slot.size != stock.size()) {
        WeightPages privateBytes(static_cast<uint8_t*>(
            VirtualAlloc(nullptr, stock.size(), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)));
        if (!privateBytes) {
            status = Status::DeviceFailure;
            veyra::log::error("nr-lab-weights", "could not allocate private weight pages");
            return false;
        }
        slot.bytes = std::move(privateBytes);
        slot.size = stock.size();
        slot.initialized = false;
    } else {
        DWORD oldProtection = 0;
        if (!VirtualProtect(slot.bytes.get(), slot.size, PAGE_READWRITE, &oldProtection)) {
            status = Status::DeviceFailure;
            veyra::log::error("nr-lab-weights", "could not unlock private weight pages for delta patch");
            return false;
        }
    }
    const bool patched = patcher(slot.bytes.get(), stock, slot.initialized);
    DWORD oldProtection = 0;
    const bool protectedRo = VirtualProtect(slot.bytes.get(), slot.size, PAGE_READONLY, &oldProtection) != FALSE;
    if (!patched || !protectedRo) {
        slot.initialized = false;
        slot.active = false;
        status = Status::DeviceFailure;
        veyra::log::error("nr-lab-weights", "in-place weight patch or read-only protection failed");
        return false;
    }
    slot.stockHandle = stockWeights_[index].handle;
    slot.initialized = true;
    slot.active = true;
    status = Status::Ok;
    return true;
}

bool DlssNrRuntimeAdapter::installWeightOverride(WeightModel model,
    std::shared_ptr<const std::vector<uint8_t>> bytes, Status& status)
{
    if (!shimInstalled_ || initAttempted_ || wasAlreadyMapped_ || !bytes) {
        status = Status::InvalidArgument;
        veyra::log::warn("nr-lab-weights", "override requires an exclusively loaded adapter before snippet initialization");
        return false;
    }
    const auto stock = stockWeightBytes(model, status);
    if (stock.empty()) return false;
    // Both resource containers begin with their u64 length. The editor is
    // responsible for validating record metadata and numeric tensor contents.
    if (stock.size() != bytes->size() || std::memcmp(bytes->data(), stock.data(), sizeof(uint64_t)) != 0) {
        status = Status::InvalidArgument;
        veyra::log::warn("nr-lab-weights", "replacement resource length does not match the selected model");
        return false;
    }

    const size_t index = static_cast<unsigned>(model) - 1u;
    std::lock_guard lock(g_weightOverrides.mutex);
    if (g_weightOverrides.quarantined
        || (g_weightOverrides.module != nullptr && g_weightOverrides.module != module_)
        || g_weightOverrides.slots[index].stockHandle != nullptr) {
        status = Status::InvalidArgument;
        veyra::log::warn("nr-lab-weights", "weight resource is already owned or the previous session has not detached");
        return false;
    }
    WeightPages privateBytes(static_cast<uint8_t*>(
        VirtualAlloc(nullptr, stock.size(), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)));
    if (!privateBytes) {
        status = Status::DeviceFailure;
        veyra::log::error("nr-lab-weights", "could not allocate private weight pages");
        return false;
    }
    std::memcpy(privateBytes.get(), bytes->data(), stock.size());
    DWORD oldProtection = 0;
    if (!VirtualProtect(privateBytes.get(), stock.size(), PAGE_READONLY, &oldProtection)) {
        status = Status::DeviceFailure;
        veyra::log::error("nr-lab-weights", "could not make private weight pages read-only");
        return false;
    }
    if (weightLockSlot_ == nullptr) {
        auto** const slot = FindImportedFunctionSlot(module_, "LockResource");
        if (slot == nullptr || *slot != reinterpret_cast<void*>(&::LockResource)) {
            status = Status::MissingExport;
            veyra::log::warn("nr-lab-weights", "runtime LockResource import does not point to the Windows entry");
            return false;
        }
        void* previous = nullptr;
        if (!ExchangeImport(slot, reinterpret_cast<void*>(&SnippetLockWeightResource), previous)) {
            status = Status::DeviceFailure;
            veyra::log::error("nr-lab-weights", "could not install private resource replacement");
            return false;
        }
        g_weightOverrides.module = module_;
        weightLockSlot_ = slot;
    }
    g_weightOverrides.slots[index] = {stockWeights_[index].handle, std::move(privateBytes), stock.size(), true, true, 0};
    status = Status::Ok;
    veyra::log::info("nr-lab-weights", std::format("resource={} installed=1 readOnly=1 bytes={}",
        kWeightResources[index].name, stock.size()));
    return true;
}

uint64_t DlssNrRuntimeAdapter::weightOverrideReads(WeightModel model) const
{
    const size_t index = static_cast<unsigned>(model) - 1u;
    if (!weightLockSlot_ || index >= std::size(kWeightResources)) return 0;
    std::lock_guard lock(g_weightOverrides.mutex);
    return g_weightOverrides.module == module_ ? g_weightOverrides.slots[index].reads : 0;
}

bool DlssNrRuntimeAdapter::installCallerCompatibility(Status& status)
{
    if (module_ == nullptr) {
        status = Status::InvalidArgument;
        veyra::log::error("ngx", "caller-compat: snippet not loaded");
        return false;
    }
    if (shimInstalled_) {
        status = Status::InvalidArgument;
        veyra::log::error("ngx", "caller-compat: shim already installed by this session");
        return false;
    }
    if (g_shimOwnerActive) {
        status = Status::InvalidArgument;
        veyra::log::error("ngx", "caller-compat: another adapter session already owns the IAT slot");
        return false;
    }

    void** slot = FindImportedFunctionSlot(module_, "GetModuleFileNameW");
    if (slot == nullptr) {
        status = Status::MissingExport;
        veyra::log::error("ngx", "caller-compat: no GetModuleFileNameW import slot found in snippet IAT; refusing wider hooks");
        return false;
    }

    originalGetModuleFileNameW_ = *slot;
    if (originalGetModuleFileNameW_ == nullptr) {
        status = Status::MissingExport;
        veyra::log::error("ngx", "caller-compat: IAT slot is null before install");
        return false;
    }

    g_realGetModuleFileNameW = reinterpret_cast<GetModuleFileNameWFn>(originalGetModuleFileNameW_);
    g_callerModule = nullptr;
    g_shimOwnerActive = true;
    iatSlot_ = slot;

    DWORD oldProtect = 0;
    if (VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &oldProtect) == FALSE) {
        status = Status::DeviceFailure;
        veyra::log::error("ngx", std::format("caller-compat: VirtualProtect failed lastError={}", GetLastError()));
        g_shimOwnerActive = false;
        iatSlot_ = nullptr;
        return false;
    }

    InterlockedExchangePointer(slot, reinterpret_cast<void*>(&SnippetGetModuleFileNameW));

    DWORD restoredProtect = 0;
    if (VirtualProtect(slot, sizeof(void*), oldProtect, &restoredProtect) == FALSE) {
        status = Status::DeviceFailure;
        veyra::log::error("ngx", std::format("caller-compat: VirtualProtect restore failed lastError={}", GetLastError()));
    }
    FlushInstructionCache(GetCurrentProcess(), slot, sizeof(void*));

    shimInstalled_ = true;
    veyra::log::info("ngx", std::format("caller-compat: shim installed slot=0x{:016X} original=0x{:016X} (LOCAL EXPERIMENTAL ONLY)",
        reinterpret_cast<uintptr_t>(iatSlot_), reinterpret_cast<uintptr_t>(originalGetModuleFileNameW_)));
    return true;
}

void DlssNrRuntimeAdapter::restoreCallerCompatibility()
{
    if (!shimInstalled_ || iatSlot_ == nullptr) {
        return;
    }

    DWORD oldProtect = 0;
    if (VirtualProtect(iatSlot_, sizeof(void*), PAGE_READWRITE, &oldProtect) != FALSE) {
        InterlockedExchangePointer(iatSlot_, originalGetModuleFileNameW_);
        DWORD restoredProtect = 0;
        (void)VirtualProtect(iatSlot_, sizeof(void*), oldProtect, &restoredProtect);
        FlushInstructionCache(GetCurrentProcess(), iatSlot_, sizeof(void*));
    }

    const bool restoredCorrectly = *iatSlot_ == originalGetModuleFileNameW_;
    if (!restoredCorrectly) {
        veyra::log::error("ngx", std::format("caller-compat: IAT slot not restored to original actual=0x{:016X} expected=0x{:016X}",
            reinterpret_cast<uintptr_t>(*iatSlot_), reinterpret_cast<uintptr_t>(originalGetModuleFileNameW_)));
    }
    else {
        veyra::log::info("ngx", "caller-compat: IAT slot restored to original function");
    }

    g_shimOwnerActive = false;
    g_callerModule = nullptr;
    g_realGetModuleFileNameW = nullptr;
    iatSlot_ = nullptr;
    originalGetModuleFileNameW_ = nullptr;
    shimInstalled_ = false;
}

bool DlssNrRuntimeAdapter::installAmpereCompatibility(ID3D12Device* device, Status& status)
{
    if(!module_||!shimInstalled_||!device||archLookupSlot_||g_ampere.nvapi){status=Status::InvalidArgument;return false;}
    // Read the loaded runtime's fixed version from its own resource (no version.lib).
    uint32_t versionMs=0,versionLs=0;
    if(HRSRC info=FindResourceW(module_,MAKEINTRESOURCEW(1),MAKEINTRESOURCEW(16))){
        const auto size=SizeofResource(module_,info);
        const auto* bytes=static_cast<const uint8_t*>(LockResource(LoadResource(module_,info)));
        for(DWORD at=0;bytes&&at+52<=size;at+=4){
            uint32_t signature=0;std::memcpy(&signature,bytes+at,4);
            if(signature!=0xFEEF04BDu)continue;
            std::memcpy(&versionMs,bytes+at+8,4);std::memcpy(&versionLs,bytes+at+12,4);break;
        }
    }
    veyra::log::info("nr-ampere",std::format("runtime version {}.{}.{}.{}",versionMs>>16,versionMs&0xFFFFu,versionLs>>16,versionLs&0xFFFFu));
    if(versionMs&&!nrRuntimeNeedsAmpereRewrite(versionMs,versionLs)){
        veyra::log::info("nr-ampere","runtime selects its own RTX30 route; architecture rewrite not installed");
        return true;
    }
    auto fail=[&](const char* reason){veyra::log::error("nr-ampere",reason);ClearAmpereContext();status=Status::DeviceFailure;return false;};
    g_ampere.nvapi=processNvapi();
    if(!g_ampere.nvapi)return fail("system NVAPI unavailable");
    g_ampere.query=reinterpret_cast<QueryNvApi>(GetProcAddress(g_ampere.nvapi,"nvapi_QueryInterface"));
    if(!g_ampere.query)return fail("NVAPI query entry missing");
    const auto init=reinterpret_cast<int(__cdecl*)()>(g_ampere.query(0x0150E828u));
    const auto enumerate=reinterpret_cast<int(__cdecl*)(void**,unsigned*)>(g_ampere.query(0x48B3EA59u));
    const auto getLogical=reinterpret_cast<int(__cdecl*)(void*,LogicalGpuData*)>(g_ampere.query(0x842B066Eu));
    g_ampere.getArch=reinterpret_cast<GetNvArch>(g_ampere.query(kArchQuery));
    if(!init||!enumerate||!getLogical||!g_ampere.getArch)return fail("required NVAPI adapter/architecture query missing");
    const int initResult=init();
    if(initResult!=0){veyra::log::error("nr-ampere",std::format("NvAPI_Initialize={}",initResult));return fail("NVAPI initialization failed");}
    void* logical[64]{};unsigned count=0;
    const int enumResult=enumerate(logical,&count);
    if(enumResult!=0||count>64){veyra::log::error("nr-ampere",std::format("EnumLogicalGPUs={} count={}",enumResult,count));return fail("GPU enumeration failed");}
    const LUID target=device->GetAdapterLuid();
    for(unsigned i=0;i<count;++i){
        LUID luid{};LogicalGpuData data{};data.version=sizeof(data)|(1u<<16);data.osAdapterId=&luid;
        const int result=getLogical(logical[i],&data);
        if(result!=0){veyra::log::warn("nr-ampere",std::format("GetLogicalGpuInfo={}",result));continue;}
        if(luid.LowPart!=target.LowPart||luid.HighPart!=target.HighPart)continue;
        if(data.physicalGpuCount==0||data.physicalGpuCount>64)return fail("invalid selected physical GPU count");
        g_ampere.count=data.physicalGpuCount;
        for(unsigned j=0;j<data.physicalGpuCount;++j){
            g_ampere.selected[j]=data.physicalGpuHandles[j];
            NvArchInfo arch{sizeof(NvArchInfo)|(1u<<16),0,0,0};
            const int resultArch=g_ampere.getArch(g_ampere.selected[j],&arch);
            veyra::log::info("nr-ampere",std::format("selected LUID={:X}:{:X} archResult={} architecture=0x{:X} rewrite={}",target.HighPart,target.LowPart,resultArch,arch.architecture,(arch.architecture&0xFFFFFFF0u)==0x170u));
            if(resultArch!=0)return fail("selected adapter architecture unavailable");
            const unsigned family=arch.architecture&0xFFFFFFF0u;
            if(family!=0x170u&&family!=0x190u&&family<0x1A0u)return fail("this experimental route requires RTX30 or newer; RTX20 is unverified");
        }
        break;
    }
    if(!g_ampere.count)return fail("cannot match NVAPI adapter to selected D3D12 LUID");
    auto slot=FindImportedFunctionSlot(module_,"GetProcAddress");
    if(!slot)return fail("NR GetProcAddress import missing; refusing wider driver hooks");
    g_ampere.getProc=reinterpret_cast<decltype(&GetProcAddress)>(*slot);
    g_ampere.lookups=0;g_ampere.queries=0;g_ampere.rewrites=0;
    if(!ExchangeImport(slot,reinterpret_cast<void*>(&AmpereGetProc),originalGetProcAddress_))return fail("NR import install failed and rolled back");
    archLookupSlot_=slot;
    veyra::log::info("nr-ampere","scoped NR NVAPI lookup installed; system entry point unchanged");
    return true;
}

bool DlssNrRuntimeAdapter::verifyAmpereCompatibilityForTest()
{
    if(!archLookupSlot_)return false;
    auto lookup=reinterpret_cast<decltype(&GetProcAddress)>(*archLookupSlot_);
    auto query=reinterpret_cast<QueryNvApi>(lookup(g_ampere.nvapi,"nvapi_QueryInterface"));
    auto arch=reinterpret_cast<GetNvArch>(query(kArchQuery));
    if(arch==g_ampere.getArch||query(0x0150E828u)!=g_ampere.query(0x0150E828u))return false;
    for(unsigned i=0;i<g_ampere.count;++i){
        NvArchInfo original{sizeof(NvArchInfo)|(1u<<16),0,0,0},scoped=original;
        if(g_ampere.getArch(g_ampere.selected[i],&original)!=0||arch(g_ampere.selected[i],&scoped)!=0)return false;
        auto expected=original;if((expected.architecture&0xFFFFFFF0u)==0x170u)expected.architecture=0x1B0u;
        if(std::memcmp(&expected,&scoped,sizeof(expected))!=0)return false;
    }
    return reinterpret_cast<GetNvArch>(g_ampere.query(kArchQuery))==g_ampere.getArch;
}

void DlssNrRuntimeAdapter::unload()
{
    const bool wasLoaded = module_ != nullptr;
    if (wasLoaded) veyra::log::info("ngx", "nr-adapter: unload begin");
    const bool hadWeightOverrides = weightLockSlot_ != nullptr;
    if (hadWeightOverrides) {
        void* previous = nullptr;
        const bool restored = ExchangeImport(weightLockSlot_, reinterpret_cast<void*>(&::LockResource), previous);
        veyra::log::info("nr-lab-weights", std::format("restore={} readsA={} readsB={}",
            restored, weightOverrideReads(WeightModel::A), weightOverrideReads(WeightModel::B)));
        weightLockSlot_ = nullptr;
    }
    const bool hadAmpere=archLookupSlot_!=nullptr;
    if(hadAmpere){
        void* previous=nullptr;
        const bool restored=ExchangeImport(archLookupSlot_,originalGetProcAddress_,previous);
        veyra::log::info("nr-ampere",std::format("restore={} lookups={} queries={} rewrites={}",restored,g_ampere.lookups.load(),g_ampere.queries.load(),g_ampere.rewrites.load()));
        archLookupSlot_=nullptr;originalGetProcAddress_=nullptr;
    }
    if (shimInstalled_) {
        restoreCallerCompatibility();
    }
    if (module_ != nullptr) {
        // Reverse order: IAT restored above, then free the snippet module.
        const HMODULE mapping = module_;
        const bool released = FreeLibrary(module_) != FALSE;
        module_ = nullptr;
        if (hadWeightOverrides) {
            HMODULE stillMapped = nullptr;
            const bool retained = GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(mapping), &stillMapped)
                && stillMapped == mapping;
            std::lock_guard lock(g_weightOverrides.mutex);
            if (!released || retained) {
                // A remaining reference can keep vendor state or a borrowed
                // resource pointer alive. Retain the buffers until process exit.
                g_weightOverrides.quarantined = true;
                veyra::log::error("nr-lab-weights", "edited module did not detach; private resources retained until restart");
            } else {
                g_weightOverrides.slots = {};
                g_weightOverrides.module = nullptr;
            }
        }
        veyra::log::info("ngx", "nr-adapter: snippet module freed");
    }
    if(hadAmpere)ClearAmpereContext();
    exports_ = Exports{};
    stockWeights_ = {};
    weightRuntimeChecked_ = false;
    weightRuntimeModels_ = 0;
    wasAlreadyMapped_ = initAttempted_ = false;
    if (wasLoaded) veyra::log::info("ngx", "nr-adapter: unload complete (system NVAPI retained)");
}

} // namespace veyra::ngx
