// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "veyra/pipeline/GpuPassUtils.h"

#include <cstdint>

namespace veyra::pipeline {

// Post-FG detail anti-flicker (" frame generation anti-flicker"):
// suppresses 30 Hz moving-foliage brightness and blur pumping on generated frames
// across SDR (sRGB), scRGB (FP16), and HDR10 (ST.2084 PQ) for all in-graph FG backends
// (VFG, DLSS, FSR, ANR, AMF FRC, RIFE; unsupported on present-sink XeSS).
//
// Pass 0 (once per real frame): reduces fgInput(parity) into a 1/16 grid of
//   (mean physical linear luminance, mean encoded abs-diff motion).
// Pass 1 (per generated subframe): motion-gated 3x3 cross neighborhood-clamped USM
//   into scratch_ + simultaneous 1/16 linear luminance reduction into genLow_.
// Pass 2 (per generated subframe): motion-safe linear-light luminance conservation
//   bounded by min(lowA, lowB) on fast edges, writing back to genFrame_[slot].
class FgAntiFlicker {
public:
    FgAntiFlicker() = default;
    ~FgAntiFlicker() = default;
    FgAntiFlicker(const FgAntiFlicker&) = delete;
    FgAntiFlicker& operator=(const FgAntiFlicker&) = delete;

    bool initialize(ID3D12Device* device, DXGI_FORMAT format, uint32_t workW, uint32_t workH,
                    unsigned outputMode, unsigned generatedCount, const char* backendName);

    void createViews(ID3D12Device* device, DescriptorStager& stager,
                     ID3D12Resource* const (&real)[2], ID3D12Resource* const* generated,
                     ID3D12Resource* const (&disableFlags)[2]);

    // Reduces fgInput(parity) into realLow_[parity] (plus encoded diff against 1-parity).
    // Call once per real frame before FG subframes run.
    void recordReal(ID3D12GraphicsCommandList* list, StateTracker& tracker,
                    unsigned parity, bool reset);

    // Applies anti-ringing sharpness recovery + motion-safe linear-light conservation
    // onto `generated` (genFrame_[slot]) at interpolation phase interpT in (0, 1).
    void compose(ID3D12GraphicsCommandList* list, StateTracker& tracker,
                 unsigned slot, ID3D12Resource* generated, unsigned parity,
                 float interpT, ID3D12Resource* predicationBuffer = nullptr,
                 UINT64 predicationOffset = 0, ID3D12Resource* disableFlag = nullptr);

    static uint64_t estimatedVramBytes(uint32_t workW, uint32_t workH, DXGI_FORMAT format);

private:
    uint32_t workW_ = 0, workH_ = 0;
    uint32_t gridW_ = 0, gridH_ = 0;
    DXGI_FORMAT format_ = DXGI_FORMAT_UNKNOWN;
    unsigned outputMode_ = 0;
    unsigned generatedCount_ = 0;

    ID3D12Resource* real_[2]{};
    bool realValid_[2]{};

    ComPtr<ID3D12Resource> realLow_[2]; // R16G16_FLOAT (gridW x gridH)
    ComPtr<ID3D12Resource> genLow_;     // R16_FLOAT    (gridW x gridH)
    ComPtr<ID3D12Resource> scratch_;    // format_      (workW x workH)
    ComPtr<ID3D12Resource> zeroFlag_;   // 16-byte zero upload buffer

    ComputePass reduceRealPass_;
    ComputePass usmReducePass_;
    ComputePass conservePass_;
};

} // namespace veyra::pipeline
