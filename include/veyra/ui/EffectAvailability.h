// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <cstdint>
#include "veyra/gfx/NvidiaAdapter.h"

namespace veyra::ui {
// Hardware gates are independent of packaging and runtime initialization. A
// qualifying adapter still needs the component files and a successful backend.
enum class HardwareEffect { Nvidia, NvidiaNr50, NvidiaNrSf, Vfg, AmdNr, Fsr4, CrossVendor, NvidiaAmpere, AmdFrc, AmdVfg };
struct EffectGpu {
    uint32_t vendor = 0;
    bool rtx = false, blackwell = false, ada = false, rx9000 = false;
    uint32_t deviceId = 0;
    bool rx7000 = false;
    bool ampere = false;
    bool win11 = true;
    bool fsr4Win10Unlocked = false;
};
constexpr bool hardwareSupports(HardwareEffect effect, EffectGpu gpu) {
    switch (effect) {
    case HardwareEffect::Nvidia: return gpu.vendor == 0x10DE && gpu.rtx;
    case HardwareEffect::NvidiaNr50: return gpu.vendor == 0x10DE && gpu.blackwell;
    case HardwareEffect::NvidiaNrSf: return gpu.vendor == 0x10DE && gpu.rtx;
    case HardwareEffect::Vfg: return (gpu.vendor == 0x10DE && (gpu.ada || gpu.blackwell || gpu.ampere)) || gfx::isRtxSpark(gpu.vendor, gpu.deviceId) || gpu.vendor == 0x1002;
    case HardwareEffect::NvidiaAmpere: return gpu.vendor == 0x10DE && (gpu.ampere || gpu.ada || gpu.blackwell);
    case HardwareEffect::AmdNr: return gpu.vendor == 0x1002 && (gpu.rx9000 || gpu.rx7000);
    case HardwareEffect::Fsr4: return gpu.vendor == 0x1002 && gpu.rx9000 && (gpu.win11 || gpu.fsr4Win10Unlocked);
    case HardwareEffect::AmdFrc: return gpu.vendor == 0x1002;
    // DirectML + HLSL VFG optimized engine: supported on AMD (mandatory/locked) and NVIDIA RTX 30/40/50 (toggleable).
    case HardwareEffect::AmdVfg: return gpu.vendor == 0x1002 || (gpu.vendor == 0x10DE && (gpu.ada || gpu.blackwell || gpu.ampere));
    case HardwareEffect::CrossVendor: return gpu.vendor == 0x10DE || gpu.vendor == 0x1002 || gpu.vendor == 0x8086;
    }
    return false;
}
}
