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
// and no single picture takes the whole step. When the sound stands still the clock stops too, at
// most 40 ms ahead of it; a short gap in the sound leaves the picture ahead by its length for a few
// seconds. A jump, or a sound that stood for longer, is followed at once.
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

    // The device gives no position for the moment: a gap in the sound, or its end. The clock goes on to the
    // last position the device gave and waits there, so a picture due with the end of the sound is still shown.
    double stood(double nowMs, double rate) {
        const double passed = std::max(0.0, nowMs - asked_);
        running_ = false;
        asked_ = nowMs;
        if (position_ < device_) position_ = std::min(device_, position_ + passed * rate);
        return position_;
    }

    double at(double nowMs, double deviceMs, double rate) {
        const double passed = nowMs - asked_, before = position_;
        // Since the last question the sound may have stood still or gone on; anything beyond that is a jump.
        const double least = position_ - kStepMs * rate, most = position_ + (kStepMs + (running_ ? passed : 0)) * rate;
        asked_ = nowMs;
        if (!std::isfinite(position_) || passed < 0 || passed > kUnaskedMs || deviceMs < least || deviceMs > most) {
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
