// SPDX-License-Identifier: GPL-3.0-only
// When area frame generation (AreaFg.h) puts out its pictures: a whole number of them for every
// picture of the source, or the grid of a target rate.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

namespace veyra::pipeline {

struct AreaFgRate {
    double sourceFps = 0, targetFps = 0;        // target 0: `multiplier` pictures per source picture
    uint32_t multiplier = 1;
    uint32_t most = 10;                         // pictures per source picture there is room for
    bool even = true;                           // false: the source pictures come at uneven times, a target goes by time alone

    struct Ratio { uint32_t num = 0, den = 0; };

    // The source rate of a file: the one it states, unless that is only the finest step of uneven
    // times (a screen recording of 27 pictures a second may state 240).
    static double ofFile(double stated, double average) { return stated > 50.5 && average >= 5 && average <= 50.5 ? average : stated; }
    // Whether its pictures come at that rate: not where it holds clearly fewer (stills kept once, repeats left to the player).
    static bool evenFile(double stated, double average) { return average <= 0 || std::abs(average / stated - 1) < 0.03; }

    // Output pictures (num) for every den source pictures. A target within 0.15 % of such a ratio
    // means it: 120 from 23.976 is 5, 60 is 5/2. den 0: the target is no simple ratio.
    Ratio ratio() const
    {
        if (targetFps <= 0 || sourceFps <= 0) return { std::min(multiplier, most), 1 };
        if (!even && targetFps < sourceFps * most) return {};
        const double wanted = std::min(targetFps / sourceFps, double(most));
        for (uint32_t den = 1; den <= 5; ++den) {
            const double num = std::round(wanted * den);
            if (std::abs(num - wanted * den) < wanted * den * 0.0015) return { uint32_t(num), den };
        }
        return {};
    }
    double outputFps() const
    {
        const Ratio r = ratio();
        return r.den ? sourceFps * r.num / r.den : targetFps;
    }
    // The most pictures from one picture of the source up to the next one.
    uint32_t outputs() const
    {
        const Ratio r = ratio();
        const uint32_t n = r.den == 1 ? r.num : uint32_t(outputFps() / sourceFps) + 2u;
        return std::clamp(n, 2u, std::max(2u, most));
    }
};

class AreaFgTimes {
public:
    // A first picture, shown at pts (100 ns).
    void reset(int64_t pts) { origin_ = double(pts); grid_ = 0; onNext_ = false; }

    // Places (0 <= t < 1) of the outputs from the picture at `a` up to the one at `b`. May be empty.
    std::vector<double> between(const AreaFgRate& rate, int64_t a, int64_t b)
    {
        const auto r = rate.ratio();
        if (r.den == 1) return evenly(r.num);
        // The places of a simple ratio repeat. Times rounded to milliseconds must not move them.
        const double within = r.den ? std::min(0.03, 0.4 / r.num) : 0.01;
        const double step = 1e7 / rate.outputFps(), length = double(std::max<int64_t>(1, b - a));
        // A picture that is held gets as many as there is room for, evenly; the grid starts again after it.
        if (length > (rate.outputs() + 1) * step) { reset(b); return evenly(rate.outputs()); }
        std::vector<double> times;
        for (;; ++grid_, onNext_ = false) {
            double t = onNext_ ? 0 : (origin_ + double(grid_) * step - double(a)) / length;
            const double place = r.den ? std::round(t * r.num) / r.num : std::round(t);
            if (std::abs(place - t) <= within) { if (r.den) origin_ += (place - t) * length; t = place; }
            if (t < 0) continue;                                 // after a gap
            if (t >= 1) { onNext_ = t == 1; break; }             // the next picture itself takes it
            times.push_back(t);
        }
        // There is room for outputs() pictures after `a` up to `b`. A long picture gets as many, evenly.
        const uint32_t most = rate.outputs();
        const size_t after = times.size() - (!times.empty() && times.front() == 0) + onNext_;
        return after <= most ? times : evenly(most);
    }

private:
    static std::vector<double> evenly(uint32_t n)
    {
        std::vector<double> times;
        for (uint32_t i = 0; i < n; ++i) times.push_back(double(i) / n);
        return times;
    }
    double origin_ = 0;                                          // the grid runs from here
    int64_t grid_ = 0;                                           // its next output
    bool onNext_ = false;                                        // which falls on the picture that comes
};

// The outputs after one picture up to the next one, which `next` begins with: the places of `times`
// to generate, no more than there are textures for, and the one that stands for the next picture, if
// no output falls on that picture itself.
struct AreaFgBatch { std::vector<size_t> generated; std::optional<size_t> last; };
inline AreaFgBatch areaFgBatch(const std::vector<double>& times, const std::vector<double>& next, size_t textures)
{
    AreaFgBatch batch;
    for (size_t i = 0; i < times.size(); ++i) if (times[i] > 0) batch.generated.push_back(i);
    if (!next.empty() && next.front() > 0 && !batch.generated.empty()) { batch.last = batch.generated.back(); batch.generated.pop_back(); }
    // Pictures of changing length: the row before may have counted on its last output for the next picture.
    if (batch.generated.size() > textures) batch.generated.resize(textures);
    return batch;
}

// When the card cannot keep up, every second (then every fourth) output is left out: even steps at half
// the rate look better than holes in the full one.
class AreaFgLoad {
public:
    // Called for every picture of the source that goes into work. `ahead`: how long before its time,
    // `full`: as long as it can get, both in pictures of the source: more of it covers longer heavy
    // stretches, the end of it is as near. Returns which outputs to make:
    // 1 all, 2 every second one, at most `limit`.
    uint32_t next(double ahead, double full, double seconds, uint32_t limit)
    {
        limit = std::max(1u, limit);
        const bool calm = ahead >= 0.75 * full;
        const double few = std::min(full, 4.0);
        if (seconds < last_) *this = {};
        if (seconds - last_ > 0.5) restarted_ = true;            // paused
        last_ = seconds;
        if (restarted_) { restarted_ = false; calmSince_ = seconds; fill(ahead, seconds); }
        if (!calm) calmSince_ = seconds;
        // After a jump or a change there is nothing ahead yet; that says nothing before it had time to fill,
        // and as long as it does or holds what it has. A card with little to spare takes some seconds.
        if (seconds - markedAt_ >= 0.4) { grows_ = ahead > mark_ + (ahead > 0.25 * few ? -0.05 : 0.05) * few; mark_ = ahead; markedAt_ = seconds; }
        const double filled = seconds - since_;
        if (calm || filled > 5 || (filled > 0.8 && !grows_)) filling_ = false;
        // Two more pictures are under way already: a steep fall is answered before it is at the bottom.
        const double fall = filling_ ? 0.0 : std::max(0.0, std::min(before_, full) - ahead);
        before_ = ahead;
        if (!filling_ && (ahead < 0.4 * few || ahead - 2 * fall < 0.2 * few) && every_ * 2 <= limit) {
            // A try that failed soon is not repeated soon.
            wait_ = raised_ && seconds - changed_ < 10 ? std::min(wait_ * 2, 32.0) : 4.0;
            every_ *= 2; changed_ = calmSince_ = seconds; raised_ = false; fill(ahead, seconds);
        } else if (every_ > 1 && calm && seconds - std::max(calmSince_, changed_) >= wait_) {
            every_ /= 2; changed_ = seconds; raised_ = true;
        }
        while (every_ > limit) every_ /= 2;
        return every_;
    }
    // Nothing is ahead any more (a jump).
    void restart() { restarted_ = true; }
    uint32_t every() const { return every_; }

private:
    void fill(double ahead, double seconds) { filling_ = grows_ = true; mark_ = ahead; since_ = markedAt_ = seconds; }

    uint32_t every_ = 1;
    double changed_ = 0, since_ = 0, calmSince_ = 0, last_ = 0, wait_ = 4;         // seconds
    double before_ = 0, mark_ = 0, markedAt_ = 0;                        // the last `ahead`, and one from up to 0.4 s before
    bool restarted_ = true, filling_ = true, grows_ = true;
    bool raised_ = false;                                               // the last change was back to more outputs
};

} // namespace veyra::pipeline
