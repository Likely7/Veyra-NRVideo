#pragma once
#include <d3d12.h>
#include <dxgi1_6.h>
#include <cstdint>
namespace veyra::gfx {
class FsrFgPresenter {
public:
    bool initializeIndependent(ID3D12Device*, uint32_t, uint32_t, DXGI_FORMAT, bool) { return false; }
    bool generate(ID3D12GraphicsCommandList*, ID3D12Resource*, ID3D12Resource*, ID3D12Resource*, ID3D12Resource*, bool, float) { return false; }
    uint32_t maxGeneratedFrames() const { return 0; }
    bool available() const { return false; }
    bool failed() const { return false; }
    const char* providerVersion() const { return ""; }
    void shutdown() {}
};
}
