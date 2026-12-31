#pragma once
#include <algorithm>
#include <cmath>
#include <limits>

namespace veyra::engine {
// Playback position for timing pictures against the sound.
//
// The position a sound device reports does not advance evenly on every device: a virtual mixer was
// measured to move it in steps of up to 38 ms, against 42 ms between two pictures of a film. A picture
// timed by the raw value comes early or late by such a step. This clock advances with real time and
// approaches the device's position by at most 1 % of the pace, so sound and picture stay together
// and no single picture takes the whole step. While the sound stands still, so does the clock.
//
// All limits are in real time; `rate` is film time per real time.
class SmoothClock {
public:
    static constexpr double kSettleMs = 500.0;     // how long the distance to the device is averaged
    static constexpr double kPull = 5e-4;          // share of the pace per ms of distance
    static constexpr double kMostPull = 0.01;      // a change of pace nobody sees
    static constexpr double kStepMs = 80.0;        // farther apart than this is a jump in the film, not an uneven device
    static constexpr double kAheadMs = 40.0;       // the clock waits rather than run farther ahead of the sound
    static constexpr double kUnaskedMs = 250.0;    // not asked for this long: start again from the device
    static constexpr double kStandingMs = 60.0;    // the device has not moved for this long: the sound stands still

    // The film goes on from somewhere else: take the next position as it is.
    void reset() { position_ = std::numeric_limits<double>::quiet_NaN(); }

    // The clock was kept at its last position, because there is no sound for the moment. That time is not played.
    void stood(double nowMs) { running_ = false; asked_ = nowMs; }

    double at(double nowMs, double deviceMs, double rate) {
        const double passed = nowMs - asked_, before = position_;
        asked_ = nowMs;
        if (!std::isfinite(position_) || passed < 0 || passed > kUnaskedMs || std::abs(deviceMs - position_) > kStepMs * rate) {
            position_ = device_ = deviceMs;
            running_ = false;
            return position_;
        }
        const bool moved = deviceMs != device_;
        if (moved) { device_ = deviceMs; moved_ = nowMs; }
        // A device starts to move some time after it was started; the clock starts with it. After a
        // standstill the clock is a little ahead: it waits until the sound has caught up.
        if (!running_) {
            if (!moved || deviceMs < position_) return position_;
            running_ = true;
            distance_ = 0;
            return position_ = deviceMs;
        }
        if (nowMs - moved_ > kStandingMs) { running_ = false; return position_; }
        position_ += passed * rate;
        distance_ += ((deviceMs - position_) / rate - distance_) * (1 - std::exp(-passed / kSettleMs));
        position_ += passed * rate * std::clamp(distance_ * kPull, -kMostPull, kMostPull);
        return position_ = std::max(before, std::min(position_, deviceMs + kAheadMs * rate));
    }

private:
    double position_ = std::numeric_limits<double>::quiet_NaN();
    double device_ = 0, asked_ = 0, moved_ = 0, distance_ = 0;
    bool running_ = false;
};
} // namespace veyra::engine
