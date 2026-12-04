#pragma once

#include <cstdint>

namespace veyra::pipeline {

// Which copies of the densified optical-flow field a frame actually samples.
// The scale shader is a full-frame dispatch. Running it into a texture no
// consumer reads does not change pixels and only spends GPU time.
struct FlowScalePlan {
    bool nrFlow = false;
    bool baseFlow = false;
    // nrFlow and baseFlow are the same vectors. One dispatch plus a copy.
    bool copyBaseFromNr = false;
};

// FlowAdapt.hlsl at equal extents is a bit-exact copy:
//   at = min(uint((pixel + 0.5) * source / out), source - 1) == pixel
//   output = input[pixel] * (out / source) == input[pixel]
// Both extents fit in exact float32 for every resolution this graph builds.
// A same-size R16G16_FLOAT CopyResource matches that result.
inline bool flowAdaptIsCopy(uint32_t sourceW, uint32_t sourceH, uint32_t outW, uint32_t outH) {
    return sourceW != 0u && sourceH != 0u && sourceW == outW && sourceH == outH;
}

// `nrFlowIsBound`: an NR layer's motion resource is the shared nrFlow texture.
// `flowRefine`: frame generation reads the refined field, not baseFlow.
// `dlaaReadsBaseFlow`: a work-size DLAA instance samples baseFlow directly.
inline FlowScalePlan planFlowScale(bool nrUsesFlow, bool nrFlowIsBound, bool srEnabled, bool srUsesFlow,
                                    bool fgUsesFlow, bool fgActive, bool flowRefine, bool dlaaReadsBaseFlow,
                                    bool nrExtentMatchesWork) {
    FlowScalePlan plan;
    plan.nrFlow = nrUsesFlow && nrFlowIsBound;
    const bool baseRead = dlaaReadsBaseFlow || (srEnabled && srUsesFlow) || (!flowRefine && fgUsesFlow && fgActive);
    plan.copyBaseFromNr = plan.nrFlow && baseRead && nrExtentMatchesWork;
    plan.baseFlow = baseRead && !plan.copyBaseFromNr;
    return plan;
}

}
