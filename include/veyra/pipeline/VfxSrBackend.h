#pragma once
#include "veyra/gfx/D3D12DeviceContext.h"
#include <d3d12.h>
#include <string>
namespace veyra::pipeline {
class VfxSrBackend {
public:
    static bool runtimeAvailable(const std::wstring&) { return false; }
    bool initialize(gfx::D3D12DeviceContext&, const std::wstring&, unsigned, unsigned, unsigned, unsigned, unsigned) { return false; }
    bool created() const { return false; }
    bool copyIn(ID3D12GraphicsCommandList*, ID3D12Resource*) { return false; }
    bool run(ID3D12CommandQueue*) { return false; }
    bool copyOut(ID3D12GraphicsCommandList*, ID3D12Resource*) { return false; }
    void shutdown() {}
};
}
