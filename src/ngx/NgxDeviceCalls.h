#pragma once

#include <d3d12.h>
#include <nvsdk_ngx.h>
#include <cstdint>

namespace veyra::ngx::detail {

// Keep the exception code separate from SDK failures. A driver exception can
// leave ownership of the device session uncertain even when the call returns.
NVSDK_NGX_Result CallInitWithProjectId(const char* projectId, NVSDK_NGX_EngineType engineType,
    const char* engineVersion, const wchar_t* applicationDataPath, ID3D12Device* device,
    const NVSDK_NGX_FeatureCommonInfo* featureInfo, NVSDK_NGX_Version sdkVersion, uint32_t& sehCode);
NVSDK_NGX_Result CallShutdown1(ID3D12Device* device, uint32_t& sehCode);

} // namespace veyra::ngx::detail
