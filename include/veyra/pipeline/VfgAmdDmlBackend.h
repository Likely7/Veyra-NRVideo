// SPDX-License-Identifier: GPL-3.0-only
// DirectML + HLSL VFG frame generation backend ("性能优化版").
//
// AMD adapters (0x1002) use this implementation under unified VFG.
// NVIDIA adapters (0x10DE) use the native CUDA VfgBackend.
//   - Reads FGXEMA32 FP16 weights in read-only mode directly from an untouched
//     nvVFXVideoFrameGeneration.dll (never modifies the DLL on disk or memory),
//     executes a 9-segment hybrid DirectML backbone + Tile-7 Flash-LDS HLSL
//     WindowCrossAttn + pure-FP16 split flow head + HLSL FlowMidWarp/FinalMerge
//     on the EnhanceGraph D3D12 command queue with ZERO per-frame CPU waits.
#pragma once

#include <d3d12.h>
#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>

namespace veyra::gfx { class D3D12DeviceContext; }

namespace veyra::pipeline {

class VfgAmdDmlBackend {
public:
    enum class CaptureMode { ComparePair, ResetPair, HistoryOnly };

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

    // Requires an AMD (0x1002) D3D12 adapter.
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

    // Two graph-owned parity slots on the same queue may supply stable history.
    // Their pixels must remain intact until the producer reuses the same slot.
    bool initialize(gfx::D3D12DeviceContext& context, ID3D12CommandQueue* queue,
                    const std::wstring& runtimeRoot, unsigned width, unsigned height,
                    DXGI_FORMAT format, unsigned multiplier, unsigned flowResolution, unsigned quality,
                    const std::array<ID3D12Resource*, 2>& history);
    bool usesGraphInputHistory() const;

    bool created() const;
    bool hasPair() const;
    bool failed() const;

    // With shared history the caller supplies both slots as NON_PIXEL_SHADER_RESOURCE
    // during capture and copyOutput. Otherwise capture reads texture in COPY_SOURCE.
    // Runs on the same D3D12 queue passed to initialize(). Zero CPU waits.
    bool capture(ID3D12GraphicsCommandList* list,
                 ID3D12Resource* texture,
                 unsigned parity,
                 CaptureMode mode = CaptureMode::ComparePair);

    // Submits backbone (subframe == 1 only; cached for subframes 2..multiplier-1)
    // and t-dependent flow_head on the same D3D12 command queue. Zero CPU waits.
    // Optional checkpoint runs between stage groups so the owner thread can fire
    // due display-locked presents without waiting for all synchronous ORT submits.
    bool generate(unsigned parity, unsigned subframe, unsigned multiplier, bool reset,
                  const std::function<void()>& checkpoint = {});

    // Records VfgAmdFinalMergeCS writing directly into `outputTexture`
    // (must be in UNORDERED_ACCESS) and leaves shotChangeResults() in
    // D3D12_RESOURCE_STATE_PREDICATION for BorderGuard / FgAntiFlicker.
    bool copyOutput(ID3D12GraphicsCommandList* list,
                    ID3D12Resource* outputTexture,
                    unsigned parity,
                    bool reset);

    // Same 256-byte predication layout as VfgBackend::shotChangeResults():
    // 64-bit cut flag per parity at byte offset (parity * 8).
    ID3D12Resource* shotChangeResults() const;

    void reset();
    void shutdown();

private:
    bool initializeImpl(gfx::D3D12DeviceContext& context, ID3D12CommandQueue* queue,
                        const std::wstring& runtimeRoot, unsigned width, unsigned height,
                        DXGI_FORMAT format, unsigned multiplier, unsigned flowResolution, unsigned quality,
                        const std::array<ID3D12Resource*, 2>& history, bool useRx9070XtPreset);
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace veyra::pipeline
