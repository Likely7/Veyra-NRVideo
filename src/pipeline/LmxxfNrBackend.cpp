#include "veyra/pipeline/LmxxfNrBackend.h"
namespace veyra::pipeline {
bool LmxxfNrBackend::open(const std::filesystem::path&, ID3D12Device*, ID3D12CommandQueue*, uint32_t, bool) { return false; }
void LmxxfNrBackend::close() noexcept {}
bool LmxxfNrBackend::admits(uint32_t, uint32_t) const { return false; }
void LmxxfNrBackend::setMotion(ID3D12Resource*, uint32_t, uint32_t) {}
bool LmxxfNrBackend::recordInputs(ID3D12GraphicsCommandList*, ID3D12Resource*, uint64_t, bool, float) { return false; }
bool LmxxfNrBackend::enqueue() { return false; }
bool LmxxfNrBackend::recordOutputs(ID3D12GraphicsCommandList*, ID3D12Resource*) { return false; }
bool LmxxfNrBackend::retireSubmitted() { return false; }
bool LmxxfNrBackend::park(std::unique_ptr<LmxxfNrBackend>) { return false; }
std::unique_ptr<LmxxfNrBackend> LmxxfNrBackend::takeParked(const ParkKey&) { return {}; }
void LmxxfNrBackend::releaseParked(const char*) {}
}
