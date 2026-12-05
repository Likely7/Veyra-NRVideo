#pragma once
#include <nvsdk_ngx.h>
#include <filesystem>
#include <memory>
#include <string>

namespace veyra::ngx {
// Independent, unmodified ANR DLL. Never registered with NVIDIA's NGX core.
// This host adapter is Veyra code; no upstream implementation is copied.
class AnrProvider {
public:
    static constexpr char downloadVersion[] = "FG-V.B20";
    static std::filesystem::path downloadRoot() { return {}; }
    static bool downloadUpdateAvailable() { return false; }
    static std::wstring directory(const std::wstring&) { return {}; }
    static bool available(const std::wstring&) { return false; }
    bool open(ID3D12Device*, const std::wstring&, unsigned&) { return false; }
    NVSDK_NGX_Parameter* parameters() { return nullptr; }
    NVSDK_NGX_Result create(ID3D12GraphicsCommandList*, NVSDK_NGX_Feature, NVSDK_NGX_Parameter*, NVSDK_NGX_Handle**) { return NVSDK_NGX_Result_FAIL_FeatureNotSupported; }
    NVSDK_NGX_Result evaluate(ID3D12GraphicsCommandList*, const NVSDK_NGX_Handle*, NVSDK_NGX_Parameter*) { return NVSDK_NGX_Result_FAIL_FeatureNotSupported; }
    NVSDK_NGX_Result release(NVSDK_NGX_Handle*) { return NVSDK_NGX_Result_Success; }
};
}
