// Unit tests for Dolby Vision trim operator and retention table in full C.
//
// The module is a pure header file (include/veyra/pipeline/DoviCm4Trim.h), and the header file is tested directly here.
// No link engine is needed: the retention table is calculated on the CPU side and handed over to the lower layer. It is pinned first, and the GPU/upper layer
// Just have a reference.
//
// Overrides: contracted r(u) formula (neutral=1, slope deviation, [0.5,1.15] clamping, two-anchor weighting),
// CM4's midtone/clipping control only takes effect on the L8 anchor point, and invalid input (master out of bounds,
// If the anchor is not available and the weight sum is not 1) it is safe to return false and fill the table to neutral.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>

#include "veyra/pipeline/DoviCm4Trim.h"

namespace {

int failures = 0;

void check(bool ok, const std::string& what) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str());
    if (!ok) ++failures;
}

bool close(double a, double b, double tolerance = 1e-6) {
    const double scale = std::max({1.0, std::fabs(a), std::fabs(b)});
    return std::fabs(a - b) <= tolerance * scale;
}

veyra::pipeline::DoviCm4Anchor anchorAt(double nits) {
    veyra::pipeline::DoviCm4Anchor anchor;
    anchor.targetMaxPq =
        uint16_t(std::lround(veyra::pipeline::cm4NitsToPq(nits) * 4095.0));
    return anchor;
}

// Set only one trim word, leave the others 0 (= not present). Used to pin the decoding of a certain field individually.
veyra::pipeline::DoviCm4Anchor makeWord(uint16_t slope, uint16_t offset, uint16_t power) {
    veyra::pipeline::DoviCm4Anchor anchor;
    anchor.trimSlope = slope;
    anchor.trimOffset = offset;
    anchor.trimPower = power;
    return anchor;
}

// All 12-bit trim words are placed at neutral 2048 (= 1.0).
void neutralise(veyra::pipeline::DoviCm4Anchor& anchor) {
    anchor.trimSlope = 2048;
    anchor.trimOffset = 2048;
    anchor.trimPower = 2048;
    anchor.trimChromaWeight = 2048;
    anchor.trimSaturationGain = 2048;
    anchor.msWeight = 2048;
    anchor.targetMidContrast = 2048;
    anchor.clipTrim = 2048;
}

bool finiteTable(const std::array<float, veyra::pipeline::kDoviRetentionEntries>& r) {
    for (float v : r)
        if (!std::isfinite(v)) return false;
    return true;
}

bool withinBounds(const std::array<float, veyra::pipeline::kDoviRetentionEntries>& r) {
    for (float v : r)
        if (v < 0.5f - 1e-6f || v > 1.15f + 1e-6f) return false;
    return true;
}

bool allNeutral(const std::array<float, veyra::pipeline::kDoviRetentionEntries>& r) {
    for (float v : r)
        if (!close(double(v), 1.0, 1e-6)) return false;
    return true;
}

// Single-anchor, weight-1 selection.
veyra::pipeline::DoviCm4Selection singleAnchor(const veyra::pipeline::DoviCm4Anchor& anchor) {
    veyra::pipeline::DoviCm4Selection selection;
    selection.nearAnchor = &anchor;
    selection.nearWeight = 1.0;
    return selection;
}

}  // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    using namespace veyra::pipeline;

    // ---- 1) Neutral anchor point: retention is always 1, and trim operator is constant ----
    {
        DoviCm4Info info;
        info.count = 1;
        info.anchors[0] = anchorAt(1000.0);
        neutralise(info.anchors[0]);
        std::array<float, kDoviRetentionEntries> r;
        check(buildDoviRetention(info, singleAnchor(info.anchors[0]), 1000.0, r),
              "neutral anchor: retention builds");
        check(finiteTable(r), "neutral anchor: table is finite");
        check(allNeutral(r), "neutral anchor: every r[k] is 1.0");

        // It's also true that the master and anchor peaks are different: the neutral trim does not depend on the sampling domain.
        check(buildDoviRetention(info, singleAnchor(info.anchors[0]), 4000.0, r),
              "neutral anchor: other master still builds");
        check(allNeutral(r), "neutral anchor: other master leaves r at 1.0");

        // The operator itself must be nits identity (abs nits domain).
        bool identity = true;
        for (double nits : {0.0, 10.0, 100.0, 1000.0, 4000.0}) {
            const double in[3] = {nits, nits, nits};
            double out[3];
            doviTrimApply(info.anchors[0], in, out);
            identity = identity && close(out[0], nits, 1e-9) && close(out[1], nits, 1e-9) &&
                       close(out[2], nits, 1e-9);
        }
        check(identity, "neutral anchor: doviTrimApply is the identity in nits");
    }

    // ---- 2) slope deviates from 2048: r deviates from 1 and is sandwiched between [0.5,1.15] ----
    {
        DoviCm4Info info;
        info.count = 1;
        info.anchors[0] = anchorAt(1000.0);
        neutralise(info.anchors[0]);
        info.anchors[0].trimSlope = 2013;  // Just below neutral: -1.7%
        std::array<float, kDoviRetentionEntries> r;
        check(buildDoviRetention(info, singleAnchor(info.anchors[0]), 1000.0, r),
              "slope below neutral: retention builds");
        check(finiteTable(r) && withinBounds(r), "slope below neutral: finite and clamped");
        check(r[0] < 0.98f && r[kDoviRetentionEntries - 1] < 0.95f,
              "slope below neutral: r drops below 1");
        bool nonIncreasing = true;
        for (int k = 1; k < kDoviRetentionEntries; ++k)
            if (double(r[std::size_t(k)]) > double(r[std::size_t(k - 1)]) + 1e-6) nonIncreasing = false;
        check(nonIncreasing, "slope below neutral: r is non-increasing over u");

        info.anchors[0].trimSlope = 2600;  // Substantially above neutral: Must hit the 1.15 pinch
        check(buildDoviRetention(info, singleAnchor(info.anchors[0]), 1000.0, r),
              "slope above neutral: retention builds");
        bool allUpper = true;
        for (float v : r) allUpper = allUpper && close(double(v), 1.15, 1e-5);
        check(allUpper, "slope above neutral: r is pinned at the 1.15 clamp");

        info.anchors[0].trimSlope = 1200;  // Substantially below neutral: Must hit a 0.5 pinch
        check(buildDoviRetention(info, singleAnchor(info.anchors[0]), 1000.0, r),
              "slope far below neutral: retention builds");
        bool allLower = true;
        for (float v : r) allLower = allLower && close(double(v), 0.5, 1e-6);
        check(allLower, "slope far below neutral: r is pinned at the 0.5 clamp");
    }

    // ---- 3) power only produces limited, monotonic guidance; extreme fields do not produce NaN/Inf ----
    {
        DoviCm4Info info;
        info.count = 1;
        info.anchors[0] = anchorAt(1000.0);
        neutralise(info.anchors[0]);
        // 2300 solves for 1.0615 by code/4096+0.5 of CB1 R1.3.0, which is a power slightly above neutral.
        // (Before 2026-11-30, the solution here was 1.1230 according to code/2048, which is twice the standard value.)
        info.anchors[0].trimPower = 2300;
        std::array<float, kDoviRetentionEntries> r;
        check(buildDoviRetention(info, singleAnchor(info.anchors[0]), 1000.0, r),
              "power above neutral: retention builds");
        check(finiteTable(r) && withinBounds(r), "power above neutral: finite and clamped");
        // Independent calculation: when u=0, x=10/1000, q=PQ(10)/PQ(1000)=0.398628,
        // q^1.0615=0.376698 -> ratio 0.8086. The old threshold of 0.7 was the code/2048 one
        // The product under double power (1.1230) should be 0.8086 using the standard formula.
        check(close(double(r[0]), 0.8086, 0.01) && close(double(r[kDoviRetentionEntries - 1]), 1.0, 1e-4),
              "power above neutral: dark end drops to ~0.81, white stays at 1");
        bool nonDecreasing = true;
        for (int k = 1; k < kDoviRetentionEntries; ++k)
            if (r[std::size_t(k)] < r[std::size_t(k - 1)] - 1e-6f) nonDecreasing = false;
        check(nonDecreasing, "power above neutral: r is non-decreasing over u");

        // All words are pulled to the maximum: no matter how the operator is enlarged internally, the table must be limited and still within the clamping range.
        info.anchors[0] = anchorAt(1000.0);
        neutralise(info.anchors[0]);
        info.anchors[0].fromLevel8 = true;
        info.anchors[0].trimSlope = 4095;
        info.anchors[0].trimOffset = 4095;
        info.anchors[0].trimPower = 4095;
        info.anchors[0].targetMidContrast = 4095;
        info.anchors[0].clipTrim = 4095;
        check(buildDoviRetention(info, singleAnchor(info.anchors[0]), 1000.0, r),
              "extreme trim words: retention builds");
        check(finiteTable(r), "extreme trim words: table has no NaN/Inf");
        check(withinBounds(r), "extreme trim words: table stays inside [0.5,1.15]");
        const double in[3] = {0.0, 500.0, 10000.0};
        double out[3];
        doviTrimApply(info.anchors[0], in, out);
        check(std::isfinite(out[0]) && std::isfinite(out[1]) && std::isfinite(out[2]),
              "extreme trim words: operator output is finite");
        check(out[0] >= 0.0 && out[1] >= 0.0 && out[2] <= 10000.0,
              "extreme trim words: operator output stays in [0,10000]");
    }

    // ---- 4) Invalid input will always be false, and the table will return to neutral 1.0 ----
    {
        DoviCm4Info info;
        info.count = 1;
        info.anchors[0] = anchorAt(1000.0);
        neutralise(info.anchors[0]);
        const auto selection = singleAnchor(info.anchors[0]);
        std::array<float, kDoviRetentionEntries> r;

        const double badMasters[] = {0.0, -1.0, 5.0, 10.0, -std::numeric_limits<double>::infinity(),
                                     10000.5, 20000.0, std::numeric_limits<double>::quiet_NaN(),
                                     std::numeric_limits<double>::infinity()};
        for (double master : badMasters) {
            const bool ok = buildDoviRetention(info, selection, master, r);
            check(!ok, "invalid master: retention refuses (master=" + std::to_string(master) + ")");
            check(allNeutral(r), "invalid master: table falls back to 1.0");
        }

        DoviCm4Info noAnchors;
        check(!buildDoviRetention(noAnchors, selection, 1000.0, r),
              "no anchors: retention refuses");
        check(allNeutral(r), "no anchors: table falls back to 1.0");

        DoviCm4Selection noSelection;
        check(!buildDoviRetention(info, noSelection, 1000.0, r),
              "empty selection: retention refuses");

        DoviCm4Anchor badTarget = info.anchors[0];
        badTarget.targetMaxPq = 0;
        DoviCm4Info badInfo;
        badInfo.count = 1;
        badInfo.anchors[0] = badTarget;
        check(!buildDoviRetention(badInfo, singleAnchor(badInfo.anchors[0]), 1000.0, r),
              "anchor without target peak: retention refuses");

        DoviCm4Selection halfWeight = selection;
        halfWeight.nearWeight = 0.5;  // The sum of the weights is not 1
        check(!buildDoviRetention(info, halfWeight, 1000.0, r),
              "weights not summing to one: retention refuses");

        DoviCm4Selection nanWeight = selection;
        nanWeight.nearWeight = std::numeric_limits<double>::quiet_NaN();
        check(!buildDoviRetention(info, nanWeight, 1000.0, r),
              "non-finite weight: retention refuses");

        DoviCm4Info two;
        two.count = 2;
        two.anchors[0] = anchorAt(600.0);
        two.anchors[1] = anchorAt(1000.0);
        neutralise(two.anchors[0]);
        neutralise(two.anchors[1]);
        DoviCm4Selection badSum;
        badSum.nearAnchor = &two.anchors[0];
        badSum.farAnchor = &two.anchors[1];
        badSum.nearWeight = 0.5;
        badSum.farWeight = 0.2;
        check(!buildDoviRetention(two, badSum, 1000.0, r),
              "two anchors with weights not summing to one: retention refuses");

        DoviCm4Selection negative;
        negative.nearAnchor = &two.anchors[0];
        negative.farAnchor = &two.anchors[1];
        negative.nearWeight = 1.5;
        negative.farWeight = -0.5;
        check(!buildDoviRetention(two, negative, 1000.0, r),
              "negative anchor weight: retention refuses");
    }

    // ---- 5) CM4's midtone/clipping control only takes effect on the L8 anchor point ----
    {
        DoviCm4Info info;
        info.count = 1;
        info.anchors[0] = anchorAt(1000.0);
        neutralise(info.anchors[0]);
        info.anchors[0].fromLevel8 = true;
        info.anchors[0].targetMidContrast = 2400;  // Improve midtone contrast
        std::array<float, kDoviRetentionEntries> r;
        check(buildDoviRetention(info, singleAnchor(info.anchors[0]), 1000.0, r),
              "L8 mid contrast: retention builds");
        check(finiteTable(r) && withinBounds(r), "L8 mid contrast: finite and clamped");
        check(r[0] < 0.9f, "L8 mid contrast: shadows are pulled down");
        check(*std::max_element(r.begin(), r.end()) > 1.02f,
              "L8 mid contrast: upper midtones are pushed up");
        check(close(double(r[kDoviRetentionEntries - 1]), 1.0, 1e-4),
              "L8 mid contrast: white point is preserved");

        // The same words placed on L2 anchors must be completely ignored: CM2.9 does not have these two controls.
        DoviCm4Info l2 = info;
        l2.anchors[0].fromLevel8 = false;
        check(buildDoviRetention(l2, singleAnchor(l2.anchors[0]), 1000.0, r),
              "L2 anchor with L8-only words: retention builds");
        check(allNeutral(r), "L2 anchor: midtone/clipping words are ignored");

        // Highlight Clipping: Only highlights are suppressed, the white point is significantly reduced, and the shadows remain unchanged.
        // 2800 solves to 0.1836 according to the specification code/4096-0.5 (the old implementation code/2048-1 solves to 0.3672,
        // is twice the normative value). Independently extrapolating r[256]: q=1 after soft knee ratio=0.7283.
        info.anchors[0].targetMidContrast = 2048;
        info.anchors[0].clipTrim = 2800;
        check(buildDoviRetention(info, singleAnchor(info.anchors[0]), 1000.0, r),
              "L8 highlight clipping: retention builds");
        check(close(double(r[0]), 1.0, 1e-4), "L8 highlight clipping: shadows untouched");
        check(close(double(r[kDoviRetentionEntries - 1]), 0.7283, 0.01),
              "L8 highlight clipping: white point compressed to ~0.73");
        check(finiteTable(r) && withinBounds(r), "L8 highlight clipping: finite and clamped");

        // It is equivalent to neutral when there is no midtone/clipping field in the L8 block (libdovi leaves it 0).
        DoviCm4Info absent;
        absent.count = 1;
        absent.anchors[0] = anchorAt(1000.0);
        neutralise(absent.anchors[0]);
        absent.anchors[0].fromLevel8 = true;
        absent.anchors[0].targetMidContrast = 0;
        absent.anchors[0].clipTrim = 0;
        check(buildDoviRetention(absent, singleAnchor(absent.anchors[0]), 1000.0, r) && allNeutral(r),
              "absent L8 midtone/clipping fields: neutral");
    }

    // ---- 6) Two anchor points are mixed according to PQ distance weight: first calculate the response, and then linearly weight it ----
    {
        DoviCm4Info info;
        info.count = 2;
        info.anchors[0] = anchorAt(600.0);
        neutralise(info.anchors[0]);
        info.anchors[0].trimSlope = 2200;  // radical
        info.anchors[1] = anchorAt(1000.0);
        neutralise(info.anchors[1]);
        info.anchors[1].trimSlope = 1800;  // keep

        std::array<float, kDoviRetentionEntries> blended, low, high;
        DoviCm4Selection both;
        both.nearAnchor = &info.anchors[0];
        both.farAnchor = &info.anchors[1];
        both.nearWeight = 0.5;
        both.farWeight = 0.5;
        check(buildDoviRetention(info, both, 1000.0, blended),
              "two anchors: retention builds");
        check(buildDoviRetention(info, singleAnchor(info.anchors[0]), 1000.0, low),
              "two anchors: near response builds");
        check(buildDoviRetention(info, singleAnchor(info.anchors[1]), 1000.0, high),
              "two anchors: far response builds");
        double maxError = 0.0;
        for (int k = 0; k < kDoviRetentionEntries; ++k)
            maxError = std::max(maxError, std::fabs(double(blended[std::size_t(k)]) -
                                                    0.5 * (double(low[std::size_t(k)]) +
                                                           double(high[std::size_t(k)]))));
        check(maxError <= 1e-5, "two anchors: blended table is the weighted mean");
        check(finiteTable(blended) && withinBounds(blended),
              "two anchors: blended table is finite and clamped");
    }

    // ---- 7) The defensive behavior of the operator itself ----
    {
        DoviCm4Anchor noTarget;  // targetMaxPq == 0 -> no anchor available
        const double in[3] = {123.0, 45.0, 6.0};
        double out[3];
        doviTrimApply(noTarget, in, out);
        check(out[0] == in[0] && out[1] == in[1] && out[2] == in[2],
              "operator without target peak: identity");

        DoviCm4Anchor dark = anchorAt(1000.0);
        neutralise(dark);
        dark.trimSlope = 1024;  // 0.5x: Everything should be darkened
        const double midGrey[3] = {500.0, 500.0, 500.0};
        doviTrimApply(dark, midGrey, out);
        check(out[0] < 500.0, "operator slope 0.5: mid grey goes down");

        DoviCm4Anchor bright = anchorAt(1000.0);
        neutralise(bright);
        bright.trimSlope = 3072;  // 1.5x
        doviTrimApply(bright, midGrey, out);
        check(out[0] > 500.0 && out[0] <= 10000.0, "operator slope 1.5: mid grey goes up");

        const double nanIn[3] = {std::numeric_limits<double>::quiet_NaN(), 100.0, -5.0};
        doviTrimApply(bright, nanIn, out);
        check(std::isfinite(out[0]) && std::isfinite(out[1]) && std::isfinite(out[2]),
              "operator with a non-finite sample: output stays finite");
    }

    // ---- tuning: the assumed constants are reachable, defaults unchanged ----
    //
    // A4 (the mid-contrast pivot) and A5 (the clip knee shape) are not in the
    // contract, so they live in DoviCm4TrimTuning. Moving them must change the
    // curve (that is what makes a future A/B possible), and the defaults must be
    // exactly what the rest of this suite pins.
    {
        using namespace veyra::pipeline;
        DoviCm4Anchor anchor = anchorAt(1000.0);
        neutralise(anchor);
        anchor.fromLevel8 = true;
        anchor.targetMidContrast = 2400;   // non-neutral mid contrast
        anchor.clipTrim = 2800;            // non-neutral clip

        DoviCm4Info info;
        info.count = 1;
        info.anchors[0] = anchor;
        const DoviCm4Selection sel =
            selectDoviCm4Anchors(info, uint16_t(std::lround(cm4NitsToPq(1000.0) * 4095.0)));
        check(sel.valid(), "tuning: the anchor resolves");

        std::array<float, 257> rDefault{}, rExplicit{}, rPivot{}, rClip{};
        check(buildDoviRetention(info, sel, 442.8, rDefault), "tuning: default build succeeds");
        check(buildDoviRetention(info, sel, 442.8, rExplicit, DoviCm4TrimTuning{}),
              "tuning: explicit default build succeeds");
        check(rDefault == rExplicit, "tuning: explicit defaults match the implicit ones");

        DoviCm4TrimTuning pivotTuning;
        pivotTuning.midContrastPivotFraction = 0.5;
        check(buildDoviRetention(info, sel, 442.8, rPivot, pivotTuning),
              "tuning: pivot build succeeds");
        check(rPivot != rDefault, "tuning: the mid-contrast pivot moves the curve");

        DoviCm4TrimTuning clipTuning;
        clipTuning.clipKneeScale = 0.0;   // knee pinned at 1.0 = no clipping
        check(buildDoviRetention(info, sel, 442.8, rClip, clipTuning),
              "tuning: clip build succeeds");
        check(rClip != rDefault, "tuning: the clip knee scale moves the curve");

        DoviCm4TrimTuning absolutePivot;
        absolutePivot.midContrastPivotPq = 0.5;   // the contract's other candidate
        std::array<float, 257> rAbsolute{};
        check(buildDoviRetention(info, sel, 442.8, rAbsolute, absolutePivot),
              "tuning: absolute pivot build succeeds");
        check(rAbsolute != rDefault, "tuning: an absolute PQ pivot changes the curve");
    }

    // ---------------------------------------------------------------------
    // L2/L8 word value decoding formula (2026-11-30 regression protection)
    //
    // CB1 R1.3.0 `CB1/docs/CREATIVE-MAPPING.md` What is given is:
    //   slope  = code/4096 + 0.5      offset = code/4096 - 0.5
    //   power = code/4096 + 0.5 neutral codeword 2048
    //
    // Previously this was code/2048 (twice the slope). This error is extremely difficult to detect because the two formulas are
    // Neutral points 2048 all score exactly 1.0 - all assertions based on neutral anchors pass.
    // Therefore, the following **must** be nailed with non-neutral code words, otherwise it means no test.
    // ---------------------------------------------------------------------
    {
        namespace d = dovi_cm4_trim_detail;

        // Neutral codeword: All three fields must fall back to neutral.
        check(close(d::slopeOf(makeWord(2048, 0, 0)), 1.0, 1e-9),
              "decode: slope 2048 is unity");
        check(close(d::offsetOf(makeWord(0, 2048, 0)), 0.0, 1e-9),
              "decode: offset 2048 is zero");
        check(close(d::powerOf(makeWord(0, 0, 2048), DoviCm4TrimTuning{}), 1.0, 1e-9),
              "decode: power 2048 is unity");

        // Non-neutral codewords: The canonical value is code/4096 ± 0.5, not code/2048.
        // 1024 -> 0.75 (the old implementation gave 0.5, 33.3% lower)
        check(close(d::slopeOf(makeWord(1024, 0, 0)), 0.75, 1e-9),
              "decode: slope 1024 is 0.75 (spec code/4096+0.5, NOT code/2048=0.5)");
        // 3072 -> 1.25 (the old implementation gives 1.5, which is 20% higher)
        check(close(d::slopeOf(makeWord(3072, 0, 0)), 1.25, 1e-9),
              "decode: slope 3072 is 1.25 (spec, NOT code/2048=1.5)");
        // offset 1024 -> -0.25 (old implementation gave -0.5)
        check(close(d::offsetOf(makeWord(0, 1024, 0)), -0.25, 1e-9),
              "decode: offset 1024 is -0.25 (spec code/4096-0.5, NOT code/2048-1=-0.5)");
        // offset 3072 -> +0.25 (old implementation gave +0.5)
        check(close(d::offsetOf(makeWord(0, 3072, 0)), 0.25, 1e-9),
              "decode: offset 3072 is +0.25 (spec, NOT code/2048-1=+0.5)");

        // Endpoint: 4095 -> 4095/4096+0.5 = 1.49976 (old implementation 1.99951, close to 2)
        check(close(d::slopeOf(makeWord(4095, 0, 0)), 4095.0 / 4096.0 + 0.5, 1e-9),
              "decode: slope 4095 is ~1.4998 (spec), not ~2.0");
        check(d::slopeOf(makeWord(4095, 0, 0)) < 1.51,
              "decode: slope never reaches the old double-rate ~2.0");

        // The missing field (0) is still inferred according to neutrality, and this cannot be degraded by changing the formula.
        check(close(d::slopeOf(makeWord(0, 0, 0)), 1.0, 1e-9),
              "decode: absent slope stays neutral 1.0");
        check(close(d::offsetOf(makeWord(0, 0, 0)), 0.0, 1e-9),
              "decode: absent offset stays neutral 0.0");
    }

    std::printf("\n%s (%d failure%s)\n", failures ? "FAILED" : "OK", failures,
                failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
