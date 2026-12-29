#pragma once
#include "veyra/engine/EffectChain.h"
#include <deque>
#include <atomic>
#include <optional>
#include "veyra/engine/BackendRecovery.h"
#include "veyra/pipeline/ColorGradeTables.h"
#include "veyra/pipeline/ColorGradeInstance.h"
#include "veyra/pipeline/AntiAliasPass.h"
#include "veyra/pipeline/BeautyPass.h"
#include "veyra/pipeline/HudLock.h"
#include "veyra/pipeline/SubtitleHold.h"
#include "veyra/beauty/FaceTracker.h"
#include "veyra/pipeline/NrInstance.h"
#include "veyra/pipeline/ResolutionPlan.h"
#include "veyra/pipeline/SmartSr.h"
#include "veyra/pipeline/NrTemporalPass.h"
#include "veyra/pipeline/NrHoldPass.h"
#include "veyra/pipeline/NrReuse.h"
#include "veyra/pipeline/NrReusePass.h"
#include "veyra/pipeline/FramePacket.h" // ColorDescription, for the HDR display metadata

// EnhanceGraph - the real unified processing graph (Playbook R3.2).
// Chains, per real frame:
//   NV12 source (D3D12VA texture or CPU upload) -> YUV->linear RGB ->
//   SR upscale or 1:1 bypass -> parity encode -> Feature 18 evaluate ->
//   parity decode -> videoFrame slot + NVOF A/B inputs ->
//   NVOF execute + densify/confidence -> optional DLSSG 2X generate ->
//   genFrame slot. The graph submits real command-list work through the
//   shared CommandSlotRing; the probe/player/capture only assemble sources,
//   schedule, and present.
//
// The ordering constraints baked into initialize() are load-bearing on this
// system (injected-layer era evidence, 2026-09-04): all committed resources
// and NGX/NVOF objects are created BEFORE any descriptor view; the FG
// warm-up evaluate runs before views exist; static views are created last.
#include <cstdint>
#include "veyra/pipeline/ResetCoordinator.h"
#include "veyra/diagnostics/DiagnosticEvent.h"
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <d3d12.h>

#include "veyra/pipeline/GpuPassUtils.h"
#include "veyra/core/SceneCadenceAnalyzer.h"
#include "veyra/pipeline/FrameBatch.h"
#include "veyra/pipeline/AreaFgTimes.h"
#include "veyra/engine/EnhancementSettings.h"
#include "veyra/engine/ContentCadence.h"
#include "veyra/diagnostics/GpuTimer.h"

struct AVFrame;
struct SwsContext;
struct NVSDK_NGX_Parameter;
struct NVSDK_NGX_Handle;
namespace veyra::guidance { class AmdOpticalFlow; class GpuDisOpticalFlow; }
namespace veyra::pipeline { class VfgBackend; class VfgAmdDmlBackend; class VfxSrBackend; class NisScaler; class AmdFlowPyramid; }

namespace veyra::gfx {
class XessSrBackend;
class D3D12DeviceContext;
class CommandSlotRing;
class FsrSrBackend;
class Fsr4SrBackend;
class AmfVideoSrBackend;
class FsrFgPresenter;
class AmfFrcBackend;
class RifeDmlBackend;
}

namespace veyra::ngx {
class NgxCoreHost;
class NgxCoreCache;
class DlssSrBackend;
class VideoSrBackend;
class TrueHdrBackend;
class DlssFgBackend;
class FgCompatibilitySession;
class DlssNrRuntimeAdapter;
class NvOfSession;
}

namespace veyra::pipeline {
struct CaptureUploadFrame;
class BorderGuard;
class AreaFg;
// The model of area frame generation beside the others: runtime/models, runtime_local/models
// or models next to the program. Empty when this package has none.
std::filesystem::path locateAreaFgModel();
// The older cards share one session of DLSS frame generation (FgCompatibilitySession.h); area frame
// generation needs several instances of its own.
bool areaFgCard(uint32_t vendor, uint32_t device);
class FgAntiFlicker;
class HudProtect;
struct ColorDescription;
// Decoded-surface view for the D3D11VA ingress (defined in FramePacket.h).
struct HardwareSurfaceInput;

// One generated texture per (parity, subframe), through nine subframes (FrameBatch::Capacity).
// Each backend keeps its own supported multiplier and resource requirements.
inline constexpr unsigned kGeneratedPoolSlots=2*(FrameBatch::Capacity-1);
inline constexpr unsigned kOutputPoolSlots=2+kGeneratedPoolSlots;
// Area frame generation: so many batches of pictures can wait for their time.
inline constexpr unsigned kAreaBatches=12;
// Places for everything a graph can give out (EnhanceGraph::outputIndex).
inline constexpr unsigned kPresentableSlots=std::max(kOutputPoolSlots,kAreaBatches*FrameBatch::Capacity);

struct EnhanceGraphDesc {
    uint32_t sourceWidth = 0;
    uint32_t sourceHeight = 0;
    uint32_t workWidth = 3840;
    uint32_t workHeight = 2160;
    uint32_t videoSrQuality=0;
    uint32_t dlssSrModel=0;      // engine::EnhancementSettings::dlssSrModel (DLSS SR only)
    engine::FsrSrVersion fsrSrVersion=engine::FsrSrVersion::Auto; // FSR SR provider generation
    float fsrSrSharpness=0.0f;   // The optional SDK RCAS pass on the final FSR SR stage.
    float vsrStrength=1.0f;      // [0..1] VSR.ModelStrength for nvngx_vsr 1.8.3.0.
    float nisSharpness=0.25f;    // [0..1] NVIDIA NIS sharpness.
    bool enableSr = false;       // upscale source -> work extent (1:1 bypass otherwise)
    bool enableNr = true;
    bool nrBeforeSr = false;
    engine::NrRuntime nrRuntime=engine::NrRuntime::Ampere;
    bool nrTemporal=false;
    engine::NrAntiFlicker nrAntiFlicker=engine::NrAntiFlicker::Flow;
    bool enableFg = true;
    bool validateMotion = true; // disable only in isolated legacy A/B diagnostics
    bool enableNvofStandalone = false; // run NVOF+densify per frame without FG (quality core)
    bool deferRdna3Init = false;  // Real-time previews can send base frames during worker startup.
    bool backgroundRdna3Init = false;  // Capture preparation may wait longer off the presentation thread.
    bool noFeatures = false;     // VEYRA_NO_FEATURES: NVOF/NGX objects skipped
    bool noNgx = false;          // VEYRA_NO_NGX: core/features skipped, NVOF only
    bool ngxCoreOnly = false;    // R5: initialize only the NGX core (idle prewarm), no resources or features
    bool hdrInput = false;       // PQ/HLG YUV ingress; SDR tone mapping unless hdrOutput.
    unsigned captureBitDepth = 8; // YUV storage precision, independent of HDR transfer.
    bool p210Input = false;      // 10-bit semiplanar 4:2:2.
    unsigned chromaHeight(unsigned lumaHeight) const { return p210Input?lumaHeight:(lumaHeight+1)/2; }
    bool wideYuvInput() const { return hdrInput || captureBitDepth > 8; }
    bool hdrOutput = false;      // HDR-preserving output; HDR10 by default, FG requires HDR10.
    engine::HdrOutputMode hdrOutputMode=engine::HdrOutputMode::Hdr10;
    engine::MotionSource fgMotion=engine::MotionSource::Automatic,srMotion=engine::MotionSource::OpticalFlow,nrMotion=engine::MotionSource::OpticalFlow;
    bool fgUsesFlow()const{return engine::motionUsesFlow(fgMotion,frameGenerationBackend);}
    bool srUsesFlow()const{return engine::motionUsesFlow(srMotion);}
    bool nrUsesFlow()const{return engine::motionUsesFlow(nrMotion);}
    engine::VideoHdrSettings videoHdr;
    bool videoDenoiseEnabled = false;
    engine::VideoDenoiseSettings videoDenoise;
    // Custom: static HDR output tuning (see HdrOutputTuning.h). Both blocks are
    // live: the curve reaches the present blit, the metadata the display.
    engine::HdrCurveSettings hdrCurve;
    engine::HdrMetadataSettings hdrMetadata;
    // Custom: follow the Dolby Vision level 1 for the curve's highlight start.
    bool doviFollow=false;
    // Custom: also use the frame's average brightness for the knee.
    bool doviFollowAverage=false;
    // RTX Video HDR is an SDR -> HDR stage: it only ever runs for an SDR input,
    // and an HDR source keeps the native HDR path (HDR10 / Dolby Vision) instead of
    // being tone-mapped down first.
    bool hdrWorking() const {return hdrInput&&hdrOutput;}
    bool convertVideoHdr() const {return videoHdr.enabled&&hdrOutput&&!hdrInput;}
    bool highQualityPresentation = false; // high-quality screen resampling (the app sets it for every source)
    bool rgbInput = false;       // allocate direct RGBA ingestion before NGX creation
    bool yuy2Input = false;      // packed Y0 U Y1 V -> linear FP16; never subsample to NV12
    // N1: packed capture ingress (1 BGR24, 2 RGB555, 3 RGB565, 4 UYVY, 5 YVYU).
    // The driver's bytes are uploaded 1:1 and unpacked by the upload shader.
    uint32_t packedInput = 0;
    bool stillImage = false;     // no temporal motion/FG history for a single image
    bool liveSource = false;     // capture, screen and console live streams (not file/export)
    // Live preview only. The graph may take the lmxxf session the previous graph
    // parked and parks its own on shutdown; export and still-image graphs (other
    // rings, other lifetimes) never touch the slot.
    bool nrSessionParking = false;
    uint32_t nrWidth=0,nrHeight=0; // zero preserves legacy native working extent
    uint32_t flowWidth=0,flowHeight=0; // zero preserves legacy source-space NVOF extent
    // Three-step SR (RTX Video SR): what SR reads after the prescale and what it
    // writes before the output fit. Zero: SR reads the source and writes the work extent.
    uint32_t srInputWidth=0,srInputHeight=0,srOutputWidth=0,srOutputHeight=0;
    // Double SR: the first pass (videoSrQuality) writes firstSr*, the second
    // (dualSrQuality) reads its reduction. Each pass has its own backend: DLSS SR,
    // FSR or any RTX Video SR family (user 2026-11-08).
    bool dualSr=false;
    // Smart SR (engine::describeStages): a single NGX RTX Video SR detects the source's
    // render extent. Without one, a raw frame already at the work size is copied
    // (smartSrNativeCopy, the skip of uncompressed sources) and anything else keeps SR.
    // smartSrBlocked: asked for, but a stage ahead of SR changes the picture.
    bool smartSr=false,smartSrNativeCopy=false,smartSrBlocked=false;
    uint32_t firstSrWidth=0,firstSrHeight=0,dualSrQuality=engine::kDefaultVideoSrQuality;
    uint32_t finalSrQuality()const{return dualSr?dualSrQuality:videoSrQuality;}
    bool firstSrEnlarges()const{return firstSrWidth!=sourceWidth||firstSrHeight!=sourceHeight;}
    // A first DLSS SR / FSR pass runs only when it enlarges; at the source size
    // its result is the source (as for the Video Effects families).
    bool firstSrRuns(uint32_t quality)const{return dualSr&&videoSrQuality==quality&&firstSrEnlarges();}
    uint32_t fgMultiplier=2;
    engine::FrameGenerationBackend frameGenerationBackend=engine::FrameGenerationBackend::Dlss;
    uint32_t vfgQuality=1;
    uint32_t vfgFlowResolution=540;     // Medium/mixed internal flow short edge (540/720/864/1080)
    uint32_t vfgHighFlowResolution=540; // High flow short edge (540 default; DML supports 540/480/448/416/384 natively)
    bool vfgPerfOptimized=true;         // DirectML + HLSL optimized VFG engine (default ON; locked ON on AMD)
    bool vfgAsyncSubmission=false; // preview-only; export retains synchronous SDK verdicts
    bool vfgAutoRegulate=false;
    bool fgSmooth=false;
    bool vfgFastFallback=false; // live 2X with vfgAutoRegulate: also load the next faster VFG model
    bool hudLock=false; // Live HUD Lock (HudLock.h, from PushFPS), optionally restore original pixels on every output
    engine::HudProtectMode hudProtect=engine::HudProtectMode::Off;
    bool subtitleHold=false;
    bool dynamicHud=false;
    bool hudAllEffects=false;
    bool restoresHud() const {
        if(!hudAllEffects)return false;
        if(hudLock||dynamicHud||subtitleHold||hudProtect==engine::HudProtectMode::Center)return true;
        for(const auto& r:engine::hudProtectRegions(hudProtect,exclusion))if(!r.empty())return true;
        return false;
    }
    bool writesProtectedOutput() const { return exclusion.enabled||restoresHud(); }
    uint64_t settingsRevision=1;
    engine::FlowQuality flowQuality=engine::FlowQuality::Balanced;
    engine::OpticalFlowBackend opticalFlowBackend=engine::OpticalFlowBackend::Nvidia;
    bool amdFlowHalfResolution=false;
    bool amdFlowPyramid=false;
    bool amdFlowObject=false;
    // Saved user FG motion choice when amdFlowPyramid/amdFlowObject forced
    // MotionSource::OpticalFlow, so an init-time pyramid fallback never overrides
    // MotionSource::Zero with raw FidelityFX + FlowRefine.
    std::optional<engine::MotionSource> fgMotionFallback;
    // Live preview prepares the expensive object shader before replacing a graph.
    // The offline graph can still compile it synchronously without this contract.
    bool amdObjectShaderRequired=false;
    std::shared_ptr<const ComputePass> amdObjectShader;
    uint32_t nvidiaFlowGrid=engine::kDefaultNvidiaFlowGrid;
    // XeSS motion refinement with the optical-flow source (UI "边缘神盾"): FlowRefine/
    // FlowFill plus NVOF forward-backward or FidelityFX FlowClaim. Off: validated flow.
    bool fgMotionRefine=true;
    // Post-FG screen-edge repair (UI "画面边缘修补"): forward-splats single-frame edge
    // content along the four border bands for in-graph FG backends (unsupported on XeSS). Default OFF.
    bool fgBorderGuard=false;
    // Post-FG detail anti-flicker (UI "补帧防闪烁"): motion-gated anti-ringing sharpness
    // restoration + linear-light luminance conservation for in-graph FG backends (unsupported on XeSS).
    bool fgAntiFlicker=false;
    bool borderGuardOwnHalfFlow=false;
    // DLSS-G performance mode (ngx/DlssgLite.h): DLSS frame generation only.
    bool dlssgLite=false;
    // Area frame generation (AreaFg.h): every area of a drawn film reaches the output
    // rate from its own rhythm. Local files only; DLSS or VFG makes the pictures between.
    bool fgAreas=false;
    bool fgAreaSourceEven=true;
    double fgAreaSourceFps=0,fgAreaTargetFps=0;  // target 0: fgMultiplier pictures per source picture
    unsigned fgAreaBatches=2;                    // batches of pictures that can wait for their time
    AreaFgRate fgAreaRate()const{return {fgAreaSourceFps,fgAreaTargetFps,fgMultiplier,FrameBatch::Capacity,fgAreaSourceEven};}
    engine::ContentRate contentRate=engine::ContentRate::Transport;
    engine::NrSettings model;
    engine::ResidualSettings residual;
    // NR layers, in order. One entry (the default) is the single-layer product
    // path; extra entries stack further Feature-18 instances, each with its own
    // parameters and history. src/pipeline/NrInstance.h.
    std::vector<engine::NrSettings> nrLayersModel;
    std::vector<NrSizePolicy> nrLayersSizePolicy;
    std::vector<Extent> nrLayersExtent; // active instances; full output stays unchanged
    std::vector<engine::ResidualSettings> nrLayersResidual;
    struct NrResidualStackControls {
        float strength,limit,detail;
        bool operator==(const NrResidualStackControls&) const = default;
    };
    std::vector<std::optional<NrResidualStackControls>> nrResidualStacks;
    const NrResidualStackControls* nrResidualStack(size_t layer) const {
        return layer<nrResidualStacks.size()&&nrResidualStacks[layer]?&*nrResidualStacks[layer]:nullptr;
    }
    size_t nrResidualStackBase(size_t layer) const {
        if(fixedExecutionPlan)for(uint32_t i=0;i<fixedExecutionPlan->stepCount;++i){
            const auto& step=fixedExecutionPlan->steps[i];
            if(step.type==engine::EffectType::NrEnhance&&step.resourceIndex==layer)return step.nrStackBase;
        }
        return 0;
    }
    engine::NrModelLabSettings nrModelLab;
    std::vector<bool> nrLayersTemporal;
    // Per-layer anti-flicker tier, parallel to nrLayersTemporal. Empty means the
    // flat nrAntiFlicker applies to every layer.
    std::vector<engine::NrAntiFlicker> nrLayersAntiFlicker;
    std::vector<engine::ProtectionSettings> nrLayersProtection;
    engine::ProtectionSettings protection;
    engine::ProtectionSettings exclusion;
    // Stage-5 output stabiliser (anti-flicker). 0 keeps the pass unallocated and
    // the dispatch skipped, so a default session is byte-identical to a build
    // without it. See shaders/NrHold.hlsl.
    float nrHoldStrength=0.0f;
    float nrHoldTolerance=0.02f;
    // NR inference reuse (NrReuse.h). Only the realtime preview builder sets
    // nrReusePreview; export, image and diagnostic graphs leave it false and
    // infer every frame whatever nrReuse says. Off creates no reuse pass.
    bool nrReusePreview=false;
    engine::NrReuseMode nrReuse=engine::NrReuseMode::Off;
    // Colour grade (plan v4). When color.enabled is false the stage does not
    // exist: no tables are allocated, no constants are packed and the ingest
    // shaders return their linear RGB untouched.
    engine::ColorSettings color;
    // Instance zero keeps the fused ingress path. Additional instances execute
    // in order on RGBA16F textures; never on a CPU copy of a video frame.
    std::array<engine::ColorSettings,engine::kMaxColorInstances-1> additionalColors{};
    uint32_t additionalColorCount=0;
    // Spatial anti-aliasing by parameter ordinal (0 = list card / first node). Only
    // instances with a step in fixedExecutionPlan run; the settings carry the values.
    std::array<engine::AntiAliasSettings,engine::kMaxAntiAliasInstances> antiAlias{};
    // The anti-aliasing executor is compiled into this build (EnhanceGraph).
    static constexpr bool antiAliasExecutor=true;
    bool antiAliasActive() const {
        for(const auto& a:antiAlias)if(a.enabled)return true;
        return false;
    }
    // Beauty nodes by parameter ordinal, plus the chain's shared face detection.
    std::array<engine::BeautySettings,engine::kMaxBeautyInstances> beauty{};
    engine::BeautyDetection beautyDetection{};
    bool beautyRequireDetector=false;    // export: a missing face detector fails the job before it starts
    std::wstring beautyModelPath;        // empty: the shipped YuNet file (beauty::locateFaceModel)
    static constexpr bool beautyExecutor=true;
    bool beautyActive() const {
        for(const auto& b:beauty)if(b.enabled)return true;
        return false;
    }
    // Production builders compile once and use this plan for NR resource
    // sizes and node tail Color routing after the fixed base block. This is
    // NOT an arbitrary-order GPU dispatcher. Direct
    // diagnostic builders may omit it. Neither field crosses the worker ABI.
    std::optional<engine::ChainExecutionPlan> fixedExecutionPlan;
    bool runtimeNodeOrder=false;
    std::string fixedExecutionPlanError;
    // Supported non-ingress positions include the SR/NR boundaries and
    // contiguous NR layers. Other interleaving still fails admission.
    uint32_t nrBeforeSrLayerCount() const {
        if(!runtimeNodeOrder||!fixedExecutionPlan)return 0;
        uint32_t count=0;
        for(uint32_t i=0;i<fixedExecutionPlan->stepCount&&i<fixedExecutionPlan->steps.size();++i){
            const auto type=fixedExecutionPlan->steps[i].type;
            if(type==engine::EffectType::SuperResolution)return count;
            if(type==engine::EffectType::NrEnhance)++count;
        }
        return 0;
    }
    bool splitNrAcrossSr() const {
        const auto before=nrBeforeSrLayerCount();
        return before&&fixedExecutionPlan&&before<fixedExecutionPlan->resourceCounts[size_t(engine::EffectType::NrEnhance)];
    }
    // The source-size prefix has an unenhanced reference before SR. After
    // SR, workRgba already contains that prefix's NR and is not an original.
    bool protectionBeforeSr() const {
        if(!splitNrAcrossSr())return false;
        const auto& plan=*fixedExecutionPlan;
        for(uint32_t i=1;i<plan.stepCount&&i<plan.steps.size();++i){
            if(plan.steps[i].type==engine::EffectType::SuperResolution)return false;
            if(plan.steps[i].type!=engine::EffectType::Protection)continue;
            if(plan.steps[i-1].type!=engine::EffectType::NrEnhance)return false;
            for(uint32_t j=i+1;j<plan.stepCount&&j<plan.steps.size();++j){
                if(plan.steps[j].type==engine::EffectType::SuperResolution)return true;
                if(plan.steps[j].type!=engine::EffectType::Color)return false;
            }
            return false;
        }
        return false;
    }
    // Protection may restore the upstream NR stack before another same-size
    // NR consumes it. A split chain still has no all-NR original after SR.
    uint32_t interNrProtectionTarget() const {
        if(!runtimeNodeOrder||!fixedExecutionPlan)return engine::kMaxNrInstances;
        const auto& plan=*fixedExecutionPlan;bool afterSr=false;
        for(uint32_t i=0;i<plan.stepCount&&i<plan.steps.size();++i){
            if(plan.steps[i].type==engine::EffectType::SuperResolution)afterSr=true;
            if(plan.steps[i].type!=engine::EffectType::Protection)continue;
            if(!i||plan.steps[i-1].type!=engine::EffectType::NrEnhance||
               (afterSr&&splitNrAcrossSr()))return engine::kMaxNrInstances;
            for(uint32_t j=i+1;j<plan.stepCount&&j<plan.steps.size();++j){
                if(plan.steps[j].type==engine::EffectType::NrEnhance)return plan.steps[j].resourceIndex;
                if(plan.steps[j].type!=engine::EffectType::Color)break;
            }
            return engine::kMaxNrInstances;
        }
        return engine::kMaxNrInstances;
    }
    Extent nrFullExtent(size_t resource) const {
        if(runtimeNodeOrder&&fixedExecutionPlan){
            for(uint32_t i=0;i<fixedExecutionPlan->stepCount&&i<fixedExecutionPlan->steps.size();++i){
                const auto& step=fixedExecutionPlan->steps[i];
                if(step.type==engine::EffectType::NrEnhance&&step.resourceIndex==resource)return step.input;
            }
        }
        return nrBeforeSr?Extent{sourceWidth,sourceHeight}:Extent{workWidth,workHeight};
    }
    bool finalNrAfterSr() const { return !nrBeforeSr||splitNrAcrossSr(); }
    // ---- insertion slots -------------------------------------------------------
    // Same-size passes (Color, anti-aliasing, beauty) run in one of these slots, in
    // plan order. A node chain places each step by its neighbours, with the exact
    // rules the Color-only slots had, a neighbouring same-size pass of any kind
    // counting as contiguous. List mode places them by type. Ingress is the fused /
    // in-place grade of the input conversion (Color only); SourcePost runs right
    // after it at source size, before any enlargement or NR.
    enum class PassSlot : uint8_t { None, Ingress, SourcePost, PreSr, PreNr, InterNr, Tail };
    static constexpr bool samePass(engine::EffectType type){
        return type==engine::EffectType::Color||type==engine::EffectType::AntiAliasing||
            type==engine::EffectType::Beauty||type==engine::EffectType::VideoDenoise;
    }
    uint32_t planStepOf(engine::EffectType type,uint32_t parameter) const {
        if(!fixedExecutionPlan)return engine::kMaxChainNodes;
        const auto& plan=*fixedExecutionPlan;
        for(uint32_t i=0;i<plan.stepCount&&i<plan.steps.size();++i)
            if(plan.steps[i].type==type&&plan.steps[i].parameterIndex==parameter)return i;
        return engine::kMaxChainNodes;
    }
    // A node-chain step in front of every SR / NR / protection step. Anti-aliasing
    // and beauty there run at source size after the input conversion; a Color there
    // joins them once a non-Color pass precedes it (it cannot be fused before it).
    bool sourcePostStep(uint32_t s) const {
        if(!runtimeNodeOrder||!fixedExecutionPlan)return false;
        using engine::EffectType;
        const auto& plan=*fixedExecutionPlan;bool afterPass=false;
        for(uint32_t i=0;i<plan.stepCount&&i<plan.steps.size();++i){
            const auto type=plan.steps[i].type;
            if(type==EffectType::SuperResolution||type==EffectType::NrEnhance||type==EffectType::Protection)return false;
            if(i==s)return samePass(type)&&(type!=EffectType::Color||afterPass);
            if(samePass(type)&&type!=EffectType::Color)afterPass=true;
        }
        return false;
    }
    bool preSrStep(uint32_t s) const {
        if(!runtimeNodeOrder||!fixedExecutionPlan||!nrBeforeSr)return false;
        using engine::EffectType;
        const auto& plan=*fixedExecutionPlan;
        bool afterNr=false;
        for(uint32_t i=0;i<plan.stepCount&&i<plan.steps.size();++i){
            const auto& step=plan.steps[i];
            if(step.type==EffectType::SuperResolution)return false;
            if(step.type==EffectType::NrEnhance)afterNr=true;
            if(i!=s)continue;
            if(!samePass(step.type)||!afterNr)return false;
            for(uint32_t j=i+1;j<plan.stepCount&&j<plan.steps.size();++j){
                if(plan.steps[j].type==EffectType::SuperResolution)return true;
                if(!samePass(plan.steps[j].type))break;
            }
            return false;
        }
        return false;
    }
    bool preNrStep(uint32_t s) const {
        if(!runtimeNodeOrder||!fixedExecutionPlan||(nrBeforeSr&&!splitNrAcrossSr()))return false;
        using engine::EffectType;
        bool afterSr=false;
        for(uint32_t i=0;i<fixedExecutionPlan->stepCount&&i<fixedExecutionPlan->steps.size();++i){
            const auto& step=fixedExecutionPlan->steps[i];
            if(step.type==EffectType::NrEnhance&&afterSr)return false;
            if(step.type==EffectType::SuperResolution)afterSr=true;
            if(i!=s)continue;
            if(!samePass(step.type)||!afterSr)return false;
            for(uint32_t j=i+1;j<fixedExecutionPlan->stepCount&&j<fixedExecutionPlan->steps.size();++j)
                if(fixedExecutionPlan->steps[j].type==EffectType::NrEnhance)return true;
            return false;
        }
        return false;
    }
    // Compact NR resource ordinal consuming this step. Only a contiguous
    // NR -> [Protection] -> same-size pass(es) -> NR segment is admitted here.
    // Crossing SR needs a separate boundary, not a relaxed rank check.
    uint32_t interNrStepTarget(uint32_t s) const {
        if(!runtimeNodeOrder||!fixedExecutionPlan)return engine::kMaxNrInstances;
        using engine::EffectType;
        const auto& plan=*fixedExecutionPlan;
        bool afterNr=false;
        for(uint32_t i=0;i<plan.stepCount&&i<plan.steps.size();++i){
            const auto& step=plan.steps[i];
            if(step.type==EffectType::NrEnhance)afterNr=true;
            else if(!samePass(step.type)&&
                    !(step.type==EffectType::Protection&&interNrProtectionTarget()<engine::kMaxNrInstances))afterNr=false;
            if(i!=s)continue;
            if(!samePass(step.type)||!afterNr)return engine::kMaxNrInstances;
            for(uint32_t j=i+1;j<plan.stepCount&&j<plan.steps.size();++j){
                const auto& next=plan.steps[j];
                if(next.type==EffectType::NrEnhance)return next.resourceIndex;
                if(!samePass(next.type))break;
            }
            return engine::kMaxNrInstances;
        }
        return engine::kMaxNrInstances;
    }
    bool tailStep(uint32_t s) const {
        if(!runtimeNodeOrder||!fixedExecutionPlan)return false;
        using engine::EffectType;
        bool afterBase=false;
        for(uint32_t i=0;i<fixedExecutionPlan->stepCount&&i<fixedExecutionPlan->steps.size();++i){
            const auto& step=fixedExecutionPlan->steps[i];
            if(step.type==EffectType::SuperResolution||step.type==EffectType::NrEnhance||step.type==EffectType::Protection)afterBase=true;
            if(i!=s)continue;
            if(!samePass(step.type)||!afterBase)return false;
            for(uint32_t j=i+1;j<fixedExecutionPlan->stepCount&&j<fixedExecutionPlan->steps.size();++j){
                const auto type=fixedExecutionPlan->steps[j].type;
                if(type==EffectType::SuperResolution||type==EffectType::NrEnhance||type==EffectType::Protection)return false;
            }
            return true;
        }
        return false;
    }
    // Where a plan step runs. `interTarget` receives the NR resource of an InterNr step.
    // A plan step behind an NR step.
    bool afterNrStep(uint32_t s) const {
        if(!fixedExecutionPlan)return false;
        for(uint32_t i=0;i<s&&i<fixedExecutionPlan->stepCount&&i<fixedExecutionPlan->steps.size();++i)
            if(fixedExecutionPlan->steps[i].type==engine::EffectType::NrEnhance)return true;
        return false;
    }
    // A plan step behind the SR step.
    bool afterSrStep(uint32_t s) const {
        if(!fixedExecutionPlan)return false;
        for(uint32_t i=0;i<s&&i<fixedExecutionPlan->stepCount&&i<fixedExecutionPlan->steps.size();++i)
            if(fixedExecutionPlan->steps[i].type==engine::EffectType::SuperResolution)return true;
        return false;
    }
    bool sourcePostActive() const {
        // Without a compiled plan (tiled full-resolution images) enabled
        // anti-aliasing instances follow the list chain: behind NR when NR
        // runs, otherwise at source size.
        if(!fixedExecutionPlan)return videoDenoiseEnabled||(antiAliasActive()&&!enableNr);
        for(uint32_t i=0;i<fixedExecutionPlan->stepCount&&i<fixedExecutionPlan->steps.size();++i)
            if(slotOfStep(i)==PassSlot::SourcePost)return true;
        return false;
    }
    PassSlot slotOfStep(uint32_t s,uint32_t* interTarget=nullptr) const {
        using engine::EffectType;
        if(!fixedExecutionPlan||s>=fixedExecutionPlan->stepCount||s>=fixedExecutionPlan->steps.size())return PassSlot::None;
        const auto type=fixedExecutionPlan->steps[s].type;
        if(!samePass(type))return PassSlot::None;
        if(!runtimeNodeOrder){
            // List mode: the grade is fused into the input conversion; beauty and,
            // whenever NR runs, anti-aliasing follow the whole NR group
            // (compileChainExecutionPlan). Without NR anti-aliasing runs at source
            // size right after the input conversion, or behind SR for smart SR.
            if(type==EffectType::VideoDenoise)return PassSlot::SourcePost;
            if(type==EffectType::Color){
                const uint32_t parameter=fixedExecutionPlan->steps[s].parameterIndex;
                if(parameter>=engine::kMaxColorInstances)return PassSlot::None;
                const auto& grade=parameter?additionalColors[parameter-1]:color;
                if(grade.afterNr)return nrBeforeSr?PassSlot::PreSr:PassSlot::Tail;
                return videoDenoiseEnabled?PassSlot::SourcePost:PassSlot::Ingress;
            }
            if(type==EffectType::AntiAliasing&&!afterNrStep(s)&&!afterSrStep(s))return PassSlot::SourcePost;
            return nrBeforeSr?PassSlot::PreSr:PassSlot::Tail;
        }
        if(sourcePostStep(s))return PassSlot::SourcePost;
        if(preNrStep(s))return PassSlot::PreNr;
        if(preSrStep(s))return PassSlot::PreSr;
        if(const auto target=interNrStepTarget(s);target<engine::kMaxNrInstances){if(interTarget)*interTarget=target;return PassSlot::InterNr;}
        if(tailStep(s))return PassSlot::Tail;
        return type==EffectType::Color?PassSlot::Ingress:PassSlot::None;
    }
    // A Color that runs as a node pass (its own texture) instead of the fused /
    // in-place input grade.
    PassSlot colorSlot(uint32_t parameter,uint32_t* interTarget=nullptr) const {
        if(!fixedExecutionPlan)return videoDenoiseEnabled?PassSlot::SourcePost:PassSlot::Ingress;
        return slotOfStep(planStepOf(engine::EffectType::Color,parameter),interTarget);
    }
    bool preSrColor(uint32_t parameter) const { return colorSlot(parameter)==PassSlot::PreSr; }
    bool preNrColor(uint32_t parameter) const { return colorSlot(parameter)==PassSlot::PreNr; }
    bool tailColor(uint32_t parameter) const { return colorSlot(parameter)==PassSlot::Tail; }
    bool sourcePostColor(uint32_t parameter) const { return colorSlot(parameter)==PassSlot::SourcePost; }
    uint32_t interNrColorTarget(uint32_t parameter) const {
        uint32_t target=engine::kMaxNrInstances;
        colorSlot(parameter,&target);
        return target;
    }
    bool nodeColor(uint32_t parameter) const {
        const auto slot=colorSlot(parameter);
        return slot!=PassSlot::None&&slot!=PassSlot::Ingress;
    }
    std::string_view validateFixedExecutionPlan() const {
        if(!fixedExecutionPlanError.empty())return fixedExecutionPlanError;
        if(!fixedExecutionPlan)return {};
        using engine::EffectType;
        const auto& plan=*fixedExecutionPlan;
        if(plan.stepCount>plan.steps.size()||plan.output!=Extent{workWidth,workHeight})
            return "fixed execution plan output/count mismatch";
        std::array<uint32_t,engine::effectTypeCount> counts{};
        // The display cap reduces the input after source-size passes and
        // before any working-size effect. Compiled effect geometry starts there.
        Extent cursor=previewDisplayReduced?Extent{workWidth,workHeight}:Extent{sourceWidth,sourceHeight};
        int lastRank=-1;
        const bool split=splitNrAcrossSr();
        const bool interProtection=interNrProtectionTarget()<engine::kMaxNrInstances;
        if(interProtection&&(noFeatures||noNgx))return "inter-NR protection requires active NR resources";
        if(split&&(noFeatures||noNgx))return "split NR execution requires active NR resources";
        if(split&&protection.enabled&&!protectionBeforeSr()&&!interProtection)return "split NR protection requires a stage-local original reference";
        bool afterSr=false;
        for(uint32_t i=0;i<plan.stepCount;++i){
            const auto& step=plan.steps[i];const auto type=size_t(step.type);
            if(type>=counts.size())return "unknown fixed execution stage";
            int rank=int(type);
            if(step.type==EffectType::AntiAliasing){
                if(step.parameterIndex>=antiAlias.size()||!antiAlias[step.parameterIndex].enabled)
                    return "anti-aliasing parameter index/enabled mismatch";
                if(!antiAliasExecutor)return "anti-aliasing is not available in this build";
            }
            if(step.type==EffectType::VideoDenoise&&(!videoDenoiseEnabled||step.parameterIndex!=0))
                return "video denoise parameter mismatch";
            if(step.type==EffectType::Beauty){
                if(step.parameterIndex>=beauty.size()||!beauty[step.parameterIndex].enabled)
                    return "beauty parameter index/enabled mismatch";
                if(!beautyExecutor)return "beauty nodes are not available in this build";
            }
            // Same-size passes take the rank of the slot they run in.
            PassSlot passSlot=PassSlot::None;
            if(samePass(step.type)){
                passSlot=slotOfStep(i);
                if(passSlot==PassSlot::None)return "same-size node position is not supported by the fixed dispatcher";
                // List mode: anti-aliasing without NR runs at source size first; the
                // beauty group and, with NR, anti-aliasing follow the whole NR group
                // (with its protection). Node slots below.
                if(step.type!=EffectType::Color)
                    rank=passSlot==PassSlot::SourcePost?0:int(EffectType::Protection);
            }
            if(nrBeforeSr){
                if(step.type==EffectType::NrEnhance)rank=1;
                if(step.type==EffectType::Protection)rank=2;
                if(step.type==EffectType::SuperResolution)rank=3;
                // Right after the NR group.
                if((step.type==EffectType::Beauty||(step.type==EffectType::AntiAliasing&&passSlot!=PassSlot::SourcePost))&&!runtimeNodeOrder)rank=2;
            }
            if(!runtimeNodeOrder&&step.type==EffectType::Color&&
               (passSlot==PassSlot::PreSr||passSlot==PassSlot::Tail))rank=nrBeforeSr?2:3;
            if(runtimeNodeOrder){
                if(step.type==EffectType::Protection&&interProtection)rank=nrBeforeSr?1:2;
                if(step.type==EffectType::Color&&
                   (step.parameterIndex>additionalColorCount||step.parameterIndex>=engine::kMaxColorInstances||
                    !(step.parameterIndex?additionalColors[step.parameterIndex-1].enabled:color.enabled)))
                    return "node Color parameter index/enabled mismatch";
                if(samePass(step.type)){
                    if(passSlot==PassSlot::Tail)rank=4;
                    else if(passSlot==PassSlot::PreNr)rank=2;
                    else if(passSlot==PassSlot::PreSr)rank=3;
                    else if(passSlot==PassSlot::InterNr)rank=nrBeforeSr?1:2;
                }
                if(step.type==EffectType::VideoHdr)rank=5;
                if(step.type==EffectType::FrameGeneration)rank=6;
            }
            if(split){
                if(step.type==EffectType::Protection){
                    if(!protectionBeforeSr()&&!interProtection)return "split NR protection requires a stage-local original reference";
                    rank=interProtection?1:2;
                }
                if(step.type==EffectType::SuperResolution){rank=3;afterSr=true;}
                if(step.type==EffectType::NrEnhance)rank=afterSr?4:1;
                if(samePass(step.type)){
                    if(passSlot==PassSlot::Tail)rank=6;
                    else if(passSlot==PassSlot::PreNr)rank=4;
                    else if(passSlot==PassSlot::PreSr)rank=2;
                    else if(passSlot==PassSlot::InterNr)rank=afterSr?4:1;
                }
                if(step.type==EffectType::VideoHdr)rank=7;
                if(step.type==EffectType::FrameGeneration)rank=8;
            }
            if(step.type==EffectType::NrStabilizer)rank=split?5:nrBeforeSr?2:3;
            if(step.type==EffectType::Exclusion)rank=split?7:runtimeNodeOrder?5:4;
            if(rank<lastRank)return "ordered node execution is not supported by fixed dispatcher";
            lastRank=rank;
            if(step.input!=cursor||!step.processing.valid()||!step.output.valid()||
               step.resourceIndex!=counts[type]++)return "invalid fixed stage dimensions/resource index";
            if(step.type!=EffectType::SuperResolution&&step.output!=cursor)
                return "fixed non-SR stage changes output dimensions";
            if(step.type==EffectType::NrEnhance){
                const Extent full=split?nrFullExtent(step.resourceIndex):(nrBeforeSr?Extent{sourceWidth,sourceHeight}:Extent{workWidth,workHeight});
                if(!enableNr||step.input!=full||step.resourceIndex>=nrLayersExtent.size()||
                   step.processing!=nrLayersExtent[step.resourceIndex]||step.parameterIndex>=engine::kMaxNrInstances)
                    return "fixed NR plan/resource dimensions mismatch";
                if(nrResidualStack(step.resourceIndex)&&(step.processing!=step.input||
                   step.nrStackBase>step.resourceIndex||
                   (step.nrStackBase!=step.resourceIndex&&nrResidualStack(step.nrStackBase))))
                    return "fixed NR residual stack base mismatch";
            }
            cursor=step.output;
        }
        const size_t expectedNr=enableNr?(nrLayersModel.empty()?1:nrLayersModel.size()):0;
        if(cursor!=plan.output||counts!=plan.resourceCounts||counts[size_t(EffectType::NrEnhance)]!=expectedNr)
            return "fixed execution plan resource count mismatch";
        return {};
    }
    bool previewDisplayReduced=false;
    std::wstring runtimeAbsPath; // absolute runtime_local/nvidia path
    // Optional stage instrumentation hook (GPU timing experiments).
    std::function<void(const char*)> stageMark;
    // Product host supplies a cancellable, isolated compatibility startup probe.
    std::function<bool(const EnhanceGraphDesc&,const gfx::D3D12DeviceContext&)> compatibilityPreflight;
    // Output dither step for the 8/10-bit write paths, in coded units. -1 keeps
    // the product default (one LSB while the colour grade is active, nothing
    // otherwise) so ungraded output stays byte-identical; tests and diagnostics
    // can force a value (0 disables it).
    float outputDitherStep=-1.0f;
    // Isolated contract probes only. Unset by every product entry point.
    // Caller retains any supplied resources until graph drain/shutdown.
    std::function<void(NVSDK_NGX_Parameter*,ID3D12Resource*,ID3D12Resource*,uint32_t,uint32_t)> nrParameterProbe;
    // Isolated SR diagnostics only; unset by product entry points. Borrowed
    // working-extent RG16F current->previous pixel motion, ready in SRV state.
    // Caller retains it through graph drain/shutdown, synchronizing any writes.
    ID3D12Resource* srMotionProbe = nullptr;
    // Same borrowed diagnostic contract as srMotionProbe, for FG only.
    ID3D12Resource* fgMotionProbe = nullptr;
    // Optional preview-only, bounded actual-size pool on this same snippet
    // session. Admission stays at the normal-load configurations measured.
    std::optional<uint32_t> nrAutoPoolLayer;
};

class EnhanceGraph {
public:
    EnhanceGraph(gfx::D3D12DeviceContext& context, gfx::CommandSlotRing& ring,
                 ngx::NgxCoreCache* coreCache = nullptr);
    ~EnhanceGraph();

    EnhanceGraph(const EnhanceGraph&) = delete;
    EnhanceGraph& operator=(const EnhanceGraph&) = delete;

    // Two-phase initialization: the sink (swapchain allocations) must be
    // created between the two phases - static descriptor views are only
    // safe after every allocation in the process has happened.
    bool initialize(const EnhanceGraphDesc& desc, const std::atomic<bool>* rdna3StartupCancel=nullptr);
    // R2 (deep-perf 2026-11-30): a settings rebuild asks between its expensive stages
    // (optical flow, frame generation, NGX core, each NR/SR feature) whether a newer
    // request replaced it. Then initialize() returns false with supersededAbort() set,
    // no backend marked as failed, and an NGX core it created kept for the next build.
    void setSupersededCheck(std::function<bool()> check){supersededCheck_=std::move(check);}
    bool supersededAbort()const{return supersededAbort_;}
    // Startup preparation can use a separate allocator/fence ring on the same
    // queue. Transfer only a prepared graph whose private ring has drained.
    bool warmCapture();
    bool useRenderRing(gfx::CommandSlotRing& ring);
    // After draining the presenter, retire the provisional graph on a private
    // ring on the same queue.
    void shutdownCapturePreview(gfx::CommandSlotRing& retirementRing);
    // Uploads a .cube payload (size^3 RGB triples, 0..1) into the optional 3D
    // LUT the ingest shader samples. Without a LUT the strength stays 0.
    bool setColorLut(const float* rgb,unsigned size,unsigned instance=0);
    bool createViews();
    // Re-activating an inactive graph must seed a new full paused evaluation;
    // caller still passes reset=true to reset all temporal histories.
    void invalidatePausedResidualCache() noexcept {
        pausedNrCacheValid_=pausedNrResidualOnly_=false;pausedNrFrame_=nullptr;pausedNrSettings_.reset();
    }

    struct FrameOutputs {
        FrameBatch batch;
        uint32_t fgCandidates=0,fgEvaluated=0,fgSkippedBeforeEval=0,fgSkippedForReset=0;
        bool historyReset=false,fgRecovery=false,fgBudgetSeed=false,fgReduced=false,fgFast=false,fgMixedFallback=false,fgFastForBudget=false;
        ResetReason detectedReset=ResetReason::None;
        int measuredContentRate=0;
        double ptsMs = 0.0;
        double fromPtsMs = -1;             // area frame generation: in the file, the picture the batch starts from
        uint32_t videoSlot = 0;            // videoFrame[videoSlot] holds this real frame
        uint64_t videoFenceValue = 0;      // ring fence covering the video work
        bool hasGenerated = false;
        double generatedPtsMs = 0.0;       // strict midpoint of prev/current PTS
        uint32_t genSlot = 0;              // genFrame[genSlot] holds the DLSSG output
        uint64_t genFenceValue = 0;
        Microsoft::WRL::ComPtr<ID3D12Fence> videoFenceObject,genFenceObject;
        bool gpuComplete()const {
            return fenceComplete(videoFenceObject.Get(),videoFenceValue)&&
                fenceComplete(genFenceObject.Get(),genFenceValue);
        }
        uint64_t realFrameIndex = 0;
        bool passthrough = false;          // VEYRA_GRAPH_OFF: metadata only, no GPU work
    };

    // Processes one decoded frame. `ptsMs` is the frame PTS in the source
    // stream time base converted to milliseconds by the caller (the graph
    // does not own the demuxer). `reset` marks the first frame of a new
    // temporal epoch (open/seek/...): NVOF/FG history is not consumed.
    // Returns false on hard failure (run verdict must FAIL).
    // Reduced: the full group does not fit its deadline but one midpoint
    // frame does. Run a presentable 2X group WITHOUT resetting history
    // (fg_harness --fg-planar-alt verified 5/1/5 alternation keeps correct
    // interpolation positions). The pair keeps its true A/B PTS; only the
    // number of outputs changes, and it is reported as previewFgMultiplier.
    // Fast: the faster VFG model for this pair, its frame would miss the refresh.
    // FastForBudget: the same because the budget rejected the chosen model.
    // MixedForBudget: 3X/4X VFG High stepped down to High+Medium mixed instead of 2X.
    enum class FgDecision { Skip, Evaluate, Seed, Reduced, ReducedFast, Fast, FastForBudget, MixedForBudget };
    using FgAdmission=std::function<FgDecision(const FrameBatch&,bool warmingHistory)>;
    // `hardwareSurface` carries the decoded texture for paths whose surface
    // does not travel inside the AVFrame (D3D11VA). It must be provided exactly
    // when frame->format == AV_PIX_FMT_D3D11 and is unused otherwise.
    // Optional owner-thread checkpoint: may present an older leased frame on
    // an independent command ring only. Must not re-enter process, reset,
    // timing collection, or structural/settings mutation. Resolving an old
    // lease's status and recording its consumer fence are allowed. Never retained.
    bool process(const AVFrame* frame, double ptsMs, bool reset, FrameOutputs& out, uint64_t sourceFrameId = 0, const ColorDescription* color = nullptr, const HardwareSurfaceInput* hardwareSurface = nullptr, bool retainReferences = true, const FgAdmission& admitFg = {}, unsigned previewMultiplier = 0, bool pausedResidualRefresh = false, const std::function<void()>& previewCheckpoint = {}, const AVFrame* doviEl = nullptr, const DoviP7Constants* doviP7 = nullptr,
                 bool deferVfgBorderFlow = true);
    // Area frame generation gives out the picture areaDelay() pictures back; the first calls
    // after a reset return an empty batch.
    bool areaFgActive()const{return areaFg_!=nullptr;}
    static int areaDelay();
    // PTS of the picture the next call gives out; `fallback` while there is none waiting.
    double areaNextPtsMs(double fallback)const;
    size_t areaWaiting()const{return areaWaiting_.size();}
    // While the picture is compared with its source only real pictures are shown: each then comes out at
    // once with its references. Every change starts over (reset).
    bool areaComparing()const{return areaComparing_;}
    void setAreaComparing(bool on){areaComparing_=on;areaWaiting_.clear();areaTimes_.clear();if(on)areaNext_=unsigned(realFrameIndex_%2);}
    // 2 leaves out every second output from the next picture on (AreaFgLoad), 4 three of four.
    void setAreaEvery(uint32_t every){areaEvery_=std::max(1u,every);}
    uint32_t areaEvery()const{return areaEvery_;}
    // Set when area frame generation was asked for and the ordinary one runs instead.
    const std::string& areaFgUnavailable()const{return areaFgUnavailable_;}
    bool areaFgBlockedByProtection()const;
    bool areaFgBlockedByCard()const;
    // The next picture does not follow from the last one: NR, SR and flow start over with it. Unlike a
    // reset, the pictures waiting in area frame generation stay.
    void breakHistory(){historyBreak_=true;}
    // Batches that can wait for their time at once.
    unsigned outputBatches()const{return areaFg_?areaBatches_:2u;}
    // Its pictures in one row: the real ones first, then the generated ones.
    unsigned outputIndex(unsigned slot,bool generated)const{return slot+(generated?outputBatches():0u);}
    ID3D12Resource* outputResource(unsigned index)const{
        return index<outputBatches()?videoFrameResource(index):generatedFrameResource(index-outputBatches());
    }
    bool nextFrameSlotAvailable()const {
        if(areaFg_)return areaPool_[areaNext_].available(true);
        const unsigned slot=unsigned(realFrameIndex_%2);
        if(presentationFences_[slot]&&presentationFences_[slot]->GetCompletedValue()<presentationValues_[slot])return false;
        if(!realLeases_[slot].expired())return false;
        for(unsigned i=slot;i<kGeneratedPoolSlots;i+=2)if(!generatedLeases_[i].expired())return false;
        return true;
    }
    uint64_t presentationReadyFence(unsigned slot,bool generated)const {
        if(areaFg_){auto lease=areaPool_[slot%areaBatches_].lease(slot/areaBatches_,generated);return lease?lease->readyFence:0;}
        if(generated&&slot<kGeneratedPoolSlots){if(auto lease=generatedLeases_[slot].lock())return lease->readyFence;}
        if(!generated){if(auto lease=realLeases_[slot%2].lock())if(lease->readyFence&&lease->readyFenceObject)return lease->readyFence;}
        return uploadFences_[slot%2];
    }
    ID3D12Fence* presentationReadyFenceObject(unsigned slot,bool generated)const;
    void presentationSubmitted(unsigned slot,ID3D12Fence* fence,uint64_t value){
        if(areaFg_){auto& batch=areaPool_[slot%areaBatches_];batch.presented=fence;batch.presentedValue=value;return;}
        presentationFences_[slot%2]=fence;presentationValues_[slot%2]=value;
    }
    // Nonblocking. The scheduler polls at a GPU-ready/deadline boundary; no
    // full image readback and no waits inside the graph's individual passes.
    bool resolveGeneration(FrameOutputs& out);
    // Resolve one leased frame without waiting for later MFG subframes.
    // Full-batch consumers (export/file accounting) still use resolveGeneration.
    bool resolveFrame(FrameOutputs& out,uint32_t index);
    bool applySettings(const engine::EnhancementSettings&, const EnhanceGraphDesc* planned = nullptr);
    // Hot in-place NR Model Lab weight reload: delta-patches the private weight
    // buffer (< 2 ms) and recreates only the affected NR feature handle(s) without
    // unloading the DLL or tearing down SR, VFG, NVOF, or D3D12 textures.
    bool reloadNrModelLab(const engine::EnhancementSettings& requested, const EnhanceGraphDesc& nextDesc);
    bool selectAutoNrLevel(unsigned level);
    bool autoNrPoolReady()const{return nrAutoPoolReady_;}
    unsigned autoNrLevel()const{return nrAutoLevel_;}
    // NR inference reuse (NrReuse.h): active only in a preview graph built with
    // a mode other than Off and a supported NR chain. Auto takes its level
    // from the engine; a manual mode pins it. Empty reason: active or not asked.
    bool nrReuseActive()const{return nrReusePass_&&!nrReuseLimited();}
    bool nrReuseAutomatic()const{return nrReuseActive()&&desc_.nrReuse==engine::NrReuseMode::Auto;}
    unsigned nrReuseLevel()const{return nrReuseScheduler_.level();}
    // The last processed frame reused instead of inferring. A paused picture
    // must be fully inferred, so the engine re-renders such a frame on pause.
    bool nrReuseLastFrameReused()const{return nrReusePass_&&nrReuseScheduler_.lastReused();}
    void setNrReuseLevel(unsigned level);
    std::string_view nrReuseUnavailable()const{
        return nrReusePass_&&nrReuseLimited()?"NR fine-tune absolute limits":std::string_view(nrReuseUnavailable_);
    }
    Extent autoNrExtent()const{return nrAutoPoolReady_&&desc_.nrAutoPoolLayer?desc_.nrLayersExtent[*desc_.nrAutoPoolLayer]:Extent{};}

    // s10 ownership-order teardown: NVOF fence drain must happen BEFORE this
    // call (it needs the ring and out-fence alive). Releases features, NVOF
    // (unregister -> textures -> destroy/unload), NGX params/shim/core, and
    // all graph textures in the proven staged order.
    void shutdown();

private:
    std::function<bool()> supersededCheck_;
    bool supersededAbort_=false;
    bool supersededAt(const char* stage);
public:
    struct Metrics {
        uint64_t nrEvaluateCount = 0;
        uint64_t pausedNrResidualReuses = 0;
        uint64_t srEvaluateCount = 0;
        uint64_t nvofExecuteCount = 0;
        uint64_t amdOfExecuteCount = 0;
        uint64_t gpuDisExecuteCount = 0;
        uint64_t nvofFrameFailures = 0;
        uint64_t fgGeneratedFrames = 0;
        uint64_t fgSubmittedCandidates = 0, fgDisabledFrames = 0;
        uint64_t fgProviderDisabled = 0;
        uint64_t nrMotionFrames = 0, sceneCutCount = 0, resetCount = 0;
        uint64_t nrReuseFrames = 0, nrReuseChainedMotion = 0;
        // Deep-perf 2026-11-30: frames whose flow-independent work (RTX Video SR before
        // NR, first NR layer preparation) ran during the NVOF wait (G1), and frames whose
        // border-guard-only flow finished after the VFG Run instead of inside it (G6).
        uint64_t nvofOverlapFrames = 0, borderFlowAfterRunFrames = 0;
    };
    const Metrics& metrics() const { return metrics_; }
    const std::string& mvecSource() const { return mvecSource_; }
    bool nrCreated() const { return !nrInstances_.empty() && (nrInstances_.front()->handle() != nullptr || (nrInstances_.front()->amd && nrInstances_.front()->amd->ready())); }
    bool initialized() const { return initialized_; }
    uint32_t sourceWidth() const { return srcW_; }
    uint32_t sourceHeight() const { return srcH_; }
    uint32_t workWidth() const { return workW_; }
    uint32_t workHeight() const { return workH_; }
    bool usesPreviewDisplayResolution() const { return desc_.previewDisplayReduced; }
    uint32_t nrWidth() const {return nrW_;}
    uint32_t nrLayerCount() const {return uint32_t(nrInstances_.size());}
    uint32_t nrHeight() const {return nrH_;}
    uint32_t activeNvidiaFlowGrid() const {return nvof_?nvofGrid_:0;}
    uint32_t flowWidth() const {return nvofW_;}
    uint32_t flowHeight() const {return nvofH_;}
    uint32_t actualFlowPerf() const;
    diagnostics::FrameMetrics gpuMetrics(){gpuTimer_.collect(contextFence());return gpuTimer_.last();}
    std::vector<diagnostics::GpuFrameTiming> takeGpuTimings(){gpuTimer_.collect(contextFence());return gpuTimer_.takeCompleted();}
    void recordGpuTimings(){gpuTimer_.recordCompleted();}
    ID3D12Fence* contextFence() const;
    ID3D12Resource* baseReference(unsigned slot=0)const{return baseReferences_[slot%2].Get();}
    ID3D12Resource* sourceReference(unsigned slot=0)const{return sourceReferences_[slot%2].Get();}
    ID3D12Resource* exclusionUi(unsigned slot)const{return exclusionUi_[slot%2].Get();}
    ID3D12Resource* unmaskedVideo(unsigned slot)const{return videoFrame_[slot%2].Get();}
    ID3D12Resource* fgInput(unsigned slot) const;
    // Diagnostic SRV: xy current-to-previous pixels, z trusted, w cut.
    ID3D12Resource* hudBackgroundMotion(unsigned slot) const;
    ID3D12Resource* hudProtectionCounters(unsigned slot) const;
    bool srEnabled() const { return srEnabled_; }
    // Smart SR (SmartSr.h): detection on, whether a verdict has settled, the render
    // extent SR enlarges (empty: ordinary SR path) and the last probe's verdict.
    bool smartSrDetecting() const { return smartSrAuto_; }
    bool smartSrSettled() const { return smartSrSettled_; }
    bool smartSrBlocked() const { return desc_.smartSrBlocked; }
    Extent smartSrExtent() const { return {smartSrW_,smartSrH_}; }
    const SmartSrVerdict& smartSrVerdict() const { return smartSrVerdict_; }
    bool nrEnabled() const { return nrEnabled_ && !nrPreparing_; }
    bool nrPreparing() const { return nrPreparing_; }
    bool fgEnabled() const { return fgEnabled_; }
    bool hdrOutput() const { return desc_.hdrOutput; }
    // Whether the *source* is HDR (PQ/HLG ingress). The brightness curve is restricted
    // to real HDR sources: an SDR source has no true highlights, so the roll-off and
    // the ceiling could never engage and the control would silently do nothing.
    bool hdrInput() const { return desc_.hdrInput; }
    bool videoHdrActive() const {return desc_.convertVideoHdr();}
    // Custom: this frame took the P7 enhancement-layer reconstruction path. The present
    // blit needs it to know that its 10-bit swapchain is quantising a 12-bit signal, which
    // is the case where truncation leaves visible banding and dithering is worth doing.
    bool doviP7Active() const {return p7Ready_;}
    // Custom: static HDR output tuning. The curve is read by the present blit,
    // the metadata is sent to the display.
    const engine::HdrCurveSettings& hdrCurve() const {return desc_.hdrCurve;}
    const engine::HdrMetadataSettings& hdrMetadata() const {return desc_.hdrMetadata;}
    // Custom: whether the present blit follows the Dolby Vision level 1.
    bool doviFollow() const {return desc_.doviFollow;}
    bool doviFollowAverage() const {return desc_.doviFollowAverage;}
    // Custom (P5): the enhancement layer that arrived with the frame in flight,
    // null when this frame has none (the reconstruction then uses zero residual).
    const AVFrame* doviElFrame() const {return doviElFrame_;}
    // Colour description of the frame in flight, so the display metadata can fall
    // back to the source's own MaxCLL / MaxFALL / mastering peak.
    const pipeline::ColorDescription& sourceColor() const {return lastSourceColor_;}
    // Custom (P5): borrowed EL frame of the input in flight (see doviElFrame()).
    const AVFrame* doviElFrame_ = nullptr;
    // Custom (P5): profile 7 enhancement layer textures, uploaded per frame when
    // the reconstruction parameters for that frame are usable. The layer is
    // 4:2:0 10-bit, so luma and chroma are separate planes: a 16-bit single
    // channel texture at full size and a two-channel one at half size.
    ComPtr<ID3D12Resource> elLumaTexture_, elLumaUpload_[2];
    ComPtr<ID3D12Resource> elChromaTexture_, elChromaUpload_[2];
    // Custom (P7): MMR mapping coefficients, 18 float4s in a 1-pixel-high
    // texture (t14). The pass' constant buffer is full, and this changes at most
    // once per shot, but it is small enough to refresh every composited frame.
    ComPtr<ID3D12Resource> elCurveTexture_, elCurveUpload_[2];
    uint32_t elLumaW_ = 0, elLumaH_ = 0, elLumaPitch_ = 0;
    uint32_t elChromaW_ = 0, elChromaH_ = 0, elChromaPitch_ = 0;
    bool p7Ready_ = false;
    float p7Params_[28] = {};
    float p7Curve_[kDoviP7Components][kDoviP7CurveVec4][4] = {};
    bool uploadElLuma(ID3D12GraphicsCommandList* list, const AVFrame* frame, uint32_t parity);
    bool uploadElChroma(ID3D12GraphicsCommandList* list, const AVFrame* frame, uint32_t parity);
    bool uploadElCurve(ID3D12GraphicsCommandList* list, uint32_t parity);
    bool hdr10Output() const { return desc_.hdrOutput && (desc_.enableFg||desc_.hdrOutputMode==engine::HdrOutputMode::Hdr10); }
    DXGI_FORMAT outputFormat() const { return hdr10Output()?DXGI_FORMAT_R10G10B10A2_UNORM:desc_.hdrOutput?DXGI_FORMAT_R16G16B16A16_FLOAT:DXGI_FORMAT_R8G8B8A8_UNORM; }
    bool highQualityPresentation() const { return desc_.highQualityPresentation; }
    // Live HUD Lock: 0 off, 1 running, 2 asked for but its passes could not be created,
    // 3 asked for with a frame generation that presents on its own (XeSS), the area-wise one or none.
    int hudLockState() const { if(!desc_.hudLock)return 0; if(hudLock_)return 1; if(areaFg_||(!desc_.hudAllEffects&&(!fgEnabled_||presentSinkFg())))return 3; return 2; }
    int dynamicHudState() const {
        if (!desc_.dynamicHud) return 0;
        if (areaFg_ || (!desc_.hudAllEffects && (!fgEnabled_ || presentSinkFg()))) return 3;
        return hudLock_ && hudLock_->dynamicActive() ? 1 : 2;
    }
    bool xessEnabled() const { return desc_.enableFg && !desc_.noFeatures && !desc_.stillImage && desc_.frameGenerationBackend==engine::FrameGenerationBackend::XeSS; }
    bool fsrEnabled() const { return desc_.enableFg && !desc_.noFeatures && !desc_.stillImage && engine::fsrFrameGeneration(desc_.frameGenerationBackend); }
    bool fsrActive() const;
    bool amfFrcEnabled() const { return desc_.enableFg && !desc_.noFeatures && !desc_.stillImage && desc_.frameGenerationBackend==engine::FrameGenerationBackend::AmdFrc; }
    bool amfFrcActive() const;
    bool rifeEnabled() const { return desc_.enableFg && !desc_.noFeatures && !desc_.stillImage && desc_.frameGenerationBackend==engine::FrameGenerationBackend::Rife; }
    bool rifeActive() const;
    bool amdVfgEnabled() const { return desc_.enableFg && !desc_.noFeatures && !desc_.stillImage && desc_.frameGenerationBackend==engine::FrameGenerationBackend::AmdVfg; }
    bool amdVfgActive() const;
    // Native CUDA VFG: host time its current CUDA run segment could start, 0 when idle
    // (VfgBackend::cudaRunStartHost100ns; HAGS slice guard, 2026-12-06).
    int64_t vfgCudaRunStartHost100ns() const;
    bool vfgShouldUseDml() const;
    const char* fsrProviderVersion() const;
    const char* fsrSrProviderVersion() const;
    // XeSS generates in the present sink; FSR and DLSSG generate in the graph.
    // All backends consume the same guidance motion texture.
    bool presentSinkFg() const { return xessEnabled(); }
    // AMD FSR upscaling replaces the SR stage; it is a FidelityFX effect, not
    // an NGX feature, so it also works on non-NVIDIA adapters.
    // Double SR may run FSR in either pass; each pass is its own FidelityFX context.
    bool fsrSrRequested() const { return desc_.enableSr && !desc_.stillImage &&
        (desc_.finalSrQuality()==engine::kVideoSrFsr || desc_.firstSrRuns(engine::kVideoSrFsr)); }
    // Out of line: the backend type is only forward declared here.
    bool fsrSrEnabled() const;
    // AMD FSR4 ML upscaling via user-supplied driver DLL: Intel Arc only;
    // temporal, same low-resolution motion harness as FSR/XeSS.
    bool fsr4SrRequested() const { return desc_.enableSr && !desc_.stillImage &&
        (desc_.finalSrQuality()==engine::kVideoSrFsr4 || desc_.firstSrRuns(engine::kVideoSrFsr4)); }
    bool fsr4SrEnabled() const;
    // Requested output multiplier (2 = one generated frame). Consumed by the
    // present sink so the XeSS provider knows how many frames to generate.
    uint32_t fgMultiplier() const { return desc_.fgMultiplier; }
    ID3D12Resource* presentMotion(uint32_t slot) const { return presentMotion_[slot%2].Get(); }
    ID3D12Resource* presentDepth() const { return depthTex_.Get(); }
    bool amdObjectFlowActive() const;
    bool amdPlaneMotionActive() const;
    ID3D12Resource* amdObjectMask(uint32_t slot) const { return amdObjectMask_[slot%2].Get(); }
    ID3D12Resource* amdObjectConfidence(uint32_t slot) const { return amdObjectConfidence_[slot%2].Get(); }
    uint32_t amdObjectFlowWidth() const { return nvofW_; }
    uint32_t amdObjectFlowHeight() const { return nvofH_; }
    bool presentMotionValid(uint32_t slot) const { return presentMotionValid_[slot%2]; }
    uint64_t motionPreviousSource(uint32_t slot) const { return motionPreviousSource_[slot%2]; }
    uint64_t lastNvofSignal() const;
    bool usesComputeQueue() const;

    // Present-side access to the produced frame slots (probe sink path).
    ID3D12Resource* videoFrameResource(uint32_t slot) const;
    ID3D12Resource* generatedFrameResource(uint32_t slot) const;
    // Guidance outputs (quality statistics; diagnostic readback only).
    ID3D12Resource* flowResource() const { return flowTex_.Get(); }
    ID3D12Resource* confidenceResource() const { return confTex_.Get(); }
    // Test-only borrowed ingress output. Read after process, restore NON_PIXEL_SHADER_RESOURCE.
    ID3D12Resource* diagnosticLinearInput() const { return srcRgba_.Get(); }
    // Offline diagnostics only. Borrowed after process; restore NON_PIXEL_SHADER_RESOURCE.
    ID3D12Resource* diagnosticNrBase() const { return desc_.nrBeforeSr?srcRgba_.Get():workRgba_.Get(); }
    // Last layer's pre-temporal result; stack protection is applied afterwards.
    ID3D12Resource* diagnosticNrRaw() const { return !nrInstances_.empty()&&nrInstances_.back()->stabilised?nrInstances_.back()->temporal().raw():(!nrInstances_.empty()?nrInstances_.back()->fullTarget():residualRgba_.Get()); }
    ID3D12Resource* diagnosticNrFiltered() const { return residualRgba_.Get(); }
    ID3D12Resource* diagnosticPreSrProtection() const { return preSrProtectionRgba_.Get(); }
    ID3D12Resource* diagnosticInterNrProtection() const { return interNrProtectionRgba_.Get(); }
    ID3D12Resource* diagnosticVideoSrInput() const { return videoSrInput_.Get(); }
    ID3D12Resource* diagnosticFirstSrLinear() const { return desc_.dualSr && srEnabled_ ? srPrescaleInput() : nullptr; }
    ID3D12Resource* diagnosticVideoSrOutput() const { return videoSrOutput_.Get(); }
    ID3D12Resource* diagnosticNrLayerInput(size_t index) const { return index < nrInstances_.size() ? nrInstances_[index]->input() : nullptr; }
    ID3D12Resource* diagnosticNrLayerOutput(size_t index) const { return index < nrInstances_.size() ? nrInstances_[index]->fullTarget() : nullptr; }
    engine::NrLayerSettings diagnosticNrLayerSettings(size_t index) const {
        if(index>=nrInstances_.size())return {};
        const auto& n=*nrInstances_[index];
        const bool beforeSr=desc_.nrBeforeSr&&(!desc_.splitNrAcrossSr()||index<desc_.nrBeforeSrLayerCount());
        engine::NrLayerSettings settings{n.model,n.residualSettings,desc_.nrRuntime,n.temporalEnabled,beforeSr,n.enabled};
        if(const auto* stack=desc_.nrResidualStack(index)){
            settings.residualStack=true;
            settings.stackStrength=stack->strength;settings.stackLimit=stack->limit;settings.stackDetail=stack->detail;
        }
        return settings;
    }
    uint64_t diagnosticNrInputRevision(size_t index) const { return index<nrInstances_.size()?nrInstances_[index]->inputRevision:0; }
    D3D12_RESOURCE_STATES diagnosticResourceState(ID3D12Resource* resource) const { return tracker_.get(resource); }
    // Non-empty when the colour stage refused the referenced LUT (input space
    // does not match the content domain). The engine surfaces this in the
    // status panel so the refusal is visible, not only logged.
    const std::wstring& colorLutNotice() const { return colorLutNotice_; }
    // DLAA instances that pass the picture through instead (shown with the
    // colour status, like a refused LUT), and how many DLAA evaluations ran.
    const std::wstring& antiAliasNotice() const { return antiAliasNotice_; }
    uint64_t dlaaEvaluateCount() const;
    uint64_t dlaaMotionEvaluateCount() const;
    // Beauty nodes: a problem that disables them (shown, never only logged), and the
    // faces the shared tracker found a few frames ago (status only; the picture
    // uses this frame's GPU result).
    const std::wstring& beautyNotice() const { return beautyNotice_; }
    bool beautyNodesActive() const { return beautyNodesActive_; }
    bool beautyDetectorReady() const { return faceTracker_&&faceTracker_->ready(); }
    uint32_t beautyFaceCount() const { return faceTracker_?faceTracker_->faceCount():0; }
    uint64_t beautyDetections() const { return faceTracker_?faceTracker_->detections():0; }
    // Tests: the tracked faces (non-pixel SRV state between frames).
    ID3D12Resource* beautyFacesBuffer() const { return beautyNodesActive_?beautyFaces():nullptr; }
    ID3D12Resource* beautyShapesBuffer() const { return beautyNodesActive_?beautyShapes():nullptr; }
    bool beautyMeshReady() const { return faceTracker_&&faceTracker_->meshReady(); }
    // True when the colour stage exists in this graph (master switch on and not
    // neutral). The encoder uses it to dither its 8/10-bit conversion output.
    bool colorGradeActive() const { return colorActive_||additionalColorActiveCount_!=0||tailColorActiveCount_!=0||preNrColorActiveCount_!=0||preSrColorActiveCount_!=0||interNrColorActiveCount_!=0||sourcePostColorActiveCount_!=0; }
    // Effective dither step for the 8/10-bit output paths (0 = no dither).
    float outputDitherStep() const;
    // Isolated diagnostics only: existing constant guidance, borrowed lifetime.
    // A caller writing before the first real frame must restore COMMON state.
    ID3D12Resource* diagnosticDepthResource(bool frameGeneration) const { return frameGeneration?depthTex_.Get():nrZeroDepth_.Get(); }
    // Test-only: FlowRefine output (flow extent RGBA16F: vector, cost, forward-backward disagreement).
    ID3D12Resource* diagnosticRefinedFlow() const { return fgFlowRefined_.Get(); }
    uint32_t nvofRawWidth() const { return rawW_; }
    uint32_t nvofRawHeight() const { return rawH_; }

    // Teardown/diagnostics accessors: the s10 NVOF out-fence drain runs while
    // the ring/fence/event are alive, i.e. BEFORE shutdown().
    ID3D12Fence* nvofOutFenceResource() const { return nvofOutFence_.Get(); }
    HANDLE nvofOutEventHandle() const { return nvofOutEvent_; }
    bool nvofSessionInitialized() const;
    uint64_t nvofNextOutValue() const;
    uint64_t nrCreateResult() const { return nrResult_; }
    uint64_t failedNgxResult() const;
    bool vfgAdaMediumMemoryFault() const;
    const std::wstring& driverRequirementNotice() const {return driverRequirementNotice_;}
    // DLSS-G performance mode (ngx/DlssgLite.h): 0 not requested, 1 active,
    // 2 runtime missing, 3 this GPU keeps the stock runtime because the
    // multi-frame unlock does not apply to 310.9.16, 4 the performance
    // runtime was rejected and the stock runtime is running instead.
    uint32_t dlssgLiteState() const {return dlssgLiteState_;}
    bool fgCapabilityAvailable() const { return fgCapsAvailable_; }
    int fgMultiFrameCountMax() const { return fgMultiFrameMax_; }
    // Scenario toggles (probe/UI): gates only; the feature handles stay alive.
    // setNrEnabled also refreshes the section-5 blit SRV (slot 2) so the
    // videoFrame source follows workRgba (NR off) or finalRgba (NR on).
    bool setNrEnabled(bool on);
    void setFgEnabled(bool on) { fgEnabled_ = on && !desc_.stillImage; }
    bool fgCreated() const;
    bool vfgFastReady() const;
    engine::FailedBackend failedBackend() const { return failedBackend_; }
    bool nrModelLabFailed() const { return nrModelLabFailed_; }
    uint8_t nrModelLabModels() const { return nrModelLabModels_; }

private:
    bool nrPreparing_=false;
    bool pendingNrEnabled_=false;
    engine::FailedBackend failedBackend_=engine::FailedBackend::None;
    bool createResources();
    bool initZeroAndDepthTextures();
    bool needsExternalFlow() const;
    bool borderGuardUsesOwnFastFlow() const;
    bool ensureComparisonReferences();
    bool prepareNvofGrid();
    bool initNvof();
    bool createFgMotionResources();
    Extent firstSrMotionExtent() const;
    bool initNgxFeatures(const std::atomic<bool>* rdna3StartupCancel);
    bool initFsrSr();
    bool initXessSr();
    bool initFsr4Sr();
    bool initSpatialSr();
    bool initFsrFg();
    bool initVfg();
    bool initAmdVfg();
    bool initAmfFrc();
    bool initRife();
    std::unique_ptr<VfgBackend> vfgBackend_;
    std::unique_ptr<VfgAmdDmlBackend> amdVfgBackend_;
    // RTX 40 series: opens the Blackwell-only multi-frame gate in the mapped
    // DLSS-G runtime. Never touched on any other architecture.
    void applyAdaMfgUnlock();
    void applyAmpereMfgUnlock();
    // RTX 30 only: must run before the NGX core initializes the provider, which
    // resolves NvAPI_GPU_GetArchInfo once and caches the architecture decision.
    void prepareAmpereFgSpoof();
    bool ampereSpoofed_ = false;
    std::unique_ptr<ngx::FgCompatibilitySession> fgCompatibility_;
    bool createComputePasses();

    gfx::D3D12DeviceContext& context_;
    gfx::CommandSlotRing* ring_;
    ngx::NgxCoreCache* coreCache_ = nullptr; // non-owning; device session outlives graph
    EnhanceGraphDesc desc_{};
    bool initialized_ = false;

    uint32_t srcW_ = 0, srcH_ = 0, workW_ = 3840, workH_ = 2160;
    uint32_t srInW_ = 0, srInH_ = 0, srOutW_ = 0, srOutH_ = 0; // RTX Video SR input/result
    bool srPrescaleActive()const{return srInW_!=(desc_.dualSr?desc_.firstSrWidth:srcW_)||srInH_!=(desc_.dualSr?desc_.firstSrHeight:srcH_);}
    bool srResolveActive()const{return srOutW_!=workW_||srOutH_!=workH_;}
    uint32_t nrW_=0,nrH_=0;
    uint32_t nvofW_ = 0, nvofH_ = 0, rawW_ = 0, rawH_ = 0, nvofGrid_ = 4, selectedGrid_ = 4;
    bool srEnabled_ = false, nrEnabled_ = false, fgEnabled_ = false, nvofStandalone_ = false;
    size_t lumaPitch_ = 0, chromaPitch_ = 0, lumaSize_ = 0, chromaSize_ = 0, dPitch_ = 0;

    // Uploads + textures (creation order matters for teardown).
    ComPtr<ID3D12Resource> upLuma_[2];
    ComPtr<ID3D12Resource> upChroma_[2];
    ComPtr<ID3D12Resource> upDepth_;
    ComPtr<ID3D12Resource> upZeroDepth_;
    ComPtr<ID3D12Resource> upZeroMotion_;
    ComPtr<ID3D12Resource> lumaTex_;
    ComPtr<ID3D12Resource> chromaTex_;
    ComPtr<ID3D12Resource> srcRgba_;
    // Preserve the ungraded decode at FP32 when the first enabled grade is an
    // independent instance; later passes still use the RGBA16F chain.
    ComPtr<ID3D12Resource> preGradeRgba_;
    ComPtr<ID3D12Resource> rgbTex_,upRgb_[2];
    uint8_t* mappedRgb_[2]={};
    size_t rgbPitch_=0;
    ComPtr<ID3D12Resource> workRgba_;
    ComPtr<ID3D12Resource> videoSrInput_,videoSrOutput_;
    ComPtr<ID3D12Resource> srPrescaled_; // linear second-SR input: the double SR reduction of the first result
    // Smart SR (SmartSr.h): probes every kSmartSrProbeInterval frames; after
    // kSmartSrProbeStreak equal votes the render extent (smartSrW_ x smartSrH_,
    // top-left of the source-sized srPrescaled_) follows. The descale inverts the
    // source's own upscale (smartSrScaler_), rows into smartSrMid_ (coded, render width x
    // source height), columns into srPrescaled_. A zero extent keeps the ordinary
    // SR of the whole source (or the same-size copy of a raw frame).
    bool smartSrAuto_ = false, smartSrSettled_ = false;
    SmartSrAxis smartSrX_, smartSrY_;
    ComPtr<ID3D12Resource> smartSrMid_;
    uint32_t smartSrW_ = 0, smartSrH_ = 0;
    SmartSrScaler smartSrScaler_ = SmartSrScaler::Bilinear;
    std::vector<SmartSrAxis> smartSrProbeAxes_;  // inverse taps per candidate width, then the aligned 2x probe
    ComPtr<ID3D12Resource> smartSrProbeReduced_, smartSrProbeStats_;
    ComPtr<ID3D12Resource> smartSrProbeReadback_; // one probe at a time
    bool smartSrProbePending_ = false;            // recorded, not collected yet
    size_t smartSrProbeCursor_ = 0;               // time-sliced candidate batch cursor
    uint64_t smartSrProbeFence_ = 0;              // ring fence value that covers it (0: not known yet)
    uint64_t smartSrProbeFrames_ = 0, smartSrProbeCount_ = 0;
    SmartSrTarget smartSrProbeTarget_{};
    uint32_t smartSrProbeStreak_ = 0;
    uint32_t smartSrKeptVotes_ = 0, smartSrNoneVotes_ = 0, smartSrOtherVotes_ = 0, smartSrFlatProbes_ = 0; // since the last report
    SmartSrVerdict smartSrVerdict_{};
    void collectSmartSrProbe();
    ComPtr<ID3D12Resource> firstSrInput_,firstSrOutput_,firstSrLinear_;
    // Double SR temporal passes: a first DLSS SR pass takes motion in its output
    // pixels (first result), a second FSR pass in its render pixels (SR input).
    ComPtr<ID3D12Resource> firstSrFlow_,secondSrFlow_;
    UINT firstSrFlowSet()const{return 3+UINT(nrInstances_.size());}
    UINT secondSrFlowSet()const{return 4+UINT(nrInstances_.size());}
    UINT dlaaFlowSet(UINT index)const{return secondSrFlowSet()+1+index;}
    ComPtr<ID3D12Resource> videoHdrInput_,videoHdrOutput_;
    ComPtr<ID3D12Resource> residualRgba_,nrFlow_,baseFlow_;
    bool hasBaseFlow_=false;
    bool hasGraphState_=false;
    ComPtr<ID3D12Resource> preSrProtectionRgba_;
    ComPtr<ID3D12Resource> interNrProtectionRgba_;
    // NR layers. One entry means the single-layer product path; the probe in
    // tools/nr_probe verified several handles coexist on one snippet session.
    std::vector<std::unique_ptr<NrInstance>> nrInstances_;
    std::array<std::unique_ptr<NrInstance>,5> nrAutoPool_;
    unsigned nrAutoLevel_=0;
    bool nrAutoPoolReady_=false,nrAutoResetPending_=false;
    bool createNrFeature(NrInstance& layer);
    bool createAutoNrPool();
    bool lmxxfNr_ = false;
    bool submitGraph(uint32_t slot);
    // The layer count the current graph was built with, so a settings change
    // that adds or removes a layer is detected as a rebuild.
    uint32_t nrLayerCount_=1;
    ComPtr<ID3D12Resource> presentMotion_[2];
    std::array<ComPtr<ID3D12Resource>,2> amdObjectMask_;
    std::array<ComPtr<ID3D12Resource>,2> amdObjectConfidence_;
    bool presentMotionValid_[2]={};
    // FG motion with the optical-flow source (XeSS present path, and graph DLSS/FSR/ANR since
    // 2026-11-13): per-pixel refined NVOF or FidelityFX vectors with disocclusion fill
    // (FlowRefine/FlowFill), never zeroed. NR/SR keep the validated baseFlow_, except on
    // RDNA4 with FidelityFX flow (refinedSharedFlow_).
    // desc.fgMotionRefine=false (or VEYRA_TEST_FLOW_REFINE=0) restores the previous input.
    bool flowRefine_=false;
    bool refinedSharedFlow_=false; // NR/SR adapt from the refined+filled flow
    bool srDensifiedFlow_=false;   // A/B, SR keeps the block flow at full flow extent
    bool amdRdna4Flow_=false;      // RDNA4 + FidelityFX flow: refined shared flow, sub-pixel and median apply
    bool amdNrMotionRefine_=false; // RDNA4 AMD NR Fast History requires FlowRefine even when AMD plane/object flow serves FG
    ComPtr<ID3D12Resource> fgFlowRefined_,fgFlowFilled_,fgBaseFlow_;
    ComPtr<ID3D12Resource> fgFlowSubpixel_; // sub-pixel refined flow (flow extent)
    // NVOF backward output (previous->current) for the refinement's forward-backward check
    // (uncovered background). Only with flowRefine_; VEYRA_TEST_FLOW_CONSISTENCY=0 leaves
    // NVOF forward-only (photometric refinement). NR/SR never read it.
    bool flowConsistency_=false;
    ComPtr<ID3D12Resource> nvofReverseTex_,nvofReverseCostTex_;
    // FidelityFX flow has no backward output: FlowClaim's previous-frame claims stand in
    // for the forward-backward check (same VEYRA_TEST_FLOW_CONSISTENCY switch).
    bool flowClaims_=false;
    ComPtr<ID3D12Resource> fgFlowClaims_,fgFlowAgreement_;
    uint64_t motionPreviousSource_[2]={},previousSource_=0;
    ComPtr<ID3D12Resource> proxyTex_;
    ComPtr<ID3D12Resource> neuralTex_;
    ComPtr<ID3D12Resource> finalRgba_;
    ComPtr<ID3D12Resource> videoFrame_[2];
    ComPtr<ID3D12Resource> confTex_;
    ComPtr<ID3D12Resource> flowTex_;
    ComPtr<ID3D12Resource> depthTex_;
    ComPtr<ID3D12Resource> genFrame_[kGeneratedPoolSlots];
    ComPtr<ID3D12Resource> hudDetectionSource_[2];
    ComPtr<ID3D12Resource> exclusionVideo_[2],exclusionScratch_,exclusionUi_[2];
    ComputePass exclusionPass_;
    void composeExclusion(ID3D12GraphicsCommandList*,unsigned outputIndex,unsigned rawParity,bool ui,bool historyValid,bool newerHud=false);
    ComPtr<ID3D12Resource> fgDisable_[kGeneratedPoolSlots],fgDisableReadback_[kGeneratedPoolSlots],fgDisableInit_;
    std::array<const volatile uint8_t*,kGeneratedPoolSlots> fgDisableMapped_{};
    ComPtr<ID3D12Resource> nrZeroMotion_;
    ComPtr<ID3D12Resource> nrZeroDepth_;
    ComPtr<ID3D12Resource> nvofRawTex_;
    ComPtr<ID3D12Resource> nvofCostTex_;
    ComPtr<ID3D12Resource> nvofInA_;
    ComPtr<ID3D12Resource> nvofInB_;
    uint8_t* mappedLuma_[2] = {};
    uint8_t* mappedChroma_[2] = {};
    std::vector<uint8_t> nv12Buf_;

    ComputePass yuvPass_, encPass_, decPass_, blitPass_, uploadPass_, densifyPass_;
    ComputePass amdHdrEncodePass_, amdHdrRestorePass_;
    float toneMapPeakNits_=0; // latched per graph/source; never varies with frame brightness
    ComputePass rgbPass_,hdrVideoSrPass_;
    ComputePass srPrescalePass_,srResolvePass_;
    ComputePass workReducePass_;   // source -> display-capped preview extent
    bool srResolveSrgb_ = false; // Sampling the SDR SR result decodes sRGB before filtering.
    ComputePass smartSrPass_;                   // SmartSrReduce: descale rows / columns
    ComputePass smartSrProbeReducePass_, smartSrProbeResidualPass_;
    ComputePass firstSrRestorePass_;
    ComputePass downsamplePass_,downsampleEncodePass_,downsampleEncode2xPass_,downsampleEncode3To2Pass_,residualPass_,stackProtectionPass_,flowAdaptPass_;
    ComputePass flowRefinePass_,flowFillPass_,fgFlowAdaptPass_,flowClaimPass_;
    ComputePass flowSubpixelPass_;
    // 3x3 median of layer 0's motion for the AMD NR Fast History.
    ComputePass amdMotionMedianPass_;
    ComPtr<ID3D12Resource> amdNrMotion_;
    bool subpixelFlow_=false;
    // Stage-5 output stabiliser (anti-flicker). Constructed only when the
    // setting is non-zero; a default (0) session never allocates it and the
    // dispatch is skipped, so the disabled path is unchanged.
    std::unique_ptr<NrHoldPass> nrHoldPass_;
    // NR inference reuse: constructed only for a preview graph that asked for
    // it and whose NR chain qualifies (createNrReusePass), so every other
    // graph records exactly the commands it did before.
    std::unique_ptr<NrReusePass> nrReusePass_;
    NrReuseScheduler nrReuseScheduler_;
    bool nrReuseKeyValid_=false; // the previous frame inferred and stored its chain
    double nrReuseInferredPts_=0; // PTS of the last frame that ran NR inference
    std::string nrReuseUnavailable_;
    bool nrReuseLimited() const;
    std::string nrReuseIneligibility() const;
    // 纹理 / 清晰度 / 去朦胧 of the list grade fused into input conversion (srcRgba_).
    ColorDetailPass colorDetail_;
    // The texture the rest of the graph reads as "the NR result". Without the
    // stabiliser this is residualRgba_; with it, the stabilised copy the pass
    // produces. Set once per frame, read by the SR/FG/tail bindings below.
    ID3D12Resource* nrOutputView_=nullptr;
    bool createNrHoldPass();
    bool createNrReusePass();
    // --- colour grade (v4): CPU-baked tables read by the ingest shaders -----
    bool colorActive_=false;
    std::wstring colorLutNotice_;
    bool colorDirty_=true;
    ColorGradeTables colorTables_;
    ComPtr<ID3D12Resource> colorCurveTex_,colorHueTex_,colorLumTex_,colorLutTex_;
    // Only write the upload resources of the acquired (completed) command slot.
    std::vector<std::array<ComPtr<ID3D12Resource>,3>> colorTableUploads_;
    unsigned colorLutSize_=0;
    std::vector<float> colorLutUpload_;
    unsigned colorLutPending_=0;
    std::array<ComPtr<ID3D12Resource>,2> colorLutStaging_{};
    unsigned colorLutStagingSlot_=0;
    bool createColorResources();
    bool createAdditionalColorResources();
    bool createNodeColorResources();
    std::array<std::unique_ptr<ColorGradeInstance>,engine::kMaxColorInstances-1> additionalColorInstances_{};
    std::array<ComPtr<ID3D12Resource>,2> colorScratch_{};
    unsigned additionalColorActiveCount_=0;
    // Indexed by settings identity (including disabled slots), not compact
    // resource ordinal. Only enabled non-ingress nodes allocate resources.
    std::array<std::unique_ptr<ColorGradeInstance>,engine::kMaxColorInstances> nodeColorInstances_{};
    std::array<ComPtr<ID3D12Resource>,engine::kMaxColorInstances> nodeColorOutputs_{};
    unsigned tailColorActiveCount_=0,preNrColorActiveCount_=0,preSrColorActiveCount_=0,interNrColorActiveCount_=0,sourcePostColorActiveCount_=0;
    // Same-size passes per insertion slot, in plan order (EnhanceGraphDesc::slotOfStep).
    // Each pass reads the previous pass's output; the slot output is the last one.
    struct SlotPass {
        uint32_t step=0;engine::EffectType type=engine::EffectType::Color;uint32_t parameter=0;ID3D12Resource* output=nullptr;
        uint32_t width=0,height=0,resource=0; // output extent; resource ordinal of the plan step
    };
    std::vector<SlotPass> sourcePostPasses_,preSrPasses_,preNrPasses_,tailPasses_;
    std::array<std::vector<SlotPass>,engine::kMaxNrInstances> interNrPasses_{};
    ID3D12Resource* sourcePostOutput_=nullptr; // source size, after the input conversion
    bool slotPassesActive() const {
        if(!sourcePostPasses_.empty()||!preSrPasses_.empty()||!preNrPasses_.empty()||!tailPasses_.empty())return true;
        for(const auto& passes:interNrPasses_)if(!passes.empty())return true;
        return false;
    }
    ID3D12Resource* chainSlotViews(const std::vector<SlotPass>& passes,ID3D12Resource* input,const char* where);
    bool dispatchSlotPasses(ID3D12GraphicsCommandList* list,const std::vector<SlotPass>& passes,unsigned slot,
                            const char* where,bool log,bool reset);
    ComputePass videoDenoisePass_;
    ComPtr<ID3D12Resource> videoDenoiseOutput_;
    ID3D12Resource* videoDenoiseInput_=nullptr;
    bool createVideoDenoise(uint32_t width,uint32_t height);
    // Indexed by anti-aliasing parameter ordinal, like the node Color instances.
    std::array<std::unique_ptr<AntiAliasPass>,engine::kMaxAntiAliasInstances> antiAliasPasses_{};
    std::array<ComPtr<ID3D12Resource>,engine::kMaxAntiAliasInstances> antiAliasOutputs_{};
    bool createAntiAlias(uint32_t parameter,uint32_t width,uint32_t height);
    // DLAA instances (user request 2026-11-08), by the same parameter ordinal:
    // DLSS SR created at the instance's own size in its DLAA mode. Motion is this
    // frame's optical-flow field of that size (none: zero motion and a reset, so
    // no history is reused); a copy where DLSS cannot run (still images, no NGX
    // feature), and antiAliasNotice_ says so.
    struct SignedHdrRestore { ComPtr<ID3D12Resource> raw; ComputePass pass; };
    bool createSignedHdrRestore(SignedHdrRestore& restore,uint32_t width,uint32_t height);
    void bindSignedHdrRestore(SignedHdrRestore& restore,ID3D12Resource* input,ID3D12Resource* output);
    void finishTemporalOutput(ID3D12GraphicsCommandList* list,SignedHdrRestore& restore,ID3D12Resource* output);
    struct DlaaInstance {
        std::unique_ptr<ngx::DlssSrBackend> backend;
        ComPtr<ID3D12Resource> zeroMotion,depth,adaptedMotion;
        SignedHdrRestore hdr;
        ID3D12Resource* input=nullptr;
        uint32_t width=0,height=0;
        bool copy=false,motionLogged=false;
        uint64_t evaluations=0,motionless=0;
    };
    std::array<DlaaInstance,engine::kMaxAntiAliasInstances> dlaa_{};
    std::wstring antiAliasNotice_;
    // This frame's flow fields are written (the frame's haveFlow), for DLAA motion.
    bool frameFlowValid_=false;
    // An enabled DLAA instance that will run DLSS (not a still image, NVIDIA).
    bool dlaaRequested() const;
    // The source-size slot runs after the optical flow when it holds DLAA.
    bool sourcePostAfterFlow() const;
    bool dispatchDlaa(ID3D12GraphicsCommandList* list,const SlotPass& pass,bool reset);
    // Beauty nodes by parameter ordinal, plus what they share: the face tracker,
    // the faces buffer (a zero buffer when the detector is unavailable) and this
    // frame's original - the picture before every effect node. Without a fused
    // grade the converted input already is that picture (srcRgba_ / preGradeRgba_
    // are never written again in the frame); with one, beautyOriginal_ receives an
    // ungraded conversion on the frames where a node restores faces.
    std::array<std::unique_ptr<BeautyPass>,engine::kMaxBeautyInstances> beautyPasses_{};
    std::array<ComPtr<ID3D12Resource>,engine::kMaxBeautyInstances> beautyOutputs_{};
    bool createBeauty(uint32_t parameter,uint32_t width,uint32_t height);
    bool createBeautyShared();
    ID3D12Resource* beautyFaces() const { return faceTracker_&&faceTracker_->ready()?faceTracker_->faces():beautyFacesFallback_.Get(); }
    ID3D12Resource* beautyShapes() const { return faceTracker_&&faceTracker_->ready()?faceTracker_->shapes():beautyShapesFallback_.Get(); }
    bool beautyRestoreRequested() const {
        for(const auto& b:desc_.beauty)if(b.restoreActive())return true;
        return false;
    }
    float beautyMinConfidence() const {
        float value=0.95f;
        for(const auto& b:desc_.beauty)if(b.enabled)value=std::min(value,b.minConfidence);
        return value;
    }
    // Re-points one slot pass at a new input (chainSlotViews, NR bypass).
    void bindSlotPassInput(const SlotPass& pass,ID3D12Resource* input);
    std::unique_ptr<beauty::FaceTracker> faceTracker_;
    ComPtr<ID3D12Resource> beautyOriginal_,beautyFacesFallback_,beautyShapesFallback_;
    ID3D12Resource* beautyOriginalSource_=nullptr;
    bool beautyNodesActive_=false,beautyOriginalValid_=false,beautyDetectFailureLogged_=false;
    std::wstring beautyNotice_;
    bool tailColorExecutionLogged_=false,preNrColorExecutionLogged_=false;
    bool preSrColorExecutionLogged_=false;
    bool interNrColorExecutionLogged_=false;
    bool sourcePostExecutionLogged_=false;
    ID3D12Resource* tailColorOutput_=nullptr; // borrowed from nodeColorOutputs_
    ID3D12Resource* preNrColorOutput_=nullptr;
    ID3D12Resource* preSrColorOutput_=nullptr;
    std::array<ID3D12Resource*,engine::kMaxNrInstances> interNrColorOutputs_{};
    ID3D12Resource* sourceStageOutput() const { return sourcePostOutput_?sourcePostOutput_:srcRgba_.Get(); }
    ID3D12Resource* nrBaseInput() const { return desc_.nrBeforeSr?sourceStageOutput():(preNrColorOutput_?preNrColorOutput_:workRgba_.Get()); }
    ID3D12Resource* preSrBaseInput() const {
        if(preSrProtectionRgba_)return preSrProtectionRgba_.Get();
        const auto before=desc_.nrBeforeSrLayerCount();
        return desc_.splitNrAcrossSr()&&before<=nrInstances_.size()?nrInstances_[before-1]->fullTarget():residualRgba_.Get();
    }
    ID3D12Resource* srStageInput() const {
        return preSrColorOutput_?preSrColorOutput_:(desc_.nrBeforeSr?preSrBaseInput():sourceStageOutput());
    }
    ID3D12Resource* srPrescaleInput() const {
        return firstSrLinear_ ? firstSrLinear_.Get() : srStageInput();
    }
    ID3D12Resource* nrLayerBase(size_t layer) const {
        if(layer<interNrColorOutputs_.size()&&interNrColorOutputs_[layer])return interNrColorOutputs_[layer];
        if(interNrProtectionRgba_&&layer==desc_.interNrProtectionTarget())return interNrProtectionRgba_.Get();
        if(desc_.splitNrAcrossSr()&&layer==desc_.nrBeforeSrLayerCount())return preNrColorOutput_?preNrColorOutput_:workRgba_.Get();
        return layer?nrInstances_[layer-1]->fullTarget():nrBaseInput();
    }
    void refreshColorTables();
    bool uploadColorTables(ID3D12GraphicsCommandList* list,uint32_t slot);
    DescriptorStager stager_;
    Microsoft::WRL::ComPtr<ID3D12Resource> sourceReferences_[2],baseReferences_[2];
    StateTracker tracker_;
    engine::ContentCadence cadence_;
    diagnostics::GpuTimer gpuTimer_;
    SwsContext* nv12Ctx_ = nullptr;

    // NVOF + NGX (owned by the graph, render-thread only).
    std::unique_ptr<ngx::NvOfSession> nvof_;
    ComPtr<ID3D12Fence> nvofOutFence_;
    HANDLE nvofOutEvent_ = nullptr;
    std::shared_ptr<ngx::NgxCoreHost> coreHost_;
    std::unique_ptr<ngx::DlssNrRuntimeAdapter> nrAdapter_;
    bool nrModelLabFailed_ = false;
    uint8_t nrModelLabModels_ = 0, nrModelLabInstalled_ = 0;
    std::unique_ptr<ngx::DlssSrBackend> srBackend_;
    std::unique_ptr<guidance::AmdOpticalFlow> amdOf_;
    std::unique_ptr<AmdFlowPyramid> amdPyr_;
    ID3D12Resource* amdRawVectors_ = nullptr;
    uint32_t amdPyrFrames_ = 0;
    bool fgMotionFallbackToZero_ = false;
    bool effectiveFgUsesFlow() const { return !fgMotionFallbackToZero_ && desc_.fgUsesFlow(); }
    std::unique_ptr<guidance::GpuDisOpticalFlow> gpuDis_;
    std::unique_ptr<ngx::VideoSrBackend> videoSrBackend_;
    std::unique_ptr<ngx::VideoSrBackend> firstVideoSrBackend_;
    // Video Effects VideoSuperRes (high bitrate / streaming families): the final
    // pass and, under double SR, the first pass when that family is chosen there.
    std::unique_ptr<VfxSrBackend> vfxSrBackend_;
    std::unique_ptr<VfxSrBackend> firstVfxSrBackend_;
    std::unique_ptr<ngx::TrueHdrBackend> videoHdrBackend_;
    std::unique_ptr<ngx::DlssFgBackend> fgBackend_;
    std::unique_ptr<gfx::FsrFgPresenter> fsrFgBackend_;
    std::unique_ptr<gfx::AmfFrcBackend> amfFrc_;
    std::unique_ptr<gfx::RifeDmlBackend> rife_;
    std::unique_ptr<HudLock> hudLock_;  // Live HUD Lock (from PushFPS)
    bool initHudLock();
    std::unique_ptr<SubtitleHold> subtitleHold_;
    std::unique_ptr<HudProtect> hudProtect_;
    bool initHudProtect();
    void composeHudProtect(ID3D12GraphicsCommandList*,unsigned slot,unsigned parity,unsigned subframe,unsigned multiplier);
    struct AreaPicture { FrameIdentity identity; double ptsMs=0; int64_t pts100ns=0; bool first=false; ResetReason cause=ResetReason::None; };
    std::unique_ptr<AreaFg> areaFg_;
    std::deque<AreaPicture> areaWaiting_;       // the front one is given out next
    AreaPicture areaLast_;
    AreaFgTimes areaGrid_;
    uint32_t areaEvery_=1;uint64_t areaOutputs_=0;
    std::vector<double> areaTimes_;             // places of the outputs after areaLast_, 0 = itself
    // The pictures of one batch: `real` the last of them, slot n, the others slot n + i * areaBatches_.
    struct AreaBatch {
        ComPtr<ID3D12Resource> real,generated[FrameBatch::Capacity-1];
        std::weak_ptr<FrameLease> realLease,generatedLeases[FrameBatch::Capacity-1];
        ComPtr<ID3D12Fence> presented;uint64_t presentedValue=0;
        std::shared_ptr<FrameLease> lease(unsigned index,bool isGenerated)const{
            return !isGenerated?realLease.lock():index<FrameBatch::Capacity-1?generatedLeases[index].lock():nullptr;
        }
        bool available(bool withPresentation)const{
            if(withPresentation&&presented&&presented->GetCompletedValue()<presentedValue)return false;
            for(const auto& waiting:generatedLeases)if(!waiting.expired())return false;
            return realLease.expired();
        }
    };
    std::array<AreaBatch,kAreaBatches> areaPool_;
    unsigned areaBatches_=2,areaNext_=0;
    bool areaComparing_=false;
    std::string areaFgUnavailable_;
    bool historyBreak_=false;
    std::string areaFgMissing()const;           // what is known before anything is created
    bool initAreaFg();
    bool processAreas(ID3D12GraphicsCommandList* list,uint32_t slot,uint32_t parity,bool first,bool references,double ptsMs,uint64_t sourceFrameId,
                      const FgAdmission& admitFg,const std::function<void()>& checkpoint,FrameOutputs& out);
    std::unique_ptr<BorderGuard> borderGuard_;
    bool initBorderGuard();
    void composeBorderGuard(ID3D12GraphicsCommandList*,unsigned generatedSlot,unsigned parity,unsigned subframe,unsigned multiplier,
                            ID3D12Resource* predicationBuffer=nullptr,UINT64 predicationOffset=0,ID3D12Resource* disableFlag=nullptr);
    std::unique_ptr<FgAntiFlicker> fgAntiFlicker_;
    bool initFgAntiFlicker();
    void composeFgAntiFlicker(ID3D12GraphicsCommandList*,unsigned generatedSlot,unsigned parity,unsigned subframe,unsigned multiplier,
                              ID3D12Resource* predicationBuffer=nullptr,UINT64 predicationOffset=0,ID3D12Resource* disableFlag=nullptr);
    void composeHudLock(ID3D12GraphicsCommandList* list,unsigned generatedSlot,unsigned heldParity,bool useNewerHud,float t);
    std::unique_ptr<gfx::FsrSrBackend> fsrSrBackend_;
    // Double SR first passes on DLSS SR / FSR (the final pass keeps the members above).
    std::unique_ptr<ngx::DlssSrBackend> firstDlssSrBackend_;
    std::unique_ptr<gfx::FsrSrBackend> firstFsrSrBackend_;
    std::unique_ptr<gfx::XessSrBackend> xessSrBackend_,firstXessSrBackend_;
    std::unique_ptr<gfx::Fsr4SrBackend> fsr4SrBackend_,firstFsr4SrBackend_;
    // Index 0 is the optional first pass, index 1 is the final or only pass.
    std::array<std::unique_ptr<NisScaler>, 2> nisSr_;
    std::array<std::unique_ptr<gfx::AmfVideoSrBackend>, 2> amfSr_;
    std::array<ComPtr<ID3D12Resource>, 2> amfSrCodedInput_, amfSrCodedOutput_;
    ComputePass amfSrTransfer_;
    void transferAmfSdr(ID3D12GraphicsCommandList*,unsigned slot,ID3D12Resource* source,
                        ID3D12Resource* destination,bool encode);
    SignedHdrRestore srHdrRestore_,firstSrHdrRestore_;
    // Constant far depth and zero motion for the temporal SR passes. The source
    // extent for a single FSR pass; under double SR the largest render/motion
    // extent of its DLSS SR / FSR passes (larger inputs are read in their subrect).
    ComPtr<ID3D12Resource> fsrSrDepth_, upFsrSrDepth_, fsrSrZeroMotion_, upFsrSrZeroMotion_;
    size_t fsrSrDepthPitch_=0;
    uint32_t fsrAuxW_=0,fsrAuxH_=0;
    NVSDK_NGX_Parameter* ngxParams_ = nullptr;
    uint64_t nrResult_ = 0;
    uint64_t fgInitResult_ = 0;
    std::wstring driverRequirementNotice_;
    uint32_t dlssgLiteState_ = 0;
    std::wstring dlssgDirectory_;
    std::wstring vsr183Directory_;
    bool vsr183Native_ = false;
    bool hdrVideoSrPq10_ = false;
    uint32_t nrSeh_ = 0;
    // Init1Ext succeeded: Shutdown1 is owed before the snippet DLL is unloaded.
    bool nrSnippetInitialized_ = false;
    bool fgCapsAvailable_ = false;
    int fgMultiFrameMax_ = 0;

    // Per-run state.
    ID3D12DescriptorHeap* captureWarmupHeap_ = nullptr; // borrowed during warmCapture
    uint64_t realFrameIndex_ = 0;
    uint64_t sceneLastSourceId_ = 0; // source id of the last scene-analysed frame
    // Only a successful explicit paused/still-frame reset may seed this.
    // Ordinary playback, source changes, failures and non-residual edits
    // invalidate it. No cross-frame/duplicate-source reuse is performed.
    bool pausedNrCacheValid_=false,pausedNrResidualOnly_=false;
    const AVFrame* pausedNrFrame_=nullptr;
    uint64_t pausedNrSourceId_=0;
    double pausedNrPts_=0;
    std::optional<engine::EnhancementSettings> lastAppliedSettings_,pausedNrSettings_;
    uint64_t epoch_ = 0;
    std::weak_ptr<FrameLease> realLeases_[2],generatedLeases_[kGeneratedPoolSlots];
    uint32_t nextListSlot_ = 0;
    uint64_t uploadFences_[2] = {};
    CaptureUploadFrame* activeGpuDirectFrame_ = nullptr;
    UINT rgbSrvSlot_ = 0;
    std::array<Microsoft::WRL::ComPtr<ID3D12Fence>,2> presentationFences_;
    std::array<uint64_t,2> presentationValues_{};
    // FFmpeg may recycle a hardware surface as soon as its AVFrame is freed.
    // Retain each imported surface until our last consumer fence completes.
    std::shared_ptr<AVFrame> hardwareInputFrames_[2];
    core::SceneCadenceAnalyzer scene_;
    std::vector<uint8_t> previousLuma_;
    // Reused per-frame scratch (sweep A4/A5): diagnostic context and the
    // 64x36 luma sample / 256-bin histogram used by scene/cadence analysis.
    diagnostics::DiagnosticEvent frameDiagnostic_;
    uint32_t diagnosticFlowPerf_=~0u;
    std::vector<uint8_t> lumaSample_;
    std::vector<double> lumaHistogram_=std::vector<double>(256,0.0);
    pipeline::ColorDescription lastSourceColor_{};
    double prevPtsMs_ = -1.0;
    bool prevValid_ = false;
    bool nvofSwap_ = false;
    bool fgHistorySkipped_ = false;
    Metrics metrics_{};
    std::string mvecSource_ = "nvof";
};

} // namespace veyra::pipeline
