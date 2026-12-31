// Realtime preview scheduling policy tests (REALTIME_AV_SCHEDULING_REPAIR P2/P3).
// Pure PTS/clock mathematics: no GPU, no WASAPI. The simulations mirror the
// engine's streaming candidate drop — decode is ordered and instantaneous
// relative to enhancement cost; only the enhancement opportunity of an
// expired candidate is dropped.
#include "veyra/engine/RealtimePreviewScheduling.h"
#include "veyra/engine/DisplayFgBudget.h"
#include "veyra/engine/SmoothClock.h"
#include <cmath>
#include <limits>
#include <utility>
#include <algorithm>
#include <cstdint>
#include <iostream>
#include <vector>

using namespace veyra::engine;

namespace {
int failures = 0;
void check(bool ok, const char* text) {
    std::cout << (ok ? "PASS " : "FAIL ") << text << '\n';
    failures += !ok;
}

struct Simulation {
    std::vector<double> submittedPts;
    uint64_t skipped = 0;
    std::vector<double> completionLatenessMs;
};

// Mirrors the engine loop: the source is ready at its PTS, enhancement of one
// submitted frame costs costMs, and the next selection happens when the GPU
// batch completed. Expired candidates are dropped while a newer decoded frame
// exists; the final candidate before EOF is always kept.
Simulation simulateFilePreview(double intervalMs, double costMs, double durationMs) {
    Simulation sim;
    double readyAt = 0;      // wall/media clock when the engine can select
    double nextPts = 0;      // next decoded candidate PTS
    while (nextPts < durationMs) {
        double pts = nextPts;
        while (previewCandidateExpired(readyAt, pts, intervalMs) && pts + intervalMs < durationMs) {
            ++sim.skipped;
            pts += intervalMs;
        }
        sim.submittedPts.push_back(pts);
        sim.completionLatenessMs.push_back(readyAt + costMs - pts);
        readyAt += costMs;
        nextPts = pts + intervalMs;
    }
    return sim;
}
}

int main() {
    // --- candidate expiry boundaries
    check(!previewCandidateExpired(0, 0, 16.7), "window start is not expired");
    check(!previewCandidateExpired(16.0, 0, 16.7), "inside window is not expired");
    check(!previewCandidateExpired(16.71, 0, 16.7), "grace epsilon keeps the boundary frame");
    check(previewCandidateExpired(16.72, 0, 16.7), "just past the window is expired");
    check(!previewCandidateExpired(1000, 500, 0), "unknown cadence never drops a candidate");
    check(!previewGeneratedExpired(105, 100), "generated result within 10ms grace is presentable");
    check(previewGeneratedExpired(110.2, 100), "generated result past the grace is expired");

    // --- 30fps source, 15fps capacity: uniform every-other coverage
    {
        const auto sim = simulateFilePreview(1000.0 / 30, 67.0, 3000.0);
        std::cout << "30to15 submitted=" << sim.submittedPts.size() << " skipped=" << sim.skipped << '\n';
        check(sim.submittedPts.size() >= 42 && sim.submittedPts.size() <= 48,
            "30fps at half capacity submits about half the frames");
        // Exclude the EOF tail (final candidates are always kept regardless
        // of expiry) and the warmup pair.
        bool uniform = sim.submittedPts.size() > 2;
        double maxGap = 0;
        for (size_t i = 2; i < sim.submittedPts.size(); ++i) {
            if (sim.submittedPts[i] > 3000.0 - 2 * (1000.0 / 30)) break;
            const double gap = sim.submittedPts[i] - sim.submittedPts[i - 1];
            maxGap = std::max(maxGap, gap);
            uniform &= gap > 1.5 * (1000.0 / 30) && gap < 2.5 * (1000.0 / 30);
        }
        check(uniform && maxGap > 0 && maxGap < 2.5 * (1000.0 / 30),
            "30->15 sampling spreads across the whole second, not front-loaded");
        check(sim.submittedPts.back() >= 3000.0 - 3 * (1000.0 / 30),
            "sampling reaches the media tail instead of stalling");
        double maxLate = 0;
        for (double late : sim.completionLatenessMs) maxLate = std::max(maxLate, late);
        check(maxLate < 70.0 + 2 * (1000.0 / 30) + 0.5,
            "steady-state display lateness stays bounded by one completion plus window");
    }

    // --- 60fps source, 51/60 capacity: skips distributed, lateness bounded
    {
        const auto sim = simulateFilePreview(1000.0 / 60, 1000.0 / 51, 4000.0);
        std::cout << "60underrate submitted=" << sim.submittedPts.size() << " skipped=" << sim.skipped << '\n';
        check(sim.skipped > 0 && sim.skipped < sim.submittedPts.size() / 3,
            "51/60 under-rate skips a bounded fraction, not most frames");
        double maxGap = 0;
        for (size_t i = 1; i < sim.submittedPts.size(); ++i)
            maxGap = std::max(maxGap, sim.submittedPts[i] - sim.submittedPts[i - 1]);
        check(maxGap <= 3 * (1000.0 / 60) + 0.01, "60fps under-rate never leaves a long display gap");
        double maxLate = 0;
        for (double late : sim.completionLatenessMs) maxLate = std::max(maxLate, late);
        check(maxLate < 100.0, "under-rate display lateness stays bounded (no runaway backlog)");
    }

    // --- extreme overload: still submits the freshest candidate (no black)
    {
        const auto sim = simulateFilePreview(1000.0 / 60, 200.0, 2000.0);
        std::cout << "extreme submitted=" << sim.submittedPts.size() << '\n';
        check(!sim.submittedPts.empty(), "extreme overload still presents candidates");
        bool spaced = true;
        for (size_t i = 1; i < sim.submittedPts.size(); ++i)
            spaced &= sim.submittedPts[i] - sim.submittedPts[i - 1] > 0;
        check(spaced, "submissions stay PTS-ordered and strictly increasing");
        check(sim.submittedPts.back() >= 2000.0 - 3 * (1000.0 / 60), "even extreme overload keeps covering the timeline");
    }

    // --- XeSS generation gate hysteresis
    {
        XessGenerationGate gate;
        const double interval = 1000.0 / 60;
        bool changed = false;
        for (int i = 0; i < 11; ++i) changed |= gate.observe(50.0, interval);
        check(!changed && !gate.suppressed(), "eleven late frames do not yet suppress XeSS generation");
        check(gate.observe(50.0, interval) && gate.suppressed(), "twelfth sustained late frame suppresses");
        bool flapped = false;
        for (int i = 0; i < 200 && !flapped; ++i)
            flapped = i % 2 ? gate.observe(5.0, interval) : gate.observe(50.0, interval);
        check(gate.suppressed() && !flapped, "flapping lateness while suppressed never re-enables");
        gate.observe(50.0, interval); // clear the healthy streak left by the flap tail
        bool resumed = false;
        for (int i = 0; i < 59; ++i) resumed |= gate.observe(5.0, interval);
        check(!resumed && gate.suppressed(), "fifty-nine healthy frames keep generation suppressed");
        check(gate.observe(5.0, interval) && !gate.suppressed(), "sixtieth healthy frame re-enables generation");
        gate.observe(50.0, interval);
        gate.reset();
        check(!gate.suppressed(), "reset clears suppression state");
    }

    // --- Live FG output hint (latency-min; suggestion only, never applied)
    {
        using B = FrameGenerationBackend;
        check(displayFgSuggestion(B::Dlss, 6, 60, 320) == 4, "DLSS 6X at 60 fps on 320 Hz suggests 4X (5X is not a DLSS multiplier)");
        check(displayFgSuggestion(B::Dlss, 4, 60, 320) == 0, "DLSS 4X at 60 fps on 320 Hz fits: no hint");
        check(displayFgSuggestion(B::Dlss, 2, 60, 320) == 0, "2X below the refresh: no hint");
        check(displayFgSuggestion(B::Vfg, 8, 60, 320) == 5, "VFG 8X at 60 fps on 320 Hz suggests 5X");
        check(displayFgSuggestion(B::Dlss, 3, 60, 144) == 2, "3X at 60 fps on 144 Hz suggests 2X");
        check(displayFgSuggestion(B::Dlss, 4, 60, 240) == 0, "4X at 60 fps on 240 Hz fits exactly");
        check(displayFgSuggestion(B::Dlss, 2, 60, 119.88) == 0, "2X at 60 fps on 119.88 Hz is within the fit tolerance");
        check(displayFgSuggestion(B::Dlss, 2, 60, 60) == 1, "60 fps on 60 Hz suggests turning generation off");
        check(displayFgSuggestion(B::Dlss, 2, 59.94, 60) == 1, "59.94 fps capture on 60 Hz suggests off");
        check(displayFgSuggestion(B::Dlss, 2, 60, 59.94) == 1, "60 fps on 59.94 Hz suggests off");
        check(displayFgSuggestion(B::XeSS, 2, 60, 60) == 1, "XeSS 2X with the source filling the panel suggests off");
        check(displayFgSuggestion(B::Fsr, 2, 60, 60) == 1, "FSR 2X with the source filling the panel suggests off");
        check(displayFgSuggestion(B::Dlss, 2, 30, 60) == 0, "a 30 fps game with 2X on 60 Hz: no hint");
        check(displayFgSuggestion(B::Dlss, 4, 30, 60) == 2, "a 30 fps game with 4X on 60 Hz suggests 2X");
        check(displayFgSuggestion(B::Dlss, 6, 60, 100) == 2, "60 fps on 100 Hz with 6X suggests 2X: it still adds pictures per refresh");
        check(displayFgSuggestion(B::Dlss, 2, 60, 100) == 0, "60 fps on 100 Hz with 2X: no hint (Automatic replaces the surplus)");
        check(displayFgSuggestion(B::Dlss, 2, 40, 60) == 0, "40 fps on 60 Hz with 2X: no hint");
        check(displayFgSuggestion(B::XeSS, 4, 60, 144) == 2, "XeSS 4X at 60 fps on 144 Hz suggests 2X");
        check(displayFgSuggestion(B::XeSS, 4, 60, 200) == 3, "XeSS 4X at 60 fps on 200 Hz suggests 3X");
        check(displayFgSuggestion(B::Fsr, 2, 60, 100) == 0, "FSR has no lower multiplier than 2X: no hint on 100 Hz");
        check(displayFgSuggestion(B::Dlss, 6, 0, 60) == 0 && displayFgSuggestion(B::Dlss, 6, 60, 0) == 0, "unknown rates suggest nothing");
        check(displayFgSuggestion(B::Dlss, 1, 60, 60) == 0, "no generation requested: no hint");
        check(displayFgSuggestion(B::Dlss, 6, 60, 100, true) == 1, "under VSync 60 fps on 100 Hz suggests off: the surplus would wait");
        check(displayFgSuggestion(B::Dlss, 2, 60, 100, true) == 1, "under VSync 2X at 60 fps on 100 Hz suggests off");
        check(displayFgSuggestion(B::Dlss, 6, 60, 320, true) == 4, "under VSync a fitting lower multiplier is suggested");
        check(displayFgSuggestion(B::Dlss, 2, 30, 60, true) == 0, "under VSync a fitting request: no hint");
        check(displayFgSuggestion(B::XeSS, 4, 60, 144, true) == 2, "under VSync XeSS 4X on 144 Hz suggests 2X");

        DisplayFgBudgetGate gate(15000000);
        check(gate.update(4, 0) && gate.applied() == 4, "first hint decision applies at once");
        check(!gate.update(0, 10000000) && gate.applied() == 4, "a new decision waits for the hold");
        check(!gate.update(2, 20000000) && gate.applied() == 4, "a different candidate restarts the hold");
        check(!gate.update(0, 30000000) && !gate.update(0, 44000000) && gate.applied() == 4, "1.4 s of a candidate is not enough");
        check(gate.update(0, 45000000) && gate.applied() == 0, "a candidate held 1.5 s applies");
        check(!gate.update(0, 46000000), "an unchanged decision reports no change");
        gate.reset();
        check(!gate.valid() && gate.update(6, 47000000) && gate.applied() == 6, "reset applies the next decision at once");
    }

    // SmoothClock: pictures timed against the position of the sound.
    {
        constexpr double kPicture = 1001.0 / 24;
        struct Result { double shortest, longest, apart; bool backwards; };
        // Real time between pictures that are due every kPicture of film, asked for every so many milliseconds.
        const auto shown = [&](auto device, double rate, bool even, int every = 1) {
            SmoothClock clock;
            double due = kPicture, last = -1, shortest = 1e9, longest = 0, before = -1e9, apart = 0;
            bool backwards = false;
            for (int now = 0; now < 30000; now += every) {
                const double raw = device(now), at = even ? clock.at(now, raw, rate) : raw;
                backwards |= even && at < before;
                before = at;
                if (now > 1000) apart = std::max(apart, std::abs(at - raw));
                if (at < due) continue;
                if (last >= 0) { shortest = std::min(shortest, now - last); longest = std::max(longest, now - last); }
                last = now;
                while (due <= at) due += kPicture;
            }
            return Result{shortest, longest, apart, backwards};
        };
        // Steps as measured on a virtual mixer: the position is up to 20 ms ahead or behind, and jumps between the two.
        const auto uneven = [](int now) { return now + ((now / 1700) % 2 ? 10.0 : -10.0) + (now / 430 % 3 - 1) * 4.0; };
        const auto steady = [](int now) { return double(now); };
        const auto raw = shown(uneven, 1, false), even = shown(uneven, 1, true), plain = shown(steady, 1, true);
        check(raw.shortest < 25 && raw.longest > 55, "the raw position of an uneven device moves pictures by a whole step");
        check(even.shortest > kPicture - 2.5 && even.longest < kPicture + 2.5, "the smooth clock keeps every picture within 2.5 ms of its place");
        check(even.apart < 40 && !even.backwards, "it stays within a picture of the sound and never runs backwards");
        check(plain.apart < 0.01, "an even device is followed exactly");
        check(shown(steady, 1, true, 16).apart < 0.01, "also when the clock is asked for only every 16 ms");
        const auto fast = shown([](int now) { return now * 1.5; }, 1.5, true);
        check(fast.apart < 0.01 && fast.longest <= 28 + 1, "playback at 1.5x is followed exactly");
        const auto drift = shown([](int now) { return now * 1.0002; }, 1, true);
        check(drift.apart < 1, "a device clock 200 ppm off does not add up");

        // The device starts to move a while after the film: no lead over the sound comes of it.
        for (const int late : { 20, 40, 150 }) {
            SmoothClock starting;
            double lead = 0;
            for (int now = 0; now < 5000; ++now) { const double at = std::max(0, now - late); lead = std::max(lead, std::abs(starting.at(now, at, 1) - at)); }
            check(lead < 0.01, "a device that starts late does not leave the picture ahead");
        }
        // A device that stands still again and again: never far ahead, never back.
        for (const auto [still, period] : { std::pair{ 100, 300 }, std::pair{ 40, 500 }, std::pair{ 20, 200 } }) {
            SmoothClock halting;
            double sound = 0, before = 0, ahead = 0; bool back = false;
            for (int now = 0; now < 20000; ++now) {
                if (now % period >= still) ++sound;
                const double at = halting.at(now, sound, 1);
                back |= at < before; before = at; ahead = std::max(ahead, at - sound);
            }
            check(!back && ahead <= SmoothClock::kAheadMs, "standstills do not add up and do not turn the clock back");
        }
        // The position is unknown for a while, at any pace: that time is not played.
        for (const auto [rate, hole] : { std::pair{ 1.5, 100 }, std::pair{ 0.5, 150 }, std::pair{ 0.25, 240 }, std::pair{ 1.0, 40 } }) {
            SmoothClock holed;
            double sound = 0, apart = 0;
            for (int now = 0; now < 5000; ++now) {
                if (now >= 1000 && now < 1000 + hole) { holed.stood(now); continue; }
                sound += rate; apart = std::max(apart, std::abs(holed.at(now, sound, rate) - sound));
            }
            check(apart < 0.01, "a hole in the sound is not counted as played");
        }
        SmoothClock slow;
        slow.at(0, 1000, 0.25); slow.at(1, 1000.25, 0.25);
        check(slow.at(2, 1030, 0.25) == 1030, "at a quarter of the pace 30 ms of film are a jump");

        SmoothClock clock;
        for (int now = 0; now <= 1000; ++now) clock.at(now, now, 1);
        double held = 0;
        for (int now = 1001; now <= 1300; ++now) held = clock.at(now, 1000, 1);
        check(held >= 1000 && held <= 1000 + SmoothClock::kAheadMs, "the picture stands still with the sound");
        for (int now = 1301; now <= 1350; ++now) check(clock.at(now, now - 300, 1) >= held, "it does not go back when the sound goes on");
        check(std::abs(clock.at(1351, 1051, 1) - 1051) < 0.01, "it is with the sound again at once");
        for (int now = 1352; now <= 9000; ++now) clock.at(now, now - 300, 1);
        check(clock.at(9001, 20000, 1) == 20000, "a jump in the film is followed at once");
        check(clock.at(9002, 3500, 1) == 3500, "also backwards");
        clock.reset();
        check(clock.at(9003, 3510, 1) == 3510, "a reset takes the position of the device");
        check(clock.at(9503, 3990, 1) == 3990, "so does a pause of half a second without a question");
    }

    std::cout << "failures=" << failures << '\n';
    return failures ? 1 : 0;
}
