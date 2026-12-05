#pragma once
#include <d3d12.h>
#include <cstdint>
#include <string>
namespace veyra::gfx {
class AmfFrcBackend {
public:
    static bool runtimeInstalled() { return false; }
    bool initialize(ID3D12Device*, ID3D12CommandQueue*, uint32_t, uint32_t, DXGI_FORMAT, bool) { return false; }
    bool capture(ID3D12GraphicsCommandList*, ID3D12Resource*) { return false; }
    bool generate(int64_t, bool) { return false; }
    bool copyOutput(ID3D12GraphicsCommandList*, ID3D12Resource*) { return false; }
    void submitted() {}
    bool warmingUp() const { return false; }
    bool ready() const { return false; }
    const std::string& runtimeVersion() const { static const std::string empty; return empty; }
    void shutdown() {}
};
}
