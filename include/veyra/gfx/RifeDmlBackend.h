#pragma once
#include <d3d12.h>
#include <cstdint>
#include <filesystem>
#include <string>
namespace veyra::gfx {
class RifeDmlBackend {
public:
    static bool compiledIn() { return false; }
    static bool runtimeInstalled() { return false; }
    static std::filesystem::path downloadRoot() { return {}; }
    static std::filesystem::path runtimeDirectory() { return {}; }
    static uint64_t estimatedVramBytes(uint32_t, uint32_t, unsigned) { return 0; }
    bool initialize(ID3D12Device*, ID3D12CommandQueue*, uint32_t, uint32_t, DXGI_FORMAT, unsigned) { return false; }
    bool capture(ID3D12GraphicsCommandList*, ID3D12Resource*) { return false; }
    bool generate(unsigned, unsigned) { return false; }
    bool copyOutput(ID3D12GraphicsCommandList*, ID3D12Resource*, unsigned, unsigned) { return false; }
    unsigned slotCount() const { return 0; }
    bool setTimestep(ID3D12GraphicsCommandList*, unsigned, float) { return false; }
    bool generateSlot(unsigned) { return false; }
    bool copyOutputSlot(ID3D12GraphicsCommandList*, ID3D12Resource*, unsigned) { return false; }
    void reset() {}
    bool hasPair() const { return false; }
    bool ready() const { return false; }
    const std::string& modelName() const { static const std::string empty; return empty; }
    void shutdown() {}
};
}
