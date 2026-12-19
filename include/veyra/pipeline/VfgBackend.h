#pragma once
#include <d3d12.h>
#include <memory>
#include <string>

namespace veyra::gfx { class D3D12DeviceContext; }
namespace veyra::pipeline {
// Public NvVFX 1.3 API. SDK metadata is allocated by NVCVImage.dll; no SDK
// headers, models or implementation are vendored into the source repository.
// Borrowed encoded textures stay in the graph's normal FrameLease pool.
class VfgBackend {
public:
    enum class SubmissionState { Pending, Succeeded, Failed };
    enum class CaptureMode { ComparePair, ResetPair, HistoryOnly };
    VfgBackend();
    ~VfgBackend();
    VfgBackend(const VfgBackend&)=delete;
    VfgBackend& operator=(const VfgBackend&)=delete;
    static std::wstring runtimeDirectory(const std::wstring& runtimeRoot);
    static bool runtimeAvailable(const std::wstring& runtimeRoot);
    static bool cudaProcessPoisoned();
    // quality 0-5 as engine::EnhancementSettings::vfgQuality; a mixed tier
    // loads a second effect with the second model on the same CUDA stream.
    bool initialize(gfx::D3D12DeviceContext&,const std::wstring& runtimeRoot,
                    unsigned width,unsigned height,DXGI_FORMAT,unsigned multiplier,unsigned quality,
                    bool asynchronousSubmission=false,bool fastFallback=false,
                    unsigned mediumFlowResolution=540,unsigned highFlowResolution=540);
    bool created() const;
    bool adaMediumMemoryFault() const;
    // Caller transitions encoded texture to COPY_SOURCE and back to COMMON.
    // Submit this list before generate(). Normal frames never CPU-wait here;
    // teardown and exceptional SDK rejection drain work before releasing it.
    // ComparePair tests A/B and ResetPair clears the predicate for this B.
    // HistoryOnly updates B for the next pair without changing the predicate.
    // Use ComparePair or ResetPair before generating output for a pair.
    bool capture(ID3D12GraphicsCommandList*,ID3D12Resource*,unsigned parity,CaptureMode mode=CaptureMode::ComparePair);
    // Copies an updated sub-region (e.g., SubtitleHold Stage 5 reconciled prev frame) into inputs[parity].
    bool refreshInputRegion(ID3D12GraphicsCommandList*,ID3D12Resource*,unsigned parity,const D3D12_BOX& box);
    // Signals an OWNED producer fence and queues a GPU wait before copyOutput.
    // Preview offloads the serial CUDA wait/run/signal to a bounded worker;
    // synchronous/export callers retain the immediate SDK rejection verdict.
    // fast: this pair uses the second effect, see fastReady().
    // mixedFallback: middle subframe uses primary effect, side subframes use second effect.
    bool generate(unsigned parity,unsigned subframe,unsigned multiplier,bool reset,bool fast=false,bool mixedFallback=false);
    // Split handoff: enqueueGenerate() signals producer + launches CUDA work without
    // stalling the D3D12 direct queue, allowing independent D3D12 compute passes
    // (BorderGuard densify, HudLock::update, Exclusion) to overlap with CUDA before
    // waitCompletion(token) queues the direct-queue completion wait.
    bool enqueueGenerate(unsigned parity,unsigned subframe,unsigned multiplier,bool reset,bool fast,uint64_t& token,bool mixedFallback=false);
    bool waitCompletion(uint64_t token);
    // Host time (steady_clock, 100 ns) at which the CUDA run segment now on the GPU could
    // start, or 0 while VFG's CUDA work is idle. Preview worker only. The presenter uses
    // it to keep graphics packets out of the NVIDIA scheduler's slice-end window.
    int64_t cudaRunStartHost100ns() const;
    // A second effect is loaded: a mixed tier's second model, or with fastFallback
    // the next faster model, for pairs the chosen one would finish too late for.
    bool fastReady() const;
    // Poll after the corresponding consumer fence. A submitted copy is not
    // proof that the SDK accepted the generated frame.
    SubmissionState submissionState(unsigned slot) const;
    bool copyOutput(ID3D12GraphicsCommandList*,ID3D12Resource*,unsigned slot);
    // Shot-change result buffer (null when SDK automatic detection is used).
    // After copyOutput() it is in D3D12_RESOURCE_STATE_PREDICATION; uint32 layout:
    // cut flag per parity at 0/2 (8-byte offset `(slot % 2) * 8`), last SAD/histogram/
    // compare per parity at 4/8, cut count at 12.
    ID3D12Resource* shotChangeResults() const;
    ID3D12Resource* shotChangeResultsForTest() const { return shotChangeResults(); }
    void shutdown();
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
