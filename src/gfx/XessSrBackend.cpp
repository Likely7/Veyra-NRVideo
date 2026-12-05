#include "veyra/gfx/XessSrBackend.h"
namespace veyra::gfx {
struct XessSrBackend::Impl {};
XessSrBackend::XessSrBackend() = default;
XessSrBackend::~XessSrBackend() = default;
bool XessSrBackend::runtimeAvailable() { return false; }
bool XessSrBackend::initialize(ID3D12Device*, uint32_t, uint32_t, uint32_t, uint32_t) { return false; }
bool XessSrBackend::evaluate(ID3D12GraphicsCommandList*, ID3D12Resource*, ID3D12Resource*, ID3D12Resource*, ID3D12Resource*, bool) { return false; }
}
