// CPU-only. Compile the same fixed execution plans used for live previews.
#include "veyra/engine/GraphDescription.h"
#include "veyra/pipeline/DualGpuPlan.h"

#include <cstdio>
#include <optional>

namespace {
using namespace veyra::engine;
using namespace veyra::pipeline;
using namespace veyra::pipeline::dual_gpu;

int failures = 0;
void check(bool condition, const char* name) {
    std::printf("%s %s\n", condition ? "PASS" : "FAIL", name);
    if (!condition) ++failures;
}

EnhanceGraphDesc capture(bool sr, bool nr, bool yuy2, bool stack = false,
                         std::optional<AntiAliasMethod> aa = std::nullopt) {
    EnhancementSettings settings;
    settings.revision = 43;
    settings.nr = nr;
    settings.sr = sr;
    settings.srTarget = stack ? SrTarget::Uhd4K : SrTarget::Qhd;
    settings.videoSrQuality = 2;
    settings.nrPolicy = NrSizePolicy::Realtime;
    settings.nrRuntime = NrRuntime::Original;
    settings.frameGenerationBackend = FrameGenerationBackend::Vfg;
    settings.content = ContentRate::Auto;
    settings.multiplier = 4;
    settings.vfgQuality = 1;
    settings.vfgPerfOptimized = false;
    if (aa) {
        settings.antiAlias.enabled = true;
        settings.antiAlias.method = *aa;
        settings.antiAlias.quality = *aa == AntiAliasMethod::Dlaa ? 0 : 2;
    }
    if (stack) {
        settings.nrLayerCount = 2;
        settings.nrLayers[0].enabled = settings.nrLayers[1].enabled = true;
        settings.nrLayers[0].sizePolicy = NrSizePolicy::Native;
        settings.nrLayers[1].sizePolicy = NrSizePolicy::Realtime;
        settings.color.enabled = true;
        settings.color.exposure = .25f;
        settings.videoDenoiseEnabled = true;
    }
    StageRequest request;
    request.width = 1920;
    request.height = 1080;
    request.nr = nr;
    request.sr = sr;
    request.fg = true;
    request.fgMultiplier = 4;
    request.nvidiaAdapter = true;
    request.uncompressedSource = request.liveSource = true;
    EnhanceGraphDesc d;
    describeStages(request, settings, d);
    d.dualGpuCapture = true;
    d.yuy2Input = yuy2;
    d.vfgAsyncSubmission = true;
    d.highQualityPresentation = true;
    d.runtimeAbsPath = L"C:\\example\\runtime";
    d.compatibilityPreflight = [](const auto&, const auto&) { return true; };
    return d;
}

bool validSplit(const EnhanceGraphDesc& d) {
    if (!ineligible(d).empty() || !d.fixedExecutionPlan) return false;
    const auto original = *d.fixedExecutionPlan;
    const auto a = producerPlan(d);
    const auto b = consumerPlan(d);
    constexpr auto fg = size_t(EffectType::FrameGeneration);
    if (!original.stepCount || original.steps[original.stepCount-1].type != EffectType::FrameGeneration ||
        !a.fixedExecutionPlan || a.fixedExecutionPlan->stepCount + 1 != original.stepCount ||
        a.fixedExecutionPlan->resourceCounts[fg] || !a.validateFixedExecutionPlan().empty() ||
        !b.validateFixedExecutionPlan().empty() || b.fixedExecutionPlan) return false;
    for (uint32_t i = 0; i < a.fixedExecutionPlan->stepCount; ++i) {
        if (a.fixedExecutionPlan->steps[i] != original.steps[i]) return false;
    }
    return original == *d.fixedExecutionPlan && d.dualGpuCapture && d.enableFg &&
        !a.dualGpuCapture && !b.dualGpuCapture && !ineligible(a).empty() && !ineligible(b).empty() &&
        a.enableSr == d.enableSr && a.enableNr == d.enableNr && a.nrLayersExtent == d.nrLayersExtent &&
        a.enableNvofStandalone == d.enableNvofStandalone && !b.enableNvofStandalone &&
        a.color == d.color && b.color == ColorSettings{} &&
        a.videoDenoiseEnabled == d.videoDenoiseEnabled && !b.videoDenoiseEnabled &&
        !a.enableFg && a.fgMultiplier == 1 && !a.fgSmooth && !a.vfgAsyncSubmission && !a.vfgFastFallback &&
        !b.enableNr && !b.enableSr && !b.dualSr && !b.smartSr && b.nrLayersExtent.empty() &&
        b.enableFg && b.frameGenerationBackend == FrameGenerationBackend::Vfg &&
        b.fgMultiplier == d.fgMultiplier && b.fgSmooth == d.fgSmooth &&
        b.vfgQuality == d.vfgQuality && b.vfgPerfOptimized == d.vfgPerfOptimized &&
        b.vfgAutoRegulate == d.vfgAutoRegulate && b.vfgAsyncSubmission == d.vfgAsyncSubmission &&
        b.vfgFastFallback == d.vfgFastFallback && b.vfgFlowResolution == d.vfgFlowResolution &&
        b.vfgHighFlowResolution == d.vfgHighFlowResolution &&
        b.settingsRevision == d.settingsRevision && b.contentRate == d.contentRate &&
        b.runtimeAbsPath == d.runtimeAbsPath && b.highQualityPresentation == d.highQualityPresentation &&
        !a.compatibilityPreflight && b.compatibilityPreflight && b.liveSource && a.liveSource &&
        b.yuy2Input == d.yuy2Input && b.sourceWidth == d.sourceWidth && b.sourceHeight == d.sourceHeight &&
        a.workWidth == b.workWidth && a.workHeight == b.workHeight &&
        b.workWidth == d.workWidth && b.workHeight == d.workHeight;
}

void rejectionTests(const EnhanceGraphDesc& profile) {
    auto rejects = [&](const char* label, auto change) {
        auto d = profile;
        change(d);
        check(!ineligible(d).empty(), label);
    };
    rejects("single GPU remains default", [](auto& d){ d.dualGpuCapture = false; });
    rejects("file or export", [](auto& d){ d.liveSource = false; });
    rejects("still image", [](auto& d){ d.stillImage = true; });
    rejects("prewarm", [](auto& d){ d.ngxCoreOnly = true; });
    rejects("features disabled", [](auto& d){ d.noFeatures = true; });
    rejects("NGX disabled", [](auto& d){ d.noNgx = true; });
    rejects("parameter probe", [](auto& d){ d.nrParameterProbe = [](auto...){ }; });
    rejects("FG disabled", [](auto& d){ d.enableFg = false; });
    rejects("1x", [](auto& d){ d.fgMultiplier = 1; });
    rejects("other backend", [](auto& d){ d.frameGenerationBackend = FrameGenerationBackend::Dlss; });
    rejects("AMD VFG", [](auto& d){ d.frameGenerationBackend = FrameGenerationBackend::AmdVfg; });
    rejects("no enhancement", [](auto& d){ d.enableSr = d.enableNr = false; });
    rejects("HDR input", [](auto& d){ d.hdrInput = true; });
    rejects("HDR output", [](auto& d){ d.hdrOutput = true; });
    rejects("10-bit source", [](auto& d){ d.captureBitDepth = 10; });
    rejects("RGB source", [](auto& d){ d.rgbInput = true; });
    rejects("P210", [](auto& d){ d.p210Input = true; });
    rejects("packed BGR", [](auto& d){ d.packedInput = 1; });
    rejects("HUD lock", [](auto& d){ d.hudLock = true; });
    rejects("HUD protect", [](auto& d){ d.hudProtect = HudProtectMode::Center; });
    rejects("dynamic HUD", [](auto& d){ d.dynamicHud = true; });
    rejects("subtitle hold", [](auto& d){ d.subtitleHold = true; });
    rejects("exclusion", [](auto& d){ d.exclusion.enabled = true; });
    rejects("border guard", [](auto& d){ d.fgBorderGuard = true; });
    rejects("anti-flicker", [](auto& d){ d.fgAntiFlicker = true; });
    rejects("smart SR", [](auto& d){ d.smartSr = true; });
    rejects("auto NR layer zero", [](auto& d){ d.nrAutoPoolLayer = 0; });
    rejects("NR reuse", [](auto& d){ d.nrReuse = NrReuseMode::Auto; });
    rejects("model lab", [](auto& d){ d.nrModelLab.enabledModels = 1; });
    rejects("beauty", [](auto& d){ d.beauty[0].enabled = true; });
    rejects("AA missing from plan", [](auto& d){ d.antiAlias[0].enabled = true; });
    rejects("node mode", [](auto& d){ d.runtimeNodeOrder = true; });
    rejects("object flow", [](auto& d){ d.amdFlowObject = true; });
    rejects("flow pyramid", [](auto& d){ d.amdFlowPyramid = true; });
    rejects("non-NVIDIA flow", [](auto& d){ d.opticalFlowBackend = OpticalFlowBackend::GpuDis; });
    rejects("invalid fixed plan", [](auto& d){ d.fixedExecutionPlanError = "invalid"; });
    rejects("extent mismatch", [](auto& d){ ++d.workWidth; });
}
} // namespace

int main() {
    const auto original = capture(true, true, true);
    check(original.enableSr && original.enableNr && original.enableFg &&
          original.workWidth == 2560 && original.workHeight == 1440 &&
          original.nrWidth == 1920 && original.nrHeight == 1080 &&
          original.fgMultiplier == 4 && validSplit(original), "1080p YUY2 to 1440p SR + NR + VFG 4x");
    check(validSplit(capture(true, false, false)), "NV12 with SR only upstream");
    check(validSplit(capture(false, true, false)), "NV12 with NR only upstream");
    for (auto method : {AntiAliasMethod::Smaa, AntiAliasMethod::Dlaa}) {
        const auto aa = capture(true, true, true, false, method);
        check(aa.antiAliasActive() && validSplit(aa) &&
              producerPlan(aa).antiAlias[0].method == method && !consumerPlan(aa).antiAliasActive(),
              method == AntiAliasMethod::Smaa ? "SMAA stays on producer" : "DLAA stays on producer");
    }
    const auto stack = capture(true, true, false, true);
    check(stack.nrLayersExtent.size() == 2 && stack.workWidth == 3840 && stack.workHeight == 2160 &&
          validSplit(stack), "4K two-layer NR, denoise and grade run once on producer");
    auto variant = original;
    variant.vfgPerfOptimized = true;
    variant.vfgQuality = 2;
    variant.vfgAutoRegulate = variant.vfgFastFallback = true;
    variant.vfgFlowResolution = 720;
    variant.vfgHighFlowResolution = 480;
    variant.fgSmooth = true;
    variant.fgMultiplier = 3;
    variant.contentRate = ContentRate::Capture60To30;
    check(validSplit(variant), "consumer preserves VFG settings and cadence");
    rejectionTests(original);
    return failures ? 1 : 0;
}
