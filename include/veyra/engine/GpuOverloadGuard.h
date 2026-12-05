#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <vector>

namespace veyra::engine {
// Automatic fullscreen GPU priority overload guard (2.2.4 redesign).
// Only runs while GPU priority is set to "Auto" and actually running at Realtime
// (manual Normal / High / Realtime is a hard user override and never demoted here).
//  * engage only on sustained desktop-starvation evidence (no false-positive triggers
//    on pipelined ready P95 or normal adaptive FG step-down):
//      - GPU utilisation >= 95% sustained for 4.0 s, OR
//      - Present -> scanout P95 > max(3.0 x refresh period, 10.0 ms) sustained for 4.0 s, OR
//      - explicit DWM composition (compositionMode == 0) sustained for 3.0 s;
//  * release after clean periods with exponential backoff across trips in the current
//    fullscreen stint: 25 s (1st) -> 60 s (2nd) -> 120 s (3rd) -> hold High for the
//    remainder of the fullscreen stint (4th+); reset() clears the stint cleanly on
//    fullscreen exit or enhancement settings change.
// Transient states (opening, applying settings, fullscreen/resize settle, seeking,
// pause) hold the current state instead of counting either way.
class GpuOverloadGuard {
public:
    static constexpr int64_t kSecond100ns=10000000;
    static constexpr int64_t kEngage100ns=4*kSecond100ns;
    static constexpr int64_t kCompositionEngage100ns=3*kSecond100ns;
    static constexpr int64_t kRelease100ns=25*kSecond100ns;
    static constexpr int64_t kReleaseBackoff2_100ns=60*kSecond100ns;
    static constexpr int64_t kReleaseBackoff3_100ns=120*kSecond100ns;
    static constexpr unsigned kMaxRecoverableTrips=3;
    // Readiness P95 over the last 0.5 s kept for diagnostics only (not a trigger).
    static constexpr int64_t kReadyWindow100ns=kSecond100ns/2;
    static constexpr double kUtilOverload=95.0,kUtilClean=85.0;
    static constexpr size_t kMinReadySamples=3;
    enum class Reason : unsigned { None=0, Ready=1, FgStepDown=2, GpuUtil=3, ScanoutWait=4, DwmComposition=5 };
    static constexpr double kScanoutOverload=3.0,kScanoutClean=2.0,kScanoutFloorMs=10.0;
    struct Input {
        int64_t now=0;
        double intervalMs=0;       // wall-clock source interval (diagnostics only)
        bool fgSteppedDown=false;  // adaptive FG step-down (diagnostics only; never triggers guard)
        double gpuUtil=-1;         // busiest engine type, percent; < 0 unknown
        bool steady=true;          // false while opening/applying/resizing/seeking/paused/warming up
        double scanoutP95Ms=-1;    // Present -> scanout P95 over the last second; < 0 unknown
        double refreshMs=0;        // display refresh period; 0 unknown
        int compositionMode=-1;    // DXGI composition mode; 0 = explicit DWM composition, -1 = unknown
    };
    void reset(){
        ready_.clear();
        overloadSince_=composedSince_=cleanSince_=-1;
        engaged_=false;
        tripCount_=0;
        reason_=Reason::None;
        lastP95_=-1;
    }
    // Clear partial engage/clean countdowns without discarding the current stint's backoff count.
    void clearPending(){overloadSince_=composedSince_=cleanSince_=-1;}
    void observeReady(int64_t now,double readyMs){
        if(!std::isfinite(readyMs)||readyMs<0)return;
        ready_.push_back({now,readyMs});
        expire(now);
    }
    // +1 when it engages (apply the High cap), -1 when it releases, 0 otherwise.
    int update(const Input& in){
        expire(in.now);
        lastP95_=readyP95();
        if(!in.steady){overloadSince_=composedSince_=cleanSince_=-1;return 0;}
        const bool utilHot=std::isfinite(in.gpuUtil)&&in.gpuUtil>=kUtilOverload;
        const bool scanoutKnown=in.scanoutP95Ms>=0&&in.refreshMs>0&&std::isfinite(in.scanoutP95Ms)&&std::isfinite(in.refreshMs);
        const bool scanoutHot=scanoutKnown&&in.scanoutP95Ms>std::max(kScanoutOverload*in.refreshMs,kScanoutFloorMs);
        const bool composedHot=in.compositionMode==0;
        if(!engaged_){
            if(utilHot||scanoutHot){
                if(overloadSince_<0)overloadSince_=in.now;
            }else overloadSince_=-1;
            if(composedHot){
                if(composedSince_<0)composedSince_=in.now;
            }else composedSince_=-1;
            const bool overloadTripped=overloadSince_>=0&&in.now-overloadSince_>=kEngage100ns;
            const bool composedTripped=composedSince_>=0&&in.now-composedSince_>=kCompositionEngage100ns;
            if(overloadTripped||composedTripped){
                engaged_=true;
                ++tripCount_;
                overloadSince_=composedSince_=cleanSince_=-1;
                reason_=overloadTripped?(utilHot?Reason::GpuUtil:Reason::ScanoutWait):Reason::DwmComposition;
                return 1;
            }
            return 0;
        }
        if(latchedHigh()){cleanSince_=-1;return 0;}
        const bool utilClean=!std::isfinite(in.gpuUtil)||in.gpuUtil<0||in.gpuUtil<kUtilClean;
        const bool scanoutClean=!scanoutKnown||in.scanoutP95Ms<std::max(kScanoutClean*in.refreshMs,kScanoutFloorMs);
        const bool clean=utilClean&&scanoutClean&&!composedHot;
        if(clean){
            if(cleanSince_<0)cleanSince_=in.now;
            const int64_t required=releaseDuration100ns();
            if(required>=0&&in.now-cleanSince_>=required){
                engaged_=false;cleanSince_=-1;reason_=Reason::None;
                return -1;
            }
        }else cleanSince_=-1;
        return 0;
    }
    bool engaged()const{return engaged_;}
    bool latchedHigh()const{return tripCount_>kMaxRecoverableTrips;}
    unsigned tripCount()const{return tripCount_;}
    int64_t releaseDuration100ns()const{
        if(tripCount_<=1)return kRelease100ns;
        if(tripCount_==2)return kReleaseBackoff2_100ns;
        if(tripCount_==3)return kReleaseBackoff3_100ns;
        return -1;
    }
    Reason reason()const{return reason_;}
    double lastReadyP95Ms()const{return lastP95_;}
    static const char* reasonName(Reason r){
        switch(r){
            case Reason::Ready:return "gpu-ready-p95";
            case Reason::FgStepDown:return "fg-step-down";
            case Reason::GpuUtil:return "gpu-utilization";
            case Reason::ScanoutWait:return "scanout-wait";
            case Reason::DwmComposition:return "dwm-composition";
            default:return "none";
        }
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
    int64_t overloadSince_=-1,composedSince_=-1,cleanSince_=-1;
    bool engaged_=false;
    unsigned tripCount_=0;
    Reason reason_=Reason::None;
    double lastP95_=-1;
};
// Auto requests Realtime in fullscreen. Standard CreateSwapChainForHwnd swapchains often
// report compositionMode == -1 (GetFrameStatisticsMedia unavailable) even in Independent
// Flip fullscreen, so accept every mode except explicit DWM composition (0) and failure (3).
// Require 2.0 s of clean unoccluded direct presentation to promote to Realtime; demote after
// 1.0 s of explicit composition (0/3) or 3.0 s of sustained occlusion (ignoring short toasts
// and transient hover bars). reset() clears scanoutTrips_ cleanly on fullscreen exit / settings
// change. Explicit manual Realtime settings do not use this gate.
class AutoRealtimeGate {
public:
    enum class HoldReason : unsigned { None=0, Pending=1, DwmComposition=2, Occluded=3, ScanoutLatch=4 };
    static constexpr int64_t kConfirm100ns=2*GpuOverloadGuard::kSecond100ns;
    static constexpr int64_t kDrop100ns=GpuOverloadGuard::kSecond100ns;
    static constexpr int64_t kOccludeDrop100ns=3*GpuOverloadGuard::kSecond100ns;
    void reset(){since_=-1;occludedSince_=-1;confirmed_=false;scanoutTrips_=0;holdReason_=HoldReason::Pending;}
    bool update(int64_t now,int compositionMode,bool occluded=false){
        if(latchedHigh()){
            const bool changed=confirmed_;
            confirmed_=false;since_=-1;occludedSince_=-1;
            holdReason_=HoldReason::ScanoutLatch;
            return changed;
        }
        const bool direct=compositionMode!=0&&compositionMode!=3;
        if(!confirmed_){
            occludedSince_=-1;
            if(!direct||occluded){
                since_=-1;
                holdReason_=!direct?HoldReason::DwmComposition:HoldReason::Occluded;
                return false;
            }
            holdReason_=HoldReason::Pending;
            if(since_<0)since_=now;
            if(now-since_<kConfirm100ns)return false;
            confirmed_=true;since_=-1;holdReason_=HoldReason::None;
            return true;
        }
        // Confirmed Realtime: require sustained explicit DWM composition (1.0 s)
        // or sustained window occlusion (3.0 s) before dropping back to High.
        if(!direct){
            if(since_<0)since_=now;
            if(now-since_>=kDrop100ns){
                confirmed_=false;since_=-1;occludedSince_=-1;
                holdReason_=HoldReason::DwmComposition;
                return true;
            }
        }else since_=-1;
        if(occluded){
            if(occludedSince_<0)occludedSince_=now;
            if(now-occludedSince_>=kOccludeDrop100ns){
                confirmed_=false;since_=-1;occludedSince_=-1;
                holdReason_=HoldReason::Occluded;
                return true;
            }
        }else occludedSince_=-1;
        return false;
    }
    bool confirmed()const{return confirmed_;}
    bool latchedHigh()const{return scanoutTrips_>=2;}
    HoldReason holdReason()const{return holdReason_;}
    // Count only slow-scanout guards that actually ran at Realtime.
    bool reportSlowScanout(){
        if(latchedHigh())return false;
        return ++scanoutTrips_==2;
    }
private:
    int64_t since_=-1,occludedSince_=-1;
    bool confirmed_=false;
    unsigned scanoutTrips_=0;
    HoldReason holdReason_=HoldReason::Pending;
};
}
