// Instant replay buffer (#103): GOP trimming, the memory cap, clip selection,
// sound alongside the picture, coverage and the end of a segment; the
// recording audio tap with two listeners (a recording and the replay buffer).
#include "veyra/engine/ReplayBuffer.h"
#include "veyra/engine/RecordingGrid.h"
#include "veyra/engine/RecordingTimeline.h"
#include "veyra/sink/RecordingAudioTap.h"
#include "veyra/ui/RecordingFullscreenPolicy.h"

#include <cstdio>
#include <memory>
#include <vector>

using veyra::engine::ReplayBuffer;
using veyra::engine::RecordingGrid;
namespace {
int failures=0,passes=0;
void check(bool ok,const char* what){std::printf("%s %s\n",ok?"PASS":"FAIL",what);ok?++passes:++failures;}
std::shared_ptr<const std::vector<uint8_t>> bytes(size_t n){return std::make_shared<const std::vector<uint8_t>>(n,uint8_t(0x42));}
constexpr int64_t kFrameUs=16667;          // 60 fps
constexpr int kGop=120;                    // 2 s
ReplayBuffer::Packet video(int frame,size_t size=1000){return {bytes(size),int64_t(frame)*kFrameUs,0,frame%kGop==0};}
ReplayBuffer::Packet sound(int64_t pts){return {bytes(400),pts,1024,false};}
// Feeds `seconds` of 60 fps video, and AAC frames up to the same time
// (priming first, as the encoder delivers them).
void feed(ReplayBuffer& buffer,int frames,int firstFrame=0,size_t size=1000,int64_t* audioPts=nullptr){
    int64_t local=-1024;int64_t& pts=audioPts?*audioPts:local;
    for(int f=firstFrame;f<firstFrame+frames;++f){
        buffer.pushVideo(video(f,size));
        const int64_t until=int64_t(f+1)*kFrameUs*48000/1000000;
        while(pts+1024<=until){buffer.pushAudio(0,sound(pts));pts+=1024;}
    }
}
ReplayBuffer::VideoFormat format(){ReplayBuffer::VideoFormat f;f.width=1920;f.height=1080;f.fps=60;f.extradata={0,0,0,1};return f;}
struct Collect final : veyra::sink::RecordingAudioSink {
    size_t frames=0;int calls=0;
    void renderedPcm(const float*,size_t n,const veyra::sink::AudioFormat&,int64_t,const void*) override {frames+=n;++calls;}
};
}

int main(){
    {
        using veyra::engine::RecordingTimeline;
        RecordingTimeline recording,replay;
        recording.setPaused(true,1'000'000);
        recording.setPaused(true,2'000'000);
        check(recording.paused()&&recording.timeUs(5'000'000)==1'000'000&&replay.timeUs(5'000'000)==5'000'000,
              "pause before the first picture freezes only the manual recorder");
        recording.setPaused(false,5'000'000);
        recording.setPaused(false,5'250'000);
        const auto origin=recording.timeUs(5'500'000);
        recording.setPaused(true,6'000'000);
        check(recording.timeUs(66'000'000)-origin==500'000,
              "stopping while paused uses the last recording timestamp");
        recording.setPaused(false,66'000'000);
        check(!recording.paused()&&recording.timeUs(66'500'000)-origin==1'000'000&&
              RecordingGrid(60).indexAt(recording.timeUs(66'500'000)-origin)==60,
              "multiple pauses add no gaps or CFR repeats");
        check(recording.resumeTrim(65'995'000)==240&&recording.resumeTrim(65'999'999)==1&&
              recording.resumeTrim(66'000'000)==0&&RecordingTimeline::samplesBefore(4000,9000)==240,
              "cut partial microphone and queued playout buffers at 48 kHz");
    }
    {
        const RecordingGrid grid(60);
        check(grid.indexAt(16'667)==1&&grid.indexAt(33'333)==2,
              "regular 60 fps pictures each get a grid index");
        check(grid.indexAt(16'450)==1&&grid.indexAt(16'724)==1,
              "close pictures can be rejected before conversion");
        check(grid.indexAt(150'000)==9&&grid.indexAt(3'000'000)==180,
              "gaps leave missing ticks for repeating the previous picture");
        check(grid.deadlineUs(3)==58'334&&grid.indexAt(58'333)==3&&grid.indexAt(58'334)==4,
              "the deadline falls after the final eligible clock tick");
        const RecordingGrid thirty(30);
        int64_t last=-1;
        bool continuous=true;
        for(int i=0;i<=1200;++i){
            const auto at=grid.timeUs(i)+(i%4==1?380:i%4==3?-420:0);
            const auto next=thirty.indexAt(at);
            if(next<=last)continue;
            continuous&=next==last+1;
            last=next;
        }
        check(continuous&&last==600,"jittering 60 Hz input selects one picture per 30 fps tick");
        for(const uint32_t fps:{30u,60u,120u,143u}){
            const RecordingGrid rate(fps);
            const auto afterHours=int64_t(fps)*12*3600;
            check(rate.timeUs(afterHours)==43'200'000'000&&
                  rate.indexAt(rate.timeUs(afterHours-1))==afterHours-1,
                  "frame indices round-trip with no accumulated drift");
        }
        ReplayBuffer buffer(10'000'000,1<<20);
        auto fixed=format();
        fixed.cfr=true;
        buffer.setFormat(std::move(fixed),{});
        buffer.setOrigin(23'456'789);
        for(int i=0;i<4;++i){
            const auto pts=grid.timeUs(i);
            buffer.pushVideo({bytes(100),pts,grid.timeUs(i+1)-pts,i==0},i,0);
        }
        const auto clip=buffer.clip(23'456'789+48'000);
        check(clip.video.cfr&&clip.videoPackets.size()==3&&clip.endUs==50'000,
              "CFR replay preserves whole ticks and the recording clock offset");
    }
    {
        ReplayBuffer empty(10'000'000,size_t(64)<<20);
        empty.setFormat(format(),{{nullptr,"Veyra sound"}});
        check(!empty.coverage().picture&&empty.coverage().seconds==0,"empty buffer holds nothing");
        empty.pushVideo({bytes(100),0,0,false});
        check(!empty.coverage().picture,"pictures before the first keyframe are not kept");
        check(empty.clip(1'000'000).videoPackets.empty(),"empty buffer gives an empty clip");
    }
    {
        // 30 s at 60 fps into a 10 s buffer.
        ReplayBuffer buffer(10'000'000,size_t(64)<<20);
        buffer.setFormat(format(),{{nullptr,"Veyra sound"}});
        buffer.setOrigin(5'000'000);
        int64_t audioPts=-1024;
        feed(buffer,1800,0,1000,&audioPts);
        const auto coverage=buffer.coverage();
        check(coverage.picture&&coverage.seconds==10.0,"full buffer reports the chosen length");
        check(!coverage.limited,"length, not memory, trims a buffer under its cap");
        // Kept: the chosen 10 s plus less than one GOP.
        const size_t kept=coverage.bytes;
        check(kept>=600*1000&&kept<=(720+1)*1000+size_t(48000*12/1024+8)*400,"trimmed to the length plus at most one GOP");
        const int64_t newest=1799*kFrameUs;
        const auto clip=buffer.clip(5'000'000+newest+kFrameUs);
        check(!clip.videoPackets.empty()&&clip.videoPackets.front().key,"clip starts on a keyframe");
        const double length=double(clip.endUs-clip.startUs)/1e6;
        check(length>=10.0&&length<12.0,"clip holds the chosen length and less than one more GOP");
        check(clip.startUs%(int64_t(kGop)*kFrameUs)==0&&clip.startUs<=clip.endUs-10'000'000,"clip starts at the latest keyframe early enough");
        check(clip.videoPackets.back().pts<clip.endUs,"clip ends at the request");
        bool ordered=true;for(size_t i=1;i<clip.videoPackets.size();++i)ordered&=clip.videoPackets[i].pts>clip.videoPackets[i-1].pts;
        check(ordered,"clip pictures are in order");
        const auto& audio=clip.audioPackets.at(0);
        const int64_t startSamples=clip.startUs*48000/1000000;
        check(!audio.empty()&&audio.front().pts<=startSamples-1024&&audio.front().pts>=startSamples-2048-1024,
              "clip sound starts two frames before the picture (decoder priming)");
        check(audio.back().pts<clip.endUs*48000/1000000,"clip sound ends at the request");
        // A request a second back keeps the start rule.
        const int64_t back=newest-1'000'000;
        const auto earlier=buffer.clip(5'000'000+back);
        check(earlier.videoPackets.front().key&&earlier.endUs-earlier.startUs>=10'000'000-kFrameUs&&earlier.videoPackets.back().pts<back,
              "an earlier request ends there and starts on the keyframe before");
        // Coverage of a request: the picture must reach it, and the sound too.
        check(buffer.covers(5'000'000+newest),"covers a request the picture and sound reached");
        check(!buffer.covers(5'000'000+newest+500'000),"does not cover a request half a second ahead");
        for(int f=1800;f<1830;++f)buffer.pushVideo(video(f));
        check(!buffer.covers(5'000'000+1829*kFrameUs),"a sound track behind the picture holds the request back");
        while(audioPts+1024<=int64_t(1830)*kFrameUs*48000/1000000){buffer.pushAudio(0,sound(audioPts));audioPts+=1024;}
        check(buffer.covers(5'000'000+1829*kFrameUs),"the request is covered once the sound arrives");
        // The end of the segment.
        buffer.finish(1830*kFrameUs);
        check(buffer.finished()&&buffer.covers(INT64_MAX/2),"a finished buffer covers any request");
        const size_t before=buffer.coverage().bytes;
        buffer.pushVideo(video(1830));
        check(buffer.coverage().bytes==before,"nothing is added after the end");
        const auto last=buffer.clip(INT64_MAX/2);
        check(last.endUs==1830*kFrameUs,"a finished buffer's clip ends where the segment ended");
        const int64_t requested=30'200'000;
        const auto requestedClip=buffer.clip(5'000'000+requested);
        check(requestedClip.endUs<=requested+kFrameUs&&requestedClip.videoPackets.back().pts<requested,
              "a segment ending during a save never extends the requested clip into the future");
        check(buffer.clip(5'000'000).videoPackets.empty(),"an expired request never returns a later picture");
    }
    {
        // A memory cap of about 4 s at this bitrate: the cap trims, the length does not.
        const size_t perFrame=4000;
        ReplayBuffer capped(30'000'000,size_t(perFrame)*240+size_t(perFrame)*10);
        capped.setFormat(format(),{});
        feed(capped,3600,0,perFrame);
        const auto coverage=capped.coverage();
        check(coverage.limited,"the memory cap is reported");
        check(coverage.seconds<30.0&&coverage.seconds>=2.0,"a capped buffer keeps less than the chosen length");
        check(coverage.bytes<=size_t(perFrame)*250,"a capped buffer stays at its cap");
        const auto clip=capped.clip(INT64_MAX/4);
        check(clip.videoPackets.front().key,"a capped clip still starts on a keyframe");
    }
    {
        // Short buffer: less than the chosen length available, the clip takes all of it.
        ReplayBuffer young(60'000'000,size_t(64)<<20);
        young.setFormat(format(),{});
        feed(young,300);
        const auto clip=young.clip(INT64_MAX/4);
        check(young.coverage().seconds>4.9&&young.coverage().seconds<5.1,"a young buffer reports what it has");
        check(clip.startUs==0&&clip.videoPackets.size()==300,"a young buffer's clip starts at its first frame");
    }
    {
        ReplayBuffer audioHeavy(60'000'000,8192);
        audioHeavy.setFormat(format(),{{nullptr,"Veyra sound"}});
        audioHeavy.pushVideo(video(0));
        for(int i=0;i<100;++i)audioHeavy.pushAudio(0,sound(i*1024));
        check(audioHeavy.coverage().bytes<=8192&&audioHeavy.coverage().limited,
              "audio without new pictures cannot grow beyond the replay memory cap");
        ReplayBuffer oversized(60'000'000,8192);
        oversized.setFormat(format(),{});
        oversized.pushVideo(video(0,9000));
        check(oversized.coverage().bytes<=8192&&!oversized.coverage().picture,
              "a single GOP larger than the cap is dropped whole");
        oversized.pushVideo(video(1));
        check(!oversized.coverage().picture,"an oversized GOP is not resumed on a dependent frame");
        oversized.pushVideo(video(120));
        check(oversized.coverage().picture&&oversized.clip(INT64_MAX/4).videoPackets.front().key,
              "buffering recovers at the next keyframe after a capacity drop");
    }
    {
        // Two listeners on the rendered-sound tap; removing one leaves the other.
        auto first=std::make_shared<Collect>(),second=std::make_shared<Collect>();
        check(!veyra::sink::recordingAudioActive()&&!veyra::sink::recordingAudioSink(),"tap is idle without listeners");
        veyra::sink::addRecordingAudioSink(first);veyra::sink::addRecordingAudioSink(second);veyra::sink::addRecordingAudioSink(first);
        const float pcm[4]{};
        veyra::sink::recordingAudioSink()->renderedPcm(pcm,2,{},0,nullptr);
        check(first->calls==1&&second->calls==1,"both listeners get each block once");
        veyra::sink::removeRecordingAudioSink(first.get());
        veyra::sink::recordingAudioSink()->renderedPcm(pcm,2,{},0,nullptr);
        check(first->calls==1&&second->calls==2&&veyra::sink::recordingAudioActive(),"a removed listener gets nothing more");
        veyra::sink::removeRecordingAudioSink(second.get());
        check(!veyra::sink::recordingAudioActive()&&!veyra::sink::recordingAudioSink(),"tap is idle again");
    }
    {
        // Fullscreen <-> windowed recording policy: never flip Windows HDR or
        // display-following SR target mid-recording.
        using veyra::ui::autoWindowsHdrDesiredState;
        using veyra::ui::shouldDeferDisplaySrTarget;
        // Fullscreen HDR recording -> exit to windowed: keep managed Windows HDR ON.
        check(autoWindowsHdrDesiredState(true, false, true, false, true, true, true, false),
              "fullscreen HDR recording exiting to windowed holds Windows HDR on");
        // Once recording stops while windowed, restore Windows HDR OFF.
        check(!autoWindowsHdrDesiredState(true, false, true, false, true, false, true, false),
              "stopping recording while windowed releases managed Windows HDR");
        // Windowed SDR recording -> enter fullscreen: hold Windows HDR OFF until recording stops.
        check(!autoWindowsHdrDesiredState(true, true, true, false, true, true, false, false),
              "windowed SDR recording entering fullscreen holds Windows HDR off");
        // Once recording stops while fullscreen, enable Windows HDR ON.
        check(autoWindowsHdrDesiredState(true, true, true, false, true, false, false, false),
              "stopping recording while fullscreen allows auto Windows HDR");
        // Explicit user disable, force SDR, playback stop, or immediate teardown still restores immediately.
        check(!autoWindowsHdrDesiredState(false, false, true, false, true, true, true, false),
              "disabling autoWindowsHdr restores immediately even while recording");
        check(!autoWindowsHdrDesiredState(true, false, false, false, true, true, true, false),
              "stopping playback restores managed Windows HDR");
        check(!autoWindowsHdrDesiredState(true, false, true, true, true, true, true, false),
              "forcing SDR preview restores managed Windows HDR");
        check(!autoWindowsHdrDesiredState(true, false, true, false, true, true, true, true),
              "immediate teardown restores managed Windows HDR");
        check(shouldDeferDisplaySrTarget(true), "display-following SR target defers while recording");
        check(!shouldDeferDisplaySrTarget(false), "display-following SR target runs when not recording");
    }
    std::printf("Totals: %d passed, %d failed\n",passes,failures);
    return failures?1:0;
}
