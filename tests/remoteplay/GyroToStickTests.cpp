// Standalone checks for GyroToStick pure math and AimCurve::rate inverse.
// No SDL, console or window.
#include "veyra/remoteplay/GyroToStick.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>

using veyra::remoteplay::AimCurve;
using veyra::remoteplay::ControllerState;
using veyra::remoteplay::GyroToStick;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++failures;
}

ControllerState makeMotionState(std::array<float, 3> gyro,
                                std::array<float, 3> accel,
                                uint64_t stampUs,
                                uint8_t l2 = 0,
                                uint8_t r2 = 0) {
    ControllerState s;
    s.inputActive = true;
    s.motionValid = true;
    s.gyro = gyro;
    s.accel = accel;
    s.motionTimestampUs = stampUs;
    s.motionSampleCount = 1;
    s.motionSamples[0] = {gyro, accel, stampUs};
    s.l2 = l2;
    s.r2 = r2;
    return s;
}
} // namespace

int main() {
    // 1. Config parameter clamping.
    {
        GyroToStick g;
        GyroToStick::Config cfg;
        cfg.mode = 99;
        cfg.sensitivityX = 50.0;
        cfg.sensitivityY = -2.0;
        cfg.gameDeadzone = 0.9;
        cfg.gameCurve = 10.0;
        cfg.tightening = 1.0;
        g.setConfig(cfg);
        const auto& c = g.config();
        check(c.mode == GyroToStick::AdsOrFire, "mode clamped to upper bound");
        check(c.sensitivityX == 8.0 && c.sensitivityY == 0.1, "sensitivity clamped to [0.1, 8.0]");
        check(c.gameDeadzone == 0.35, "deadzone clamped to 0.35");
        check(c.gameCurve == 3.0, "curve clamped to 3.0");
        check(c.tightening == 0.20, "tightening clamped to 0.20");
    }

    // 2. Mode::Off, inactive input, invalid motion, and L2/R2 trigger gating.
    {
        GyroToStick g;
        auto s = makeMotionState({0.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, 10000, 200, 0);
        s.rightX = 4321;
        s.rightY = -1234;
        g.apply(s, 10000);
        check(s.rightX == 4321 && s.rightY == -1234, "Mode::Off leaves physical right stick untouched");

        GyroToStick::Config cfg;
        cfg.mode = GyroToStick::AdsL2;
        g.setConfig(cfg);

        auto noInput = makeMotionState({0.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, 14000, 200, 0);
        noInput.inputActive = false;
        noInput.rightX = 777;
        g.apply(noInput, 14000);
        check(noInput.rightX == 777, "inactive input leaves stick untouched");

        auto noMotion = makeMotionState({0.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, 18000, 200, 0);
        noMotion.motionValid = false;
        noMotion.rightX = 888;
        g.apply(noMotion, 18000);
        check(noMotion.rightX == 888, "invalid motion leaves stick untouched");

        auto belowL2 = makeMotionState({0.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, 22000, 24, 0);
        belowL2.rightX = 555;
        g.apply(belowL2, 22000);
        check(belowL2.rightX == 555, "AdsL2 ignores trigger below threshold (24 < 25)");

        auto heldL2 = makeMotionState({0.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, 26000, 25, 0);
        g.apply(heldL2, 26000);
        check(heldL2.rightX < 0, "AdsL2 activates at L2 == 25 and turns left on +Y gyro");

        cfg.mode = GyroToStick::AdsOrFire;
        g.setConfig(cfg);
        auto r2Only = makeMotionState({0.0f, -1.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, 30000, 0, 128);
        g.apply(r2Only, 30000);
        check(r2Only.rightX > 0, "AdsOrFire activates on R2 and turns right on -Y gyro");
    }

    // 3. Stationary idle & C1 tightening noise floor produce exact zero output.
    {
        GyroToStick g;
        GyroToStick::Config cfg;
        cfg.mode = GyroToStick::Always;
        cfg.tightening = 0.05;
        g.setConfig(cfg);

        auto idle = makeMotionState({0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, 100000);
        g.apply(idle, 100000);
        check(idle.rightX == 0 && idle.rightY == 0, "stationary gyro outputs exact zero");

        // Tremor strictly below tightening threshold (0.03 < 0.05 rad/s).
        for (int i = 1; i <= 10; ++i) {
            const uint64_t t = 100000 + uint64_t(i) * 4000;
            auto tremor = makeMotionState({0.02f, -0.02f, 0.0f}, {0.0f, 1.0f, 0.0f}, t);
            g.apply(tremor, int64_t(t));
            if (i == 10)
                check(tremor.rightX == 0 && tremor.rightY == 0, "sub-tightening tremor gated to zero");
        }

        // Intentional motion well above tightening passes through cleanly.
        auto aim = makeMotionState({0.4f, -0.5f, 0.0f}, {0.0f, 1.0f, 0.0f}, 144000);
        g.apply(aim, 144000);
        check(aim.rightX > 0 && aim.rightY < 0, "motion above tightening passes through with right sign");
    }

    // 4. Pitch sign & invertY toggle.
    {
        GyroToStick normal, inverted;
        GyroToStick::Config cfg;
        cfg.mode = GyroToStick::Always;
        cfg.invertY = false;
        normal.setConfig(cfg);
        cfg.invertY = true;
        inverted.setConfig(cfg);

        auto s1 = makeMotionState({0.8f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, 200000);
        auto s2 = s1;
        normal.apply(s1, 200000);
        inverted.apply(s2, 200000);
        check(s1.rightY < 0 && s2.rightY > 0 && s1.rightY == -s2.rightY,
              "invertY mirrors pitch axis cleanly");
    }

    // 5. Player-Space gravity projection vs local yaw.
    {
        GyroToStick ps, local;
        GyroToStick::Config cfg;
        cfg.mode = GyroToStick::Always;
        cfg.playerSpace = true;
        ps.setConfig(cfg);
        cfg.playerSpace = false;
        local.setConfig(cfg);

        // Controller pitched 90 deg so gravity is along +Z (0, 0, 1).
        // Rotating around world vertical produces pure +Z gyro (roll in local frame, yaw in player space).
        for (int i = 1; i <= 5; ++i) {
            const uint64_t t = 300000 + uint64_t(i) * 4000;
            auto sPs = makeMotionState({0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 1.0f}, t);
            auto sLoc = sPs;
            ps.apply(sPs, int64_t(t));
            local.apply(sLoc, int64_t(t));
            if (i == 5) {
                check(sPs.rightX < -5000, "playerSpace projects yaw onto gravity vector (+Z)");
                check(sLoc.rightX == 0, "local space ignores +Z roll when gy == 0");
            }
        }
    }

    // 6. Coalesced multi-sample batch, inter-report velocity hold, and release decay.
    {
        GyroToStick g;
        GyroToStick::Config cfg;
        cfg.mode = GyroToStick::Always;
        g.setConfig(cfg);

        // Send a coalesced batch of 3 samples at 4ms spacing.
        ControllerState batch;
        batch.inputActive = true;
        batch.motionValid = true;
        batch.motionSampleCount = 3;
        for (uint8_t i = 0; i < 3; ++i) {
            batch.motionSamples[i] = {{0.0f, -0.8f, 0.0f}, {0.0f, 1.0f, 0.0f}, 400000 + uint64_t(i + 1) * 4000};
        }
        batch.gyro = batch.motionSamples[2].gyro;
        batch.accel = batch.motionSamples[2].accel;
        batch.motionTimestampUs = batch.motionSamples[2].timestampUs;
        g.apply(batch, 412000);
        check(batch.rightX > 0, "coalesced multi-sample batch produces positive rightX");

        // Intervening 4ms and 8ms sends with NO new sensor sample (Bluetooth poll beat):
        // velocity hold must keep rightX active rather than dropping to zero.
        ControllerState noNew = batch;
        noNew.motionSampleCount = 0;
        noNew.rightX = 0;
        noNew.rightY = 0;
        g.apply(noNew, 416000);
        const int16_t heldAt4ms = noNew.rightX;
        noNew.rightX = 0;
        noNew.rightY = 0;
        g.apply(noNew, 420000);
        const int16_t heldAt8ms = noNew.rightX;
        check(heldAt4ms > 0 && heldAt8ms > 0, "inter-report velocity hold bridges 4ms/8ms poll gaps");

        // After hold window + release ramp (~36ms total silence), output must decay to zero.
        int64_t t = 420000;
        ControllerState silent = batch;
        silent.motionSampleCount = 0;
        for (int k = 0; k < 25; ++k) {
            t += 4000;
            silent.rightX = 0;
            silent.rightY = 0;
            g.apply(silent, t);
        }
        check(silent.rightX == 0 && silent.rightY == 0, "velocity hold decays cleanly to zero after silence");
    }

    // 7. Extreme flick clamping within int16 [-32767, 32767] and saturation carry reversal clear.
    {
        GyroToStick g;
        GyroToStick::Config cfg;
        cfg.mode = GyroToStick::Always;
        cfg.sensitivityX = 8.0;
        cfg.sensitivityY = 8.0;
        g.setConfig(cfg);

        auto flick = makeMotionState({-50.0f, -50.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, 500000);
        g.apply(flick, 500000);
        const double mag = std::hypot(double(flick.rightX), double(flick.rightY));
        check(flick.rightX >= -32767 && flick.rightX <= 32767 &&
              flick.rightY >= -32767 && flick.rightY <= 32767 &&
              mag <= 32768.0,
              "extreme gyro flick clamps safely within int16 radial bounds");
        check(flick.rightX > 20000 && flick.rightY > 20000, "extreme flick saturates near diagonal max");

        // Immediate opposite-direction input must clear carry (no overshoot in old direction).
        auto reverse = makeMotionState({3.0f, 3.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, 504000);
        g.apply(reverse, 504000);
        auto reverse2 = makeMotionState({3.0f, 3.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, 508000);
        g.apply(reverse2, 508000);
        check(reverse2.rightX < 0 && reverse2.rightY < 0, "opposite reversal clears saturation carry");
    }

    // 8. AimCurve::rate inverse consistency and measured-curve fusion.
    {
        AimCurve curve;
        curve.deadzone = 0.15;
        curve.exponent = 2.0;
        curve.maxPixelsPerSecond = 300.0;
        for (size_t i = 0; i < curve.points.size(); ++i)
            curve.rates[i] = std::pow(curve.points[i], curve.exponent);
        check(curve.valid(), "synthetic AimCurve is valid");
        check(curve.rate(0.0) == 0.0 && curve.rate(0.15) == 0.0, "AimCurve::rate is zero inside deadzone");
        check(curve.rate(1.0) == 1.0 && curve.rate(1.2) == 1.0, "AimCurve::rate saturates at 1.0");

        double maxErr = 0.0;
        for (int i = 1; i <= 20; ++i) {
            const double r = i / 20.0;
            const double d = curve.deflection(r);
            maxErr = std::max(maxErr, std::abs(curve.rate(d) - r));
        }
        check(maxErr < 1e-4, "AimCurve::rate(deflection(r)) round-trips accurately");

        // Rate-space physical stick + gyro fusion with measured curve.
        GyroToStick g;
        GyroToStick::Config cfg;
        cfg.mode = GyroToStick::Always;
        cfg.sensitivityX = 1.0;
        g.setConfig(cfg);

        auto fused = makeMotionState({0.0f, -0.4f, 0.0f}, {0.0f, 1.0f, 0.0f}, 600000);
        fused.rightX = 16384; // ~0.5 physical right stick rightward
        g.apply(fused, 600000, &curve);

        GyroToStick gOnly;
        gOnly.setConfig(cfg);
        auto gyroOnly = makeMotionState({0.0f, -0.4f, 0.0f}, {0.0f, 1.0f, 0.0f}, 600000);
        gOnly.apply(gyroOnly, 600000, &curve);
        check(fused.rightX > gyroOnly.rightX && fused.rightX <= 32767,
              "rate-space fusion combines physical stick and gyro under AimCurve");
    }

    // 9. reset() clears motion state while keeping config.
    {
        GyroToStick g;
        GyroToStick::Config cfg;
        cfg.mode = GyroToStick::Always;
        cfg.sensitivityX = 2.5;
        g.setConfig(cfg);
        auto s = makeMotionState({0.0f, -1.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, 700000);
        g.apply(s, 700000);
        g.reset();
        check(g.config().mode == GyroToStick::Always && g.config().sensitivityX == 2.5,
              "reset preserves configured mode and sensitivity");
        ControllerState afterReset;
        afterReset.inputActive = true;
        afterReset.motionValid = true;
        afterReset.motionSampleCount = 0;
        afterReset.motionTimestampUs = 0;
        g.apply(afterReset, 704000);
        check(afterReset.rightX == 0 && afterReset.rightY == 0,
              "reset clears held velocity so silent tick produces zero");
    }

    std::printf("gyro-to-stick failures=%d\n", failures);
    return failures ? 1 : 0;
}
