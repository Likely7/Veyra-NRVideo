#include "veyra/gfx/FsrFgPresenter.h"
namespace veyra::gfx {
struct FsrFgPresenter::Impl {};
FsrFgPresenter::FsrFgPresenter() = default;
FsrFgPresenter::~FsrFgPresenter() = default;
bool FsrFgPresenter::initializeIndependent(ID3D12Device*, uint32_t, uint32_t, DXGI_FORMAT, bool) { return false; }
bool FsrFgPresenter::generate(ID3D12GraphicsCommandList*, ID3D12Resource*, ID3D12Resource*, ID3D12Resource*, ID3D12Resource*, bool, float) { return false; }
uint32_t FsrFgPresenter::maxGeneratedFrames() const { return 0; }
bool FsrFgPresenter::available() const { return false; }
bool FsrFgPresenter::failed() const { return false; }
const char* FsrFgPresenter::providerVersion() const { return ""; }
void FsrFgPresenter::shutdown() {}
}
