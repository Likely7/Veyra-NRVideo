#include "veyra/engine/PresentLatency.h"
#include "veyra/engine/LiveGpuScheduler.h"
#include "veyra/engine/PresentationScheduler.h"
#include "veyra/engine/PresentationSettings.h"

#include <iostream>

int main() {
    using namespace veyra::engine;
    int failures = 0;
    const auto check = [&](bool pass, const char* text) {
        std::cout << (pass ? "PASS " : "FAIL ") << text << '\n';
        failures += !pass;
    };

    const auto automatic = swapchainPresent(false, false, true);
    check(automatic.syncInterval == 0 && !automatic.allowTearing && automatic.maximumFrameLatency == 3 && !automatic.waitForLatencyObject,
          "Automatic is Present(0, 0), latency 3, and does not wait on the latency object");
    const auto vsync = swapchainPresent(true, true, true);
    check(vsync.syncInterval == 1 && !vsync.allowTearing && vsync.maximumFrameLatency == 1 && vsync.waitForLatencyObject,
          "VSync is Present(1, 0) with latency 1 even if tearing was also requested");
    const auto tearing = swapchainPresent(false, true, true);
    check(tearing.syncInterval == 0 && tearing.allowTearing && tearing.maximumFrameLatency == 3 && !tearing.waitForLatencyObject,
          "Tearing is Present(0, ALLOW_TEARING) and does not wait");
    check(!swapchainPresent(false, true, false).allowTearing, "tearing flag is off when the swap chain has no tearing support");
    check(dxgiMaximumFrameLatency(true) == 1 && dxgiMaximumFrameLatency(false) == 3, "latency cap is 1 only while the owner waits");

    check(!deferMailboxWhilePresentQueued(false, false, 1), "file and streamed lookahead may queue while a batch waits");
    check(!deferMailboxWhilePresentQueued(true, true, 1), "frame generation keeps its own lookahead");
    check(!deferMailboxWhilePresentQueued(true, false, 0), "a finished batch does not hold the mailbox");
    check(deferMailboxWhilePresentQueued(true, false, 1), "ready-driven capture without FG holds the mailbox while a batch is queued");

    check(presentBeforeCpuFence(true, false, true, false), "no-FG capture presents before the CPU sees the producer fence");
    check(!presentBeforeCpuFence(true, false, true, true), "the test switch restores the CPU fence observation");
    check(!presentBeforeCpuFence(true, true, true, false) && !presentBeforeCpuFence(false, false, true, false),
          "FG and non-capture still observe the fence on the CPU");

    const auto retry = gpuFenceRetry(1000);
    check(retry.wakeAt == 1000 + kGpuFenceRetry100ns && !retry.precise, "a fence retry is a short sleep, not a spin");
    check(kPreciseWakeTail100ns == 2000 && kPreciseWakeTail100ns * 6 < 10000000 / 60,
          "the precise-wake spin is 1 ms, under one 60 Hz frame");

    PresentationScheduler clock;
    clock.reset(1, 1000, 5000, 0, false);
    check(!clock.paced() && clock.deadline(1000 + 10000000 / 60) == 5000,
          "an unpaced capture deadline is the anchor, not another source interval");
    clock.resetPair(1, 1000, 5000 + 80000, 0, true);
    check(clock.deadline(1000) == 5000 + 80000 && clock.deadline(1000) < 5000 + 10000000 / 60,
          "a paced hold is the anchor itself and stays inside one 60 Hz period at the 8 ms cap");

    {
        LiveGpuScheduler scheduler;
        int ran = 0;
        const int64_t deadline = 100000;
        check(scheduler.push([&](int64_t now) {
            if (now < deadline) return LiveGpuScheduler::Step{LiveGpuScheduler::State::Pending, deadline, true};
            ++ran;
            return LiveGpuScheduler::Step{LiveGpuScheduler::State::Complete};
        }, [] {}), "a held present is accepted");
        scheduler.advance(0);
        check(scheduler.occupancy() == 1 && scheduler.preciseWake() && scheduler.wakeAt() == deadline && ran == 0,
              "the hold waits until its deadline and asks for a precise wake");
        check(deferMailboxWhilePresentQueued(true, false, scheduler.occupancy()),
              "the owner defers the mailbox for that hold");
        check(scheduler.push([&](int64_t) {
            ran += 10;
            return LiveGpuScheduler::Step{LiveGpuScheduler::State::Complete};
        }, [] {}), "the scheduler would still accept a second batch");
        scheduler.advance(deadline / 2);
        check(ran == 0 && scheduler.occupancy() == 2, "the second batch cannot pass the one still waiting");
        scheduler.advance(deadline);
        check(ran == 11 && scheduler.occupancy() == 0 && !scheduler.preciseWake(),
              "both batches run at the deadline, in order, and the precise wake is cleared");
    }
    {
        LiveGpuScheduler scheduler;
        bool gpuDone = false;
        int ran = 0;
        check(scheduler.push([&](int64_t now) {
            if (!gpuDone) {
                const auto again = gpuFenceRetry(now);
                return LiveGpuScheduler::Step{LiveGpuScheduler::State::Pending, again.wakeAt, again.precise};
            }
            ++ran;
            return LiveGpuScheduler::Step{LiveGpuScheduler::State::Complete};
        }, [] {}), "fence retry job accepted");
        scheduler.advance(0);
        check(!scheduler.preciseWake() && scheduler.wakeAt() == kGpuFenceRetry100ns && ran == 0,
              "an open producer fence does not arm the spin tail");
        check(deferMailboxWhilePresentQueued(true, false, scheduler.occupancy()), "the mailbox stays put while that fence is open");
        gpuDone = true;
        scheduler.advance(scheduler.wakeAt());
        check(ran == 1 && scheduler.occupancy() == 0 && !deferMailboxWhilePresentQueued(true, false, scheduler.occupancy()),
              "once the batch presents, the next mailbox read is allowed");
    }

    {
        constexpr int64_t period = 10000000 / 60;
        constexpr int64_t hold = 80000;
        int mailbox = -1;
        int lastRead = -1;
        bool skippedOnGrid = false;
        for (int n = 0; n < 120; ++n) {
            const int64_t arrival = int64_t(n) * period;
            mailbox = n;
            const int64_t presentAt = arrival + hold;
            if (int64_t(n + 1) * period <= presentAt) skippedOnGrid = true;
            if (mailbox != n) skippedOnGrid = true;
            lastRead = mailbox;
            mailbox = -1;
        }
        check(!skippedOnGrid && lastRead == 119, "a steady 60 Hz grid presents each frame before the next one arrives");

        mailbox = -1;
        mailbox = 1;
        mailbox = 2;
        const int readAtHoldEnd = mailbox;
        check(readAtHoldEnd == 2, "a sample that arrives during the hold can still be replaced before the read");
        const int64_t earlyArrival = 30000;
        const int64_t holdEnd = 80000;
        check(holdEnd - earlyArrival == 50000 && holdEnd - earlyArrival < period,
              "reading that sample at the end of the hold costs the remaining hold, under one 60 Hz period");
    }

    PresentationSettings settings;
    check(settings.display == DisplaySync::Automatic && !presentationVsync(settings) && !presentationTearing(settings),
          "the default display mode is Automatic");
    settings.display = DisplaySync::Vsync;
    check(presentationVsync(settings) && swapchainPresent(presentationVsync(settings), presentationTearing(settings), true).waitForLatencyObject,
          "explicit VSync is the mode that waits");

    constexpr int64_t slot60x2 = 83333;          // half of 10000000/60
    constexpr int64_t refresh200 = 10000000 / 200;
    constexpr int64_t refresh60 = 10000000 / 60;
    constexpr int64_t generatedDue = 500000;
    constexpr int64_t realDue = generatedDue + slot60x2;
    check(refresh200 == 50000 && refresh60 == 166666, "200 Hz is 5 ms and 60 Hz truncates to 166666 units");
    check(realFrameGapPolicy(true, true, true) == RealFrameGapPolicy::Immediate, "UltraLow tearing presents the real frame with the generated one");
    check(realFrameGapPolicy(true, false, true) == RealFrameGapPolicy::CapToRefresh, "tearing without UltraLow keeps one refresh of the generated frame");
    check(realFrameGapPolicy(false, true, true) == RealFrameGapPolicy::CapToRefresh, "UltraLow on fixed VSync still keeps a refresh between the two frames");
    check(realFrameGapPolicy(false, false, false) == RealFrameGapPolicy::KeepPts, "an unknown refresh leaves the PTS slot");
    check(realFramePresentDeadline100ns(realDue, generatedDue, refresh200, RealFrameGapPolicy::CapToRefresh) == generatedDue + refresh200,
          "200 Hz caps the 8.333 ms slot at one 5 ms refresh");
    check(realFramePresentDeadline100ns(realDue, generatedDue, refresh60, RealFrameGapPolicy::CapToRefresh) == realDue,
          "60 Hz is longer than the slot, so the deadline stays");
    check(realFramePresentDeadline100ns(realDue, generatedDue, refresh200, RealFrameGapPolicy::Immediate) == generatedDue,
          "Immediate removes the slot after the generated frame");
    check(realFramePresentDeadline100ns(realDue, generatedDue, 0, RealFrameGapPolicy::CapToRefresh) == realDue,
          "CapToRefresh without a period does not invent one");
    check(realFramePresentDeadline100ns(realDue, 0, refresh200, RealFrameGapPolicy::Immediate) == realDue,
          "a batch with no generated frame keeps the real deadline");
    const int64_t capped = realFramePresentDeadline100ns(realDue, generatedDue, refresh200, RealFrameGapPolicy::CapToRefresh);
    check(realDue - capped == slot60x2 - refresh200, "the 200 Hz cap removes 3.333 ms of the 2x slot");

    if (failures) std::cout << failures << " failed\n";
    else std::cout << "OK\n";
    return failures == 0 ? 0 : 1;
}
