#pragma once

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
