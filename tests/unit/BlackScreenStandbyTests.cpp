// Unit tests for BlackScreenStandby pixel samplers and standby state machine.
#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

#include "veyra/engine/BlackScreenStandby.h"

namespace {

int failures = 0;

void check(bool ok, const std::string& what) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str());
    if (!ok) ++failures;
}

void testLuma8Classification() {
    using namespace veyra::engine;
    const uint32_t w = 320, h = 180;

    // 1) Limited-range pure black (Y=16) with slight HDMI noise (16..18).
    std::vector<uint8_t> black(w * h, 16);
    for (size_t i = 0; i < black.size(); i += 17) black[i] = 18;
    const auto sBlack = sampleBlackLuma8(black.data(), ptrdiff_t(w), w, h, false);
    check(sBlack.known && sBlack.isBlack, "limited-range Y=16..18 is classified as black");

    // 2) Full-range black (Y=0..2).
    std::vector<uint8_t> fullBlack(w * h, 0);
    for (size_t i = 0; i < fullBlack.size(); i += 13) fullBlack[i] = 2;
    const auto sFull = sampleBlackLuma8(fullBlack.data(), ptrdiff_t(w), w, h, true);
    check(sFull.known && sFull.isBlack, "full-range Y=0..2 is classified as black");

    // 3) Uniform dark grey (Y=22 in limited range -> above=6 everywhere, mean=6.0 > 2.5).
    std::vector<uint8_t> darkGrey(w * h, 22);
    const auto sGrey = sampleBlackLuma8(darkGrey.data(), ptrdiff_t(w), w, h, false);
    check(sGrey.known && !sGrey.isBlack, "uniform dark grey (above=6) is not classified as black");

    // 4) Small bright loading icon / HUD element on an otherwise black screen.
    std::vector<uint8_t> hud(w * h, 16);
    for (uint32_t y = 140; y < 170; ++y)
        for (uint32_t x = 260; x < 300; ++x)
            hud[y * w + x] = 220;
    const auto sHud = sampleBlackLuma8(hud.data(), ptrdiff_t(w), w, h, false);
    check(sHud.known && !sHud.isBlack, "small bright HUD icon on black screen is non-black");
}

void testP010AndRgbAndPacked422() {
    using namespace veyra::engine;
    const uint32_t w = 64, h = 36;

    // P010 limited black: 10-bit code 64 shifted left by 6 -> 4096 (MSB byte = 16).
    std::vector<uint8_t> p010Black(w * h * 2, 0);
    for (size_t i = 0; i < w * h; ++i) {
        const uint16_t v = uint16_t(64u << 6);
        p010Black[i * 2] = uint8_t(v & 0xFFu);
        p010Black[i * 2 + 1] = uint8_t(v >> 8);
    }
    const auto spBlack = sampleBlackLuma16Msb(p010Black.data(), ptrdiff_t(w * 2), w, h, false);
    check(spBlack.known && spBlack.isBlack, "P010 limited black (64<<6) is classified as black");

    // Visible HDR content (~1 nit PQ -> 10-bit ~195 -> MSB ~48).
    auto p010Lit = p010Black;
    for (uint32_t y = 10; y < 20; ++y) {
        for (uint32_t x = 10; x < 20; ++x) {
            const uint16_t v = uint16_t(195u << 6);
            p010Lit[(y * w + x) * 2] = uint8_t(v & 0xFFu);
            p010Lit[(y * w + x) * 2 + 1] = uint8_t(v >> 8);
        }
    }
    const auto spLit = sampleBlackLuma16Msb(p010Lit.data(), ptrdiff_t(w * 2), w, h, false);
    check(spLit.known && !spLit.isBlack, "P010 dim 1-nit HDR patch is non-black");

    // RGB dark saturated blue (B=40, G=0, R=0) must NOT be treated as black.
    std::vector<uint8_t> rgbBlue(w * h * 4, 0);
    for (size_t i = 0; i < w * h; ++i) rgbBlue[i * 4] = 40;
    const auto sRgbBlue = sampleBlackRgb8(rgbBlue.data(), ptrdiff_t(w * 4), w, h, 4u);
    check(sRgbBlue.known && !sRgbBlue.isBlack, "BGRA dark saturated blue is non-black");

    // YUY2 limited black (Y=16, U=128, V=128) vs dark blue no-signal screen (Y=18, U=230, V=110).
    std::vector<uint8_t> yuy2Black(w * h * 2, 0);
    for (size_t i = 0; i < w * h * 2; i += 4) {
        yuy2Black[i] = 16; yuy2Black[i + 1] = 128; yuy2Black[i + 2] = 16; yuy2Black[i + 3] = 128;
    }
    const auto syBlack = sampleBlackPacked422(yuy2Black.data(), ptrdiff_t(w * 2), w, h, 0u, false);
    check(syBlack.known && syBlack.isBlack, "YUY2 limited black is classified as black");

    std::vector<uint8_t> yuy2Blue = yuy2Black;
    for (size_t i = 0; i < w * h * 2; i += 4) {
        yuy2Blue[i] = 18; yuy2Blue[i + 1] = 230; yuy2Blue[i + 2] = 18; yuy2Blue[i + 3] = 110;
    }
    const auto syBlue = sampleBlackPacked422(yuy2Blue.data(), ptrdiff_t(w * 2), w, h, 0u, false);
    check(syBlue.known && !syBlue.isBlack, "YUY2 dark blue screen is rejected by chroma check");
}

void testStateMachine() {
    using namespace veyra::engine;
    using Clock = BlackScreenStandbyState::Clock;
    using T = BlackScreenStandbyState::Transition;

    const auto t0 = Clock::now();
    const BlackScreenSample black{true, true, 0, 0.0, 0, 768};
    const BlackScreenSample lit{true, false, 120, 40.0, 300, 768};

    // 1) Default config is disabled and muteAudio=true, delay=10s.
    BlackScreenStandbyConfig def;
    check(!def.enabled && def.delaySeconds == 10 && def.muteAudio, "default config matches spec (OFF, 10s, muteAudio=ON)");

    BlackScreenStandbyState st;
    check(st.observe(t0, black, def, true) == T::None && !st.standby(), "disabled config never enters standby at t0");
    check(st.observe(t0 + std::chrono::seconds(60), black, def, true) == T::None && !st.standby(),
          "disabled config never enters standby after 60s");

    // 2) Enabled with 10s delay: enters standby at >= 10s, not before.
    BlackScreenStandbyConfig cfg{true, 10, true};
    check(st.observe(t0, black, cfg, true) == T::None && st.blackDetected() && !st.standby(),
          "first black frame starts countdown");
    check(st.observe(t0 + std::chrono::milliseconds(9500), black, cfg, true) == T::None && !st.standby(),
          "9.5s black does not yet enter standby");
    check(st.observe(t0 + std::chrono::seconds(10), black, cfg, true) == T::EnteredStandby && st.standby(),
          "10s continuous black enters standby");
    check(st.observe(t0 + std::chrono::seconds(15), black, cfg, true) == T::None && st.standby(),
          "continued black stays in standby without re-firing transition");

    // 3) First non-black frame immediately resumes.
    check(st.observe(t0 + std::chrono::seconds(16), lit, cfg, true) == T::Resumed && !st.standby() && !st.blackDetected(),
          "first non-black frame resumes immediately");

    // 4) Brief non-black flash resets the countdown.
    const auto t1 = t0 + std::chrono::seconds(20);
    st.observe(t1, black, cfg, true);
    st.observe(t1 + std::chrono::seconds(8), lit, cfg, true);
    check(!st.blackDetected(), "non-black frame clears black countdown");
    st.observe(t1 + std::chrono::seconds(9), black, cfg, true);
    check(st.observe(t1 + std::chrono::seconds(18), black, cfg, true) == T::None && !st.standby(),
          "9s after new black start is still active");
    check(st.observe(t1 + std::chrono::seconds(19), black, cfg, true) == T::EnteredStandby && st.standby(),
          "10s after new black start enters standby");

    // 5) Disabling feature while in standby immediately resumes.
    BlackScreenStandbyConfig offCfg = cfg;
    offCfg.enabled = false;
    check(st.tick(t1 + std::chrono::seconds(20), offCfg, true) == T::Resumed && !st.standby(),
          "disabling feature while in standby resumes immediately");

    // 6) Black frames followed by Waiting (no new frames) still enter standby via tick().
    const auto t2 = t1 + std::chrono::seconds(30);
    st.observe(t2, black, cfg, true);
    check(st.tick(t2 + std::chrono::seconds(10), cfg, true) == T::EnteredStandby && st.standby(),
          "black countdown completes via tick() when source stops sending frames");

    // 7) Becoming ineligible (e.g. manual pause or active recording/diagnostics) exits standby cleanly.
    check(st.tick(t2 + std::chrono::seconds(11), cfg, false) == T::Resumed && !st.standby(),
          "canActivate=false exits standby");

    // 8) Becoming ineligible mid-countdown cancels the countdown and restarts cleanly later.
    const auto t3 = t2 + std::chrono::seconds(20);
    st.observe(t3, black, cfg, true);
    check(st.blackDetected() && !st.standby(), "black countdown started");
    check(st.tick(t3 + std::chrono::seconds(7), cfg, false) == T::None && !st.blackDetected() && !st.standby(),
          "canActivate=false mid-countdown clears black timer without entering standby");
    st.observe(t3 + std::chrono::seconds(8), black, cfg, true);
    check(st.tick(t3 + std::chrono::seconds(17), cfg, true) == T::None && !st.standby(),
          "fresh countdown does not carry over pre-guard elapsed time");
    check(st.tick(t3 + std::chrono::seconds(18), cfg, true) == T::EnteredStandby && st.standby(),
          "fresh countdown enters standby after full delay");
}

} // namespace

int main() {
    testLuma8Classification();
    testP010AndRgbAndPacked422();
    testStateMachine();
    if (failures > 0) {
        std::printf("FAILED (%d failures)\n", failures);
        return 1;
    }
    std::printf("ALL PASSED\n");
    return 0;
}
