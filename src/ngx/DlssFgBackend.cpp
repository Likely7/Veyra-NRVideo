#include "veyra/ngx/DlssFgBackend.h"
#include "veyra/ngx/AnrProvider.h"
namespace veyra::ngx {
DlssFgBackend::DlssFgBackend() = default;
DlssFgBackend::~DlssFgBackend() = default;
bool DlssFgBackend::openAnr(ID3D12Device*, const std::wstring&, unsigned&) { return false; }
bool DlssFgBackend::create(ID3D12GraphicsCommandList*, NVSDK_NGX_Parameter*, const CreateDesc&, Status&) { return false; }
bool DlssFgBackend::queryCapability(NgxCoreHost&, Capability&, Status&) { return false; }
bool DlssFgBackend::create(NgxCoreHost&, ID3D12GraphicsCommandList*, NVSDK_NGX_Parameter*, const CreateDesc&, Status&) { return false; }
bool DlssFgBackend::release() { return true; }
bool DlssFgBackend::evaluate(ID3D12GraphicsCommandList*, NVSDK_NGX_Parameter*, const EvalDesc&, Status&) { return false; }
}
