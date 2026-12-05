#include "veyra/ngx/AnrProvider.h"
namespace veyra::ngx {
struct AnrProvider::Impl {};
AnrProvider::AnrProvider() = default;
AnrProvider::~AnrProvider() = default;
std::filesystem::path AnrProvider::downloadRoot() { return {}; }
bool AnrProvider::downloadUpdateAvailable() { return false; }
std::wstring AnrProvider::directory(const std::wstring&) { return {}; }
bool AnrProvider::available(const std::wstring&) { return false; }
bool AnrProvider::open(ID3D12Device*, const std::wstring&, unsigned&) { return false; }
NVSDK_NGX_Parameter* AnrProvider::parameters() { return nullptr; }
NVSDK_NGX_Result AnrProvider::create(ID3D12GraphicsCommandList*, NVSDK_NGX_Feature, NVSDK_NGX_Parameter*, NVSDK_NGX_Handle**) { return NVSDK_NGX_Result_FAIL_FeatureNotSupported; }
NVSDK_NGX_Result AnrProvider::evaluate(ID3D12GraphicsCommandList*, const NVSDK_NGX_Handle*, NVSDK_NGX_Parameter*) { return NVSDK_NGX_Result_FAIL_FeatureNotSupported; }
NVSDK_NGX_Result AnrProvider::release(NVSDK_NGX_Handle*) { return NVSDK_NGX_Result_Success; }
}
