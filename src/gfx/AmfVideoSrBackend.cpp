#include "veyra/gfx/AmfVideoSrBackend.h"
namespace veyra::gfx {
struct AmfVideoSrBackend::Impl {};
AmfVideoSrBackend::AmfVideoSrBackend() = default;
AmfVideoSrBackend::~AmfVideoSrBackend() = default;
bool AmfVideoSrBackend::available() { return false; }
bool AmfVideoSrBackend::initialize(ID3D12Device*, ID3D12CommandQueue*, unsigned, unsigned, unsigned, unsigned, bool, bool, DXGI_FORMAT) { return false; }
bool AmfVideoSrBackend::copyIn(ID3D12GraphicsCommandList*, ID3D12Resource*) { return false; }
bool AmfVideoSrBackend::evaluate() { return false; }
bool AmfVideoSrBackend::copyOut(ID3D12GraphicsCommandList*, ID3D12Resource*) { return false; }
bool AmfVideoSrBackend::retireSubmitted() { return false; }
}
