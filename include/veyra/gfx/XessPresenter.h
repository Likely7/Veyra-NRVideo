#pragma once
#include <d3d12.h>
#include <dxgi1_6.h>
#include <cstdint>
#include "veyra/pipeline/FrameBatch.h"
namespace veyra::gfx {
class XessPresenter {
public:
    bool initialize(ID3D12Device*, ID3D12CommandQueue*, IDXGIFactory2*, HWND, const DXGI_SWAP_CHAIN_DESC1&, IDXGISwapChain3**, uint32_t = 1, bool = true, uint32_t = 0) { return false; }
    bool prepare(ID3D12Device*, uint32_t, bool, bool, uint32_t = 0) { return false; }
    bool bindSwapChain(ID3D12CommandQueue*, IDXGIFactory2*, HWND, const DXGI_SWAP_CHAIN_DESC1&, IDXGISwapChain3**) { return false; }
    uint32_t beginInput() { return 0; }
    bool beginProcessing(uint32_t) { return false; }
    bool endProcessing(uint32_t) { return false; }
    bool beginFrame(uint32_t = 0, pipeline::FrameIdentity = {}) { return false; }
    bool tag(ID3D12GraphicsCommandList*, ID3D12Resource*, ID3D12Resource*, ID3D12Resource*, RECT, bool, bool, float, ID3D12Resource* = nullptr, ID3D12Resource* = nullptr) { return false; }
    bool beforePresent() { return false; }
    bool afterPresent() { return false; }
    uint64_t generatedCount() const { return 0; }
    uint64_t presentedCount() const { return 0; }
    uint32_t maxInterpolatedFrames() const { return 1; }
};
}
