// SPDX-License-Identifier: GPL-3.0-only
// AMD-ONLY VFG DirectML + HLSL frame generation backend (VendorId == 0x1002).
//
// STRICT SEPARATION CONTRACT (see AGENTS.md & docs/AMD_VFG_DML_2026-12-02.md):
//   - AMD GPUs (0x1002) ONLY. initialize() hard-refuses NVIDIA (0x10DE),
//     Intel (0x8086), and any non-AMD adapter.
//   - NVIDIA GPUs (0x10DE) MUST continue using native CUDA VfgBackend exclusively.
//     Never route or fall back NVIDIA GPUs to VfgAmdDmlBackend, and never mix
//     the two backends.
//   - Reads FGXEMA32 FP16 weights in read-only mode directly from an untouched
//     nvVFXVideoFrameGeneration.dll (never modifies the DLL on disk or memory),
//     executes a 9-segment hybrid DirectML backbone + Tile-7 Flash-LDS HLSL
//     WindowCrossAttn + pure-FP16 split flow head + HLSL FlowMidWarp/FinalMerge
//     on the EnhanceGraph D3D12 command queue with ZERO per-frame CPU waits.
#pragma once

#include <d3d12.h>
#include <cstdint>
#include <filesystem>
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
    static bool runtimeAvailable(const std::wstring& runtimeRoot);
    static std::wstring runtimeDirectory(const std::wstring& runtimeRoot);
    static std::filesystem::path findDirectMlDll();
    static std::filesystem::path findOrtDll();
    static std::filesystem::path findModelDll(const std::wstring& runtimeRoot);

    static uint64_t estimatedVramBytes(uint32_t width, uint32_t height, uint32_t flowResolution = 540u);

    // Strictly AMD-only (context.adapter().vendorId == 0x1002).
    // Supports R8G8B8A8_UNORM (8-bit SDR) and R10G10B10A2_UNORM (10-bit HDR10),
    // multipliers 2..8, and native flow short-edge 540/480/448/416/384.
    bool initialize(gfx::D3D12DeviceContext& context,
                    ID3D12CommandQueue* queue,
                    const std::wstring& runtimeRoot,
                    unsigned width,
                    unsigned height,
                    DXGI_FORMAT format,
                    unsigned multiplier,
                    unsigned flowResolution = 540u);

    bool created() const;
    bool hasPair() const;
    bool failed() const;

    // Caller transitions `texture` to COPY_SOURCE before and back to COMMON after.
    // Runs on the same D3D12 queue passed to initialize(). Zero CPU waits.
    bool capture(ID3D12GraphicsCommandList* list,
                 ID3D12Resource* texture,
                 unsigned parity,
                 CaptureMode mode = CaptureMode::ComparePair);

    // Submits backbone (subframe == 1 only; cached for subframes 2..multiplier-1)
    // and t-dependent flow_head on the same D3D12 command queue. Zero CPU waits.
    bool generate(unsigned parity, unsigned subframe, unsigned multiplier, bool reset);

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
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace veyra::pipeline
