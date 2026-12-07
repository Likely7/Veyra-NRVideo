// SPDX-License-Identifier: GPL-3.0-only
// Settings -> Compare with original -> Slow-motion delay test: the press and
// response detector (SlowMoDelay.h) on synthetic camera sequences, and the
// photon-camera.csv it writes read back by the comparison (VersionCompareReport.h).
#include "veyra/diagnostics/SlowMoDelay.h"
#include "veyra/diagnostics/VersionCompareReport.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace sm = veyra::diagnostics::slowmo;
namespace vc = veyra::diagnostics::version_compare;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) {
        ++failures;
        std::printf("FAIL %s\n", what);
    }
}
bool near(double a, double b, double tolerance = 1e-6) { return std::abs(a - b) < tolerance; }

// Deterministic sensor noise.
struct Noise {
    std::uint32_t state = 12345;
    int operator()(int amplitude) {
        state = state * 1664525u + 1013904223u;
        return amplitude ? int((state >> 16) % std::uint32_t(2 * amplitude + 1)) - amplitude : 0;
    }
};

std::uint8_t clampLuma(int v) { return std::uint8_t(std::clamp(v, 0, 255)); }

// A clip: per frame, a base level for each region plus noise. `inputLevel` and
// `screenLevel` give the level of every cell in frame f; `screenCells` may
// override single cells (a partially updated frame).
struct Clip {
    int frames = 0;
    int cells = 8;   // cells x cells per region
    std::vector<int> input, screen;
    std::vector<double> screenFraction;   // share of screen cells at the new level (1 = all)
    std::vector<int> screenPrevious;      // level of the cells not yet updated
    int noise = 1;

    explicit Clip(int n, int inputRest = 50, int screenRest = 80)
        : frames(n), input(std::size_t(n), inputRest), screen(std::size_t(n), screenRest), screenFraction(std::size_t(n), 1.0),
          screenPrevious(std::size_t(n), screenRest) {}

    void press(int at, int hold, int level = 130) {
        for (int f = at; f < std::min(frames, at + hold); ++f) input[std::size_t(f)] = level;
    }
    // From `at` on, the screen shows `level` (a menu opening, a camera cut).
    void screenStep(int at, int level) {
        for (int f = at; f < frames; ++f) screen[std::size_t(f)] = level;
    }

    std::pair<sm::Track, sm::Track> tracks() const {
        sm::Track in, sc;
        in.cols = in.rows = sc.cols = sc.rows = cells;
        Noise rng;
        const int per = cells * cells;
        for (int f = 0; f < frames; ++f) {
            for (int c = 0; c < per; ++c) in.cells.push_back(clampLuma(input[std::size_t(f)] + rng(noise)));
            const int updated = int(std::lround(screenFraction[std::size_t(f)] * per));
            for (int c = 0; c < per; ++c) {
                const int level = c < updated ? screen[std::size_t(f)] : screenPrevious[std::size_t(f)];
                sc.cells.push_back(clampLuma(level + rng(noise)));
            }
        }
        return {in, sc};
    }
};

sm::Analysis run(const Clip& clip, double fps = 240.0) {
    const auto [in, sc] = clip.tracks();
    sm::Params params;
    params.fps = fps;
    return sm::analyze(in, sc, params);
}

void cleanPresses() {
    // A menu toggles: press at 200, 600, 1000; the screen flips 15 frames later each time.
    Clip clip(1400);
    int level = 80;
    for (const int at : {200, 600, 1000}) {
        clip.press(at, 30);
        level = level == 80 ? 170 : 80;
        clip.screenStep(at + 15, level);
    }
    const auto result = run(clip);
    check(result.trials.size() == 3, "three presses found");
    for (const auto& trial : result.trials) {
        check(trial.accepted(), "clean trial accepted");
        check(trial.frames() == 15, "clean trial is 15 camera frames");
    }
    check(result.trials.size() == 3 && result.trials[0].press == 200 && result.trials[1].press == 600 && result.trials[2].press == 1000,
          "press frames are the first changed frames");
    check(near(sm::delayMs(15, 240.0), 62.5), "15 frames at 240 fps is 62.5 ms");
    check(near(sm::frameMs(240.0), 1000.0 / 240.0), "one camera frame at 240 fps");
    check(result.duplicateFraction < 0.01, "a real 240 fps clip has no repeated frames");
}

void releaseIsNotAPress() {
    // Held for 0.5 s: the release (back to rest) is not a second press.
    Clip clip(900);
    clip.press(300, 120);
    clip.screenStep(320, 200);
    const auto result = run(clip);
    check(result.trials.size() == 1, "press and release make one trial");
    check(!result.trials.empty() && result.trials[0].frames() == 20, "held press measured from its onset");
}

void gradualPressOnset() {
    // The finger pushes over three camera frames; the onset is the first of them.
    Clip clip(800);
    clip.input[300] = 70;
    clip.input[301] = 95;
    clip.press(302, 30);
    clip.screenStep(330, 160);
    const auto result = run(clip);
    check(result.trials.size() == 1, "gradual press found once");
    check(!result.trials.empty() && result.trials[0].press == 300, "gradual press onset is the first frame of the rise");
    check(!result.trials.empty() && result.trials[0].frames() == 30, "gradual press delay counted from the onset");
}

void gameMotionBeforeTheResponse() {
    // 60 fps game motion filmed at 240 fps: the screen moves by 12 levels every
    // 4th camera frame. The response (a menu, 70 levels) must not be confused with it.
    Clip clip(1000);
    int level = 80;
    for (int f = 0; f < clip.frames; ++f) {
        if (f % 4 == 0) level = level == 80 ? 92 : 80;
        clip.screen[std::size_t(f)] = level;
        clip.screenPrevious[std::size_t(f)] = level;
    }
    clip.press(400, 30);
    for (int f = 425; f < clip.frames; ++f) {
        clip.screen[std::size_t(f)] = 170;
        clip.screenPrevious[std::size_t(f)] = 170;
    }
    const auto result = run(clip);
    check(result.trials.size() == 1, "one press with game motion");
    check(!result.trials.empty() && result.trials[0].accepted() && result.trials[0].frames() == 25,
          "response found past ordinary game motion");
}

void partialFirstFrame() {
    // Rolling shutter / scanout: the first changed camera frame shows half the
    // new picture. The response is that partial frame, not the full one after it.
    Clip clip(800);
    clip.press(300, 30);
    clip.screenStep(318, 170);
    clip.screenFraction[318] = 0.5;
    clip.screenPrevious[318] = 80;
    const auto result = run(clip);
    check(!result.trials.empty() && result.trials[0].frames() == 18, "partial first changed frame is the response");
}

void noResponseAndSameFrame() {
    Clip quiet(800);
    quiet.press(300, 30);
    const auto none = run(quiet);
    check(none.trials.size() == 1 && none.trials[0].outcome == sm::Outcome::NoResponse && !none.trials[0].accepted(),
          "a press with no screen change is rejected");

    // Camera shake: both regions jump in the same frame.
    Clip shake(800);
    shake.press(300, 30);
    shake.screenStep(300, 170);
    const auto same = run(shake);
    check(same.trials.size() == 1 && same.trials[0].outcome == sm::Outcome::SameFrame && !same.trials[0].accepted(),
          "a screen change in the press frame is rejected");
}

void responseSearchStopsAtNextPress() {
    // The first press gets no response before the second press; the change
    // after the second press belongs to the second press only.
    Clip clip(1200);
    clip.press(200, 20);
    clip.press(600, 20);
    clip.screenStep(612, 170);
    const auto result = run(clip);
    check(result.trials.size() == 2, "two presses");
    check(result.trials.size() == 2 && !result.trials[0].accepted(), "first press without its own response is rejected");
    check(result.trials.size() == 2 && result.trials[1].frames() == 12, "second press keeps its response");
}

void bounceIsOnePress() {
    // A bounce 20 ms after the press (back to rest for 2 frames) is not a second trial.
    Clip clip(800);
    clip.press(300, 10);
    clip.press(312, 20);
    clip.screenStep(330, 170);
    const auto result = run(clip);
    check(result.trials.size() == 1, "a bounce is one press");
}

void noisyClip() {
    // Heavier sensor noise (+/- 3 levels) still gives exact frames for a clear press.
    Clip clip(1400);
    clip.noise = 3;
    int level = 80;
    for (const int at : {250, 650, 1050}) {
        clip.press(at, 40, 120);
        level = level == 80 ? 150 : 80;
        clip.screenStep(at + 22, level);
    }
    const auto result = run(clip);
    int good = 0;
    for (const auto& trial : result.trials) good += trial.accepted() && trial.frames() == 22;
    check(result.trials.size() == 3 && good == 3, "noisy clip still exact");
}

void duplicatedFramesAreFlagged() {
    // A 30 fps export padded back to 240 fps repeats every frame 8 times.
    Clip clip(800);
    clip.press(304, 40);
    clip.screenStep(320, 170);
    auto [in, sc] = clip.tracks();
    const auto per = in.perFrame();
    for (std::size_t f = 0; f < in.frames(); ++f) {
        const std::size_t source = f - f % 8;
        std::copy(in.frame(source), in.frame(source) + per, in.cells.begin() + std::ptrdiff_t(f * per));
        std::copy(sc.frame(source), sc.frame(source) + per, sc.cells.begin() + std::ptrdiff_t(f * per));
    }
    sm::Params params;
    const auto result = sm::analyze(in, sc, params);
    check(result.duplicateFraction > 0.8, "repeated frames are counted");
}

void emptyInput() {
    sm::Track a, b;
    sm::Params params;
    const auto result = sm::analyze(a, b, params);
    check(result.trials.empty(), "an empty clip has no trials");
}

void medians() {
    const std::vector<double> original{100, 104, 96, 108, 100, 92, 104, 100, 96, 112};
    const std::vector<double> fork{80, 84, 76, 88, 80, 72, 84, 80, 76, 92};
    const auto faster = sm::compareMedians(original, fork, 4.17);
    check(near(faster.delta, -20.0), "median difference is fork minus original");
    check(faster.clear && faster.high < 0, "20 ms faster with tight trials is a clear difference");
    const auto same = sm::compareMedians(original, original, 4.17);
    check(!same.clear && same.low <= 0 && same.high >= 0, "the same trials are no clear difference");
    // One camera frame apart with overlapping spread: not claimed.
    const std::vector<double> shifted{102, 106, 98, 110, 102, 94, 106, 102, 98, 114};
    check(!sm::compareMedians(original, shifted, 4.17).clear, "a difference under one camera frame is not claimed");
    check(!sm::compareMedians({}, fork, 4.17).clear, "no trials, no claim");
}

void csvRoundTrip() {
    std::vector<sm::CsvTrial> trials{{240.0, 15, "video-auto", "IMG_0042.MOV", 200, 215},
                                     {240.0, 16, "video-adjusted", "clip, take 2.mp4", 600, 616},
                                     {120.0, 9, "manual", "", -1, -1}};
    const auto text = sm::photonCsv(trials);
    check(text.rfind("trial,camera_fps,frames_from_marker_to_panel,", 0) == 0, "harness columns come first");
    check(text.find("\"clip, take 2.mp4\"") != std::string::npos, "a comma in the file name is quoted");
    const auto csv = vc::parseCsv(text);
    check(csv.rows.size() == 3, "three rows written");
    vc::CollectionFiles files;
    files.phone = text;
    const auto side = vc::readSide(files);
    const auto& phone = side.series.at("phone_camera_click_to_photon_ms");
    check(phone.size() == 3 && near(phone[0], 62.5) && near(phone[1], 66.666667, 1e-5) && near(phone[2], 75.0),
          "the comparison reads the delays back");
    check(sm::photonCsv({}).find('\n') == sm::photonCsv({}).size() - 1, "no trials writes the header only");
}
}  // namespace

int main() {
    cleanPresses();
    releaseIsNotAPress();
    gradualPressOnset();
    gameMotionBeforeTheResponse();
    partialFirstFrame();
    noResponseAndSameFrame();
    responseSearchStopsAtNextPress();
    bounceIsOnePress();
    noisyClip();
    duplicatedFramesAreFlagged();
    emptyInput();
    medians();
    csvRoundTrip();
    if (failures) {
        std::printf("%d slow-motion delay check(s) failed\n", failures);
        return 1;
    }
    std::printf("slow-motion delay checks passed\n");
    return 0;
}
