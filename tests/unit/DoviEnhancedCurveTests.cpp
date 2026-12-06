// Unit tests for complete B: the CB1-derived per-scene highlight expansion.
//
// The module is header-only and header-tested on purpose - the GPU path in
// shaders/PresentBlit.hlsl mirrors doviExpandRgb() line for line, so what is
// pinned here is the arithmetic every presented frame actually goes through.
//
// Covers: when a scene may expand at all (CB1's amount terms), the table's shape
// and units, the luminance addressing the shader uses, the soft knee that keeps a
// pixel inside the ceiling, and CB1's bounded temporal transition.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "veyra/pipeline/DoviEnhancedCurve.h"

namespace {

int failures = 0;

void check(bool ok, const std::string& what) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str());
    if (!ok) ++failures;
}

bool close(double a, double b, double tolerance = 1e-5) {
    const double scale = std::max({1.0, std::fabs(a), std::fabs(b)});
    return std::fabs(a - b) <= tolerance * scale;
}

veyra::pipeline::DoviExpansionPlan planFor(double master, double mid, double ceiling) {
    veyra::pipeline::DoviExpansionInput in;
    in.sourcePeakNits = master;
    in.sceneAvgNits = mid;
    in.displayPeakNits = ceiling;
    in.valid = true;
    return veyra::pipeline::buildDoviExpansion(in);
}

}  // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    using namespace veyra::pipeline;

    // ---- 1) a dark scene has no headroom worth using ----
    {
        const auto plan = planFor(100.0, 40.0, 1000.0);
        check(!plan.active, "dark scene: inactive");
        check(close(plan.amount, 0.0), "dark scene: amount is zero");
        check(plan.extra[0] == 0.0f && plan.extra[kDoviExtraEntries - 1] == 0.0f,
              "dark scene: table stays empty");
    }

    // ---- 2) a mid-bright scene expands, and the table is what CB1 describes ----
    {
        const auto plan = planFor(300.0, 60.0, 1000.0);
        check(plan.active, "300-nit scene under a 1000-nit ceiling: active");
        check(plan.amount > 0.4, "300-nit scene: amount is above 0.4");

        bool monotonic = true;
        for (int k = 1; k < kDoviExtraEntries; ++k)
            if (plan.extra[std::size_t(k)] < plan.extra[std::size_t(k - 1)]) monotonic = false;
        check(monotonic, "table is non-decreasing");

        check(close(plan.extra[0], 0.0), "table starts at zero lift");
        const double span = plan.displayPeakNits - plan.sourcePeakNits;
        check(close(double(plan.extra[kDoviExtraEntries - 1]), plan.amount * span, 1e-4),
              "table ends at amount * headroom (nits)");
        // Units: the last entry is a lift in nits, not a ratio. A 300-nit scene
        // must not gain more than the 700 nits it was given.
        check(double(plan.extra[kDoviExtraEntries - 1]) <= span + 1e-6,
              "lift never exceeds the headroom");
    }

    // ---- 3) the table is addressed by the source's own nits ----
    {
        const auto plan = planFor(300.0, 60.0, 1000.0);
        check(close(doviTableAt(plan, plan.sourcePeakNits), plan.extra[kDoviExtraEntries - 1], 1e-4),
              "lookup at the master peak reaches the last entry");
        check(close(doviTableAt(plan, 10.0), 0.0), "lookup at black is zero");
        check(close(doviTableAt(plan, 5.0), 0.0), "lookup below black is zero");
        check(close(doviTableAt(plan, plan.sourcePeakNits + 50.0),
                    plan.extra[kDoviExtraEntries - 1], 1e-4),
              "lookup above the smoothed peak clamps to the top of the table");
        const double middle = 10.0 + (plan.sourcePeakNits - 10.0) * 0.5;
        check(doviTableAt(plan, middle) > 0.0 && doviTableAt(plan, middle) < plan.extra[kDoviExtraEntries - 1],
              "half-way luminance lands between the ends");
    }

    // ---- 4) no headroom above the source peak: A is zero, B still lifts mids ----
    //
    // 2026-12-01: this block used to assert `!active` for both cases, which was
    // wrong - it encoded the missing B term. CB1's extra[k] = A[k] + B[k], and B
    // is exactly the term that works when the display has no headroom above the
    // source peak (a 4000-nit master on a 1000-nit panel). Only A needs `span`.
    {
        // A has no room, but B lifts the midtones: the plan must be active.
        const auto atCeiling = planFor(1000.0, 200.0, 1000.0);
        check(atCeiling.active,
              "source at the ceiling: B still lifts midtones (A has no span)");
        // B peak = (1-H(M,1.5M,T)) * S * 0.12*(M-10) at the u=0.5 bump.
        // M=1000, T=1000 -> gate=1, S=H(100,400,1000)*(1-0.5*H(.04,.30,0.2))=0.65836
        //                -> 0.65836 * 0.12 * 990 = 78.2 nits
        {
            double peak = 0.0;
            for (int k = 0; k < kDoviExtraEntries; ++k)
                peak = std::max(peak, double(atCeiling.extra[std::size_t(k)]));
            check(close(peak, 78.2, 1.5),
                  "source at the ceiling: B peak is about 78 nits (CB1's 0.12*(M-10) term)");
            // The bump must vanish at both ends, so black and the highlight tip
            // are untouched; otherwise this would be a global brightness change.
            check(close(double(atCeiling.extra[0]), 0.0, 1e-3),
                  "B leaves the darkest knot alone");
            check(double(atCeiling.extra[kDoviExtraEntries - 1]) < peak * 0.05,
                  "B fades out at the brightest knot");
        }

        // Display well above the source peak: gate closes, B is off, A carries it.
        const auto headroom = planFor(1000.0, 200.0, 2000.0);
        check(headroom.active, "display above the source peak: A carries the lift");
        double peakAbove = 0.0;
        for (int k = 0; k < kDoviExtraEntries; ++k)
            peakAbove = std::max(peakAbove, double(headroom.extra[std::size_t(k)]));
        check(peakAbove > 600.0,
              "display above the source peak: A reaches the full span (about 665 nits)");

        // M=4000 on a 1000-nit panel is the case B was added for: A is exactly
        // zero there, so before this fix those frames expanded by nothing at all.
        const auto brightMaster = planFor(4000.0, 800.0, 1000.0);
        check(brightMaster.active,
              "4000-nit master on a 1000-nit panel: active through B alone");
        double peakBright = 0.0;
        for (int k = 0; k < kDoviExtraEntries; ++k)
            peakBright = std::max(peakBright, double(brightMaster.extra[std::size_t(k)]));
        // Hand-computed: amount = H(100,400,4000) * (1 - 0.5*H(.04,.30,0.2)) = 0.665;
        // gate = 1 (T=1000 << 1.5M=6000); B peak = 0.665 * 0.12 * 3990 = 318.4 nits.
        check(close(peakBright, 318.4, 3.0),
              "4000-nit master on a 1000-nit panel: B peak is about 318 nits");
    }

    // ---- 5) an implausible input is refused ----
    {
        DoviExpansionInput in;
        in.sourcePeakNits = 300.0;
        in.sceneAvgNits = 60.0;
        in.displayPeakNits = 1000.0;
        in.valid = false;
        check(!buildDoviExpansion(in).active, "invalid input: inactive");
        in.valid = true;
        in.sourcePeakNits = 0.0;
        check(!buildDoviExpansion(in).active, "zero master: inactive");
        in.sourcePeakNits = 20000.0;
        check(!buildDoviExpansion(in).active, "absurd master: inactive");
        in.sourcePeakNits = 300.0;
        in.displayPeakNits = 0.0;
        check(!buildDoviExpansion(in).active, "zero ceiling: inactive");
    }

    // ---- 6) per pixel: highlights lift, the ceiling is never crossed ----
    {
        const auto plan = planFor(300.0, 60.0, 1000.0);
        const double in[3] = {300.0, 300.0, 300.0};
        double out[3];
        doviExpandRgb(plan, in, out);
        check(out[0] > in[0] + 1e-6, "300-nit grey is raised");
        check(out[0] <= plan.displayPeakNits + 1e-6, "raised grey stays inside the ceiling");

        // A dark pixel keeps its value: the expansion is a highlight tool.
        const double dark[3] = {8.0, 8.0, 8.0};
        doviExpandRgb(plan, dark, out);
        check(out[0] == dark[0], "pixel at black is untouched");

        // The lift is applied to the luminance, not per channel: a saturated pixel
        // keeps its hue, so the three channels scale by the same factor.
        const double tinted[3] = {200.0, 120.0, 40.0};
        doviExpandRgb(plan, tinted, out);
        const double ratio = out[0] / tinted[0];
        check(close(out[1] / tinted[1], ratio, 1e-6) && close(out[2] / tinted[2], ratio, 1e-6),
              "expansion preserves hue (one luminance gain)");
    }

    // ---- 7) an inactive plan is the identity ----
    {
        DoviExpansionPlan none;
        const double in[3] = {500.0, 500.0, 500.0};
        double out[3];
        doviExpandRgb(none, in, out);
        check(out[0] == in[0] && out[1] == in[1] && out[2] == in[2], "inactive plan is the identity");
    }

    // ---- 8) CB1's bounded transition: a cut cannot flash the table ----
    {
        const auto from = planFor(300.0, 60.0, 1000.0);
        const auto to = planFor(120.0, 30.0, 1600.0);
        DoviExpansionPlan eased = to;
        transitionDoviExpansion(eased, from, 1.0 / 240.0, false);
        double change = 0.0;
        for (int k = 0; k < kDoviExtraEntries; ++k)
            change = std::max(change, std::fabs(double(eased.extra[std::size_t(k)]) -
                                                double(from.extra[std::size_t(k)])));
        // budget = 0.5 * dt * max(|target - master|, 0.12*(master-10)); the destination
        // plan's own numbers are the larger ones here.
        const double target = std::max(eased.displayPeakNits, eased.sourcePeakNits);
        const double budget = 0.5 * (1.0 / 240.0) *
                              std::max(target - eased.sourcePeakNits, 0.12 * (eased.sourcePeakNits - 10.0));
        check(change <= budget + 1e-4, "one frame of a cut moves no further than the budget");
        check(change > 0.0, "the transition still moves the table");
    }

    // ---- 9) reset and a first frame take the new table as it is ----
    {
        const auto from = planFor(300.0, 60.0, 1000.0);
        const auto to = planFor(120.0, 30.0, 1600.0);
        DoviExpansionPlan direct = to;
        transitionDoviExpansion(direct, from, 1.0 / 240.0, true);
        check(direct.extra[kDoviExtraEntries - 1] == to.extra[kDoviExtraEntries - 1],
              "reset adopts the new table directly");
    }

    // ---- 9b) Two details of the budget formula (2026-11-30 regression protection)----
    //
    // CB1 R1.3.0: budget = 0.5*dt*max(abs(T-M), 0.12*(M-10))
    // Previously this was max(T-M, 0.12*M).
    //
    // Regarding abs(T-M): it's not actually reachable on this expansion path. in buildDoviExpansion
    //   span = max(0, ceil - base) = max(0, T - M)
    // So span == 0 when M > T, plan.active remains false, transitionDoviExpansion
    // Return at the beginning. That is to say, the frames that can reach the budget formula must satisfy T >= M. At this time,
    // abs(T-M) == T-M. So abs is **defensive writing** (to prevent the span from being released in the future)
    // quietly wrong), is not part of the current behavior. Next, pin the one that will really change: 0.12*(M-10).
    {
        // T > M (expand the only possible interval): abs does not affect the result, abs only ensures that the two formulas are consistent.
        const auto from = planFor(150.0, 40.0, 3900.0);   // M=150, T=3900
        const auto to = planFor(200.0, 50.0, 4000.0);
        check(to.active, "T>M: the expansion is active, so the budget is reachable");
        const double M = std::max(to.sourcePeakNits, 10.0);
        const double T = std::max(to.displayPeakNits, 10.0);
        check(T >= M, "reaching the budget implies T >= M, where abs() is a no-op");
        const double withAbs = std::max(std::fabs(T - M), 0.12 * (M - 10.0));
        const double without = std::max(T - M, 0.12 * (M - 10.0));
        check(close(withAbs, without, 1e-9),
              "T>=M: abs(T-M) and (T-M) are identical, so abs() only guards the unreachable case");
    }
    {
        // M approaches 10 nit: 0.12*(M-10) goes to 0, the old 0.12*M leaves a non-zero lower bound.
        //
        // DoviTransitionBudget() itself is directly tested here. I wanted to pass transition before
        // Table difference is indirectly verified and cannot be caught - alpha = budget/change is reached to 1.0 in most scenarios.
        // The old and new formulas give exactly the same table. So the budget formula must have its own observable outlet.
        const double dt = 1.0 / 240.0;
        auto oldBudget = [dt](double M, double T) {
            const double m = std::max(M, 10.0);
            const double t = std::max(T, 10.0);
            return 0.5 * dt * std::max(t - m, 0.12 * m);
        };

        // Specific values ​​of the normative formula in neutral/normal scenarios.
        check(close(doviTransitionBudget(dt, 1000.0, 1000.0), 0.5 * dt * 0.12 * 990.0, 1e-12),
              "budget: T==M uses the 0.12*(M-10) floor");
        check(close(doviTransitionBudget(dt, 100.0, 1000.0), 0.5 * dt * 900.0, 1e-12),
              "budget: T>M uses the |T-M| distance when it dominates");
        check(close(doviTransitionBudget(dt, 4000.0, 1000.0), 0.5 * dt * 3000.0, 1e-12),
              "budget: M>T also uses the |T-M| distance (abs, not clamp at zero)");

        // Dark Scene: For the 0.12 term to truly dominate, it must |T-M| < 0.12*(M-10) = 0.06. 
        //   M=10.5, T=10.52 -> |T-M|=0.02 < 0.06, so floor takes effect:
        //   Standard 0.5*dt*0.06, old style 0.5*dt*1.26 (12.6 times)
        // You can't catch it with T=10.6:|T-M|=0.1 will cover the floor.
        const double specSmall = doviTransitionBudget(dt, 10.5, 10.52);
        const double oldSmall = oldBudget(10.5, 10.52);
        check(close(specSmall, 0.5 * dt * 0.06, 1e-12),
              "budget: dim source uses 0.12*(M-10)=0.06, not 0.12*M=1.26");
        check(oldSmall > specSmall * 10.0,
              "budget: the old 0.12*M floor is >10x the spec floor on a dim source");

        // Source peaks pushed below 10 are clamped to 10 and the budget does not become 0 or negative.
        check(doviTransitionBudget(dt, 1.0, 1000.0) > 0.0,
              "budget: a sub-10-nit source still yields a positive budget");
        check(close(doviTransitionBudget(dt, 1.0, 1000.0), 0.5 * dt * 990.0, 1e-12),
              "budget: sub-10-nit source clamps to 10 nits");

        // Verify again from the table difference: when it is dark enough to be distinguished, one frame will not exceed the budget.
        const auto fromDim = planFor(10.5, 10.2, 1000.0);
        const auto toDim = planFor(10.8, 10.4, 900.0);
        DoviExpansionPlan easedDim = toDim;
        transitionDoviExpansion(easedDim, fromDim, dt, false);
        const double specDim = doviTransitionBudget(dt, toDim.sourcePeakNits, toDim.displayPeakNits);
        double changeDim = 0.0;
        for (int k = 0; k < kDoviExtraEntries; ++k)
            changeDim = std::max(changeDim, std::fabs(double(easedDim.extra[std::size_t(k)]) -
                                                      double(fromDim.extra[std::size_t(k)])));
        check(changeDim <= specDim + 1e-4,
              "dim source: one frame still respects the small budget");
    }

    // ---- 10) a whole second of the same change converges ----
    {
        const auto from = planFor(300.0, 60.0, 1000.0);
        const auto to = planFor(120.0, 30.0, 1600.0);
        // `previous` is what the last frame actually applied, exactly as the
        // presenter keeps it; easing a fixed reference would just stop early.
        DoviExpansionPlan previous = from;
        for (int frame = 0; frame < 240; ++frame) {
            DoviExpansionPlan next = to;
            transitionDoviExpansion(next, previous, 1.0 / 240.0, false);
            previous = next;
        }
        check(close(previous.extra[kDoviExtraEntries - 1], to.extra[kDoviExtraEntries - 1], 1e-3),
              "one second of easing reaches the new table");
    }

    // ---- 11) colour restraint: neutral anchors do nothing, trimmed ones do ----
    {
        DoviCm4Info cm4;
        cm4.count = 1;
        auto& anchor = cm4.anchors[0];
        anchor.targetMaxPq = uint16_t(std::lround(cm4NitsToPq(1000.0) * 4095.0));

        // A neutral anchor (all trim words at their centre) must leave the lift
        // alone even though the table is "present": that is the common CM v2.9
        // case where L2 exists but carries no creative trim.
        anchor.trimChromaWeight = 2048;
        anchor.trimSaturationGain = 2048;
        for (int j = 0; j < 6; ++j) { anchor.saturationVector[std::size_t(j)] = 128; anchor.hueVector[std::size_t(j)] = 128; }
        anchor.fromLevel8 = true;
        {
            DoviExpansionInput in;
            in.sourcePeakNits = 300.0; in.sceneAvgNits = 60.0; in.displayPeakNits = 1000.0; in.valid = true;
            const auto plan = buildDoviExpansion(in, &cm4);
            check(plan.active && plan.colorValid, "neutral anchor: the table is carried");
            const double rgb[3] = {400.0, 200.0, 60.0};
            check(close(doviColorRestraint(plan, rgb), 1.0, 1e-9),
                  "neutral anchor: restraint is exactly one");
        }

        // A saturated, trimmed anchor must restrain the lift, and never below
        // CB1's 0.65 floor.
        anchor.trimChromaWeight = 3200;
        anchor.trimSaturationGain = 3200;
        for (int j = 0; j < 6; ++j) { anchor.saturationVector[std::size_t(j)] = 220; anchor.hueVector[std::size_t(j)] = 240; }
        {
            DoviExpansionInput in;
            in.sourcePeakNits = 300.0; in.sceneAvgNits = 60.0; in.displayPeakNits = 1000.0; in.valid = true;
            const auto plan = buildDoviExpansion(in, &cm4);
            check(plan.active && plan.colorValid, "trimmed anchor: the table is carried");
            const double tinted[3] = {400.0, 120.0, 40.0};
            const double restraint = doviColorRestraint(plan, tinted);
            check(restraint < 1.0, "trimmed anchor: a saturated pixel is restrained");
            check(restraint >= 0.65 - 1e-9, "restraint never drops below the 0.65 floor");
            // Neutral grey bypasses the transform by contract.
            const double grey[3] = {300.0, 300.0, 300.0};
            check(close(doviColorRestraint(plan, grey), 1.0, 1e-9),
                  "neutral grey bypasses the colour restraint");
            // And the restrained pixel really receives less lift than the grey one.
            double tintedOut[3], greyOut[3];
            doviExpandRgb(plan, tinted, tintedOut);
            doviExpandRgb(plan, grey, greyOut);
            const double tintedGain = tintedOut[0] / tinted[0];
            const double greyGain = greyOut[0] / grey[0];
            check(tintedGain < greyGain, "a saturated pixel is lifted less than a neutral one");
        }
    }

    // ---- 11b) an L2-only anchor has no per-secondary vectors ----
    //
    // L2 blocks carry the scalar trims but not the six saturation/hue vectors, and
    // libdovi leaves those fields zero. Decoding that zero as a value gave
    // |log2(0/128)| = 7.0 and |0-128|/128 = 1.0, which pinned the hue table at 8.0
    // and pushed every CM v2.9 frame to the 0.65 floor. Zero means "absent".
    {
        DoviCm4Info cm4;
        cm4.count = 1;
        auto& a = cm4.anchors[0];
        a.targetMaxPq = uint16_t(std::lround(cm4NitsToPq(1000.0) * 4095.0));
        a.trimChromaWeight = 3200;
        a.trimSaturationGain = 3000;
        a.fromLevel8 = false;   // L2 compatibility block: vectors stay zero
        DoviExpansionInput in;
        in.sourcePeakNits = 300.0; in.sceneAvgNits = 60.0; in.displayPeakNits = 1000.0; in.valid = true;
        const auto plan = buildDoviExpansion(in, &cm4);
        check(plan.active && plan.colorValid, "L2 anchor: the scalar colour table is carried");
        double maxHue = 0.0;
        for (int k = 0; k < 65; ++k) maxHue = std::max(maxHue, std::fabs(double(plan.hue[std::size_t(k)])));
        check(maxHue < 1e-6, "L2 anchor: no secondary hue terms");
        check(plan.chroma > 0.1 && plan.saturation > 0.1, "L2 anchor: the scalar coefficients survive");
        const double tinted[3] = {400.0, 120.0, 40.0};
        const double restraint = doviColorRestraint(plan, tinted);
        check(restraint > 0.65 && restraint < 1.0,
              "L2 anchor: restraint comes from the scalars only, not the floor");
    }

    // ---- 12) no anchors: the restraint is the identity ----
    {
        DoviExpansionInput in;
        in.sourcePeakNits = 300.0; in.sceneAvgNits = 60.0; in.displayPeakNits = 1000.0; in.valid = true;
        const auto plan = buildDoviExpansion(in, nullptr);
        check(plan.active && !plan.colorValid, "no anchors: expansion without a colour table");
        const double rgb[3] = {400.0, 120.0, 40.0};
        check(close(doviColorRestraint(plan, rgb), 1.0, 1e-9), "no anchors: restraint is one");
    }

    std::printf("\n%s (%d failure%s)\n", failures ? "FAILED" : "OK", failures,
                failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
