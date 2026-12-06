#pragma once
// CM v2.9 / v4.0 creates the trim operator and the retention table r(u) used by CB1 Adaptive HDR Mapping.
//
// The contract (D:\DSH\.dsh-tmp\cb1-algorithms.md lines 190-285) gives the complete formula for r(u):
//
//   x[k] = (10 + (M-10)*u[k]) / M                    u[k] = k/256
//   v[a,k] = trim_at_anchor((x[k]*Ta, x[k]*Ta, x[k]*Ta)).R
//   r[k] = sum_a(wa * clamp(v[a,k] / (Ta*max(x[k],1e-6)), 0.5, 1.15))
//
// But the contract clearly only says "a neutral-axis trim operator with color/detail controls
// disabled", the precise implementation of Dolby's internal trim_at_anchor() is not given (this part of CB1 is
// Private libdvbridge code, public cb1-dve.c only calls dvbridge_creative_trim_rgb/
// dvbridge_creative_cm4_apply). Therefore the following operators are exposed by Dolby CM
// Slope/offset/power (lift/gamma/gain) semantic implementation, all supplementary assumptions are marked "assumption",
// Easy to review:
//
//   Assumption A1 [falsified and corrected on 2026-11-30] The decoding of 12-bit words is not word/2048, but
//             CB1 R1.3.0 `CB1/docs/CREATIVE-MAPPING.md` Explicitly given:
//
//               slope  = code/4096 + 0.5
//               offset = code/4096 - 0.5
//               power  = code/4096 + 0.5
//               Neutral codeword = 2048 (all three fields)
//
//             The old implementation used word/2048 (2048=1.0), and the slope was **2 times** the specification. The reason why it has always been
//             Not found: both formulas get exactly 1.0 at the neutral point 2048, so all anchor points
//             All assertions based on the predicate pass; for assertions covering non-neutral word values, the expected value is the same error
//             What is calculated by the formula is equivalent to self-proof. Actual measurement deviation: code=1024 is 33.3% lower,
//             code=3072 is 20.0% higher. This is the same type of error as A1 (L3 folding) - copy the formula
//             But the domain was not verified.
//   Assume that an A2 word value of 0 is treated as "field not present" (libdovi's default encoding). Missing Dolby specification
//             The field is inferred to be neutral; treating it directly as a literal 0 will decode the slope into 0 and make the entire frame black.
//             Therefore, it must be processed as "does not exist" on the media path.
//   Assume that A3 trim acts on the "normalized PQ code value range with the target peak value of the anchor as 1.0":
//             q  = PQ(nits) / PQ(Ta)
//             q' = pow(max(q*slope + offset, 0), power)
//             out = PQ^-1(q' * PQ(Ta))
//             This form is taken from the public Dolby Vision implementation (MPC Video Renderer's
//             DolbyVisionTrims()/ApplyL2Trim(): First slope/offset and then
//             power), which is also the common pronunciation of Dolby "Lift / Gamma / Gain". Dolby official
//             No precise formula has been published and no bit-by-bit agreement is claimed here.
//   Assume that A4 target_mid_contrast (CM4/L8) makes a piecewise power S curve in the normalized PQ domain,
//             The pivot takes "18% of the anchor point peak" (classic medium gray) code value after PQ mapping:
//             pivot = PQ(0.18*Ta)/PQ(Ta). 18% The bright parts above mid-gray are pulled apart and below are darkened;
//             Pivot Point Dolby Undisclosed, this is the choice most in need of review for this article (another candidate is Absolute
//             PQ code value 0.5, which is about 93 nits).
//   Assuming A5 clip_trim only interprets positive quantities as "compressed highlight detail": do above 1 - 0.5*clip
//             Monotonous soft knees, flatter as it gets closer to 1, white point slightly lower but not above 1.
//   Only the neutral axis is processed (the three channels have the same value); chroma_weight / saturation_gain does not enter this operator.
//   They are handled by the chroma gating of DoviCm4.h (contract lines 209-210, 252-269).
//
// This file only relies on the PQ auxiliary function and anchor structure of DoviCm4.h, and can be tested solely in the header file.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "veyra/pipeline/DoviCm4.h"

namespace veyra::pipeline {
// The number of points in the retention table (257 knots of the contract, last subscript = 256).
inline constexpr int kDoviRetentionEntries = 257;

// Constants not given by the contract are filled in by this implementation.
//
// It is extracted separately so that you can get the real material of "CM v4.0 + L8 long block + vector non-128" in the future.
// Do A/B directly without changing the operator itself. The default value is the group that is pinned to the current single test; changing to other values ​​must
// At the same time, supplement the corresponding tests, otherwise the "verified" conclusion will not be established.
struct DoviCm4TrimTuning {
    // Assumption A4: The mid-tone pivot takes this ratio of the anchor peak (classic 18% gray). Another candidate is absolute
    // PQ code value 0.5 (about 93 nits), then set this to 0 and use the absolute pivot below instead.
    double midContrastPivotFraction = 0.18;
    // Assumption A4 (alternative): When >0, directly use this absolute PQ code value as the pivot, ignoring the above ratio.
    double midContrastPivotPq = 0.0;
    // Assumption A4: The pivot is clamped to this range in the curve to avoid endpoint degeneration.
    double pivotMin = 0.05;
    double pivotMax = 0.95;
    // Assumption A5: clip KneeScale starts from 1 - clipKneeScale*clipTrim; 0.5 is a guess.
    double clipKneeScale = 0.5;
    // Assume the defense boundary of A3: the power word value is decoded and clamped into this interval.
    double powerMin = 0.1;
    double powerMax = 4.0;

    bool operator==(const DoviCm4TrimTuning&) const = default;
};

namespace dovi_cm4_trim_detail {

// 12-bit word -> control quantity.
//
// CB1 R1.3.0 (CB1/docs/CREATIVE-MAPPING.md"Scalar/reference metadata operations")
// The decoding formula given:
//   L2 slope   : code/4096 + 0.5
//   L2 offset  : code/4096 - 0.5
//   L2 power   : code/4096 + 0.5
//   L2 chroma / saturation : code/4096 - 0.5
// The neutral codeword for all three is 2048.
//
// The implementation is split into two small functions, because slope/power is of "+0.5" type and offset is of "-0.5" type:
// The former returns 1.0 at neutral codewords, the latter returns 0.0. Don't mix the two into one word() and then correct it by subtracting 1.
// That was exactly what was wrong before 2026-11-30.
inline double decodeGain(uint16_t code) { return double(code) / 4096.0 + 0.5; }
inline double decodeSigned(uint16_t code) { return double(code) / 4096.0 - 0.5; }

// Neutral codeword (slope/power solves for 1.0, offset solves for 0.0).
inline constexpr uint16_t kCm4NeutralCode = 2048;

// 0 is libdovi's "field not present" encoding; the specification states that missing fields are inferred neutrally.
inline bool present(uint16_t w) { return w != 0; }

inline double slopeOf(const DoviCm4Anchor& a) {
    return present(a.trimSlope) ? decodeGain(a.trimSlope) : 1.0;
}

inline double offsetOf(const DoviCm4Anchor& a) {
    return present(a.trimOffset) ? decodeSigned(a.trimOffset) : 0.0;
}

inline double powerOf(const DoviCm4Anchor& a, const DoviCm4TrimTuning& tuning) {
    const double p = present(a.trimPower) ? decodeGain(a.trimPower) : 1.0;
    // Defense against non-physical word values: Maximum/minimum powers have no meaning in floating point and will make r(u) jitter.
    return std::clamp(p, tuning.powerMin, tuning.powerMax);
}

// CM4's midtone/clipping control only exists on the L8 anchor point; when the L8 block length is insufficient
// libdovi leaves the field as 0, so present() is still used for judgment.
inline double midContrastOf(const DoviCm4Anchor& a) {
    if (!a.fromLevel8 || !present(a.targetMidContrast)) return 0.0;
    return std::clamp(decodeSigned(a.targetMidContrast), -0.9, 1.0);
}

inline double clipTrimOf(const DoviCm4Anchor& a) {
    if (!a.fromLevel8 || !present(a.clipTrim)) return 0.0;
    return std::clamp(decodeSigned(a.clipTrim), -1.0, 1.0);
}

// Piecewise power S-curve: amount > 0 increases midtone contrast, < 0 decreases it; amount == 0 is exact identity.
// The three points of 0, pivot and 1 are fixed; points above 1 are extended at the same slope (retention sampling is rarely used).
inline double midContrastCurve(double v, double amount, double pivot,
                               const DoviCm4TrimTuning& tuning) {
    if (!(amount != 0.0) || !std::isfinite(v)) return v;
    const double exponent = 1.0 + amount;
    if (!(v > 0.0)) return 0.0;
    pivot = std::clamp(pivot, tuning.pivotMin, tuning.pivotMax);
    const double upper = 1.0 - pivot;
    if (v < pivot) return pivot * std::pow(v / pivot, exponent);
    if (v <= 1.0) return 1.0 - upper * std::pow((1.0 - v) / upper, exponent);
    return 1.0 + 0.5 * std::pow((v - 1.0) / 0.5, exponent);
}

// High-gloss soft knee: only compresses above the knee, monotonic, does not exceed 1; amount <= 0 is constant.
inline double clipTrimCurve(double v, double amount, const DoviCm4TrimTuning& tuning) {
    if (!(amount > 0.0) || !std::isfinite(v) || !(v > 0.0)) return v;
    const double knee = std::clamp(1.0 - tuning.clipKneeScale * amount, 0.0, 1.0);
    const double room = 1.0 - knee;
    if (!(room > 1e-9)) return 1.0;
    if (v <= knee) return v;
    const double over = v - knee;
    return knee + room * over / (over + room);
}

}  // namespace dovi_cm4_trim_detail

// Dolby CM's neutral axis trim operator: input/output are absolute nits (0..10000).
//
// The target peak value is taken from anchor.targetMaxPq (the anchor's own target display field); it is identical when there is no available anchor point.
// The caller can safely pass in an undecoded DoviCm4Anchor. Non-finite input is treated as 0,
// The output is always clamped at [0,10000] and will not give NaN/Inf to the caller.
inline void doviTrimApply(const DoviCm4Anchor& anchor, const double rgbNits[3], double out[3],
                          const DoviCm4TrimTuning& tuning = {}) {
    if (!rgbNits || !out) return;
    out[0] = rgbNits[0];
    out[1] = rgbNits[1];
    out[2] = rgbNits[2];

    const double targetPq = double(anchor.targetMaxPq) / 4095.0;
    if (!(targetPq > 0.0) || targetPq > 1.0) return;
    const double peakNits = cm4PqToNits(targetPq);
    if (!std::isfinite(peakNits) || !(peakNits > 0.0)) return;

    using namespace dovi_cm4_trim_detail;
    const double slope = slopeOf(anchor);
    const double offset = offsetOf(anchor);
    const double power = powerOf(anchor, tuning);
    const double mid = midContrastOf(anchor);
    const double clip = clipTrimOf(anchor);
    // Hypothesis A4: Medial pivot. By default, the normalized code value of the middle gray with 18% of the anchor point peak value after PQ mapping is taken;
    // Use absolute PQ code values ​​instead when tuning.midContrastPivotPq > 0 (another candidate).
    const double midPivot = tuning.midContrastPivotPq > 0.0
        ? tuning.midContrastPivotPq / targetPq
        : cm4NitsToPq(tuning.midContrastPivotFraction * peakNits) / targetPq;

    for (int j = 0; j < 3; ++j) {
        double nits = rgbNits[j];
        if (!std::isfinite(nits)) nits = 0.0;
        nits = std::clamp(nits, 0.0, 10000.0);
        // Range of PQ code values ​​normalized to anchor peak: anchor's own white point = 1.0.
        double q = targetPq > 0.0 ? cm4NitsToPq(nits) / targetPq : 0.0;
        if (!std::isfinite(q) || !(q > 0.0)) q = 0.0;
        // Slope/offset/power (assuming A3): Linear first and then power. When base is negative, it is treated as 0.
        double signal = slope * q + offset;
        if (!(signal > 0.0)) signal = 0.0;
        double v = std::pow(signal, power);
        v = midContrastCurve(v, mid, midPivot, tuning);
        v = clipTrimCurve(v, clip, tuning);
        const double outPq = std::clamp(v * targetPq, 0.0, 1.0);
        double value = cm4PqToNits(outPq);
        if (!std::isfinite(value)) value = 0.0;
        out[j] = std::clamp(value, 0.0, 10000.0);
    }
}

// The contract's retention table.
//
// M (masterNits) is not included in DoviCm4Info / DoviCm4Anchor and must be passed in by the caller
// (CB1's source->master, taken from the nits value of L1's PQ maximum). M invalid, anchor target
// If it is not available and the weight is not a finite non-negative number that sums to 1, return false and fill r with a neutral value of 1.0.
// Callers can safely fall back to "no authoring trim" paths.
inline bool buildDoviRetention(const DoviCm4Info& info,
                               const DoviCm4Selection& selection,
                               double masterNits,
                               std::array<float, 257>& r,
                               const DoviCm4TrimTuning& tuning = {}) {
    r.fill(1.0f);
    if (!info.valid() || !selection.valid()) return false;
    // CB1: master <= 10 or > 10000 is considered invalid (build() of cb1-dve.c).
    if (!std::isfinite(masterNits) || !(masterNits > 10.0) || masterNits > 10000.0) return false;

    struct Term {
        const DoviCm4Anchor* anchor = nullptr;
        double weight = 0.0;
        double targetPq = 0.0;
        double peakNits = 0.0;
    };
    Term terms[2];
    int count = 0;
    // Each anchor point participating in the mixing must be available in its own target peak domain; CB1 is judged invalid with peak>100.
    // Only peak>10 is required here, since the 100-nit SDR anchor itself is a legal target.
    const auto addTerm = [&](const DoviCm4Anchor* anchor, double weight) -> bool {
        if (!anchor) return true;
        if (!std::isfinite(weight) || weight < 0.0) return false;
        const double targetPq = double(anchor->targetMaxPq) / 4095.0;
        if (!(targetPq > 0.0) || targetPq > 1.0) return false;
        const double peak = cm4PqToNits(targetPq);
        if (!std::isfinite(peak) || !(peak > 10.0) || peak > 10000.0) return false;
        if (count >= 2) return false;
        terms[count++] = Term{anchor, weight, targetPq, peak};
        return true;
    };
    if (!addTerm(selection.nearAnchor, selection.nearWeight)) return false;
    if (!addTerm(selection.farAnchor, selection.farWeight)) return false;
    if (count == 0) return false;

    double totalWeight = 0.0;
    for (int i = 0; i < count; ++i) totalWeight += terms[i].weight;
    if (!std::isfinite(totalWeight) || std::fabs(totalWeight - 1.0) > 1e-6) return false;

    for (int k = 0; k < kDoviRetentionEntries; ++k) {
        const double u = double(k) / double(kDoviRetentionEntries - 1);
        const double x = (10.0 + (masterNits - 10.0) * u) / masterNits;
        double sum = 0.0;
        for (int i = 0; i < count; ++i) {
            const double sample = x * terms[i].peakNits;
            const double rgb[3] = {sample, sample, sample};
            double trimmed[3];
            doviTrimApply(*terms[i].anchor, rgb, trimmed, tuning);
            const double denom = terms[i].peakNits * std::max(x, 1e-6);
            const double ratio = denom > 0.0 ? trimmed[0] / denom : 1.0;
            if (!std::isfinite(ratio)) return false;
            // Contract: The proportion is first clamped to [0.5,1.15] according to the anchor point, and then summed according to the weight (response mixing,
            // Not mixing responses first and then clamping).
            sum += terms[i].weight * std::clamp(ratio, 0.5, 1.15);
        }
        if (!std::isfinite(sum)) return false;
        r[std::size_t(k)] = float(sum);
    }
    return true;
}

}  // namespace veyra::pipeline
