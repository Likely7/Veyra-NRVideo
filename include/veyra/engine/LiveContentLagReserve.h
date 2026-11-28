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
class LiveContentLagReserve {
    static constexpr int64_t kSecond100ns = 10000000;
    static constexpr std::size_t kBuckets = 30;
    std::array<int64_t, kBuckets> peaks_{};
    int64_t lastTime_ = 0, elapsed_ = 0, peak_ = 0;
    std::size_t head_ = 0;
    bool held_ = false;

public:
    void reset() { *this = {}; }
    void hold(int64_t now) {
        lastTime_ = now;
        held_ = true;
    }
    void observe(int64_t now, int64_t lag, int64_t transport, bool ultraLow = false) {
        const std::size_t activeBuckets = ultraLow ? 8 : kBuckets;
        const auto delta = !held_ && lastTime_ > 0 ? std::max<int64_t>(0, now - lastTime_) : 0;
        lastTime_ = now;
        held_ = false;
        const auto buckets = (elapsed_ + delta) / kSecond100ns;
        elapsed_ = (elapsed_ + delta) % kSecond100ns;
        if (buckets >= int64_t(activeBuckets)) {
            peaks_.fill(0);
            peak_ = 0;
        } else if (buckets > 0) {
            for (int64_t i = 0; i < buckets; ++i) {
                head_ = (head_ + 1) % activeBuckets;
                peaks_[head_] = 0;
            }
            peak_ = *std::max_element(peaks_.begin(), peaks_.begin() + activeBuckets);
        }
        // Sub-slot jitter already fits the regular phase. Ultra-low latency caps
        // the reserve at half a transport slot over an 8 s window so a single
        // beat cannot pin +18 ms for 30 s.
        const int64_t cap = ultraLow ? (transport / 2) : (transport + transport / 10);
        if (transport > 0 && lag > transport / 4) {
            const auto sample = std::min(lag, cap);
            peaks_[head_] = std::max(peaks_[head_], sample);
            peak_ = std::max(peak_, sample);
        }
        if (ultraLow && peak_ > cap) peak_ = cap;
    }
    int64_t peak() const { return peak_; }
};
}
