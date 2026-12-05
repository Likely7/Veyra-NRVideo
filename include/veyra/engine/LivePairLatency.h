#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <deque>
#include <optional>
#include <vector>

namespace veyra::engine {
// Observed readiness of earlier pairs bounds the phase of the next pair.
// Values are host-clock 100 ns; source PTS differences only supply spacing.
class LivePairLatency {
    struct Sample { int64_t time, delay; };
    static constexpr size_t kMaxSamples=64;
    std::deque<Sample> samples_;
    int64_t selected_=0;
public:
    // Beyond the 95th percentile of readiness; LiveArrivalSmoother::kLead100ns
    // takes part of it back on callback-anchored capture.
    static constexpr int64_t kMargin100ns=5000;
    void reset(){samples_.clear();selected_=0;}
    void observe(int64_t now,int64_t requiredDelay){
        if(requiredDelay<=0||requiredDelay>20000000)return;
        while(!samples_.empty()&&(samples_.size()>=kMaxSamples||samples_.front().time<now-10000000))samples_.pop_front();
        samples_.push_back({now,requiredDelay});
    }
    // Apply the floor from the actual pair's deadline geometry before
    // deciding if the same pair fits. Keep the original allowance cap.
    int64_t enforceAdmissionFloor(int64_t need,int64_t limit,std::optional<int64_t> transientPhase={}){
        const auto phase=std::min(std::max(transientPhase.value_or(selected_),need),limit);
        if(!transientPhase)selected_=phase;
        return phase;
    }
    int64_t select(int64_t now,int64_t legacyDelay,int64_t interval,unsigned multiplier,int64_t samplingAllowance=0,
                   bool slewCapturePhase=false,bool rememberPhase=true,bool fastSlew=false){
        if(interval<=0||multiplier<2){if(rememberPhase)selected_=0;return legacyDelay;}
        std::array<int64_t,kMaxSamples> current;
        size_t count=0;
        for(const auto& sample:samples_)if(sample.time>=now-10000000)current[count++]=sample.delay;
        const auto step = fastSlew ? std::max<int64_t>(15000, interval / multiplier / 4) :
            (slewCapturePhase ? std::max<int64_t>(2500, interval / multiplier / 32) :
            std::min<int64_t>(5000, interval / multiplier / 8));
        // A static map can change the pair interval in one step. Allow an
        // existing phase to descend without advancing a deadline by a slot.
        const auto limit = slewCapturePhase ? std::max(legacyDelay + samplingAllowance, selected_ - step) :
            legacyDelay + samplingAllowance;
        // A gap in readiness observations is expected when pairs are skipped.
        // Retain the last phase until enough new samples arrive.
        auto phase=std::min(selected_?selected_:legacyDelay,limit);
        const size_t minSamples = fastSlew ? 3 : 8;
        if(count>=minSamples){
            const auto index=(count*95+99)/100-1;
            std::nth_element(current.begin(),current.begin()+index,current.begin()+count);
            // 0.5 ms covers wake-up jitter with MMCSS. The allowance lets
            // readiness move past the legacy delay for deduplicated capture
            // and when interpolation needs extra time.
            const auto margin = fastSlew ? (kMargin100ns / 2) : kMargin100ns;
            const auto target=std::min(limit,current[index]+margin);
            phase=std::clamp(selected_?selected_-step:legacyDelay,target,limit);
        }
        if(rememberPhase)selected_=phase;
        return phase;
    }
};
// Extra time on a capture-card FG pair's deadlines, on top of the learned phase,
// so that 99 of 100 generated frames are ready by their deadline, never more than
// 1 ms (user, 2026-11-13: automatic, up to 1 ms). The phase sits at the 95th
// percentile of readiness once the callback anchor's lead has taken its margin
// back, so one generated frame in twenty was still in the GPU at its deadline,
// 0.1-0.4 ms late on T911 4K60 NR + DLSS/VFG 2X, and those set the 1% low. This
// learns how much later the late ones are: it rises quickly (0.1 ms a quarter
// second) when frames miss and gives latency back more slowly (0.04 ms) when they
// do not. The first 2 s after a start learn nothing: feature warmup reached 0.9 ms
// there and took 6 s to come back down (T911 run, 2026-11-13). A sample is the slack the frame would have had without the extra; the
// caller passes only frames whose readiness it observed by the deadline, or that
// it saw unfinished after it, never ones it simply looked at late.
class LiveDeadlineMargin {
    struct Sample { int64_t time, slack; };
    std::deque<Sample> samples_;
    int64_t extra_=kStart100ns,nextUpdate_=0,start_=0;
public:
    static constexpr int64_t kStart100ns=2500,kMax100ns=10000,kHeavyMax100ns=30000,kGuard100ns=500,kRise100ns=1000,kHeavyRise100ns=1500,kFall100ns=400;
    static constexpr int64_t kUpdate100ns=2500000,kFloor100ns=-20000,kAge100ns=40000000,kWarmup100ns=20000000,kHeavyWarmup100ns=8000000;
    // 24 fps 2X produces at most 96 generated frames in the 4 s window; 100 froze updates forever.
    static constexpr size_t kSamples=240,kMinSamples=48,kHeavyMinSamples=30;
    void reset(){samples_.clear();extra_=kStart100ns;nextUpdate_=0;start_=0;}
    int64_t extra()const{return extra_;}
    // deadline already includes `extra`, the margin this pair was given.
    // loadRatio (gpuP95 / interval): <= 0.72 keeps the 1.0 ms low-latency cap;
    // 0.72..0.92 smoothly expands up to 3.0 ms (1.2 ms in UltraLow) to absorb
    // 80-90% TDP/DWM jitter so VFG frames never expire or miss VBlank.
    void observe(int64_t now,int64_t deadline,int64_t ready,int64_t extra,double loadRatio=0.0,bool ultraLow=false){
        if(ready<=0||deadline<=0)return;
        if(!start_)start_=now;
        const bool heavy=std::isfinite(loadRatio)&&loadRatio>0.72;
        const int64_t warmup=heavy?kHeavyWarmup100ns:kWarmup100ns;
        if(now<start_+warmup)return;
        // One stall cannot outweigh the rest: cap individual lateness at 2 ms (4 ms under heavy load).
        const int64_t floor=heavy?-40000:kFloor100ns;
        const auto slack=std::max(floor,deadline-extra-ready);
        while(!samples_.empty()&&(samples_.size()>=kSamples||samples_.front().time<now-kAge100ns))samples_.pop_front();
        samples_.push_back({now,slack});
        const size_t minSamples=heavy?kHeavyMinSamples:kMinSamples;
        if(samples_.size()<minSamples||now<nextUpdate_)return;
        nextUpdate_=now+kUpdate100ns;
        std::vector<int64_t> values;values.reserve(samples_.size());
        for(const auto& sample:samples_)values.push_back(sample.slack);
        const auto index=values.size()/100;
        std::nth_element(values.begin(),values.begin()+std::ptrdiff_t(index),values.end());
        int64_t effectiveMax=kMax100ns;
        if(heavy){
            const double t=std::clamp((loadRatio-0.72)/0.18,0.0,1.0);
            const int64_t hi=ultraLow?12000:kHeavyMax100ns;
            effectiveMax=kMax100ns+int64_t(std::llround(t*double(hi-kMax100ns)));
        }
        const int64_t rise=heavy?kHeavyRise100ns:kRise100ns;
        const auto target=std::clamp(kGuard100ns-values[index],int64_t(0),effectiveMax);
        extra_=target>extra_?std::min(target,extra_+rise):std::max(target,extra_-kFall100ns);
    }
};
// A capture pair whose FG the budget rejects still shows its real frame at the
// FG phase, so FG can resume without a jump. After a second of nothing but
// rejections that phase only costs latency: VFG High 3X at 4K on an RTX 5070
// (2026-11-13, 30 fps game) had 98% of its pairs rejected and showed 30 fps
// 38-46 ms after the callback, ~2 ms without FG. A held pair shows its real frame
// as soon as it is ready. Entering and leaving are one uneven interval each.
//
// B3 (2.2.3 plan): while held, a pair the budget would admit is not run (the
// caller skips it and reports a dry-run admission here): its generated frames
// would only expire, since the phase is off. The 2.2.2 rule ran 8 such pairs in
// a row and restarted the count on any rejection. FG resumes on its phase after
// kResumePairs dry-run admissions in a row, judged against the last measured
// whole full-tier group (FgRecoveryBudget::canAdmitFull), so an aged-out FG
// estimate cannot fake one. A hold entered mostly on short pairs (a hitch or
// overlay samples, not cost) leaves at the first feasible full-span pair.
class LiveFgRejectionHold {
    int64_t rejectedSince_=0;
    unsigned admittedRun_=0,rejected_=0,shortRejected_=0;
    bool held_=false,shortHold_=false;
public:
    static constexpr int64_t kHold100ns=10000000;
    static constexpr int64_t kUltraLowHold100ns=4000000;
    static constexpr unsigned kResumePairs=3;
    void reset(){*this=LiveFgRejectionHold{};}
    bool held()const{return held_;}
    // One call per capture pair after its FG decision; true: show this pair's
    // real frame without the FG phase. admitted: the pair runs FG, or (while
    // held) its dry run fits. shortPair: a rejection for a pair spanning less
    // than 3/4 of the content beat.
    bool observe(int64_t now,bool admitted,bool ultraLow=false,bool shortPair=false){
        if(admitted){
            rejectedSince_=0;rejected_=shortRejected_=0;
            if(held_&&++admittedRun_<(shortHold_?1u:kResumePairs))return true;
            held_=false;shortHold_=false;admittedRun_=0;
            return false;
        }
        admittedRun_=0;
        if(!rejectedSince_)rejectedSince_=now;
        ++rejected_;shortRejected_+=shortPair;
        const int64_t limit=ultraLow?kUltraLowHold100ns:kHold100ns;
        if(!held_&&now-rejectedSince_>=limit){held_=true;shortHold_=shortRejected_*2>rejected_;}
        return held_;
    }
};
}
