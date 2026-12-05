#include "veyra/gfx/RifeDmlBackend.h"
namespace veyra::gfx {
struct RifeDmlBackend::Impl {};
namespace { const std::string kEmpty; }
RifeDmlBackend::RifeDmlBackend() = default;
RifeDmlBackend::~RifeDmlBackend() = default;
bool RifeDmlBackend::compiledIn() { return false; }
bool RifeDmlBackend::runtimeInstalled() { return false; }
std::filesystem::path RifeDmlBackend::downloadRoot() { return {}; }
std::filesystem::path RifeDmlBackend::runtimeDirectory() { return {}; }
uint64_t RifeDmlBackend::estimatedVramBytes(uint32_t, uint32_t, unsigned) { return 0; }
bool RifeDmlBackend::initialize(ID3D12Device*, ID3D12CommandQueue*, uint32_t, uint32_t, DXGI_FORMAT, unsigned) { return false; }
bool RifeDmlBackend::capture(ID3D12GraphicsCommandList*, ID3D12Resource*) { return false; }
bool RifeDmlBackend::generate(unsigned, unsigned) { return false; }
bool RifeDmlBackend::copyOutput(ID3D12GraphicsCommandList*, ID3D12Resource*, unsigned, unsigned) { return false; }
unsigned RifeDmlBackend::slotCount() const { return 0; }
bool RifeDmlBackend::setTimestep(ID3D12GraphicsCommandList*, unsigned, float) { return false; }
bool RifeDmlBackend::generateSlot(unsigned) { return false; }
bool RifeDmlBackend::copyOutputSlot(ID3D12GraphicsCommandList*, ID3D12Resource*, unsigned) { return false; }
void RifeDmlBackend::reset() {}
bool RifeDmlBackend::hasPair() const { return false; }
bool RifeDmlBackend::ready() const { return false; }
const std::string& RifeDmlBackend::modelName() const { return kEmpty; }
void RifeDmlBackend::shutdown() {}
}
