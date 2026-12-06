#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstddef>

namespace veyra::engine {
// Capture and content clocks can differ just enough for a repeated picture
// to occupy a third sample. Keep its measured lead on the content clock in
// the FG phase through the next beat. Based on the 2.2.1 capture timing
// contribution from @George (UGREEN CM630 + PS5 Pro, 2026-11-27).
//
// The reserve is latency: the phase it widens holds every later frame back by
// it. A game that drops one frame (a 3-slot gap on a 2-slot beat) records a
// whole slot. C1 (2.2.3 performance plan) bounds it by the latency profile
// (LatencyProfile values):
//  - Balanced (default): half a slot over a 5 s wall-clock window. One late
//    beat no longer adds 16.7 ms for the next 30 s of a 30 fps game that
//    drops a frame now and then; such a drop shows as on a console's own TV.
//  - Ultra-low: a quarter slot over 3 s.
//  - Smooth: the 2.2.2 reserve, one slot plus 10% over 30 s, paused while the
//    picture is still or below 24 fps so a map does not age it away.
class LiveContentLagReserve {
    static constexpr int64_t kSecond100ns = 10000000;
    static constexpr std::size_t kBuckets = 30;
    std::array<int64_t, kBuckets> peaks_{};
    int64_t lastTime_ = 0, elapsed_ = 0, peak_ = 0;
    std::size_t head_ = 0, active_ = kBuckets;
    bool held_ = false;

    void advance(int64_t now, std::size_t active) {
        if (active != active_) {
            peaks_.fill(0);
            peak_ = 0;
            head_ = 0;
            elapsed_ = 0;
            active_ = active;
        }
        const auto delta = !held_ && lastTime_ > 0 ? std::max<int64_t>(0, now - lastTime_) : 0;
        lastTime_ = now;
        held_ = false;
        const auto buckets = (elapsed_ + delta) / kSecond100ns;
        elapsed_ = (elapsed_ + delta) % kSecond100ns;
        if (buckets >= int64_t(active_)) {
            peaks_.fill(0);
            peak_ = 0;
        } else if (buckets > 0) {
            for (int64_t i = 0; i < buckets; ++i) {
                head_ = (head_ + 1) % active_;
                peaks_[head_] = 0;
            }
            peak_ = *std::max_element(peaks_.begin(), peaks_.begin() + active_);
        }
    }

public:
    static constexpr unsigned kBalanced = 0, kUltraLow = 1, kSmooth = 2;
    static constexpr std::size_t windowSeconds(unsigned profile) {
        return profile == kSmooth ? kBuckets : profile == kUltraLow ? 3 : 5;
    }
    static constexpr int64_t cap(int64_t transport, unsigned profile) {
        return profile == kSmooth ? transport + transport / 10 : profile == kUltraLow ? transport / 4 : transport / 2;
    }
    void reset() { *this = {}; }
    // A still or sub-24 fps picture: Smooth pauses the window, the others keep
    // aging it by wall time.
    void hold(int64_t now, unsigned profile = kBalanced) {
        if (profile != kSmooth) {
            advance(now, windowSeconds(profile));
            return;
        }
        if (active_ != windowSeconds(profile)) advance(now, windowSeconds(profile));
        lastTime_ = now;
        held_ = true;
    }
    void observe(int64_t now, int64_t lag, int64_t transport, unsigned profile = kBalanced) {
        advance(now, windowSeconds(profile));
        // Sub-slot jitter already fits the regular phase.
        const int64_t limit = cap(transport, profile);
        if (transport > 0 && lag > transport / 4) {
            const auto sample = std::min(lag, limit);
            peaks_[head_] = std::max(peaks_[head_], sample);
            peak_ = std::max(peak_, sample);
        }
        if (peak_ > limit) peak_ = limit;
    }
    int64_t peak() const { return peak_; }
};
}
