#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace veyra::engine {
// Fixed-refresh display-locked presentation for live frame generation.
//
// With Present(0,0) on a fixed-refresh panel, every refresh scans out the newest frame that was
// flip-ready before its latch, dropping any earlier unshown present. Presenting strictly at the
// schedule deadline leaves sub-millisecond margin whenever the deadline sits near a latch, causing
// "repeat one refresh + drop one frame" beat slips even while submission FPS reads steady.
//
// DisplayLockedPacing assigns each frame to a target refresh and releases it as soon as the
// preceding refresh has started (`vblank(targetIndex - 1) + kGuard100ns`), growing flip margin
// from <1 ms to most of a refresh without changing which refresh shows which frame:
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
    // Released this long after the vblank before the target, never between latch and vblank.
    static constexpr int64_t kGuard100ns=3000;
    // Present() to flip-ready: prepared (pre-blitted) flip vs unprepared inline blit.
    static constexpr int64_t kPreparedFlip100ns=3500,kUnpreparedFlip100ns=22000;
    static constexpr double kIntegerRatioTolerance=0.08;
    static constexpr unsigned kAnchorFrames=3;

    void reset(){lastTarget_=0;lastDeadline_=0;anchoredCount_=0;}
    bool locked()const{return lastTarget_!=0;}
    bool anchored()const{return anchoredCount_>=kAnchorFrames;}
    unsigned anchoredCount()const{return anchoredCount_;}

    // Pure decision (no state mutation); call presented() after a frame is actually presented.
    Decision decide(const Grid& grid,int64_t deadline,int64_t now,bool generated,
                    int64_t expectedFlip=kPreparedFlip100ns,int64_t allowance=kEarlyBand100ns)const{
        Decision d;
        if(grid.period<=0)return d;
        const double period=grid.period;
        const int64_t latchTicks=int64_t(std::llround(grid.latch));
        const auto vblankAt=[&](double index){return grid.vblank+int64_t(std::llround(index*period));};
        const auto latchOf=[&](int64_t vblank){return vblank-latchTicks-kPreparedFlip100ns;};

        allowance=std::clamp<int64_t>(allowance,0,kEarlyBand100ns);
        const int64_t earliest=deadline-allowance;
        const double naturalIndex=std::ceil((double(earliest-grid.vblank)+grid.latch+double(kPreparedFlip100ns))/period);
        double targetIndex=naturalIndex;
        int64_t target=vblankAt(targetIndex);

        if(lastTarget_){
            const double lastIndex=std::round(double(lastTarget_-grid.vblank)/period);
            const double rawStep=double(deadline-lastDeadline_)/period;
            const double nearestInt=std::max(1.0,std::round(rawStep));
            const bool nearIntegerRatio=std::abs(rawStep-nearestInt)<kIntegerRatioTolerance;
            d.nearIntegerRatio=nearIntegerRatio;

            const int64_t next=vblankAt(lastIndex+1.0);
            const int64_t lastVblank=vblankAt(lastIndex);
            const bool sameRefreshAsLast=int64_t(std::llround(naturalIndex))==int64_t(std::llround(lastIndex));

            if(nearIntegerRatio){
                const int64_t continuity=vblankAt(lastIndex+nearestInt);
                const int64_t continuityRelease=vblankAt(lastIndex+nearestInt-1.0)+kGuard100ns;
                const bool continuityReachable=std::max(now,continuityRelease)+expectedFlip<=continuity-latchTicks;
                if(target>continuity&&deadline-(latchOf(continuity)+allowance)<=kHoldBand100ns&&continuityReachable){
                    targetIndex=lastIndex+nearestInt;
                    target=continuity;
                    d.kind=Kind::Held;
                }else if(target<next){
                    // Only Held when targeting the exact same refresh as the previous frame within kHoldBand100ns.
                    // Strictly earlier than lastTarget_ (more than a full refresh behind) is ALWAYS Behind.
                    d.kind=(sameRefreshAsLast&&latchOf(lastVblank)+allowance-deadline<=kHoldBand100ns)
                        ?Kind::Held:Kind::Behind;
                    targetIndex=lastIndex+1.0;
                    target=next;
                }else if(target>continuity){
                    d.kind=Kind::Repeat;
                }
            }else{
                // Non-integer pulldown (e.g., 60/90/120 fps on 144 Hz): preserve natural floor/ceil pulldown.
                const double pulldownMaxStep=std::max(1.0,std::ceil(rawStep));
                const int64_t pulldownMax=vblankAt(lastIndex+pulldownMaxStep);
                if(target<next){
                    d.kind=(sameRefreshAsLast&&latchOf(lastVblank)+allowance-deadline<=kHoldBand100ns)
                        ?Kind::Held:Kind::Behind;
                    targetIndex=lastIndex+1.0;
                    target=next;
                }else if(target>pulldownMax){
                    d.kind=Kind::Repeat;
                }
            }
        }

        d.target=target;
        d.release=vblankAt(targetIndex-1.0)+kGuard100ns;
        d.latest=latchOf(target);
        if(std::max(now,d.release)>target-latchTicks)d.kind=Kind::TooLate;
        // Suppress generated-frame drops until startup pipeline settle has cleanly anchored.
        d.drop=generated&&(anchoredCount_>=kAnchorFrames)&&(d.kind==Kind::Behind||d.kind==Kind::TooLate);
        return d;
    }

    void presented(const Decision& d,int64_t deadline,int64_t presentTime,const Grid& grid){
        const bool late=presentTime>d.target-int64_t(std::llround(grid.latch));
        lastTarget_=late&&grid.period>0?d.target+int64_t(std::llround(grid.period)):d.target;
        lastDeadline_=deadline;
        if(!late&&d.kind==Kind::OnTime){
            if(anchoredCount_<kAnchorFrames)++anchoredCount_;
        }else if(anchoredCount_<kAnchorFrames&&(late||d.kind==Kind::Behind||d.kind==Kind::TooLate)){
            anchoredCount_=0;
        }
    }

private:
    int64_t lastTarget_=0,lastDeadline_=0;
    unsigned anchoredCount_=0;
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
