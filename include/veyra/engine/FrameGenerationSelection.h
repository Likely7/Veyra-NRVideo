// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "veyra/engine/EnhancementSettings.h"
#include <span>

namespace veyra::engine {
constexpr std::span<const uint32_t> frameGenerationMultiplierChoices(FrameGenerationBackend backend) {
    switch (backend) {
    case FrameGenerationBackend::Vfg:
    case FrameGenerationBackend::AmdVfg: return kVfgMultiplierChoices;
    case FrameGenerationBackend::Anr: return kAnrMultiplierChoices;
    default: return kFgMultiplierChoices;
    }
}

struct FrameGenerationAvailability {
    bool dlss = false, xess = false, fsr = false, fsr4 = false, vfg = false, anr = false, amdFrc = false, rife = false, amdVfg = false;
    constexpr bool supports(FrameGenerationBackend backend) const {
        switch (backend) {
        case FrameGenerationBackend::Dlss: return dlss;
        case FrameGenerationBackend::XeSS: return xess;
        case FrameGenerationBackend::Fsr: return fsr;
        case FrameGenerationBackend::Fsr4: return fsr4;
        case FrameGenerationBackend::Vfg: return vfg;
        case FrameGenerationBackend::Anr: return anr;
        case FrameGenerationBackend::AmdFrc: return amdFrc;
        case FrameGenerationBackend::Rife: return rife;
        case FrameGenerationBackend::AmdVfg: return amdVfg;
        }
        return false;
    }
};
// A fresh profile on an AMD RX 9000 starts on FSR 4 ML, AMD's ML frame
// generation; when the driver's provider does not offer it, the engine switches
// to FSR 3.1 at 2X and says so. Other AMD and Intel GPUs start on FSR 3.1.
constexpr FrameGenerationBackend defaultFrameGenerationBackend(uint32_t vendor, bool rx9000 = false) {
    return vendor == 0x1002 && rx9000 ? FrameGenerationBackend::Fsr4
        : vendor == 0x1002 || vendor == 0x8086 ? FrameGenerationBackend::Fsr : FrameGenerationBackend::Dlss;
}
// Keep usable manual choices. An unavailable saved choice prefers FSR 4 ML where
// it is offered (RX 9000), then the cross-vendor FSR 3.1, then XeSS; never an
// experimental provider.
constexpr FrameGenerationBackend restoredFrameGenerationBackend(
    FrameGenerationBackend saved, FrameGenerationAvailability available) {
    if (available.supports(saved)) return saved;
    if (available.fsr4) return FrameGenerationBackend::Fsr4;
    if (available.fsr) return FrameGenerationBackend::Fsr;
    if (available.xess) return FrameGenerationBackend::XeSS;
    if (available.dlss) return FrameGenerationBackend::Dlss;
    return saved; // No provider: the caller disables the effect with its reason.
}

struct VideoSrAvailability {
    bool rtxVsr = false;   // sr2 (kDefaultVideoSrQuality)
    bool fsr = false;      // sr5 (kVideoSrFsr)
    bool nis = false;      // sr24 (kVideoSrNis)
    bool amf = false;      // sr25 (kVideoSrAmf10)
    bool xess = false;     // sr27 (kVideoSrXess)
    bool fsr4 = false;     // sr28 (kVideoSrFsr4)
    bool dlss = false;     // sr0
};

// Keep usable manual SR selections. When a saved SR quality (such as default
// RTX Video SR = 2) cannot run on this adapter/package (#637), migrate to an
// available backend: non-RTX NVIDIA prefers NVIDIA NIS (zero external runtime,
// works on video/live/images), while AMD/Intel prefer FSR 3.1 then NIS.
constexpr uint32_t restoredVideoSrQuality(uint32_t saved, bool savedAvailable,
                                          VideoSrAvailability available,
                                          uint32_t vendor = 0, bool rtx = false) {
    if (savedAvailable) return saved;
    if (vendor == 0x10DEu && !rtx) {
        if (available.nis) return kVideoSrNis;
        if (available.fsr) return kVideoSrFsr;
    } else {
        if (available.fsr) return kVideoSrFsr;
        if (available.nis) return kVideoSrNis;
    }
    if (available.amf) return kVideoSrAmf10;
    if (available.xess) return kVideoSrXess;
    if (available.fsr4) return kVideoSrFsr4;
    if (available.rtxVsr) return kDefaultVideoSrQuality;
    if (available.dlss) return 0u;
    return saved;
}
}
