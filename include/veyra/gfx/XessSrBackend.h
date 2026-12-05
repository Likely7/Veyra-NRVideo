#pragma once
#include <cstdint>
#include <d3d12.h>
namespace veyra::gfx {
class XessSrBackend {
public:
    static bool runtimeAvailable() { return false; }
    bool initialize(ID3D12Device*, uint32_t, uint32_t, uint32_t, uint32_t) { return false; }
    bool evaluate(ID3D12GraphicsCommandList*, ID3D12Resource*, ID3D12Resource*, ID3D12Resource*, ID3D12Resource*, bool) { return false; }
};
}
