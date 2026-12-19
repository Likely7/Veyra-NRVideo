#pragma once

#include <array>
#include <atomic>
#include <cstdint>

namespace veyra::media {

// One writer per selected stream. Demux and audio can run ahead of presentation
// and B pictures can arrive out of order. Keep buckets in media time, publishing
// each second and its byte count together for a lock-free snapshot.
class PacketBitrate {
public:
    void reset(int64_t startUs = 0, int64_t seekUs = 0) {
        originUs_ = startUs > 0 ? startUs : 0;
        firstSecond_ = seekUs / 1000000 + (seekUs % 1000000 > 0);
        for (auto& bucket : buckets_) bucket.store(0, std::memory_order_relaxed);
    }

    void add(int64_t ptsUs, int bytes) {
        if (ptsUs < originUs_ || bytes <= 0) return;
        const auto second = (ptsUs - originUs_) / 1000000;
        if (second < firstSecond_ || second > UINT32_MAX) return;
        auto& bucket = buckets_[second % buckets_.size()];
        const auto old = bucket.load(std::memory_order_relaxed);
        const uint64_t count = (old >> 32) == second ? uint32_t(old) : 0;
        const auto total = count + bytes;
        bucket.store((uint64_t(second) << 32) | (total > UINT32_MAX ? UINT32_MAX : total),
                     std::memory_order_relaxed);
    }

    uint64_t bits(int64_t second) const {
        if (second < 0) return 0;
        const auto bucket = buckets_[second % buckets_.size()].load(std::memory_order_relaxed);
        return (bucket >> 32) == second ? uint64_t(uint32_t(bucket)) * 8 : 0;
    }

private:
    int64_t originUs_ = 0, firstSecond_ = 0;
    std::array<std::atomic<uint64_t>, 16> buckets_{};
};

} // namespace veyra::media
