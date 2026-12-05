#pragma once
// Fresh-session enhancement profile for an RTX 4060 Ti with 8 GB of VRAM.
//
// This does not touch NGX, the driver, or Streamline. It only seeds
// EnhancementSettings before a saved chain session is loaded. A session that
// already exists replaces these fields; every control stays in the UI.
//
// The budget is the one EngineController already uses for automatic NR size
// and NR inference reuse: 800/fps, which is 80% of the transport interval
// (AutoNrReuseController). At 60 fps that is 13.333... ms, leaving 3.333... ms.
// This machine cannot time a 4060 Ti. The seed keeps the neural stages off
// because the only published 1080p60 capture stack that stayed near 60 fps
// was measured on a faster card and had almost no spare frames. See
// docs/history/reports/PHYSICAL_CAPTURE_DIAGNOSIS_2026-09-09.md.
// The SR target is the 1440p panel, not 4K: a larger target is the work
// extent. Frame generation stays off. When the user turns it on, the
// live multiplier for 60 fps on 200 Hz is 2x (120), not 3x (180).

#include "veyra/engine/DisplayFgBudget.h"
#include "veyra/engine/EnhancementSettings.h"
#include "veyra/engine/PresentLatency.h"
#include "veyra/engine/PresentationSettings.h"

#include <cstdint>

namespace veyra::engine {

inline constexpr uint32_t kNvidiaVendorId = 0x10DE;
// AD106. 0x2803 is the usual 8 GB id; some 16 GB boards also report it.
// 0x2805 is the 16 GB id. Memory, not the id alone, decides the 8 GB profile.
inline constexpr uint32_t kRtx4060TiDeviceId = 0x2803;
inline constexpr uint32_t kRtx4060Ti16GbDeviceId = 0x2805;

// DXGI DedicatedVideoMemory for an 8 GB board sits under 8 GiB after the
// WDDM reserve, and well under a 16 GB board. 7 GiB inclusive, 10 GiB exclusive.
inline constexpr uint64_t kRtx4060Ti8GbMemoryMin = 7ull << 30;
inline constexpr uint64_t kRtx4060Ti8GbMemoryMax = 10ull << 30;

// RTX Video SR low. The product-wide fresh tier remains medium (kDefaultVideoSrQuality).
inline constexpr uint32_t kRtx4060TiVideoSrQuality = 1;

// This fork's capture and panel. The GPU id is known before a window exists,
// so the seed uses these numbers instead of waiting for a monitor query.
// ASUS VG27AQ5A: 2560x1440 at 200 Hz. The Ripsaw session is 1080p60.
inline constexpr uint32_t kRtx4060TiPanelWidth = 2560;
inline constexpr uint32_t kRtx4060TiPanelHeight = 1440;
inline constexpr double kRtx4060TiPanelHz = 200;
inline constexpr double kRtx4060TiCaptureFps = 60;

// Largest named SR target that fits inside the panel. A larger target is the
// SR work extent (ResolutionPlan), and frame generation runs at that extent,
// then the presenter scales the result into the window. Pixels past the panel
// are work the panel cannot show. If the panel is smaller than every named
// target, the smallest named target (Qhd) is returned; this profile calls
// the function with 2560x1440, where Qhd fits exactly.
constexpr pipeline::SrTarget srTargetForPanel(uint32_t width, uint32_t height) {
    pipeline::SrTarget best = pipeline::SrTarget::Qhd;
    uint64_t bestPixels = 0;
    bool found = false;
    for (uint32_t id = 0; id <= uint32_t(pipeline::SrTarget::Uhd7K); ++id) {
        const auto target = pipeline::SrTarget(id);
        const auto box = pipeline::srTargetExtent(target);
        if (box.width == 0 || box.height == 0 || box.width > width || box.height > height) continue;
        const uint64_t pixels = uint64_t(box.width) * box.height;
        if (!found || pixels > bestPixels) {
            found = true;
            best = target;
            bestPixels = pixels;
        }
    }
    return best;
}

// Graph FG shows the real frame (M-1)/M of a source interval after it
// arrived (DisplayFgBudget.h). That fraction is not a measured latency.
// The smallest multiplier that still inserts a picture, and whose output
// stays inside the panel fit tolerance, is 2 when 2x fits. 3x also fits
// 60 fps on 200 Hz (180 <= 200*1.02) but holds the real frame for 2/3 of
// the interval instead of 1/2 and runs a second interpolation inside the
// same 800/fps budget. Returns 1 when even 2x would pass the panel.
constexpr unsigned lowestDelayFgMultiplier(FrameGenerationBackend backend, double contentFps, double refreshHz) {
    if (!(contentFps > 0) || !(refreshHz > 0)) return 1;
    constexpr unsigned m = 2;
    if (displayFgMultiplierSelectable(backend, m) && contentFps * m <= refreshHz * kDisplayFgFitTolerance)
        return m;
    return 1;
}

constexpr double graphFgRealFrameHoldFraction(unsigned multiplier) {
    return multiplier == 0 ? 0 : double(multiplier - 1) / double(multiplier);
}

constexpr unsigned rtx4060TiLiveFgMultiplier() {
    return lowestDelayFgMultiplier(FrameGenerationBackend::Vfg, kRtx4060TiCaptureFps, kRtx4060TiPanelHz);
}

// Same numerator as EngineController's `800.0/transportFps`.
inline constexpr double enhancementBudgetMs(double framesPerSecond) {
    return framesPerSecond > 0 ? 800.0 / framesPerSecond : 0;
}

inline constexpr bool isRtx4060TiDevice(uint32_t vendorId, uint32_t deviceId) {
    return vendorId == kNvidiaVendorId &&
        (deviceId == kRtx4060TiDeviceId || deviceId == kRtx4060Ti16GbDeviceId);
}

inline constexpr bool isRtx4060Ti8Gb(uint32_t vendorId, uint32_t deviceId, uint64_t dedicatedVideoBytes) {
    return isRtx4060TiDevice(vendorId, deviceId) &&
        dedicatedVideoBytes >= kRtx4060Ti8GbMemoryMin &&
        dedicatedVideoBytes < kRtx4060Ti8GbMemoryMax;
}

// Call on a default-constructed settings object for a fresh session.
// Does not change the frame-generation backend or the NR runtime: the caller
// has already chosen those from the adapter. Turning the multiplier to 1
// leaves that backend selected for when the user opts in.
inline void applyRtx4060TiFreshProfile(EnhancementSettings& settings) {
    settings.nr = false;
    settings.sr = false;
    settings.multiplier = 1;
    settings.lowLatency = false;
    settings.nrTemporal = false;
    settings.nrPolicy = pipeline::NrSizePolicy::Realtime;
    settings.model.performance = true;
    settings.nrReuse = NrReuseMode::Auto;
    settings.videoSrQuality = kRtx4060TiVideoSrQuality;
    settings.srTarget = srTargetForPanel(kRtx4060TiPanelWidth, kRtx4060TiPanelHeight);
    settings.srPrescale = pipeline::SrPrescale::Off;
    settings.srOutput = pipeline::SrOutput::Target;
    settings.dualSrEnabled = false;
    settings.smartSr = false;
    settings.videoDenoiseEnabled = false;
    settings.antiAlias.enabled = false;
    settings.beauty.enabled = false;
    settings.nrHoldStrength = 0;
    settings.dlssgLite = false;
    settings.vfgAutoRegulate = false;
    settings.hudLock = false;
    settings.flow = FlowQuality::Balanced;
    settings.fgMotionRefine = true;
}

// Fresh presentation when no presentation map is saved. A saved map wins.
// Flip discard and the frame-latency waitable object are already how the
// live swap chain is created (VideoPresenter sets waitable unless
// VEYRA_TEST_LEGACY_SWAPCHAIN). DXGI variable refresh is Present(0,
// ALLOW_TEARING) on that chain. Automatic is Present(0, 0) and does not
// pass the tearing flag. The variable-refresh switch turns Automatic into
// VSync, which waits on the latency object.
// Tearing keeps the latency cap at 3 and does not wait. A cap of 1 makes
// Present block once one frame is queued (dxgiMaximumFrameLatency). The
// output cap stays off: a cap holds a finished frame until its grid time.
// customFps is the panel rate so a later Custom cap does not start at 60.
// LiveCapturePacer does not hold in this mode (liveCapturePaceHolds).
// UltraLow is the capture profile that caps the content-lag reserve at a
// quarter of the transport interval, slews the FG phase down faster, caps
// the heavy-load deadline margin at 1.2 ms, and starts the FG-rejection
// hold at 0.4 s. It does not change the present flags. DisplayLockedPacing
// stays off here: it requires Automatic sync, no driver VRR, and a period
// of at least 55000 (about 181.8 Hz). Tearing fails the sync check, and
// 200 Hz is 50000. 180 Hz fixed Automatic can still lock; this seed does
// not lower that floor.
inline PresentationSettings rtx4060TiFreshPresentation() {
    PresentationSettings p;
    p.display = DisplaySync::Tearing;
    p.outputRate = OutputRateMode::Off;
    p.customFps = kRtx4060TiPanelHz;
    p.variableRefresh = false;
    p.latencyProfile = LatencyProfile::UltraLow;
    return p;
}

constexpr bool rtx4060TiTearingPresentContract() {
    const auto present = swapchainPresent(false, true, true);
    return present.syncInterval == 0 && present.allowTearing &&
        present.maximumFrameLatency == 3 && !present.waitForLatencyObject;
}

// Tight pixel product of the textures EnhanceGraph::createResources allocates
// when NR, SR, FG, colour, denoise, anti-alias, beauty, HUD and flow refine
// are off. YUY2 still allocates the NV12 planes (the graph always does) plus
// the packed ingress texture. Upload heaps are not dedicated VRAM. The
// swapchain is three RGBA8 buffers (PresentSink). D3D12 row padding, the
// driver and NGX weights are not included: NGX is not created on this path.
struct Rtx4060TiTextureEstimate {
    uint64_t graphBytes = 0;
    uint64_t uploadBytes = 0;
    uint64_t swapchainBytes = 0;
    constexpr uint64_t dedicatedBytes() const { return graphBytes + swapchainBytes; }
};

inline constexpr uint64_t align256(uint64_t bytes) { return (bytes + 255u) & ~uint64_t(255); }

// FrameBatch::Capacity is 8, so the generated pool is 2*(8-1) = 14. Disabled
// FG still allocates each slot at 1x1 (EnhanceGraph::createResources).
inline constexpr uint32_t kProfileGeneratedSlots = 14;

inline constexpr Rtx4060TiTextureEstimate estimateRtx4060TiOffPath(
    uint32_t sourceWidth, uint32_t sourceHeight, uint32_t presentWidth, uint32_t presentHeight, bool yuy2) {
    const uint64_t w = sourceWidth, h = sourceHeight, px = w * h;
    const uint64_t luma = px * 1;
    const uint64_t chroma = ((w + 1) / 2) * ((h + 1) / 2) * 2;
    const uint64_t packed = yuy2 ? (w / 2) * h * 4 : 0;
    const uint64_t srcRgba = px * 8;
    const uint64_t sourceReferences = px * 8 * 2;
    const uint64_t residual = px * 8;
    const uint64_t nrFlow = px * 4;
    const uint64_t baseFlow = px * 4;
    const uint64_t videoFrames = px * 4 * 2;
    const uint64_t confidence = px * 1;
    const uint64_t flowField = px * 4;
    const uint64_t depth = px * 4;
    const uint64_t placeholders = uint64_t(kProfileGeneratedSlots) * 4;
    const uint64_t zeroMotion = px * 4;
    const uint64_t zeroDepth = px * 4;
    const uint64_t rawW = (w + 3) / 4, rawH = (h + 3) / 4;
    const uint64_t nvofRaw = rawW * rawH * 4;
    const uint64_t nvofCost = rawW * rawH;
    const uint64_t nvofInputs = px * 4 * 2;
    const uint64_t fgStatus = uint64_t(kProfileGeneratedSlots) * 4;
    Rtx4060TiTextureEstimate e;
    e.graphBytes = luma + chroma + packed + srcRgba + sourceReferences + residual + nrFlow + baseFlow +
        videoFrames + confidence + flowField + depth + placeholders + zeroMotion + zeroDepth +
        nvofRaw + nvofCost + nvofInputs + fgStatus;
    const uint64_t lumaPitch = align256(w * 1);
    const uint64_t nv12 = (lumaPitch * h + lumaPitch * ((h + 1) / 2)) * 2;
    const uint64_t depthUpload = align256(w * 4) * h * 3;
    const uint64_t packedUpload = yuy2 ? align256((w / 2) * 4) * h * 2 : 0;
    e.uploadBytes = nv12 + depthUpload + packedUpload;
    e.swapchainBytes = uint64_t(presentWidth) * presentHeight * 4 * 3;
    return e;
}

// Textures if the user later enables one realtime NR layer and RTX Video SR
// low, FG still off, SDR, NR after SR. Work extent is the SR target.
// NR processes at 1080 and writes a full-size output at the work extent.
// Not measured VRAM.
inline constexpr Rtx4060TiTextureEstimate estimateRtx4060TiOptIn1080ToWork(
    uint32_t workW, uint32_t workH, uint32_t presentWidth, uint32_t presentHeight) {
    constexpr uint32_t kSrcW = 1920, kSrcH = 1080;
    auto e = estimateRtx4060TiOffPath(kSrcW, kSrcH, presentWidth, presentHeight, true);
    constexpr uint64_t srcPx = uint64_t(kSrcW) * kSrcH;
    const uint64_t workPx = uint64_t(workW) * workH;
    // Replaced: residual, base flow, video frames, depth, zero motion, zero depth were source-sized.
    const uint64_t replaced = srcPx * 8 + srcPx * 4 + srcPx * 4 * 2 + srcPx * 4 + srcPx * 4 + srcPx * 4;
    const uint64_t workRgba = workPx * 8;
    const uint64_t baseReferences = workPx * 8 * 2;
    const uint64_t residual = workPx * 8;
    const uint64_t baseFlow = workPx * 4;
    const uint64_t videoFrames = workPx * 4 * 2;
    const uint64_t depth = workPx * 4;
    const uint64_t zeroMotion = workPx * 4;
    const uint64_t zeroDepth = workPx * 4;
    const uint64_t videoSr = srcPx * 4 + workPx * 4;
    // NR layer owns its 1080p input (not borrowed: the full extent is the work
    // size), proxy, neural, final, residual, and a full-size output. Motion
    // is the shared nrFlow.
    const uint64_t nrLayer = srcPx * 8 + srcPx * 4 + srcPx * 4 + srcPx * 8 + srcPx * 8 + workPx * 8;
    e.graphBytes = e.graphBytes - replaced + workRgba + baseReferences + residual + baseFlow +
        videoFrames + depth + zeroMotion + zeroDepth + videoSr + nrLayer;
    const uint64_t depth1080 = align256(uint64_t(kSrcW) * 4) * kSrcH * 3;
    const uint64_t depthWork = align256(uint64_t(workW) * 4) * workH * 3;
    e.uploadBytes = e.uploadBytes - depth1080 + depthWork;
    return e;
}

inline constexpr Rtx4060TiTextureEstimate estimateRtx4060TiOptIn1080To1440(uint32_t presentWidth, uint32_t presentHeight) {
    return estimateRtx4060TiOptIn1080ToWork(kRtx4060TiPanelWidth, kRtx4060TiPanelHeight, presentWidth, presentHeight);
}

// Kept so the 4K working set can be compared with the 1440p one. The fresh
// profile does not seed this target.
inline constexpr Rtx4060TiTextureEstimate estimateRtx4060TiOptIn1080To4k(uint32_t presentWidth, uint32_t presentHeight) {
    return estimateRtx4060TiOptIn1080ToWork(3840, 2160, presentWidth, presentHeight);
}

inline constexpr uint64_t kEightGibibytes = 8ull << 30;

}
