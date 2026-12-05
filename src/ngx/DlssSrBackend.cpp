#include "veyra/ngx/DlssSrBackend.h"
namespace veyra::ngx {
DlssSrBackend::~DlssSrBackend() = default;
bool DlssSrBackend::create(NgxCoreHost&, ID3D12GraphicsCommandList*, NVSDK_NGX_Parameter*, const CreateDesc&, Status&) { return false; }
bool DlssSrBackend::release() { return true; }
bool DlssSrBackend::evaluate(ID3D12GraphicsCommandList*, NVSDK_NGX_Parameter*, const EvalDesc&, Status&) { return false; }
bool DlssSrBackend::isBypass() const { return false; }
}
