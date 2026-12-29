// SPDX-License-Identifier: GPL-3.0-only
// DirectML + HLSL VFG frame generation backend ("性能优化版").
//
// Supported adapters:
//   - AMD GPUs (0x1002): mandatory / locked ON under unified VFG.
//   - NVIDIA GPUs (0x10DE): default ON under unified VFG ("性能优化版" toggle);
//     when toggled OFF, EnhanceGraph routes to original native CUDA VfgBackend.
//   - Reads FGXEMA32 FP16 weights in read-only mode directly from an untouched
//     nvVFXVideoFrameGeneration.dll (never modifies the DLL on disk or memory),
//     executes a 9-segment hybrid DirectML backbone + Tile-7 Flash-LDS HLSL
//     WindowCrossAttn + pure-FP16 split flow head + HLSL FlowMidWarp/FinalMerge
//     on the EnhanceGraph D3D12 command queue with ZERO per-frame CPU waits.
#pragma once

#include <d3d12.h>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>

namespace veyra::gfx { class D3D12DeviceContext; }

namespace veyra::pipeline {

class VfgAmdDmlBackend {
public:
    // GivenPair: the caller knows that both pictures belong together, no test for a cut.
    enum class CaptureMode { ComparePair, ResetPair, HistoryOnly, GivenPair };

    VfgAmdDmlBackend();
    ~VfgAmdDmlBackend();
    VfgAmdDmlBackend(const VfgAmdDmlBackend&) = delete;
    VfgAmdDmlBackend& operator=(const VfgAmdDmlBackend&) = delete;

    // Build & runtime availability probes (file checks only; no GPU/DLL init).
    static bool compiledIn();
    static bool dmlRuntimeAvailable();
    static bool modelDllAvailable(const std::wstring& runtimeRoot);
    static bool shadersAvailable();
    static bool mediumShadersAvailable();
    static bool runtimeAvailable(const std::wstring& runtimeRoot);
    static bool mediumRuntimeAvailable(const std::wstring& runtimeRoot);
    static std::wstring runtimeDirectory(const std::wstring& runtimeRoot);
    static std::filesystem::path findDirectMlDll();
    static std::filesystem::path findOrtDll();
    static std::filesystem::path findModelDll(const std::wstring& runtimeRoot);

    static uint64_t estimatedVramBytes(uint32_t width, uint32_t height, uint32_t flowResolution = 540u, uint32_t quality = 2u);

    // Supported on AMD (0x1002) and NVIDIA (0x10DE) D3D12 adapters.
    // Supports R8G8B8A8_UNORM (8-bit SDR) and R10G10B10A2_UNORM (10-bit HDR10),
    // multipliers 2..8, quality 2 = High (FGXEMA32, 540/480/448/416/384p) and
    // quality 1 = Medium (FGX_Medium, 540/720/864/1080p).
    bool initialize(gfx::D3D12DeviceContext& context,
                    ID3D12CommandQueue* queue,
                    const std::wstring& runtimeRoot,
                    unsigned width,
                    unsigned height,
                    DXGI_FORMAT format,
                    unsigned multiplier,
                    unsigned flowResolution = 540u,
                    unsigned quality = 2u);

    bool created() const;
    bool hasPair() const;
    bool failed() const;

    // Caller transitions `texture` to COPY_SOURCE before and back to COMMON after.
    // Runs on the same D3D12 queue passed to initialize(). Zero CPU waits.
    bool capture(ID3D12GraphicsCommandList* list,
                 ID3D12Resource* texture,
                 unsigned parity,
                 CaptureMode mode = CaptureMode::ComparePair);

    // Copies an updated sub-region (e.g., SubtitleHold Stage 5 reconciled prev frame) into inputs[parity].
    bool refreshInputRegion(ID3D12GraphicsCommandList* list,
                            ID3D12Resource* texture,
                            unsigned parity,
                            const D3D12_BOX& box);

    // Submits backbone (subframe == 1 only; cached for subframes 2..multiplier-1)
    // and t-dependent flow_head on the same D3D12 command queue. Zero CPU waits.
    // Optional checkpoint runs between stage groups so the owner thread can fire
    // due display-locked presents without waiting for all synchronous ORT submits.
    // `time` (0 < time < 1) replaces subframe / multiplier.
    bool generate(unsigned parity, unsigned subframe, unsigned multiplier, bool reset,
                  const std::function<void()>& checkpoint = {}, float time = 0.0f);

    // Records VfgAmdFinalMergeCS writing directly into `outputTexture`
    // (must be in UNORDERED_ACCESS) and leaves shotChangeResults() in
    // D3D12_RESOURCE_STATE_PREDICATION for BorderGuard / FgAntiFlicker.
    // Optional high-quality HUD layout is read as a non-pixel SRV.
    bool copyOutput(ID3D12GraphicsCommandList* list,
                    ID3D12Resource* outputTexture,
                    unsigned parity,
                    bool reset, ID3D12Resource* hudLayout = nullptr);

    // Same 256-byte predication layout as VfgBackend::shotChangeResults():
    // 64-bit cut flag per parity at byte offset (parity * 8).
    ID3D12Resource* shotChangeResults() const;

    void reset();
    void shutdown();

private:
    bool initializeImpl(gfx::D3D12DeviceContext& context, ID3D12CommandQueue* queue,
                        const std::wstring& runtimeRoot, unsigned width, unsigned height,
                        DXGI_FORMAT format, unsigned multiplier, unsigned flowResolution,
                        unsigned quality, bool allowOptimized, bool& retryPlainOrt);
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace veyra::pipeline
