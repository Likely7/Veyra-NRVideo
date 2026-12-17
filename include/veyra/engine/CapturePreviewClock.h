#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdlib>

namespace veyra::engine {
// Preview-only correction for a raw capture clock whose timestamps drift
// significantly from a stable callback cadence. Times are in 100 ns units.
class CapturePreviewClock {
    struct Sample {
        uint64_t sequence = 0;
        int64_t pts = 0;
        int64_t arrival = 0;
    };
    Sample previous_, window_;
    // Last PTS handed to the pipeline (raw or corrected). Entering or leaving
    // correction only breaks history when this emitted timeline breaks.
    uint64_t emittedSequence_ = 0;
    int64_t emittedPts_ = 0;
    int64_t correctedPts_ = 0;
    int64_t anchorPts_ = 0;
    int64_t anchorArrival_ = 0;
    bool correcting_ = false;

public:
    struct Result {
        int64_t pts;
        bool corrected;
        // Hard break: NR/FG history must reset.
        bool discontinuity;
        // Correction started or ended while the emitted timeline stayed
        // monotonic and within two periods: cadence samplers re-lock, but
        // the pictures are still consecutive so history is kept.
        bool retimed = false;
    };

    bool correcting() const { return correcting_; }

    Result observe(uint64_t sequence, int64_t pts, int64_t arrival, int64_t period, bool boundary) {
        const Sample sample{sequence, pts, arrival};
        if (!previous_.sequence || boundary) return restart(sample, correcting_, period, true);
        if (sequence <= previous_.sequence || period <= 0 || arrival <= previous_.arrival || pts <= previous_.pts)
            return restart(sample, correcting_, period, false);

        const auto count = sequence - previous_.sequence;
        const int64_t arrivalSpan = arrival - previous_.arrival;
        const int64_t expected = static_cast<int64_t>(count) * period;
        const int64_t slack = period / 3 + expected / 40;
        if (std::llabs(arrivalSpan - expected) > slack) {
            // Sequence gaps can come from a late reader. Only excess wall time
            // establishes a source stall when the driver's PTS hides it.
            if (arrivalSpan - expected > 1000000) return restart(sample, true, period, true);
            // Per-frame delivery jitter merely ends a correction.
            return restart(sample, correcting_, period, false);
        }

        bool changed = false;
        const auto windowCount = sequence - window_.sequence;
        if (windowCount >= 16) {
            const int64_t hostSpan = arrival - window_.arrival;
            const int64_t ptsSpan = pts - window_.pts;
            const int64_t expectedSpan = static_cast<int64_t>(windowCount) * period;
            const bool stable = std::llabs(hostSpan - expectedSpan) <= expectedSpan / 40;
            const int64_t error = std::llabs(ptsSpan - hostSpan);
            if (correcting_ && (!stable || error <= hostSpan / 20))
                return restart(sample, true, period, false);
            if (!correcting_ && stable && error >= hostSpan / 8) {
                correcting_ = changed = true;
                anchorPts_ = correctedPts_ = previous_.pts + expected;
                anchorArrival_ = arrival;
            }
            window_ = sample;
        }

        previous_ = sample;
        if (!correcting_) return emit(sequence, {pts, false, false});
        if (!changed) {
            correctedPts_ += expected;
            // Follow slow drift against the callback clock while rejecting the
            // per-frame delivery jitter. The result advances monotonically.
            const auto phaseError = anchorPts_ + arrival - anchorArrival_ - correctedPts_;
            correctedPts_ += std::clamp(phaseError / 16, -period / 64, period / 64);
            return emit(sequence, {correctedPts_, true, false});
        }
        // The corrected timeline starts at previous_.pts + expected, so it
        // continues the emitted one unless that itself broke.
        return emit(sequence, transition({correctedPts_, true, false}, sequence, period));
    }

private:
    // True when pts continues the emitted timeline: strictly later by at
    // least half a period and at most two periods beyond schedule, the same
    // bound under which a preview skip keeps history.
    bool continues(uint64_t sequence, int64_t pts, int64_t period) const {
        if (!emittedSequence_ || sequence <= emittedSequence_ || period <= 0) return false;
        const int64_t step = pts - emittedPts_;
        const int64_t scheduled = static_cast<int64_t>(sequence - emittedSequence_) * period;
        return step >= period / 2 && step <= scheduled + 2 * period;
    }

    Result transition(Result r, uint64_t sequence, int64_t period) const {
        if (continues(sequence, r.pts, period)) r.retimed = true;
        else r.discontinuity = true;
        return r;
    }

    Result emit(uint64_t sequence, Result r) {
        emittedSequence_ = sequence;
        emittedPts_ = r.pts;
        return r;
    }

    // hard: the caller's boundary, first sample or a real wall-clock stall
    // (unchanged behaviour). Otherwise leaving correction is a hard break only
    // if the raw timeline does not continue the emitted one.
    Result restart(Sample sample, bool wasCorrecting, int64_t period, bool hard) {
        previous_ = window_ = sample;
        correcting_ = false;
        Result r{sample.pts, false, false};
        if (hard) r.discontinuity = wasCorrecting;
        else if (wasCorrecting) r = transition(r, sample.sequence, period);
        return emit(sample.sequence, r);
    }
};
}
