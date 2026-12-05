#pragma once
#include <cstdint>

namespace veyra::engine {
// DXGI present contract for one frame. Automatic is Present(0, 0): flip-model
// windowed presentation replaces a frame the desktop has not composed yet, so
// the newest submission is the one scanned at the next refresh, and the call
// does not ask for tearing. Explicit VSync is Present(1, 0) with the waitable
// swap chain's latency held at 1, and the owner waits on that object before
// it reads the next capture frame. Tearing is Present(0, ALLOW_TEARING) and
// only when the swap chain actually got the tearing flag.
//
// A waitable swap chain's own default latency is 1, and Present blocks once
// that many presents are queued. Automatic keeps the limit at 3 so a producer
// faster than the display is not stalled inside Present; replacement, not the
// latency cap, is what drops the unshown frames. Waiting on the object in
// Automatic would throttle submissions to the refresh (latency-min B3).
struct SwapchainPresent {
    unsigned syncInterval = 0;
    bool allowTearing = false;
    unsigned maximumFrameLatency = 3;
    bool waitForLatencyObject = false;
};

constexpr unsigned dxgiMaximumFrameLatency(bool waitForLatencyObject) {
    return waitForLatencyObject ? 1u : 3u;
}

constexpr SwapchainPresent swapchainPresent(bool vsync, bool tearingRequested, bool tearingSupported) {
    const bool wait = vsync;
    const bool tearing = tearingRequested && !vsync && tearingSupported;
    return SwapchainPresent{vsync ? 1u : 0u, tearing, dxgiMaximumFrameLatency(wait), wait};
}

// Ready-driven capture (a capture card or the screen, no frame generation)
// has a one-frame mailbox. A batch still sitting in the scheduler has not
// been presented. Reading now takes that mailbox slot, so a newer sample
// cannot replace it, and the scheduler then shows the older one after the
// batch that is already queued. Frame generation keeps its lookahead: this
// returns false and the GPU-completion gate stays in charge. File playback
// is not ready-driven and is not passed here.
constexpr bool deferMailboxWhilePresentQueued(bool readyDrivenCapture, bool frameGeneration, uint32_t schedulerOccupancy) {
    return readyDrivenCapture && !frameGeneration && schedulerOccupancy >= 1;
}

// No-FG physical capture on the independent present queue records the blit
// and Present before the CPU observes the producer fence. The present queue
// waits for that fence on the GPU, so the owner thread is not parked on it.
// VEYRA_TEST_CAPTURE_PRESENT_AFTER_READY sets forceAfterReady and restores
// the CPU observation. This is not a spin: a fence that is still open comes
// back as a scheduler retry below.
constexpr bool presentBeforeCpuFence(bool physicalCapture, bool frameGeneration, bool independentPresentQueue, bool forceAfterReady) {
    return physicalCapture && !frameGeneration && independentPresentQueue && !forceAfterReady;
}

// Fence and display-capacity retries. precise stays false: DeadlineWait only
// spins for the last kPreciseWakeTail100ns of a presentation deadline.
constexpr int64_t kGpuFenceRetry100ns = 2000;
constexpr int64_t kPreciseWakeTail100ns = 2000; // 0.20 ms; high-res timer wakes within ~0.18 ms

struct PresentRetry {
    int64_t wakeAt = 0;
    bool precise = false;
};
constexpr PresentRetry gpuFenceRetry(int64_t now) {
    return PresentRetry{now + kGpuFenceRetry100ns, false};
}

// How the real frame waits after the last generated frame of the same pair.
// The PTS map places that generated frame one output slot earlier
// (interval / multiplier: 8.333 ms at 60 fps 2x). The present loop waits
// until each frame's own deadline, so the newest pixels wait out that slot
// after the generated frame is already due.
// KeepPts leaves the slot. CapToRefresh shortens it to one nominal monitor
// refresh when that refresh is shorter than the slot (a 200 Hz panel is
// 5 ms; a 60 Hz panel is longer than the slot, so the deadline does not
// move). Immediate makes the real frame due at the generated frame's
// deadline. Fixed-refresh VSync is not Immediate: two presents in one
// refresh would drop one of them.
enum class RealFrameGapPolicy { KeepPts, CapToRefresh, Immediate };

constexpr RealFrameGapPolicy realFrameGapPolicy(bool tearingOrVrr, bool ultraLow, bool nominalRefreshKnown) {
    if (ultraLow && tearingOrVrr) return RealFrameGapPolicy::Immediate;
    if (nominalRefreshKnown) return RealFrameGapPolicy::CapToRefresh;
    return RealFrameGapPolicy::KeepPts;
}

// generatedDeadline <= 0 means this batch has no generated frame to measure
// against. A real deadline already at or before the generated one is kept.
constexpr int64_t realFramePresentDeadline100ns(int64_t realDeadline, int64_t generatedDeadline,
                                                int64_t refreshPeriod100ns, RealFrameGapPolicy policy) {
    if (policy == RealFrameGapPolicy::KeepPts || generatedDeadline <= 0) return realDeadline;
    if (realDeadline <= generatedDeadline) return realDeadline;
    if (policy == RealFrameGapPolicy::Immediate) return generatedDeadline;
    if (refreshPeriod100ns <= 0) return realDeadline;
    const int64_t gap = realDeadline - generatedDeadline;
    const int64_t hold = gap < refreshPeriod100ns ? gap : refreshPeriod100ns;
    return generatedDeadline + hold;
}

static_assert(swapchainPresent(false, false, true).syncInterval == 0);
static_assert(!swapchainPresent(false, false, true).allowTearing);
static_assert(swapchainPresent(false, false, true).maximumFrameLatency == 3);
static_assert(!swapchainPresent(false, false, true).waitForLatencyObject);
static_assert(swapchainPresent(true, true, true).syncInterval == 1);
static_assert(!swapchainPresent(true, true, true).allowTearing);
static_assert(swapchainPresent(true, false, true).maximumFrameLatency == 1);
static_assert(swapchainPresent(true, false, true).waitForLatencyObject);
static_assert(swapchainPresent(false, true, true).allowTearing);
static_assert(swapchainPresent(false, true, true).syncInterval == 0);
static_assert(!swapchainPresent(false, true, false).allowTearing);
static_assert(!deferMailboxWhilePresentQueued(false, false, 1));
static_assert(!deferMailboxWhilePresentQueued(true, true, 1));
static_assert(!deferMailboxWhilePresentQueued(true, false, 0));
static_assert(deferMailboxWhilePresentQueued(true, false, 1));
static_assert(presentBeforeCpuFence(true, false, true, false));
static_assert(!presentBeforeCpuFence(true, false, true, true));
static_assert(!presentBeforeCpuFence(true, true, true, false));
static_assert(!presentBeforeCpuFence(false, false, true, false));
static_assert(!gpuFenceRetry(0).precise);
static_assert(kPreciseWakeTail100ns == 2000);
static_assert(kPreciseWakeTail100ns * 6 < 10000000 / 60);
// One 200 Hz refresh is 5 ms (10000000/200 units of 100 ns). The precise
// wake spins only the last 1 ms of a deadline, so it is shorter than one
// refresh on a 200 Hz panel. This does not measure that panel.
static_assert(kPreciseWakeTail100ns < 10000000 / 200);
static_assert(realFrameGapPolicy(true, true, true) == RealFrameGapPolicy::Immediate);
static_assert(realFrameGapPolicy(false, true, true) == RealFrameGapPolicy::CapToRefresh);
static_assert(realFrameGapPolicy(false, false, false) == RealFrameGapPolicy::KeepPts);
// 60 fps 2x slot is 83333 units of 100 ns. A 200 Hz refresh is 50000.
// A 60 Hz refresh is 166666, longer than the slot.
static_assert(realFramePresentDeadline100ns(100000, 16667, 50000, RealFrameGapPolicy::CapToRefresh) == 66667);
static_assert(realFramePresentDeadline100ns(100000, 16667, 166666, RealFrameGapPolicy::CapToRefresh) == 100000);
static_assert(realFramePresentDeadline100ns(100000, 16667, 50000, RealFrameGapPolicy::Immediate) == 16667);
static_assert(realFramePresentDeadline100ns(100000, 16667, 50000, RealFrameGapPolicy::KeepPts) == 100000);
static_assert(realFramePresentDeadline100ns(100000, 0, 50000, RealFrameGapPolicy::Immediate) == 100000);
}
