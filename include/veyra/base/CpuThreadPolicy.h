#pragma once

// CPU thread budget for live playback. Pure functions: no affinity masks and
// no Win32 calls. Windows applies the result in CpuThreadApply.h.
//
// There is no settings key. The numbers below are the default, and they
// already depend on the CPU the process is running on. A stored override
// would have to repeat this function to mean the same thing.
//
// Fact: the counts and the Win32 priority values are what the call sites
// pass through. Estimate: the pixel divisor, the 60 fps reference, and the
// two-core reserve. Nothing here was timed on an i9-9900K.

#include <cstdint>

namespace veyra::base {

struct CpuTopology {
    unsigned logical = 1;
    // 0 means the OS did not report a physical-core count. The budget then
    // refuses to invent SMT and treats every logical processor as its own core.
    unsigned physical = 0;
};

enum class ThreadRole {
    Ui,
    CaptureDelivery,
    GraphOwner,
    // CUDA submit for graph frame generation. Not the capture callback.
    VfgWorker,
    AudioRender,
    LiveDecode,
    FileDecode,
    Demux,
    VirtualCamera,
    Logging,
    Diagnostics,
    Background,
    Input,
};

enum class ThreadPriorityClass {
    BelowNormal,
    Normal,
    AboveNormal,
};

// mmcssTask is a Windows MMCSS task name, or null when the thread stays at
// the Win32 priority only. pinLogicalCpu is always false: this tree has no
// measured reason to call SetThreadAffinityMask.
struct ThreadSchedule {
    ThreadPriorityClass priority;
    const wchar_t* mmcssTask;
    bool pinLogicalCpu;
};

enum class LiveCodec { Mjpeg, H264, Hevc, Av1, Other };

// Hardware decode does not get a slice pool. Software decode is clamped to
// this even if a caller asks for more.
inline constexpr unsigned kHardwareDecoderThreads = 1;
inline constexpr unsigned kMaxSoftwareDecoderThreads = 8;

// One live software worker per 720p of picture, before the core cap.
// 1920*1080 / (1280*720) is 2.25, so 1080p asks for 3. Estimate, not a bench.
inline constexpr unsigned kPixelsPerLiveThread = 1280u * 720u;

constexpr unsigned resolvedPhysical(CpuTopology topo) noexcept {
    const unsigned logical = topo.logical == 0 ? 1u : topo.logical;
    if (topo.physical == 0 || topo.physical > logical) return logical;
    return topo.physical < 1u ? 1u : topo.physical;
}

// Leave two physical cores for capture delivery, the graph owner, audio and
// the UI when the chip has them, so those threads are not required to share
// a core with a decoder. This is a count, not a pin. Estimate of the reserve
// size: two roles that stay busy (delivery/present, and audio/UI), not a
// measurement that two is optimal.
constexpr unsigned reservedPhysicalCores(unsigned physical) noexcept {
    if (physical >= 4) return 2;
    if (physical >= 2) return 1;
    return 0;
}

constexpr unsigned latencyCoreCap(CpuTopology topo) noexcept {
    const unsigned physical = resolvedPhysical(topo);
    const unsigned reserve = reservedPhysicalCores(physical);
    const unsigned room = physical > reserve ? physical - reserve : 1u;
    return room > kMaxSoftwareDecoderThreads ? kMaxSoftwareDecoderThreads : room;
}

constexpr ThreadSchedule scheduleFor(ThreadRole role) noexcept {
    switch (role) {
    case ThreadRole::Logging:
    case ThreadRole::Diagnostics:
    case ThreadRole::Background:
        return {ThreadPriorityClass::BelowNormal, nullptr, false};
    case ThreadRole::AudioRender:
        // Pro Audio is the High MMCSS category (documented for audio).
        return {ThreadPriorityClass::Normal, L"Pro Audio", false};
    case ThreadRole::CaptureDelivery:
        // The DirectShow callback copies one frame and returns. It stays on
        // Pro Audio, which this path already used. The Capture task's older
        // published default is Background Only, and that was not re-read on
        // a Windows 10 machine here, so the short callback is not moved.
        return {ThreadPriorityClass::Normal, L"Pro Audio", false};
    case ThreadRole::GraphOwner:
        // The owner runs for the whole session (present and enhance submit).
        // Playback is the Medium MMCSS category, above a normal UI thread and
        // below Pro Audio, so audio and the short capture callback can preempt it.
        return {ThreadPriorityClass::Normal, L"Playback", false};
    case ThreadRole::VfgWorker:
        // The worker submits the CUDA run that produces the generated frame.
        // Playback matches the graph owner: a normal UI or background thread
        // does not preempt that submit. Pro Audio stays with the capture
        // callback and audio, which remain above this thread. No affinity.
        // The Win32 base stays normal for the case where MMCSS is unavailable.
        return {ThreadPriorityClass::Normal, L"Playback", false};
    case ThreadRole::Input:
        // Gamepad/mouse message loop. Wakes briefly; not a decoder.
        return {ThreadPriorityClass::AboveNormal, nullptr, false};
    case ThreadRole::Ui:
    case ThreadRole::LiveDecode:
    case ThreadRole::FileDecode:
    case ThreadRole::Demux:
    case ThreadRole::VirtualCamera:
        return {ThreadPriorityClass::Normal, nullptr, false};
    }
    return {ThreadPriorityClass::Normal, nullptr, false};
}

// THREAD_PRIORITY_BELOW_NORMAL / NORMAL / ABOVE_NORMAL. Never HIGHEST or
// TIME_CRITICAL: those sit in the realtime band and starve the UI thread.
constexpr int win32ThreadPriority(ThreadPriorityClass priority) noexcept {
    switch (priority) {
    case ThreadPriorityClass::BelowNormal: return -1;
    case ThreadPriorityClass::AboveNormal: return 1;
    case ThreadPriorityClass::Normal: break;
    }
    return 0;
}

constexpr unsigned fpsFromFrameDuration100ns(std::int64_t duration100ns) noexcept {
    if (duration100ns <= 0) return 60;
    const std::int64_t fps = (10000000 + duration100ns / 2) / duration100ns;
    if (fps < 1) return 1;
    if (fps > 480) return 480;
    return static_cast<unsigned>(fps);
}

// Live software workers inside one frame (H.264/HEVC slice threads, dav1d
// tile threads) or MJPEG worker processes. Hardware decode does not call this.
// A 0 fps is treated as 60. A 0x0 size is treated as 1080p.
constexpr unsigned liveDecodeThreads(CpuTopology topo, LiveCodec codec,
    unsigned width, unsigned height, unsigned fps) noexcept {
    const unsigned logical = topo.logical == 0 ? 1u : topo.logical;
    const unsigned cap = latencyCoreCap(topo);
    if (codec == LiveCodec::Mjpeg) {
        // One thread per worker; the codec itself stays single-threaded.
        // 1080p60 (the Ripsaw 2016 ceiling) uses two workers so one slow
        // JPEG can overlap the next. Above that size or rate, four, still
        // inside the core cap. Fewer than four logical processors stay at one.
        if (logical < 4) return 1;
        const std::uint64_t pixels = std::uint64_t(width) * std::uint64_t(height);
        const unsigned rate = fps == 0 ? 60u : fps;
        const bool light = (pixels == 0 || pixels <= 1920ull * 1080ull) && rate <= 60u;
        const unsigned wanted = light ? 2u : 4u;
        return wanted > cap ? cap : wanted;
    }
    const std::uint64_t pixels = (width == 0 || height == 0)
        ? 1920ull * 1080ull
        : std::uint64_t(width) * std::uint64_t(height);
    unsigned byPixels = static_cast<unsigned>((pixels + kPixelsPerLiveThread - 1) / kPixelsPerLiveThread);
    if (byPixels < 1u) byPixels = 1u;
    const unsigned rate = fps == 0 ? 60u : fps;
    // 60 fps is the reference budget (about 16.7 ms). A 120 fps budget is
    // half of that, so the estimate asks for twice the slice/tile threads,
    // still inside the cap. At 30 fps the estimate steps down.
    if (rate >= 120u) {
        const unsigned scaled = byPixels > kMaxSoftwareDecoderThreads ? kMaxSoftwareDecoderThreads : byPixels * 2u;
        byPixels = scaled > kMaxSoftwareDecoderThreads ? kMaxSoftwareDecoderThreads : scaled;
    } else if (rate <= 30u && byPixels > 1u) {
        byPixels = (byPixels + 1u) / 2u;
    }
    if (byPixels > cap) byPixels = cap;
    if (logical < 2u) return 1u;
    if (byPixels < 2u && cap >= 2u && logical >= 4u && rate > 30u) byPixels = 2u;
    return byPixels < 1u ? 1u : byPixels;
}

// File playback may use FFmpeg frame threading. The 2026-09-22 note records
// that one thread fell below realtime for 1080p60 H.264/HEVC when hardware
// decode was unavailable, so two or more are kept when the CPU has them.
// The ceiling stays at four. On the i9-9900K (16 logical, 8 physical) this
// is 4, the same count the previous cores/2 clamp produced. The live-core
// reserve applies only when SMT is known (physical < logical); a chip with
// no siblings keeps the old floor.
constexpr unsigned fileDecodeThreads(CpuTopology topo) noexcept {
    const unsigned logical = topo.logical == 0 ? 1u : topo.logical;
    unsigned wanted = logical / 2u;
    if (wanted < 2u) wanted = logical >= 2u ? 2u : 1u;
    if (wanted > 4u) wanted = 4u;
    const bool smt = topo.physical > 0 && topo.physical < logical;
    if (smt) {
        const unsigned cap = latencyCoreCap(topo);
        if (wanted > cap) wanted = cap;
    }
    return wanted < 1u ? 1u : wanted;
}

// ASR and local translation. Quarter of the logical processors, from 1 to 4.
// On 16 logical processors this is 4, matching the previous ideal/4 clamp.
constexpr unsigned backgroundThreads(CpuTopology topo) noexcept {
    const unsigned logical = topo.logical == 0 ? 1u : topo.logical;
    unsigned wanted = logical / 4u;
    if (wanted < 1u) wanted = 1u;
    if (wanted > 4u) wanted = 4u;
    return wanted;
}

} // namespace veyra::base
