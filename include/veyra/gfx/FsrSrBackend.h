#pragma once
#include "veyra/gfx/FfxVersionSelect.h"
#include <d3d12.h>
#include <cstdint>
namespace veyra::gfx {
class FsrSrBackend {
public:
    bool initialize(ID3D12Device*, uint32_t, uint32_t, uint32_t, uint32_t, bool, FsrSrVersionMode = FsrSrVersionMode::Auto) { return false; }
    bool evaluate(ID3D12GraphicsCommandList*, ID3D12Resource*, ID3D12Resource*, ID3D12Resource*, ID3D12Resource*, uint32_t, uint32_t, uint32_t, uint32_t, bool, float, float = 0.0f) { return false; }
    void release() {}
    bool created() const { return false; }
    uint64_t evaluateCount() const { return 0; }
    uint64_t failureCount() const { return 0; }
    const char* providerVersion() const { return ""; }
};
}
