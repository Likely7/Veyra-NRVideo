#pragma once
// Content peak detection: estimate from each frame's luminance distribution
// how bright the scene actually is.
//
// Why it is needed
// ----------------
// "Display peak" answers how bright this screen can get; the user sets it once.
// Content can sit far below it: tone mapping a 100-nit dark scene for a 446-nit
// screen never triggers highlight compression. libplacebo / mpv therefore keep
// the two apart:
//
//   * display peak  - a static value from the user/EDID (displayPeakNits here)
//   * content peak  - a dynamic value measured per frame (this file)
//
// mpv's matching option is hdr-compute-peak=yes, with three parameters
// (libplacebo's peak_percentile / peak_smoothing_period / scene_threshold_*):
//
//   * peak_percentile (default 100 = brightest pixel)
//       The luminance-histogram percentile. At 100 a single glaring isolated
//       highlight pins the whole frame's peak; a slightly lower value ignores
//       such points and makes better use of the dynamic range.
//   * peak_smoothing_period (default 20 frames)
//       First-order IIR smoothing that removes frame-to-frame jitter. Without it
//       the picture "breathes" or flickers.
//   * allow_delayed_peak
//       Lets the current frame reuse the previous result (one less pass); not
//       implemented here.
//
// This file is pure arithmetic and touches neither the GPU nor the player: the
// caller feeds one frame of luminance samples (the 64x36 grid from the
// HdrCurveCoverage probe) and gets back the smoothed scene peak.
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace veyra::pipeline {

// The probe sampling grid: matches the 64x36 grid in shaders/HdrCurveCoverage.hlsl.
inline constexpr int kPeakDetectColumns = 64;
inline constexpr int kPeakDetectRows = 36;
inline constexpr int kPeakDetectSamples = kPeakDetectColumns * kPeakDetectRows;

inline constexpr int kPeakHistogramBins = 256;

struct ContentPeakSettings {
    // Which histogram percentile counts as the "scene peak". 100 = brightest sample.
    //
    // This follows libplacebo's peak_percentile (the probe here is modelled on its
    // peak_detect). Its two presets:
    //   default       100.0
    //   high_quality   99.995   <- described upstream as "very conservative"
    //
    // But 99.995 is meant for a **full-frame pixel histogram** (millions of pixels,
    // where 0.005% is still hundreds of pixels). This probe takes only
    // 64x36 = 2304 samples, so copying it directly means nothing:
    //
    //   2304 * (1 - 0.99995) = 0.115 samples  ->  excludes 0, same as 100
    //
    // So convert by equivalent exclusion: pick the percentile that **actually
    // excludes the brightest sample**. The bounds are computed:
    //
    //   exclude 1 -> percentile <= 99.9566
    //   exclude 2 -> percentile <= 99.9132
    //   exclude 3 -> percentile <= 99.8698
    //
    // 99.95 is one step more conservative than the default (100) without being as
    // aggressive as the 99.0 tried earlier. libplacebo warns explicitly about low
    // values: "Setting this too low will cause clipping of very bright details".
    // At 2304 samples 99.0 cuts 23 samples (1%), which no longer ignores isolated
    // highlights but changes what the scene peak means.
    double percentile = 99.95;
    // Smoothing period in frames (1/cutoff); matches libplacebo's peak_smoothing_period default of 20.0.
    double smoothingFrames = 20.0;
    // Black cutoff in PQ (0..1); matches libplacebo's black_cutoff default of 1% PQ.
    // The unit is a **PQ percentage**, not nits: PQ 0.01 is about 0.002 nit.
    // An earlier version used 0.05 nit, which had the wrong unit and was far stricter.
    double blackCutoffPq = 0.01;
    // Scene-change ramp window in PQ; matches libplacebo's
    // scene_threshold_low / scene_threshold_high defaults of 1.0 / 3.0 (1% and 3% PQ).
    //
    // libplacebo: "rather than a single hard cutoff, which would lead to weird
    // discontinuities on fades, we gradually disable it over a small window".
    // An earlier version jumped hard when the values differed by more than 2x,
    // exactly the approach that causes discontinuities on fades.
    double sceneThresholdLowPq = 0.01;
    double sceneThresholdHighPq = 0.03;
};

// The detection result for one frame.
struct ContentPeakResult {
    bool valid = false;
    // This frame's unsmoothed peak (nits).
    double framePeakNits = 0.0;
    // The smoothed peak (nits); this is the value callers should use.
    double smoothedPeakNits = 0.0;
    // Number of valid samples counted.
    int samples = 0;
};

// Bins one frame of luminance samples into a PQ histogram, then takes the
// requested percentile.
//
// The histogram uses PQ rather than linear nits: vision and tone mapping are
// perceptual, and in linear space a few very bright pixels fill the whole tail
// of the range, making percentiles meaningless. The PQ distribution is closer to
// perceived brightness.
class ContentPeakDetector {
public:
    explicit ContentPeakDetector(ContentPeakSettings settings = {})
        : settings_(settings) {}

    const ContentPeakSettings& settings() const { return settings_; }

    void setSettings(const ContentPeakSettings& s) {
        settings_ = s;
        // Settings changed: the old smoothing state no longer matches the new percentile, so start over.
        seeded_ = false;
    }

    // Reset (call after a source change, an HDR mode switch or a seek, or the old scene pollutes the new one).
    void reset() {
        seeded_ = false;
        smoothedNits_ = 0.0;
    }

    bool seeded() const { return seeded_; }

    // Feeds one frame of luminance samples (nits). `count` may differ from
    // kPeakDetectSamples because the probe skips samples for some geometries.
    // Returns this frame's peak and the smoothed peak.
    ContentPeakResult frame(double* nits, int count) {
        ContentPeakResult out;
        if (nits == nullptr || count <= 0) return out;

        // 1) Build the PQ histogram. Samples below black are skipped: they carry
        //    no highlight information, and black bars would put the percentile at a
        //    meaningless low value.
        //
        //    The cutoff is in PQ rather than nits (matching libplacebo's
        //    black_cutoff). PQ also saves a conversion, since samples are converted
        //    to PQ for binning anyway.
        int bins[kPeakHistogramBins]{};
        int total = 0;
        const double cutoffPq = std::max(0.0, settings_.blackCutoffPq);
        for (int i = 0; i < count; ++i) {
            const double v = nits[i];
            if (!std::isfinite(v) || v <= 0.0) continue;
            const double pq = nitsToPqInternal(v);
            if (pq < cutoffPq) continue;
            int bin = int(std::lround(pq * (kPeakHistogramBins - 1)));
            bin = std::clamp(bin, 0, kPeakHistogramBins - 1);
            ++bins[bin];
            ++total;
        }
        out.samples = total;
        if (total == 0) {
            // All-black frame: the peak is black. Leave the smoothed value alone so dark frames do not drag it down.
            out.valid = true;
            out.framePeakNits = 0.0;
            out.smoothedPeakNits = seeded_ ? smoothedNits_ : 0.0;
            return out;
        }

        // 2) Find the percentile. percentile=100 takes the last non-empty bin.
        const double want = std::clamp(settings_.percentile, 0.0, 100.0) / 100.0;
        const int target = std::max(1, int(std::ceil(want * double(total))));
        int seen = 0;
        int chosen = kPeakHistogramBins - 1;
        for (int b = 0; b < kPeakHistogramBins; ++b) {
            seen += bins[b];
            if (seen >= target) { chosen = b; break; }
        }
        // Map the bin centre back to PQ, then to nits.
        const double pq = double(chosen) / double(kPeakHistogramBins - 1);
        out.framePeakNits = pqToNitsInternal(pq);
        out.valid = true;

        // 3) First-order IIR smoothing, bypassed **gradually** on scene changes.
        //
        // Matches libplacebo's scene_threshold_low / high (defaults 1% / 3% PQ):
        //
        //   "In order to avoid reacting sluggishly on scene changes as a result of
        //    the low-pass filter, we disable it when the difference between the
        //    current frame brightness and the average frame brightness exceeds a
        //    given threshold difference. But rather than a single hard cutoff,
        //    which would lead to weird discontinuities on fades, we gradually
        //    disable it over a small window of brightness ranges."
        //
        // An earlier version jumped hard when the new/old peak ratio exceeded 2x.
        // That is the hard cutoff libplacebo describes: during a fade, crossing
        // the threshold once makes the whole frame jump, which looks like a flash.
        // Now differences below low are fully smoothed, differences above high fully
        // bypass, and the range between ramps linearly.
        const double period = std::max(settings_.smoothingFrames, 1.0);
        if (!seeded_) {
            smoothedNits_ = out.framePeakNits;
            seeded_ = true;
        } else {
            // The difference is measured in PQ (brightness is perceptual): the PQ distance between this frame and the smoothed value.
            const double deltaPq = std::abs(
                nitsToPqInternal(out.framePeakNits) - nitsToPqInternal(smoothedNits_));
            const double low = std::max(0.0, settings_.sceneThresholdLowPq);
            const double high = std::max(low, settings_.sceneThresholdHighPq);
            // bypass: 0 = fully smoothed, 1 = fully bypassed (follow immediately).
            double bypass = 0.0;
            if (high > 0.0) {
                if (high > low)
                    bypass = std::clamp((deltaPq - low) / (high - low), 0.0, 1.0);
                else if (deltaPq >= high)
                    bypass = 1.0;   // zero-width window: degrades to a hard threshold
            }
            // low == high == 0 disables the scene bypass (libplacebo: "Setting
            // either one of these to 0.0 disables this logic"). An earlier version
            // missed this check, so 0 took the always-true `deltaPq >= 0` branch,
            // bypassing every frame and disabling smoothing entirely; that is why
            // three smoothing assertions failed after the first build.
            // Bypass shrinks the effective period towards 1 frame so the result
            // moves continuously from smoothed to pass-through instead of
            // switching abruptly at a threshold.
            const double effectivePeriod = period + (1.0 - period) * bypass;
            smoothedNits_ += (out.framePeakNits - smoothedNits_) / effectivePeriod;
        }
        out.smoothedPeakNits = smoothedNits_;
        return out;
    }

private:
    // ST 2084 conversion. Kept here instead of including PqTransfer.h so this file
    // depends only on the standard library and the unit test need not pull in the
    // whole pipeline headers.
    static double nitsToPqInternal(double nits) {
        if (!(nits > 0.0)) return 0.0;
        constexpr double m1 = 0.1593017578125, m2 = 78.84375;
        constexpr double c1 = 0.8359375, c2 = 18.8515625, c3 = 18.6875;
        const double l = std::min(nits / 10000.0, 1.0);
        const double lm = std::pow(l, m1);
        return std::pow((c1 + c2 * lm) / (1.0 + c3 * lm), m2);
    }

    static double pqToNitsInternal(double pq) {
        if (!(pq > 0.0)) return 0.0;
        constexpr double m1 = 0.1593017578125, m2 = 78.84375;
        constexpr double c1 = 0.8359375, c2 = 18.8515625, c3 = 18.6875;
        const double p = std::pow(pq, 1.0 / m2);
        const double num = std::max(p - c1, 0.0);
        const double den = c2 - c3 * p;
        if (den <= 0.0) return 0.0;
        return 10000.0 * std::pow(num / den, 1.0 / m1);
    }

    ContentPeakSettings settings_{};
    bool seeded_ = false;
    double smoothedNits_ = 0.0;
};

} // namespace veyra::pipeline
