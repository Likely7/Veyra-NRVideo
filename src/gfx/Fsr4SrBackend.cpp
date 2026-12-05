#include "veyra/gfx/Fsr4SrBackend.h"
namespace veyra::gfx {
struct Fsr4SrBackend::Impl {};
Fsr4SrBackend::Fsr4SrBackend() = default;
Fsr4SrBackend::~Fsr4SrBackend() = default;
bool Fsr4SrBackend::runtimeAvailable() { return false; }
bool Fsr4SrBackend::initialize(ID3D12Device*, uint32_t, uint32_t, uint32_t, uint32_t, bool) { return false; }
bool Fsr4SrBackend::evaluate(ID3D12GraphicsCommandList*, ID3D12Resource*, ID3D12Resource*, ID3D12Resource*, ID3D12Resource*, uint32_t, uint32_t, uint32_t, uint32_t, bool, float) { return false; }
void Fsr4SrBackend::release() {}
bool Fsr4SrBackend::created() const { return false; }
uint64_t Fsr4SrBackend::evaluateCount() const { return 0; }
uint64_t Fsr4SrBackend::failureCount() const { return 0; }
const char* Fsr4SrBackend::providerVersion() const { return ""; }
}
