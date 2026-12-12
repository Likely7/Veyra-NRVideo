#pragma once
#include "veyra/diagnostics/FrameMetrics.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace veyra::diagnostics {

// Single owner, like GpuTimer. Compare the previous VFG interval to the
// following producer's stage envelope. Queue intervals include dependency
// waits, so this measures timeline overlap, not simultaneous SM activity.
class DualGpuOverlap {
public:
    struct Stats {
        uint64_t pairs=0, overlapping=0;
        double totalMs=0, maxMs=0;
    };

    void reset() noexcept {
        producer_={}; consumer_={};
        retired_={}; first_=size_=0;
    }

    // Called periodically on the direct queues that own the timestamp heaps.
    // This reads clock pairs only. No new commands, fence waits or readbacks.
    void calibrate(ID3D12CommandQueue* producer,ID3D12CommandQueue* consumer) noexcept {
        LARGE_INTEGER qpc{};
        if(!QueryPerformanceFrequency(&qpc)||qpc.QuadPart<=0||
           !producer_.read(producer,qpc.QuadPart)||!consumer_.read(consumer,qpc.QuadPart)){
            producer_={}; consumer_={};
        }
    }

    void record(const GpuFrameTiming& sample,bool producer) noexcept {
        const auto& id=sample.identity;
        if(!producer_.frequency||!consumer_.frequency)return;
        if(size_){
            const auto& latest=at(size_-1).id;
            if(id.settingsRevision<latest.settingsRevision)return;
            if(id.settingsRevision!=latest.settingsRevision){
                retired_={}; first_=size_=0;
            }
        }
        // GpuTimer resolves by query slot, not source order. Keep the recent
        // tail sorted so even a late intermediate frame corrects both pairs.
        size_t pos=size_;
        while(pos&&before(id,at(pos-1).id))--pos;
        if(!pos||!(at(pos-1).id==id)){
            if(!pos&&size_==capacity)return; // Older than the reordering window.
            for(size_t i=size_;i>pos;--i)at(i)=at(i-1);
            at(pos)=Frame{id};
            ++size_;
        }else --pos;

        // Keep an entry even if its timing is unavailable. A missing stage
        // cannot make two non-adjacent measured batches into a valid pair.
        auto& frame=at(pos);
        if(producer){
            Span envelope{};
            for(const auto stage:{GpuStage::Color,GpuStage::Sr,GpuStage::Flow,GpuStage::Nr,
                                  GpuStage::NrPrep,GpuStage::Residual,GpuStage::VideoDenoise,GpuStage::VideoHdr}){
                const auto span=producer_.convert(sample.gpu[size_t(stage)]);
                if(!span.valid())continue;
                if(!envelope.valid())envelope=span;
                else {
                    envelope.begin=std::min(envelope.begin,span.begin);
                    envelope.end=std::max(envelope.end,span.end);
                }
            }
            if(envelope.valid())frame.quality=envelope;
        }else{
            const auto span=consumer_.convert(sample.gpu[size_t(GpuStage::FgBatch)]);
            if(span.valid())frame.fg=span;
        }
        if(size_>capacity){
            accumulate(retired_,at(0),at(1));
            first_=(first_+1)%frames_.size();
            --size_;
        }
    }

    Stats snapshot() const noexcept {
        Stats result=retired_;
        for(size_t i=1;i<size_;++i)accumulate(result,at(i-1),at(i));
        return result;
    }

private:
    struct Span {
        double begin=0,end=0;
        bool valid() const noexcept {return end>begin;}
    };
    struct Clock {
        uint64_t stamp=0,frequency=0;
        double qpcMs=0;
        bool read(ID3D12CommandQueue* queue,int64_t qpcFrequency) noexcept {
            uint64_t host=0;
            if(!queue||FAILED(queue->GetTimestampFrequency(&frequency))||!frequency||
               FAILED(queue->GetClockCalibration(&stamp,&host))||!stamp||!host)return false;
            qpcMs=double(host)*1000.0/double(qpcFrequency);
            return true;
        }
        Span convert(const GpuSample& s) const noexcept {
            if(s.state!=SampleState::Measured||!frequency||s.frequency!=frequency||
               !s.begin||s.end<=s.begin)return {};
            // Most samples precede calibration. Subtract without unsigned
            // wrap or loss of precision from converting absolute GPU ticks.
            const auto offset=[&](uint64_t tick){
                return (tick>=stamp?double(tick-stamp):-double(stamp-tick))*1000.0/double(frequency);
            };
            const double a=offset(s.begin),b=offset(s.end);
            // Ignore stale or discontinuous timestamps after clock changes.
            if(std::abs(a)>5000.0||std::abs(b)>5000.0)return {};
            return {qpcMs+a,qpcMs+b};
        }
    };
    struct Frame {
        pipeline::FrameIdentity id{};
        Span quality{},fg{};
    };
    static bool before(const pipeline::FrameIdentity& a,const pipeline::FrameIdentity& b) noexcept {
        return a.epoch!=b.epoch?a.epoch<b.epoch:a.sourceFrameId<b.sourceFrameId;
    }
    static void accumulate(Stats& stats,const Frame& a,const Frame& b) noexcept {
        if(a.id.settingsRevision!=b.id.settingsRevision||a.id.epoch!=b.id.epoch||
           a.id.sourceFrameId>=b.id.sourceFrameId||!a.quality.valid()||!a.fg.valid()||!b.quality.valid())return;
        ++stats.pairs;
        const double ms=std::min(a.fg.end,b.quality.end)-std::max(a.fg.begin,b.quality.begin);
        if(ms>0){
            ++stats.overlapping;
            stats.totalMs+=ms;
            stats.maxMs=std::max(stats.maxMs,ms);
        }
    }
    Frame& at(size_t i) noexcept {return frames_[(first_+i)%frames_.size()];}
    const Frame& at(size_t i) const noexcept {return frames_[(first_+i)%frames_.size()];}
    Clock producer_{},consumer_{};
    Stats retired_{};
    static constexpr size_t capacity=64;
    std::array<Frame,capacity+1> frames_{}; // One scratch slot for insertion before retirement.
    size_t first_=0,size_=0;
};

} // namespace veyra::diagnostics
