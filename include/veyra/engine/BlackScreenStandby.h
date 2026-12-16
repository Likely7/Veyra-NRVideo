#pragma once
// Automatic standby / resume on prolonged black screen for live sources
// (capture cards, console Remote Play, Moonlight, screen capture).
// Pure C++20 logic (no D3D12, FFmpeg, or Qt dependency) so it can be unit-tested
// directly and shared by both the CPU sampler and the GPU hardware-surface probe.

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <optional>

namespace veyra::engine {

struct BlackScreenStandbyConfig {
    bool enabled = false;        // Default OFF; opt-in via Settings.
    uint32_t delaySeconds = 10;  // Allowed UI presets: 5, 10, 15, 30, 60.
    bool muteAudio = true;       // Default ON when auto-paused.

    BlackScreenStandbyConfig sanitized() const {
        BlackScreenStandbyConfig c = *this;
        c.delaySeconds = std::clamp(c.delaySeconds, 3u, 300u);
        return c;
    }

    bool operator==(const BlackScreenStandbyConfig&) const = default;
};

struct BlackScreenSample {
    bool known = false;
    bool isBlack = false;
    uint32_t maxAbove = 0;
    double meanAbove = 0.0;
    uint32_t nonBlackPoints = 0;
    uint32_t totalPoints = 0;
};

// Shared classification thresholds for both CPU and GPU black-screen probes.
// Values are expressed on an 8-bit 0..255 scale above the format's nominal black
// level (16 for limited-range YUV, 0 for full-range YUV / RGB).
inline constexpr uint32_t kBlackPointThreshold = 10u;
inline constexpr uint32_t kBlackMaxAboveCeiling = 18u;
inline constexpr uint32_t kBlackMaxNonBlackPoints = 1u;
inline constexpr double kBlackMaxMeanAbove = 2.5;
inline constexpr uint32_t kBlackChromaDeviationThreshold = 16u;

inline BlackScreenSample evaluateBlackScreenStats(uint32_t totalPoints,
                                                  uint32_t nonBlackPoints,
                                                  uint32_t maxAbove,
                                                  uint64_t sumAbove) {
    BlackScreenSample s;
    if (totalPoints == 0) return s;
    s.known = true;
    s.totalPoints = totalPoints;
    s.nonBlackPoints = nonBlackPoints;
    s.maxAbove = maxAbove;
    s.meanAbove = double(sumAbove) / double(totalPoints);
    s.isBlack = (maxAbove <= kBlackMaxAboveCeiling) &&
                (nonBlackPoints <= kBlackMaxNonBlackPoints) &&
                (s.meanAbove <= kBlackMaxMeanAbove);
    return s;
}

inline BlackScreenSample sampleBlackLuma8(const uint8_t* data, ptrdiff_t stride,
                                          uint32_t width, uint32_t height,
                                          bool fullRange) {
    if (!data || width == 0 || height == 0) return {};
    const uint32_t nx = std::min(32u, width);
    const uint32_t ny = std::min(24u, height);
    const uint32_t black = fullRange ? 0u : 16u;
    uint32_t total = 0, nonBlack = 0, maxAbove = 0;
    uint64_t sumAbove = 0;
    for (uint32_t gy = 0; gy < ny; ++gy) {
        const uint32_t y = ny == 1 ? 0u : (gy * height + height / (2u * ny)) / ny;
        const uint8_t* row = data + ptrdiff_t(std::min(y, height - 1u)) * stride;
        for (uint32_t gx = 0; gx < nx; ++gx) {
            const uint32_t x = nx == 1 ? 0u : (gx * width + width / (2u * nx)) / nx;
            const uint32_t v = row[std::min(x, width - 1u)];
            const uint32_t above = v > black ? (v - black) : 0u;
            if (above > kBlackPointThreshold) ++nonBlack;
            maxAbove = std::max(maxAbove, above);
            sumAbove += above;
            ++total;
        }
    }
    return evaluateBlackScreenStats(total, nonBlack, maxAbove, sumAbove);
}

// 16-bit little-endian luma stored in the high bits (P010 / P016 / P210LE).
// High byte (byte 1) is the 8-bit MSB equivalent (limited black 64<<6 -> 16).
inline BlackScreenSample sampleBlackLuma16Msb(const uint8_t* data, ptrdiff_t stride,
                                              uint32_t width, uint32_t height,
                                              bool fullRange) {
    if (!data || width == 0 || height == 0) return {};
    const uint32_t nx = std::min(32u, width);
    const uint32_t ny = std::min(24u, height);
    const uint32_t black = fullRange ? 0u : 16u;
    uint32_t total = 0, nonBlack = 0, maxAbove = 0;
    uint64_t sumAbove = 0;
    for (uint32_t gy = 0; gy < ny; ++gy) {
        const uint32_t y = ny == 1 ? 0u : (gy * height + height / (2u * ny)) / ny;
        const uint8_t* row = data + ptrdiff_t(std::min(y, height - 1u)) * stride;
        for (uint32_t gx = 0; gx < nx; ++gx) {
            const uint32_t x = nx == 1 ? 0u : (gx * width + width / (2u * nx)) / nx;
            const uint32_t v = row[size_t(std::min(x, width - 1u)) * 2u + 1u];
            const uint32_t above = v > black ? (v - black) : 0u;
            if (above > kBlackPointThreshold) ++nonBlack;
            maxAbove = std::max(maxAbove, above);
            sumAbove += above;
            ++total;
        }
    }
    return evaluateBlackScreenStats(total, nonBlack, maxAbove, sumAbove);
}

// 10-bit little-endian luma stored in the low bits (YUV420P10LE).
inline BlackScreenSample sampleBlackLuma10Lsb(const uint8_t* data, ptrdiff_t stride,
                                              uint32_t width, uint32_t height,
                                              bool fullRange) {
    if (!data || width == 0 || height == 0) return {};
    const uint32_t nx = std::min(32u, width);
    const uint32_t ny = std::min(24u, height);
    const uint32_t black = fullRange ? 0u : 16u;
    uint32_t total = 0, nonBlack = 0, maxAbove = 0;
    uint64_t sumAbove = 0;
    for (uint32_t gy = 0; gy < ny; ++gy) {
        const uint32_t y = ny == 1 ? 0u : (gy * height + height / (2u * ny)) / ny;
        const uint8_t* row = data + ptrdiff_t(std::min(y, height - 1u)) * stride;
        for (uint32_t gx = 0; gx < nx; ++gx) {
            const uint32_t x = nx == 1 ? 0u : (gx * width + width / (2u * nx)) / nx;
            const uint8_t* p = row + size_t(std::min(x, width - 1u)) * 2u;
            const uint32_t word = uint32_t(p[0]) | (uint32_t(p[1]) << 8);
            const uint32_t v = std::min(255u, (word & 1023u) >> 2);
            const uint32_t above = v > black ? (v - black) : 0u;
            if (above > kBlackPointThreshold) ++nonBlack;
            maxAbove = std::max(maxAbove, above);
            sumAbove += above;
            ++total;
        }
    }
    return evaluateBlackScreenStats(total, nonBlack, maxAbove, sumAbove);
}

// 3-byte (BGR24/RGB24) or 4-byte (BGRA/BGR0/RGBA/RGB0) 8-bit RGB.
// Uses max(c0, c1, c2) so dark saturated colors are never misread as black.
inline BlackScreenSample sampleBlackRgb8(const uint8_t* data, ptrdiff_t stride,
                                         uint32_t width, uint32_t height,
                                         uint32_t pixelBytes) {
    if (!data || width == 0 || height == 0 || (pixelBytes != 3u && pixelBytes != 4u)) return {};
    const uint32_t nx = std::min(32u, width);
    const uint32_t ny = std::min(24u, height);
    uint32_t total = 0, nonBlack = 0, maxAbove = 0;
    uint64_t sumAbove = 0;
    for (uint32_t gy = 0; gy < ny; ++gy) {
        const uint32_t y = ny == 1 ? 0u : (gy * height + height / (2u * ny)) / ny;
        const uint8_t* row = data + ptrdiff_t(std::min(y, height - 1u)) * stride;
        for (uint32_t gx = 0; gx < nx; ++gx) {
            const uint32_t x = nx == 1 ? 0u : (gx * width + width / (2u * nx)) / nx;
            const uint8_t* p = row + size_t(std::min(x, width - 1u)) * pixelBytes;
            const uint32_t above = std::max({uint32_t(p[0]), uint32_t(p[1]), uint32_t(p[2])});
            if (above > kBlackPointThreshold) ++nonBlack;
            maxAbove = std::max(maxAbove, above);
            sumAbove += above;
            ++total;
        }
    }
    return evaluateBlackScreenStats(total, nonBlack, maxAbove, sumAbove);
}

// Packed 4:2:2 8-bit formats:
//   mode 0 = YUY2 (Y0 U Y1 V)
//   mode 1 = UYVY (U Y0 V Y1)
//   mode 2 = YVYU (Y0 V Y1 U)
// Also checks chroma deviation from 128 so dark colored screens (e.g. blue no-signal)
// are not mistaken for black.
inline BlackScreenSample sampleBlackPacked422(const uint8_t* data, ptrdiff_t stride,
                                              uint32_t width, uint32_t height,
                                              uint32_t mode, bool fullRange) {
    if (!data || width < 2u || height == 0 || mode > 2u) return {};
    const uint32_t nx = std::min(32u, width);
    const uint32_t ny = std::min(24u, height);
    const uint32_t black = fullRange ? 0u : 16u;
    uint32_t total = 0, nonBlack = 0, maxAbove = 0;
    uint64_t sumAbove = 0;
    for (uint32_t gy = 0; gy < ny; ++gy) {
        const uint32_t y = ny == 1 ? 0u : (gy * height + height / (2u * ny)) / ny;
        const uint8_t* row = data + ptrdiff_t(std::min(y, height - 1u)) * stride;
        for (uint32_t gx = 0; gx < nx; ++gx) {
            const uint32_t x = std::min(width - 1u, nx == 1 ? 0u : (gx * width + width / (2u * nx)) / nx);
            const uint8_t* pair = row + size_t(x & ~1u) * 2u;
            const bool odd = (x & 1u) != 0u;
            const uint32_t luma = (mode == 1u) ? pair[odd ? 3 : 1] : pair[odd ? 2 : 0];
            const uint32_t cA = (mode == 1u) ? pair[0] : pair[1];
            const uint32_t cB = (mode == 1u) ? pair[2] : pair[3];
            const uint32_t chromaDev = std::max(uint32_t(std::abs(int(cA) - 128)),
                                                uint32_t(std::abs(int(cB) - 128)));
            uint32_t above = luma > black ? (luma - black) : 0u;
            if (chromaDev > kBlackChromaDeviationThreshold)
                above = std::max(above, chromaDev);
            if (above > kBlackPointThreshold) ++nonBlack;
            maxAbove = std::max(maxAbove, above);
            sumAbove += above;
            ++total;
        }
    }
    return evaluateBlackScreenStats(total, nonBlack, maxAbove, sumAbove);
}

class BlackScreenStandbyState {
public:
    using Clock = std::chrono::steady_clock;
    enum class Transition { None, EnteredStandby, Resumed };

    static constexpr auto kActivePollInterval = std::chrono::milliseconds(250);
    static constexpr auto kStandbyPollInterval = std::chrono::milliseconds(200);

    bool standby() const { return standby_; }
    bool blackDetected() const { return blackSince_.has_value(); }

    double blackElapsedSeconds(Clock::time_point now) const {
        if (!blackSince_ || now <= *blackSince_) return 0.0;
        return std::chrono::duration<double>(now - *blackSince_).count();
    }

    bool sampleDue(Clock::time_point now) const {
        if (lastSample_ == Clock::time_point{}) return true;
        const auto interval = standby_ ? kStandbyPollInterval : kActivePollInterval;
        return now - lastSample_ >= interval;
    }

    void markSampled(Clock::time_point now) { lastSample_ = now; }

    void reset() {
        standby_ = false;
        blackSince_.reset();
        lastSample_ = {};
    }

    Transition exitStandby() {
        blackSince_.reset();
        lastSample_ = {};
        if (!standby_) return Transition::None;
        standby_ = false;
        return Transition::Resumed;
    }

    // Handles settings/eligibility changes and advances an already-started black
    // countdown even if the capture source stops delivering frames after going black.
    Transition tick(Clock::time_point now, const BlackScreenStandbyConfig& rawCfg, bool canActivate) {
        const auto cfg = rawCfg.sanitized();
        if (!cfg.enabled || !canActivate) {
            return exitStandby();
        }
        if (!standby_ && blackSince_ &&
            now >= *blackSince_ &&
            (now - *blackSince_) >= std::chrono::seconds(cfg.delaySeconds)) {
            standby_ = true;
            return Transition::EnteredStandby;
        }
        return Transition::None;
    }

    Transition observe(Clock::time_point now, const BlackScreenSample& sample,
                       const BlackScreenStandbyConfig& rawCfg, bool canActivate) {
        const auto cfg = rawCfg.sanitized();
        if (!cfg.enabled || !canActivate) {
            return exitStandby();
        }
        if (!sample.known) {
            return tick(now, cfg, canActivate);
        }
        if (sample.isBlack) {
            if (!blackSince_) blackSince_ = now;
            if (!standby_ &&
                now >= *blackSince_ &&
                (now - *blackSince_) >= std::chrono::seconds(cfg.delaySeconds)) {
                standby_ = true;
                return Transition::EnteredStandby;
            }
            return Transition::None;
        }
        // Non-black frame: immediately clear countdown and wake up if in standby.
        blackSince_.reset();
        if (standby_) {
            standby_ = false;
            lastSample_ = now;
            return Transition::Resumed;
        }
        return Transition::None;
    }

private:
    bool standby_ = false;
    std::optional<Clock::time_point> blackSince_;
    Clock::time_point lastSample_{};
};

} // namespace veyra::engine
