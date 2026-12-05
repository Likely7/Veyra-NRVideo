#pragma once
// Display rules for the settings performance panel. The engine counters are
// read as they already are; this does not sample, reset, or allocate per frame.
#include <cstdint>
#include <cmath>
#include <optional>

namespace veyra::ui::live_diagnostics {

// Cumulative counters shown since the panel's reset action. The engine
// counters are left alone. If a counter restarts below its baseline, that
// baseline expires and the new count is shown in full.
constexpr uint64_t sinceReset(uint64_t current, uint64_t baseline) {
    return current >= baseline ? current - baseline : current;
}

struct CounterBaseline {
    uint64_t dropped = 0;
    uint64_t skipped = 0;
    void reset(uint64_t droppedNow, uint64_t skippedNow) {
        dropped = droppedNow;
        skipped = skippedNow;
    }
    void observe(uint64_t droppedNow, uint64_t skippedNow) {
        if (droppedNow < dropped) dropped = 0;
        if (skippedNow < skipped) skipped = 0;
    }
    uint64_t droppedSince(uint64_t droppedNow) const { return sinceReset(droppedNow, dropped); }
    uint64_t skippedSince(uint64_t skippedNow) const { return sinceReset(skippedNow, skipped); }
};

struct TimingReading {
    bool known = false;
    bool p95Known = false;
    double mean = 0;
    double p95 = 0;
};

// A live window with samples is measured, including a real 0 ms. An inactive
// window, an empty window, or a missing/non-finite value stays unknown so the
// UI can show an explicit gap instead of 0.
inline TimingReading timing(bool live, uint64_t samples, std::optional<double> mean, std::optional<double> p95) {
    TimingReading reading;
    if (!live || samples == 0 || !mean || !std::isfinite(*mean) || *mean < 0.0) return reading;
    reading.known = true;
    reading.mean = *mean;
    if (p95 && std::isfinite(*p95) && *p95 >= 0.0) {
        reading.p95Known = true;
        reading.p95 = *p95;
    }
    return reading;
}

}
