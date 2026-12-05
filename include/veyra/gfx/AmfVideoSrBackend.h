#pragma once
#include <d3d12.h>
namespace veyra::gfx {
class AmfVideoSrBackend {
public:
    static bool available() { return false; }
    bool initialize(ID3D12Device*, ID3D12CommandQueue*, unsigned, unsigned, unsigned, unsigned, bool, bool = false, DXGI_FORMAT = DXGI_FORMAT_R16G16B16A16_FLOAT) { return false; }
    bool copyIn(ID3D12GraphicsCommandList*, ID3D12Resource*) { return false; }
    bool evaluate() { return false; }
    bool copyOut(ID3D12GraphicsCommandList*, ID3D12Resource*) { return false; }
    bool retireSubmitted() { return false; }
};
}
