#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <optional>

namespace veyra::engine {
// Revision-scoped costs survive temporal-history resets. Old GPU pressure
// expires by wall time, rather than requiring successful FG to replace it.
class FgRecoveryBudget {
    struct Sample {int64_t time;double ms;};
    static constexpr size_t kMaxSamples=64;
    std::deque<Sample> base_,fg_,warmup_;
    // A dual pipeline has two service times but only one end-to-end deadline.
    // Keep raw per-device samples. max(P,C)-FG is not an enhancement cost:
    // it grows as soon as a 4x group steps down to 2x on the consumer.
    struct PipelineSamples { std::deque<Sample> producer, consumerBase; };
    std::optional<PipelineSamples> pipeline_;
    std::optional<std::deque<Sample>> first_,midpoint_;
    bool limited_=false;
    unsigned recoveryPairs_=0;
    double baseEwma_=0.0, overloadBaseSnapshot_=0.0;
    bool hasBaseEwma_=false;
    // B2 (revised after review): the base cost with the overload's FG stepped down, the
    // mean of the first kSnapshotGroups groups after the step-down. Snapshotting at the
    // step-down itself took a base that still carried FG overhead (field log: 3.4 ms with
    // FG, 1.45 ms without), so stopping FG alone read as "cooled" and woke the probe loop.
    static constexpr unsigned kSnapshotGroups=8;
    bool snapshotPending_=false;
    unsigned pendingGroups_=0;
    double pendingSum_=0.0;
    int64_t lastFullEvalAt_=0;
    // Last measured whole full-tier group (base + FG GPU time) and when (P0-2): kept
    // after a step-down so cooldown decisions and logs never fall back to the base
    // cost alone (2.2.3 logged predictedFullMs=0.21 for a 33 ms 4K VFG High 3X pair).
    double lastFullMs_=0;
    int64_t lastFullAt_=0;
    bool recordAdmission(bool fits){
        if(!fits){limited_=true;recoveryPairs_=0;return false;}
        if(limited_&&++recoveryPairs_>=2){limited_=false;recoveryPairs_=0;}
        return true;
    }
    static void add(std::deque<Sample>& values,int64_t now,double ms){
        if(!std::isfinite(ms)||ms<0)return;
        while(!values.empty()&&(values.size()>=kMaxSamples||values.front().time<now-10000000))values.pop_front();
        values.push_back({now,ms});
    }
    static std::optional<double> p95(const std::deque<Sample>& values,int64_t now,int64_t age){
        std::array<double,kMaxSamples> current;
        size_t count=0;
        for(const auto& sample:values)if(sample.time>=now-age)current[count++]=sample.ms;
        if(!count)return {};
        const auto index=(count*95+99)/100-1;
        std::nth_element(current.begin(),current.begin()+index,current.begin()+count);
        return current[index];
    }
public:
    void reset(){pipeline_.reset();base_.clear();fg_.clear();warmup_.clear();first_.reset();midpoint_.reset();limited_=false;recoveryPairs_=0;baseEwma_=0.0;overloadBaseSnapshot_=0.0;hasBaseEwma_=false;lastFullEvalAt_=0;lastFullMs_=0;lastFullAt_=0;snapshotPending_=false;pendingGroups_=0;pendingSum_=0.0;}
    void fgCost(double ms,int64_t now){add(fg_,now,ms);}
    void observeSingleInterpolation(double ms,int64_t now,bool midpoint){
        auto& samples=midpoint?midpoint_:first_;
        if(!samples)samples.emplace();
        add(*samples,now,ms);
    }
    // A 3X prefix includes the pair preparation and the first output. Use the
    // larger of that measurement and the actual midpoint when both are recent.
    std::optional<double> singleInterpolationCost(int64_t now)const{
        const auto first=first_?p95(*first_,now,20000000):std::nullopt;
        const auto midpoint=midpoint_?p95(*midpoint_,now,20000000):std::nullopt;
        if(first&&midpoint)return std::max(*first,*midpoint);
        return first?first:midpoint;
    }
    // fgCostComparable=false marks a group whose FG stage did less work than a
    // full group (a reduced 2X group): its FG time must not lower the
    // full-group FG estimate. Its BASE cost is still recorded - the base work
    // is per source frame and does not depend on the multiplier. Excluding the
    // base cost too starved the model: with ~40% of groups reduced, base_ and
    // fg_ only ever saw the expensive full groups, the estimate stayed high,
    // more groups were rejected, and more reductions followed (measured
    // 2026-09-22: full admissions halved, 550 -> 348, net -10% presented).
    void complete(std::optional<double> measuredMs,bool evaluated,bool warmup,int64_t now,std::optional<double> measuredFg={},bool fgCostComparable=true){
        if(pipeline_)reset();
        observeGroup(measuredMs,evaluated,warmup,now,measuredFg,fgCostComparable);
    }
    void completeDual(std::optional<double> producerMs,std::optional<double> consumerMs,bool evaluated,
                      bool warmup,int64_t now,std::optional<double> measuredFg={},bool fgCostComparable=true){
        const auto valid=[](std::optional<double> ms){return ms&&std::isfinite(*ms)&&*ms>=0;};
        if(!valid(producerMs)||!valid(consumerMs)||(evaluated&&!valid(measuredFg)))return;
        if(!pipeline_){reset();pipeline_.emplace();}
        const double generation=evaluated?*measuredFg:0.0;
        const double base=std::max(0.0,*consumerMs-generation);
        if(!warmup){
            add(pipeline_->producer,now,*producerMs);
            add(pipeline_->consumerBase,now,base);
        }
        // Frame B must finish both stages in order before its last subframe
        // can be shown. Only adjacent pairs overlap, never a frame with itself.
        observeGroup(*producerMs+base+generation,evaluated,warmup,now,measuredFg,fgCostComparable);
        if(evaluated&&!warmup&&fgCostComparable)
            lastFullMs_=std::max(*producerMs,base+generation);
    }
    std::optional<double> producerCost(int64_t now)const{
        return pipeline_?p95(pipeline_->producer,now,10000000):std::nullopt;
    }
    std::optional<double> consumerBaseCost(int64_t now)const{
        return pipeline_?p95(pipeline_->consumerBase,now,10000000):std::nullopt;
    }
    double throughputMs(int64_t now,double estimatedFg,double blit)const{
        const double downstream=std::max(0.0,estimatedFg)+std::max(0.0,blit);
        if(pipeline_){
            const auto p=producerCost(now),c=consumerBaseCost(now);
            if(p&&c)return std::max(*p,*c+downstream);
        }
        return baseCost(now).value_or(0)+downstream;
    }
private:
    void observeGroup(std::optional<double> measuredMs,bool evaluated,bool warmup,int64_t now,
                      std::optional<double> measuredFg,bool fgCostComparable){
        // Missing GPU timestamps are unknown, not CPU polling delay. Let old
        // samples expire; admission still checks each batch's real deadline.
        if(warmup){if(evaluated&&measuredMs)add(warmup_,now,*measuredMs);return;}
        if(evaluated&&measuredFg&&fgCostComparable)fgCost(*measuredFg,now);
        if(!measuredMs)return;
        if(evaluated&&fgCostComparable&&std::isfinite(*measuredMs)&&*measuredMs>0){lastFullMs_=*measuredMs;lastFullAt_=now;}
        const double ms=*measuredMs;
        const auto extra=evaluated?(measuredFg?measuredFg:p95(fg_,now,20000000)):std::optional<double>(0);
        // If a generated batch lacks a GPU timing, retain its whole measured
        // completion as conservative base cost; never assume free FG.
        const double baseSample=std::max(0.0,ms-extra.value_or(0));
        add(base_,now,baseSample);
        if(!hasBaseEwma_){baseEwma_=baseSample;hasBaseEwma_=true;}
        else baseEwma_+=(baseSample>baseEwma_?0.24:0.20)*(baseSample-baseEwma_);
        if(snapshotPending_){
            pendingSum_+=baseSample;
            if(++pendingGroups_>=kSnapshotGroups){overloadBaseSnapshot_=pendingSum_/double(pendingGroups_);snapshotPending_=false;}
        }
    }
    // Live Base-Cost Thermometer: base work (NR/SR/Color/Flow) runs on EVERY frame
    // even when FG is stepped down or skipped. A >=1.5 ms drop in base EWMA proves
    // a transient scene/thermal spike ended so FG can resume within ~160 ms instead
    // of waiting through a 2..32 s backoff.
public:
    void noteStepDown(int64_t now){
        if(overloadBaseSnapshot_<=0.0&&!snapshotPending_){snapshotPending_=true;pendingGroups_=0;pendingSum_=0.0;}
        if(!lastFullEvalAt_)lastFullEvalAt_=now;
    }
    void noteFullEval(int64_t now){
        overloadBaseSnapshot_=0.0;snapshotPending_=false;pendingGroups_=0;pendingSum_=0.0;
        lastFullEvalAt_=now;
    }
    // B2 (2.2.3 plan): relative to the snapshot. A fixed 1.5 ms drop never came
    // for a user whose base work (no NR) is 1-2 ms: holds and cooldowns then ran
    // their whole 2-8 s (or 8-64 s) however soon the overload ended.
    bool baseCooled()const{
        return overloadBaseSnapshot_>0.0&&hasBaseEwma_&&
            baseEwma_<=overloadBaseSnapshot_-std::max(0.3,overloadBaseSnapshot_*0.15);
    }
    // Proactive sustainability check: prevents a genuinely over-budget full tier (e.g.
    // 34.4 ms on a 33.3 ms budget) from queueing up, saturating the GPU at 100%, and causing
    // expired VFG frames or desktop freezes. Note that predicted() sums two independent P95s
    // (base + FG) and presentMs is a third P95, and normal 2-batch pipelining routinely has
    // 1-10 ms in flight even when the workload comfortably fits within one frame interval;
    // only tighten the threshold when queued GPU work actually builds up (>60% of budget).
    bool sustainableForInterval(int64_t now,int64_t nominalInterval,double presentMs,double queuedMs)const{
        const auto pred=predicted(now,false);
        if(!pred||nominalInterval<=0)return true;
        const double budgetMs=double(nominalInterval)/10000.0;
        const double limit=queuedMs>budgetMs*0.60?budgetMs*0.98:budgetMs*1.005;
        if(pipeline_)return throughputMs(now,p95(fg_,now,20000000).value_or(0),presentMs)<=limit;
        return (*pred+std::max(0.0,presentMs))<=limit;
    }
    std::optional<double> predicted(int64_t now,bool warmingHistory=false)const{
        // Use a measured whole warmup, never divide MFG cost by its multiplier.
        // Until measured, retain the conservative steady-work estimate.
        if(warmingHistory)if(auto cost=p95(warmup_,now,10000000))return cost;
        const auto base=baseCost(now);
        if(!base)return {};
        return *base+p95(fg_,now,20000000).value_or(0);
    }
    std::optional<double> baseCost(int64_t now)const{return p95(base_,now,10000000);}
    // Period for a full group at steady state. predicted(), in contrast,
    // always returns per-input latency for the deadline and phase estimators.
    std::optional<double> lastFullCost()const{return lastFullAt_?std::optional<double>(lastFullMs_):std::nullopt;}
    int64_t lastFullCostAt()const{return lastFullAt_;}
    std::optional<double> predictedFull(int64_t now)const{
        const auto fg=p95(fg_,now,20000000);const auto base=baseCost(now);
        if(fg&&base)return pipeline_?throughputMs(now,*fg,0.0):*base+*fg;
        return lastFullCost();
    }
    // A/B interpolation needs B first; enhancement of B is additional work.
    // Schedule its measured base cost before the subframe cadence, bounded to
    // one source interval. Sample before submitting this pair, never at ready.
    int64_t processingAllowance(int64_t now,int64_t interval)const{
        return int64_t(std::min(double(std::max<int64_t>(0,interval)),baseCost(now).value_or(0)*10000));
    }
    // Capture pairs (LivePairLatency): how far the learned phase may go past
    // interval + base cost. A generated frame also waits for its own
    // interpolation: VFG High 2X at 4K is 16 ms on an RTX 5070, more than half a
    // 30 fps interval, and 60->30 pairs capped at the base cost showed 36-55% of
    // their generated frames late (2026-11-13). Only while base + FG fit in one
    // source interval: a group the GPU cannot sustain must not earn later
    // deadlines, and with them more admissions.
    int64_t phaseAllowance(int64_t now,int64_t interval,bool overlap=false)const{
        // A group whose base + FG cost no longer fits one source interval earns no
        // later deadline at all. The 2.2.3 overhaul tapered this over 1.00-1.10x,
        // which let a capture pair run up to 10% over budget indefinitely (capture has
        // no file-style sustainability cooldown); restored to 2.2.2 (P0-5, A2).
        const auto load=fullLoadRatio(now,interval,overlap);
        return load&&*load<=1.0?fgCost100ns(now):0;
    }
    // (base + FG) / interval for PhaseAllowanceHysteresis; empty without both costs.
    std::optional<double> fullLoadRatio(int64_t now,int64_t interval,bool overlap=false)const{
        const auto base=baseCost(now);const auto fg=p95(fg_,now,20000000);
        if(!base||!fg||interval<=0)return {};
        // This tests only whether adjacent groups fit. Admission still needs
        // the full serial prediction for the current source frame.
        if(overlap&&pipeline_)return throughputMs(now,*fg,0.0)*10000/double(interval);
        return (*base+*fg)*10000/double(interval);
    }
    // LivePairLatency learns actual subframe readiness. Limit its extra
    // sampling range to one output slot and leave half a slot free before the
    // two-group queue fills. No fixed delay is added to a ready frame.
    static int64_t dualPhaseLimit(int64_t interval,unsigned multiplier,int64_t legacy,int64_t extra){
        if(interval<=0||multiplier<3||interval>10000000)return 0;
        const auto slot=interval/multiplier;
        return std::clamp<int64_t>(2*interval-slot/2-legacy-extra,0,slot);
    }
    int64_t fgCost100ns(int64_t now)const{return int64_t(p95(fg_,now,20000000).value_or(0)*10000);}
    // The minimal signed deadline lead, in host-clock ticks, with the
    // same grace and CPU/queue accounting as the capture admission check.
    int64_t requiredDeadlineLead(int64_t now,double elapsed,double present,bool warmingHistory=false,double queuedMs=0)const{
        const auto cost=predicted(now,warmingHistory);
        // FG has not been submitted at admission. CPU time can at most cover
        // the base work; it must never erase the cost of future FG calls.
        const double queued=std::isfinite(queuedMs)?std::max(0.0,queuedMs):0.0;
        const double progress=std::clamp(std::isfinite(elapsed)?elapsed:0.0,0.0,queued+baseCost(now).value_or(0));
        const double need=std::max(0.0,queued+cost.value_or(0)-progress)+std::max(0.0,present);
        return int64_t(std::ceil((need-10.0)*10000));
    }
    bool canAdmit(int64_t now,int64_t deadline,double elapsed,double present,bool warmingHistory=false,double queuedMs=0)const{
        return deadline-now>=requiredDeadlineLead(now,elapsed,present,warmingHistory,queuedMs);
    }
    // B3: whether the full-group FG cost estimate still has samples (its window is
    // 2 s). While LiveFgRejectionHold holds, pairs are not run, so it ages out and
    // admission would see the base cost alone. A held pair is a dry run only while
    // this is true.
    bool fgEstimateFresh(int64_t now)const{return p95(fg_,now,20000000).has_value();}
    bool admit(int64_t now,int64_t deadline,double elapsed,double present,bool warmingHistory=false,double queuedMs=0){
        return admitBy(deadline,now+requiredDeadlineLead(now,elapsed,present,warmingHistory,queuedMs));
    }
    bool admitBy(int64_t deadline,int64_t earliestDeadline){
        return recordAdmission(deadline>=earliestDeadline);
    }
    // strictFirstOutput=false reproduces the 1.4.0 rule: only the whole group
    // against its last deadline. true additionally requires the first output to
    // reach its own deadline; see EnhancementSettings::fgStrictAdmission.
    bool admitFile(int64_t now,int64_t firstDeadline,int64_t lastDeadline,int64_t outputInterval,
                   double elapsed,double present,std::optional<double> firstFgMs,bool warmingHistory,double queuedMs,
                   bool strictFirstOutput=true){
        const auto whole=predicted(now,warmingHistory),base=baseCost(now);
        if(warmingHistory||!whole||!base||!firstFgMs||!std::isfinite(*firstFgMs)||*firstFgMs<0)
            return admit(now,lastDeadline,elapsed,present,warmingHistory,queuedMs);
        const double queued=std::isfinite(queuedMs)?std::max(0.0,queuedMs):0.0;
        const double progress=std::clamp(elapsed,0.0,queued+*base);
        const double blit=std::max(0.0,present),grace=double(std::max<int64_t>(0,outputInterval))/10000;
        const auto fits=[&](int64_t deadline,double cost){
            return double(deadline-now)/10000+grace>=std::max(0.0,queued+cost-progress)+blit;
        };
        // The first output must be reachable too: the last deadline alone can
        // admit a whole MFG group whose early outputs are already doomed.
        return recordAdmission((!strictFirstOutput||fits(firstDeadline,*base+*firstFgMs))&&fits(lastDeadline,*whole));
    }
    // Reduced-group affordability: base work plus ONE measured first
    // interpolation must reach the pair midpoint. Does not touch recovery
    // state; the caller decides between Reduced and Seed/Skip.
    bool canAdmitReduced(int64_t now,int64_t midpointDeadline,int64_t outputInterval,double elapsed,double present,std::optional<double> firstFgMs,double queuedMs)const{
        const auto base=baseCost(now);
        if(!base||!firstFgMs||!std::isfinite(*firstFgMs)||*firstFgMs<0)return false;
        const double queued=std::isfinite(queuedMs)?std::max(0.0,queuedMs):0.0;
        const double progress=std::clamp(elapsed,0.0,queued+*base);
        const double grace=double(std::max<int64_t>(0,outputInterval))/10000;
        return double(midpointDeadline-now)/10000+grace>=std::max(0.0,queued+*base+*firstFgMs-progress)+std::max(0.0,present);
    }
    bool limited()const{return limited_;}
    bool recovering()const{return limited_&&recoveryPairs_>0;}
};
// B5 (2.2.3 plan): phaseAllowance() drops from the whole FG cost to 0 the moment
// base + FG passes one source interval. A configuration whose cost hovers at the
// edge (4K NR + VFG High 2X on a slower card) then moved its phase limit by the FG
// cost back and forth from pair to pair. Off above 1.00x; back on after 2 s in a row
// at or below 1.00x (a level band locked steady 0.95-1.00x configurations off, review).
class PhaseAllowanceHysteresis {
    bool off_=false;
    int64_t belowSince_=0,noSampleSince_=0;
public:
    static constexpr double kOff=1.0,kOn=1.0;
    static constexpr int64_t kOnHold100ns=20000000;
    void reset(){off_=false;belowSince_=0;noSampleSince_=0;}
    bool off()const{return off_;}
    // ratio: FgRecoveryBudget::fullLoadRatio(); fgCost: FgRecoveryBudget::fgCost100ns().
    int64_t apply(int64_t now,std::optional<double> ratio,int64_t fgCost){
        if(!ratio){
            belowSince_=0;
            // If FG cost samples aged out completely for >=2 s (e.g. after a hold/skip),
            // clear off_ so the next fresh in-budget probe isn't permanently starved of
            // phase allowance until an effect toggle.
            if(off_){
                if(!noSampleSince_)noSampleSince_=now;
                if(now-noSampleSince_>=kOnHold100ns){off_=false;noSampleSince_=0;}
            }
            return 0;
        }
        noSampleSince_=0;
        if(!off_){
            if(*ratio>kOff){off_=true;belowSince_=0;}
        }else if(*ratio<=kOn){
            if(!belowSince_)belowSince_=now;
            if(now-belowSince_>=kOnHold100ns){off_=false;belowSince_=0;}
        }else belowSince_=0;
        return off_?0:fgCost;
    }
};
// B4 (2.2.3 plan): the shortest nominal content interval of the last minute. 3X/4X
// sustainability judged on the current nominal followed the game's own drops: VFG
// High 3X at ~33 ms per pair failed at 30 fps, fit again at 26 fps (a full-tier probe)
// and failed when the game came back, so the multiplier switched with the game's
// frame rate. Judged on the fastest recent beat, it stays at the reduced tier.
// Each second keeps its slowest beat, so a moment of faster content (a few 60 fps
// menu frames, a sliding notification) does not count; the caller also bounds it to
// 3/4 of the current beat (review P0).
class RecentShortestInterval {
    static constexpr size_t kBuckets=60;
    static constexpr int64_t kSecond100ns=10000000;
    std::array<int64_t,kBuckets> minima_{};
    int64_t bucketStart_=0;
    size_t head_=0;
public:
    void reset(){minima_.fill(0);bucketStart_=0;head_=0;}
    void observe(int64_t now,int64_t interval){
        if(interval<=0)return;
        if(!bucketStart_)bucketStart_=now;
        while(now-bucketStart_>=kSecond100ns){
            head_=(head_+1)%kBuckets;minima_[head_]=0;bucketStart_+=kSecond100ns;
            if(now-bucketStart_>=kSecond100ns*int64_t(kBuckets)){minima_.fill(0);bucketStart_=now;break;}
        }
        auto& m=minima_[head_];
        m=std::max(m,interval);
    }
    // 0 when nothing was observed.
    int64_t shortest()const{
        int64_t best=0;
        for(const auto m:minima_)if(m&&(!best||m<best))best=m;
        return best;
    }
};
// Live VFG keeps its A/B history across skipped pairs, so the evaluation that
// ends a long skip is no DLSS-style warmup, and it is not a steady sample either.
// Field log 2026-10-31 (RTX 5060 Ti, 4K30 VFG High): 23.1-23.6 ms running
// continuously, 28.5 ms windowed and 39.6 ms fullscreen after 2 s or more of
// skipping, while the budget allowed about 25.9 ms. Each lone probe measured over
// budget and rejected the next pair for 2 s: 30 fps for up to 76 s, until a
// settings change. After a second without an evaluation the next two are warmup
// samples, so they raise neither the FG nor the base estimate. One skipped pair
// changes nothing. A mode that really is too slow is rejected by the group after
// them, so a probe costs three groups where it cost one: failed probes retry
// after 2, 4, then every 8 s, where the budget alone would retry every 2 s.
class FgCostSettling {
    int64_t lastEvaluated_=0,holdUntil_=0;
    unsigned left_=0,recorded_=0,failures_=0;
    bool probing_=false;
public:
    static constexpr int64_t kIdle100ns=10000000,kRetry100ns=20000000;
    // Backoff 2 -> 4 -> 8 s, the 2.2.1/2.2.2 cap (B1, 2.2.3 plan). The 2.2.3
    // overhaul went on to 16 and 32 s, which turned one failed probe after a map
    // or a pause into up to 32 s at the source rate. Two warmup evaluations let a
    // downclocked GPU (e.g. RTX 5060 Ti) reach boost clocks before deciding.
    static constexpr unsigned kEvaluations=2,kProbeGroups=3,kMaxDoublings=2;
    void reset(){*this=FgCostSettling{};}
    // Call for each completed group in order; true marks a warmup sample.
    // costRelated=false: the group was skipped for a reason other than its cost
    // (a short pair after a hitch or an overlay sample, B1): it ends no probe.
    // reduced=true: a reduced-tier (2X) group is not a full-tier evaluation and
    // must not refresh lastEvaluated_ or consume full-tier warmup/probe counts (#496).
    bool observe(bool skipped,bool evaluated,int64_t now,bool costRelated=true,bool reduced=false){
        if(skipped){
            if(probing_&&costRelated){probing_=false;left_=0;holdUntil_=now+(kRetry100ns<<failures_);failures_=std::min(failures_+1,kMaxDoublings);}
            return false;
        }
        if(!evaluated||reduced)return false;
        // An A=B reset warms the history seed. The first interpolation is still cold.
        const bool first=lastEvaluated_==0;
        const bool idle=lastEvaluated_&&now-lastEvaluated_>=kIdle100ns;
        lastEvaluated_=now;
        if(first)return true;
        if(idle){left_=kEvaluations;recorded_=0;probing_=true;}
        if(left_){--left_;return true;}
        if(probing_&&++recorded_>=kProbeGroups){probing_=false;failures_=0;}
        return false;
    }
    bool holding(int64_t now)const{return now<holdUntil_;}
    int64_t holdUntil()const{return holdUntil_;}
    // Clear backoff immediately when the Live Base-Cost Thermometer proves a transient
    // GPU spike/thermal dip ended, avoiding multi-second 30 fps blackouts.
    void clearHoldOnCooling(){holdUntil_=0;failures_=0;}
};
}
