#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace veyra::engine {
// PERMANENT INVARIANT (AGENTS.md — 60/120 Hz fixed-refresh frame pacing & 1% low):
//   1. NEVER remove or bypass symmetric bounded release (`safeReleaseFor`); slamming real
//      frames a full refresh early destroys Present() symmetry and collapses 1% low.
//   2. NEVER revert `kHardMiss100ns` to drop frames on minor jitter inside a conservative
//      latch window (causes guaranteed 30 fps stutter holes on 60 Hz panels).
//   3. NEVER weaken `EligibilityInput` / `eligible()` scope (must stay strictly live FG,
//      fixed-refresh Automatic sync, no VRR, no custom cap, no provider-owned presentation,
//      measured/fresh grid within +-2% of nominal, ratio in [0.9, 2.6], runway >= 3.0 ms).
//
// Fixed-refresh display-locked presentation for live frame generation.
//
// On a fixed-refresh panel, targeting the media deadline directly leaves little room
// before the hardware latch and makes a steady stream alternate between early and late
// display slots. PresentSink keeps each assigned refresh with sync interval 1, while
// the software phase determines the submission time within the previous refresh.
//
// DisplayLockedPacing assigns each frame to a target refresh and keeps its release at the
// natural schedule deadline whenever that deadline already has clean headroom before the latch;
// only when a deadline enters the latch danger zone does it advance the release into the safe
// window (`target - latch - expectedFlip - kReleaseSafety100ns`, clamped `>= vblank(target-1) + kGuard100ns`).
// This prevents beat-crossing "repeat + drop" slips WITHOUT slamming real frames 14+ ms early
// ahead of generated frames (preserving symmetric Present() cadence, 1% low, and 1-refresh latency):
// 1. Integer-ratio cadences (60@60, 59.94@60, 60@120, 120@120, 24@48/72/120/144) apply
//    continuity hysteresis across the latch band so clock-beat crossings produce at most a single
//    clean slip instead of burst oscillation.
// 2. Non-integer pulldown cadences (e.g. 60/90/120 fps on 144 Hz, rawStep = 2.4/1.6/1.2) preserve
//    natural floor/ceil pulldown steps without forcing Held onto round(rawStep) or flagging
//    ceil(rawStep) as Repeat, while still enforcing collision protection (`target < next`) and
//    early release.
// 3. Collision classification (`target < next`) only classifies Kind::Held when the frame's
//    natural refresh is the exact same refresh as the previous frame (`naturalIndex == lastIndex`)
//    and within kHoldBand100ns; a frame strictly earlier than lastTarget_ is always Kind::Behind.
// 4. Startup anchor grace suppresses generated-frame drops until `kAnchorFrames` clean OnTime
//    presents establish grid lock, preventing transient startup drop storms.
//
// Fixed-refresh Automatic mode only (never VRR, never non-FG streams).
class DisplayLockedPacing {
public:
    struct Grid { int64_t vblank=0; double period=0,latch=0; };          // 100 ns host clock
    enum class Kind { OnTime, Held, Repeat, Behind, TooLate };
    struct Decision {
        int64_t target=0;          // vblank the frame is meant for
        int64_t release=0;         // earliest Present() time that cannot replace the previous frame
        int64_t latest=0;          // Present() after this misses `target`
        bool drop=false;
        bool nearIntegerRatio=false;
        Kind kind=Kind::OnTime;
    };
    static constexpr int64_t kEarlyBand100ns=10000,kHoldBand100ns=3000;
    // Post-slip backward hold hysteresis (capped to 15% of period):
    // - After a Repeat beat crossing OR a near-latch late slip on a non-faster-than-panel
    //   integer cadence (e.g. 59.94@60 Hz where inline Present + flip crosses latch ~0.4-1.2 ms
    //   before deadline reaches latchOf(target)), hold same-refresh bounce-backs up to 1.5 ms
    //   for ~2.0 s (`kRepeatSlipGraceWindow100ns`, clamped to [60, 240] frames) so beat crossings
    //   never cascade into Behind drops or double crossings even with -200 ppm drift / phase jitter.
    // - On faster-than-panel streams (e.g. 60.06@60, 120.12@120) or mid-refresh late stalls,
    //   keep the tight 2-frame / 1.0 ms late grace so steady latency never drifts beyond +1.0 ms.
    static constexpr int64_t kRepeatSlipHoldBand100ns=15000,kLateSlipHoldBand100ns=10000;
    static constexpr int64_t kRepeatSlipGraceWindow100ns=20000000; // 2.0 s
    static constexpr int64_t kDriftMeasureSpan100ns=10000000;      // 1.0 s cadence drift window
    static constexpr int64_t kFasterDriftMargin100ns=3000;         // -0.3 ms/s (~-300 ppm) => faster than panel
    static constexpr unsigned kRepeatSlipGraceFrames=60,kRepeatSlipMaxGraceFrames=240,kLateSlipGraceFrames=2;
    // Released at least this long after the vblank before the target, never between latch and vblank.
    static constexpr int64_t kGuard100ns=3000;
    // Safety margin ahead of (latch + expectedFlip) before target vblank. Frames whose schedule
    // deadline is already earlier than (target - latch - expectedFlip - kReleaseSafety100ns)
    // stay at their natural deadline instead of jumping a full refresh early.
    static constexpr int64_t kReleaseSafety100ns=25000;
    static constexpr int64_t kReleasePhaseStep100ns=2000;
    static constexpr int64_t kGraphOverlapReserve100ns=30000;
    // Physical miss threshold before target vblank: only hard-drop a TooLate generated frame
    // once it has crossed past this cutoff so sub-ms jitter inside a conservative latch estimate
    // still gets a chance to scan out instead of creating a guaranteed 30 fps stutter hole.
    static constexpr int64_t kHardMiss100ns=2000;
    // Present() to flip-ready: prepared (pre-blitted) flip vs unprepared inline blit.
    static constexpr int64_t kPreparedFlip100ns=3500,kUnpreparedFlip100ns=10000;
    // Allow the existing 4 ms physical monitor poll time to report a predicted miss.
    static constexpr int64_t kScanoutReviewDelay100ns=50000;
    static constexpr int64_t kMultiRefreshHoldBand100ns=5000;
    // Forward jitter hold for multi-refresh cadences (2026-12-06, 60 fps on 120 Hz). The steady
    // forward hold below is measured from the continuity release, which on a short period sits a
    // whole refresh before the target: on 120 Hz it covered ~0.1 ms past the latch, so one late
    // capture arrival (PS5 PCIe card: p99 +2.1 ms, max +4.3 ms) at a beat crossing moved the grid
    // a refresh later and the next frames snapped back (3,1 ping-pong: 26 one-refresh frames and
    // 25 extra 25 ms holds in 600 s). A frame of a steady N>=2 cadence whose continuity slot is
    // reachable keeps it while its deadline is at most this far past that slot's latch (and half a
    // refresh), so each beat crosses once. Release timing is unchanged (safeReleaseFor).
    static constexpr int64_t kMultiRefreshForwardJitter100ns=40000;
    // Slower-than-panel multi-refresh content (59.94 fps pairs on 60/120 Hz) must slip one refresh per
    // beat. When a late original forces that slip early (its generated frame cannot reach the slot),
    // the following frames sit up to a few ms before the previous slot's latch until the drift catches
    // up; holding them there (instead of snapping back one refresh) keeps one slip per beat. Only for
    // measured slower-than-panel drift: on equal rates the hold would never be repaid.
    static constexpr int64_t kMultiRefreshPostSlipBand100ns=35000;
    static constexpr int64_t kMultiRefreshSlipGraceWindow100ns=40000000; // 4.0 s
    static constexpr int64_t kSlowerDriftMargin100ns=3000;              // +0.3 ms/s => slower than panel
    // Measured over 4 s, not 1 s: capture jitter at the two endpoints (+-2 ms) is larger than one
    // second of the 59.94-on-60/120 Hz beat drift (+1 ms/s).
    static constexpr int64_t kSlowDriftMeasureSpan100ns=40000000;
    // An established N>=2 cadence tolerates this much step jitter (in refreshes; a late original moves
    // the next generated frame by half of it, the original after it by the other half).
    static constexpr double kMultiRefreshCadenceJitter=0.40;
    static constexpr double kIntegerRatioTolerance=0.08,kMaxIntegerRatioTolerance=0.16;
    static constexpr double kNominalSlotJitter=0.26;
    static constexpr unsigned kAnchorFrames=3;

    struct EligibilityInput {
        bool appFg = false;
        bool liveStream = false;
        bool timelinePaced = false;
        bool pairFgHeld = false;
        bool disabled = false;
        bool hasLease = false;
        unsigned batchCount = 0;
        bool automaticSync = false;
        bool customOutputRate = false;
        bool providerOwnedPresentation = false;
        bool vrrSync = false;
        bool driverVrr = false;
        bool virtualGrid = false;
        bool gridMeasured = false;
        int64_t now100ns = 0;
        int64_t lastVblank100ns = 0;
        double period100ns = 0.0;
        double nominalPeriod100ns = 0.0;
        double latch100ns = 0.0;
        double sourceIntervalMs = 0.0;
    };

    static bool eligible(const EligibilityInput& in) {
        if (!in.appFg || !in.liveStream || !in.timelinePaced || in.pairFgHeld || in.disabled ||
            !in.hasLease || in.batchCount <= 1 || !in.automaticSync || in.customOutputRate ||
            in.providerOwnedPresentation || in.vrrSync || in.driverVrr) {
            return false;
        }
        const bool gridFresh = in.virtualGrid ||
            (in.lastVblank100ns > 0 && in.now100ns - in.lastVblank100ns < 10000000);
        const bool periodValid = (in.gridMeasured || in.virtualGrid) && in.period100ns >= 55000.0 &&
            (in.virtualGrid || (in.nominalPeriod100ns > 0.0 &&
                std::abs(in.period100ns - in.nominalPeriod100ns) <= 0.02 * in.nominalPeriod100ns));
        const double outputInterval = in.sourceIntervalMs * 10000.0 / double((std::max)(1u, in.batchCount));
        const double ratio = in.period100ns > 0.0 ? outputInterval / in.period100ns : 0.0;
        const double runway = in.period100ns - in.latch100ns - double(kGuard100ns + kPreparedFlip100ns);
        return gridFresh && periodValid && ratio >= 0.9 && ratio <= 2.6 && runway >= 30000.0;
    }

    void reset(){
        lastTarget_=0;lastDeadline_=0;postSlipBand_=0;lastReleaseLead_=0;
        predictedMissTarget_=0;
        anchoredCount_=0;postSlipGrace_=0;
        driftAnchorDeadline_=0;driftRefreshes_=0;lastStepInt_=0;fasterThanPanel_=false;slowerThanPanel_=false;slowAnchorDeadline_=0;slowRefreshes_=0;
    }
    bool locked()const{return lastTarget_!=0;}
    bool anchored()const{return anchoredCount_>=kAnchorFrames;}
    unsigned anchoredCount()const{return anchoredCount_;}
    bool awaitingScanoutConfirmation() const {return predictedMissTarget_!=0;}
    int64_t scanoutReviewTime() const {return predictedMissTarget_ ? predictedMissTarget_+kScanoutReviewDelay100ns : 0;}

    // The caller has matched the exact previous Present ID on this swapchain.
    // Correct an estimated one-refresh miss only when its intended slot was actually used.
    bool confirmPreviousVblank(int64_t shown,const Grid& grid){
        if(!predictedMissTarget_||shown<=0||grid.period<=0)return false;
        const bool usedIntendedSlot=std::abs(double(shown-predictedMissTarget_))<=grid.period/8.0;
        predictedMissTarget_=0;
        if(usedIntendedSlot)lastTarget_=shown;
        return usedIntendedSlot;
    }

    // Pure decision (no state mutation); call presented() after a frame is actually presented.
    // Optional `nextDeadline` (next frame in the same batch, e.g. real frame B after generated G):
    // when a generated frame on a stretched pair (e.g. 50 ms game drop on 60 Hz) hard-misses its
    // midpoint target refresh, if a free refresh slot exists strictly before `nextDeadline`'s
    // earliest target refresh, salvage G into that free slot instead of dropping it (prevents
    // doubling a 1-refresh game drop into a 2-refresh freeze).
    Decision decide(const Grid& grid,int64_t deadline,int64_t now,bool generated,
                    int64_t expectedFlip=kPreparedFlip100ns,int64_t allowance=kEarlyBand100ns,
                    int64_t nextDeadline=0,double nominalStep=0.0,
                    int64_t graphReserve=0)const{
        Decision d;
        if(grid.period<=0)return d;
        const double period=grid.period;
        const int64_t latchTicks=int64_t(std::llround(grid.latch));
        const auto vblankAt=[&](double index){return grid.vblank+int64_t(std::llround(index*period));};
        const auto latchOf=[&](int64_t vblank){return vblank-latchTicks-kPreparedFlip100ns;};
        double cadenceIndex=0.0;
        bool keepReleasePhase=false;
        const auto safeReleaseFor=[&](double idx,int64_t tgt){
            const int64_t earliestSafe=vblankAt(idx-1.0)+kGuard100ns;
            // Reserve the same worst-case flip time for both original and generated
            // frames. Preparation affects whether a slot is reachable, not its release phase.
            const int64_t safeLatest=std::max(earliestSafe,
                tgt-latchTicks-kUnpreparedFlip100ns-kReleaseSafety100ns-graphReserve);
            const int64_t mediaRelease=std::clamp(deadline,earliestSafe,safeLatest);
            if(!keepReleasePhase||idx!=cadenceIndex)return mediaRelease;
            const int64_t lead=std::clamp(tgt-mediaRelease,lastReleaseLead_-kReleasePhaseStep100ns,
                lastReleaseLead_+kReleasePhaseStep100ns);
            return std::clamp(tgt-lead,std::max(earliestSafe,mediaRelease-kEarlyBand100ns),
                std::min(safeLatest,mediaRelease+kEarlyBand100ns));
        };

        allowance=std::clamp<int64_t>(allowance,0,kEarlyBand100ns);
        const int64_t earliest=deadline-allowance;
        const double naturalIndex=std::ceil((double(earliest-grid.vblank)+grid.latch+double(kPreparedFlip100ns))/period);
        double targetIndex=naturalIndex;
        int64_t target=vblankAt(targetIndex);

        double lastIndex=0.0;
        if(lastTarget_){
            lastIndex=std::round(double(lastTarget_-grid.vblank)/period);
            const double rawStep=double(deadline-lastDeadline_)/period;
            const double nearestInt=std::max(1.0,std::round(rawStep));
            const double ratioTol=std::min(kMaxIntegerRatioTolerance,kIntegerRatioTolerance*nearestInt);
            // The transport cadence identifies steady integer slots despite short-term
            // timestamp jitter. Use the observed interval for true gaps and pulldown.
            const double slotJitter=(nearestInt>=2.0&&lastStepInt_==int64_t(nearestInt))
                ?kMultiRefreshCadenceJitter:kNominalSlotJitter;
            const bool steadyNominalSlot=std::abs(nominalStep-nearestInt)<ratioTol&&
                std::abs(rawStep-nearestInt)<slotJitter;
            const bool nearIntegerRatio=steadyNominalSlot||std::abs(rawStep-nearestInt)<ratioTol;
            d.nearIntegerRatio=nearIntegerRatio;

            const int64_t next=vblankAt(lastIndex+1.0);
            const int64_t lastVblank=vblankAt(lastIndex);
            const bool sameRefreshAsLast=int64_t(std::llround(naturalIndex))==int64_t(std::llround(lastIndex));

            if(nearIntegerRatio){
                cadenceIndex=lastIndex+nearestInt;
                keepReleasePhase=anchored()&&lastStepInt_==int64_t(nearestInt);
                const int64_t continuity=vblankAt(cadenceIndex);
                const int64_t continuityRelease=safeReleaseFor(lastIndex+nearestInt,continuity);
                const bool continuityReachable=std::max(now,continuityRelease)+expectedFlip<=continuity-latchTicks;
                const bool canAbsorbPhaseJitter=steadyNominalSlot&&targetIndex==cadenceIndex+1.0&&
                    deadline-continuityRelease<=int64_t(std::llround(period*0.75));
                const bool canAbsorbMultiRefreshJitter=steadyNominalSlot&&nearestInt>=2.0&&
                    lastStepInt_==int64_t(nearestInt)&&targetIndex==cadenceIndex+1.0&&
                    deadline-(latchOf(continuity)+allowance)<=
                        std::min<int64_t>(kMultiRefreshForwardJitter100ns,int64_t(std::llround(period*0.5)));
                if(target>continuity&&continuityReachable&&
                   (canAbsorbPhaseJitter||canAbsorbMultiRefreshJitter||deadline-(latchOf(continuity)+allowance)<=kHoldBand100ns)){
                    targetIndex=lastIndex+nearestInt;
                    target=continuity;
                    d.kind=Kind::Held;
                }else if(target<next){
                    const int64_t backwardHold=postSlipGrace_>0
                        ?std::max(kHoldBand100ns,std::min<int64_t>(postSlipBand_,int64_t(std::llround(period*0.15))))
                        :kHoldBand100ns;
                    // Only Held when targeting the exact same refresh as the previous frame within backwardHold
                    // relative to the non-optimistic latch (optimistic `allowance` must never pull a frame down
                    // into an occupied `lastIndex` only to condemn it as Behind).
                    // Strictly earlier than lastTarget_ (more than a full refresh behind) is ALWAYS Behind.
                    const bool boundedSlotHold=steadyNominalSlot&&continuityReachable&&
                        continuityRelease-deadline<=kEarlyBand100ns;
                    d.kind=(sameRefreshAsLast&&(boundedSlotHold||latchOf(lastVblank)-deadline<=backwardHold))
                        ?Kind::Held:Kind::Behind;
                    targetIndex=lastIndex+1.0;
                    target=next;
                }else if(target<continuity&&lastStepInt_==int64_t(std::llround(nearestInt))){
                    // Universal integer-multiple (N >= 2, e.g. 60@120, 60@180, 48@144, 72@144, 24@72/120/144)
                    // backward continuity hysteresis: only active when the prior step established the same
                    // N-refresh cadence (`lastStepInt_ == nearestInt`), never across a dropped-frame gap on
                    // a 1:1 stream (where a dropped G temporarily makes rawStep == 2). Prevents 3-1-3-1
                    // beat-crossing ping-pong when jitter or allowance steps pull a frame 1 refresh below
                    // `continuity` within `backwardHoldMult`.
                    const int64_t backwardHoldMult=postSlipGrace_>0
                        ?std::max(kMultiRefreshHoldBand100ns,slowerThanPanel_
                            ?std::min<int64_t>(std::max(postSlipBand_,kMultiRefreshPostSlipBand100ns),int64_t(std::llround(period*0.45)))
                            :std::min<int64_t>(postSlipBand_,int64_t(std::llround(period*0.30))))
                        :kMultiRefreshHoldBand100ns;
                    const double prevStepIndex=lastIndex+nearestInt-1.0;
                    const int64_t prevStepVblank=vblankAt(prevStepIndex);
                    const bool oneRefreshBelowContinuity=int64_t(std::llround(naturalIndex))==int64_t(std::llround(prevStepIndex));
                    const bool boundedSlotHold=steadyNominalSlot&&continuityReachable&&
                        continuityRelease-deadline<=kEarlyBand100ns;
                    if(oneRefreshBelowContinuity&&(boundedSlotHold||latchOf(prevStepVblank)-deadline<=backwardHoldMult)){
                        targetIndex=lastIndex+nearestInt;
                        target=continuity;
                        d.kind=Kind::Held;
                    }
                }else if(target>continuity){
                    d.kind=Kind::Repeat;
                }
            }else{
                // Non-integer pulldown (e.g., 60/90/120 fps on 144 Hz): preserve natural floor/ceil pulldown.
                const double pulldownMaxStep=std::max(1.0,std::ceil(rawStep));
                const int64_t pulldownMax=vblankAt(lastIndex+pulldownMaxStep);
                if(target<next){
                    d.kind=(sameRefreshAsLast&&latchOf(lastVblank)-deadline<=kHoldBand100ns)
                        ?Kind::Held:Kind::Behind;
                    targetIndex=lastIndex+1.0;
                    target=next;
                }else if(target>pulldownMax){
                    d.kind=Kind::Repeat;
                }
            }
        }

        d.target=target;
        d.release=safeReleaseFor(targetIndex,target);
        d.latest=latchOf(target);
        const int64_t presentAt=std::max(now,d.release);
        if(presentAt>target-latchTicks)d.kind=Kind::TooLate;
        // Suppress generated-frame drops until startup pipeline settle has cleanly anchored.
        bool hardTooLate=(d.kind==Kind::TooLate)&&(presentAt>=target-kHardMiss100ns);
        // Stretched-pair salvage: if a generated frame would otherwise drop (hardTooLate or Behind),
        // retarget it into a free refresh slot strictly before `nextDeadline`'s earliest refresh
        // instead of dropping it and doubling the visible stall.
        if(generated&&(hardTooLate||d.kind==Kind::Behind)&&nextDeadline>deadline){
            const double earliestReachableIdx=std::ceil((double(now+expectedFlip-grid.vblank)+grid.latch)/period);
            double salvageIdx=std::max(hardTooLate?targetIndex+1.0:targetIndex,earliestReachableIdx);
            if(lastTarget_)salvageIdx=std::max(salvageIdx,lastIndex+1.0);
            const int64_t nextEarliest=nextDeadline-allowance-kHoldBand100ns;
            const double nextNaturalIdx=std::ceil((double(nextEarliest-grid.vblank)+grid.latch+double(kPreparedFlip100ns))/period);
            if(int64_t(std::llround(salvageIdx))<int64_t(std::llround(nextNaturalIdx))){
                const int64_t salvageTarget=vblankAt(salvageIdx);
                const int64_t salvageRelease=safeReleaseFor(salvageIdx,salvageTarget);
                if(std::max(now,salvageRelease)+expectedFlip<=salvageTarget-latchTicks){
                    targetIndex=salvageIdx;
                    target=salvageTarget;
                    d.target=salvageTarget;
                    d.release=salvageRelease;
                    d.latest=latchOf(salvageTarget);
                    d.kind=(!lastTarget_||int64_t(std::llround(salvageIdx))>int64_t(std::llround(lastIndex))+1)
                        ?Kind::Repeat:Kind::Held;
                    hardTooLate=false;
                }
            }
        }
        d.drop=generated&&(anchoredCount_>=kAnchorFrames)&&(d.kind==Kind::Behind||hardTooLate);
        return d;
    }

    void presented(const Decision& d,int64_t deadline,int64_t presentTime,const Grid& grid){
        const int64_t latchTicks=int64_t(std::llround(grid.latch));
        const bool late=presentTime>d.target-latchTicks;
        predictedMissTarget_=0;
        // Measure long-horizon cadence drift over >=1 s of continuous near-integer steps so we
        // distinguish slower/equal-to-panel beat slips (59.94@60, 59.94@120, 119.88@120) from
        // faster-than-panel streams (60.06@60, 60.06@120, 120.12@120) without jitter false trips.
        double contentStepPeriod=grid.period;
        if(lastDeadline_&&grid.period>0.0){
            const double rawStep=double(deadline-lastDeadline_)/grid.period;
            const double nearestInt=std::max(1.0,std::round(rawStep));
            const double ratioTol=std::min(kMaxIntegerRatioTolerance,kIntegerRatioTolerance*nearestInt);
            // An established multi-refresh cadence (N>=2, e.g. 60 fps on 120 Hz) is not broken by one
            // capture-jittered step: with the PS5 PCIe card a late original (+2..+4 ms) moves the pair
            // midpoint by half of it, so steps of 1.8/2.2 refreshes are routine on 120 Hz. Resetting
            // lastStepInt_ there disabled the backward continuity hold below and let the next frame snap
            // back one refresh (1-refresh + extra 3-refresh ping-pong at beat crossings, 2026-12-06).
            // A true gap or a cadence change still moves the step by >= kNominalSlotJitter.
            const int64_t stepInt=std::abs(rawStep-nearestInt)<ratioTol?int64_t(std::llround(nearestInt))
                :(lastStepInt_>=2&&std::abs(rawStep-double(lastStepInt_))<kMultiRefreshCadenceJitter?lastStepInt_:0);
            if(stepInt>0){
                lastStepInt_=stepInt;
                contentStepPeriod=grid.period*double(stepInt);
                if(driftRefreshes_==0)driftAnchorDeadline_=lastDeadline_;
                driftRefreshes_+=lastStepInt_;
                const double expectedSpan=double(driftRefreshes_)*grid.period;
                if(expectedSpan>=double(kDriftMeasureSpan100ns)){
                    const double actualSpan=double(deadline-driftAnchorDeadline_);
                    fasterThanPanel_=(actualSpan<expectedSpan-double(kFasterDriftMargin100ns));
                    driftAnchorDeadline_=deadline;
                    driftRefreshes_=0;
                }
                if(slowRefreshes_==0)slowAnchorDeadline_=lastDeadline_;
                slowRefreshes_+=stepInt;
                const double slowExpected=double(slowRefreshes_)*grid.period;
                if(slowExpected>=double(kSlowDriftMeasureSpan100ns)){
                    const double slowActual=double(deadline-slowAnchorDeadline_);
                    slowerThanPanel_=slowActual>slowExpected+double(kSlowerDriftMargin100ns)*slowExpected/1e7;
                    slowAnchorDeadline_=deadline;
                    slowRefreshes_=0;
                }
            }else{
                lastStepInt_=0;
                driftRefreshes_=0;
                slowRefreshes_=0;
                slowerThanPanel_=false;
            }
        }
        if(late&&grid.period>0){
            const double actualIndex=std::ceil((double(presentTime-grid.vblank)+grid.latch)/grid.period);
            const int64_t actualVblank=grid.vblank+int64_t(std::llround(actualIndex*grid.period));
            const int64_t nextVblank=d.target+int64_t(std::llround(grid.period));
            lastTarget_=std::max(nextVblank,actualVblank);
            if(lastTarget_==nextVblank)predictedMissTarget_=d.target;
        }else{
            lastTarget_=d.target;
        }
        lastDeadline_=deadline;
        lastReleaseLead_=d.target-d.release;
        const int64_t graceWindow=(slowerThanPanel_&&lastStepInt_>=2)?kMultiRefreshSlipGraceWindow100ns:kRepeatSlipGraceWindow100ns;
        const unsigned beatGraceFrames=contentStepPeriod>0.0
            ?std::clamp<unsigned>(unsigned(std::ceil(double(graceWindow)/contentStepPeriod)),
                kRepeatSlipGraceFrames,kRepeatSlipMaxGraceFrames)
            :kRepeatSlipGraceFrames;
        const int64_t latchOfTarget=d.target-latchTicks-kPreparedFlip100ns;
        const bool nearLatchBeatSlip=late&&!fasterThanPanel_&&(latchOfTarget-deadline<=kRepeatSlipHoldBand100ns);
        if(d.kind==Kind::Repeat||nearLatchBeatSlip){
            postSlipGrace_=std::max(postSlipGrace_,beatGraceFrames);
            postSlipBand_=std::max(postSlipBand_,kRepeatSlipHoldBand100ns);
        }else if(late){
            if(postSlipGrace_==0)postSlipBand_=kLateSlipHoldBand100ns;
            postSlipGrace_=std::max(postSlipGrace_,kLateSlipGraceFrames);
        }else if(postSlipGrace_>0){
            if(--postSlipGrace_==0)postSlipBand_=0;
        }
        if(!late&&d.kind==Kind::OnTime){
            if(anchoredCount_<kAnchorFrames)++anchoredCount_;
        }else if(anchoredCount_<kAnchorFrames&&(late||d.kind==Kind::Behind||d.kind==Kind::TooLate)){
            anchoredCount_=0;
        }
    }

private:
    int64_t lastTarget_=0,lastDeadline_=0,postSlipBand_=0,driftAnchorDeadline_=0,driftRefreshes_=0,lastStepInt_=0;
    int64_t slowAnchorDeadline_=0,slowRefreshes_=0;
    int64_t lastReleaseLead_=0;
    int64_t predictedMissTarget_=0;
    unsigned anchoredCount_=0,postSlipGrace_=0;
    bool fasterThanPanel_=false,slowerThanPanel_=false;
};

// Learns how far before its deadline this stream's generated frames are reliably flip-ready:
// 5th percentile of (deadline - flipReady) over the last 120 generated frames, minus 0.2 ms,
// bounded to [0, kEarlyBand100ns] and stepped in 0.1 ms increments.
class LockEarlyAllowance {
    std::array<int64_t,120> samples_{};
    size_t count_=0,next_=0;
    int64_t value_=0;
public:
    static constexpr size_t kMinSamples=30;
    static constexpr int64_t kMargin100ns=2000,kStep100ns=1000;
    void reset(){samples_.fill(0);count_=next_=0;value_=0;}
    int64_t value()const{return value_;}
    void observe(int64_t slack){
        samples_[next_]=slack;next_=(next_+1)%samples_.size();count_=std::min(count_+1,samples_.size());
        if(count_<kMinSamples)return;
        auto values=samples_;
        const auto index=count_/20;
        std::nth_element(values.begin(),values.begin()+std::ptrdiff_t(index),values.begin()+std::ptrdiff_t(count_));
        const int64_t target=std::clamp<int64_t>(values[index]-kMargin100ns,0,DisplayLockedPacing::kEarlyBand100ns);
        if(target>=value_+kStep100ns||target<=value_-kStep100ns||(target==0&&value_!=0&&target<value_))value_=target;
    }
};
}
