#pragma once

#include <d3d12.h>
#include <nvsdk_ngx.h>

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "veyra/Result.h"

namespace veyra::ngx {

// Local-only experimental adapter for the signed DLSSNR snippet
// (Playbook section 8). This is the ONLY translation unit in the project that
// knows: Feature ID 18, the signed snippet application ID, the DLL export
// signatures, the caller-name compatibility shim, and the local runtime path
// convention. It is compiled only when VEYRA_ENABLE_EXPERIMENTAL_DLSSNR is ON
// and is local experimental only.
class DlssNrRuntimeAdapter {
public:
    using InitExtFn = NVSDK_NGX_Result(NVSDK_CONV*)(
        unsigned long long,
        const wchar_t*,
        ID3D12Device*,
        NVSDK_NGX_Version,
        const NVSDK_NGX_Parameter*);
    using CreateFeatureFn = NVSDK_NGX_Result(NVSDK_CONV*)(
        ID3D12GraphicsCommandList*,
        NVSDK_NGX_Feature,
        NVSDK_NGX_Parameter*,
        NVSDK_NGX_Handle**);
    using EvaluateFeatureFn = NVSDK_NGX_Result(NVSDK_CONV*)(
        ID3D12GraphicsCommandList*,
        const NVSDK_NGX_Handle*,
        const NVSDK_NGX_Parameter*,
        PFN_NVSDK_NGX_ProgressCallback);
    using ReleaseFeatureFn = NVSDK_NGX_Result(NVSDK_CONV*)(NVSDK_NGX_Handle*);
    using ShutdownFn = NVSDK_NGX_Result(NVSDK_CONV*)(ID3D12Device*);

    struct Exports {
        InitExtFn initExt = nullptr;
        CreateFeatureFn createFeature = nullptr;
        EvaluateFeatureFn evaluateFeature = nullptr;
        ReleaseFeatureFn releaseFeature = nullptr;
        ShutdownFn shutdown1 = nullptr;
    };

    // Feature ID and signed-snippet application ID from the verified call
    // contract; the App ID is NOT the Veyra NGX Project ID.
    static constexpr NVSDK_NGX_Feature kFeatureId = static_cast<NVSDK_NGX_Feature>(18);
    static constexpr unsigned long long kSignedSnippetAppId = 0x0876232Cull;

    DlssNrRuntimeAdapter() = default;
    ~DlssNrRuntimeAdapter() = default;

    DlssNrRuntimeAdapter(const DlssNrRuntimeAdapter&) = delete;
    DlssNrRuntimeAdapter& operator=(const DlssNrRuntimeAdapter&) = delete;

    // Canonicalizes `runtimeDir`, loads nvngx_dlssnr.dll from it with
    // restricted search flags and resolves all five exports (fail-closed on
    // any missing one). The caller must have verified the file identity
    // beforehand (veyra_base FileIdentity).
    bool load(const std::wstring&, Status&) { return false; }

    // Caller-name compatibility shim on the snippet's GetModuleFileNameW IAT
    // slot (Playbook 8.3). Exactly one adapter session may own the slot.
    // P1.3 implements install/restore; load() alone never touches the IAT.
    bool installCallerCompatibility(Status&) { return false; }
    bool installAmpereCompatibility(ID3D12Device*, Status&) { return false; }
    bool verifyAmpereCompatibilityForTest() { return false; }
    // Model Lab uses immutable, equal-size replacements for audited PE weight
    // resources, only for the lifetime of this adapter's snippet session.
    enum class WeightModel : uint8_t { A = 1, B = 2 };
    // Borrowed from the loaded module; consume before unloading the adapter.
    std::span<const uint8_t> stockWeightBytes(WeightModel, Status&) { return {}; }
    // Install after load/caller compatibility and before InitExt. Each selected
    // model may have one payload. Different settings require a new session.
    bool installWeightOverride(WeightModel, std::shared_ptr<const std::vector<uint8_t>>, Status&) { return false; }
    // Prepare the LockResource IAT hook before InitExt so live Model Lab updates
    // can hot-swap weights in-place between ReleaseFeature and CreateFeature
    // without unloading the DLL or rebuilding SR/VFG/NVOF.
    bool prepareWeightOverrideHook(Status&) { return false; }
    bool weightOverrideHookInstalled() const { return weightLockSlot_ != nullptr; }
    using InPlaceWeightPatcher = std::function<bool(uint8_t* dst, std::span<const uint8_t> stock, bool dstInitialized)>;
    bool updateWeightOverrideInPlace(WeightModel, bool, const InPlaceWeightPatcher&, Status&) { return false; }
    uint64_t weightOverrideReads(WeightModel) const { return 0; }

    void restoreCallerCompatibility() {}
    bool callerCompatibilityInstalled() const { return shimInstalled_; }

    // Reverse-order teardown: restores the IAT shim if installed, then frees
    // the snippet module. Safe to call after partial initialization.
    void unload() {}

    bool loaded() const { return module_ != nullptr; }
    const Exports& exports() const { return exports_; }
    HMODULE module() const { return module_; }
    const std::wstring& dllPath() const { return dllPath_; }

    // Test hooks for the --shim-test battery (P1.3). Callers must install the
    // shim first; the hooks invoke the installed shim function directly.
    static DWORD WINAPI testShimGetModuleFileNameW(HMODULE, LPWSTR, DWORD) { return 0; }
    static HMODULE testCallerModule() { return nullptr; }

    // --- SEH-guarded snippet calls (Playbook 7.2/8.4). Each writes the raw
    // result and the SEH code (0 when none); returns false only on SEH.
    bool snippetInitExt(ID3D12Device*, const std::wstring&, uint64_t& result, uint32_t& sehCode) { result = 0; sehCode = 0; return false; }
    bool snippetCreateFeature(ID3D12GraphicsCommandList*, NVSDK_NGX_Parameter*, NVSDK_NGX_Handle**, uint64_t& result, uint32_t& sehCode) { result = 0; sehCode = 0; return false; }
    bool snippetEvaluateFeature(ID3D12GraphicsCommandList*, const NVSDK_NGX_Handle*, const NVSDK_NGX_Parameter*, uint64_t& result, uint32_t& sehCode) { result = 0; sehCode = 0; return false; }
    bool snippetReleaseFeature(NVSDK_NGX_Handle*, uint64_t& result, uint32_t& sehCode) { result = 0; sehCode = 0; return false; }
    bool snippetShutdown1(ID3D12Device*, uint64_t& result, uint32_t& sehCode) { result = 0; sehCode = 0; return false; }

    // Feature-18 scaling ratio callback: sets DLSSNR.ScalingRatio to 1.0 and
    // reports success (same-resolution, non-upscaling V1 contract).
    static NVSDK_NGX_Result NVSDK_CONV scalingRatioCallback(NVSDK_NGX_Parameter*) { return NVSDK_NGX_Result_Success; }

private:
    HMODULE module_ = nullptr;
    Exports exports_{};
    std::wstring dllPath_;

    struct StockWeight {
        HGLOBAL handle = nullptr;
        std::span<const uint8_t> bytes;
    };
    std::array<StockWeight, 2> stockWeights_{};
    bool weightRuntimeChecked_ = false;
    unsigned weightRuntimeModels_ = 0;
    bool wasAlreadyMapped_ = false;
    bool initAttempted_ = false;
    void** weightLockSlot_ = nullptr;

    // Shim state (owned by this adapter session only).
    bool shimInstalled_ = false;
    void** iatSlot_ = nullptr;
    void* originalGetModuleFileNameW_ = nullptr;
    void** archLookupSlot_ = nullptr;
    void* originalGetProcAddress_ = nullptr;
};

} // namespace veyra::ngx
