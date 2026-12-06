#include "veyra/engine/BufferingGate.h"

#include <cstdio>

using veyra::engine::BufferingGate;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++failures;
}
}  // namespace

namespace {
// The unit test only cares about the determination of buffer level and timeout, and the grace period is measured separately.
BufferingGate makeGate() {
    veyra::engine::BufferingGateLimits limits;
    limits.warmupMs = 0;
    return BufferingGate(limits);
}
}  // namespace

int main() {
    // Just opened, PCM is still 0: the buffer level will not be judged during the grace period (the misjudgment of field 2026-11-01 is here).
    {
        BufferingGate g;   // Default 2000 ms grace
        check(g.update(true, 0.0, 0.0, 0) == BufferingGate::Action::None, "warm-up: an empty ring right after open is not dryness");
        check(!g.holding(), "warm-up: nothing is held while the ring fills");
        g.update(true, 0.0, 0.0, 1999);
        check(!g.holding(), "warm-up: still filling one millisecond before the grace period ends");
        g.update(true, 0.0, 0.0, 2100);
        check(g.holding(), "warm-up: past the grace period a dry ring does hold");
    }
    // The steady state of the PCM loop is about 1 second (measured 987...1019): the recovery threshold must be lower than this, otherwise it will never be solved.
    {
        BufferingGate g = makeGate();
        g.update(true, 100.0, 100.0, 0);
        check(g.holding(), "a dry start holds");
        g.update(true, 987.0, 2517.0, 100);
        check(!g.holding(), "the steady PCM level (987 ms) releases the hold");
    }
    // Steady state is not maintained.
    {
        auto g = makeGate();
        check(g.update(true, 1000.0, 2517.0, 0) == BufferingGate::Action::None, "steady levels never ask for an action");
        check(!g.holding(), "steady levels do not hold");
    }
    // If it falls below the entry threshold, it will hold, but it is not yet time to reconnect.
    {
        auto g = makeGate();
        check(g.update(true, 250.0, 400.0, 1000) == BufferingGate::Action::None, "entering the hold is not an action");
        check(g.holding(), "below the enter thresholds the gate holds");
    }
    // Hysteresis: Remaining between enter and exit.
    {
        auto g = makeGate();
        g.update(true, 250.0, 400.0, 0);
        g.update(true, 800.0, 1200.0, 1000);
        check(g.holding(), "a partial recovery between enter and exit keeps holding");
    }
    // Both routes need to go back to exit to release.
    {
        auto g = makeGate();
        g.update(true, 250.0, 400.0, 0);
        g.update(true, 1100.0, 1600.0, 1000);
        check(!g.holding(), "reaching both exit thresholds releases the hold");
    }
    // Single channel low also enters the hold: the pre-read queue is disconnected and there is still a little bit of PCM left.
    {
        auto g = makeGate();
        g.update(true, 900.0, 100.0, 0);
        check(g.holding(), "a dry read-ahead queue alone is enough to hold");
    }
    // 5 second window, reconnect budget, abandonment.
    {
        auto g = makeGate();
        g.update(true, 100.0, 100.0, 0);
        check(g.update(true, 100.0, 100.0, 4999) == BufferingGate::Action::None, "nothing happens before 5 s");
        check(g.update(true, 100.0, 100.0, 5000) == BufferingGate::Action::Reconnect, "5 s of dryness asks for a reconnect");
        check(g.reconnects() == 1, "the reconnect is counted");
        check(g.update(true, 100.0, 100.0, 9000) == BufferingGate::Action::None, "a reconnect restarts the 5 s window");
        check(g.update(true, 100.0, 100.0, 10000) == BufferingGate::Action::Reconnect, "the budget allows a second reconnect");
        check(g.update(true, 100.0, 100.0, 15000) == BufferingGate::Action::GiveUp, "a spent budget gives up");
        check(g.gaveUp(), "giving up is sticky");
        check(g.update(true, 100.0, 100.0, 60000) == BufferingGate::Action::None, "a given-up gate stops asking");
    }
    // Data comes back after reconnection: release the hold and retain the reconnection count.
    {
        auto g = makeGate();
        g.update(true, 100.0, 100.0, 0);
        g.update(true, 100.0, 100.0, 5000);
        check(g.update(true, 1100.0, 1600.0, 6000) == BufferingGate::Action::None, "recovery after a reconnect is silent");
        check(!g.holding() && !g.gaveUp(), "recovery clears both hold and give-up");
        check(g.reconnects() == 1, "recovery keeps the reconnect count");
    }
    // Reconnection also failed: release the hold and keep "Abandoned" - the engine will prompt once accordingly, and the screen will no longer be frozen.
    {
        auto g = makeGate();
        g.update(true, 100.0, 100.0, 0);
        g.update(true, 100.0, 100.0, 5000);
        g.update(true, 100.0, 100.0, 10000);
        check(g.update(true, 100.0, 100.0, 15000) == BufferingGate::Action::GiveUp, "a third dry window gives up");
        g.abandon();
        check(!g.holding() && g.gaveUp(), "abandon releases the hold but keeps giving up");
    }
    // Re-grace after jumping or changing tracks: clearing and refilling does not count as interruption, but the reconnection count will not be reset.
    {
        BufferingGate g;   // Default 2000 ms grace
        g.update(true, 1000.0, 2517.0, 0);
        g.rearm(1000);
        check(g.update(true, 0.0, 0.0, 1500) == BufferingGate::Action::None, "rearm: an empty ring after a seek is not dryness");
        check(!g.holding(), "rearm: nothing is held while the ring refills");
        g.update(true, 0.0, 0.0, 3100);
        check(g.holding(), "rearm: past the grace period a dry ring holds again");
    }
    // It is not maintained when there is no audio (the local file has no audio track, or the audio track has been turned off).
    {
        auto g = makeGate();
        check(g.update(false, 0.0, 0.0, 0) == BufferingGate::Action::None, "no audio means no action");
        check(!g.holding(), "no audio never holds");
    }
    // The threshold can be changed from outside: field parameter adjustment by network.
    {
        veyra::engine::BufferingGateLimits limits;
        limits.warmupMs = 0;
        limits.enterPcmMs = 150.0;
        limits.exitPcmMs = 400.0;
        BufferingGate g(limits);
        g.update(true, 200.0, 5000.0, 0);
        check(!g.holding(), "a lowered enter threshold ignores 200 ms of PCM");
        g.update(true, 100.0, 5000.0, 1000);
        check(g.holding(), "the lowered threshold still holds at 100 ms");
    }

    if (failures) std::printf("buffering gate: %d failure(s)\n", failures);
    else std::printf("buffering gate: all checks passed\n");
    return failures ? 1 : 0;
}
