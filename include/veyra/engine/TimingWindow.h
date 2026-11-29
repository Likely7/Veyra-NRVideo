#pragma once
#include <algorithm>
#include <chrono>
#include <cmath>
#include <deque>
#include <vector>
namespace veyra::engine {
class TimingWindow {
public:
    using Clock=std::chrono::steady_clock;
private:
    struct Sample {double value;Clock::time_point time;};
    mutable std::deque<Sample> values_;
    mutable std::vector<double> scratch_;
    Clock::duration maxAge_;
    mutable double cached_=0;
    mutable Clock::time_point refresh_{};
    void expire(Clock::time_point now)const{
        while(!values_.empty()&&now-values_.front().time>=maxAge_)values_.pop_front();
        if(values_.empty()){cached_=0;refresh_={};}
    }
public:
    explicit TimingWindow(Clock::duration maxAge=Clock::duration::max()):maxAge_(maxAge){}
    void add(double v,Clock::time_point now=Clock::now()){if(!std::isfinite(v)||v<0)return;expire(now);values_.push_back({v,now});if(values_.size()>1200)values_.pop_front();}
    void clear(){values_.clear();cached_=0;refresh_={};}
    size_t size()const{return values_.size();}
    // Largest sample and the number of samples above `limit` in the current window.
    double max(Clock::time_point now=Clock::now())const{expire(now);double m=0;for(const auto& sample:values_)m=std::max(m,sample.value);return m;}
    size_t countAbove(double limit,Clock::time_point now=Clock::now())const{expire(now);return size_t(std::count_if(values_.begin(),values_.end(),[&](const Sample& sample){return sample.value>limit;}));}
    double p95(Clock::time_point now=Clock::now())const{
        expire(now);if(values_.empty())return 0;
        if(now<refresh_)return cached_;
        scratch_.clear();scratch_.reserve(values_.size());for(const auto& sample:values_)scratch_.push_back(sample.value);const size_t i=(scratch_.size()-1)*95/100;
        std::nth_element(scratch_.begin(),scratch_.begin()+i,scratch_.end());cached_=scratch_[i];refresh_=now+std::chrono::milliseconds(250);return cached_;
    }
};
}
