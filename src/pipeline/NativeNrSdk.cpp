#include "NativeNrSdk.h"
#include "../ngx/NgxDeviceCalls.h"
#include "veyra/pipeline/NrInstance.h"
#include "veyra/ngx/NgxCoreCache.h"
#include "veyra/ngx/DlssNrParameters.h"
#include <nvsdk_ngx_defs_dlssnr.h>
#include <algorithm>
#include <array>

namespace veyra::ngx {
namespace p = dlssnr;
using pipeline::NrInstance;

NativeNrSdk::~NativeNrSdk() { shutdown(); }

NVSDK_NGX_Result NativeNrSdk::start(ID3D12Device* device, const std::filesystem::path& dllDirectory,
                                    const std::filesystem::path& cacheDirectory, const char* projectId,
                                    const char* projectVersion) {
    if (device_ || !device || !projectId || !*projectId || !projectVersion || !*projectVersion ||
        !dllDirectory.is_absolute() || !cacheDirectory.is_absolute())
        return NVSDK_NGX_Result_FAIL_InvalidParameter;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(dllDirectory / L"nvngx_dlssnr.dll", ec))
        return NVSDK_NGX_Result_FAIL_FeatureNotFound;
    std::filesystem::create_directories(cacheDirectory, ec);
    if (ec) return NVSDK_NGX_Result_FAIL_PlatformError;
    runtimeDir_ = dllDirectory;
    cacheDir_ = cacheDirectory;
    search_[0] = runtimeDir_.c_str();
    common_.PathListInfo = {search_, 1};
    if (!NgxCoreCache::reserveDevice(device, NgxCoreCache::DeviceSession::NativeNr))
        return NVSDK_NGX_Result_FAIL_FeatureAlreadyExists;
    uint32_t sehCode = 0;
    auto result = detail::CallInitWithProjectId(projectId, NVSDK_NGX_ENGINE_TYPE_CUSTOM,
        projectVersion, cacheDir_.c_str(), device, &common_, NVSDK_NGX_Version_API, sehCode);
    if (NVSDK_NGX_FAILED(result)) {
        if (!sehCode) NgxCoreCache::releaseDevice(device, NgxCoreCache::DeviceSession::NativeNr);
        return result;
    }
    device_ = device;
    result = NVSDK_NGX_D3D12_GetCapabilityParameters(&capabilities_);
    int available = 0;
    if (NVSDK_NGX_SUCCEED(result))
        result = NVSDK_NGX_Parameter_GetI(capabilities_, NVSDK_NGX_Parameter_DLSSNR_Available, &available);
    if (NVSDK_NGX_SUCCEED(result) && !available) result = NVSDK_NGX_Result_FAIL_FeatureNotSupported;
    if (NVSDK_NGX_FAILED(result)) shutdown();
    return result;
}

NVSDK_NGX_Result NativeNrSdk::create(ID3D12GraphicsCommandList* list, NrInstance& layer, unsigned preset) {
    if (!device_ || !capabilities_) return NVSDK_NGX_Result_FAIL_NotInitialized;
    if (!list || !layer.created() || layer.handle() || layer.parameters() ||
        preset > NVSDK_NGX_DLSSNR_Hint_Render_Preset_G) return NVSDK_NGX_Result_FAIL_InvalidParameter;
    layers_.reserve(layers_.size()+1);
    NVSDK_NGX_Parameter* params = nullptr;
    auto result = NVSDK_NGX_D3D12_AllocateParameters(&params);
    if (NVSDK_NGX_FAILED(result)) return result;
    for (auto k : {p::kWidth,p::kInputWidth,p::kOutputWidth,p::kOutputDotWidth,p::kStdWidth})
        NVSDK_NGX_Parameter_SetUI(params,k,layer.width());
    for (auto k : {p::kHeight,p::kInputHeight,p::kOutputHeight,p::kOutputDotHeight,p::kStdHeight})
        NVSDK_NGX_Parameter_SetUI(params,k,layer.height());
    NVSDK_NGX_Parameter_SetUI(params,p::kUpscaling,0);
    NVSDK_NGX_Parameter_SetF(params,p::kScale,1);
    NVSDK_NGX_Parameter_SetF(params,p::kScalingRatio,1);
    NVSDK_NGX_Parameter_SetI(params,p::kHintRenderPreset,preset);
    NVSDK_NGX_Parameter_SetI(params,p::kPerfQualityValue,1);
    NVSDK_NGX_Parameter_SetUI(params,p::kCreationNodeMask,1);
    NVSDK_NGX_Parameter_SetUI(params,p::kVisibilityNodeMask,1);
    NVSDK_NGX_Handle* handle = nullptr;
    result = NVSDK_NGX_D3D12_CreateFeature(list, NVSDK_NGX_Feature_DLSSNR, params, &handle);
    if (NVSDK_NGX_FAILED(result) || !handle) {
        if (handle) NVSDK_NGX_D3D12_ReleaseFeature(handle);
        NVSDK_NGX_D3D12_DestroyParameters(params);
        return NVSDK_NGX_FAILED(result) ? result : NVSDK_NGX_Result_FAIL_UnableToInitializeFeature;
    }
    layer.setHandle(handle);
    layer.setParameters(params);
    layers_.push_back(&layer);
    std::array<wchar_t,32768> modulePath{};
    const HMODULE module = GetModuleHandleW(L"nvngx_dlssnr.dll");
    const DWORD len = module ? GetModuleFileNameW(module,modulePath.data(),DWORD(modulePath.size())) : 0;
    std::error_code error;
    if (!len || len>=modulePath.size() ||
        !std::filesystem::equivalent(modulePath.data(),runtimeDir_/L"nvngx_dlssnr.dll",error)) {
        // The create may have recorded work. The caller must retire that list
        // before closing the session, even when this identity check fails.
        return NVSDK_NGX_Result_FAIL_PlatformError;
    }
    loaded_ = modulePath.data();
    return NVSDK_NGX_Result_Success;
}

NVSDK_NGX_Result NativeNrSdk::evaluate(ID3D12GraphicsCommandList* list, NrInstance& layer) {
    if (!list || !layer.handle() || !layer.parameters() || loaded_.empty() ||
        std::find(layers_.begin(), layers_.end(), &layer) == layers_.end())
        return NVSDK_NGX_Result_FAIL_InvalidParameter;
    // The graph already populated the public NGX parameter block for this layer.
    return NVSDK_NGX_D3D12_EvaluateFeature(list, layer.handle(), layer.parameters(), nullptr);
}

NVSDK_NGX_Result NativeNrSdk::release(NrInstance& layer) {
    auto it = std::find(layers_.begin(),layers_.end(),&layer);
    if (it==layers_.end()) return NVSDK_NGX_Result_FAIL_InvalidParameter;
    if (layer.handle()) {
        auto result = NVSDK_NGX_D3D12_ReleaseFeature(layer.handle());
        if (NVSDK_NGX_FAILED(result)) return result;
        layer.setHandle(nullptr);
    }
    if (layer.parameters()) {
        auto result = NVSDK_NGX_D3D12_DestroyParameters(layer.parameters());
        if (NVSDK_NGX_FAILED(result)) return result;
        layer.setParameters(nullptr);
    }
    layer.historyValid = false;
    layers_.erase(it);
    return NVSDK_NGX_Result_Success;
}

NVSDK_NGX_Result NativeNrSdk::shutdown() {
    while (!layers_.empty()) {
        auto result = release(*layers_.back());
        if (NVSDK_NGX_FAILED(result)) return result;
    }
    if (capabilities_) {
        auto result = NVSDK_NGX_D3D12_DestroyParameters(capabilities_);
        if (NVSDK_NGX_FAILED(result)) return result;
        capabilities_ = nullptr;
    }
    if (device_) {
        uint32_t sehCode = 0;
        auto result = detail::CallShutdown1(device_.Get(), sehCode);
        if (sehCode) device_.Reset(); // The reservation survives until the device is destroyed.
        if (NVSDK_NGX_FAILED(result)) return result;
        const bool released = NgxCoreCache::releaseDevice(device_.Get(), NgxCoreCache::DeviceSession::NativeNr);
        device_.Reset();
        if (!released) return NVSDK_NGX_Result_FAIL_PlatformError;
    }
    loaded_.clear();
    return NVSDK_NGX_Result_Success;
}
}
