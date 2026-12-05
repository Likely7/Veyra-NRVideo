#include "veyra/pipeline/Rdna3NrBackend.h"
namespace veyra::pipeline {
struct Rdna3NrBackend::Impl {};
namespace { const std::string kEmpty; }
Rdna3NrBackend::Rdna3NrBackend() = default;
Rdna3NrBackend::~Rdna3NrBackend() = default;
bool Rdna3NrBackend::open(const std::filesystem::path&, ID3D12Device*, ID3D12CommandQueue*, uint32_t, uint32_t, bool, const std::atomic<bool>*) { return false; }
bool Rdna3NrBackend::openAsync(const std::filesystem::path&, ID3D12Device*, ID3D12CommandQueue*, uint32_t, uint32_t, bool) { return false; }
bool Rdna3NrBackend::waitForPreparation(const std::atomic<bool>*) { return false; }
NrPreparation Rdna3NrBackend::pollPreparation() { return NrPreparation::Failed; }
bool Rdna3NrBackend::openContractTest(const std::filesystem::path&, ID3D12Device*, ID3D12CommandQueue*, uint32_t, uint32_t, bool, const std::atomic<bool>*) { return false; }
bool Rdna3NrBackend::openContractTestAsync(const std::filesystem::path&, ID3D12Device*, ID3D12CommandQueue*, uint32_t, uint32_t, bool, uint32_t) { return false; }
void Rdna3NrBackend::close() noexcept {}
bool Rdna3NrBackend::ready() const { return false; }
bool Rdna3NrBackend::admits(uint32_t, uint32_t) const { return false; }
bool Rdna3NrBackend::recordInputs(ID3D12GraphicsCommandList*, ID3D12Resource*, uint64_t, bool, float) { return false; }
bool Rdna3NrBackend::enqueue() { return false; }
bool Rdna3NrBackend::recordOutputs(ID3D12GraphicsCommandList*, ID3D12Resource*) { return false; }
bool Rdna3NrBackend::retireSubmitted() { return false; }
const std::string& Rdna3NrBackend::error() const { return kEmpty; }
bool Rdna3NrBackend::runtimeAvailable(const std::filesystem::path&) { return false; }
bool Rdna3NrBackend::nativeD3d12RuntimeAvailable(const std::filesystem::path&) { return false; }
bool Rdna3NrBackend::hipRuntimeAvailable() { return false; }
std::filesystem::path Rdna3NrBackend::prepareDataDirectory(const std::filesystem::path&, const std::filesystem::path&) { return {}; }
ID3D12Resource* Rdna3NrBackend::diagnosticProxyForTest() const { return nullptr; }
}
