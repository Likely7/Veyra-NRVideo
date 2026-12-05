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
    check(profile.srTarget == veyra::pipeline::SrTarget::Uhd4K && profile.srPrescale == veyra::pipeline::SrPrescale::Off, "opt-in target stays 4K without a prescale");
    check(profile.nrReuse == NrReuseMode::Auto, "NR reuse is automatic once NR is enabled");
    check(profile.frameGenerationBackend == FrameGenerationBackend::XeSS, "backend choice is left alone");
    check(profile.nrRuntime == NrRuntime::NvidiaOriginal, "NR runtime choice is left alone");
    check(!profile.dlssgLite && !profile.vfgAutoRegulate && !profile.hudLock, "lite FG, VFG auto and HUD lock stay off");
    check(profile.flow == FlowQuality::Balanced && profile.fgMotionRefine, "flow stays balanced and refine stays available");
    check(enhancementBudgetMs(60) * 60 == 800.0, "60 fps budget is 800/60 ms");
    check(enhancementBudgetMs(60) < 1000.0 / 60, "budget is inside the 60 fps interval");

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

    constexpr auto optIn = estimateRtx4060TiOptIn1080To4k(3840, 2160);
    check(optIn.graphBytes == 731592112, "opt-in graph texture bytes");
    check(optIn.uploadBytes == 114462720, "opt-in upload bytes");
    check(optIn.dedicatedBytes() == 831124912, "opt-in dedicated bytes at a 4K window");
    check(optIn.dedicatedBytes() < kEightGibibytes, "opt-in textures fit in 8 GiB");
    check(optIn.graphBytes > off.graphBytes, "turning NR and SR on grows the graph");

    std::printf("%s rtx 4060 ti profile off=%llu upload=%llu optIn=%llu\n",
        failures ? "FAIL" : "PASS",
        static_cast<unsigned long long>(off.dedicatedBytes()),
        static_cast<unsigned long long>(off.uploadBytes),
        static_cast<unsigned long long>(optIn.dedicatedBytes()));
    return failures ? 1 : 0;
}
