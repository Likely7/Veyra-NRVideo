// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Settings -> Compare with original -> Slow-motion delay test: finds presses
// and screen responses in a phone slow-motion video and turns them into
// photon-camera.csv trials.
//
// The video is reduced, outside this file, to two small luma grids per camera
// frame: the INPUT region (a controller button, a mouse button, a press LED)
// and the SCREEN region (a patch of the monitor). Everything here works on
// those grids, so the detector is tested on synthetic sequences without a
// video, a decoder or Qt.
//
// A press is the first frame of a rise in "distance from rest" in the input
// region, where rest is the per-cell median over the whole clip (the button
// spends most of the clip at rest). A response is the first frame after the
// press whose frame-to-frame change in the screen region clearly exceeds what
// the screen region did during the 300 ms before the press. The delay is
// (response - press) / camera fps. Both edges are whole camera frames, so a
// single trial is good to +/- one camera frame (4.2 ms at 240 fps).
//
// Header only and standard C++ only, like VersionCompareReport.h.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace veyra::diagnostics::slowmo {

// One region over the whole clip: frames * cols * rows luma values, frame-major.
struct Track {
    int cols = 0;
    int rows = 0;
    std::vector<std::uint8_t> cells;

    std::size_t perFrame() const { return std::size_t(std::max(cols, 0)) * std::size_t(std::max(rows, 0)); }
    std::size_t frames() const { return perFrame() ? cells.size() / perFrame() : 0; }
    const std::uint8_t* frame(std::size_t index) const { return cells.data() + index * perFrame(); }
};

struct Params {
    double fps = 240.0;
    // A response later than this after its press is not looked for.
    double maxResponseMs = 600.0;
    // A press needs the input region at rest this long before it.
    double restMs = 40.0;
    // Two presses closer than this are one press (a double tap or a bounce).
    double minPressGapMs = 350.0;
    // How much screen activity before a press is "normal" for that trial.
    double preWindowMs = 300.0;
    // Thresholds in 8-bit luma levels: the larger of the floor and k robust
    // standard deviations (1.4826 * MAD) above the median.
    double inputK = 8.0;
    double inputFloor = 4.0;
    double screenK = 6.0;
    double screenFloor = 3.0;
    // A response must beat the largest pre-press screen change by this factor,
    // so normal game motion before the press is not taken for the response.
    double screenMotionFactor = 1.25;
};

enum class Outcome { Ok, NoResponse, SameFrame };

struct Trial {
    int press = -1;      // camera frame of the press onset
    int response = -1;   // camera frame of the first screen change, -1 if none
    double inputPeak = 0, inputThreshold = 0;
    double screenPeak = 0, screenThreshold = 0;
    Outcome outcome = Outcome::NoResponse;

    bool accepted() const { return outcome == Outcome::Ok; }
    int frames() const { return response >= 0 && press >= 0 ? response - press : -1; }
};

struct Analysis {
    std::vector<double> inputActivation;   // distance from rest, per frame
    std::vector<double> screenChange;      // change from the previous frame, per frame (0 for frame 0)
    double inputMedian = 0, inputHigh = 0, inputLow = 0;
    std::vector<Trial> trials;
    // Frames whose two regions are byte-identical to the previous frame. A clip
    // exported at a lower rate and padded back up has many.
    double duplicateFraction = 0;
};

inline double meanAbsDiff(const std::uint8_t* a, const std::uint8_t* b, std::size_t n) {
    if (n == 0) return 0;
    std::uint64_t sum = 0;
    for (std::size_t i = 0; i < n; ++i) sum += std::uint64_t(a[i] > b[i] ? a[i] - b[i] : b[i] - a[i]);
    return double(sum) / double(n);
}

inline double median(std::vector<double> values) {
    if (values.empty()) return 0;
    const auto mid = values.size() / 2;
    std::nth_element(values.begin(), values.begin() + std::ptrdiff_t(mid), values.end());
    const double upper = values[mid];
    if (values.size() % 2) return upper;
    const double lower = *std::max_element(values.begin(), values.begin() + std::ptrdiff_t(mid));
    return (lower + upper) / 2;
}

// Median absolute deviation scaled to a normal standard deviation.
inline double robustSigma(const std::vector<double>& values, double center) {
    std::vector<double> deviation;
    deviation.reserve(values.size());
    for (const double v : values) deviation.push_back(std::abs(v - center));
    return 1.4826 * median(std::move(deviation));
}

// Per-cell median over at most ~2000 evenly spaced frames.
inline std::vector<double> restReference(const Track& track) {
    const auto n = track.frames();
    const auto cells = track.perFrame();
    std::vector<double> rest(cells, 0);
    if (n == 0) return rest;
    const std::size_t step = std::max<std::size_t>(1, n / 2000);
    std::vector<double> column;
    for (std::size_t c = 0; c < cells; ++c) {
        column.clear();
        for (std::size_t f = 0; f < n; f += step) column.push_back(track.frame(f)[c]);
        rest[c] = median(column);
    }
    return rest;
}

inline std::vector<double> distanceFromRest(const Track& track, const std::vector<double>& rest) {
    const auto n = track.frames();
    const auto cells = track.perFrame();
    std::vector<double> out(n, 0);
    for (std::size_t f = 0; f < n; ++f) {
        const auto* p = track.frame(f);
        double sum = 0;
        for (std::size_t c = 0; c < cells; ++c) sum += std::abs(double(p[c]) - rest[c]);
        out[f] = cells ? sum / double(cells) : 0;
    }
    return out;
}

inline std::vector<double> frameChange(const Track& track) {
    const auto n = track.frames();
    std::vector<double> out(n, 0);
    for (std::size_t f = 1; f < n; ++f) out[f] = meanAbsDiff(track.frame(f), track.frame(f - 1), track.perFrame());
    return out;
}

inline int framesFor(double ms, double fps) { return std::max(1, int(std::lround(ms * fps / 1000.0))); }

// Press onsets in the input activation, with the thresholds used.
inline std::vector<Trial> findPresses(const std::vector<double>& activation, const Params& params, double& med, double& high, double& low) {
    med = median(activation);
    const double sigma = robustSigma(activation, med);
    high = med + std::max(params.inputFloor, params.inputK * sigma);
    low = med + 0.35 * (high - med);
    const int restFrames = framesFor(params.restMs, params.fps);
    const int gapFrames = framesFor(params.minPressGapMs, params.fps);
    std::vector<Trial> presses;
    int quiet = 0;              // consecutive frames below `low`
    int quietBeforeRise = 0;    // the quiet run that ended where the current rise began
    int riseStart = -1;         // first frame of the current run at or above `low`
    bool pressed = false;       // a press was taken from the current run
    int lastPress = -gapFrames;
    const int n = int(activation.size());
    for (int t = 0; t < n; ++t) {
        const double a = activation[std::size_t(t)];
        if (a < low) {
            ++quiet;
            riseStart = -1;
            pressed = false;
            continue;
        }
        if (riseStart < 0) {
            riseStart = t;
            // Frame 0 has no history: the clip must open at rest too.
            quietBeforeRise = quiet;
            quiet = 0;
        }
        if (!pressed && a >= high && quietBeforeRise >= restFrames && riseStart - lastPress >= gapFrames) {
            Trial trial;
            trial.press = riseStart;
            trial.inputThreshold = high;
            presses.push_back(trial);
            lastPress = riseStart;
            pressed = true;
        }
        if (pressed) presses.back().inputPeak = std::max(presses.back().inputPeak, a);
    }
    return presses;
}

inline Analysis analyze(const Track& input, const Track& screen, const Params& params) {
    Analysis out;
    const auto n = std::min(input.frames(), screen.frames());
    if (n < 3 || params.fps <= 0) return out;
    out.inputActivation = distanceFromRest(input, restReference(input));
    out.inputActivation.resize(n);
    out.screenChange = frameChange(screen);
    out.screenChange.resize(n);
    std::size_t duplicates = 0;
    for (std::size_t f = 1; f < n; ++f) {
        if (std::equal(input.frame(f), input.frame(f) + input.perFrame(), input.frame(f - 1))
            && std::equal(screen.frame(f), screen.frame(f) + screen.perFrame(), screen.frame(f - 1)))
            ++duplicates;
    }
    out.duplicateFraction = double(duplicates) / double(n - 1);

    out.trials = findPresses(out.inputActivation, params, out.inputMedian, out.inputHigh, out.inputLow);
    const int preFrames = framesFor(params.preWindowMs, params.fps);
    const int maxFrames = framesFor(params.maxResponseMs, params.fps);
    const auto& d = out.screenChange;
    for (std::size_t i = 0; i < out.trials.size(); ++i) {
        auto& trial = out.trials[i];
        const int p = trial.press;
        // The search stops at the next press: a later change could be its response.
        const int nextPress = i + 1 < out.trials.size() ? out.trials[i + 1].press : int(n);
        const int end = std::min({nextPress, p + maxFrames + 1, int(n)});
        // "Normal" screen activity: the frames just before the press (frame 0 has no change value).
        const int w0 = std::max(1, p - preFrames);
        std::vector<double> window(d.begin() + w0, d.begin() + std::max(w0, p));
        if (window.size() < 3) {
            // Too close to the start of the clip: fall back to the whole clip.
            window.assign(d.begin() + 1, d.end());
        }
        const double wMed = median(window);
        const double wSigma = robustSigma(window, wMed);
        const double wMax = window.empty() ? 0 : *std::max_element(window.begin(), window.end());
        const double strong = std::max({params.screenFloor, wMed + params.screenK * wSigma, params.screenMotionFactor * wMax});
        const double weak = std::min(strong, std::max({0.5 * params.screenFloor, wMed + 3.0 * wSigma, wMax}));
        trial.screenThreshold = strong;
        int hit = -1;
        for (int t = p; t < end; ++t) {
            if (d[std::size_t(t)] >= strong) {
                hit = t;
                break;
            }
        }
        if (hit < 0) {
            trial.outcome = Outcome::NoResponse;
            for (int t = p; t < end; ++t) trial.screenPeak = std::max(trial.screenPeak, d[std::size_t(t)]);
            continue;
        }
        // The first visible change may be partial (camera rolling shutter, panel
        // scanout): walk back over frames that still beat normal activity.
        int onset = hit;
        while (onset - 1 >= p && d[std::size_t(onset - 1)] > weak) --onset;
        for (int t = onset; t < std::min(end, hit + framesFor(50.0, params.fps)); ++t)
            trial.screenPeak = std::max(trial.screenPeak, d[std::size_t(t)]);
        trial.response = onset;
        trial.outcome = onset == p ? Outcome::SameFrame : Outcome::Ok;
    }
    return out;
}

inline double delayMs(int frames, double fps) { return fps > 0 && frames >= 0 ? double(frames) / fps * 1000.0 : 0.0; }

// One camera frame, the resolution of a single trial.
inline double frameMs(double fps) { return fps > 0 ? 1000.0 / fps : 0.0; }

// --- comparing two sides --------------------------------------------------

inline double medianOf(std::vector<double> values) { return median(std::move(values)); }

struct MedianDifference {
    double delta = 0;   // fork median minus original median
    double low = 0, high = 0;   // 95% bootstrap interval of the delta
    // The interval excludes zero and the delta is at least one camera frame.
    bool clear = false;
};

// Percentile bootstrap of the difference of medians. A fixed-seed xorshift so
// the page and the tests see the same interval for the same trials.
inline MedianDifference compareMedians(const std::vector<double>& original, const std::vector<double>& fork, double resolutionMs,
                                       int iterations = 4000) {
    MedianDifference out;
    if (original.empty() || fork.empty()) return out;
    out.delta = medianOf(fork) - medianOf(original);
    std::uint64_t state = 0x9E3779B97F4A7C15ull;
    const auto next = [&state](std::size_t bound) {
        state ^= state << 13;
        state ^= state >> 7;
        state ^= state << 17;
        return std::size_t(state % bound);
    };
    std::vector<double> deltas;
    deltas.reserve(std::size_t(iterations));
    std::vector<double> a(original.size()), b(fork.size());
    for (int i = 0; i < iterations; ++i) {
        for (auto& v : a) v = original[next(original.size())];
        for (auto& v : b) v = fork[next(fork.size())];
        deltas.push_back(medianOf(b) - medianOf(a));
    }
    std::sort(deltas.begin(), deltas.end());
    const auto at = [&](double q) { return deltas[std::size_t(std::clamp(q * double(deltas.size() - 1), 0.0, double(deltas.size() - 1)))]; };
    out.low = at(0.025);
    out.high = at(0.975);
    out.clear = (out.low > 0 || out.high < 0) && std::abs(out.delta) >= resolutionMs;
    return out;
}

// --- photon-camera.csv ------------------------------------------------------

// The first three columns are the harness format (collect-compare.ps1,
// host_compare.parse_phone_camera, VersionCompareReport readSide); readers look
// columns up by name, so the extra ones are informational. Only accepted trials
// are written: a rejected trial must not reach the comparison.
inline const char* photonCsvHeader() {
    return "trial,camera_fps,frames_from_marker_to_panel,delay_ms,method,video,press_frame,response_frame";
}

struct CsvTrial {
    double fps = 0;
    int frames = 0;
    std::string method;   // video-auto | video-adjusted | manual
    std::string video;    // file name only
    int press = -1, response = -1;
};

inline std::string csvField(const std::string& text) {
    if (text.find_first_of(",\"\r\n") == std::string::npos) return text;
    std::string out = "\"";
    for (const char c : text) {
        if (c == '"') out += "\"\"";
        else out += c;
    }
    return out + "\"";
}

inline std::string formatNumber(double value, int decimals) {
    const double scale = std::pow(10.0, decimals);
    std::string text = std::to_string(std::round(value * scale) / scale);
    if (text.find('.') != std::string::npos) {
        while (!text.empty() && text.back() == '0') text.pop_back();
        if (!text.empty() && text.back() == '.') text.pop_back();
    }
    return text;
}

inline std::string photonCsv(const std::vector<CsvTrial>& trials) {
    std::string out = photonCsvHeader();
    out += "\n";
    int index = 0;
    for (const auto& t : trials) {
        out += std::to_string(++index) + "," + formatNumber(t.fps, 3) + "," + std::to_string(t.frames) + "," + formatNumber(delayMs(t.frames, t.fps), 3) + ","
               + csvField(t.method) + "," + csvField(t.video) + "," + (t.press >= 0 ? std::to_string(t.press) : std::string()) + ","
               + (t.response >= 0 ? std::to_string(t.response) : std::string()) + "\n";
    }
    return out;
}

}  // namespace veyra::diagnostics::slowmo
