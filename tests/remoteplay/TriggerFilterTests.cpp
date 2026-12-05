// Standalone checks for the Remote Play L2/R2 filter and PS5 adaptive trigger
// auto vehicle-mode state machine. No SDL, console or Chiaki.
#include "veyra/remoteplay/MappedController.h"
#include "veyra/remoteplay/TriggerFilter.h"
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <utility>

using veyra::remoteplay::ControllerFeedback;
using veyra::remoteplay::ControllerState;
using veyra::remoteplay::HostTime;
using veyra::remoteplay::KeyboardMousePad;
using veyra::remoteplay::MappedController;
using veyra::remoteplay::TriggerFilter;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++failures;
}
constexpr HostTime ms(int v) { return HostTime(v) * 10000; }

// The scenario from the report, driven through a model of Chiaki's history
// window: each value change is one event, a packet repeats the newest 8, and a
// burst of packets is lost right after L2 is released while R2 keeps jittering.
// Returns true if the console ends up seeing L2 released.
template <class Source>
bool consoleSeesL2Release(Source source) {
    struct Event { int trigger; int value; };
    std::deque<Event> window;          // newest 8 events, as in every packet
    int consoleL2 = 0;
    std::uint8_t prevL2 = 0, prevR2 = 0;
    for (int tick = 0; tick < 150; ++tick) { // 4 ms controller cadence, 600 ms
        const HostTime now = ms(tick * 4);
        std::uint8_t l2 = tick < 50 ? 200 : 0;                 // L2 released at 200 ms
        std::uint8_t r2 = std::uint8_t(180 + (tick % 3) - 1);  // R2 held, jittering 179..181
        auto out = source(l2, r2, now);
        bool pushed = false;
        auto push = [&](int t, int v) {
            window.push_back({t, v});
            if (window.size() > 8) window.pop_front();
            pushed = true;
        };
        if (out.l2 != prevL2) push(0, out.l2);
        if (out.r2 != prevR2) push(1, out.r2);
        prevL2 = out.l2; prevR2 = out.r2;
        const bool lost = tick >= 50 && tick < 60;            // 40 ms of lost packets
        // A packet goes out for each new event; with nothing new, the last
        // packet is resent (Chiaki tail resend at 20/50/100/200 ms).
        const bool tailResend = !pushed && (tick == 55 || tick == 62 || tick == 75 || tick == 100);
        if ((pushed || tailResend) && !lost)
            for (const auto& e : window) if (e.trigger == 0) consoleL2 = e.value;
    }
    return consoleL2 == 0;
}

std::array<std::uint8_t, 11> trig(std::uint8_t opcode, std::uint8_t p1 = 0) {
    std::array<std::uint8_t, 11> out{};
    out[0] = opcode;
    out[1] = p1;
    return out;
}

void runAdaptiveTriggerAutoDrivingTests() {
    // 1. autoDrivingTrigger == false ignores 0x21 / 0x05 completely.
    {
        KeyboardMousePad layout;
        MappedController mc(layout, [] { return true; });
        mc.press('W', true, 1000000);
        const auto s0 = mc.sample(1004000);
        mc.onTriggerEffects(trig(0x21, 0xff), trig(0x21, 0xff), 1005000);
        const auto s1 = mc.sample(1200000);
        const auto s2 = mc.sample(1500000);
        bool ok = s0.inputActive && s0.leftY == -32767 && s0.r2 == 0 && !mc.preview().driving &&
                  s1.inputActive && s1.leftY == -32767 && s1.r2 == 0 &&
                  s2.inputActive && s2.leftY == -32767 && s2.r2 == 0 && !mc.preview().driving;
        mc.selectDriving(true, 1510000);
        const auto toDrive = mc.sample(1514000);
        mc.onTriggerEffects(trig(0x05), trig(0x05), 1520000);
        const auto stayDrive = mc.sample(1900000);
        ok = ok && toDrive == ControllerState{} && mc.preview().driving &&
             stayDrive.inputActive && stayDrive.r2 == 255 && mc.preview().driving;
        check(ok, "autoDrivingTrigger=false ignores 0x21 and 0x05 trigger effects");
    }

    // 2. 0x21 (L2, R2, or both) switches Walking -> Driving after 150 ms debounce and emits
    //    neutral transition frame; 0x05 + 0x05 switches Driving -> Walking after 150 ms.
    {
        constexpr std::array<std::pair<std::uint8_t, std::uint8_t>, 3> patterns = {{
            {0x21, 0x21},
            {0x21, 0x05},
            {0x05, 0x21},
        }};
        bool ok = true;
        for (const auto [lOp, rOp] : patterns) {
            KeyboardMousePad layout;
            auto tune = layout.tuning();
            tune.autoDrivingTrigger = true;
            layout.setTuning(tune);
            MappedController mc(layout, [] { return true; });
            mc.press('W', true, 1000000);
            const auto walk0 = mc.sample(1004000);
            ok = ok && walk0.inputActive && walk0.leftY == -32767 && walk0.r2 == 0 && !mc.preview().driving;

            mc.onTriggerEffects(trig(lOp, 0x10), trig(rOp, 0x10), 1010000);
            // Repeated identical updates during debounce must not restart the 150 ms window.
            mc.onTriggerEffects(trig(lOp, 0x10), trig(rOp, 0x10), 1050000);
            mc.onTriggerEffects(trig(lOp, 0x10), trig(rOp, 0x10), 1100000);
            const auto beforeDrive = mc.sample(1159999);
            ok = ok && beforeDrive.inputActive && beforeDrive.leftY == -32767 && !mc.preview().driving;

            const auto switchDrive = mc.sample(1160000);
            ok = ok && switchDrive == ControllerState{} && mc.preview().driving;

            const auto driving0 = mc.sample(1164000);
            ok = ok && driving0.inputActive && driving0.r2 == 255 && driving0.leftY == 0 && mc.preview().driving;

            mc.onTriggerEffects(trig(0x05), trig(0x05), 2000000);
            const auto beforeWalk = mc.sample(2149999);
            ok = ok && beforeWalk.inputActive && beforeWalk.r2 == 255 && mc.preview().driving;

            const auto switchWalk = mc.sample(2150000);
            ok = ok && switchWalk == ControllerState{} && !mc.preview().driving;

            const auto walk1 = mc.sample(2154000);
            ok = ok && walk1.inputActive && walk1.leftY == -32767 && walk1.r2 == 0 && !mc.preview().driving;
        }
        check(ok, "0x21 (L2/R2/both) and 0x05+0x05 debounce 150 ms with neutral transition frame");
    }

    // 3. Transient 0x05 blip (<150 ms) followed by 0x21 does not exit Driving mode.
    {
        KeyboardMousePad layout;
        auto tune = layout.tuning();
        tune.autoDrivingTrigger = true;
        layout.setTuning(tune);
        MappedController mc(layout, [] { return true; });
        mc.press('W', true, 1000000);
        mc.sample(1004000);
        mc.onTriggerEffects(trig(0x21), trig(0x21), 1010000);
        const auto entered = mc.sample(1160000);
        const auto drive0 = mc.sample(1164000);

        mc.onTriggerEffects(trig(0x05), trig(0x05), 2000000);
        const auto midBlip = mc.sample(2080000);
        mc.onTriggerEffects(trig(0x21), trig(0x21), 2140000);
        const auto after1 = mc.sample(2160000);
        const auto after2 = mc.sample(2250000);
        const auto after3 = mc.sample(2600000);
        const bool ok = entered == ControllerState{} && drive0.r2 == 255 &&
                        midBlip.inputActive && midBlip.r2 == 255 &&
                        after1.inputActive && after1.r2 == 255 &&
                        after2.inputActive && after2.r2 == 255 &&
                        after3.inputActive && after3.r2 == 255 && mc.preview().driving;
        check(ok, "transient 0x05 blip (<150 ms) followed by 0x21 stays in Driving mode");
    }

    // 4. Non-driving opcodes (0x25 Weapon, 0x26 Vibration, 0x00 No-op) are ignored.
    {
        KeyboardMousePad layout;
        auto tune = layout.tuning();
        tune.autoDrivingTrigger = true;
        layout.setTuning(tune);
        MappedController mc(layout, [] { return true; });
        mc.onTriggerEffects(trig(0x21), trig(0x21), 1000000);
        mc.sample(1150000);
        bool ok = mc.preview().driving;

        constexpr std::array<std::pair<std::uint8_t, std::uint8_t>, 5> ignored = {{
            {0x25, 0x25},
            {0x25, 0x05},
            {0x05, 0x25},
            {0x26, 0x26},
            {0x00, 0x00},
        }};
        std::int64_t t = 1300000;
        for (const auto [lOp, rOp] : ignored) {
            mc.onTriggerEffects(trig(lOp), trig(rOp), t);
            const auto out = mc.sample(t + 250000);
            ok = ok && out.inputActive && mc.preview().driving;
            t += 300000;
        }
        mc.onTriggerEffects(trig(0x05), trig(0x05), t);
        mc.sample(t + 150000);
        ok = ok && !mc.preview().driving;
        t += 200000;
        for (const auto [lOp, rOp] : ignored) {
            mc.onTriggerEffects(trig(lOp), trig(rOp), t);
            const auto out = mc.sample(t + 250000);
            ok = ok && out.inputActive && !mc.preview().driving;
            t += 300000;
        }
        check(ok, "non-driving opcodes (0x25, 0x26, 0x00) preserve current layout");
    }

    // 5. Manual F6 and selectDriving(false) always override 0x21 until PS5 transitions 0x05 (150 ms) -> 0x21 (150 ms).
    {
        bool ok = true;
        for (const bool useF6 : {true, false}) {
            KeyboardMousePad layout;
            auto tune = layout.tuning();
            tune.autoDrivingTrigger = true;
            layout.setTuning(tune);
            MappedController mc(layout, [] { return true; });
            mc.onTriggerEffects(trig(0x21), trig(0x21), 1000000);
            ok = ok && mc.sample(1150000) == ControllerState{} && mc.preview().driving;
            mc.sample(1154000);

            if (useF6) {
                mc.press(KeyboardMousePad::DefaultDriveKey, true, 1200000);
                mc.press(KeyboardMousePad::DefaultDriveKey, false, 1202000);
            } else {
                mc.selectDriving(false, 1200000);
            }
            const auto manualNeut = mc.sample(1204000);
            ok = ok && manualNeut == ControllerState{} && !mc.preview().driving;
            if (useF6) mc.sample(1208000);

            // Repeated 0x21 while manually overridden must not pull back into Driving.
            for (std::int64_t t = 1220000; t <= 1700000; t += 20000) {
                mc.onTriggerEffects(trig(0x21), trig(0x21), t);
                const auto s = mc.sample(t + 4000);
                ok = ok && s.inputActive && !mc.preview().driving;
            }

            // Transient 0x05 blip (<150 ms) then 0x21 must not clear the manual override.
            mc.onTriggerEffects(trig(0x05), trig(0x05), 1800000);
            mc.sample(1850000);
            mc.onTriggerEffects(trig(0x21), trig(0x21), 1900000);
            ok = ok && mc.sample(2100000).inputActive && !mc.preview().driving;

            // Sustained 0x05 (>=150 ms) acknowledges Walking without emitting a bogus neutral frame.
            mc.onTriggerEffects(trig(0x05), trig(0x05), 2300000);
            const auto ackWalk = mc.sample(2450000);
            ok = ok && ackWalk.inputActive && !mc.preview().driving;

            // Subsequent sustained 0x21 (>=150 ms) switches back to Driving.
            mc.onTriggerEffects(trig(0x21), trig(0x21), 2500000);
            ok = ok && mc.sample(2600000).inputActive && !mc.preview().driving;
            const auto backDrive = mc.sample(2650000);
            ok = ok && backDrive == ControllerState{} && mc.preview().driving;

            // Also verify 0x05 (200 ms) -> 0x21 evaluated across consecutive onTriggerEffects without intervening sample.
            mc.selectDriving(false, 3000000);
            ok = ok && mc.sample(3004000) == ControllerState{} && !mc.preview().driving;
            mc.onTriggerEffects(trig(0x05), trig(0x05), 3100000);
            mc.onTriggerEffects(trig(0x21), trig(0x21), 3300000);
            ok = ok && mc.sample(3400000).inputActive && !mc.preview().driving;
            ok = ok && mc.sample(3450000) == ControllerState{} && mc.preview().driving;
        }

        // Manual F6 during an in-flight debounce cancels the pending trigger transition cleanly.
        {
            KeyboardMousePad layout;
            auto tune = layout.tuning();
            tune.autoDrivingTrigger = true;
            layout.setTuning(tune);
            MappedController mc(layout, [] { return true; });
            mc.onTriggerEffects(trig(0x05), trig(0x05), 1000000);
            mc.sample(1150000);
            mc.onTriggerEffects(trig(0x21), trig(0x21), 1200000);
            mc.press(KeyboardMousePad::DefaultDriveKey, true, 1250000);
            mc.press(KeyboardMousePad::DefaultDriveKey, false, 1252000);
            const auto manual = mc.sample(1254000);
            mc.sample(1258000);
            const auto afterWindow = mc.sample(1400000);
            ok = ok && manual == ControllerState{} && afterWindow.inputActive && mc.preview().driving;
        }
        check(ok, "manual F6 and selectDriving override 0x21 until sustained 0x05 -> 0x21 transition");
    }

    // 6. Mutual exclusion: autoDrivingTrigger=true ignores Triangle-delay autoDriving timer,
    //    and disabling autoDrivingTrigger resets pending trigger state.
    {
        KeyboardMousePad layout;
        auto tune = layout.tuning();
        tune.autoDriving = true;
        tune.autoDrivingTrigger = true;
        tune.autoDriveMs = 200;
        layout.setTuning(tune);
        MappedController mc(layout, [] { return true; });

        // Default Triangle binding is 'F'.
        mc.press('F', true, 1000000);
        const auto triDown = mc.sample(1004000);
        mc.press('F', false, 1010000);
        mc.sample(1014000);
        const auto afterDelay1 = mc.sample(1250000);
        const auto afterDelay2 = mc.sample(2000000);
        bool ok = (triDown.buttons & ControllerState::Triangle) != 0 &&
                  afterDelay1.inputActive && afterDelay2.inputActive && !mc.preview().driving;

        // Trigger auto-switch still works.
        mc.onTriggerEffects(trig(0x21), trig(0x21), 2100000);
        ok = ok && mc.sample(2250000) == ControllerState{} && mc.preview().driving;

        // Disabling autoDrivingTrigger mid-debounce cancels the pending switch.
        mc.onTriggerEffects(trig(0x05), trig(0x05), 2300000);
        tune.autoDrivingTrigger = false;
        tune.autoDriving = false;
        mc.setTuning(tune);
        const auto stayDrive = mc.sample(2500000);
        ok = ok && stayDrive.inputActive && mc.preview().driving;
        check(ok, "mutual exclusion ignores Triangle-delay timer and disabling resets pending trigger state");
    }

    // 7. ControllerFeedback::merge preserves PS5 triggerIntensity state.
    {
        ControllerFeedback merged, intensity, rumble;
        intensity.hasTriggerIntensity = true;
        intensity.triggerIntensity = 2; // Medium
        rumble.rumble = true;
        rumble.left = 120;
        merged.merge(intensity);
        merged.merge(rumble);
        check(merged.hasTriggerIntensity && merged.triggerIntensity == 2 &&
              merged.rumble && merged.left == 120,
              "ControllerFeedback::merge preserves hasTriggerIntensity and triggerIntensity");
    }
}
} // namespace

int main() {
    {
        TriggerFilter f;
        auto v = f.apply(3, 252, 0);
        check(v.l2 == 0 && v.r2 == 255, "ends snap to 0 and 255");
    }
    {
        TriggerFilter f;
        f.apply(100, 0, 0);
        auto a = f.apply(102, 0, ms(4));
        auto b = f.apply(104, 0, ms(8));
        check(a.l2 == 100 && b.l2 == 104, "in-between changes below the step are held, a full step is sent");
    }
    {
        TriggerFilter f;
        f.apply(150, 0, 0);
        auto v = f.apply(0, 0, ms(4));
        check(v.l2 == 0, "release is sent at once from any value");
        v = f.apply(40, 0, ms(8));
        check(v.l2 == 40, "first press is sent at once");
    }
    {
        TriggerFilter f;
        f.apply(200, 120, 0);
        f.apply(0, 120, ms(4));                       // L2 released
        auto held = f.apply(0, 125, ms(40));
        check(held.r2 == 120, "nearby noise is held after a release");
        auto changed = f.apply(0, 160, ms(50));
        check(changed.r2 == 160, "real analog travel continues after releasing the other trigger");
        auto full = f.apply(0, 255, ms(60));
        check(full.r2 == 255, "other trigger reaching 255 still goes through during the hold");
        auto after = f.apply(0, 160, ms(200));
        check(after.r2 == 160, "held trigger catches up after the hold");
    }
    {
        TriggerFilter f;
        f.apply(0, 0, 0);
        f.apply(30, 0, ms(4));
        auto ramp = f.apply(90, 0, ms(8));
        check(ramp.l2 == 90, "the trigger being pressed is never held");
    }
    {
        TriggerFilter f;
        f.apply(200, 200, 0);
        f.reset();
        auto v = f.apply(100, 0, ms(4));
        check(v.l2 == 100, "reset starts from released triggers");
    }
    {
        auto rawSource = [](std::uint8_t l2, std::uint8_t r2, HostTime) {
            return TriggerFilter::Values{l2, r2};
        };
        TriggerFilter f;
        auto filtered = [&f](std::uint8_t l2, std::uint8_t r2, HostTime now) { return f.apply(l2, r2, now); };
        check(!consoleSeesL2Release(rawSource), "model reproduces the stuck L2 without the filter");
        check(consoleSeesL2Release(filtered), "with the filter the console sees the L2 release");
    }
    runAdaptiveTriggerAutoDrivingTests();
    std::printf(failures ? "FAILED %d\n" : "ALL PASSED\n", failures);
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
