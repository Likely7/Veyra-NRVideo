#pragma once
#include <algorithm>
#include <cstdint>

namespace veyra::pipeline {

// One in-flight VFG pair holds two input buffers. The next capture frame needs
// a third buffer so its copy does not overwrite a buffer CUDA is still reading.
// A fourth frame would reuse the in-flight pair's previous slot, so the ingest
// gate allows only one outstanding completion.
inline constexpr unsigned kVfgInputSlots = 3;

constexpr unsigned vfgCaptureSlot(std::uint64_t frameIndex) noexcept {
    return static_cast<unsigned>(frameIndex % kVfgInputSlots);
}

constexpr unsigned vfgPreviousSlot(unsigned slot) noexcept {
    return (slot + kVfgInputSlots - 1u) % kVfgInputSlots;
}

// True when `next` is not one of the two buffers the in-flight pair still reads.
constexpr bool vfgInputFreeForNext(unsigned inFlightPrevious, unsigned inFlightCurrent, unsigned next) noexcept {
    return next < kVfgInputSlots && next != inFlightPrevious && next != inFlightCurrent;
}

// The capture read may start while the current pair's CUDA is still running.
// The real-frame fence has to be done first, so a second enhancement is not
// stacked on the direct queue. One completion and scheduler occupancy below 2
// keep the queues bounded. Over budget does not block: late generated frames
// are dropped at their deadline instead.
struct VfgOverlapIngest {
    bool enabled = false;
    bool frameGenerationRunning = false;
    bool nativeVfg = false;
    bool presentSink = false;
    unsigned pendingCompletions = 0;
    unsigned schedulerOccupancy = 0;
    bool realFrameFenceComplete = false;
};

constexpr bool vfgOverlapIngestAllowed(const VfgOverlapIngest& gate) noexcept {
    return gate.enabled && gate.frameGenerationRunning && gate.nativeVfg && !gate.presentSink
        && gate.pendingCompletions == 1 && gate.schedulerOccupancy < 2 && gate.realFrameFenceComplete;
}

// When `dropLate` is set, a generated frame is due only until its own deadline.
// The older rule keeps showing it into the next frame's slot, which is the
// late present. `dropLate` is the over-budget case of the overlap setting.
constexpr std::int64_t vfgGeneratedExpiry100ns(std::int64_t itemDeadline, std::int64_t nextDeadline,
                                                std::int64_t grace, bool dropLate, bool legacyLate) noexcept {
    if (dropLate) return itemDeadline;
    const std::int64_t slot = nextDeadline > itemDeadline ? nextDeadline - itemDeadline : 0;
    if (legacyLate) return std::max(itemDeadline + grace, nextDeadline - 25000);
    const std::int64_t tail = std::max<std::int64_t>(25000, slot * 2 / 5);
    return std::max(itemDeadline + grace, nextDeadline - tail);
}

constexpr bool vfgGeneratedFrameExpired(std::int64_t now, std::int64_t expiry) noexcept {
    return now > expiry;
}

}
