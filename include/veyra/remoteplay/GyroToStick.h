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
// stick using a low-latency target-angle servo (Position Servo) for console
// games without native gyro aiming.
//
// Pipeline (lock-free, zero-allocation, <5 us):
//  1. Fresh gyro-only sample averaging per 4ms tick (empty batch -> zero, never stale)
//  2. Complementary gravity filter (gyro prediction + confidence-gated accel)
//  3. Player-Space yaw projection onto unit gravity + local pitch
//  4. Target-angle servo in normalized full-stick-seconds with 33ms micro-hold
//  5. Exact radial inverse deadzone & curve (uses measured AimCurve when calibrated)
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
        double tightening = 0.0;      // Linear noise floor (rad/s); 0 = pure linear micro-aim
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
        clearServo();
        lastUs_ = 0;
        gravity_ = {0.0, 1.0, 0.0};
        gravityReady_ = false;
    }

    void apply(ControllerState& state, int64_t nowUs, const AimCurve* measuredCurve = nullptr) {
        if (config_.mode == Off || !state.inputActive || !state.motionValid) {
            clearServo();
            lastUs_ = nowUs;
            return;
        }

        const double dtSec = (lastUs_ > 0 && nowUs > lastUs_)
            ? std::clamp(double(nowUs - lastUs_) * 1e-6, 0.001, 0.05)
            : 0.004;
        lastUs_ = nowUs;

        // 1. Average fresh gyro samples in this tick; empty batch means no new gyro update.
        double gx = 0.0, gy = 0.0, gz = 0.0;
        double ax = state.accel[0], ay = state.accel[1], az = state.accel[2];
        const size_t n = std::min(size_t(state.motionSampleCount), state.motionSamples.size());
        if (n > 0) {
            ax = ay = az = 0.0;
            for (size_t i = 0; i < n; ++i) {
                gx += state.motionSamples[i].gyro[0];
                gy += state.motionSamples[i].gyro[1];
                gz += state.motionSamples[i].gyro[2];
                ax += state.motionSamples[i].accel[0];
                ay += state.motionSamples[i].accel[1];
                az += state.motionSamples[i].accel[2];
            }
            const double inv = 1.0 / double(n);
            gx *= inv; gy *= inv; gz *= inv;
            ax *= inv; ay *= inv; az *= inv;
        }

        // 2. Complementary gravity estimator: predict with gyro, correct gently with accel near 1g.
        const double accelNorm = std::sqrt(ax * ax + ay * ay + az * az);
        if (!gravityReady_) {
            if (accelNorm > 0.5 && accelNorm < 1.5) {
                gravity_ = {ax / accelNorm, ay / accelNorm, az / accelNorm};
                gravityReady_ = true;
            }
        } else {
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

        // 3. Check activation trigger.
        const bool l2Held = state.l2 >= 25;
        const bool r2Held = state.r2 >= 25;
        const bool active =
            config_.mode == Always ||
            (config_.mode == AdsL2 && l2Held) ||
            (config_.mode == AdsOrFire && (l2Held || r2Held));
        if (!active) {
            clearServo();
            return;
        }

        // SDL3 DualSense convention:
        //   +X = pitch up -> negative rightY (look up)
        //   +Y = yaw left -> negative rightX (turn left)
        double yaw = (config_.playerSpace && gravityReady_)
            ? -(gx * gravity_[0] + gy * gravity_[1] + gz * gravity_[2])
            : -gy;
        double pitch = -gx;

        // Simple linear noise floor (no smoothstep slope distortion).
        const double speed = std::hypot(yaw, pitch);
        if (config_.tightening > 1e-6) {
            if (speed <= config_.tightening) {
                yaw = 0.0;
                pitch = 0.0;
            } else {
                const double scale = (speed - config_.tightening) / speed;
                yaw *= scale;
                pitch *= scale;
            }
        }

        // Yield cleanly when the player actively pushes the physical right stick.
        const bool useCurve = measuredCurve && measuredCurve->valid();
        const double dz = config_.gameDeadzone;
        const double curve = config_.gameCurve;
        const double rawStickX = double(state.rightX) / 32767.0;
        const double rawStickY = double(state.rightY) / 32767.0;
        if (std::hypot(rawStickX, rawStickY) > std::max(0.12, dz * 0.8)) {
            clearServo();
            return;
        }

        // 4. Target-angle servo in normalized full-stick-seconds:
        auto subTowardZero = [](double err, double moved) {
            if (err > 0.0 && moved > 0.0) return std::max(0.0, err - moved);
            if (err < 0.0 && moved < 0.0) return std::min(0.0, err - moved);
            return err;
        };
        errX_ = subTowardZero(errX_, prevRateX_ * dtSec);
        errY_ = subTowardZero(errY_, prevRateY_ * dtSec);
        microLeft_ = std::max(0.0, microLeft_ - dtSec);

        constexpr double kBaseScale = 0.48; // sens 1.0 -> ~2.08 rad/s (~120 deg/s) = full stick
        const double gyroRateX = yaw * config_.sensitivityX * kBaseScale;
        const double gyroRateY = pitch * config_.sensitivityY * kBaseScale * (config_.invertY ? -1.0 : 1.0);

        constexpr double kReverseNoise = 0.015;
        if (std::abs(gyroRateX) > kReverseNoise && gyroRateX * errX_ < 0.0) { errX_ = 0.0; microLeft_ = 0.0; }
        if (std::abs(gyroRateY) > kReverseNoise && gyroRateY * errY_ < 0.0) { errY_ = 0.0; microLeft_ = 0.0; }

        errX_ += gyroRateX * dtSec;
        errY_ += gyroRateY * dtSec;

        constexpr double kTcap = 0.036;
        const double errMag = std::hypot(errX_, errY_);
        if (errMag > kTcap) {
            const double s = kTcap / errMag;
            errX_ *= s;
            errY_ *= s;
        }

        const bool isStill = std::hypot(gyroRateX, gyroRateY) < 0.008;
        quietSec_ = isStill ? (quietSec_ + dtSec) : 0.0;

        constexpr double kTau = 0.020;     // 20ms chase time constant
        constexpr double kHold = 0.033;    // 33ms (1 frame @ 30fps) micro-step hold
        constexpr double kRmin = 0.025;    // Minimum reliable stick rate above deadzone
        constexpr double kRnormal = 0.085; // Fast motion preempts micro-hold immediately

        double qx = errX_ / kTau;
        double qy = errY_ / kTau;
        double qMag = std::hypot(qx, qy);
        if (qMag > 1.0) {
            qx /= qMag;
            qy /= qMag;
            qMag = 1.0;
        }

        const double curErrMag = std::hypot(errX_, errY_);
        if (qMag >= kRnormal) {
            microLeft_ = 0.0;
        } else if (microLeft_ > 0.0) {
            qx = kRmin * microDirX_;
            qy = kRmin * microDirY_;
            qMag = kRmin;
        } else if (curErrMag >= kRmin * kHold) {
            microDirX_ = errX_ / curErrMag;
            microDirY_ = errY_ / curErrMag;
            microLeft_ = kHold;
            qx = kRmin * microDirX_;
            qy = kRmin * microDirY_;
            qMag = kRmin;
        } else {
            qx = 0.0;
            qy = 0.0;
            qMag = 0.0;
            if (quietSec_ >= kHold) {
                errX_ = 0.0;
                errY_ = 0.0;
            }
        }

        prevRateX_ = qx;
        prevRateY_ = qy;

        if (qMag < 1e-5) {
            state.rightX = 0;
            state.rightY = 0;
            return;
        }

        // 5. Exact radial inverse deadzone & curve.
        const double deflection = useCurve
            ? std::clamp(measuredCurve->deflection(qMag), 0.0, 1.0)
            : std::clamp(dz + (1.0 - dz) * std::pow(qMag, 1.0 / curve), 0.0, 1.0);
        const double outX = (qx / qMag) * deflection;
        const double outY = (qy / qMag) * deflection;

        state.rightX = int16_t(std::clamp(std::lround(outX * 32767.0), -32767L, 32767L));
        state.rightY = int16_t(std::clamp(std::lround(outY * 32767.0), -32767L, 32767L));
    }

private:
    void clearServo() {
        errX_ = 0.0;
        errY_ = 0.0;
        prevRateX_ = 0.0;
        prevRateY_ = 0.0;
        microDirX_ = 0.0;
        microDirY_ = 0.0;
        microLeft_ = 0.0;
        quietSec_ = 0.0;
    }

    Config config_{};
    double errX_ = 0.0;
    double errY_ = 0.0;
    double prevRateX_ = 0.0;
    double prevRateY_ = 0.0;
    double microDirX_ = 0.0;
    double microDirY_ = 0.0;
    double microLeft_ = 0.0;
    double quietSec_ = 0.0;
    int64_t lastUs_ = 0;
    std::array<double, 3> gravity_{0.0, 1.0, 0.0};
    bool gravityReady_ = false;
};

} // namespace veyra::remoteplay
