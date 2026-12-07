// Unit tests for content peak detection.
//
// The module is pure arithmetic (histogram + percentile + IIR smoothing), so every expectation is computed by hand,
// independent of how the implementation is written. The reference is libplacebo / mpv hdr-compute-peak:
//   peak_percentile   - which histogram percentile counts as the peak
//   peak_smoothing_period - the first-order IIR smoothing period (frames)
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

#include "veyra/pipeline/ContentPeakDetect.h"

namespace {

int failures = 0;

void check(bool ok, const std::string& what) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str());
    if (!ok) ++failures;
}

void checkNear(double got, double want, double tol, const std::string& what) {
    if (std::abs(got - want) <= tol) {
        std::printf("PASS %s\n", what.c_str());
        return;
    }
    std::printf("FAIL %s (got %.3f want %.3f tol %.3f)\n", what.c_str(), got, want, tol);
    ++failures;
}

// Build a frame where every sample has the same luminance.
std::vector<double> flat(int n, double nits) { return std::vector<double>(size_t(n), nits); }

// --- 1) A uniform frame yields that luminance ---
void testFlatFrame() {
    using namespace veyra::pipeline;
    ContentPeakDetector d;
    auto samples = flat(kPeakDetectSamples, 200.0);
    const auto r = d.frame(samples.data(), int(samples.size()));
    check(r.valid, "flat frame: valid");
    check(r.samples == kPeakDetectSamples, "flat frame: every sample counted");
    // The PQ histogram has 256 bins; 200 nit lands in one bin, so the quantisation error is one bin width.
    checkNear(r.framePeakNits, 200.0, 20.0, "flat 200-nit frame: peak is about 200 nit");
    check(d.seeded(), "flat frame: detector becomes seeded");
}

// --- 2) Percentile: a few very bright samples must not dominate the peak ---
void testPercentileIgnoresOutliers() {
    using namespace veyra::pipeline;
    // 99% of samples at 100 nit, 1% at 4000 nit.
    // At percentile=100 the peak is pulled to 4000; at percentile=99 it should stay near 100.
    std::vector<double> samples(kPeakDetectSamples, 100.0);
    const int outliers = std::max(1, kPeakDetectSamples / 100);   // about 1%
    for (int i = 0; i < outliers; ++i) samples[size_t(i)] = 4000.0;

    ContentPeakSettings p100;
    p100.percentile = 100.0;
    ContentPeakDetector d100(p100);
    const auto r100 = d100.frame(samples.data(), int(samples.size()));
    check(r100.framePeakNits > 3000.0,
          "percentile 100: the 1% of very bright samples dominate the peak");

    ContentPeakSettings p99;
    p99.percentile = 99.0;
    ContentPeakDetector d99(p99);
    const auto r99 = d99.frame(samples.data(), int(samples.size()));
    check(r99.framePeakNits < 200.0,
          "percentile 99: the same outliers are ignored, peak stays near 100 nit");
    check(r99.framePeakNits < r100.framePeakNits,
          "lower percentile always yields a lower peak on the same frame");
}

// --- 3) Smoothing: a single jump does not take full effect at once ---
void testSmoothing() {
    using namespace veyra::pipeline;
    ContentPeakSettings s;
    s.percentile = 100.0;
    s.smoothingFrames = 20.0;
    // Disable the scene-change pass-through to observe pure IIR behaviour.
    // Disable the scene-change window (both bounds 0) to observe pure IIR behaviour.
    s.sceneThresholdLowPq = 0.0;
    s.sceneThresholdHighPq = 0.0;
    ContentPeakDetector d(s);

    auto low = flat(kPeakDetectSamples, 100.0);
    auto r1 = d.frame(low.data(), int(low.size()));
    checkNear(r1.smoothedPeakNits, 100.0, 15.0, "smoothing: first frame seeds the state");

    // Sudden jump to 400 nit: after the first frame it should move only 1/20.
    auto high = flat(kPeakDetectSamples, 400.0);
    auto r2 = d.frame(high.data(), int(high.size()));
    const double expected = 100.0 + (400.0 - 100.0) / 20.0;   // 115
    checkNear(r2.smoothedPeakNits, expected, 25.0,
              "smoothing: one frame moves only 1/20 of the way (about 115 nit)");
    check(r2.smoothedPeakNits < r2.framePeakNits,
          "smoothing: the smoothed value lags the measured frame peak");

    // Feeding 100 frames in a row should converge near 400.
    for (int i = 0; i < 100; ++i) r2 = d.frame(high.data(), int(high.size()));
    checkNear(r2.smoothedPeakNits, 400.0, 40.0,
              "smoothing: a steady 400-nit scene converges to about 400 nit");
}

// --- 4) Scene-change pass-through (no lag) ---
void testSceneChange() {
    using namespace veyra::pipeline;
    ContentPeakSettings s;
    s.percentile = 100.0;
    s.smoothingFrames = 20.0;
    // Default window is 1%..3% PQ. The PQ gap from 100 to 500 nit is far above 3%, so it should fully bypass.
    ContentPeakDetector d(s);

    auto low = flat(kPeakDetectSamples, 100.0);
    d.frame(low.data(), int(low.size()));

    auto high = flat(kPeakDetectSamples, 500.0);
    const auto r = d.frame(high.data(), int(high.size()));
    checkNear(r.smoothedPeakNits, 500.0, 60.0,
              "scene change: a jump far beyond 3% PQ bypasses smoothing entirely");
}

// --- 4b) The scene window ramps; it is not a hard threshold ---
//
// libplacebo says explicitly "rather than a single hard cutoff ... we gradually disable it
// over a small window", because a hard threshold causes discontinuities on fades. This pins the ramp:
// PQ gaps below low are fully smoothed, above high fully bypassed, and partly bypassed in between.
void testSceneWindowIsGradual() {
    using namespace veyra::pipeline;
    // Three probes, with PQ gaps below 1%, inside the window, and above 3%.
    // Build luminance directly from PQ to avoid inverse-conversion error.
    const auto nitsAtPq = [](double pq) {
        constexpr double m1 = 0.1593017578125, m2 = 78.84375;
        constexpr double c1 = 0.8359375, c2 = 18.8515625, c3 = 18.6875;
        const double p = std::pow(pq, 1.0 / m2);
        const double num = std::max(p - c1, 0.0);
        const double den = c2 - c3 * p;
        return den > 0.0 ? 10000.0 * std::pow(num / den, 1.0 / m1) : 0.0;
    };

    const auto measure = [&](double deltaPq) {
        ContentPeakSettings s;
        s.percentile = 100.0;
        s.smoothingFrames = 20.0;
        s.sceneThresholdLowPq = 0.01;
        s.sceneThresholdHighPq = 0.03;
        ContentPeakDetector d(s);
        // Start fixed at PQ 0.60
        auto a = flat(kPeakDetectSamples, nitsAtPq(0.60));
        d.frame(a.data(), int(a.size()));
        // Target: deltaPq higher in PQ
        auto b = flat(kPeakDetectSamples, nitsAtPq(0.60 + deltaPq));
        return d.frame(b.data(), int(b.size()));
    };

    // Judge by the bypass ratio rather than absolute lag: the three probes jump by different amounts,
    // so absolute values are not comparable. ratio = fraction actually moved / fraction a fully smoothed step moves:
    //   ratio ~ 1 -> fully smoothed, no bypass
    //   ratio > 1 -> some bypass (moves faster)
    // Compare directly how much of the gap this frame covered, relative to the luminance at the 0.60 PQ start.
    const auto ratioOf = [&](const ContentPeakResult& r) {
        // One pure IIR frame should move 1/20 = 0.05; the fraction moved divided by 0.05 is the bypass amount.
        const double startNits = nitsAtPq(0.60);
        const double span = r.framePeakNits - startNits;
        if (std::abs(span) < 1e-9) return 1.0;
        const double moved = r.smoothedPeakNits - startNits;
        return (moved / span) / 0.05;
    };

    // Three probes: below the window (0.5% PQ), inside (2% PQ), above (5% PQ).
    // Build this frame's luminance from the PQ gap with nitsAtPq to avoid inverse-conversion error.
    const auto below = measure(0.005);
    const auto mid   = measure(0.020);
    const auto above = measure(0.050);

    const auto belowRatio = ratioOf(below);
    const auto midRatio = ratioOf(mid);
    const auto aboveRatio = ratioOf(above);

    check(belowRatio < 1.5,
          "scene window: below the low threshold the filter is not bypassed (ratio near 1)");
    check(midRatio > belowRatio && midRatio < aboveRatio,
          "scene window: a delta inside the window lands strictly between no bypass and full bypass");
    check(aboveRatio > 10.0,
          "scene window: beyond the high threshold the filter is fully bypassed (ratio >> 1)");
}

// --- 4c) black_cutoff is in PQ, not nits ---
void testBlackCutoffIsPq() {
    using namespace veyra::pipeline;
    // The default 1% PQ cutoff is about 0.002 nit, so a 1-nit sample must still count.
    ContentPeakSettings s;
    s.percentile = 100.0;
    s.smoothingFrames = 20.0;
    s.sceneThresholdLowPq = 0.0;
    s.sceneThresholdHighPq = 0.0;
    ContentPeakDetector d(s);
    auto dim = flat(kPeakDetectSamples, 1.0);
    const auto r = d.frame(dim.data(), int(dim.size()));
    check(r.samples == kPeakDetectSamples,
          "black cutoff: 1-nit samples survive the default 1% PQ cutoff");
    checkNear(r.framePeakNits, 1.0, 1.0,
              "black cutoff: a 1-nit scene reports about 1 nit");

    // Samples clearly below 1% PQ must be excluded. PQ 0.005 is about 0.0005 nit.
    ContentPeakDetector d2(s);
    auto veryDim = flat(kPeakDetectSamples, 0.0005);
    const auto r2 = d2.frame(veryDim.data(), int(veryDim.size()));
    check(r2.samples == 0, "black cutoff: samples below 1% PQ are excluded");
}

// --- 5) Black frames and black bars ---
void testBlackFrames() {
    using namespace veyra::pipeline;
    ContentPeakDetector d;
    auto black = flat(kPeakDetectSamples, 0.0);
    const auto r = d.frame(black.data(), int(black.size()));
    check(r.valid, "black frame: reported as valid");
    check(r.samples == 0, "black frame: no sample survives the black cutoff");
    checkNear(r.framePeakNits, 0.0, 1e-9, "black frame: frame peak is zero");
    // Key point: an all-black frame must not drag down established smoothing, or dark scenes collapse the curve.
    auto mid = flat(kPeakDetectSamples, 200.0);
    d.frame(mid.data(), int(mid.size()));
    const double before = d.frame(mid.data(), int(mid.size())).smoothedPeakNits;
    d.frame(black.data(), int(black.size()));
    const auto afterBlack = d.frame(mid.data(), int(mid.size()));
    checkNear(afterBlack.smoothedPeakNits, before, 5.0,
              "black frame does not drag the smoothed peak down");
}

// --- 6) Reset ---
void testReset() {
    using namespace veyra::pipeline;
    ContentPeakDetector d;
    auto mid = flat(kPeakDetectSamples, 200.0);
    d.frame(mid.data(), int(mid.size()));
    check(d.seeded(), "reset: detector is seeded before reset");
    d.reset();
    check(!d.seeded(), "reset: seeded flag cleared");
    auto low = flat(kPeakDetectSamples, 80.0);
    const auto r = d.frame(low.data(), int(low.size()));
    checkNear(r.smoothedPeakNits, 80.0, 15.0,
              "reset: the next frame seeds fresh instead of easing from the old value");
}

// --- 7) Input guards ---
void testMalformed() {
    using namespace veyra::pipeline;
    ContentPeakDetector d;
    check(!d.frame(nullptr, 0).valid, "null input: invalid");
    check(!d.frame(nullptr, 100).valid, "null input with a count: invalid");
    std::vector<double> zeros(100, 0.0);
    check(!d.frame(zeros.data(), 0).valid, "zero count: invalid");

    // NaN / inf samples must be skipped and must not pollute the histogram.
    std::vector<double> mixed(kPeakDetectSamples, 200.0);
    mixed[0] = std::nan("");
    mixed[1] = std::numeric_limits<double>::infinity();
    const auto r = d.frame(mixed.data(), int(mixed.size()));
    check(r.valid, "NaN/inf samples: frame still valid");
    check(r.samples < kPeakDetectSamples, "NaN/inf samples: excluded from the histogram");
    checkNear(r.framePeakNits, 200.0, 20.0, "NaN/inf samples: peak unaffected");
}

// --- 8) Realistic shape: gradient + highlight ---
void testRealisticFrame() {
    using namespace veyra::pipeline;
    // Simulate a real scene: most of the picture at 20-120 nit, midtones at 300, a small highlight at 900.
    std::vector<double> samples(kPeakDetectSamples);
    for (int i = 0; i < kPeakDetectSamples; ++i) {
        const double t = double(i) / double(kPeakDetectSamples - 1);
        samples[size_t(i)] = 20.0 + t * 100.0;          // 20..120
    }
    // Midtone region
    for (int i = 1000; i < 1300; ++i) samples[size_t(i)] = 300.0;
    // Highlight block: 35 samples = 1.52% of 2304
    for (int i = 2000; i < 2035; ++i) samples[size_t(i)] = 900.0;

    // First set the percentile to exclude 1.52%: 98.0% means ignoring the brightest 2%.
    // These numbers are computed, not tuned:
    //   35 / 2304 = 1.52%, so excluding it needs a percentile <= 100 - 1.52 = 98.48%
    ContentPeakSettings s;
    s.percentile = 98.0;
    s.smoothingFrames = 20.0;
    s.sceneThresholdLowPq = 0.0;
    s.sceneThresholdHighPq = 0.0;
    ContentPeakDetector d(s);
    const auto r = d.frame(samples.data(), int(samples.size()));
    check(r.valid, "realistic frame: valid");
    check(r.framePeakNits > 120.0,
          "realistic frame: peak is above the flat gradient (the midtones count)");
    check(r.framePeakNits < 500.0,
          "realistic frame: a 1.52% specular patch is excluded at the 98th percentile");

    // Same frame with the percentile raised to 99.5%: the highlight should now dominate the peak, which is the point of the parameter.
    ContentPeakSettings high;
    high.percentile = 99.5;
    high.smoothingFrames = 20.0;
    ContentPeakDetector dHigh(high);
    const auto rHigh = dHigh.frame(samples.data(), int(samples.size()));
    check(rHigh.framePeakNits > 800.0,
          "realistic frame: at the 99.5th percentile the same patch IS the peak");
}

} // namespace

int main() {
    testFlatFrame();
    testPercentileIgnoresOutliers();
    testSmoothing();
    testSceneChange();
    testSceneWindowIsGradual();
    testBlackCutoffIsPq();
    testBlackFrames();
    testReset();
    testMalformed();
    testRealisticFrame();

    if (failures == 0) {
        std::printf("ALL_PASSED\n");
        return 0;
    }
    std::printf("FAILED (%d failure%s)\n", failures, failures == 1 ? "" : "s");
    return 1;
}
