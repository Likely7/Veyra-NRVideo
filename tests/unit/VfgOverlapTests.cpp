#include "veyra/pipeline/VfgOverlap.h"

#include <cstdio>

int main() {
    using veyra::pipeline::kVfgInputSlots;
    using veyra::pipeline::vfgCaptureSlot;
    using veyra::pipeline::vfgGeneratedExpiry100ns;
    using veyra::pipeline::vfgGeneratedFrameExpired;
    using veyra::pipeline::vfgInputFreeForNext;
    using veyra::pipeline::vfgOverlapIngestAllowed;
    using veyra::pipeline::vfgPreviousSlot;
    using veyra::pipeline::VfgOverlapIngest;
    int failed = 0;
    const auto check = [&](bool ok, const char* label) {
        std::printf("%s %s\n", ok ? "PASS" : "FAIL", label);
        if (!ok) ++failed;
    };

    check(kVfgInputSlots == 3, "the ring has a free slot besides the in-flight pair");
    bool ringOk = true;
    for (std::uint64_t frame = 1; frame < 24; ++frame) {
        const unsigned previous = vfgCaptureSlot(frame - 1);
        const unsigned current = vfgCaptureSlot(frame);
        const unsigned next = vfgCaptureSlot(frame + 1);
        const unsigned second = vfgCaptureSlot(frame + 2);
        ringOk = ringOk && vfgPreviousSlot(current) == previous;
        ringOk = ringOk && vfgInputFreeForNext(previous, current, next);
        ringOk = ringOk && !vfgInputFreeForNext(previous, current, second);
    }
    check(ringOk, "one extra frame lands in the free slot; a second extra reuses the in-flight previous slot");

    VfgOverlapIngest open;
    open.enabled = true;
    open.frameGenerationRunning = true;
    open.nativeVfg = true;
    open.pendingCompletions = 1;
    open.schedulerOccupancy = 1;
    open.realFrameFenceComplete = true;
    check(vfgOverlapIngestAllowed(open), "one in-flight pair with a finished real frame can take the next capture");
    open.enabled = false;
    check(!vfgOverlapIngestAllowed(open), "the setting off keeps the old wait");
    open.enabled = true;
    open.pendingCompletions = 2;
    check(!vfgOverlapIngestAllowed(open), "two completions would need a fourth buffer");
    open.pendingCompletions = 1;
    open.schedulerOccupancy = 2;
    check(!vfgOverlapIngestAllowed(open), "scheduler capacity stays 2");
    open.schedulerOccupancy = 0;
    open.realFrameFenceComplete = false;
    check(!vfgOverlapIngestAllowed(open), "the next enhancement waits until this real frame's fence is done");
    open.realFrameFenceComplete = true;
    open.presentSink = true;
    check(!vfgOverlapIngestAllowed(open), "present-sink generation is not this ring");
    open.presentSink = false;
    open.nativeVfg = false;
    check(!vfgOverlapIngestAllowed(open), "other backends keep their own gate");

    constexpr std::int64_t deadline = 1000000;
    constexpr std::int64_t next = deadline + 83333;
    constexpr std::int64_t grace = 100000;
    const auto kept = vfgGeneratedExpiry100ns(deadline, next, grace, false, false);
    const auto dropped = vfgGeneratedExpiry100ns(deadline, next, grace, true, false);
    check(dropped == deadline, "over budget the generated frame expires at its deadline");
    check(kept > deadline, "within budget a generated frame may still be shown after its deadline");
    check(vfgGeneratedFrameExpired(deadline + 1, dropped), "one tick past the deadline is dropped when over budget");
    check(!vfgGeneratedFrameExpired(deadline, dropped), "the deadline itself is still in time");
    check(!vfgGeneratedFrameExpired(deadline + 1, kept), "the same tick is kept when the budget fits");
    check(vfgGeneratedExpiry100ns(deadline, next, grace, true, true) == deadline,
          "the legacy late window also stops at the deadline when dropping");

    if (failed) {
        std::printf("FAILED %d\n", failed);
        return 1;
    }
    std::printf("OK\n");
    return 0;
}
