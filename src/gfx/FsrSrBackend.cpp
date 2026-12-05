#include "veyra/gfx/FsrSrBackend.h"
namespace veyra::gfx {
struct FsrSrBackend::Impl {};
FsrSrBackend::FsrSrBackend() = default;
FsrSrBackend::~FsrSrBackend() = default;
bool FsrSrBackend::initialize(ID3D12Device*, uint32_t, uint32_t, uint32_t, uint32_t, bool, FsrSrVersionMode) { return false; }
bool FsrSrBackend::evaluate(ID3D12GraphicsCommandList*, ID3D12Resource*, ID3D12Resource*, ID3D12Resource*, ID3D12Resource*, uint32_t, uint32_t, uint32_t, uint32_t, bool, float, float) { return false; }
void FsrSrBackend::release() {}
bool FsrSrBackend::created() const { return false; }
uint64_t FsrSrBackend::evaluateCount() const { return 0; }
uint64_t FsrSrBackend::failureCount() const { return 0; }
const char* FsrSrBackend::providerVersion() const { return ""; }
}
