#include "veyra/engine/DisplayLockedPacing.h"
#include "veyra/engine/LiveContentLagReserve.h"
#include "veyra/engine/Rtx4060TiProfile.h"

#include <cstdio>
#include <cstdint>

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) {
        ++failures;
        std::printf("FAIL %s\n", what);
    }
}
}

int main() {
    using namespace veyra::engine;
    constexpr uint64_t giB = 1ull << 30;
    constexpr uint64_t eightGbCard = 8 * giB;
    constexpr uint64_t sixteenGbCard = 16 * giB;
    constexpr uint64_t reported7957MiB = 7957ull * 1024 * 1024;

    check(isRtx4060Ti8Gb(kNvidiaVendorId, kRtx4060TiDeviceId, eightGbCard), "2803 with 8 GiB matches");
    check(isRtx4060Ti8Gb(kNvidiaVendorId, kRtx4060TiDeviceId, reported7957MiB), "2803 with 7957 MiB matches");
    check(!isRtx4060Ti8Gb(kNvidiaVendorId, kRtx4060TiDeviceId, sixteenGbCard), "2803 with 16 GiB is not the 8 GB profile");
    check(!isRtx4060Ti8Gb(kNvidiaVendorId, kRtx4060Ti16GbDeviceId, sixteenGbCard), "2805 with 16 GiB is not the 8 GB profile");
    check(isRtx4060Ti8Gb(kNvidiaVendorId, kRtx4060Ti16GbDeviceId, eightGbCard), "2805 that reports 8 GiB still matches the memory window");
    check(!isRtx4060Ti8Gb(kNvidiaVendorId, 0x2882, eightGbCard), "RTX 4060 (AD107) is not this profile");
    check(!isRtx4060Ti8Gb(kNvidiaVendorId, 0x2F04, 12 * giB), "RTX 5070 is not this profile");
    check(!isRtx4060Ti8Gb(0x1002, kRtx4060TiDeviceId, eightGbCard), "vendor must be NVIDIA");
    check(!isRtx4060Ti8Gb(kNvidiaVendorId, kRtx4060TiDeviceId, 0), "unknown memory does not match");
    check(!isRtx4060Ti8Gb(kNvidiaVendorId, kRtx4060TiDeviceId, 7 * giB - 1), "below 7 GiB does not match");
    check(!isRtx4060Ti8Gb(kNvidiaVendorId, kRtx4060TiDeviceId, 10 * giB), "10 GiB is outside the window");

    check(kDefaultVideoSrQuality == 2, "product fresh SR tier stays medium");
    EnhancementSettings factory;
    check(factory.videoSrQuality == 2 && factory.nrReuse == NrReuseMode::Off, "factory seed is medium SR and reuse off");
    check(!factory.nr && !factory.sr && factory.multiplier == 1, "factory neural stages stay off");
    check(factory.srTarget == veyra::pipeline::SrTarget::Uhd4K, "product SR target stays 4K");
    PresentationSettings factoryPresent;
    check(factoryPresent.display == DisplaySync::Automatic && !factoryPresent.variableRefresh &&
              factoryPresent.outputRate == OutputRateMode::Off && factoryPresent.customFps == 60.0 &&
              factoryPresent.latencyProfile == LatencyProfile::Balanced,
          "product presentation stays Automatic, balanced, with no cap");

    EnhancementSettings profile;
    profile.frameGenerationBackend = FrameGenerationBackend::XeSS;
    profile.nrRuntime = NrRuntime::NvidiaOriginal;
    applyRtx4060TiFreshProfile(profile);
    check(profile.validate().empty(), "profile settings validate");
    check(!profile.nr && !profile.sr && profile.multiplier == 1, "profile leaves NR, SR and FG off");
    check(!profile.dualSrEnabled && !profile.smartSr && !profile.videoDenoiseEnabled, "dual SR, smart SR and denoise stay off");
    check(!profile.antiAlias.enabled && !profile.beauty.enabled && profile.nrHoldStrength == 0, "AA, beauty and the stabiliser stay off");
    check(!profile.nrTemporal && !profile.lowLatency && profile.nrPolicy == veyra::pipeline::NrSizePolicy::Realtime, "NR stays one realtime layer without temporal");
    check(profile.model.performance, "SF performance model stays selected");
    check(profile.videoSrQuality == 1, "opt-in SR tier is low");
    check(profile.srTarget == veyra::pipeline::SrTarget::Qhd && profile.srPrescale == veyra::pipeline::SrPrescale::Off,
          "opt-in target is the 1440p panel without a prescale");
    check(srTargetForPanel(2560, 1440) == veyra::pipeline::SrTarget::Qhd, "2560x1440 selects Qhd");
    check(srTargetForPanel(3840, 2160) == veyra::pipeline::SrTarget::Uhd4K, "a 4K panel still selects 4K");
    check(srTargetForPanel(7680, 4320) == veyra::pipeline::SrTarget::Uhd8K, "an 8K panel selects 8K");
    check(srTargetForPanel(1920, 1080) == veyra::pipeline::SrTarget::Qhd, "a panel smaller than every target falls back to Qhd");
    const auto stage = veyra::pipeline::srStageExtents({1920, 1080}, profile.srTarget);
    check(stage.evaluated.width == 2560 && stage.evaluated.height == 1440 && stage.output == stage.evaluated,
          "1080p to Qhd evaluates to 2560x1440");
    const double scale = veyra::pipeline::srFitScale({1920, 1080}, {2560, 1440});
    check(scale == 2560.0 / 1920.0 && scale == 1440.0 / 1080.0, "1080p to 1440p scale is 2560/1920");
    check(scale == 4.0 / 3.0, "that scale is 4/3");
    check(uint64_t(3840) * 2160 * 4 == uint64_t(2560) * 1440 * 9, "4K is 9/4 the pixels of 1440p");
    check(profile.nrReuse == NrReuseMode::Auto, "NR reuse is automatic once NR is enabled");
    check(profile.frameGenerationBackend == FrameGenerationBackend::XeSS, "backend choice is left alone");
    check(profile.nrRuntime == NrRuntime::NvidiaOriginal, "NR runtime choice is left alone");
    check(!profile.dlssgLite && !profile.vfgAutoRegulate && !profile.hudLock, "lite FG, VFG auto and HUD lock stay off");
    check(profile.flow == FlowQuality::Balanced && profile.fgMotionRefine, "flow stays balanced and refine stays available");
    check(enhancementBudgetMs(60) * 60 == 800.0, "60 fps budget is 800/60 ms");
    check(enhancementBudgetMs(60) < 1000.0 / 60, "budget is inside the 60 fps interval");
    check(rtx4060TiLiveFgMultiplier() == 2, "60 fps on 200 Hz selects VFG 2x");
    check(lowestDelayFgMultiplier(FrameGenerationBackend::Vfg, 60, 200) == 2, "2x is the delay choice when 3x also fits");
    check(60.0 * 3 <= 200.0 * kDisplayFgFitTolerance && 60.0 * 4 > 200.0 * kDisplayFgFitTolerance,
          "3x fits a 200 Hz panel and 4x does not");
    check(lowestDelayFgMultiplier(FrameGenerationBackend::Vfg, 60, 100) == 1, "2x on 100 Hz exceeds the panel");
    check(lowestDelayFgMultiplier(FrameGenerationBackend::Vfg, 60, 60) == 1, "the source already fills a 60 Hz panel");
    check(lowestDelayFgMultiplier(FrameGenerationBackend::Vfg, 60, 119.88) == 2, "2x on 119.88 Hz stays inside the fit tolerance");
    check(graphFgRealFrameHoldFraction(2) == 0.5 && graphFgRealFrameHoldFraction(3) == 2.0 / 3.0 &&
              graphFgRealFrameHoldFraction(2) < graphFgRealFrameHoldFraction(3),
          "3x holds the real frame for a larger fraction of the source interval than 2x");
    const auto present = rtx4060TiFreshPresentation();
    check(present.display == DisplaySync::Tearing && present.outputRate == OutputRateMode::Off &&
              present.customFps == 200 && !present.variableRefresh && !present.enabled &&
              present.latencyProfile == LatencyProfile::UltraLow,
          "fresh presentation is tearing, uncapped, ultra-low, at a 200 fps custom number");
    check(rtx4060TiTearingPresentContract(), "tearing present is sync 0, tearing allowed, latency 3, no wait");
    check(!liveCapturePaceHolds(present.display, false), "tearing does not hold a finished capture frame");
    check(LiveContentLagReserve::cap(166667, LiveContentLagReserve::kUltraLow) <
              LiveContentLagReserve::cap(166667, LiveContentLagReserve::kBalanced),
          "ultra-low caps the content-lag reserve below the balanced cap");
    check(kPreciseWakeTail100ns == 2000 && kPreciseWakeTail100ns < 10000000 / 200,
          "the present spin tail is 0.20 ms, shorter than one 200 Hz refresh");

    DisplayLockedPacing::EligibilityInput lock;
    lock.appFg = true;
    lock.liveStream = true;
    lock.timelinePaced = true;
    lock.hasLease = true;
    lock.batchCount = 2;
    lock.automaticSync = true;
    lock.gridMeasured = true;
    lock.now100ns = 10000000;
    lock.lastVblank100ns = 9999000;
    lock.period100ns = 10000000.0 / 180.0;
    lock.nominalPeriod100ns = lock.period100ns;
    lock.latch100ns = 15000;
    lock.sourceIntervalMs = 1000.0 / 60.0;
    check(DisplayLockedPacing::eligible(lock), "180 Hz fixed Automatic FG is inside the lock");
    auto tearing = lock;
    tearing.automaticSync = false;
    check(!DisplayLockedPacing::eligible(tearing), "tearing is outside the lock");
    auto vrrSync = lock;
    vrrSync.vrrSync = true;
    check(!DisplayLockedPacing::eligible(vrrSync), "in-app VRR sync is outside the lock");
    auto driverVrr = lock;
    driverVrr.driverVrr = true;
    check(!DisplayLockedPacing::eligible(driverVrr), "driver VRR is outside the lock");
    auto hz200 = lock;
    hz200.period100ns = 10000000.0 / 200.0;
    hz200.nominalPeriod100ns = hz200.period100ns;
    check(!DisplayLockedPacing::eligible(hz200), "a 200 Hz period is below the lock floor");

    constexpr auto off = estimateRtx4060TiOffPath(1920, 1080, 1920, 1080, true);
    check(off.graphBytes == 159278512, "off-path graph texture bytes");
    check(off.uploadBytes == 39813120, "off-path upload bytes");
    check(off.swapchainBytes == 24883200, "1080p swapchain bytes");
    check(off.dedicatedBytes() == 184161712, "off-path dedicated bytes");
    check(off.dedicatedBytes() < kEightGibibytes, "off path fits in 8 GiB");
    check(kEightGibibytes - off.dedicatedBytes() == 8405772880ull, "off-path headroom against 8 GiB");

    constexpr auto window4k = estimateRtx4060TiOffPath(1920, 1080, 3840, 2160, true);
    check(window4k.graphBytes == off.graphBytes, "a 4K window does not grow the off-path graph");
    check(window4k.swapchainBytes == 99532800, "4K swapchain bytes");
    check(window4k.dedicatedBytes() < kEightGibibytes, "off path plus a 4K swapchain fits");

    constexpr auto optIn4k = estimateRtx4060TiOptIn1080To4k(3840, 2160);
    check(optIn4k.graphBytes == 731592112, "4K opt-in graph texture bytes");
    check(optIn4k.uploadBytes == 114462720, "4K opt-in upload bytes");
    check(optIn4k.dedicatedBytes() == 831124912, "4K opt-in dedicated bytes at a 4K window");
    check(optIn4k.dedicatedBytes() < kEightGibibytes, "4K opt-in textures fit in 8 GiB");
    check(optIn4k.graphBytes > off.graphBytes, "turning NR and SR on grows the graph");

    constexpr auto window1440 = estimateRtx4060TiOffPath(1920, 1080, 2560, 1440, true);
    check(window1440.graphBytes == off.graphBytes, "a 1440p window does not grow the off-path graph");
    check(window1440.swapchainBytes == 44236800, "1440p swapchain bytes");
    check(window1440.dedicatedBytes() == 203515312, "off-path dedicated bytes at a 1440p window");

    constexpr auto optIn = estimateRtx4060TiOptIn1080To1440(2560, 1440);
    check(optIn.graphBytes == 418248112, "1440p opt-in graph texture bytes");
    check(optIn.uploadBytes == 59166720, "1440p opt-in upload bytes");
    check(optIn.dedicatedBytes() == 462484912, "1440p opt-in dedicated bytes at a 1440p window");
    check(optIn.graphBytes < optIn4k.graphBytes, "1440p SR allocates fewer graph bytes than 4K SR");
    check(optIn.dedicatedBytes() < kEightGibibytes, "1440p opt-in textures fit in 8 GiB");

    std::printf("%s rtx 4060 ti profile off=%llu upload=%llu optIn=%llu\n",
        failures ? "FAIL" : "PASS",
        static_cast<unsigned long long>(off.dedicatedBytes()),
        static_cast<unsigned long long>(off.uploadBytes),
        static_cast<unsigned long long>(optIn.dedicatedBytes()));
    return failures ? 1 : 0;
}
