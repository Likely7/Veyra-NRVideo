#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <utility>
#include <vector>
namespace veyra::engine {
// Completion events, not source arrivals or generated-frame multipliers.
// Call under the owning controller's mutex. All times use monotonic 100 ns.
class FrameRateWindow {
public:
    void reset(int64_t now){start_=now;times_.clear();}
    void complete(int64_t now){
        times_.push_back(now);
        while(times_.size()>8192||(!times_.empty()&&times_.front()<=now-window))times_.pop_front();
    }
    double rate(int64_t now)const{
        const auto elapsed=(std::min)(window,(std::max<int64_t>)(0,now-start_));
        if(elapsed<1000000)return 0;
        const auto first=std::upper_bound(times_.begin(),times_.end(),now-window);
        return double(times_.end()-first)*10000000.0/double(elapsed);
    }
private:
    static constexpr int64_t window=10000000;
    int64_t start_=0;
    std::deque<int64_t> times_;
};
// Cumulative SDK reports can contain many completions at one observation time.
// Store one weighted observation, never perform O(count) work on an external
// counter. The history is bounded by observations, independently of the value.
class CountedFrameRateWindow {
public:
    void reset(int64_t now){start_=now;observations_.clear();}
    void complete(int64_t now,uint64_t count){
        if(count)observations_.push_back({now,count});
        while(observations_.size()>8192||(!observations_.empty()&&observations_.front().time<=now-window))observations_.pop_front();
    }
    double rate(int64_t now)const{
        const auto elapsed=(std::min)(window,(std::max<int64_t>)(0,now-start_));
        if(elapsed<1000000)return 0;
        double count=0;
        for(const auto& observation:observations_)if(observation.time>now-window)count+=double(observation.count);
        return count*10000000.0/double(elapsed);
    }
private:
    struct Observation {int64_t time;uint64_t count;};
    static constexpr int64_t window=10000000;
    int64_t start_=0;
    std::deque<Observation> observations_;
};
// The "1% low" a frame-time overlay (RTSS, PresentMon) reports for an
// application: the 99th-percentile interval between consecutive presents over
// the last ten seconds, as a frame rate. Like those tools it spaces Present
// calls by their start (FrameCompletionRates::presented paceAt), the same events
// as the submit rate, not panel scanout. Pause and seek reset the window
// explicitly via reset(), so real freezes up to 5 s (kGap) remain recorded in
// the 1% low instead of being silently discarded above 500 ms (L4-3.1).
class FramePaceWindow {
public:
    void reset(){last_=0;intervals_.clear();}
    void breakContinuity(){last_=0;}
    void complete(int64_t now){
        if(last_>0&&now>last_&&now-last_<=kGap)intervals_.push_back({now,now-last_});
        last_=now;
        while(intervals_.size()>16384||(!intervals_.empty()&&intervals_.front().first<=now-kWindow))intervals_.pop_front();
    }
    std::optional<double> lowFps(int64_t now)const{
        std::vector<int64_t> recent;recent.reserve(intervals_.size());
        for(const auto& entry:intervals_)if(entry.first>now-kWindow)recent.push_back(entry.second);
        if(recent.size()<kMinIntervals)return {};
        const size_t at=size_t(std::ceil(0.99*double(recent.size())))-1;
        std::nth_element(recent.begin(),recent.begin()+std::ptrdiff_t(at),recent.end());
        if(recent[at]<=0)return {};
        return 10000000.0/double(recent[at]);
    }
    // Industry-standard "1% low average" (RTSS / Afterburner / CapFrameX):
    // average of the slowest 1% of frame intervals over the last ten seconds,
    // converted to FPS. Reacts smoothly to even 1-5 repeated refreshes on a
    // fixed-refresh display instead of quantizing strictly to 60 / 30 / 20 fps.
    std::optional<double> lowFpsAvg(int64_t now)const{
        std::vector<int64_t> recent;recent.reserve(intervals_.size());
        for(const auto& entry:intervals_)if(entry.first>now-kWindow)recent.push_back(entry.second);
        if(recent.size()<kMinIntervals)return {};
        const size_t slowestCount=(std::max<size_t>)(1,size_t(std::ceil(0.01*double(recent.size()))));
        const size_t split=recent.size()-slowestCount;
        std::nth_element(recent.begin(),recent.begin()+std::ptrdiff_t(split),recent.end());
        double sum=0.0;
        for(size_t i=split;i<recent.size();++i)sum+=double(recent[i]);
        const double mean=sum/double(slowestCount);
        if(mean<=0.0)return {};
        return 10000000.0/mean;
    }
    // Contiguous 200 ms time-based real-scanout micro-window 1% low average over the last ten seconds.
    // Measures the true displayed frame rate across every contiguous >= 200 ms DXGI scanout span
    // (never crossing breakContinuity()/disjoint gaps), then averages the slowest 1% frame-times
    // and converts to FPS. Scales cleanly from 24 fps to 360+ fps across all monitors (fixed-refresh
    // integer, non-integer pulldown like 90@120 / 60@144 / 150@320 / 240@320, and VRR), eliminating
    // single-refresh VSync grid quantization cliffs (e.g. 90@120 Hz -> ~86 fps instead of 68/60) while
    // still dropping faithfully on genuine freezes, game dips, or DF 12-02 30 fps oscillation.
    std::optional<double> lowFpsTimeWindowAvg(int64_t now,int64_t microWindow100ns=kMicroWindow100ns,
                                              int64_t window100ns=kWindow)const{
        if(microWindow100ns<=0||intervals_.empty())return {};
        std::vector<double> recent;recent.reserve(intervals_.size());
        size_t runStart=0;
        int64_t runSum=0,prevTime=0;
        for(size_t i=0;i<intervals_.size();++i){
            const auto [t,dt]=intervals_[i];
            if(dt<=0){runStart=i+1;runSum=0;prevTime=0;continue;}
            const bool contiguous=(i>runStart&&t-dt==prevTime);
            if(!contiguous){
                runStart=i;
                runSum=dt;
            }else{
                runSum+=dt;
            }
            prevTime=t;
            while(runStart<i&&runSum-intervals_[runStart].second>=microWindow100ns){
                runSum-=intervals_[runStart].second;
                ++runStart;
            }
            if(runSum>=microWindow100ns&&t>now-window100ns){
                const size_t frames=i-runStart+1;
                recent.push_back(double(runSum)/double(frames));
            }
        }
        if(recent.size()<kMinIntervals)return {};
        const size_t slowestCount=(std::max<size_t>)(1,size_t(std::ceil(0.01*double(recent.size()))));
        const size_t split=recent.size()-slowestCount;
        std::nth_element(recent.begin(),recent.begin()+std::ptrdiff_t(split),recent.end());
        double sum=0.0;
        for(size_t i=split;i<recent.size();++i)sum+=recent[i];
        const double mean=sum/double(slowestCount);
        if(mean<=0.0)return {};
        return 10000000.0/mean;
    }
    static constexpr int64_t kWindow=100000000,kGap=50000000,kMicroWindow100ns=2000000;
    static constexpr size_t kMinIntervals=100;
private:
    int64_t last_=0;
    std::deque<std::pair<int64_t,int64_t>> intervals_; // present time, interval since the previous one
};
}
