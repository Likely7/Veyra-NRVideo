#include "veyra/gfx/XessPresenter.h"
namespace veyra::gfx {
struct XessPresenter::Impl {};
XessPresenter::XessPresenter() = default;
XessPresenter::~XessPresenter() = default;
bool XessPresenter::initialize(ID3D12Device*, ID3D12CommandQueue*, IDXGIFactory2*, HWND, const DXGI_SWAP_CHAIN_DESC1&, IDXGISwapChain3**, uint32_t, bool, uint32_t) { return false; }
bool XessPresenter::prepare(ID3D12Device*, uint32_t, bool, bool, uint32_t) { return false; }
bool XessPresenter::bindSwapChain(ID3D12CommandQueue*, IDXGIFactory2*, HWND, const DXGI_SWAP_CHAIN_DESC1&, IDXGISwapChain3**) { return false; }
uint32_t XessPresenter::beginInput() { return 0; }
bool XessPresenter::beginProcessing(uint32_t) { return false; }
bool XessPresenter::endProcessing(uint32_t) { return false; }
bool XessPresenter::beginFrame(uint32_t, pipeline::FrameIdentity) { return false; }
bool XessPresenter::tag(ID3D12GraphicsCommandList*, ID3D12Resource*, ID3D12Resource*, ID3D12Resource*, RECT, bool, bool, float, ID3D12Resource*, ID3D12Resource*) { return false; }
bool XessPresenter::beforePresent() { return false; }
bool XessPresenter::afterPresent() { return false; }
uint64_t XessPresenter::generatedCount() const { return 0; }
uint64_t XessPresenter::presentedCount() const { return 0; }
uint32_t XessPresenter::maxInterpolatedFrames() const { return 1; }
}
