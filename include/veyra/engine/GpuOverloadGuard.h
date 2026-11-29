#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <vector>

namespace veyra::engine {
// 2.2.3 stabilisation, P0-1. Measured 2026-11-29 (reports/claude-stability-223-20261129):
// with the GPU fully loaded, Veyra at the Realtime scheduling class starved every other
// program (an ordinary D3D11 app fell from 320 to 13-17 fps, 1-1.9 s stalls; the user's
// 2.2.3 test build starved DWM too). At High the same load left them at 290-320 fps.
// "Auto" therefore always uses High; Realtime is only used when the user picks it, and
// this guard - fed by the engine thread, never by the UI thread - drops it to High
// while the GPU is overloaded:
//  * engage when, held for 1 s, any of: readiness P95 (last 0.5 s) > 1.1 x source
//    interval; frame generation keeps stepping down or skipping; GPU utilisation >= 92%;
//  * release after 10 s in a row of: readiness P95 < 0.8 x interval, no step-down and
//    utilisation < 85% (when known).
// Transient states (opening, applying settings, seeking, pause, warm-up) hold the
// current state instead of counting either way.
class GpuOverloadGuard {
public:
    static constexpr int64_t kSecond100ns=10000000;
    static constexpr int64_t kEngage100ns=kSecond100ns;
    static constexpr int64_t kRelease100ns=10*kSecond100ns;
    // Readiness P95 over the last 0.5 s, so a single hiccup cannot stretch into the
    // 1 s an engagement needs; sustained queueing keeps it hot throughout.
    static constexpr int64_t kReadyWindow100ns=kSecond100ns/2;
    static constexpr double kReadyOverload=1.10,kReadyClean=0.80;
    static constexpr double kUtilOverload=92.0,kUtilClean=85.0;
    static constexpr size_t kMinReadySamples=3;
    enum class Reason : unsigned { None=0, Ready=1, FgStepDown=2, GpuUtil=3 };
    struct Input {
        int64_t now=0;
        double intervalMs=0;       // wall-clock source interval being processed
        bool fgSteppedDown=false;  // the latest FG decision stepped down / skipped for budget
        double gpuUtil=-1;         // busiest engine type, percent; < 0 unknown
        bool steady=true;          // false while opening/applying/seeking/paused/warming up
    };
    void reset(){ready_.clear();overloadSince_=cleanSince_=0;engaged_=false;reason_=Reason::None;lastP95_=-1;}
    void observeReady(int64_t now,double readyMs){
        if(!std::isfinite(readyMs)||readyMs<0)return;
        ready_.push_back({now,readyMs});
        expire(now);
    }
    // +1 when it engages (apply the High cap), -1 when it releases, 0 otherwise.
    int update(const Input& in){
        expire(in.now);
        lastP95_=readyP95();
        if(!in.steady||!(in.intervalMs>0)||!std::isfinite(in.intervalMs)){overloadSince_=cleanSince_=0;return 0;}
        const bool readyHot=lastP95_>=0&&lastP95_>kReadyOverload*in.intervalMs;
        const bool utilHot=in.gpuUtil>=kUtilOverload;
        if(!engaged_){
            if(readyHot||in.fgSteppedDown||utilHot){
                if(!overloadSince_)overloadSince_=in.now;
                if(in.now-overloadSince_>=kEngage100ns){
                    engaged_=true;overloadSince_=cleanSince_=0;
                    reason_=readyHot?Reason::Ready:in.fgSteppedDown?Reason::FgStepDown:Reason::GpuUtil;
                    return 1;
                }
            }else overloadSince_=0;
            return 0;
        }
        const bool clean=lastP95_>=0&&lastP95_<kReadyClean*in.intervalMs&&!in.fgSteppedDown&&(in.gpuUtil<0||in.gpuUtil<kUtilClean);
        if(clean){
            if(!cleanSince_)cleanSince_=in.now;
            if(in.now-cleanSince_>=kRelease100ns){engaged_=false;cleanSince_=0;reason_=Reason::None;return -1;}
        }else cleanSince_=0;
        return 0;
    }
    bool engaged()const{return engaged_;}
    Reason reason()const{return reason_;}
    double lastReadyP95Ms()const{return lastP95_;}
    static const char* reasonName(Reason r){
        switch(r){case Reason::Ready:return "gpu-ready-p95";case Reason::FgStepDown:return "fg-step-down";case Reason::GpuUtil:return "gpu-utilization";default:return "none";}
    }
private:
    struct Sample{int64_t time;double ms;};
    void expire(int64_t now){while(!ready_.empty()&&now-ready_.front().time>kReadyWindow100ns)ready_.pop_front();}
    double readyP95()const{
        if(ready_.size()<kMinReadySamples)return -1;
        scratch_.clear();for(const auto& s:ready_)scratch_.push_back(s.ms);
        const auto index=(scratch_.size()*95+99)/100-1;
        std::nth_element(scratch_.begin(),scratch_.begin()+std::ptrdiff_t(index),scratch_.end());
        return scratch_[index];
    }
    std::deque<Sample> ready_;
    mutable std::vector<double> scratch_;
    int64_t overloadSince_=0,cleanSince_=0;
    bool engaged_=false;
    Reason reason_=Reason::None;
    double lastP95_=-1;
};
}
