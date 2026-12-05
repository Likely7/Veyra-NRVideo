#include "veyra/pipeline/VfxSrBackend.h"
namespace veyra::pipeline {
struct VfxSrBackend::Impl {};
VfxSrBackend::VfxSrBackend() = default;
VfxSrBackend::~VfxSrBackend() = default;
bool VfxSrBackend::runtimeAvailable(const std::wstring&) { return false; }
bool VfxSrBackend::initialize(gfx::D3D12DeviceContext&, const std::wstring&, unsigned, unsigned, unsigned, unsigned, unsigned) { return false; }
bool VfxSrBackend::created() const { return false; }
bool VfxSrBackend::copyIn(ID3D12GraphicsCommandList*, ID3D12Resource*) { return false; }
bool VfxSrBackend::run(ID3D12CommandQueue*) { return false; }
bool VfxSrBackend::copyOut(ID3D12GraphicsCommandList*, ID3D12Resource*) { return false; }
void VfxSrBackend::shutdown() {}
}
