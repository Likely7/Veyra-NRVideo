// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "veyra/diagnostics/GpuTimer.h"
#include "veyra/pipeline/GpuPassUtils.h"

#include <array>
#include <chrono>
#include <string>
#include <vector>

namespace veyra::pipeline {

// Post-FG screen-edge repair ("screen edge repair"): forward-splats single-frame content
// entering or leaving at the four screen borders while preserving generated motion
// and leaving interior pixels bit-identical.
class BorderGuard {
public:
    static constexpr unsigned kCounterCount = 9; // [0..3] changedPx, [4..7] maxDepth, [8] skippedCut
    using Counters = std::array<uint32_t, kCounterCount>;

    BorderGuard() = default;
    ~BorderGuard();
    BorderGuard(const BorderGuard&) = delete;
    BorderGuard& operator=(const BorderGuard&) = delete;

    bool initialize(ID3D12Device* device, DXGI_FORMAT format, uint32_t workW, uint32_t workH,
                    uint32_t confW, uint32_t confH, unsigned outputMode, unsigned generatedCount,
                    const char* backendName, bool ownHalfFlow, const char* cutMode,
                    bool useOwnFastFlow = false);

    void createViews(ID3D12Device* device, DescriptorStager& stager,
                     ID3D12Resource* baseFlow, ID3D12Resource* confTex,
                     ID3D12Resource* const (&real)[2], ID3D12Resource* const* generated,
                     ID3D12Resource* const (&disableFlags)[2]);

    // Captures baseFlow + confidence for this real frame into borderFlow_[parity],
    // and builds extrapolated edge velocities along the 4 inner strips.
    void recordFlow(ID3D12GraphicsCommandList* list, StateTracker& tracker,
                    unsigned parity, bool haveFlow, bool reset);

    // Self-contained direct-queue border-only motion estimation when BorderGuard
    // is the sole optical-flow consumer (eliminates NVOF + cross-engine fence on pure VFG).
    void recordFastFlow(ID3D12GraphicsCommandList* list, StateTracker& tracker,
                        unsigned parity, bool reset);
    bool usesOwnFastFlow() const { return ownFastFlow_; }

    // Repairs the 4 border bands of `generated` (genFrame_[slot]) at interpolation time t.
    void compose(ID3D12GraphicsCommandList* list, StateTracker& tracker,
                 unsigned slot, ID3D12Resource* generated, unsigned parity,
                 float interpT, ID3D12Resource* predicationBuffer, UINT64 predicationOffset,
                 ID3D12Resource* disableFlag, ID3D12Fence* fence);

    void submitted(uint64_t fence);
    void recordGpuMs(double ms);
    void collect(ID3D12Fence* fence);

    uint32_t bandWidth() const { return bandW_; }
    uint32_t bandHeight() const { return bandH_; }

    static uint32_t computeBandWidth(uint32_t workW);
    static uint32_t computeBandHeight(uint32_t workH);
    static uint64_t estimatedVramBytes(uint32_t workW, uint32_t workH, DXGI_FORMAT format,
                                       uint32_t flowW = 0, uint32_t flowH = 0);

private:
    using Clock = std::chrono::steady_clock;
    static constexpr unsigned kDiagnosticSlots = 16;

    struct DiagnosticSample {
        uint64_t fence = 0;
        bool valid = false;
    };

    struct Period {
        uint64_t generated = 0;
        uint64_t applied = 0;
        uint64_t skippedCut = 0;
        uint64_t skippedNoFlow = 0;
        uint64_t exitDisabledNoHistory = 0;
        std::vector<double> changedPcts;
        std::vector<double> gpuMs;
        uint32_t leftMax = 0, rightMax = 0, topMax = 0, bottomMax = 0;
    };

    void maybeLogSummary();

    uint32_t workW_ = 0, workH_ = 0, histW_ = 0, histH_ = 0, coarseW_ = 0, coarseH_ = 0;
    uint32_t flowW_ = 0, flowH_ = 0, confW_ = 0, confH_ = 0;
    uint32_t bandW_ = 0, bandH_ = 0, maxDim_ = 0;
    unsigned outputMode_ = 0;
    unsigned generatedCount_ = 0;
    bool ownFastFlow_ = false;

    ID3D12Resource* baseFlow_ = nullptr;
    ID3D12Resource* confTex_ = nullptr;
    ID3D12Resource* real_[2]{};
    bool flowValid_[2]{};
    bool lumaValid_[2]{};

    ComPtr<ID3D12Resource> fastLuma_[2];
    ComPtr<ID3D12Resource> coarseLuma_[2];
    ComPtr<ID3D12Resource> coarseFwd_;
    ComPtr<ID3D12Resource> coarseBwd_;
    ComPtr<ID3D12Resource> borderFlowRaw_;
    ComPtr<ID3D12Resource> borderFlow_[2];
    ComPtr<ID3D12Resource> edgeVelRaw_;
    ComPtr<ID3D12Resource> edgeVel_;
    ComPtr<ID3D12Resource> splat_;
    ComPtr<ID3D12Resource> diagCounters_;
    ComPtr<ID3D12Resource> diagnostics_;
    const uint8_t* diagnosticsMapped_ = nullptr;
    ComPtr<ID3D12Resource> zeroFlag_;
    ComPtr<ID3D12DescriptorHeap> cpuClearHeap_;
    UINT cpuClearStride_ = 0;

    ComputePass historyPass_;
    ComputePass fastLumaPass_;
    ComputePass fastFlowPass_;
    ComputePass edgeVelPass_;
    ComputePass splatPass_;
    ComputePass resolvePass_;

    std::array<DiagnosticSample, kDiagnosticSlots> samples_{};
    unsigned sampleRead_ = 0, sampleWrite_ = 0, sampleCount_ = 0;
    bool sampleRecorded_ = false;
    Clock::time_point summaryAt_ = Clock::now();
    Period period_{};
};

} // namespace veyra::pipeline
