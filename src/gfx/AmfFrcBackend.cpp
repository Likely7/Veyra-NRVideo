#include "veyra/gfx/AmfFrcBackend.h"
namespace veyra::gfx {
struct AmfFrcBackend::Impl {};
namespace { const std::string kEmpty; }
AmfFrcBackend::AmfFrcBackend() = default;
AmfFrcBackend::~AmfFrcBackend() = default;
bool AmfFrcBackend::runtimeInstalled() { return false; }
bool AmfFrcBackend::initialize(ID3D12Device*, ID3D12CommandQueue*, uint32_t, uint32_t, DXGI_FORMAT, bool) { return false; }
bool AmfFrcBackend::capture(ID3D12GraphicsCommandList*, ID3D12Resource*) { return false; }
bool AmfFrcBackend::generate(int64_t, bool) { return false; }
bool AmfFrcBackend::copyOutput(ID3D12GraphicsCommandList*, ID3D12Resource*) { return false; }
void AmfFrcBackend::submitted() {}
bool AmfFrcBackend::warmingUp() const { return false; }
bool AmfFrcBackend::ready() const { return false; }
const std::string& AmfFrcBackend::runtimeVersion() const { return kEmpty; }
void AmfFrcBackend::shutdown() {}
}
