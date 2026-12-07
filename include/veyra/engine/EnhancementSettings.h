#pragma once
#include "veyra/engine/NrFineTuneSettings.h"
#include "veyra/engine/NrModelLabSettings.h"
#include "veyra/engine/VideoHdrSettings.h"
#include "veyra/engine/HdrOutputTuning.h"
#include <cmath>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <optional>
#include "veyra/pipeline/ResolutionPlan.h"
#include "veyra/source/CaptureBuffer.h"
#include "veyra/engine/ColorSettings.h"
#include "veyra/engine/AntiAliasSettings.h"
#include "veyra/engine/VideoDenoiseSettings.h"
#include "veyra/engine/BeautySettings.h"
namespace veyra::engine {
inline constexpr uint32_t kMaxColorInstances = 6;
inline constexpr uint32_t kMaxNrInstances = 4;
// Anti-flicker route for the NR temporal pass. The tiers come from Magpie's
// DLSSNRTemporal (GPL-3.0, commit 3841698): see shaders/NrTemporal.hlsl.
//   Off        - no temporal accumulation at all.
//   Static     - accumulate only where the source is not moving; motion is
//                published immediately. The safest tier.
//   Flow       - motion-reprojected accumulation with a fixed 80 ms EMA. This is
//                the behaviour the pass had before the tiers existed, so it
//                stays the value a legacy `temporal=true` maps onto.
//   FlowPlus   - as Flow, plus a 60 ms attack / 180 ms release memory and an
//                explicit rejection of a correction whose direction reverses.
//   LowFrequency - as Flow, but the accumulated signal is a half-resolution
//                residual; this frame's high frequency rides through untouched.
enum class NrAntiFlicker : uint8_t { Off, Static, Flow, FlowPlus, LowFrequency };
// Narrowing for the wire and preset formats, which store this as one integer.
inline bool validNrAntiFlicker(NrAntiFlicker v) {
    return v>=NrAntiFlicker::Off&&v<=NrAntiFlicker::LowFrequency;
}
// NR inference reuse, realtime preview only (docs/NR_INFERENCE_REUSE_2026-11-07.md).
// A reused frame skips NR inference and carries the previous frame's NR change
// along the optical flow; the next frame always infers again. Off infers every
// frame. Auto reuses only while the preview cannot keep up. Half, Third and
// Quarter reuse one frame in every 2, 3 and 4. Export, paused frames and
// images always infer every frame whatever this says.
enum class NrReuseMode : uint8_t { Off, Auto, Half, Third, Quarter };
inline bool validNrReuseMode(NrReuseMode v) {
    return v>=NrReuseMode::Off&&v<=NrReuseMode::Quarter;
}
// Preserve persisted values 0/1/2; the old Fsr value now explicitly selects
// the 3.1 provider. Fsr4 requires a real ML provider, never an auto fallback.
// AmdFrc: AMD AMF FRC, the video frame interpolation of the AMD driver (gfx::AmfFrcBackend).
// Rife: RIFE through ONNX Runtime DirectML from runtime/rife (gfx::RifeDmlBackend).
// AmdVfg: AMD-ONLY VFG DirectML + HLSL backend (pipeline::VfgAmdDmlBackend, VendorId == 0x1002).
//   STRICT SEPARATION: NVIDIA GPUs (0x10DE) MUST stay on native CUDA Vfg = 4 and NEVER mix with AmdVfg = 8.
enum class FrameGenerationBackend { Dlss = 0, XeSS = 1, Fsr = 2, Fsr4 = 3, Vfg = 4, Anr = 5, AmdFrc = 6, Rife = 7, AmdVfg = 8 };
constexpr bool fsrFrameGeneration(FrameGenerationBackend backend) {
    return backend == FrameGenerationBackend::Fsr || backend == FrameGenerationBackend::Fsr4;
}
// Providers that generate exactly one frame per pair.
constexpr bool twoXFrameGeneration(FrameGenerationBackend backend) {
    return fsrFrameGeneration(backend) || backend == FrameGenerationBackend::AmdFrc;
}
// Not NVIDIA-only (AMD FRC and AMD VFG run on AMD GPUs only and refuse others;
// RIFE runs on any DirectML GPU).
constexpr bool crossVendorFrameGeneration(FrameGenerationBackend backend) {
    return backend == FrameGenerationBackend::Anr || backend == FrameGenerationBackend::XeSS || fsrFrameGeneration(backend) ||
        backend == FrameGenerationBackend::AmdFrc || backend == FrameGenerationBackend::Rife || backend == FrameGenerationBackend::AmdVfg;
}
// Frame generation that runs inside the present sink (external frame
// interpolation swapchain) instead of the in-graph DLSSG backend.
constexpr bool presentSinkFrameGeneration(FrameGenerationBackend backend) {
    return backend==FrameGenerationBackend::XeSS;
}
// Multipliers the UI offers. 5X is intentionally absent: the DLSS runtime
// exposes 2/3/4/6 and MFG buyers pick from those; 1 = generation off.
inline constexpr uint32_t kFgMultiplierChoices[]={1,2,3,4,6};
inline constexpr uint32_t kAnrMultiplierChoices[]={1,2,3,4,5,6};
inline constexpr uint32_t kVfgMultiplierChoices[]={1,2,3,4,5,6,7,8};
// VFG quality: 0-2 run one NvVFX model (Low/Medium/High) for every subframe.
// 3-5 are mixed tiers (3 High+Medium, 4 High+Low, 5 Medium+Low): one subframe
// per source pair, the one nearest the middle where interpolation is hardest,
// uses the first model; the others, closer to a real frame, use the second.
// Every subframe is a full VFG inference (the SDK shares nothing between
// them), so a pair costs one first-model run plus N-2 second-model runs.
inline constexpr uint32_t kVfgQualityCount=6;
inline constexpr uint32_t kDefaultVfgFlowResolution=540;
constexpr bool validVfgMediumFlowResolution(uint32_t r){return r==540||r==720||r==864||r==1080;}
constexpr bool validVfgHighFlowResolution(uint32_t r){return r==540||r==480||r==448||r==416||r==384;}
constexpr bool vfgMixedQuality(uint32_t quality){return quality>=3&&quality<kVfgQualityCount;}
constexpr uint32_t vfgPrimaryMode(uint32_t quality){return quality<3?quality:quality==5?1u:2u;}
constexpr uint32_t vfgSecondaryMode(uint32_t quality){return quality==3?1u:quality==4||quality==5?0u:vfgPrimaryMode(quality);}
// The faster VFG quality tier used when VFG auto-regulate or budget fast-fallback engages.
constexpr uint32_t vfgFastFallbackQuality(uint32_t quality){
    return vfgMixedQuality(quality)?vfgSecondaryMode(quality):(quality>0?quality-1u:0u);
}
// The subframe of a multiplier-M group that uses the first model: t=1/2 for
// even M, the one just after the middle for odd M (2X: its only subframe).
constexpr uint32_t vfgPrimarySubframe(uint32_t multiplier){return (multiplier+1)/2;}
// True when this tier loads the High NvVFX model (mode 2): High, High+Medium
// and High+Low. Low, Medium and Medium+Low do not.
constexpr bool vfgLoadsHighModel(uint32_t quality){
    return quality<kVfgQualityCount&&(vfgPrimaryMode(quality)==2||(vfgMixedQuality(quality)&&vfgSecondaryMode(quality)==2));
}
// VfgBackend CUDA context (#517). High can lock every generated frame to one
// fixed blend while it shares the device primary context, so it uses a private
// context. Ada Medium already does, so an illegal address cannot poison other
// GPU features; forceShared does not undo that isolation. forcePrivate still
// isolates a tier that would otherwise share. forceShared is the A/B escape
// (VEYRA_TEST_VFG_SHARED_CONTEXT) for the High path.
constexpr bool vfgUsesPrivateCudaContext(bool adaMedium,bool loadsHigh,bool forcePrivate,bool forceShared){
    return adaMedium||(!forceShared&&(loadsHigh||forcePrivate));
}
static_assert(vfgLoadsHighModel(2)&&vfgLoadsHighModel(3)&&vfgLoadsHighModel(4));
static_assert(!vfgLoadsHighModel(0)&&!vfgLoadsHighModel(1)&&!vfgLoadsHighModel(5)&&!vfgLoadsHighModel(6));
static_assert(vfgUsesPrivateCudaContext(false,true,false,false));
static_assert(!vfgUsesPrivateCudaContext(false,true,false,true));
static_assert(vfgUsesPrivateCudaContext(true,false,false,false));
static_assert(vfgUsesPrivateCudaContext(true,true,false,true));
static_assert(!vfgUsesPrivateCudaContext(false,false,false,false));
static_assert(vfgUsesPrivateCudaContext(false,false,true,false));
static_assert(!vfgUsesPrivateCudaContext(false,false,true,true));
inline constexpr size_t kFgMultiplierChoiceCount=sizeof(kFgMultiplierChoices)/sizeof(kFgMultiplierChoices[0]);
// Export bitrate presets in Mbps; index 0 keeps the encoder's constant-quality
// default. Labels are the UI strings for the same order.
inline constexpr uint32_t kExportBitrateChoices[]={0,6,10,16,24,40,60,100,150,200};
inline constexpr size_t kExportBitrateChoiceCount=sizeof(kExportBitrateChoices)/sizeof(kExportBitrateChoices[0]);
inline constexpr const wchar_t* kExportBitrateLabels[]={L"Auto · constant quality",L"6 Mbps",L"10 Mbps",L"16 Mbps",L"24 Mbps",L"40 Mbps",L"60 Mbps",L"100 Mbps",L"150 Mbps",L"200 Mbps"};
inline size_t exportBitrateIndex(uint32_t mbps){for(size_t i=0;i<kExportBitrateChoiceCount;++i)if(kExportBitrateChoices[i]==mbps)return i;return 0;}
// videoSrQuality values: 0 = DLSS SR, 1..4 = RTX video SR quality steps,
// 5 = AMD FSR upscaling (vendor neutral; verified on an NVIDIA adapter).
inline constexpr uint32_t kVideoSrFsr=5;
inline constexpr uint32_t kVideoSrNis=24;
inline constexpr uint32_t kVideoSrAmf10=25;
inline constexpr uint32_t kVideoSrAmf11=26;
inline constexpr uint32_t kVideoSrXess=27; // ID 6 remains reserved for the retired FSR experiment.
// 28 = AMD FSR4 ML upscaling via user-supplied amdxcffx64.dll (Intel Arc only;
// INT8 Lite model forced). Temporal, same low-resolution motion harness as FSR/XeSS.
inline constexpr uint32_t kVideoSrFsr4=28;
// Fresh SR selections use RTX Video SR medium; explicit saved selections retain
// their numeric IDs. The UI seeds FSR separately on AMD/Intel adapters.
inline constexpr uint32_t kDefaultVideoSrQuality=2;
// RTX Video SR comes in four model families, each chosen by tier (1 low,
// 2 medium, 3 high, 4 ultra). Stored values keep the SDK numbers:
// - standard 1..4: RTX Video SDK through NGX, trained on compressed video;
// - deblur 12..15: RTX Video SDK 1.8.3.0 1:1 AI deblur / sharpening (runs at
//   the source resolution; a video export may resize the result separately);
// - high bitrate 16..19 and streaming 21/23 (medium/ultra only, Ampere or
//   newer): NVIDIA VSR 1.8.3.0 native D3D12 (or legacy Video Effects fallback).
//   High bitrate skips compression clean-up to keep clean detail; streaming
//   cleans and sharpens hardest.
// RTX upscaling families support the supersample shrink. Double SR requires
// upscaling backends in both passes.
enum class VideoSrFamily : uint32_t { Standard = 0, HighBitrate = 1, Streaming = 2, Deblur = 3 };
inline constexpr uint32_t kVideoSrFamilyCount=4;
constexpr bool ngxVideoSr(uint32_t q){return q>=1&&q<=4;}
constexpr bool deblurVideoSr(uint32_t q){return q>=12&&q<=15;}
constexpr bool vfxVideoSr(uint32_t q){return (q>=16&&q<=19)||q==21||q==23;}
constexpr bool vfxVideoSrNeedsAmpere(uint32_t q){return q==21||q==23;}
constexpr bool rtxVideoSr(uint32_t q){return ngxVideoSr(q)||deblurVideoSr(q)||vfxVideoSr(q);}
// Keep the experimental preset ID readable. The D3D12 provider currently
// uses the verified VideoSR 1.0 path for both stored AMD IDs.
constexpr uint32_t currentVideoSrQuality(uint32_t quality) {
    return quality==kVideoSrAmf11?kVideoSrAmf10:quality;
}
constexpr bool amdVideoSr(uint32_t q){return q==kVideoSrAmf10||q==kVideoSrAmf11;}
constexpr bool spatialVideoSr(uint32_t q){return q==kVideoSrNis||amdVideoSr(q);}
constexpr bool lowResolutionMotionSr(uint32_t q){return q==kVideoSrFsr||q==kVideoSrXess||q==kVideoSrFsr4;}
constexpr bool validVideoSrQuality(uint32_t q){return q<=kVideoSrFsr||deblurVideoSr(q)||vfxVideoSr(q)||spatialVideoSr(q)||q==kVideoSrXess||q==kVideoSrFsr4;}
constexpr bool videoSrAvailableForSource(uint32_t q,bool stillImage,bool liveSource){
    return q!=kVideoSrXess||(!stillImage&&!liveSource);
}
constexpr bool videoSrRunsOn(uint32_t q,bool nvidia,bool amd){
    if (amdVideoSr(q)) return amd;
    return validVideoSrQuality(q) && (nvidia || lowResolutionMotionSr(q) || q==kVideoSrNis);
}
// Temporal SR reads the configured SR motion source.
constexpr bool temporalVideoSr(uint32_t q){return q==0||lowResolutionMotionSr(q);}
inline constexpr uint32_t kVfxVideoSrQualities[]={16,17,18,19,21,23};
inline constexpr uint32_t kDeblurVideoSrQualities[]={12,13,14,15};
constexpr VideoSrFamily videoSrFamily(uint32_t q){
    return deblurVideoSr(q)?VideoSrFamily::Deblur:q>=16&&q<=19?VideoSrFamily::HighBitrate:q==21||q==23?VideoSrFamily::Streaming:VideoSrFamily::Standard;
}
constexpr uint32_t videoSrTier(uint32_t q){return deblurVideoSr(q)?q-11u:q>=16&&q<=19?q-15:q==21?2u:q==23?4u:q;}
// Streaming has no low or high tier: low and medium give medium, high and ultra give ultra.
constexpr uint32_t videoSrQualityFor(VideoSrFamily family,uint32_t tier){
    tier=tier<1?1u:tier>4?4u:tier;
    return family==VideoSrFamily::Deblur?11u+tier:family==VideoSrFamily::HighBitrate?15u+tier:family==VideoSrFamily::Streaming?(tier<=2?21u:23u):tier;
}
// DLSS SR model (videoSrQuality 0 only): 0 = DLSS 4 transformer (preset K,
// what DLSS SR always used here), 1 = DLSS 4.5 second-generation transformer
// (preset M), 2 = DLSS 4.5 Ultra Performance model (preset L). Both 4.5
// models ship in the DLSS 310.5+ runtime already packaged (310.7).
inline constexpr uint32_t kDlssSrModelCount=3;
// FSR SR provider generation (kVideoSrFsr passes): Auto keeps the newest
// installed provider, Fsr31/Fsr4 pin one and never fall back. Stored values are
// the preset/wire integers, so the enum order is part of the format.
enum class FsrSrVersion : uint8_t { Auto = 0, Fsr31 = 1, Fsr4 = 2 };
inline constexpr uint32_t kFsrSrVersionCount=3;
// Capture audio ingress policy. Automatic is what the pipeline did before the
// manual selector existed; the other two exist because Dolby/DTS passthrough
// negotiation depends on the device and the console, and users reported that
// "let the capture card decide" is not reliable in practice.
enum class CaptureAudioIngress { Auto, PcmOnly, BitstreamPreferred };
constexpr std::wstring_view captureAudioIngressName(CaptureAudioIngress mode) {
    switch(mode) {
    case CaptureAudioIngress::PcmOnly: return L"Force linear PCM";
    case CaptureAudioIngress::BitstreamPreferred: return L"Bitstream first (Dolby/DTS passthrough decoding)";
    case CaptureAudioIngress::Auto: break;
    }
    return L"Auto (PCM first, bitstream decoding when needed)";
}
// Keep retired 0/1 IDs decodable; new builds migrate them to the SF slot.
// 3 remains the explicitly selected NVIDIA original, 4 the AMD backend.
enum class NrRuntime { Original = 0, Community = 1, Ampere = 2, NvidiaOriginal = 3, LmxxfAmd = 4 };
constexpr bool validNrRuntime(NrRuntime runtime) {
    return runtime == NrRuntime::Original || runtime == NrRuntime::Community ||
           runtime == NrRuntime::Ampere || runtime == NrRuntime::NvidiaOriginal || runtime == NrRuntime::LmxxfAmd;
}
// Lecram and the older RTX40 community DLL are no longer packaged. Explicit
// NVIDIA-original and AMD choices survive migration; no DLL hash loading lock.
constexpr NrRuntime currentNrRuntime(NrRuntime runtime) {
    return runtime == NrRuntime::Original || runtime == NrRuntime::Community ? NrRuntime::Ampere : runtime;
}
constexpr std::string_view nrRuntimeName(NrRuntime runtime) {
    switch(runtime) {
    case NrRuntime::Original:return "community-Lecram-RTX50";
    case NrRuntime::Community:return "community-SF-RTX20-RTX50-legacy40";
    case NrRuntime::Ampere:return "community-SF-RTX20-RTX50";
    case NrRuntime::NvidiaOriginal:return "NVIDIA-original-RTX50-310.8.0";
    case NrRuntime::LmxxfAmd:return "AMD-NR-auto"; // persisted legacy ID4, RX7000/9000 providers route by actual adapter
    }
    return "unknown";
}
enum class FlowQuality { Performance, Balanced, Quality };
enum class OpticalFlowBackend { Nvidia, AmdFidelityFx, GpuDis };
inline constexpr uint32_t kDefaultNvidiaFlowGrid = 4;
constexpr bool validNvidiaFlowGrid(uint32_t grid) { return grid == 1 || grid == 2 || grid == kDefaultNvidiaFlowGrid; }
// Persisted IDs must stay stable. 2..4 are legacy identification hints, no longer
// offered by the UI; importing/applying one uses automatic duplicate removal.
enum class ContentRate {
    Transport=0, Auto=1, Fps30=2, Fps50=3, Fps60=4,
    Capture60To30=5, Capture60To30Original=6
};
constexpr bool isCaptureHalfRate(ContentRate mode) {
    return mode==ContentRate::Capture60To30||mode==ContentRate::Capture60To30Original;
}
constexpr bool validContentRate(ContentRate mode) {
    return mode>=ContentRate::Transport&&mode<=ContentRate::Capture60To30Original;
}
constexpr ContentRate currentContentRate(ContentRate mode) {
    return mode>=ContentRate::Fps30&&mode<=ContentRate::Fps60?ContentRate::Auto:mode;
}
enum class AudioSyncMode { Automatic, Manual, Off };
enum class HdrOutputMode { Hdr10, ScRgb };
enum class MotionSource { Zero, OpticalFlow, Automatic };
constexpr bool motionUsesFlow(MotionSource source,FrameGenerationBackend backend=FrameGenerationBackend::Dlss) {
    // VFG, AMD VFG, AMD FRC and RIFE estimate motion themselves from the two pictures.
    return backend!=FrameGenerationBackend::Vfg&&backend!=FrameGenerationBackend::AmdVfg&&backend!=FrameGenerationBackend::AmdFrc&&backend!=FrameGenerationBackend::Rife&&
        (source==MotionSource::OpticalFlow||(source==MotionSource::Automatic&&backend!=FrameGenerationBackend::XeSS));
}
constexpr std::string_view frameGenerationBackendName(FrameGenerationBackend backend) {
    switch(backend) {
    case FrameGenerationBackend::Dlss: return "DLSS";
    case FrameGenerationBackend::XeSS: return "XeSS";
    case FrameGenerationBackend::Fsr: return "AMD-FSR";
    case FrameGenerationBackend::Fsr4: return "AMD-FSR4-ML";
    case FrameGenerationBackend::Vfg: return "NVIDIA-VFG";
    case FrameGenerationBackend::Anr: return "ANR-FG";
    case FrameGenerationBackend::AmdFrc: return "AMD-FRC";
    case FrameGenerationBackend::Rife: return "RIFE";
    case FrameGenerationBackend::AmdVfg: return "AMD-VFG";
    }
    return "unknown";
}
constexpr std::string_view opticalFlowBackendName(OpticalFlowBackend backend) {
    switch(backend) {
    case OpticalFlowBackend::Nvidia: return "NVIDIA_NVOF";
    case OpticalFlowBackend::AmdFidelityFx: return "AMD_FIDELITYFX_OF";
    case OpticalFlowBackend::GpuDis: return "GPU_DIS_FAST";
    }
    return "unknown";
}
struct NrSettings {
    float intensity=1,tone=1,structure=1,skin=-1;
    int32_t style=0,autoMask=0,uiCorrection=0;
    bool performance=true; // SF: B/A; AMD 0.44: Small/Original. Create-time model choice.
    bool hdrHighlightProtection = false; // NVIDIA NR HDR restore only.
    bool operator==(const NrSettings&) const = default;
};
// Create-time I32 contract, verified against both embedded models in the
// user-provided 310.9.16 runtime. Original/AMD keep their previous parameters.
constexpr int32_t nrRenderPreset(NrRuntime runtime,const NrSettings& model) {
    return currentNrRuntime(runtime)==NrRuntime::Ampere ? (model.performance?2:1) : 0;
}
constexpr bool nrUsesPerformanceModel(NrRuntime runtime) {
    return currentNrRuntime(runtime)==NrRuntime::Ampere || runtime==NrRuntime::LmxxfAmd;
}
inline std::optional<ngx::NrWeightModel> nrLabModel(NrRuntime runtime, const NrSettings& model) {
    switch (currentNrRuntime(runtime)) {
    case NrRuntime::Ampere: return model.performance ? ngx::NrWeightModel::B : ngx::NrWeightModel::A;
    case NrRuntime::NvidiaOriginal: return ngx::NrWeightModel::A;
    default: return std::nullopt;
    }
}
constexpr int32_t nrModelSelection(NrRuntime runtime,const NrSettings& model) {
    return nrUsesPerformanceModel(runtime) ? (model.performance?2:1) : 0;
}
struct NrCorrectionSettings {
    bool enabled=false,automatic=true;
    // Manual values survive switching automatic control on and off.
    float hue=1,chroma=.75f,highlight=1,compression=.75f,stability=.8f;
    // New manual protections default to zero so schema29/schema8 keep their
    // original five-control meaning. Auto presets are explicit per style.
    float neutral=0,colorKeep=0,lumaKeep=0,shadow=0,autoAmount=1;
    bool operator==(const NrCorrectionSettings&) const = default;
    bool valid() const {
        for(float v:{hue,chroma,highlight,compression,stability,neutral,colorKeep,lumaKeep,shadow,autoAmount})
            if(!std::isfinite(v)||v<0||v>1)return false;
        return true;
    }
    bool usesHistory() const {return enabled&&(automatic?autoAmount>0:stability>0);}
    bool extendedControls() const {return neutral!=0||colorKeep!=0||lumaKeep!=0||shadow!=0||autoAmount!=1;}
    static std::array<float,9> automaticValues(int32_t style) {
        // Style 1 changes contrast/neutral saturation more; style 2 leaves
        // larger colored-area drift. Preserve source chromaticity separately
        // from texture/lightness; never replace the requested model style.
        if(style==1)return {1,1,1,1,1,1,.9f,.25f,.55f};
        if(style==2)return {1,1,1,1,1,1,.95f,.2f,.4f};
        return {1,1,1,1,1,1,0,0,0};
    }
    void useAutomaticValues(int32_t style) {
        auto v=automaticValues(style);for(auto& value:v)value*=autoAmount;
        hue=v[0];chroma=v[1];highlight=v[2];compression=v[3];stability=v[4];
        neutral=v[5];colorKeep=v[6];lumaKeep=v[7];shadow=v[8];automatic=false;
    }
    std::array<float,16> constants(bool hdr=false,int32_t style=0) const {
        auto v=automatic?automaticValues(style):std::array<float,9>{hue,chroma,highlight,compression,stability,neutral,colorKeep,lumaKeep,shadow};
        if(automatic)for(auto& value:v)value*=autoAmount;
        return {enabled?1.f:0.f,v[0],v[1],v[2],v[3],v[4],automatic?1.f:0.f,hdr?1.f:0.f,
                v[5],v[6],v[7],v[8],0,0,0,0};
    }
};
struct ResidualSettings {
    float total=1,darken=1,brighten=1,color=1,luminance=1;
    NrCorrectionSettings correction{};
    NrFineTuneSettings fineTune{};
    bool operator==(const ResidualSettings&) const = default;
    bool extendedSchema() const {return total>2||correction!=NrCorrectionSettings{};}
};
inline bool validNrStack(float strength,float limit,float detail) {
    return strength>=0&&strength<=1&&limit>=0&&limit<=1&&detail>=0&&detail<=1;
}
// Fixed storage: settings also cross the export worker's shared-memory POD.
// Runtime and NR/SR order are shared by active instances, not separate adapters.
struct NrLayerSettings {
    NrSettings model{};
    ResidualSettings residual{};
    NrRuntime runtime=NrRuntime::Ampere;
    bool temporal=false,lowLatencyPairing=false,enabled=false;
    // The tier only applies when `temporal` is set; `temporal=false` forces Off.
    // Kept as a separate field so an older preset that only knew the boolean
    // keeps meaning exactly what it meant (Flow).
    NrAntiFlicker antiFlicker=NrAntiFlicker::Flow;
    pipeline::NrSizePolicy sizePolicy=pipeline::NrSizePolicy::Realtime;
    bool residualStack=false;
    float stackStrength=1,stackLimit=0,stackDetail=0;
    bool operator==(const NrLayerSettings&) const = default;
    bool usesTemporal() const {return !residualStack&&(residual.correction.enabled?residual.correction.usesHistory():temporal);}
};
enum class ExclusionContent : uint8_t { All, FrameGeneration, Hud };
enum class HudProtectMode : uint8_t { Off, Center, Regions };

struct ProtectionRect {
    float left=0,top=0,right=0,bottom=0;
    // The ellipse inscribed in the rectangle instead of the rectangle itself.
    bool ellipse=false;
    ExclusionContent content=ExclusionContent::All;
    bool empty()const{return left==right||top==bottom;}
    bool operator==(const ProtectionRect&)const=default;
};
// Shader constants for one region (NrProtection.hlsli). An ellipse is sent with
// left and right swapped: the constant layout stays the same and a rectangle's
// constants stay byte-for-byte what they were.
inline std::array<float,4> protectionConstants(const ProtectionRect& q){
    return q.ellipse?std::array<float,4>{q.right,q.top,q.left,q.bottom}:std::array<float,4>{q.left,q.top,q.right,q.bottom};
}
struct ProtectionSettings {
    bool enabled=false;
    float featherPixels=2;
    std::array<ProtectionRect,4> regions{};
    bool operator==(const ProtectionSettings&)const=default;
    std::string validate()const{
        // Upper bound is 64 px at the working extent; TiledImageProcessor keeps
        // its tile halo above this value so export tiles cannot clip the ramp.
        if(!std::isfinite(featherPixels)||featherPixels<0||featherPixels>64)return "invalid protection feather";
        // An ellipse may extend past the frame: a tiled export maps it into
        // tile space without clipping, since clipping would change its shape.
        for(auto r:regions){const float low=r.ellipse?-64.0f:0.0f,high=r.ellipse?65.0f:1.0f;
            for(float v:{r.left,r.top,r.right,r.bottom})if(!std::isfinite(v)||v<low||v>high)return "invalid protection rectangle";
            if(r.left>r.right||r.top>r.bottom)return "inverted protection rectangle";
            if(r.content>ExclusionContent::Hud)return "invalid exclusion content";
        }
        return {};
    }
};
using HudProtectRegions = std::array<ProtectionRect,5>;
inline HudProtectRegions hudProtectRegions(HudProtectMode mode,const ProtectionSettings& exclusion) {
    HudProtectRegions result{};
    if(mode==HudProtectMode::Center)result[0]={0.44f,0.40f,0.56f,0.60f};
    for(size_t i=0;i<exclusion.regions.size();++i){
        const auto& r=exclusion.regions[i];
        const bool taggedHud=exclusion.enabled&&r.content==ExclusionContent::Hud;
        if(r.empty()||(!taggedHud&&mode!=HudProtectMode::Regions))continue;
        result[i+1]=r;
        result[i+1].content=ExclusionContent::All;
    }
    return result;
}

struct EnhancementSettings {
    uint64_t revision=1;
    NrSettings model;
    ResidualSettings residual;
    ProtectionSettings protection;
    ProtectionSettings exclusion; // per-region raw, frame generation or HUD protection
    bool nr=false,sr=false;
    bool lowLatency=false; // preview only: NR before SR, opt-in
    NrRuntime nrRuntime=NrRuntime::Ampere;
    bool nrTemporal=false; // optional motion-reprojected residual stabilization
    // Which anti-flicker tier the temporal pass runs, for the flat (non-list)
    // path. Ignored when nrTemporal is false.
    NrAntiFlicker nrAntiFlicker=NrAntiFlicker::Flow;
    // Zero keeps the original flat, single-layer API byte-for-byte in use.
    // Multi-layer lists retain disabled nodes; the flat fields mirror the first
    // enabled layer (or the first node when every layer is bypassed).
    std::array<NrLayerSettings,kMaxNrInstances> nrLayers{};
    uint32_t nrLayerCount=0;
    NrModelLabSettings nrModelLab{};
    bool usesNrTemporal() const {
        if(!nrLayerCount)return residual.correction.enabled?residual.correction.usesHistory():nrTemporal;
        for(uint32_t i=0;i<nrLayerCount&&i<nrLayers.size();++i)
            if(nrLayers[i].enabled&&nrLayers[i].usesTemporal())return true;
        return false;
    }
    NrLayerSettings nrLayer(uint32_t index) const {
        if(nrLayerCount&&index<nrLayers.size())return nrLayers[index];
        return {model,residual,nrRuntime,nrTemporal,lowLatency,nr,nrAntiFlicker,nrPolicy};
    }
    uint32_t activeNrLayerCount() const {
        if(!nr)return 0;
        if(!nrLayerCount)return 1;
        uint32_t count=0;
        for(uint32_t i=0;i<nrLayerCount&&i<nrLayers.size();++i)if(nrLayers[i].enabled)++count;
        return count;
    }
    uint32_t activeAutoNrLayerCount() const {
        if(!nr)return 0;
        if(!nrLayerCount)return nrPolicy==pipeline::NrSizePolicy::Auto?1:0;
        uint32_t count=0;
        for(uint32_t i=0;i<nrLayerCount&&i<nrLayers.size();++i)
            count+=nrLayers[i].enabled&&!nrLayers[i].residualStack&&nrLayers[i].sizePolicy==pipeline::NrSizePolicy::Auto;
        return count;
    }
    uint8_t selectedNrLabModels() const {
        if (!nr || nrModelLab.enabledModels == 0) return 0;
        const auto selected = [&](const NrSettings& current) -> uint8_t {
            const auto model = nrLabModel(nrRuntime, current);
            return model ? NrModelLabSettings::modelBit(*model) : 0;
        };
        if (!nrLayerCount) return selected(model);
        uint8_t mask = 0;
        for (uint32_t i = 0; i < nrLayerCount && i < nrLayers.size(); ++i)
            if (nrLayers[i].enabled&&!nrLayers[i].residualStack) mask |= selected(nrLayers[i].model);
        return mask;
    }
    bool sameNrTopology(const EnhancementSettings& other) const {
        if(nrLayerCount!=other.nrLayerCount)return false;
        if (nrModelLab != other.nrModelLab &&
            nrModelLab.effective(selectedNrLabModels()) != other.nrModelLab.effective(other.selectedNrLabModels()))
            return false;
        if(nrModelSelection(nrRuntime,model)!=nrModelSelection(other.nrRuntime,other.model))return false;
        if(residual.correction.enabled!=other.residual.correction.enabled||usesNrTemporal()!=other.usesNrTemporal())return false;
        for(uint32_t i=0;i<nrLayerCount&&i<nrLayers.size();++i){
            const auto& a=nrLayers[i]; const auto& b=other.nrLayers[i];
            if(a.residualStack!=b.residualStack||a.enabled!=b.enabled)return false;
            if(a.residualStack)continue;
            if(a.temporal!=b.temporal||a.usesTemporal()!=b.usesTemporal()||
               a.residual.correction.enabled!=b.residual.correction.enabled||a.runtime!=b.runtime||
               a.lowLatencyPairing!=b.lowLatencyPairing||a.sizePolicy!=b.sizePolicy||
               nrModelSelection(a.runtime,a.model)!=nrModelSelection(b.runtime,b.model))return false;
        }
        return true;
    }
    // Frame-generation admission strictness.
    //   false (default): a group is admitted when the whole group can still
    //     reach its LAST deadline, which is what 1.4.0 did. More generated
    //     frames; some early outputs in a group may arrive late.
    //   true: the FIRST generated output must also reach its own deadline,
    //     which at 6X is one sixth of a source interval. Rejects whole groups
    //     whose early outputs are already doomed, so the cadence is stricter
    //     but fewer frames are generated - measured 3.75 generated per source
    //     frame at 6X against 1.4.0 hitting the full 3.0 of 3 at 4X.
    // Users reported 1.4.0 feeling better, so the looser rule is the default.
    bool fgStrictAdmission=false;
    bool reservedMultiplierFlag=false; // Preserve the binary settings layout used by export workers.
    bool captureCompatible=false;
    // Capture audio ingress; requires a reconnect to take effect (the media type
    // is negotiated when the graph is built).
    CaptureAudioIngress captureAudio=CaptureAudioIngress::Auto;
    // Capture video-pin allocator policy; requires a reconnect to take effect
    // (the allocator is created while the capture graph is built).
    source::CaptureBufferMode captureBuffer=source::CaptureBufferMode::Auto;
    // Capture ingest only: flip the incoming frame vertically. Exists because
    // some devices declare a DIB orientation that does not match their samples
    // (RGB24 upside-down reports); the capture source asks for top-down first,
    // this is the manual fallback when a driver still misreports. Applies to
    // the next sample, so it is a live edit, not a graph rebuild.
    bool captureFlipVertical=false;
    bool forceSdrPreview=false; // display only; retain actual HDR source metadata
    HdrOutputMode hdrOutputMode=HdrOutputMode::Hdr10;
    MotionSource fgMotion=MotionSource::Automatic;
    MotionSource srMotion=MotionSource::OpticalFlow;
    MotionSource nrMotion=MotionSource::OpticalFlow;
    VideoHdrSettings videoHdr;
    // Custom: static HDR output tuning (see HdrOutputTuning.h). Both blocks are
    // live: the curve reaches the present blit and the metadata the display.
    HdrCurveSettings hdrCurve;
    HdrMetadataSettings hdrMetadata;
    // Custom: follow the Dolby Vision RPU level 1 for the highlight start. Live,
    // and deliberately a separate switch: it only moves where the curve's
    // roll-off starts per frame, so the user keeps every other dial. Meaningless
    // while `hdrCurve.enabled` is off, which is why the UI pairs the two.
    //
    // Kept off by default on purpose. A static curve is the predictable baseline;
    // the follow re-derives the highlight start from each frame's L1, and Veyra only
    // has L1 (no L2 trim passes, no CM v4.0 L8), so it is an approximation of what a
    // Dolby display would do. Users who want it can turn both switches on; leaving it
    // on by default would silently re-shade every Dolby Vision film.
    bool doviFollow=false;
    // Custom: also let the frame's average brightness move the knee, the way
    // libplacebo's st2094_pick_knee does. Off keeps the previous peak-only curve.
    bool doviFollowAverage=false;
    // Custom (P5): decode and composite the Dolby Vision profile 7 enhancement
    // layer instead of playing the base layer alone.
    //
    // Off by default: turning it on changes the picture, adds a second software
    // decoder (4-8 ms per frame at 1080p) and only means anything for a source that
    // reports profile 7 with an enhancement layer present - everything else never
    // enters the path. Measured on a real UHD remux, 98.5% of frames carry a mapping
    // this build can evaluate; the rest keep the base layer for that frame instead of
    // being approximated. (An earlier note here claimed the layer only decodes "a few
    // percent" of frames and that no frame matched its base frame - both were
    // measured before the splitter moved to FFmpeg's dovi_split, and neither is true
    // now.)
    bool doviP7Compose=false;
    bool useHdrPreview(bool hdrInput,bool hdrDisplayActive)const{return (hdrInput||videoHdr.enabled)&&hdrDisplayActive&&!forceSdrPreview;}
    pipeline::SrTarget srTarget=pipeline::SrTarget::Uhd4K;
    uint32_t videoSrQuality=kDefaultVideoSrQuality; // 0 DLSS SR; 5 FSR; RTX Video SR family/tier values (videoSrFamily)
    uint32_t dlssSrModel=0;    // DLSS SR only; see kDlssSrModelCount
    FsrSrVersion fsrSrVersion=FsrSrVersion::Auto; // FSR SR only (base or second of double SR)
    uint32_t fsrSrSharpness=0;  // Percentage for the final FSR pass, 0 disables RCAS.
    uint32_t vsrStrength=100;   // Percentage [0..100] -> VSR.ModelStrength [0.0..1.0] (nvngx_vsr 1.8.3.0).
    uint32_t nisSharpness=25;   // Percentage [0..100] -> NVIDIA NIS sharpness [0.0..1.0] (default 25 = 0.25).
    // Base SR uses srTarget; the optional second SR has its own target/quality.
    // srPrescale now lowers the first AI result only when dualSrEnabled.
    // srOutput shrinks a single RTX Video SR result (supersampling); double SR
    // ignores it.
    pipeline::SrPrescale srPrescale=pipeline::SrPrescale::Off;
    pipeline::SrOutput srOutput=pipeline::SrOutput::Target;
    // Smart SR (pipeline/SmartSr.h): a single standard RTX Video SR on live SDR or
    // HDR10 video measures the render extent of a source that upscaled itself (console
    // 4K output of a 1080p/1440p game), inverts that upscale and enlarges the
    // render instead. Native frames keep the ordinary SR. Off by default.
    bool smartSr=false;
    bool dualSrEnabled=false;
    pipeline::SrTarget dualSrTarget=pipeline::SrTarget::Uhd4K;
    uint32_t dualSrQuality=kDefaultVideoSrQuality; // upscaling backend and tier, independent of the base
    // A DLSS SR / FSR / XeSS / FSR4 pass reads srMotion: the base, or the second of a double SR.
    bool temporalSr() const { return temporalVideoSr(videoSrQuality)||(dualSrEnabled&&temporalVideoSr(dualSrQuality)); }
    // Any FSR SR pass (base or the second of a double SR) in this configuration.
    bool usesFsrSr() const {
        return sr&&(currentVideoSrQuality(videoSrQuality)==kVideoSrFsr||
                    (dualSrEnabled&&currentVideoSrQuality(dualSrQuality)==kVideoSrFsr));
    }
    bool usesDlaa() const {
        if(antiAlias.enabled&&antiAlias.usesDlaa())return true;
        for(unsigned i=0;i<additionalAntiAliasCount;++i)
            if(additionalAntiAlias[i].enabled&&additionalAntiAlias[i].usesDlaa())return true;
        return false;
    }
    uint32_t multiplier=1;
    FrameGenerationBackend frameGenerationBackend=FrameGenerationBackend::Dlss;
    // NvVFX Mode: Low=0, Medium=1 (default), High=2; mixed tiers 3-5, see vfgPrimaryMode().
    uint32_t vfgQuality=1;
    // VFG internal flow short-edge resolution (540 default).
    // Medium/mixed: 540/720/864/1080 via native FGX_LARGE_FLOW_RESOLUTION.
    // High (experimental opt-in): 540 default, or 480/448/416/384.
    uint32_t vfgFlowResolution=kDefaultVfgFlowResolution;
    uint32_t vfgHighFlowResolution=kDefaultVfgFlowResolution;
    uint32_t amdVfgFlowResolution=kDefaultVfgFlowResolution;
    // Export target bitrate in Mbps; 0 keeps the encoder's constant-quality
    // default (NVENC CONSTQP / MFT quality mode). Only the export job consumes
    // it: preview never re-encodes.
    uint32_t exportBitrateMbps=0;
    // Lightroom-aligned colour grade. Live: the engine uploads it per frame, so
    // changing it never rebuilds the graph (see sameVideoConfiguration below).
    ColorSettings color;
    // Instance zero remains the legacy field, including for live Win32 edits.
    // Fixed capacity preserves the export shared-memory POD contract.
    std::array<ColorSettings,kMaxColorInstances-1> additionalColors{};
    uint32_t additionalColorCount=0;
    // Spatial anti-aliasing (#53). Instance zero is the list card; a node chain may
    // hold a second instance. Fixed capacity for the export shared-memory POD.
    bool videoDenoiseEnabled = false;
    VideoDenoiseSettings videoDenoise;
    AntiAliasSettings antiAlias;
    std::array<AntiAliasSettings,kMaxAntiAliasInstances-1> additionalAntiAlias{};
    uint32_t additionalAntiAliasCount=0;
    // Beauty nodes: instance zero is the first list layer, the rest follow in
    // group order. The detection values are shared by every instance of the chain.
    BeautySettings beauty;
    std::array<BeautySettings,kMaxBeautyInstances-1> additionalBeauty{};
    uint32_t additionalBeautyCount=0;
    BeautyDetection beautyDetection;
    bool beautyEnabled() const {
        if(beauty.enabled)return true;
        for(uint32_t i=0;i<additionalBeautyCount&&i<additionalBeauty.size();++i)if(additionalBeauty[i].enabled)return true;
        return false;
    }
    // Stage-5 output stabiliser (anti-flicker). Holds the previous output where
    // the source has not visibly changed. 0 is off, and off is the default: the
    // graph then skips the dispatch entirely, so a build with this feature
    // disabled is byte-identical to one without it. `nrHoldTolerance` is a
    // relative 3x3 box-luma delta; the default is the value the pass was
    // tuned against (see shaders/NrHold.hlsl).
    float nrHoldStrength=0.0f;
    float nrHoldTolerance=0.02f;
    // Preview only; see NrReuseMode. Off by default.
    NrReuseMode nrReuse=NrReuseMode::Off;
    pipeline::NrSizePolicy nrPolicy=pipeline::NrSizePolicy::Realtime;
    FlowQuality flow=FlowQuality::Balanced;
    OpticalFlowBackend opticalFlowBackend=OpticalFlowBackend::Nvidia;
    bool amdFlowHalfResolution=false;
    // UI "architectural/periodic texture steady flow": phase-correlation pyramid + affine planes over AMD
    // FidelityFX optical flow (Issue #391). Global preference, default off.
    bool amdFlowPyramid=false;
    // Issue #391 object mode adds foreground-aware motion to AMD FidelityFX FG.
    bool amdFlowObject=false;
    uint32_t nvidiaFlowGrid=kDefaultNvidiaFlowGrid;
    // UI "Edge Shield": refined optical-flow motion for frame generation (edge refinement and
    // the uncovered-background fill): DLSS, FSR and ANR, and XeSS with the optical-flow
    // source (2026-11-13; VFG estimates its own motion). A global control kept in shell
    // preferences.
    bool fgMotionRefine=true;
    // UI "Screen Edge Repair": repairs fast-motion content entering/leaving the screen border
    // on generated frames across all in-graph FG backends (VFG, DLSS, FSR, ANR, AMF FRC,
    // RIFE). Present-sink XeSS FG is not supported. Global shell preference, default on.
    // Default OFF (2026-11-30): opt-in toggle so users without edge-panning artifacts pay zero overhead.
    bool fgBorderGuard=false;
    // UI "frame generation anti-flicker": suppresses 30 Hz moving-detail brightness and sharpness pumping
    // caused by nonlinear (sRGB / ST.2084 PQ) interpolation on generated frames across all
    // in-graph FG backends. Present-sink XeSS FG is not supported. Global preference, default off.
    bool fgAntiFlicker=false;
    // UI "DLSS performance mode": NVIDIA's DLSS-G performance mode (ngx/DlssgLite.h),
    // DLSS frame generation only. A global control kept in shell preferences.
    bool dlssgLite=false;
    // UI "VFG Auto-Tuning": live 2X VFG runs a pair with the next faster model when the
    // chosen one would miss its refresh or the budget (LivePresentationTiming.h).
    // A global control kept in shell preferences.
    bool vfgAutoRegulate=false;
    // UI "FG smooth" (fgSmooth): live 2X VFG automatically promotes stretched 3-slot source pairs
    // (e.g. 50 ms game frame drops in a 30 fps stream) to 3X so the extra display refresh
    // gets an interpolated frame instead of freezing. Global preference, default off.
    bool fgSmooth=false;
    // UI "performance optimized version": runs VFG on the DirectML + HLSL engine with 3X-8X backbone
    // caching and native unpatched flow resolution scaling. Default ON; toggleable
    // on NVIDIA (OFF reverts to native CUDA VFG), locked ON on AMD GPUs.
    bool vfgPerfOptimized=true;
    // UI "Adaptive Multiplier" (engine/AdaptiveFgMultiplier.h, from PushFPS): the multiplier is a
    // ceiling and each source pair uses the one whose output lands closest to the target.
    // Changes only the per-pair multiplier, never the graph, so the configuration
    // comparisons below leave it out. A global control kept in shell preferences.
    bool fgAdaptive=false;
    // UI "FramePacingRepair" (engine/FramePacingRepair.h, from PushFPS): even times for a locked
    // game whose frames arrive unevenly (17/50 ms). Re-times frames on the engine thread only.
    bool pacingRepair=false;
    // UI "HUD Auto Lock" (pipeline/HudLock.h, from PushFPS): a per-pixel HUD mask found every
    // frame. The selected scope restores either generated frames or every output.
    bool hudLock=false;
    HudProtectMode hudProtect=HudProtectMode::Off;
    bool subtitleHold=false;
    bool dynamicHud=false;
    bool hudAllEffects=false;
    ContentRate content=ContentRate::Transport;
    AudioSyncMode audioSync=AudioSyncMode::Automatic;
    int32_t audioOffsetMs=0;
    bool operator==(const EnhancementSettings&) const = default;
    // Comparison only: persistent settings keep every bypassed node's values.
    // GPU history belongs to the running effects, not to these saved drafts.
    EnhancementSettings activeVideoSettings() const {
        auto active=*this;
        const EnhancementSettings defaults;
        if(!nr){
            active.model=defaults.model;active.residual=defaults.residual;
            active.nrRuntime=defaults.nrRuntime;active.nrTemporal=defaults.nrTemporal;
            active.nrAntiFlicker=defaults.nrAntiFlicker;active.nrPolicy=defaults.nrPolicy;
            active.nrMotion=defaults.nrMotion;active.nrLayers=defaults.nrLayers;
            active.nrModelLab={};
        }else{
            active.nrRuntime=currentNrRuntime(active.nrRuntime);
            if(!nrUsesPerformanceModel(active.nrRuntime))active.model.performance=defaults.model.performance;
            if(!active.residual.correction.enabled)active.residual.correction={};
            if(!active.residual.fineTune.active())active.residual.fineTune={};
            active.nrModelLab=nrModelLab.effective(selectedNrLabModels());
            if(!active.nrTemporal)active.nrAntiFlicker=defaults.nrAntiFlicker;
            for(size_t i=0;i<active.nrLayers.size();++i){
                auto& layer=active.nrLayers[i];
                if(i>=nrLayerCount||!layer.enabled){layer={};continue;}
                if(layer.residualStack){
                    const auto changes=layer.residual;
                    const auto strength=layer.stackStrength, limit=layer.stackLimit, detail=layer.stackDetail;
                    layer={};
                    layer.enabled=true;layer.residualStack=true;layer.stackStrength=strength;
                    layer.stackLimit=limit;layer.stackDetail=detail;
                    layer.residual.darken=changes.darken;layer.residual.brighten=changes.brighten;
                    layer.residual.color=changes.color;
                    if(changes.fineTune.active())layer.residual.fineTune=changes.fineTune;
                    continue;
                }
                layer.stackStrength=1;layer.stackLimit=0;layer.stackDetail=0;
                layer.runtime=currentNrRuntime(layer.runtime);
                if(!nrUsesPerformanceModel(layer.runtime))layer.model.performance=defaults.model.performance;
                if(!layer.residual.correction.enabled)layer.residual.correction={};
                if(!layer.residual.fineTune.active())layer.residual.fineTune={};
                if(!layer.temporal)layer.antiFlicker=NrAntiFlicker::Flow;
            }
        }
        if(!nr||!sr)active.lowLatency=defaults.lowLatency;
        if(!nr||!protection.enabled)active.protection=defaults.protection;
        if(!exclusion.enabled&&!((multiplier>1||hudAllEffects)&&hudProtect==HudProtectMode::Regions))
            active.exclusion=defaults.exclusion;
        if(!sr){active.srTarget=defaults.srTarget;active.videoSrQuality=defaults.videoSrQuality;active.srMotion=defaults.srMotion;}
        const bool nativeDeblur=deblurVideoSr(videoSrQuality);
        if(nativeDeblur)active.srTarget=defaults.srTarget;
        // The DLSS SR model serves every DLSS SR pass, the second of a double SR too.
        if(!usesDlaa()&&(!sr||(videoSrQuality!=0&&!(dualSrEnabled&&dualSrQuality==0))))active.dlssSrModel=defaults.dlssSrModel;
        if(!usesFsrSr()){
            active.fsrSrVersion=defaults.fsrSrVersion;
            active.fsrSrSharpness=0;
        }
        if(!sr||(!rtxVideoSr(videoSrQuality)&&!(dualSrEnabled&&rtxVideoSr(dualSrQuality))))
            active.vsrStrength=defaults.vsrStrength;
        if(!sr||(videoSrQuality!=kVideoSrNis&&!(dualSrEnabled&&dualSrQuality==kVideoSrNis)))
            active.nisSharpness=defaults.nisSharpness;
        if(!sr||!dualSrEnabled||nativeDeblur||deblurVideoSr(dualSrQuality)){
            active.srPrescale=defaults.srPrescale;
            active.dualSrEnabled=false;active.dualSrTarget=defaults.dualSrTarget;active.dualSrQuality=defaults.dualSrQuality;
        }
        // The supersample shrink belongs to a single RTX Video SR pass.
        if(!sr||!rtxVideoSr(videoSrQuality)||dualSrEnabled||nativeDeblur)active.srOutput=defaults.srOutput;
        // Smart SR runs with one standard RTX Video SR pass and no supersample shrink.
        if(!sr||!ngxVideoSr(videoSrQuality)||dualSrEnabled||active.srOutput!=pipeline::SrOutput::Target)active.smartSr=defaults.smartSr;
        if(multiplier<=1){
            active.frameGenerationBackend=defaults.frameGenerationBackend;active.vfgQuality=defaults.vfgQuality;
            active.vfgFlowResolution=defaults.vfgFlowResolution;active.vfgHighFlowResolution=defaults.vfgHighFlowResolution;
            active.fgMotion=defaults.fgMotion;active.fgStrictAdmission=defaults.fgStrictAdmission;
        }else if(frameGenerationBackend!=FrameGenerationBackend::Vfg){
            active.vfgQuality=defaults.vfgQuality;
            active.vfgFlowResolution=defaults.vfgFlowResolution;active.vfgHighFlowResolution=defaults.vfgHighFlowResolution;
        }
        if(multiplier<=1||frameGenerationBackend!=FrameGenerationBackend::AmdVfg)
            active.amdVfgFlowResolution=defaults.amdVfgFlowResolution;
        if(!color.enabled)active.color=defaults.color;
        for(size_t i=0;i<active.additionalColors.size();++i)
            if(i>=additionalColorCount||!additionalColors[i].enabled)active.additionalColors[i]={};
        if(!videoHdr.enabled)active.videoHdr=defaults.videoHdr;
        if(!videoDenoiseEnabled)active.videoDenoise={};
        active.antiAlias=antiAlias.active();
        for(size_t i=0;i<active.additionalAntiAlias.size();++i)
            active.additionalAntiAlias[i]=i<additionalAntiAliasCount?additionalAntiAlias[i].active():AntiAliasSettings{};
        active.beauty=beauty.active();
        for(size_t i=0;i<active.additionalBeauty.size();++i)
            active.additionalBeauty[i]=i<additionalBeautyCount?additionalBeauty[i].active():BeautySettings{};
        if(!beautyEnabled())active.beautyDetection=defaults.beautyDetection;
        if(nrHoldStrength==0)active.nrHoldTolerance=defaults.nrHoldTolerance;
        if(!nr)active.nrReuse=defaults.nrReuse;
        if(!hdrCurve.enabled){
            active.hdrCurve=defaults.hdrCurve;
        }
        // HDR10 static metadata is gone: the card and the send path were removed
        // because it never changed a pixel and its swapchain call recomposites the
        // screen. A session saved while it existed must not resurrect it.
        active.hdrMetadata=defaults.hdrMetadata;
        // Flow is shared. Turning off one effect does not make it inactive
        // while another consumer still needs it (VFG has its own flow, except
        // when screen-edge repair is enabled for in-graph FG).
        active.amdFlowObject = usesAmdObjectFlow();
        if (usesAmdPlaneFlow()) active.fgMotion = effectiveFgMotion();
        const bool fgFlowUsed = multiplier > 1 && motionUsesFlow(active.fgMotion, frameGenerationBackend);
        const bool borderGuardUsed=multiplier>1&&!presentSinkFrameGeneration(frameGenerationBackend)&&fgBorderGuard;
        const bool flowUsed=usesDlaa()||(nr&&(motionUsesFlow(nrMotion)||usesNrTemporal()))||
            (sr&&temporalSr()&&motionUsesFlow(srMotion))||
            fgFlowUsed||
            borderGuardUsed;
        if(!flowUsed){active.flow=defaults.flow;active.opticalFlowBackend=defaults.opticalFlowBackend;active.amdFlowHalfResolution=defaults.amdFlowHalfResolution;active.amdFlowPyramid=defaults.amdFlowPyramid;}
        if(!flowUsed||opticalFlowBackend!=OpticalFlowBackend::Nvidia)active.nvidiaFlowGrid=defaults.nvidiaFlowGrid;
        // Every frame generation that takes its motion from optical flow reads the refined
        // vectors (DLSS, FSR, ANR; XeSS only with the optical-flow source; never VFG).
        if(!fgFlowUsed)
            active.fgMotionRefine=defaults.fgMotionRefine;
        if(!(multiplier>1&&!presentSinkFrameGeneration(frameGenerationBackend))){
            active.fgBorderGuard=defaults.fgBorderGuard;
            active.fgAntiFlicker=defaults.fgAntiFlicker;
        }
        if(!(multiplier>1&&frameGenerationBackend==FrameGenerationBackend::Dlss))active.dlssgLite=defaults.dlssgLite;
        if(!(multiplier>1&&frameGenerationBackend==FrameGenerationBackend::Vfg)){
            active.vfgAutoRegulate=defaults.vfgAutoRegulate;
            active.vfgPerfOptimized=defaults.vfgPerfOptimized;
        }
        if(!(multiplier==2&&frameGenerationBackend==FrameGenerationBackend::Vfg&&content==ContentRate::Capture60To30))
            active.fgSmooth=defaults.fgSmooth;
        if(!(multiplier>2))active.fgAdaptive=defaults.fgAdaptive;
        if(!(multiplier>1))active.pacingRepair=defaults.pacingRepair;
        // With the default scope, XeSS generates the frames inside its own presenter.
        if(!hudAllEffects&&!(multiplier>1&&frameGenerationBackend!=FrameGenerationBackend::XeSS)){
            active.hudLock=defaults.hudLock;
            active.dynamicHud=defaults.dynamicHud;
        }
        if(multiplier<=1&&!hudAllEffects)active.subtitleHold=false;
        if(multiplier<=1&&!hudAllEffects)active.hudProtect=defaults.hudProtect;
        return active;
    }
    OpticalFlowBackend effectiveOpticalFlowBackend(bool amdAdapter = false) const {
        return amdAdapter && opticalFlowBackend == OpticalFlowBackend::Nvidia
            ? OpticalFlowBackend::AmdFidelityFx : opticalFlowBackend;
    }
    bool usesAmdObjectFlow(bool amdAdapter = false) const {
        return amdFlowObject && multiplier > 1 &&
            effectiveOpticalFlowBackend(amdAdapter) == OpticalFlowBackend::AmdFidelityFx &&
            motionUsesFlow(MotionSource::OpticalFlow, frameGenerationBackend);
    }
    bool usesAmdPlaneFlow(bool amdAdapter = false) const {
        return (amdFlowPyramid || amdFlowObject) && multiplier > 1 &&
            effectiveOpticalFlowBackend(amdAdapter) == OpticalFlowBackend::AmdFidelityFx &&
            motionUsesFlow(MotionSource::OpticalFlow, frameGenerationBackend);
    }
    MotionSource effectiveFgMotion(bool amdAdapter = false) const {
        return usesAmdPlaneFlow(amdAdapter) ? MotionSource::OpticalFlow : fgMotion;
    }
    bool sameActiveVideoParameters(const EnhancementSettings& other) const {
        auto active=activeVideoSettings();const auto target=other.activeVideoSettings();
        active.revision=target.revision;active.audioSync=target.audioSync;active.audioOffsetMs=target.audioOffsetMs;
        active.captureFlipVertical=target.captureFlipVertical;active.exportBitrateMbps=target.exportBitrateMbps;
        // Read by the engine loop each pair; no graph update or NR history reset.
        active.fgAdaptive=target.fgAdaptive;active.pacingRepair=target.pacingRepair;
        if(isCaptureHalfRate(active.content)&&isCaptureHalfRate(target.content))active.content=target.content;
        return active==target;
    }
    bool sameVideoConfiguration(const EnhancementSettings& other) const {
        auto video=activeVideoSettings();const auto target=other.activeVideoSettings();
        video.revision=target.revision;
        video.audioSync=target.audioSync;
        video.audioOffsetMs=target.audioOffsetMs;
        // Capture flip is applied per sample on the source's callback thread;
        // toggling it must not rebuild the graph.
        video.captureFlipVertical=target.captureFlipVertical;
        // Export-only fields: changing the bitrate must never invalidate the
        // running preview graph (the controller would otherwise rebuild it).
        video.exportBitrateMbps=target.exportBitrateMbps;
        // Adaptive multiplier and pacing repair: chosen per pair inside the running graph.
        video.fgAdaptive=target.fgAdaptive;
        video.pacingRepair=target.pacingRepair;
        // Half-rate variants use the same graph and differ only at sample admission.
        if(isCaptureHalfRate(video.content)&&isCaptureHalfRate(target.content))video.content=target.content;
        // Colour grade: parameters are uniform-only (never a rebuild), but the
        // master switch changes the graph shape, so it stays in the comparison.
        const auto oldColor=video.color;const auto oldAdditional=video.additionalColors;
        video.color=target.color;
        video.color.enabled=oldColor.enabled;
        video.color.afterNr=oldColor.afterNr;
        video.color.lutName=oldColor.lutName;
        video.color.lutInputSpace=oldColor.lutInputSpace;
        video.additionalColors=target.additionalColors;
        for(size_t i=0;i<additionalColors.size();++i){
            video.additionalColors[i].enabled=oldAdditional[i].enabled;
            video.additionalColors[i].afterNr=oldAdditional[i].afterNr;
            video.additionalColors[i].lutName=oldAdditional[i].lutName;
            video.additionalColors[i].lutInputSpace=oldAdditional[i].lutInputSpace;
        }
        video.videoHdr=target.videoHdr;
        video.videoHdr.enabled=videoHdr.enabled;
        video.hdrCurve=target.hdrCurve;
        video.hdrCurve.enabled=hdrCurve.enabled;
        video.doviFollow=target.doviFollow;
        video.doviFollowAverage=target.doviFollowAverage;
        video.fsrSrSharpness=target.fsrSrSharpness;
        video.vsrStrength=target.vsrStrength;
        video.nisSharpness=target.nisSharpness;
        if((video.nrHoldStrength>0.0f)==(target.nrHoldStrength>0.0f)){
            video.nrHoldStrength=target.nrHoldStrength;
            video.nrHoldTolerance=target.nrHoldTolerance;
        }
        if(video.residual.correction.enabled==target.residual.correction.enabled&&
           video.residual.correction.usesHistory()==target.residual.correction.usesHistory()){
            video.residual=target.residual;
        }
        // Live per-frame NGX NR scalar/style/skin/mask parameters never require
        // a graph rebuild; only `performance` chooses the create-time model binary.
        if(video.model.performance==target.model.performance)video.model=target.model;
        // NR fine-tune values are composite-shader constants: never a rebuild.
        video.residual.fineTune=target.residual.fineTune;
        for(size_t i=0;i<video.nrLayers.size();++i){
            if(video.nrLayers[i].model.performance==target.nrLayers[i].model.performance)
                video.nrLayers[i].model=target.nrLayers[i].model;
            video.nrLayers[i].residual.fineTune=target.nrLayers[i].residual.fineTune;
            if(video.nrLayers[i].residualStack&&target.nrLayers[i].residualStack){
                video.nrLayers[i].stackStrength=target.nrLayers[i].stackStrength;
                video.nrLayers[i].stackLimit=target.nrLayers[i].stackLimit;
                video.nrLayers[i].stackDetail=target.nrLayers[i].stackDetail;
                video.nrLayers[i].residual=target.nrLayers[i].residual;
            }
            if(video.nrLayers[i].residual.correction.enabled==target.nrLayers[i].residual.correction.enabled&&
               video.nrLayers[i].residual.correction.usesHistory()==target.nrLayers[i].residual.correction.usesHistory()){
                video.nrLayers[i].residual=target.nrLayers[i].residual;
            }
        }
        video.videoDenoise=target.videoDenoise;
        // Anti-aliasing thresholds and history weights are uniforms; the method,
        // tier and temporal mode decide which passes exist.
        if(video.antiAlias.sameStructure(target.antiAlias))video.antiAlias=target.antiAlias;
        for(size_t i=0;i<additionalAntiAlias.size();++i)
            if(video.additionalAntiAlias[i].sameStructure(target.additionalAntiAlias[i]))video.additionalAntiAlias[i]=target.additionalAntiAlias[i];
        // Beauty: only a node's master switch (and the node count) shapes the graph.
        if(video.beauty.sameStructure(target.beauty))video.beauty=target.beauty;
        for(size_t i=0;i<additionalBeauty.size();++i)
            if(video.additionalBeauty[i].sameStructure(target.additionalBeauty[i]))video.additionalBeauty[i]=target.additionalBeauty[i];
        video.beautyDetection=target.beautyDetection;
        return video==target;
    }
    void rejectVideoRequest(const EnhancementSettings& attempted,const EnhancementSettings& previous) {
        if(revision!=attempted.revision)return;
        auto restored=previous;
        if(audioSync!=attempted.audioSync||audioOffsetMs!=attempted.audioOffsetMs){
            restored.audioSync=audioSync;restored.audioOffsetMs=audioOffsetMs;
        }
        *this=restored;
    }
    std::string validate() const {
        if(hdrOutputMode<HdrOutputMode::Hdr10||hdrOutputMode>HdrOutputMode::ScRgb)return "invalid HDR output mode";
        for(auto source:{fgMotion,srMotion,nrMotion})if(source<MotionSource::Zero||source>MotionSource::Automatic)return "invalid motion source";
        if(!videoHdr.valid())return "invalid RTX Video HDR parameters";
        if(!hdrCurve.valid())return "invalid HDR curve parameters";
        if(!hdrMetadata.valid())return "invalid HDR metadata parameters";
        auto range=[](float v,float hi){return std::isfinite(v)&&v>=0&&v<=hi;};
        if(auto error=protection.validate();!error.empty())return error;
        if(hudProtect>HudProtectMode::Regions)return "invalid HUD protection mode";
        if(auto error=exclusion.validate();!error.empty())return error;
        if(!revision)return "settingsRevision must be nonzero";
        if(!validNrRuntime(nrRuntime))return "invalid NR runtime";
        if(!nrModelLab.valid())return "invalid NR Model Lab recipe";
        if(captureAudio<CaptureAudioIngress::Auto||captureAudio>CaptureAudioIngress::BitstreamPreferred)return "invalid capture audio ingress mode";
        if(captureBuffer<source::CaptureBufferMode::Auto||captureBuffer>source::CaptureBufferMode::DriverDefault)return "invalid capture buffer mode";
        if(audioSync<AudioSyncMode::Automatic||audioSync>AudioSyncMode::Off||audioOffsetMs<-250||audioOffsetMs>250)return "invalid audio sync setting";
        // Stage-5 output stabiliser: 0 is off, 1 is full hold; the tolerance is
        // a relative box-luma delta, so anything above 1 would hold every pixel.
        if(!range(nrHoldStrength,1))return "output stabiliser strength out of range";
        if(!range(nrHoldTolerance,1))return "output stabiliser tolerance out of range";
        if(!validNrReuseMode(nrReuse))return "invalid NR inference reuse mode";
        if(!range(model.intensity,1)||!range(model.tone,1)||!range(model.structure,1))return "model parameter out of range";
        if(model.skin!=-1&&!range(model.skin,2))return "skin parameter out of range";
        if(model.style<0||model.style>2||model.autoMask<0||model.autoMask>1||model.uiCorrection<0||model.uiCorrection>1)return "invalid experimental parameter";
        if(!range(residual.total,5)||!residual.correction.valid()||!residual.fineTune.valid())return "NR residual/correction parameter out of range";
        for(float v:{residual.darken,residual.brighten,residual.color,residual.luminance})if(!range(v,3.5f))return "residual parameter out of range";
        if(nrLayerCount>nrLayers.size())return "too many NR instances";
        bool earlierNrInference=false;
        for(uint32_t i=0;i<nrLayerCount;++i){
            const auto& n=nrLayers[i];
            if(!validNrStack(n.stackStrength,n.stackLimit,n.stackDetail))return "NR stack parameters out of range";
            if(nr&&n.enabled&&n.residualStack&&!earlierNrInference)return "NR residual stack needs an earlier true NR layer";
            if(n.enabled&&!n.residualStack)earlierNrInference=true;
            if(!pipeline::validNrSizePolicy(n.sizePolicy))return "invalid NR layer size policy";
            if(!range(n.model.intensity,1)||!range(n.model.tone,1)||!range(n.model.structure,1)||
               (n.model.skin!=-1&&!range(n.model.skin,2)))return "NR layer model parameter out of range";
            if(n.model.style<0||n.model.style>2||n.model.autoMask<0||n.model.autoMask>1||
               n.model.uiCorrection<0||n.model.uiCorrection>1)return "invalid NR layer experimental parameter";
            if(!range(n.residual.total,5)||!n.residual.correction.valid()||!n.residual.fineTune.valid())return "NR layer residual/correction parameter out of range";
            for(float v:{n.residual.darken,n.residual.brighten,n.residual.color,n.residual.luminance})
                if(!range(v,3.5f))return "NR layer residual parameter out of range";
            if(!validNrRuntime(n.runtime))
                return "invalid NR layer runtime";
            if(n.enabled&&!n.residualStack&&(n.runtime!=nrRuntime||n.lowLatencyPairing!=lowLatency))
                return "active NR layers must share runtime and NR/SR order";
        }
        if(nr&&nrLayerCount&&!activeNrLayerCount())return "enabled NR stack has no active layer";
        if(frameGenerationBackend<FrameGenerationBackend::Dlss||frameGenerationBackend>FrameGenerationBackend::AmdVfg)return "invalid frame generation backend";
        if(vfgQuality>=kVfgQualityCount)return "invalid VFG quality";
        if(!validVfgMediumFlowResolution(vfgFlowResolution))return "invalid VFG flow resolution";
        if(!validVfgHighFlowResolution(vfgHighFlowResolution))return "invalid VFG high flow resolution";
        if(!validVfgHighFlowResolution(amdVfgFlowResolution))return "invalid AMD VFG flow resolution";
        // The XeSS provider reports its own generated-frame ceiling at session
        // start; the engine clamps/rejects above it, so validation only guards
        // the absolute API range here.
        if(frameGenerationBackend==FrameGenerationBackend::XeSS&&multiplier>4)return "XeSS frame generation supports up to 4X";
        // The AMD 3.1.x provider delivers one generated frame per present; the
        // probe measured the same count for 2/3/4 requested frames.
        if(fsrFrameGeneration(frameGenerationBackend)&&multiplier>2)return "AMD FSR frame generation supports up to 2X";
        if(frameGenerationBackend==FrameGenerationBackend::AmdFrc&&multiplier>2)return "AMD FRC supports 2X only";
        if(frameGenerationBackend==FrameGenerationBackend::Rife&&multiplier>3)return "RIFE supports 2X and 3X";
        if(!validVideoSrQuality(videoSrQuality))return "invalid video SR quality";
        if(dlssSrModel>=kDlssSrModelCount)return "invalid DLSS SR model";
        if(uint32_t(fsrSrVersion)>=kFsrSrVersionCount)return "invalid FSR SR version";
        if(fsrSrSharpness>100)return "invalid FSR sharpness";
        if(vsrStrength>100)return "invalid VSR strength";
        if(nisSharpness>100)return "invalid NIS sharpness";
        if(!pipeline::validSrTarget(srTarget))return "invalid SR target";
        if(!pipeline::validSrPrescale(srPrescale))return "invalid SR prescale";
        if(!pipeline::validSrOutput(srOutput))return "invalid SR output";
        if(!pipeline::validSrTarget(dualSrTarget)||!validVideoSrQuality(dualSrQuality))return "invalid second SR target or quality";
        if(opticalFlowBackend!=OpticalFlowBackend::Nvidia&&opticalFlowBackend!=OpticalFlowBackend::AmdFidelityFx&&opticalFlowBackend!=OpticalFlowBackend::GpuDis)return "invalid optical flow backend";
        if(multiplier<1||multiplier>((frameGenerationBackend==FrameGenerationBackend::Vfg||frameGenerationBackend==FrameGenerationBackend::AmdVfg)?8u:6u))return "unsupported multiplier";
        // 0 = auto quality; explicit values are capped at 300 Mbps so a typo
        // cannot ask a driver for a nonsense rate.
        if(exportBitrateMbps>300)return "export bitrate out of range";
        if(auto error=color.validate();!error.empty())return error;
        if(additionalColorCount>additionalColors.size())return "too many color instances";
        for(uint32_t i=0;i<additionalColorCount;++i)
            if(auto error=additionalColors[i].validate();!error.empty())return error;
        if(!videoDenoise.valid())return "video denoise strength out of range";
        if(auto error=antiAlias.validate();!error.empty())return error;
        if(additionalAntiAliasCount>additionalAntiAlias.size())return "too many anti-aliasing instances";
        for(uint32_t i=0;i<additionalAntiAliasCount;++i)
            if(auto error=additionalAntiAlias[i].validate();!error.empty())return error;
        if(auto error=beauty.validate();!error.empty())return error;
        if(additionalBeautyCount>additionalBeauty.size())return "too many beauty instances";
        for(uint32_t i=0;i<additionalBeautyCount;++i)
            if(auto error=additionalBeauty[i].validate();!error.empty())return error;
        if(auto error=beautyDetection.validate();!error.empty())return error;
        if(!pipeline::validNrSizePolicy(nrPolicy))return "invalid NR size policy";
        if(!validNvidiaFlowGrid(nvidiaFlowGrid))return "invalid NVIDIA optical-flow grid";
        if(flow<FlowQuality::Performance||flow>FlowQuality::Quality||!validContentRate(content))return "invalid flow/content mode";
        return {};
    }
};

// True when this request would load the VFG medium model.
// Medium and mixed-medium (High+Medium, Medium+Low) load it directly.
// High loads it only as the live 2X fast fallback: auto-regulate on,
// multiplier 2, and a realtime capture or screen source (vfgFastFallback).
// File playback and 3X-8X do not. `liveFastFallback` is that source condition.
inline bool vfgRequestUsesMediumModel(const EnhancementSettings& s, bool liveFastFallback = true) {
    return s.frameGenerationBackend == FrameGenerationBackend::Vfg && s.multiplier > 1 &&
        (vfgPrimaryMode(s.vfgQuality) == 1 ||
         (vfgMixedQuality(s.vfgQuality) && vfgSecondaryMode(s.vfgQuality) == 1) ||
         (liveFastFallback && s.vfgQuality == 2 && s.vfgAutoRegulate && s.multiplier == 2));
}

// Ada medium-model fault latch (#454). Returns true when `settings` changes.
// An explicit High selection is not forced to Low: only auto-regulate, which
// is what would load the medium model, is turned off. Medium and mixed-medium
// still drop to Low and clear auto-regulate.
inline bool applyVfgAdaLowLatch(EnhancementSettings& settings, bool liveFastFallback = true) {
    if (!vfgRequestUsesMediumModel(settings, liveFastFallback)) return false;
    if (settings.vfgQuality == 2) {
        settings.vfgAutoRegulate = false;
        return true;
    }
    settings.vfgQuality = 0;
    settings.vfgAutoRegulate = false;
    return true;
}

inline unsigned effectiveFgGraphMultiplier(const EnhancementSettings& s, bool isImage, bool liveStream) noexcept {
    if (s.multiplier <= 1u) return 1u;
    if (!isImage && liveStream && s.frameGenerationBackend == FrameGenerationBackend::Vfg &&
        s.multiplier == 2u && s.fgSmooth && s.content == ContentRate::Capture60To30) {
        return 3u;
    }
    return s.multiplier;
}
}
