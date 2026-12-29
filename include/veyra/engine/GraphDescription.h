#pragma once
#include <cmath>
#include "veyra/engine/EnhancementSettings.h"
#include "veyra/engine/ExportFeaturePolicy.h"
#include "veyra/pipeline/AmdFlowPyramid.h"
#include "veyra/pipeline/EnhanceGraph.h"
#include "veyra/pipeline/ResolutionPlan.h"

namespace veyra::engine {

// Fixed policies may name the same allocation at the current source and SR size.
// Auto can have a pool or change size while playing, even at equal current extents.
inline bool sameFixedNrAllocation(const pipeline::EnhanceGraphDesc& previous,
                                 const pipeline::EnhanceGraphDesc& next) {
    const auto isAuto = [](auto policy) { return policy == pipeline::NrSizePolicy::Auto; };
    return previous.enableNr && next.enableNr && previous.fixedExecutionPlan &&
        previous.fixedExecutionPlan == next.fixedExecutionPlan &&
        previous.nrLayersExtent == next.nrLayersExtent &&
        previous.nrLayersSizePolicy.size() == next.nrLayersSizePolicy.size() &&
        std::none_of(previous.nrLayersSizePolicy.begin(), previous.nrLayersSizePolicy.end(), isAuto) &&
        std::none_of(next.nrLayersSizePolicy.begin(), next.nrLayersSizePolicy.end(), isAuto);
}
// Shared by graph creation and drained live-parameter updates. Disabled list
// nodes stay in settings, but never allocate or evaluate an NR feature.
inline void describeNrLayers(const EnhancementSettings& settings,pipeline::EnhanceGraphDesc& desc){
    desc.nrRuntime=settings.nrRuntime;
    desc.nrModelLab=settings.nrModelLab.effective(settings.selectedNrLabModels());
    desc.nrTemporal=settings.residual.correction.enabled?settings.residual.correction.usesHistory():settings.nrTemporal;
    desc.nrAntiFlicker=settings.residual.correction.enabled?NrAntiFlicker::Flow:settings.nrAntiFlicker;
    desc.model=settings.model;desc.residual=settings.residual;desc.protection=settings.protection;desc.exclusion=settings.exclusion;
    desc.nrHoldStrength=settings.nrHoldStrength;desc.nrHoldTolerance=settings.nrHoldTolerance;
    desc.nrReuse=settings.nr?settings.nrReuse:NrReuseMode::Off;
    desc.nrLayersModel.clear();desc.nrLayersResidual.clear();
    desc.nrResidualStacks.clear();
    desc.nrLayersTemporal.clear();desc.nrLayersAntiFlicker.clear();desc.nrLayersProtection.clear();
    desc.nrLayersSizePolicy={settings.nrPolicy};
    if(!settings.nrLayerCount||!settings.nr)return;
    // A shared tier is sufficient only when every active pass uses it.
    const bool perLayerTier=std::any_of(settings.nrLayers.begin(),settings.nrLayers.begin()+settings.nrLayerCount,
        [&](const auto& n){return n.enabled&&!n.residualStack&&
            (n.residual.correction.enabled||(n.temporal&&n.antiFlicker!=desc.nrAntiFlicker));});
    desc.nrLayersSizePolicy.clear();
    for(uint32_t i=0;i<settings.nrLayerCount&&i<kMaxNrInstances;++i){
        const auto& n=settings.nrLayers[i];
        if(!n.enabled)continue;
        desc.nrLayersModel.push_back(n.model);desc.nrLayersResidual.push_back(n.residual);
        if(n.residualStack)desc.nrResidualStacks.emplace_back(
            pipeline::EnhanceGraphDesc::NrResidualStackControls{n.stackStrength,n.stackLimit,n.stackDetail});
        else desc.nrResidualStacks.emplace_back(std::nullopt);
        desc.nrLayersTemporal.push_back(n.usesTemporal());
        if(perLayerTier)desc.nrLayersAntiFlicker.push_back(n.residual.correction.enabled?NrAntiFlicker::Flow:n.antiFlicker);
        desc.nrLayersSizePolicy.push_back(n.residualStack?pipeline::NrSizePolicy::Native:n.sizePolicy);
        desc.nrLayersProtection.push_back(ProtectionSettings{});
    }
    // Protection is a single list stage after the complete NR stack.
    if(!desc.nrLayersProtection.empty())desc.nrLayersProtection.back()=settings.protection;
}
// Stage selection for one graph build. Preview and export used to fill the
// EnhanceGraphDesc in five separate places with slightly different formulas;
// every build now goes through describeStages() so the rules live in one spot.
// Anti-aliasing by parameter ordinal. An ordinal the settings do not hold is the
// disabled default, so a description never carries a stale instance.
inline void describeAntiAlias(const EnhancementSettings& settings,pipeline::EnhanceGraphDesc& desc){
    desc.antiAlias[0]=settings.antiAlias;
    for(uint32_t i=1;i<kMaxAntiAliasInstances;++i)
        desc.antiAlias[i]=i-1<settings.additionalAntiAliasCount?settings.additionalAntiAlias[i-1]:AntiAliasSettings{};
}
// Beauty by parameter ordinal, like anti-aliasing; the detection values are the chain's.
inline void describeBeauty(const EnhancementSettings& settings,pipeline::EnhanceGraphDesc& desc){
    desc.beauty[0]=settings.beauty;
    for(uint32_t i=1;i<kMaxBeautyInstances;++i)
        desc.beauty[i]=i-1<settings.additionalBeautyCount?settings.additionalBeauty[i-1]:BeautySettings{};
    desc.beautyDetection=settings.beautyDetection;
}

struct StageRequest {
    bool nr=false,sr=false,fg=false;
    uint32_t fgMultiplier=2;
    uint32_t width=0,height=0;
    bool stillImage=false;   // image preview/processing: no NR-first order
    bool exportJob=false;    // selected NR size, bounded AMD NR, no present-sink FG/NR-first order
    bool nvidiaAdapter=true;
    bool amdNr=false;        // AMD adapter: NR runs on the lmxxf runtime (no NGX)
    // Raw capture-card or screen frames: nothing compressed for native-size RTX Video SR to repair.
    bool uncompressedSource=false;
    const ChainRuntimeOrder* nodeOrder=nullptr; // paired with this settings transaction
    bool amdAdapter=false;
    bool liveSource=false; // capture, screen and console streams
    double fileFps=0;        // local video file: its frame rate, for area frame generation; else 0
    bool fileEven=true;      // and whether its pictures come at that rate
    pipeline::Extent baseCap{}; // G2b: monitor size when 处理尺寸 follows the display (else invalid)
};

// UHD Deblur Ultra needs an established timing budget for the active preview
// on NVIDIA. The RTX 5070 field hang leaves Ultra disabled at this size even
// with budget headroom. Use the dimensions of each actual SDK evaluation.
inline bool previewDeblurFitsBudget(double groupMs,double srMs,double intervalMs,bool atUltra) {
    if(!std::isfinite(groupMs)||!std::isfinite(srMs)||!std::isfinite(intervalMs)||
       srMs<=0||groupMs<srMs||intervalMs<=0)return false;
    return groupMs+(atUltra?0.0:4.0*srMs)<=intervalMs*.8;
}

inline bool applyPreviewDeblurFallback(const StageRequest& request,
                                       const pipeline::EnhanceGraphDesc& desc,
                                       uint32_t vendorId, uint32_t deviceId,
                                       EnhancementSettings& settings, bool budgetVerified = false) {
    if (vendorId != 0x10de || (deviceId != 0x2f04 && budgetVerified) || request.stillImage || request.exportJob ||
        desc.stillImage || !desc.enableSr || desc.noFeatures || desc.noNgx || desc.ngxCoreOnly) return false;

    const auto reduce = [](uint32_t& quality, pipeline::Extent input, pipeline::Extent output) {
        constexpr uint64_t uhdPixels = 3840ull * 2160;
        constexpr auto ultra = videoSrQualityFor(VideoSrFamily::Deblur, 4);
        if (quality != ultra ||
            std::max(uint64_t(input.width) * input.height, uint64_t(output.width) * output.height) < uhdPixels)
            return false;
        quality = videoSrQualityFor(VideoSrFamily::Deblur, 2);
        return true;
    };
    const pipeline::Extent source{desc.sourceWidth, desc.sourceHeight};
    const bool first = desc.dualSr && reduce(settings.videoSrQuality, source,
        {desc.firstSrWidth, desc.firstSrHeight});
    const pipeline::Extent lastInput{desc.srInputWidth ? desc.srInputWidth : source.width,
                                    desc.srInputHeight ? desc.srInputHeight : source.height};
    const pipeline::Extent lastOutput{desc.srOutputWidth ? desc.srOutputWidth : desc.workWidth,
                                     desc.srOutputHeight ? desc.srOutputHeight : desc.workHeight};
    auto& lastQuality = desc.dualSr ? settings.dualSrQuality : settings.videoSrQuality;
    const bool last = reduce(lastQuality, lastInput, lastOutput);
    return first || last;
}

// Both passes must be supported by the graph adapter. FSR still requires a
// video source. An inactive second pass keeps its saved settings.
inline bool dualSrRuns(const EnhancementSettings& s,bool nvidiaAdapter,bool stillImage=false,bool amdAdapter=false,bool liveSource=false){
    return s.dualSrEnabled&&!deblurVideoSr(s.videoSrQuality)&&!deblurVideoSr(s.dualSrQuality)&&
        videoSrRunsOn(s.videoSrQuality,nvidiaAdapter,amdAdapter)&&
        videoSrRunsOn(s.dualSrQuality,nvidiaAdapter,amdAdapter)&&
        videoSrAvailableForSource(s.videoSrQuality,stillImage,liveSource)&&
        videoSrAvailableForSource(s.dualSrQuality,stillImage,liveSource)&&
        !(stillImage&&(lowResolutionMotionSr(s.videoSrQuality)||lowResolutionMotionSr(s.dualSrQuality)));
}
inline pipeline::SrPrescale runningSrPrescale(const EnhancementSettings& s,bool nvidiaAdapter,bool stillImage=false,bool amdAdapter=false,bool liveSource=false){
    return dualSrRuns(s,nvidiaAdapter,stillImage,amdAdapter,liveSource)?s.srPrescale:pipeline::SrPrescale::Off;
}
// Supersampling (user 2026-10-28): one RTX Video SR pass evaluates at its target
// and the result is area-shrunk into srOutput before every later effect. Double
// SR has its own second target, so the shrink is inactive there.
inline pipeline::SrOutput runningSrOutput(const EnhancementSettings& s,bool nvidiaAdapter){
    return nvidiaAdapter&&rtxVideoSr(s.videoSrQuality)&&!deblurVideoSr(s.videoSrQuality)&&!s.dualSrEnabled?s.srOutput:pipeline::SrOutput::Target;
}

// Smart SR measures and inverts the source's own scaler, so nothing may change the
// picture ahead of SR. The list order moves anti-aliasing behind SR for it
// (ChainExecutionRequest::smartSr); a denoise or an NR-first order there, and any
// same-size or NR step ahead of SR in a node chain, block it. A colour grade there
// is fused into the input conversion and stays: it only weakens the detection.
inline bool smartSrBlocked(const EffectChain& chain,bool nodeOrder,bool nrRuns,bool nrFirst){
    for(uint32_t i=0;i<chain.nodeCount;++i){
        const auto& node=chain.nodes[i];
        if(nodeOrder&&node.type==EffectType::SuperResolution)return false;
        if(!node.enabled)continue;
        if(node.type==EffectType::VideoDenoise)return true;
        if(nodeOrder&&(node.type==EffectType::AntiAliasing||node.type==EffectType::Beauty||
                       (node.type==EffectType::NrEnhance&&nrRuns)))return true;
    }
    return !nodeOrder&&nrRuns&&nrFirst;
}

// Fills the stage, size and parameter fields of `desc` from `settings`.
// Source-format fields (hdrInput, rgbInput, packedInput, ...), hdrOutput and
// host hooks are left untouched: the caller owns those.
inline pipeline::ResolutionPlan describeStages(const StageRequest& request,const EnhancementSettings& savedSettings,
                                               pipeline::EnhanceGraphDesc& desc) {
    desc.fixedExecutionPlan.reset();desc.fixedExecutionPlanError.clear();
    desc.runtimeNodeOrder=request.nodeOrder!=nullptr;
    if(savedSettings.nrLayerCount>savedSettings.nrLayers.size()||savedSettings.additionalColorCount>savedSettings.additionalColors.size()||
       savedSettings.additionalAntiAliasCount>savedSettings.additionalAntiAlias.size()||
       savedSettings.additionalBeautyCount>savedSettings.additionalBeauty.size()){
        desc.fixedExecutionPlanError="too many runtime chain instances";return {};
    }
    std::optional<EnhancementSettings> exportSettings;
    if(request.exportJob)exportSettings=freezeExportSettings(savedSettings);
    const auto& settings=exportSettings?*exportSettings:savedSettings;
    auto chain=toChain(settings);
    bool lowLatency=!request.exportJob&&settings.lowLatency&&request.nr;
    if(request.nodeOrder){
        const auto restored=restoreRuntimeOrder(settings,*request.nodeOrder,chain);
        if(!restored.accepted){desc.fixedExecutionPlanError=restored.message;return {};}
        uint32_t nr=chain.nodeCount,sr=chain.nodeCount;
        for(uint32_t i=0;i<chain.nodeCount;++i){
            if(!chain.nodes[i].enabled)continue;
            if(chain.nodes[i].type==EffectType::NrEnhance&&!chain.nodes[i].nr.residualStack&&nr==chain.nodeCount)nr=i;
            if(chain.nodes[i].type==EffectType::SuperResolution)sr=i;
        }
        lowLatency=request.nr&&nr<sr&&sr<chain.nodeCount;
        if(lowLatency&&(request.stillImage||request.exportJob)){
            desc.fixedExecutionPlanError="node NR-before-SR offline execution requires ordered dispatcher";return {};
        }
    }
    const bool boundedAmd=request.exportJob&&!request.stillImage&&request.amdNr&&
        currentNrRuntime(settings.nrRuntime)==NrRuntime::LmxxfAmd;
    const auto policy=request.exportJob?exportNrSizePolicy(settings.nrRuntime,settings.nrPolicy):settings.nrPolicy;
    const bool srRequested=request.sr&&videoSrAvailableForSource(settings.videoSrQuality,request.stillImage,request.liveSource);
    const bool nativeDeblur=srRequested&&request.nvidiaAdapter&&deblurVideoSr(settings.videoSrQuality);
    const auto srSizing=nativeDeblur
        ? (request.exportJob&&!request.stillImage?pipeline::SrSizing::SourceThenResize:pipeline::SrSizing::Source)
        : pipeline::SrSizing::ScaleToTarget;
    const auto srPrescale=runningSrPrescale(settings,request.nvidiaAdapter,request.stillImage,request.amdAdapter,request.liveSource);
    const auto srOutput=nativeDeblur&&request.exportJob&&!settings.dualSrEnabled
        ? settings.srOutput : runningSrOutput(settings,request.nvidiaAdapter);
    if(!pipeline::Extent{request.width,request.height}.valid()||!pipeline::validSrTarget(settings.srTarget)||
       !pipeline::validNrSizePolicy(policy)||!pipeline::validSrPrescale(srPrescale)||!pipeline::validSrOutput(srOutput)){
        // ResolutionPlan::make throws for these inputs. Report the same
        // invalid contract before any graph allocation, including on reuse.
        desc.fixedExecutionPlanError="invalid fixed-plan source extent, SR target or NR size policy";
        return {};
    }
    // The NR budget controls NR. AMD optical flow keeps its source extent
    // and applies its own optional half-resolution setting in the graph.
    auto plan=pipeline::ResolutionPlan::make({request.width,request.height},srRequested,
        boundedAmd?pipeline::NrSizePolicy::Realtime:policy,
        (request.stillImage||request.exportJob)&&!boundedAmd,settings.revision,settings.srTarget,lowLatency,
        request.amdNr&&currentNrRuntime(settings.nrRuntime)==NrRuntime::LmxxfAmd?1080u:0u,srPrescale,srOutput,
        dualSrRuns(settings,request.nvidiaAdapter,request.stillImage,request.amdAdapter,request.liveSource),settings.dualSrTarget,
        request.stillImage||request.exportJob?pipeline::Extent{}:request.baseCap,srSizing);
    if(request.exportJob&&!request.stillImage)
        plan.nr=exportNrProcessingExtent(plan.base,settings.nrRuntime,policy);
    desc.sourceWidth=request.width;desc.sourceHeight=request.height;
    desc.workWidth=plan.base.width;desc.workHeight=plan.base.height;
    desc.previewDisplayReduced=request.baseCap.valid()&&!request.stillImage&&!request.exportJob&&
        !srRequested&&plan.base!=plan.source;
    desc.srInputWidth=plan.srInput.width;desc.srInputHeight=plan.srInput.height;
    desc.srOutputWidth=plan.srOutput.width;desc.srOutputHeight=plan.srOutput.height;
    desc.dualSr=plan.dualSrApplied;desc.dualSrQuality=currentVideoSrQuality(settings.dualSrQuality);
    desc.firstSrWidth=plan.firstSrOutput.width;desc.firstSrHeight=plan.firstSrOutput.height;
    desc.nrWidth=plan.nr.width;desc.nrHeight=plan.nr.height;
    // Standard RTX Video SR previously ran at 1:1 on compressed 4K sources
    // (~8.7 ms/frame on RTX 5090; issue #357). Now 1:1 bypasses SR by default
    // unless enlargement is needed (plan.srApplied) or Smart SR is probing for
    // a lower internal console render resolution.
    desc.enableNr=request.nr&&(request.nvidiaAdapter||request.amdNr)&&(!settings.nrLayerCount||settings.activeNrLayerCount()>0);
    const bool smartSrAsked=settings.smartSr&&srRequested&&!request.stillImage&&!request.exportJob&&request.nvidiaAdapter&&
        ngxVideoSr(settings.videoSrQuality)&&!plan.dualSrApplied&&
        srOutput==pipeline::SrOutput::Target;
    desc.smartSrBlocked=smartSrAsked&&smartSrBlocked(chain,request.nodeOrder!=nullptr,desc.enableNr,lowLatency);
    const bool smartSr=smartSrAsked&&!desc.smartSrBlocked;
    const bool nativeVideoRestore=nativeDeblur||smartSr;
    desc.enableSr=(plan.srApplied||nativeVideoRestore)&&videoSrRunsOn(settings.videoSrQuality,request.nvidiaAdapter,request.amdAdapter);
    desc.smartSr=smartSr&&desc.enableSr;
    desc.smartSrNativeCopy=desc.smartSr&&!plan.srApplied;
    desc.nrBeforeSr=!request.stillImage&&!request.exportJob&&lowLatency&&desc.enableNr&&desc.enableSr;
    desc.nrSessionParking=!request.stillImage&&!request.exportJob;
    desc.enableNvofStandalone=desc.enableNr;
    const bool temporalMotion=settings.usesNrTemporal();
    desc.enableNvofStandalone=desc.enableNr&&(motionUsesFlow(settings.nrMotion)||temporalMotion);
    const auto fgBackend = settings.frameGenerationBackend;
    const bool fgSupported = request.exportJob
        ? exportFrameGenerationSupported(fgBackend, request.nvidiaAdapter, request.amdAdapter)
        : fgBackend == FrameGenerationBackend::AmdVfg
            ? request.amdAdapter
            : fgBackend == FrameGenerationBackend::Vfg
                ? (request.nvidiaAdapter || request.amdAdapter)
                : request.nvidiaAdapter || crossVendorFrameGeneration(fgBackend);
    desc.liveSource = request.liveSource && !request.exportJob;
    desc.enableFg = request.fg && fgSupported;
    desc.fgSmooth = desc.enableFg && fgBackend == FrameGenerationBackend::Vfg &&
        request.fgMultiplier == 2u && settings.fgSmooth &&
        settings.content == ContentRate::Capture60To30;
    const bool fgSmoothGraph3x = desc.fgSmooth && !request.stillImage && desc.liveSource;
    desc.fgMultiplier = fgSmoothGraph3x ? 3u : request.fgMultiplier;
    desc.videoSrQuality=currentVideoSrQuality(settings.videoSrQuality);
    desc.dlssSrModel=settings.dlssSrModel;
    desc.fsrSrVersion=settings.fsrSrVersion;
    desc.fsrSrSharpness=float(settings.fsrSrSharpness)*0.01f;
    desc.vsrStrength=float(settings.vsrStrength)*0.01f;
    desc.nisSharpness=float(settings.nisSharpness)*0.01f;
    desc.frameGenerationBackend=settings.frameGenerationBackend;
    const bool amdOnlyAdapter = request.amdAdapter && !request.nvidiaAdapter;
    // Unified VFG: AMD always runs the DirectML + HLSL optimized engine (High & Medium tiers).
    desc.vfgPerfOptimized = (amdOnlyAdapter || fgBackend == FrameGenerationBackend::AmdVfg)
        ? true : settings.vfgPerfOptimized;
    desc.vfgQuality = (amdOnlyAdapter && fgBackend == FrameGenerationBackend::Vfg)
        ? (settings.vfgQuality == 1u ? 1u : 2u) : settings.vfgQuality;
    desc.vfgFlowResolution=settings.vfgFlowResolution;
    desc.vfgHighFlowResolution = fgBackend == FrameGenerationBackend::AmdVfg
        ? settings.amdVfgFlowResolution : settings.vfgHighFlowResolution;
    const auto effectiveFlowBackend = settings.effectiveOpticalFlowBackend(amdOnlyAdapter);
    const uint32_t amdFlowDiv = settings.amdFlowHalfResolution ? 2u : 1u;
    const uint32_t amdFlowW = amdFlowDiv > 1u ? std::max(2u, (request.width / 2u) & ~1u) : request.width;
    const uint32_t amdFlowH = amdFlowDiv > 1u ? std::max(2u, (request.height / 2u) & ~1u) : request.height;
    const bool amdPyrSupported = pipeline::AmdFlowPyramid::supportsPyramidExtent(amdFlowW, amdFlowH);
    desc.amdFlowObject = desc.enableFg && desc.fgMultiplier > 1 && settings.usesAmdObjectFlow(amdOnlyAdapter);
    const bool amdPlaneRequested = desc.enableFg && desc.fgMultiplier > 1 && settings.usesAmdPlaneFlow(amdOnlyAdapter);
    desc.fgMotion = (amdPlaneRequested && amdPyrSupported) ? settings.effectiveFgMotion(amdOnlyAdapter) : settings.fgMotion;
    desc.fgMotionFallback = amdPlaneRequested ? std::optional<MotionSource>(settings.fgMotion) : std::nullopt;
    // Above 50 pictures a second a drawn film has no rhythm left to even out within the time there is.
    desc.fgAreas = desc.enableFg && settings.fgAreas && fgAreasWith(fgBackend) && (request.nvidiaAdapter || fgBackend != FrameGenerationBackend::Dlss) &&
        !request.stillImage && !request.liveSource && request.fileFps >= 5 && request.fileFps <= 50.5;
    desc.fgAreaSourceFps = request.fileFps;desc.fgAreaSourceEven = request.fileEven;
    // Preview works half a second ahead, so that a costly stretch of the film is still in time.
    // Export takes one after another.
    desc.fgAreaBatches = request.exportJob || request.fileFps <= 0 ? 2u : std::clamp(unsigned(0.5 * request.fileFps), 2u, pipeline::kAreaBatches);
    desc.fgAreaTargetFps = double(settings.fgTargetFps) > request.fileFps * 1.05 ? double(settings.fgTargetFps) : 0.0;
    desc.srMotion=settings.srMotion;desc.nrMotion=settings.nrMotion;
    desc.color=settings.color;
    desc.additionalColors=settings.additionalColors;
    desc.additionalColorCount=settings.additionalColorCount;
    describeAntiAlias(settings,desc);
    describeBeauty(settings,desc);
    // A still picture or an export frame is judged on its own faces, never on a
    // detection that is a few frames old.
    // An export never writes a file that silently lacks a selected effect.
    desc.beautyRequireDetector=request.exportJob;
    desc.videoHdr=settings.videoHdr;
    desc.videoDenoiseEnabled=settings.videoDenoiseEnabled;
    desc.videoDenoise=settings.videoDenoise;
    // Custom: static HDR output tuning (present blit curve + display metadata).
    desc.hdrCurve=settings.hdrCurve;
    desc.hdrMetadata=settings.hdrMetadata;
    // Custom: the Dolby Vision follow rides with the curve. Every graph build goes
    // through this function, so without it a rebuild (source open, backend
    // recovery) silently dropped the switch while the curve survived.
    desc.doviFollow=settings.doviFollow;
    desc.doviFollowAverage=settings.doviFollowAverage;
    desc.hdrOutputMode=settings.hdrOutputMode;
    desc.settingsRevision=settings.revision;
    desc.flowQuality=settings.flow;
    desc.nvidiaFlowGrid=settings.nvidiaFlowGrid;
    desc.contentRate=settings.content;
    desc.opticalFlowBackend=effectiveFlowBackend;
    desc.amdFlowHalfResolution=settings.amdFlowHalfResolution;desc.amdFlowPyramid=settings.amdFlowPyramid;desc.fgMotionRefine=settings.fgMotionRefine;desc.fgBorderGuard=settings.fgBorderGuard;desc.fgAntiFlicker=settings.fgAntiFlicker;desc.borderGuardOwnHalfFlow=false;desc.dlssgLite=settings.dlssgLite;desc.vfgAutoRegulate=settings.vfgAutoRegulate;desc.hudLock=settings.hudLock;desc.hudProtect=settings.hudProtect;
    desc.subtitleHold=settings.subtitleHold;desc.dynamicHud=settings.dynamicHud;desc.hudAllEffects=settings.hudAllEffects;
    desc.nrLayersExtent.clear();
    for(uint32_t i=0;i<chain.nodeCount;++i){
        auto& node=chain.nodes[i];
        // Request flags are authoritative for the legacy flat API. Retain a
        // resolution step even when AI SR is unavailable: the existing graph
        // still performs its ordinary source-to-work resize in that slot.
        if(node.type==EffectType::SuperResolution)node.enabled=srRequested;
        if(node.type==EffectType::NrEnhance)
            node.enabled=desc.enableNr&&(!settings.nrLayerCount||node.enabled);
        if(node.type==EffectType::Protection)node.enabled=node.enabled&&desc.enableNr;
        if(node.type==EffectType::FrameGeneration)node.enabled=desc.enableFg;
    }
    ChainExecutionPlan execution;
    const auto chainInput=desc.previewDisplayReduced?plan.base:plan.source;
    const auto validation=compileChainExecutionPlan(chain,{chainInput,settings.srTarget,
        request.stillImage,request.exportJob,boundedAmd,desc.dualSr?srPrescale:pipeline::SrPrescale::Off,
        desc.dualSr?pipeline::SrOutput::Target:srOutput,desc.dualSr,settings.dualSrTarget,desc.smartSr,srSizing},execution);
    if(!validation.accepted){desc.fixedExecutionPlanError=validation.message;return plan;}
    if(desc.enableNr)desc.fixedExecutionPlan=execution;
    describeNrLayers(settings,desc);
    if(request.nodeOrder){
        // Node order owns the first NR stage, even for an ordinary resize or
        // same-size SR bypass. Each NR resource keeps its own compiled input.
        uint32_t firstNr=execution.stepCount,firstSr=execution.stepCount;
        for(uint32_t i=0;i<execution.stepCount;++i){
            if(execution.steps[i].type==EffectType::NrEnhance&&firstNr==execution.stepCount)firstNr=i;
            if(execution.steps[i].type==EffectType::SuperResolution)firstSr=i;
        }
        desc.nrBeforeSr=desc.enableNr&&firstSr<execution.stepCount&&firstNr<firstSr;
    }
    for(uint32_t i=0;i<execution.stepCount;++i)
        if(execution.steps[i].type==EffectType::NrEnhance)desc.nrLayersExtent.push_back(execution.steps[i].processing);
    // Preserve disabled-stage diagnostic dimensions; these allocate no NR
    // feature. Active NR extents now come exclusively from the compiled plan.
    if(!desc.enableNr)for(const auto size:desc.nrLayersSizePolicy){
        desc.nrLayersExtent.push_back(request.exportJob&&!request.stillImage?
            exportNrProcessingExtent(plan.base,settings.nrRuntime,size):
            pipeline::ResolutionPlan::make(chainInput,srRequested,size,request.stillImage,
            settings.revision,settings.srTarget,lowLatency,
                request.amdNr&&currentNrRuntime(settings.nrRuntime)==NrRuntime::LmxxfAmd?1080u:0u,srPrescale,srOutput,
                desc.dualSr,settings.dualSrTarget,{},srSizing).nr);
    }
    // Size optical flow after desc.nrLayersExtent is populated:
    // - When BorderGuard is the SOLE optical-flow consumer (e.g. VFG/AMF FRC/RIFE
    //   without NR/temporal SR/DLAA), use half source resolution to cut flow cost ~4x.
    // - When only NR consumes flow (incl. AMD FidelityFX), follow NR layer 0 extent
    //   so 4K NR-only does not pay +2-3 ms for 4K optical flow (2.2.2 vs 2.1.9).
    // - When FG or SR needs full-resolution motion vectors, keep full source extent.
    {
        bool hasDlaaFlow=false;
        if(!request.stillImage&&request.nvidiaAdapter)
            for(const auto& a:desc.antiAlias)if(a.enabled&&a.method==AntiAliasMethod::Dlaa)hasDlaaFlow=true;
        const bool hasFgFlow=desc.enableFg&&desc.fgUsesFlow();
        const bool hasSrFlow=desc.enableSr&&desc.srUsesFlow();
        const bool borderGuardFlow=desc.enableFg&&!engine::presentSinkFrameGeneration(desc.frameGenerationBackend)&&
            desc.fgBorderGuard&&!request.stillImage;
        const bool nrOnlyFlow=desc.enableNr&&!hasFgFlow&&!hasSrFlow&&!hasDlaaFlow;
        const bool nonNvidiaFlow=!request.nvidiaAdapter||settings.opticalFlowBackend!=OpticalFlowBackend::Nvidia;
        if(borderGuardFlow&&!desc.enableNvofStandalone&&!hasFgFlow&&!hasSrFlow&&!hasDlaaFlow&&!request.exportJob){
            const double halfScale=0.5;
            const double capScale=std::min({halfScale,960.0/double(plan.source.width),540.0/double(plan.source.height)});
            const uint32_t fw=std::min(plan.source.width,std::max(64u,uint32_t(double(plan.source.width)*capScale+1e-6)&~1u));
            const uint32_t fh=std::min(plan.source.height,std::max(64u,uint32_t(double(plan.source.height)*capScale+1e-6)&~1u));
            plan.flow={fw,fh};
            desc.borderGuardOwnHalfFlow=true;
        }else if(!desc.enableNr||(nonNvidiaFlow&&!nrOnlyFlow)){
            plan.flow=plan.source;
        }else if(!request.exportJob&&!desc.nrLayersExtent.empty()){
            const auto firstNr=desc.nrLayersExtent[0];
            if(firstNr.valid()&&(firstNr.width<plan.source.width||firstNr.height<plan.source.height))
                plan.flow=firstNr;
            else
                plan.flow=plan.source;
        }
    }
    desc.flowWidth=plan.flow.width;desc.flowHeight=plan.flow.height;
    desc.fixedExecutionPlan=execution;
    return plan;
}
}
