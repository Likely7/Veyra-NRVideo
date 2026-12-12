#pragma once

#include "veyra/pipeline/EnhanceGraph.h"

namespace veyra::pipeline::dual_gpu {

inline EnhanceGraphDesc producerPlan(const EnhanceGraphDesc& original);

// Only a physical card's CPU-backed SDR ingress may be consumed on another
// device. A D3D11/D3D12 decoder surface belongs to the original adapter.
inline std::string_view ineligible(const EnhanceGraphDesc& d) {
    if (!d.dualGpuCapture || !d.liveSource || d.stillImage || d.ngxCoreOnly ||
        d.noFeatures || d.noNgx || d.srMotionProbe || d.fgMotionProbe || d.nrParameterProbe)
        return "not an opted-in live capture graph";
    if (!d.enableFg || d.fgMultiplier < 2 || d.frameGenerationBackend != engine::FrameGenerationBackend::Vfg)
        return "select NVIDIA VFG";
    if (!d.enableSr && !d.enableNr) return "no SR/NR work";
    if (d.hdrInput || d.hdrOutput || d.captureBitDepth != 8 || d.rgbInput || d.p210Input || d.packedInput)
        return "requires SDR 8-bit YUY2 or NV12 capture";
    if (d.hudLock || d.hudProtect != engine::HudProtectMode::Off || d.dynamicHud ||
        d.subtitleHold || d.writesProtectedOutput() || d.fgBorderGuard || d.fgAntiFlicker)
        return "HUD, exclusion or temporal FG protection needs shared source history";
    if (d.smartSr || d.nrAutoPoolLayer || d.nrReuse != engine::NrReuseMode::Off ||
        d.nrModelLab.enabledModels || d.beautyActive() || d.runtimeNodeOrder)
        return "requires list mode without adaptive SR/NR, model lab or beauty";
    if (d.amdFlowObject || d.amdFlowPyramid ||
        d.opticalFlowBackend != engine::OpticalFlowBackend::Nvidia)
        return "requires NVIDIA optical flow";
    if (!d.validateFixedExecutionPlan().empty()) return "invalid original plan";
    // List mode AA belongs on the same device as SR/NR and its motion history.
    // Split only at the final FG step, never move or drop an AA instance.
    if (d.antiAliasActive()) {
        using engine::EffectType;
        if (!d.fixedExecutionPlan) return "AA requires an explicit fixed plan";
        const auto& plan = *d.fixedExecutionPlan;
        if (!plan.stepCount || plan.steps[plan.stepCount-1].type != EffectType::FrameGeneration)
            return "AA requires a final FG step";
        const auto upstream = producerPlan(d);
        if (!upstream.validateFixedExecutionPlan().empty()) return "invalid producer AA plan";
        std::array<bool,engine::kMaxAntiAliasInstances> included{};
        for (uint32_t i = 0; i + 1 < plan.stepCount; ++i) {
            const auto& step = plan.steps[i];
            if (step.type == EffectType::FrameGeneration) return "FG must occur only at the end";
            if (step.type != EffectType::AntiAliasing) continue;
            if (step.parameterIndex >= included.size() || included[step.parameterIndex] ||
                d.slotOfStep(i) != upstream.slotOfStep(i))
                return "unsupported producer AA placement";
            included[step.parameterIndex] = true;
        }
        for (size_t i = 0; i < included.size(); ++i)
            if (included[i] != d.antiAlias[i].enabled) return "AA instance missing from fixed plan";
    }
    return {};
}

inline EnhanceGraphDesc producerPlan(const EnhanceGraphDesc& original) {
    auto d=original;
    d.dualGpuCapture=false;
    d.dualGpuTestReplay=false;
    d.enableFg=false;
    d.fgMultiplier=1;
    d.fgSmooth=false;
    d.vfgAsyncSubmission=false;
    d.vfgFastFallback=false;
    d.compatibilityPreflight={};
    // FG can be omitted from a bypassed fixed plan. No other step changes shape.
    if (d.fixedExecutionPlan) {
        auto& p=*d.fixedExecutionPlan;
        if (p.stepCount && p.stepCount<=p.steps.size() &&
            p.steps[p.stepCount-1].type==engine::EffectType::FrameGeneration) {
            --p.stepCount;
            p.resourceCounts[size_t(engine::EffectType::FrameGeneration)]=0;
        }
    }
    return d;
}

inline EnhanceGraphDesc consumerPlan(const EnhanceGraphDesc& original) {
    // Keep original source geometry for ingress checks and comparison metadata.
    // The imported texture is already in final SDR code space. No re-encoding.
    EnhanceGraphDesc d{};
    d.enableSr=false;
    d.enableNr=false;
    d.enableFg=true;
    d.liveSource=true;
    d.yuy2Input=original.yuy2Input;
    d.sourceWidth=original.sourceWidth; d.sourceHeight=original.sourceHeight;
    d.workWidth=original.workWidth; d.workHeight=original.workHeight;
    d.highQualityPresentation=original.highQualityPresentation;
    d.contentRate=original.contentRate;
    d.frameGenerationBackend=original.frameGenerationBackend;
    d.fgMultiplier=original.fgMultiplier;
    d.fgSmooth=original.fgSmooth;
    d.vfgQuality=original.vfgQuality;
    d.vfgFlowResolution=original.vfgFlowResolution;
    d.vfgHighFlowResolution=original.vfgHighFlowResolution;
    d.vfgPerfOptimized=original.vfgPerfOptimized;
    d.vfgAsyncSubmission=original.vfgAsyncSubmission;
    d.vfgAutoRegulate=original.vfgAutoRegulate;
    d.vfgFastFallback=original.vfgFastFallback;
    d.runtimeAbsPath=original.runtimeAbsPath;
    d.settingsRevision=original.settingsRevision;
    d.compatibilityPreflight=original.compatibilityPreflight;
    return d;
}
} // namespace veyra::pipeline::dual_gpu
