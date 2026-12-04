// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "veyra/remoteplay/AimCurve.h"
#include "veyra/remoteplay/Types.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace veyra::remoteplay {

// Maps physical controller gyro angular velocity (rad/s) onto the right analog
// stick on the 4ms high-resolution sender clock for console games without
// native gyro aiming.
//
// Pipeline (lock-free, zero-allocation, <3 us):
//  1. Hardware-timestamped gyro/accel integration across coalesced SDL batches
//  2. Per-sample complementary gravity filter + Player-Space yaw projection
//  3. Inter-report velocity hold (eliminates Bluetooth/poll beat dropouts)
//  4. 2D speed- & derivative-adaptive 1-Euro filter + C1 smooth noise gate
//  5. Rate-space physical stick fusion + 24ms saturation carry + radial inverse curve
class GyroToStick {
public:
    enum Mode : int {
        Off = 0,
        AdsL2 = 1,       // Active while holding L2 (aiming)
        Always = 2,      // Always active
        AdsOrFire = 3,   // Active while holding L2 or R2 (aiming or shooting)
    };

    struct Config {
        int mode = Off;
        double sensitivityX = 1.5;    // 1.0 ~= 2.08 rad/s (~120 deg/s) -> full stick rate
        double sensitivityY = 1.8;    // Slightly higher vertical to compensate console Y scaling
        double gameDeadzone = 0.12;   // Fallback radial deadzone [0.0, 0.35] when AimCurve uncalibrated
        double gameCurve = 1.0;       // Fallback exponent (1.0 = Linear) when AimCurve uncalibrated
        double tightening = 0.0;      // Smooth C1 noise floor (rad/s); 0 = pure linear micro-aim
        bool invertY = false;
        bool playerSpace = true;      // Project yaw onto gravity vector
        bool operator==(const Config&) const = default;
    };

    void setConfig(const Config& cfg) {
        config_ = cfg;
        config_.mode = std::clamp(config_.mode, int(Off), int(AdsOrFire));
        config_.sensitivityX = std::clamp(config_.sensitivityX, 0.1, 8.0);
        config_.sensitivityY = std::clamp(config_.sensitivityY, 0.1, 8.0);
        config_.gameDeadzone = std::clamp(config_.gameDeadzone, 0.0, 0.35);
        config_.gameCurve = std::clamp(config_.gameCurve, 0.5, 3.0);
        config_.tightening = std::clamp(config_.tightening, 0.0, 0.20);
    }

    const Config& config() const { return config_; }

    void reset() {
        clearMotion();
        lastSendUs_ = 0;
        lastArrivalUs_ = 0;
        lastSensorStampUs_ = 0;
        periodUs_ = 4000.0;
        heldYaw_ = 0.0;
        heldPitch_ = 0.0;
        gravity_ = {0.0, 1.0, 0.0};
        gravityReady_ = false;
    }

    void apply(ControllerState& state, int64_t nowUs, const AimCurve* measuredCurve = nullptr) {
        if (config_.mode == Off || !state.inputActive || !state.motionValid) {
            clearMotion();
            lastSendUs_ = nowUs;
            return;
        }

        const double dtSec = (lastSendUs_ > 0 && nowUs > lastSendUs_)
            ? std::clamp(double(nowUs - lastSendUs_) * 1e-6, 0.0005, 0.025)
            : 0.004;
        lastSendUs_ = nowUs;

        // 1. Integrate fresh hardware-timestamped sensor samples and update gravity per sample.
        double sumYawAngle = 0.0;
        double sumPitchAngle = 0.0;
        double sumStepSec = 0.0;

        const auto consumeSample = [&](const std::array<float, 3>& gyro,
                                       const std::array<float, 3>& accel,
                                       uint64_t stampUs) {
            if (stampUs == 0 || stampUs == lastSensorStampUs_) return;
            uint64_t rawStepUs = 4000;
            if (lastSensorStampUs_ > 0 && stampUs > lastSensorStampUs_) {
                rawStepUs = stampUs - lastSensorStampUs_;
                if (rawStepUs > 100000) rawStepUs = 4000; // Device reconnect or sensor resume
            }
            lastSensorStampUs_ = stampUs;

            const double stepUs = double(std::clamp<uint64_t>(rawStepUs, 500, 20000));
            if (stepUs >= 1500.0 && stepUs <= 12000.0) {
                periodUs_ = 0.85 * periodUs_ + 0.15 * stepUs;
            }
            const double stepSec = stepUs * 1e-6;

            const double gx = double(gyro[0]);
            const double gy = double(gyro[1]);
            const double gz = double(gyro[2]);
            const double ax = double(accel[0]);
            const double ay = double(accel[1]);
            const double az = double(accel[2]);
            updateGravity(gx, gy, gz, ax, ay, az, stepSec);

            // SDL3 DualSense convention:
            //   +X = pitch up -> negative rightY (look up)
            //   +Y = yaw left -> negative rightX (turn left)
            const double yaw = (config_.playerSpace && gravityReady_)
                ? -(gx * gravity_[0] + gy * gravity_[1] + gz * gravity_[2])
                : -gy;
            const double pitch = -gx;

            sumYawAngle += yaw * stepSec;
            sumPitchAngle += pitch * stepSec;
            sumStepSec += stepSec;
        };

        const size_t n = std::min(size_t(state.motionSampleCount), state.motionSamples.size());
        if (n > 0) {
            for (size_t i = 0; i < n; ++i) {
                const auto& s = state.motionSamples[i];
                consumeSample(s.gyro, s.accel, s.timestampUs);
            }
        } else if (state.motionTimestampUs > 0 && state.motionTimestampUs != lastSensorStampUs_) {
            consumeSample(state.gyro, state.accel, state.motionTimestampUs);
        }

        if (sumStepSec > 0.0) {
            heldYaw_ = sumYawAngle / sumStepSec;
            heldPitch_ = sumPitchAngle / sumStepSec;
            lastArrivalUs_ = nowUs;
        }

        // 2. Check activation trigger.
        const bool l2Held = state.l2 >= 25;
        const bool r2Held = state.r2 >= 25;
        const bool active =
            config_.mode == Always ||
            (config_.mode == AdsL2 && l2Held) ||
            (config_.mode == AdsOrFire && (l2Held || r2Held));
        if (!active) {
            clearMotion();
            return;
        }

        // 3. Inter-report velocity hold: bridges Bluetooth packet jitter and UI poll beats
        //    without dropping to deadzone zero on intervening 4ms sends.
        const double ageUs = (lastArrivalUs_ > 0 && nowUs >= lastArrivalUs_)
            ? double(nowUs - lastArrivalUs_)
            : 1e9;
        const double holdUs = std::clamp(periodUs_ * 2.5 + 4000.0, 12000.0, 20000.0);
        constexpr double kReleaseUs = 8000.0;
        const double holdGain = (ageUs <= holdUs)
            ? 1.0
            : std::clamp(1.0 - (ageUs - holdUs) / kReleaseUs, 0.0, 1.0);

        const double rawYaw = heldYaw_ * holdGain;
        const double rawPitch = heldPitch_ * holdGain;

        // 4. 2D phase-locked 1-Euro filter (22Hz micro-aim stability, 112Hz instant tracking & stop).
        const double rawMag = std::hypot(rawYaw, rawPitch);
        const double deltaMag = std::hypot(rawYaw - filtYaw_, rawPitch - filtPitch_);
        const double activity = std::max(rawMag, 2.5 * deltaMag);
        const double cutoffHz = 22.0 + 90.0 * std::clamp(activity / 0.25, 0.0, 1.0);
        const double rc = 1.0 / (2.0 * 3.14159265358979323846 * cutoffHz);
        const double alpha = dtSec / (rc + dtSec);
        filtYaw_ += (rawYaw - filtYaw_) * alpha;
        filtPitch_ += (rawPitch - filtPitch_) * alpha;

        double cleanYaw = filtYaw_;
        double cleanPitch = filtPitch_;
        double fSpd = std::hypot(cleanYaw, cleanPitch);

        const double T = config_.tightening;
        if (T > 1e-6) {
            if (rawMag <= T && fSpd <= T * 1.15) {
                filtYaw_ = 0.0;
                filtPitch_ = 0.0;
                fSpd = 0.0;
            }
            if (fSpd <= T) {
                cleanYaw = 0.0;
                cleanPitch = 0.0;
            } else if (fSpd < 2.0 * T) {
                const double u = (fSpd - T) / T;
                const double outSpd = 0.5 * T * u * u;
                const double scale = outSpd / fSpd;
                cleanYaw *= scale;
                cleanPitch *= scale;
            } else {
                const double scale = (fSpd - 0.5 * T) / fSpd;
                cleanYaw *= scale;
                cleanPitch *= scale;
            }
        } else if (holdGain == 0.0 && fSpd < 1e-4) {
            filtYaw_ = 0.0;
            filtPitch_ = 0.0;
            cleanYaw = 0.0;
            cleanPitch = 0.0;
        }

        // 5. Rate-space fusion with physical right stick + 24ms flick saturation carry.
        const bool useCurve = measuredCurve && measuredCurve->valid();
        const double dz = useCurve ? measuredCurve->deadzone : config_.gameDeadzone;
        const double curve = config_.gameCurve;
        const double sySign = config_.invertY ? -1.0 : 1.0;

        constexpr double kBaseScale = 0.48; // sens 1.0 -> ~2.08 rad/s (~120 deg/s) = full stick
        double rateX = cleanYaw * config_.sensitivityX * kBaseScale;
        double rateY = cleanPitch * config_.sensitivityY * kBaseScale * sySign;

        const double rawStickX = double(state.rightX) / 32767.0;
        const double rawStickY = double(state.rightY) / 32767.0;
        const double stickMag = std::hypot(rawStickX, rawStickY);
        const double stickGate = std::max(0.10, dz * 0.85);
        if (stickMag > stickGate) {
            const double stickRate = useCurve
                ? measuredCurve->rate(stickMag)
                : ((dz < 0.99 && stickMag > dz)
                    ? std::pow(std::clamp((stickMag - dz) / (1.0 - dz), 0.0, 1.0), curve)
                    : std::pow(std::clamp((stickMag - stickGate) / (1.0 - stickGate), 0.0, 1.0), curve));
            rateX += (rawStickX / stickMag) * stickRate;
            rateY += (rawStickY / stickMag) * stickRate;
        }

        if (std::hypot(rateX, rateY) > 0.015 && (rateX * carryX_ + rateY * carryY_) < 0.0) {
            carryX_ = 0.0;
            carryY_ = 0.0;
        }

        const double reqX = rateX + carryX_ / dtSec;
        const double reqY = rateY + carryY_ / dtSec;
        const double reqMag = std::hypot(reqX, reqY);

        double qx = 0.0;
        double qy = 0.0;
        double qMag = 0.0;
        if (reqMag > 1.0) {
            qx = reqX / reqMag;
            qy = reqY / reqMag;
            qMag = 1.0;
            constexpr double kMaxCarrySec = 0.024; // < 1 frame @ 30fps: recovers flick saturation with zero stop overshoot
            const double excess = std::min(kMaxCarrySec, (reqMag - 1.0) * dtSec);
            carryX_ = qx * excess;
            carryY_ = qy * excess;
        } else {
            qx = reqX;
            qy = reqY;
            qMag = reqMag;
            carryX_ = 0.0;
            carryY_ = 0.0;
        }

        if (qMag < 1e-4) {
            state.rightX = 0;
            state.rightY = 0;
            return;
        }

        // 6. Exact radial inverse deadzone & curve.
        const double deflection = useCurve
            ? std::clamp(measuredCurve->deflection(qMag), 0.0, 1.0)
            : std::clamp(config_.gameDeadzone + (1.0 - config_.gameDeadzone) * std::pow(qMag, 1.0 / curve), 0.0, 1.0);
        const double outX = std::clamp((qx / qMag) * deflection, -1.0, 1.0);
        const double outY = std::clamp((qy / qMag) * deflection, -1.0, 1.0);

        state.rightX = int16_t(std::clamp(std::lround(outX * 32767.0), -32767L, 32767L));
        state.rightY = int16_t(std::clamp(std::lround(outY * 32767.0), -32767L, 32767L));
    }

private:
    void clearMotion() noexcept {
        filtYaw_ = 0.0;
        filtPitch_ = 0.0;
        carryX_ = 0.0;
        carryY_ = 0.0;
    }

    void updateGravity(double gx, double gy, double gz,
                       double ax, double ay, double az, double dtSec) noexcept {
        const double accelNorm = std::sqrt(ax * ax + ay * ay + az * az);
        if (!gravityReady_) {
            if (accelNorm > 0.5 && accelNorm < 1.5) {
                gravity_ = {ax / accelNorm, ay / accelNorm, az / accelNorm};
                gravityReady_ = true;
            }
            return;
        }

        const double cx = gy * gravity_[2] - gz * gravity_[1];
        const double cy = gz * gravity_[0] - gx * gravity_[2];
        const double cz = gx * gravity_[1] - gy * gravity_[0];
        double px = gravity_[0] - dtSec * cx;
        double py = gravity_[1] - dtSec * cy;
        double pz = gravity_[2] - dtSec * cz;
        const double pn = std::sqrt(px * px + py * py + pz * pz);
        if (pn > 1e-6) { px /= pn; py /= pn; pz /= pn; }

        const double errG = std::abs(accelNorm - 1.0);
        double q = 0.0;
        if (accelNorm > 1e-4 && errG < 0.20) {
            q = (errG <= 0.05) ? 1.0 : (0.20 - errG) / 0.15;
        }
        if (q > 0.0) {
            constexpr double kGravityTauSec = 1.0;
            const double lambda = q * (1.0 - std::exp(-dtSec / kGravityTauSec));
            px = (1.0 - lambda) * px + lambda * (ax / accelNorm);
            py = (1.0 - lambda) * py + lambda * (ay / accelNorm);
            pz = (1.0 - lambda) * pz + lambda * (az / accelNorm);
            const double gn = std::sqrt(px * px + py * py + pz * pz);
            if (gn > 1e-6) { px /= gn; py /= gn; pz /= gn; }
        }
        gravity_ = {px, py, pz};
    }

    Config config_{};
    int64_t lastSendUs_ = 0;
    int64_t lastArrivalUs_ = 0;
    uint64_t lastSensorStampUs_ = 0;
    double periodUs_ = 4000.0;
    double heldYaw_ = 0.0;
    double heldPitch_ = 0.0;
    double filtYaw_ = 0.0;
    double filtPitch_ = 0.0;
    double carryX_ = 0.0;
    double carryY_ = 0.0;
    std::array<double, 3> gravity_{0.0, 1.0, 0.0};
    bool gravityReady_ = false;
};

} // namespace veyra::remoteplay
