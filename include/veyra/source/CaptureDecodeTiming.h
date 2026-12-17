#pragma once
#include "veyra/source/MjpegDecoderMode.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>

namespace veyra::source {
struct CaptureDecodeTiming {
    double meanMs = 0, p95Ms = 0;
    std::size_t samples = 0;
    MjpegDecoderMode backend = MjpegDecoderMode::Stock;
};

// One window for all workers on a capture connection. The capture mailbox
// mutex serializes publication and sampling. Never read a decoder from the UI.
class CaptureDecodeWindow {
    using Clock = std::chrono::steady_clock;
    struct Sample {
        Clock::time_point at;
        double ms;
    };
    static constexpr std::size_t capacity = 256;
    std::array<Sample, capacity> frames_{};
    std::size_t next_ = 0, count_ = 0;
    CaptureDecodeTiming cached_{};
    Clock::time_point refresh_{};
    MjpegDecoderMode latest_ = MjpegDecoderMode::Stock;

public:
    void add(Clock::duration elapsed, MjpegDecoderMode backend, Clock::time_point now) {
        if (backend != latest_) refresh_ = now;
        latest_ = backend;
        frames_[next_] = {now, std::chrono::duration<double, std::milli>(elapsed).count()};
        next_ = (next_ + 1) % capacity;
        if (count_ < capacity) ++count_;
    }

    CaptureDecodeTiming read(Clock::time_point now) {
        if (!count_) return {};
        if (now < refresh_ && cached_.samples) return cached_;
        refresh_ = now + std::chrono::milliseconds(100);
        std::array<double, capacity> values;
        std::size_t n = 0;
        double sum = 0;
        for (; n < count_; ++n) {
            const auto& sample = frames_[(next_ + capacity - 1 - n) % capacity];
            if (now - sample.at >= std::chrono::seconds(1)) break;
            sum += sample.ms;
            values[n] = sample.ms;
        }
        count_ = n;
        cached_ = {};
        if (n) {
            const auto rank = (95 * n - 1) / 100;
            std::nth_element(values.begin(), values.begin() + rank, values.begin() + n);
            cached_ = {sum / n, values[rank], n, latest_};
        }
        return cached_;
    }
};
}
