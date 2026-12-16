#define NOMINMAX
#include "veyra/engine/LivePresentationTiming.h"
#include "veyra/engine/LivePairLatency.h"
#include "veyra/engine/LiveContentLagReserve.h"
#include "veyra/engine/LivePresentationResetPolicy.h"
#include "veyra/engine/DisplayLockedPacing.h"
#include "veyra/engine/CudaSliceGuard.h"
#include "veyra/gfx/ScanoutTelemetry.h"
#include "veyra/engine/FgRecoveryBudget.h"
#include "veyra/source/CaptureTiming.h"
#include "veyra/engine/CaptureHalfRate.h"
#include "CaptureHalfRate219.h"
#include "veyra/engine/CapturePreviewClock.h"
#include "veyra/engine/ContentDedup.h"
#include "veyra/pipeline/PictureCompare.h"
#include "veyra/pipeline/FrameBatch.h"
#include <algorithm>
#include <array>
#include <vector>
#include "veyra/engine/FrameRateWindow.h"
#include "veyra/engine/FrameFlowWindow.h"
#include "veyra/engine/ProviderSubmissionCounter.h"
#include "veyra/ui/MaskGeometry.h"
#include "veyra/engine/PresentationScheduler.h"
#include "veyra/engine/PresentationSettings.h"
#include <cmath>
#include <chrono>
#include <limits>
#include <random>
#include <cstdio>
#include <cstdlib>
int main(){
    using veyra::engine::livePairHoldMs;
    int failed=0;
    auto check=[&](bool ok,const char* label){printf("%s %s\n",ok?"PASS":"FAIL",label);if(!ok)++failed;};
    using veyra::engine::CaptureHalfRate;
    {
        using namespace veyra;
        const engine::ProtectionRect region{.1f,.2f,.45f,.65f,false};
        for(unsigned turn=0;turn<4;++turn)for(int mode:{0,1,2,3,4,5,6})for(float zoom:{.6f,1.f,2.4f}){
            engine::PreviewView view;view.userQuarterTurns=turn;view.mode=mode;view.zoom=zoom;view.centerX=.35f;view.centerY=.62f;
            const auto b=ui::mask::hostBounds(region,view,1100,700,1920,1080);
            const auto center=view.sourcePoint((b[0]+b[2])*.5f,(b[1]+b[3])*.5f,1100,700,1920,1080);
            check(std::abs(center.first-.275f)<1e-5f&&std::abs(center.second-.425f)<1e-5f,"mask overlay inverse matches presenter under rotation/aspect/zoom/pan");
        }
        const auto edge=ui::mask::moved(region,5,-5);
        check(std::abs(edge.right-1)<1e-6f&&std::abs(edge.top)<1e-6f&&std::abs((edge.right-edge.left)-.35f)<1e-6f,"drag clamps to source boundary preserving region size");
        auto ellipse=region;ellipse.ellipse=true;
        check(!ui::mask::contains(ellipse,.101f,.201f)&&ui::mask::contains(ellipse,.275f,.425f),"ellipse selection rejects bounding-box corners");
    }
    {
        using namespace veyra::engine;
        constexpr int64_t slot=166667, second=10000000;
        constexpr unsigned smooth=LiveContentLagReserve::kSmooth,ultraLow=LiveContentLagReserve::kUltraLow;
        LiveContentLagReserve reserve;
        reserve.observe(second,slot/8,slot,smooth);
        check(reserve.peak()==0,"capture lag reserve does not seed or learn sub-slot jitter");
        reserve.observe(2*second,slot*3,slot,smooth);
        check(reserve.peak()==slot+slot/10,"smooth capture lag reserve cannot exceed one slot plus jitter allowance");
        reserve.hold(3*second,smooth);
        reserve.hold(90*second,smooth);
        reserve.observe(91*second,0,slot,smooth);
        check(reserve.peak()==slot+slot/10,"a long static screen stops the smooth reserve aging");
        reserve.observe(123*second,0,slot,smooth);
        check(reserve.peak()==0,"capture lag reserve expires after moving content stops beating");
        // C1 (2.2.3 plan): Balanced, the default, keeps half a slot for 5 s of wall time.
        LiveContentLagReserve balanced;
        balanced.observe(second,slot*3,slot);
        check(balanced.peak()==slot/2,"balanced capture lag reserve is at most half a slot");
        balanced.hold(4*second);
        check(balanced.peak()==slot/2,"balanced reserve holds through the next seconds");
        balanced.hold(7*second);
        check(balanced.peak()==0,"a still screen keeps aging the balanced reserve: gone 5 s after the last late beat");
        LiveContentLagReserve quick;
        quick.observe(second,slot*3,slot,ultraLow);
        check(quick.peak()==slot/4,"ultra-low capture lag reserve is at most a quarter slot");
        quick.observe(5*second,0,slot,ultraLow);
        check(quick.peak()==0,"ultra-low capture lag reserve expires after 3 s");

        LivePairLatency phase;
        const auto large=phase.select(second,slot*4,slot*4,2,slot,true);
        const auto afterMap=phase.select(second+slot*2,slot*2,slot*2,2,slot/2,true);
        check(large-afterMap==slot/32,"map exit slews the capture phase even without enough readiness samples");
        check(phase.select(second+slot*4,slot*2,slot*2,2,slot/2)==slot*2+slot/2,
              "other sources retain the original immediate phase cap");
    }
    for(int64_t interval:{166667LL,333333LL}){
        veyra::engine::PresentationScheduler scheduler;
        veyra::engine::PresentationCadence cadence;
        scheduler.reset(1,0,1000000,0,false);
        int presented=0;
        for(int i=0;i<240;++i){
            const auto now=1000000+i*interval;
            const auto due=scheduler.cadenceDeadline(i*interval,now);
            if(!cadence.rateSkipsCandidate(now,due,interval,interval)){
                cadence.submitted(now);++presented;
            }
        }
        check(presented==240,"unpaced capture remains presentable after initial anchor");
        check(!cadence.rateSkipsCandidate(100000000,1000000,interval,interval),"late completion recovers instead of starving on expired media deadline");
        // The cap runs on its own absolute grid (rateSubmitted), not on the
        // spacing anchor that submitted() moves.
        cadence.submitted(100000000);cadence.rateSubmitted(100000000,interval*4);
        check(cadence.rateSkipsCandidate(100000001,100000001,interval,interval*4),"active cap still skips candidates before its next slot");
        cadence.reset();
        check(!cadence.rateSkipsCandidate(100000001,100000001,interval,interval*4),"reset admits first frame immediately");
    }
    for(double fps:{60.0,60000.0/1001.0}){
        CaptureHalfRate sampler;const auto dt=int64_t(std::llround(10000000.0/fps));int kept=0;bool ordered=true;
        for(int i=0;i<600;++i){const bool accepted=sampler.accept(i*dt+(i%3-1)*1000,dt,false);kept+=accepted;ordered&=accepted==(i%2==0);}
        check(kept==300&&ordered,"60/59.94 transport selects one original-PTS frame per pair despite jitter");
        check(sampler.accept(0,dt,false),"backward timestamp reanchors capture sampling");
        check(sampler.accept(dt,dt,true),"history boundary cannot be swallowed by sampling");
        sampler.reset();check(sampler.accept(dt,dt,false),"reset accepts first new frame immediately");
    }
    {
        // Phase onto first copies (2026-10-27). picture(i) is the number of sample i.
        const int64_t dt=166667;
        auto run=[&](auto picture,int start,int count,std::vector<int>& kept){
            CaptureHalfRate sampler;
            for(int i=start;i<start+count;++i){const uint64_t id=picture(i);if(sampler.accept(i*dt+(i%3-1)*1000,dt,false,&id))kept.push_back(i);}
            return sampler.shifts();
        };
        // 30 fps game: samples 2k and 2k+1 show picture k; the grid starts on a second copy.
        std::vector<int> wrong;const auto shifts=run([](int i){return uint64_t(i/2);},1,400,wrong);
        bool firstsAfter=true,noneLost=true;
        for(size_t n=0;n+1<wrong.size();++n)noneLost&=wrong[n+1]/2-wrong[n]/2<=1;
        for(size_t n=6;n<wrong.size();++n)firstsAfter&=wrong[n]%2==0;
        check(shifts==1&&firstsAfter&&noneLost,"30 fps content moves onto first copies once and loses no picture");
        check(wrong.size()>=199&&wrong.size()<=201,"30 fps content keeps 30 per second");
        std::vector<int> right;
        check(run([](int i){return uint64_t(i/2);},0,400,right)==0&&right.size()==200&&std::all_of(right.begin(),right.end(),[](int i){return i%2==0;}),
              "first copies already: no move");
        // 60 fps game: every sample new; the picture numbers change nothing.
        std::vector<int> sixty;CaptureHalfRate plain;int plainKept=0;bool same=true;size_t at=0;
        run([](int i){return uint64_t(i);},0,600,sixty);
        for(int i=0;i<600;++i){const bool accepted=plain.accept(i*dt+(i%3-1)*1000,dt,false);plainKept+=accepted;if(accepted)same&=at<sixty.size()&&sixty[at++]==i;}
        check(same&&size_t(plainKept)==sixty.size(),"60 fps content keeps the plain every-second-sample grid");
        // 45 fps in 60 Hz (new,new,new,repeat): never three second copies in a row.
        std::vector<int> fortyFive;
        check(run([](int i){return uint64_t(i-i/4);},0,600,fortyFive)==0&&fortyFive.size()==300,"irregular content keeps the plain grid");
        // A still screen is no evidence that the half-rate grid sits on second
        // copies. Resuming with true 60 fps must not insert an extra sample.
        // The still starts with a hitch window (samples 242-244 repeat the
        // picture kept at 240 and are skipped); from 245 it is held on the grid:
        // 120 moving + 89 still + 150 at 60 fps.
        CaptureHalfRate still;unsigned stillKept=0;
        for(int i=0;i<720;++i){
            const uint64_t id=i<240?uint64_t(i/2):i<421?1000:uint64_t(1000+i-420);
            stillKept+=still.accept(i*dt,dt,false,&id);
        }
        check(still.shifts()==0&&stillKept==359&&still.repeatsSkipped()==CaptureHalfRate::kHitchSlots-2,
              "half-rate still-to-60 transition does not mistake a hold for second-copy phase");
        // Below 30 (issue #152): a 30 fps-capped game at 29-24 fps shows its
        // pictures two or three times. The plain grid kept 31-32 per second,
        // several of them the picture it had just kept, which frame generation
        // turned into stalls. Each picture is now kept exactly once and kept
        // samples are never adjacent.
        for(double fps:{29.0,28.0,26.0,24.0})for(bool sequenced:{true,false}){
            CaptureHalfRate sampler;std::vector<uint64_t> keptIds;int last=-2;bool spaced=true;
            constexpr int samples=1200;
            for(int i=0;i<samples;++i){
                const uint64_t id=uint64_t(i*fps/60);
                if(sampler.accept(i*dt+(sequenced?0:(i%3-1)*1000),dt,false,&id,sequenced?uint64_t(i+1):0)){
                    spaced&=i-last>=2;last=i;keptIds.push_back(id);
                }
            }
            bool once=true;for(size_t n=0;n<keptIds.size();++n)once&=keptIds[n]==n;
            const auto pictures=uint64_t((samples-1)*fps/60)+1;
            check(once&&keptIds.size()+1>=pictures&&spaced&&sampler.shifts()==0,
                  "below-30 content keeps each picture once, never a repeat or an adjacent sample");
        }
        {
            // A freeze past the hitch window (picture 20 on samples 40-47) is
            // held on the grid from kHitchSlots after its keep, as a still screen.
            CaptureHalfRate sampler;std::vector<int> repeats;uint64_t lastKept=~0ull;
            for(int i=0;i<120;++i){
                const uint64_t id=i<40?uint64_t(i/2):i<48?20:uint64_t(21+(i-48)/2);
                if(sampler.accept(i*dt,dt,false,&id,uint64_t(i+1))){if(id==lastKept)repeats.push_back(i);lastKept=id;}
            }
            check(repeats==std::vector<int>{45,47}&&sampler.repeatsSkipped()==3&&sampler.repeatsHeld()==2,
                  "a freeze longer than the hitch window is held on the grid");
        }
    }
    {
        using namespace veyra::engine;
        constexpr int64_t dt=166667;
        CaptureHalfRate original;
        original.setSkipRepeats(false);
        unsigned kept=0;
        for(int i=0;i<720;++i){
            const uint64_t id=i<240?uint64_t(i/2):i<421?1000:uint64_t(1000+i-420);
            kept+=original.accept(i*dt,dt,false,&id);
        }
        check(kept==360&&original.repeatsSkipped()==0&&original.repeatsHeld()>0,
              "original half-rate keeps 360 samples through still-to-60 transition");
        for(unsigned fps:{29,28,26,24,20})for(bool sequenced:{false,true}){
            CaptureHalfRate compatible;
            original.reset();
            unsigned legacyCount=0,compatibleCount=0;
            for(uint64_t i=0;i<1200;++i){
                const uint64_t picture=i*fps/60,sequence=sequenced?i+1:0;
                const int64_t pts=int64_t(i)*dt;
                legacyCount+=original.accept(pts,dt,false,&picture,sequence);
                compatibleCount+=compatible.accept(pts,dt,false,&picture,sequence);
            }
            check(legacyCount>=600&&original.repeatsHeld()>0&&original.repeatsSkipped()==0,
                  "original half-rate admits repeats on its grid below 30 fps");
            check(compatibleCount==fps*20&&compatible.repeatsHeld()==0,
                  "compatible half-rate retains the changing pictures below 30 fps");
        }
        for(bool skip:{false,true}){
            CaptureHalfRate sampler;sampler.setSkipRepeats(skip);
            unsigned chosen=0;
            bool firsts=true;
            for(uint64_t i=1;i<541;++i){
                const uint64_t picture=i/2;
                if(sampler.accept(int64_t(i)*dt,dt,false,&picture,i+1)){
                    ++chosen;
                    if(i>14)firsts&=(i%2==0);
                }
            }
            check(sampler.shifts()==1&&firsts&&chosen>=269&&chosen<=271,
                  "both selectors move onto the first copy of a locked 30 fps stream");
        }
        CaptureHalfRate switcher;
        const uint64_t repeated=9;
        switcher.accept(0,dt,false,&repeated,1);
        switcher.accept(dt,dt,false,&repeated,2);
        check(!switcher.accept(2*dt,dt,false,&repeated,3),"compatible mode waits on a due repeat");
        check(switcher.setSkipRepeats(false)&&switcher.accept(3*dt,dt,false,&repeated,4)&&
              !switcher.setSkipRepeats(false)&&!switcher.accept(4*dt,dt,false,&repeated,5)&&
              switcher.accept(5*dt,dt,false,&repeated,6),"switch clears pending repeat wait and reanchors once");
        EnhancementSettings newer,previous;
        previous.content=ContentRate::Capture60To30;
        newer.content=ContentRate::Capture60To30Original;
        check(previous.sameVideoConfiguration(newer)&&previous.sameActiveVideoParameters(newer),
              "switching half-rate variants retains graph revision and active parameters");
    }
    {
        // Deterministic mixed input with repeat runs, absent metadata, missing
        // callbacks, restarts, jitter, invalid periods and transport changes.
        using veyra::engine::test::CaptureHalfRate219;
        std::mt19937 rng{219220};
        unsigned samples=0,disagreements=0;
        for(unsigned run=0;run<128;++run){
            CaptureHalfRate219 reference;
            CaptureHalfRate original;
            original.setSkipRepeats(false);
            int64_t pts=1000000;
            uint64_t sequence=15,picture=0;
            unsigned periodIndex=0;
            for(unsigned n=0;n<8192;++n){
                if(n%121==0){reference.reset();original.reset();}
                const auto flags=rng();
                if(flags%257==0)periodIndex=(periodIndex+1)%3;
                const auto period=std::array<int64_t,3>{166667,166833,0}[periodIndex];
                const auto nominal=std::max<int64_t>(period,166667);
                const unsigned skip=flags%41==0?2+flags%8:1;
                pts+=int64_t(skip)*nominal+int(rng()%20001)-10000;
                if(flags%67==0)pts-=3*nominal;
                if(flags%139==0)sequence=1;
                else sequence+=skip;
                if(flags%7<2)++picture;
                const auto* pictureArg=flags%19==0?nullptr:&picture;
                const uint64_t sequenceArg=flags%5==0||run%4==0?0:sequence;
                const bool boundary=flags%313==0;
                const bool before=reference.accept(pts,period,boundary,pictureArg,sequenceArg);
                const bool after=original.accept(pts,period,boundary,pictureArg,sequenceArg);
                ++samples;
                disagreements+=before!=after;
            }
            check(reference.shifts()==original.shifts()&&reference.gridKept()==original.gridKept()&&
                  reference.secondCopiesKept()==original.secondCopiesKept(),"v2.1.9 diagnostics agree on the random sequence");
        }
        std::printf("HALF_RATE_PARITY samples=%u disagreements=%u\n",samples,disagreements);
        check(disagreements==0,"original half-rate chooses exactly the same samples as v2.1.9");
    }
    check(!CaptureHalfRate::supported(30)&&!CaptureHalfRate::supported(18)&&!CaptureHalfRate::supported(120)&&CaptureHalfRate::supported(59.94),"60-to-30 setting does not halve other transport modes");
    {
        constexpr int64_t dt=166667;
        CaptureHalfRate sampler;unsigned kept=0;bool spaced=true;int last=-2;
        for(int i=1;i<=1200;++i){
            // The card still sends 60 callbacks: its reported PTS runs 25% fast.
            if(sampler.accept(i*208333,dt,false,nullptr,uint64_t(i))){++kept;spaced&=i-last>=2;last=i;}
        }
        check(kept==600&&spaced,"half-rate uses callback sequence despite driver timestamp drift");
        CaptureHalfRate late;last=-2;spaced=true;
        for(int i=1;i<=600;++i){
            if(i%11==0)continue; // reader missed an input; don't invent a source reset
            if(late.accept(i*dt,dt,false,nullptr,uint64_t(i))){spaced&=i-last>=2;last=i;}
        }
        check(spaced,"half-rate mailbox misses never trigger an adjacent catch-up sample");
        check(!veyra::engine::presentationGenerationResetRequired(false,static_cast<veyra::pipeline::FrameFlags>(veyra::pipeline::FrameFlagBits::Drop)),
              "mailbox-only loss is not a new cadence or presentation generation");
    }
    veyra::engine::FrameRateWindow rate;rate.reset(0);
    for(int i=1;i<=60;++i)rate.complete(i*166666);
    check(std::abs(rate.rate(10000000)-60)<.01,"one second counts 60 actual completion events");
    check(rate.rate(15000000)==30&&rate.rate(20000000)==0,"stalled GPU rate decays to zero without new events");
    rate.reset(20000000);check(rate.rate(21000000)==0,"revision reset discards old FPS");
    for(int i=1;i<=30;++i)rate.complete(20000000+i*333333);
    check(std::abs(rate.rate(30000000)-30)<.01,"30 real completions are not multiplied by FG");
    rate.reset(0);for(int i=1;i<=1000;++i)rate.complete(i*10000);
    check(rate.rate(10000000)==1000,"completion rate has no 60 or 120fps cap");
    {
        using veyra::engine::ProviderSubmissionCounter;
        ProviderSubmissionCounter counter;
        auto d=counter.observe(7,52,39);
        check(d.presented==52&&d.generated==39&&!d.restarted,"first provider report counts its real completions");
        d=counter.observe(8,1,0);
        check(d.presented==1&&d.generated==0&&d.restarted,"resize with unchanged settings never subtracts old XeSS totals");
        d=counter.observe(8,4,3);
        check(d.presented==3&&d.generated==3&&!d.restarted,"new provider session advances from its own baseline");
        d=counter.observe(8,0,0);
        check(d.presented==0&&d.generated==0&&d.restarted,"provider-local resize rollback is safe without a presenter generation change");
        counter.reset(8,100,75);d=counter.observe(8,104,75);
        check(d.presented==4&&d.generated==0,"settings revision baseline excludes previously reported provider totals");
        d=counter.observe(8,104,78);
        check(d.presented==0&&d.generated==3,"asynchronous generated-only report is consumed independently");
        d=counter.observe(9,200,150);
        check(d.presented==200&&d.generated==150&&d.restarted,"session generation catches a restart even when new totals exceed old totals");
        d=counter.observe(10,0,0);d=counter.observe(10,4,3);
        check(d.presented==4&&d.generated==3,"backend off and on starts a fresh bounded delta");
        veyra::engine::CountedFrameRateWindow counted;counted.reset(0);
        for(int i=1;i<=60;++i)counted.complete(i*166666,4);
        check(std::abs(counted.rate(10000000)-240)<.01,"weighted provider rate preserves actual 4X reports");
        check(counted.rate(15000000)==120&&counted.rate(20000000)==0,"weighted reports expire without fabricating output");
        constexpr uint64_t fieldRemaining=0xffffffff7f04d88bULL; // saved R15 in the 21:05:46 dump
        counted.reset(0);counted.complete(10000000,fieldRemaining);
        check(std::isfinite(counted.rate(10000000))&&counted.rate(20000000)==0,"near-UINT64_MAX SDK report does bounded work and expires");
        veyra::engine::FrameCompletionRates rates(0);
        const auto begin=std::chrono::steady_clock::now();
        rates.xess(fieldRemaining,10000000);
        veyra::diagnostics::FrameFlowMetrics metrics;rates.snapshot(metrics,10000000);
        check(std::chrono::steady_clock::now()-begin<std::chrono::milliseconds(500)&&std::isfinite(metrics.xessSdkSubmitFps),"actual FrameCompletionRates consumes the field underflow value without a CPU loop");
        rates.snapshot(metrics,20000000);
        check(metrics.xessSdkSubmitFps==0,"provider report cannot pin measured FPS after the source stops");
    }
    using veyra::source::captureDuration;using veyra::engine::liveSourceInterval100ns;
    using veyra::source::captureDiscontinuity;
    {
        using veyra::engine::CapturePreviewClock;
        constexpr int64_t period=166834, hostStart=10000000, wrongPeriod=208333;
        CapturePreviewClock normal, vrr, broken;
        CaptureHalfRate rawSampler, fixedSampler;
        bool original=true, variable=true, stable=true;
        unsigned transitions=0, hardBreaks=0, rawKept=0, fixedKept=0;
        int64_t lastFixed=0, vrrPts=0;
        for(uint64_t i=1;i<=1200;++i){
            const auto frame=static_cast<int64_t>(i);
            const auto jitter=(frame%3-1)*2500;
            const auto correctPts=frame*period;
            const auto arrival=hostStart+correctPts+jitter;
            const auto raw=frame*wrongPeriod;
            const auto unchanged=normal.observe(i,correctPts,arrival,period,false);
            original&=!unchanged.corrected&&!unchanged.discontinuity&&unchanged.pts==correctPts;
            vrrPts+=frame%2?208333:166834;
            const auto variableFrame=vrr.observe(i,vrrPts,hostStart+vrrPts,period,false);
            variable&=!variableFrame.corrected&&!variableFrame.discontinuity&&variableFrame.pts==vrrPts;
            const auto fixed=broken.observe(i,raw,arrival,period,false);
            if(fixed.discontinuity)++hardBreaks;
            if(fixed.discontinuity||fixed.retimed){++transitions;fixedSampler.reset();}
            if(i>120){
                stable&=fixed.corrected&&std::llabs(fixed.pts-lastFixed-period)<=period/64;
                rawKept+=rawSampler.accept(raw,period,false);
                fixedKept+=fixedSampler.accept(fixed.pts,period,false);
            }
            lastFixed=fixed.pts;
        }
        check(original,"capture preview clock leaves normal 59.94 PTS intact");
        check(variable,"capture preview clock preserves genuine varying arrival and PTS intervals");
        check(stable&&transitions==1&&fixedKept==540&&rawKept>=670,
              "capture preview clock restores 59.94 and 29.97 sampling with 20.83 ms driver PTS");
        check(hardBreaks==0,"entering preview clock correction on a continuous timeline keeps NR/FG history");
        const auto stalled=broken.observe(1201,1200*wrongPeriod+10000,hostStart+1200*period+5310000,period,false);
        check(!stalled.corrected&&stalled.discontinuity,"capture preview clock preserves a real 531 ms stall even when PTS hides it");

        CapturePreviewClock recovered;
        for(uint64_t i=1;i<=64;++i)recovered.observe(i,int64_t(i)*wrongPeriod,hostStart+int64_t(i)*period,period,false);
        bool restored=false;
        for(uint64_t i=65;i<=112;++i){
            const int64_t raw=64*wrongPeriod+int64_t(i-64)*period;
            const auto f=recovered.observe(i,raw,hostStart+int64_t(i)*period,period,false);
            restored|=f.discontinuity&&!f.corrected&&f.pts==raw;
        }
        check(restored&&!recovered.correcting(),"capture preview clock returns to recovered driver timing");

        CapturePreviewClock skipped;
        bool corrected=false;
        for(uint64_t i=1;i<=64;++i){
            if(i%4==0)continue;
            corrected=skipped.observe(i,int64_t(i)*wrongPeriod,hostStart+int64_t(i)*period,period,false).corrected;
        }
        check(corrected,"capture preview clock accounts for skipped mailbox sequence numbers");

        // Elgato 4K Pro log pattern: a driver PTS jump inside the 16-frame
        // window starts correction, and the next late callback ends it. Both
        // edges continue the emitted timeline, so neither may reset history.
        CapturePreviewClock flap;
        unsigned flapBreaks=0, flapRetimes=0;
        int64_t flapLast=0;
        bool flapMonotonic=true;
        for(uint64_t i=1;i<=40;++i){
            const int64_t raw=int64_t(i)*period+(i>=10?5*period/2:0);
            const int64_t arrival=hostStart+int64_t(i)*period+(i==18?80000:0);
            const auto f=flap.observe(i,raw,arrival,period,false);
            flapBreaks+=f.discontinuity;flapRetimes+=f.retimed;
            flapMonotonic&=f.pts>flapLast;flapLast=f.pts;
        }
        check(flapBreaks==0&&flapRetimes==2&&flapMonotonic&&!flap.correcting(),
              "preview clock correction flapping on delivery jitter retimes without history resets");

        // Leaving correction onto a raw timeline that runs backwards must
        // still be a hard break.
        CapturePreviewClock behind;
        for(uint64_t i=1;i<=17;++i)behind.observe(i,int64_t(i)*period+(i>=10?5*period/2:0),hostStart+int64_t(i)*period,period,false);
        const auto back=behind.observe(18,17*period,hostStart+18*period+80000,period,false);
        check(behind.correcting()==false&&back.discontinuity&&!back.retimed,
              "leaving correction onto an earlier raw PTS still resets history");
    }
    veyra::source::CaptureDriverDiscontinuity driverFlag;
    auto flag=[&](bool flagged=true,bool native=true,bool timed=true,double pts=1.0/60,double arrival=1.0/60){
        return driverFlag.observe(flagged,native,timed,true,pts,arrival,60);
    };
    check(flag()&&flag()&&!flag(),"persistent native flag requires three continuous timestamp pairs");
    bool stable=true;for(int i=0;i<10000;++i)stable&=!flag();
    check(stable,"persistent flag cannot keep frame generation in warmup");
    check(flag(true,true,true,-.01),"backward time preserves flagged reset");
    check(flag()&&flag()&&!flag(),"clock break requires new continuity evidence");
    check(flag(true,true,true,.1),"missing source frames preserve flagged reset");
    check(flag(true,true,true,1.0/60,.2),"arrival stall preserves flagged reset even with smooth PTS");
    check(flag(true,true,false),"missing sample timestamps preserve driver reset");
    stable=true;for(int i=0;i<20;++i)stable&=flag(true,false);
    check(stable,"compressed reference chains never suppress driver discontinuity");
    {
        // MJPEG is intra-only: an isolated driver flag with continuous clocks
        // must not reset history, while every real timing break still does.
        auto mjpeg=[](bool flagged=true,bool timed=true,bool previous=true,double pts=1.0/60,double arrival=1.0/60){
            return veyra::source::captureMjpegDriverBreak(flagged,timed,previous,pts,arrival,60);
        };
        check(!mjpeg(),"isolated MJPEG flag with continuous clocks keeps frame-generation history");
        bool mjpegStable=true;
        for(int i=0;i<600;++i)mjpegStable&=!mjpeg(i%18==0,true,true,.0166+.0004*(i%3),.0167);
        check(mjpegStable,"~3.3 flags per second on a 60 Hz MJPEG stream never reset history");
        check(!mjpeg(false,true,true,-.01),"unflagged MJPEG sample is not a driver break");
        check(mjpeg(true,true,false),"first MJPEG sample keeps its discontinuity");
        check(mjpeg(true,false),"MJPEG flag without complete sample time still resets");
        check(mjpeg(true,true,true,-.01),"MJPEG flag with backward sample clock still resets");
        check(mjpeg(true,true,true,.1,.1),"MJPEG flag across missing source frames still resets");
        check(mjpeg(true,true,true,1.0/60,.2),"MJPEG flag with an arrival stall still resets");
        check(mjpeg(true,true,true,.002,.002),"MJPEG flag with a sub-half-frame sample delta still resets");
        check(veyra::source::captureMjpegDriverBreak(true,true,true,1.0/60,1.0/60,0),"MJPEG flag without a nominal rate still resets");
    }
    check(!flag(false)&&flag(),"isolated flag after unflagged sample always resets");
    driverFlag.reset();check(flag(),"reconnect clears persistent flag evidence");
    driverFlag.reset();
    check(driverFlag.observe(true,true,true,false,0,0,60),"first sample keeps its discontinuity");
    check(flag(true,true,true,.0164827,.0164222)&&
          flag(true,true,true,.0171206,.0172319)&&
          !flag(true,true,true,.0165042,.0164009),"user log initial callback cadence exits repeated reset");
    check(captureDiscontinuity(true,true,flag(),true,1,1+1.0/60,60),"filter cannot erase an unconsumed mailbox boundary");
    check(!captureDiscontinuity(false,true,flag(),true,1,1+1.0/60,60),"after boundary delivery continuous flagged frames can form a pair");
    check(!captureDiscontinuity(true,false,false,true,1,1+1.0/60,60),"continuous callbacks remain continuous while mailbox is overwritten");
    check(captureDiscontinuity(true,true,false,true,1,1+1.0/60,60),"driver discontinuity survives mailbox overwrite");
    check(!captureDiscontinuity(false,true,false,true,1,1+1.0/60,60),"consumed driver discontinuity does not leak to next packet");
    check(captureDiscontinuity(false,false,true,true,1,1+1.0/60,60),"driver discontinuity retained at normal cadence");
    check(captureDiscontinuity(false,false,false,true,1,0.5,60),"backwards callback clock remains hard discontinuity");
    check(captureDiscontinuity(false,false,false,true,1,1.2,60),"callback gap remains hard discontinuity");
    driverFlag.reset();
    unsigned resets=0;double vrrPts=0;bool vrrContinuous=true;
    for(int i=0;i<2400;++i){
        const double delta=1./(i%4==0?48.:i%4==1?120.:i%4==2?60.:90.);
        const bool boundary=driverFlag.observe(true,true,true,i>0,delta,delta+.0002,120);
        resets+=boundary;
        vrrContinuous&=!veyra::source::captureClockBreak(vrrPts,vrrPts+delta,120);
        const auto interval=veyra::engine::capturePairInterval100ns({83333,10000000},120,vrrPts*1000,(vrrPts+delta)*1000,false);
        if(std::abs(interval-delta*1e7)>1)++failed;
        vrrPts+=delta;
    }
    check(vrrContinuous,"2400 variable 48-120 Hz intervals preserve source history");
    check(resets==3,"120 Hz format with 48-120 Hz VRR exits persistent driver-flag warmup");
    check(driverFlag.observe(true,true,true,true,.2,.2,120),"VRR still resets on a real 200 ms stall");
    check(driverFlag.observe(true,true,true,true,.02,.09,120),"VRR does not hide source/arrival disagreement");
    check(veyra::source::captureClockBreak(1,.9,120),"VRR preserves backward-clock reset");
    check(veyra::engine::capturePairInterval100ns({83333,10000000},120,0,20,true)==83333,"reset does not reuse stale A/B interval");
    // Caller passes reset||skipped: a span across frames the player dropped is
    // not the source cadence (60 Hz capture, 100 ms gap -> keep 16.7 ms phase).
    check(veyra::engine::capturePairInterval100ns({166667,10000000},60,1000,1100,true)==166667,"skip gap does not stretch the presentation phase");
    {
        veyra::engine::CapturePairBudgetClock budget;
        for(int i=0;i<8;++i)budget.observe(166666,166666);
        // HWS capture, DirectML 2x: a short pair triggered the two-second hold
        // even though its 16.249 ms GPU estimate fit the running source rate.
        check(budget.observe(161535,166666)>162490,"one early callback keeps the sustainable pair budget");
        check(budget.observe(171797,166666)==166666,"compensating span cannot grow the negotiated budget");
        check(budget.limit2x(143500,17000,10000)==56333,"2x cap includes base work and deadline margin only once");
        check(budget.limit2x(0,17000,10000)==0,"no extra phase during overload");
        check(budget.limit2x(27000,17000,10000)==27000,"short work does not gain artificial delay");
        for(int i=0;i<8;++i)budget.observe(158000,166666);
        check(budget.observe(158000,166666)==158000,"sustained faster input tightens the budget");
        check(budget.observe(83333,166666)==83333,"a cadence change passes through immediately");
        check(budget.limit2x(143500,17000,10000)==143500,"out-of-band and variable spans retain the original allowance");
        check(budget.observe(162000,166666)==162000,"no stale spans after a cadence change");
        check(budget.observe(333333,333333)==333333,"negotiated rate change starts a new window");
        budget.reset();
        check(budget.observe(320000,333333)==320000,"no prior pair budget across history resets");
    }
    {
        using veyra::engine::fixedHalfRateRephaseDeadline;
        constexpr int64_t previous=1000000,slot=166667;
        // T900 source 1933 -> 1934: the rejected short pair put B 1.60 ms
        // before the preceding real A.
        const auto due=fixedHalfRateRephaseDeadline(previous-16000,previous,slot);
        check(due==previous+slot,"an isolated first-copy correction preserves the preceding presentation phase");
        check(fixedHalfRateRephaseDeadline(previous+20000,previous,slot)==previous+slot,"an early real frame cannot bunch even when its deadline is ordered");
        check(fixedHalfRateRephaseDeadline(previous+2*slot,previous,slot)==previous+2*slot,"normally spaced deadlines remain unchanged");
        check(fixedHalfRateRephaseDeadline(previous,0,slot)==previous,"no prior pair leaves the deadline unchanged");
        check(fixedHalfRateRephaseDeadline(previous-48000,previous,slot)==previous+slot,"a compressed short-pair deadline keeps one slot of spacing under GPU load");
    }
    constexpr auto drop=static_cast<veyra::pipeline::FrameFlags>(veyra::pipeline::FrameFlagBits::Drop);
    constexpr auto resize=static_cast<veyra::pipeline::FrameFlags>(veyra::pipeline::FrameFlagBits::Resize);
    check(veyra::pipeline::breaksHistory(drop),"mailbox overwrite resets temporal history");
    check(!veyra::engine::presentationGenerationResetRequired(false,drop),"missing future input retains an earlier complete interpolation pair");
    check(!veyra::engine::presentationGenerationResetRequired(false,0),"preview skip alone does not invalidate leased earlier output");
    check(veyra::engine::presentationGenerationResetRequired(true,drop),"explicit reset invalidates old output even when accompanied by a drop");
    check(veyra::engine::presentationGenerationResetRequired(false,resize|drop),"drop cannot mask a resource boundary");
    check(!veyra::engine::presentationDrainRequired(false,drop),"mailbox overwrite retains queued real presentation");
    check(veyra::engine::presentationDrainRequired(false,resize),"resize drains resource-bound presentation");
    check(!veyra::engine::generatedPresentationCurrent(4,5),"history reset suppresses queued generated frame");
    check(veyra::engine::generatedPresentationCurrent(5,5),"current generation remains presentable");
    check(veyra::pipeline::FramePacket{}.duration.isUnknown(),"unset packet duration is unknown, not known zero");
    check(captureDuration(100,166767,true,333333).to100ns()==166667,"sample duration wins over nominal");
    check(captureDuration(100,100,false,333333).to100ns()==333333,"missing sample stop uses nominal30fps");
    check(captureDuration(100,90,true,0).isUnknown(),"invalid sample and absent nominal stay unknown");
    check(liveSourceInterval100ns({1,1000},60)==10000,"1000fps packet not clamped to120fps");
    check(liveSourceInterval100ns({0,1},1000)==10000,"1000fps nominal fallback accepted");
    check(liveSourceInterval100ns({0,1},60)==166667,"known zero cannot turn60fps into120fps");
    check(liveSourceInterval100ns(captureDuration(0,0,false,333333),60)==333333,"30fps packet retained by scheduler");
    check(liveSourceInterval100ns({INT64_MAX,1},60)==1000000,"huge duration clamps before integer conversion");
    for(unsigned factor:{2u,4u,6u}){
        veyra::engine::PresentationScheduler scheduler;
        int64_t pts=0,previousDeadline=0;bool ordered=true;
        for(unsigned i=0;i<100;++i){
            const int64_t dt=i%2?200000:400000;pts+=dt;
            const auto phase=veyra::engine::livePhaseInterval100ns({dt,10000000},30,true);
            scheduler.resetPair(1,pts,pts,phase);
            if(i)ordered&=scheduler.deadline(pts-dt+dt/factor)>previousDeadline;
            previousDeadline=scheduler.deadline(pts);
        }
        check(ordered,"jittery compositor input cannot schedule a new pair before the preceding real frame");
    }
    check(veyra::engine::livePhaseInterval100ns({1,30},60,false)==333333,"device sample duration still overrides nominal capture rate");
    check(livePairHoldMs(false,1822.09,22.64)==0,"no-FG never waits on stale source PTS");
    check(livePairHoldMs(false,1e12,0)==0,"no-FG absolute PTS cannot add latency");
    check(livePairHoldMs(true,100,90)==10,"50fps FG pair half interval");
    check(std::abs(livePairHoldMs(true,100,100-1000./120)-1000./120)<1e-8,"60fps FG pair half interval");
    check(livePairHoldMs(true,1e12,0)<=1000./30,"timestamp jump has bounded hold");
    check(livePairHoldMs(true,10,20)==0,"backwards PTS cannot sleep negatively");
    check(livePairHoldMs(true,std::numeric_limits<double>::infinity(),0)==0,"nonfinite PTS rejected");
    {
        using veyra::engine::LiveArrivalSmoother;
        const int64_t interval=333667,lead=LiveArrivalSmoother::kLead100ns;
        LiveArrivalSmoother clean;bool exact=true;
        for(int i=0;i<300;++i)exact&=clean.anchor(i*interval,i*interval+5000000,interval)==i*interval+5000000-lead;
        check(exact,"callbacks without jitter anchor where they arrive, less the lead");
        clean.reset();check(clean.anchor(0,7000000,interval)==7000000-lead,"after a reset the first callback is the anchor");
        // Field log 2026-10-31: 29.972 fps, callback sd 1.87 ms, PTS 800 ppm off the
        // host clock (either way here). 100 ns units.
        const auto gaussian=[](uint32_t& seed,double sd){double sum=0;for(int i=0;i<12;++i){seed=seed*1664525u+1013904223u;sum+=double(seed>>8)/double(1u<<24);}return (sum-6)*sd;};
        for(double ppm:{800.0,-800.0,0.0}){
            LiveArrivalSmoother smoother;uint32_t seed=7;double shift=0,spread=0,raw=0;unsigned count=0;
            for(unsigned n=0;n<6000;++n){
                const double line=n*333643.0+40000,callback=line+gaussian(seed,18700);
                const auto anchor=smoother.anchor(int64_t(n*333643.0*(1-ppm*1e-6)),int64_t(callback),interval);
                if(n<300)continue;
                shift+=double(anchor+lead)-line;spread+=std::abs(double(anchor+lead)-line);raw+=std::abs(callback-line);++count;
            }
            printf("anchor at %.0f ppm: mean %.3f ms from the callback line, mean distance %.3f ms, callback %.3f ms\n",ppm,shift/count/10000,spread/count/10000,raw/count/10000);
            check(std::abs(shift/count)<=1000,"the anchor keeps the mean callback whichever clock is faster: no added delay");
            check(spread*2<raw,"the anchor carries less than half of the callback jitter");
        }
        LiveArrivalSmoother jumps;
        for(int i=0;i<100;++i)jumps.anchor(i*interval,i*interval+50000,interval);
        check(jumps.anchor(100*interval,100*interval+140000,interval)==100*interval+50000-lead,"one callback 9 ms off the line does not move it");
        check(jumps.anchor(101*interval,101*interval+50000,interval)==101*interval+50000-lead&&jumps.snaps()==0,"and the next one is back on the line");
        check(jumps.anchor(102*interval,102*interval+140000,interval)==102*interval+50000-lead&&jumps.anchor(103*interval,103*interval-40000,interval)==103*interval+50000-lead,"callbacks off the line on opposite sides do not move it");
        check(jumps.anchor(104*interval,104*interval-40000,interval)==104*interval-40000-lead&&jumps.snaps()==1,"a second one on the same side moves it at once");
        for(int i=105;i<115;++i)jumps.anchor(i*interval,i*interval+10000,interval);
        int64_t settled=0;
        for(int i=115;i<195;++i)settled=jumps.anchor(i*interval,i*interval+10000,interval)-i*interval;
        check(std::abs(settled-(10000-lead))<=1000,"a 5 ms step within the limit is tracked within 90 pairs");
        LiveArrivalSmoother fast;
        for(int i=0;i<20;++i)fast.anchor(i*83333,i*83333+50000,83333);
        check(fast.anchor(20*83333,20*83333+85000,83333)==20*83333+50000-lead&&fast.anchor(21*83333,21*83333+85000,83333)==21*83333+85000-lead,"the limit follows a shorter interval");
        using veyra::engine::liveGeneratedGrace100ns;
        check(liveGeneratedGrace100ns(1000000,1000000)==100000&&liveGeneratedGrace100ns(1000000,1010000)==100000,"on time or early callback: a generated frame keeps 10 ms from its due time");
        check(liveGeneratedGrace100ns(1030000,1000000)==130000,"late callback: its frame expires when it did on the callback anchor");
        using veyra::engine::liveFramesShareRefresh;
        const double refresh=166667;
        check(liveFramesShareRefresh(1020000,1100000,1000000,refresh,10000),"no vblank between the two presents: one refresh shows them");
        check(!liveFramesShareRefresh(1120000,1300000,1000000,refresh,10000),"a vblank between them: both are shown");
        check(liveFramesShareRefresh(1160000,1300000,1000000,refresh,10000),"a present inside the latch misses that vblank");
        check(!liveFramesShareRefresh(1020000,1100000,1000000,0,10000),"no refresh grid selects nothing");
        check(liveFramesShareRefresh(1300000,1250000,1000000,refresh,10000),"a generated frame ready after its real frame cannot be shown");
        using veyra::engine::liveSmoothedCapacityWaitMs;
        check(liveSmoothedCapacityWaitMs(3.125)==2&&liveSmoothedCapacityWaitMs(4.17)==2,"high refresh MFG keeps the 2 ms capacity wait");
        check(std::abs(liveSmoothedCapacityWaitMs(16.68)-1.03)<.01&&liveSmoothedCapacityWaitMs(33.4)==1,"60 Hz 2X waits about 1 ms, and never less");
        check(liveSmoothedCapacityWaitMs(8.33)>1.5&&liveSmoothedCapacityWaitMs(8.33)<2,"120 Hz 2X lies between");
        check(liveSmoothedCapacityWaitMs(16.68,0)==liveSmoothedCapacityWaitMs(16.68),"no callback jitter: the same wait");
        check(liveSmoothedCapacityWaitMs(16.68,.04)<1.2,"a steady card barely waits longer");
        check(std::abs(liveSmoothedCapacityWaitMs(16.68,.48)-2.5)<.01,"sd 0.6 ms (mean distance 0.48 ms) waits 2.5 ms");
        check(liveSmoothedCapacityWaitMs(16.68,1.5)==3&&liveSmoothedCapacityWaitMs(33.4,20)==3,"and nothing waits more than 3 ms");
        check(liveSmoothedCapacityWaitMs(4.17,5)==2&&liveSmoothedCapacityWaitMs(8.33,5)==liveSmoothedCapacityWaitMs(8.33)&&liveSmoothedCapacityWaitMs(12.4,5)==liveSmoothedCapacityWaitMs(12.4),"above 80 fps the wait ignores the jitter");
        using veyra::engine::liveHalfRateCapacityWaitMs;
        check(std::abs(liveHalfRateCapacityWaitMs(2,16.68,8.33,16.68)-7.85)<.01,"59.94 on 120 Hz can wait with a refresh left for the real frame");
        check(liveHalfRateCapacityWaitMs(2,16.68,8.33,8.7)==2,"a late pair gets only the regular wait");
        check(liveHalfRateCapacityWaitMs(2,16.68,16.67,16.68)==2,"60 Hz keeps the existing wait");
        check(liveHalfRateCapacityWaitMs(2,16.68,0,16.68)==2,"unknown refresh keeps the existing wait");
        check(liveHalfRateCapacityWaitMs(2,16.68,3.125,16.68)==3.125,"fast refresh waits at most one refresh");
        const auto measuredJitter=[&](double sdMs){
            LiveArrivalSmoother smoother;uint32_t seed=7;
            for(unsigned n=0;n<2000;++n)smoother.anchor(int64_t(n*333643.0*(1-800e-6)),int64_t(n*333643.0+40000+gaussian(seed,sdMs*10000)),interval);
            return smoother.jitterMs();
        };
        check(liveSmoothedCapacityWaitMs(16.68,measuredJitter(.05))<1.25,"the smoother's measure of sd 0.05 ms stays near 1 ms");
        check(std::abs(liveSmoothedCapacityWaitMs(16.68,measuredJitter(.6))-2.5)<.4,"its measure of sd 0.6 ms lands near 2.5 ms");
        check(liveSmoothedCapacityWaitMs(16.68,measuredJitter(1.87))==3,"its measure of sd 1.87 ms reaches the limit");
        // Present(0,0) on 60.005 Hz fed with those pairs on the adaptive phase. VFG
        // medium: generated ready 8.5 ms after the callback, 0.3 ms of wake-up jitter.
        // The panel shows the last present before each refresh. A real frame replaced
        // there still reached it inside the next generated frame, so it counts too.
        struct Shown{unsigned lost=0,lostReal=0,count=0;double mean=0,callbackP95=0;};
        const auto display=[&](bool smooth,double ppm){
            const double refresh=1e7/60.0049,source=1e7/29.9722,ready=85000,delay=ready+source/2+5000,latch=3000;
            struct Item{double time;bool real;double capture,callback;};
            std::vector<Item> items;items.reserve(36000);uint32_t seed=11;LiveArrivalSmoother smoother;
            for(unsigned n=0;n<18000;++n){
                const double capture=n*source,callback=capture+40000+gaussian(seed,18700);
                const double anchor=smooth?double(smoother.anchor(int64_t(capture*(1-ppm*1e-6)),int64_t(callback),int64_t(source))):callback;
                const double real=anchor+delay;
                items.push_back({std::max(real-source/2,callback+ready)+std::abs(gaussian(seed,3000)),false,capture,callback});
                items.push_back({real+std::abs(gaussian(seed,3000)),true,capture,callback});
            }
            std::stable_sort(items.begin(),items.end(),[](const Item& a,const Item& b){return a.time<b.time;});
            Shown r;std::vector<double> fromCallback;std::vector<const Item*> replaced;const Item* pending=nullptr;double sum=0;
            double scan=(std::floor((items[0].time+latch)/refresh+1e-9)+1)*refresh;
            for(const auto& item:items){
                while(scan<=item.time+latch){
                    if(pending){
                        if(pending->real)replaced.push_back(pending);
                        for(const auto* shown:replaced){sum+=scan-shown->capture;fromCallback.push_back(scan-shown->callback);}
                    }
                    pending=nullptr;replaced.clear();scan+=refresh;
                }
                if(pending){++r.lost;if(pending->real){++r.lostReal;replaced.push_back(pending);}}
                pending=&item;
            }
            std::sort(fromCallback.begin(),fromCallback.end());
            r.count=unsigned(items.size());r.mean=sum/fromCallback.size();r.callbackP95=fromCallback[(fromCallback.size()-1)*95/100];
            return r;
        };
        for(double ppm:{800.0,-800.0}){
            const auto before=display(false,ppm),after=display(true,ppm);
            printf("60 Hz display at %.0f ppm: lost %.2f%% -> %.2f%%, real %.2f%% -> %.2f%%, capture-to-panel mean %.2f -> %.2f ms, callback P95 %.2f -> %.2f ms\n",ppm,100.0*before.lost/before.count,100.0*after.lost/after.count,100.0*before.lostReal/before.count,100.0*after.lostReal/after.count,before.mean/10000,after.mean/10000,before.callbackP95/10000,after.callbackP95/10000);
            check(after.lost*10<=before.lost*8,"60 Hz replay: at least a fifth fewer frames are lost");
            check(after.lostReal*5<=before.lostReal,"60 Hz replay: real frames are hardly lost any more");
            check(after.mean<=before.mean,"60 Hz replay: capture-to-panel latency does not grow");
            check(after.callbackP95<=before.callbackP95+2000,"60 Hz replay: the latency this application reports does not grow at P95");
        }
    }
    {
        using veyra::engine::LiveCapturePacer;
        using veyra::engine::FramePaceWindow;
        constexpr int64_t period = 166667, base = 100000000;
        // A late packet is followed by a short interval, as on the T900.
        constexpr std::array<int64_t, 8> phase{-9500, 33490, -3500, 0, -6000, 9900, -10050, 1500};
        LiveCapturePacer capture;
        FramePaceWindow before, after;
        int64_t last = 0;
        bool bounded = true;
        for (int i = 0; i < 720; ++i) {
            const auto pts = i * period;
            const auto arrival = base + pts + i * 80 + phase[i % phase.size()];
            const auto deadline = capture.deadline(pts, arrival, period);
            const auto presented = std::max(arrival + 6000, deadline);
            bounded &= !deadline || (deadline >= arrival && deadline - arrival <= LiveCapturePacer::kMaxHold100ns);
            if (i >= 60) {
                before.complete(arrival + 6000);
                after.complete(presented);
            }
            last = presented;
        }
        check(bounded && before.lowFps(last).value_or(0) < 50 && after.lowFps(last).value_or(0) > 57,
              "jittery 60 Hz card keeps regular real-frame delivery with bounded hold");

        const auto afterGap = capture.deadline(722 * period, base + 722 * period + 61000, period);
        check(!afterGap, "missed capture frame drops old pacing anchor immediately");
        const auto wrongPts = capture.deadline(721 * period, base + 723 * period + 61000, period);
        check(!wrongPts, "backwards device timestamp returns to ready-driven preview");

        for (int64_t cleanPeriod : {333667, 166667, 83333}) {
            LiveCapturePacer clean, variable;
            bool cleanReady = true, variableReady = true;
            for (int i = 0; i < 360; ++i) {
                const int64_t pts = i * cleanPeriod;
                const int64_t arrival = base + pts + (i % 2 ? 300 : -300);
                cleanReady &= !clean.deadline(pts, arrival, cleanPeriod);
                variableReady &= !variable.deadline(pts + (i % 2 ? cleanPeriod / 4 : 0), arrival, cleanPeriod);
            }
            check(cleanReady, "steady capture stays ready-driven after warmup");
            check(variableReady, "variable source PTS remains ready-driven");
        }
    }
    {
        CaptureHalfRate preview, fg;
        preview.setSkipRepeats(false);
        constexpr int64_t period = 166667;
        unsigned previewCount = 0, fgCount = 0;
        for (uint64_t i = 0; i < 240; ++i) {
            const uint64_t picture = i / 4;
            previewCount += preview.accept(i * period, period, i == 0, &picture, i + 1);
            fgCount += fg.accept(i * period, period, i == 0, &picture, i + 1);
        }
        check(previewCount == 120 && preview.repeatsSkipped() == 0 && preview.repeatsHeld() == 60,
              "original 60-to-30 keeps its grid while the game varies below 30");
        check(fgCount == 60 && fg.repeatsSkipped() > 0 && fg.repeatsHeld() == 0,
              "compatible 60-to-30 skips still pairs across game hitches");
    }
    {
        // 60 fps window capture without FG (2026-10-29): the first frame was read
        // 52 ms after its compositor time, later frames 1 ms after theirs. Same
        // sequence as the engine: anchor only when this epoch and mode have none.
        using veyra::engine::livePacesSourcePts;
        check(!livePacesSourcePts(false,false,true)&&!livePacesSourcePts(false,true,false),"screen and physical capture without FG use a ready-driven default anchor");
        check(livePacesSourcePts(false,false,false)&&livePacesSourcePts(true,false,true)&&livePacesSourcePts(true,true,false),"file replay, streams and FG pairs keep their PTS clock");
        auto worstHold=[](bool screen){
            veyra::engine::PresentationScheduler timeline;const bool paced=livePacesSourcePts(false,false,screen);
            int64_t read=0,worst=std::numeric_limits<int64_t>::min();
            for(int i=0;i<600;++i){
                const int64_t pts=i*166667;read=std::max(read,pts)+(i?10000:520000);const int64_t ready=read+5000;
                if(!timeline.anchored(1,paced))timeline.reset(1,pts,read,0,paced);
                if(i>=60)worst=std::max(worst,std::max(timeline.deadline(pts),timeline.cadenceDeadline(pts,ready))-ready);
            }
            return worst;
        };
        check(worstHold(true)<=0,"late first screen read is not held on every later frame");
        check(worstHold(false)>=500000,"file replay keeps the PTS clock of its first anchor");
        // FG on/off rebuilds the graph and its epochs restart at 1: the last FG pair
        // anchor (B read 52 ms late, one interval of phase) must not pace capture
        // after FG. The next frame is read 1 ms after its compositor time.
        veyra::engine::PresentationScheduler timeline;timeline.resetPair(1,1000000,1520000,166667);
        const bool paced=livePacesSourcePts(false,false,true);
        if(!timeline.anchored(1,paced))timeline.reset(1,5000000,5010000,0,paced);
        check(timeline.deadline(5000000)<=5015000&&timeline.cadenceDeadline(5000000,5015000)<=5015000,"FG pair anchor in a repeated epoch does not hold capture after FG is off");
        check(timeline.anchored(1,false)&&!timeline.anchored(1),"anchor records its pacing mode");
    }
    {
        // PictureCompare.h: a sample repeats the last new picture only when every
        // component of the whole picture is within the capture-noise band.
        using veyra::pipeline::PictureReference;using veyra::pipeline::PicturePlane;using veyra::pipeline::PictureComponents;
        std::vector<uint8_t> base(256*64);for(size_t i=0;i<base.size();++i)base[i]=uint8_t(40+(i*7919)%160);
        auto bytes=[](PictureReference& r,const std::vector<uint8_t>& picture,unsigned rows=64){PicturePlane plane{picture.data(),256,256,rows};return r.observe(&plane,1,PictureComponents::Bytes);};
        PictureReference ref;const auto first=bytes(ref,base);
        // T911 1440p NV12 repeats: ~18% of pixels +-1, a few hundred +-2, rarely one at 3.
        auto noisy=base;for(size_t i=0;i<noisy.size();i+=5)noisy[i]=uint8_t(noisy[i]+(i%3==0?2:i%3==1?-2:1));noisy[777]=uint8_t(noisy[777]+3);
        const auto repeat=bytes(ref,noisy);
        check(repeat.repeat&&repeat.id==first.id&&repeat.max8==3&&repeat.over==0,"picture within the noise band everywhere keeps its number");
        auto moved=base;moved[4321]=uint8_t(moved[4321]+4);
        const auto changed=bytes(ref,moved);
        check(!changed.repeat&&changed.id!=first.id&&changed.over==1,"one component beyond the band is a new picture");
        // +1 level per sample, judged against the last NEW picture: every 4th sample is new.
        PictureReference drift;auto fade=base;int fresh=0;
        for(int k=0;k<12;++k){for(auto& v:fade)v=uint8_t(v+1);fresh+=!bytes(drift,fade).repeat;}
        check(fresh==3,"a slow fade accumulates past the band instead of slipping through it");
        std::vector<uint16_t> deep(128*32);for(size_t i=0;i<deep.size();++i)deep[i]=uint16_t((64+(i*31)%800)<<6);
        PictureReference words;const unsigned band=PictureReference::bandFor(10,6);
        auto observeWords=[&](const std::vector<uint16_t>& picture){PicturePlane plane{reinterpret_cast<const uint8_t*>(picture.data()),256,256,32};return words.observe(&plane,1,PictureComponents::Words,band);};
        const auto w0=observeWords(deep);auto wNoise=deep;for(size_t i=0;i<wNoise.size();i+=3)wNoise[i]=uint16_t(wNoise[i]+(12<<6));
        const auto w1=observeWords(wNoise);auto wMove=deep;wMove[100]=uint16_t(wMove[100]+(13<<6));const auto w2=observeWords(wMove);
        check(band==768&&w1.repeat&&w1.id==w0.id&&!w2.repeat&&w2.over==1,"P010: 12 levels of a 10-bit value are within the band, 13 are not");
        PictureReference exact;PicturePlane e0{base.data(),256,256,64},e1{noisy.data(),256,256,64};exact.observe(&e0,1,PictureComponents::Exact);
        check(!exact.observe(&e1,1,PictureComponents::Exact).repeat,"packed 10-bit / 5-6-bit layouts compare exactly");
        check(!bytes(ref,base,32).repeat,"a different layout is a new picture");
        PictureReference one{1},two{2};check(bytes(one,base).id!=bytes(two,base).id,"picture numbers of different references never collide");
        check(PictureReference::toleranceFor(3840ull*2160*3/2)==63&&PictureReference::toleranceFor(1920ull*1080*3/2)==15&&PictureReference::toleranceFor(base.size())==0,
            "outlier tolerance: 63 components in 4K NV12, 15 in 1080p, none in a small picture");
        // 4K NV12 (T911, 2026-11-02): a repeat now and then has one component 4 levels off.
        std::vector<uint8_t> luma(3840*2160),chroma(3840*1080);
        for(size_t i=0;i<luma.size();++i)luma[i]=uint8_t(40+(i*7919+i/3840*31)%160);
        for(size_t i=0;i<chroma.size();++i)chroma[i]=uint8_t(90+(i*104729)%60);
        auto nv12=[](PictureReference& r,const std::vector<uint8_t>& y,const std::vector<uint8_t>& uv){
            PicturePlane planes[2]{{y.data(),3840,3840,2160},{uv.data(),3840,3840,1080}};return r.observe(planes,2,PictureComponents::Bytes);};
        auto outliers=[&](unsigned count,int levels){auto y=luma;for(unsigned k=0;k<count;++k){auto& v=y[(size_t(k)*1048573+12345)%y.size()];v=uint8_t(v+levels);}return y;};
        PictureReference card;const auto shown=nv12(card,luma,chroma);
        const auto one4=nv12(card,outliers(1,4),chroma);
        check(one4.repeat&&one4.id==shown.id&&one4.over==1&&one4.max8==4,"4K: a repeat with one component 4 levels off keeps its number");
        const auto many=nv12(card,outliers(63,9),chroma);
        check(many.repeat&&many.id==shown.id&&many.over==63,"4K: 63 isolated components beyond the band are still the same picture");
        const auto past=nv12(card,outliers(64,9),chroma);
        check(!past.repeat&&past.id!=shown.id&&past.over==64,"4K: the 64th makes a new picture");
        {// The smallest real change seen in the field (a still screen, 156 components) stays a new picture.
         PictureReference still;nv12(still,luma,chroma);auto y=luma;for(unsigned row=0;row<12;++row)for(unsigned x=0;x<13;++x)y[(1000+row)*3840+2000+x]+=12;
         const auto r=nv12(still,y,chroma);check(!r.repeat&&r.over==156,"4K: a 13x12 change of a still screen is a new picture");}
        {// A small element changing on every sample, back and forth (14 components): one picture.
         PictureReference blink;const auto a=nv12(blink,luma,chroma);bool same=true;
         for(int k=1;k<8;++k){auto y=luma;if(k%2)for(unsigned x=0;x<14;++x)y[500*3840+300+x]+=60;same&=nv12(blink,y,chroma).id==a.id;}
         check(same,"4K: a 14-component element blinking every sample is not a new picture");}
        {// Below the tolerance a change accumulates against the last NEW picture until it counts.
         PictureReference grow;const auto a=nv12(grow,luma,chroma);auto y=luma;int samples=0;bool fresh=false;
         while(!fresh&&samples<20){for(unsigned x=0;x<10;++x)y[800*3840+size_t(samples)*10+x]+=20;fresh=!nv12(grow,y,chroma).repeat;++samples;}
         check(fresh&&samples==7,"4K: a growing 10-component change becomes a new picture once 70 components differ");}
        {// P010 at 4K: the tolerance counts words, not bytes.
         std::vector<uint16_t> y16(3840*2160),uv16(3840*1080);for(size_t i=0;i<y16.size();++i)y16[i]=uint16_t((64+(i*31)%800)<<6);for(size_t i=0;i<uv16.size();++i)uv16[i]=uint16_t(512<<6);
         auto p010=[](PictureReference& r,const std::vector<uint16_t>& y,const std::vector<uint16_t>& uv){
             PicturePlane planes[2]{{reinterpret_cast<const uint8_t*>(y.data()),7680,7680,2160},{reinterpret_cast<const uint8_t*>(uv.data()),7680,7680,1080}};
             return r.observe(planes,2,PictureComponents::Words,PictureReference::bandFor(10,6));};
         PictureReference deep4k;const auto a=p010(deep4k,y16,uv16);auto y=y16;for(unsigned k=0;k<63;++k)y[size_t(k)*99991]=uint16_t(y[size_t(k)*99991]+(20<<6));
         const auto b=p010(deep4k,y,uv16);y[5]=uint16_t(y[5]+(20<<6));const auto c=p010(deep4k,y,uv16);
         check(b.repeat&&b.id==a.id&&b.over==63&&!c.repeat&&c.over==64,"4K P010: 63 words beyond the band repeat, 64 are new");}
    }
    {
        // ContentDedup on picture numbers: synthetic pictures sampled at a capture rate.
        // "60->30" is CaptureHalfRate (tested above), not this.
        using veyra::engine::ContentDedup;using veyra::pipeline::PictureReference;using veyra::pipeline::PicturePlane;using veyra::pipeline::PictureComponents;
        // A 64x36 picture per id; noise changes every component of every sample by up to +-noise.
        auto picture=[](uint64_t id,int noise,uint64_t sample){
            std::array<uint8_t,64*36> pixels{};
            for(unsigned i=0;i<pixels.size();++i){
                uint64_t h=(id+1)*0x9E3779B97F4A7C15ull+i*0xBF58476D1CE4E5B9ull;h^=h>>31;h*=0x94D049BB133111EBull;h^=h>>29;
                int v=16+int(h%224);
                if(noise){uint64_t n=(sample+7)*0xD6E8FEB86659FD93ull+i*0x2545F4914F6CDD1Dull;n^=n>>32;v+=int(n%unsigned(2*noise+1))-noise;}
                pixels[i]=uint8_t(std::clamp(v,0,255));
            }
            return pixels;
        };
        auto number=[](PictureReference& numbers,const std::array<uint8_t,64*36>& pixels){PicturePlane plane{pixels.data(),64,64,36};return numbers.observe(&plane,1,PictureComponents::Bytes).id;};
        struct Run{int kept=0,keptRepeats=0,droppedReal=0,regularSpans=0,spans=0;bool monotonic=true,neverLate=true;std::vector<int64_t> intervals;};
        // contentOf(sample) gives the picture shown by sample i (ground truth).
        auto run=[&](double captureFps,auto contentOf,int count,int noise,int64_t hint,int64_t expectedPeriod){
            ContentDedup dedup;PictureReference numbers;Run r;
            const int64_t dt=int64_t(std::llround(1e7/captureFps));int64_t lastContent=-1;int64_t lastPicture=-1;int64_t pendingPicture=-1;
            for(int i=0;i<count;++i){
                const int64_t pts=int64_t(i)*dt+1000;const int64_t id=contentOf(i);const uint64_t shown=number(numbers,picture(uint64_t(id),noise,uint64_t(i)));
                const auto d=dedup.observe(&shown,pts,dt,i==0,hint);
                if(d.keep){
                    ++r.kept;if(id==lastPicture)++r.keptRepeats;
                    if(pendingPicture>=0&&pendingPicture!=id)++r.droppedReal; // a newer picture superseded an unkept one
                    pendingPicture=-1;lastPicture=id;
                    r.monotonic&=d.contentPts>lastContent;r.neverLate&=d.contentPts<=pts;lastContent=d.contentPts;
                    if(i>60&&d.interval){++r.spans;r.intervals.push_back(d.interval);if(expectedPeriod&&std::llabs(d.interval-expectedPeriod)<=5000)++r.regularSpans;}
                }else if(id!=lastPicture)pendingPicture=id;
            }
            return r;
        };
        {
            // Content runs at a genuinely varying rate, with repeated transport
            // samples between changes. Failed fixed-period fitting must not
            // erase the measured content rate or suppress any new picture.
            constexpr std::array<int,11> runs{1,4,1,3,1,2,5,2,1,3,4};
            constexpr int64_t dt=166667;
            ContentDedup variable;uint64_t id=1;int left=runs[0],step=0,unknown=0,lost=0;
            int64_t last=-1;bool ordered=true;
            for(int i=0;i<1800;++i){
                const bool changed=i==0||left==0;
                if(left==0){++id;left=runs[++step%runs.size()];}
                const auto d=variable.observe(&id,i*dt,dt,i==0);
                lost+=changed&&!d.keep;
                if(d.keep){ordered&=d.contentPts>last&&d.contentPts<=i*dt;last=d.contentPts;}
                if(i>120&&variable.contentFps()==0)++unknown;
                --left;
            }
            check(lost==0&&ordered,"variable content retains each changed picture with monotonic bounded timestamps");
            check(unknown==0&&variable.contentFps()>20&&variable.contentFps()<30,
                  "variable content reports its observed rate even when no fixed cadence fits");
        }
        const int n=1200;
        for(double captureFps:{58.0,60000.0/1001.0,60.0,120000.0/1001.0,120.0}){
            for(double fps:{24.0,25.0,30000.0/1001.0,30.0,40.0,45.0,50.0,60.0}){
                const auto effective=std::min(fps,captureFps);
                const auto r=run(captureFps,[&](int i){return int64_t(std::floor(i*effective/captureFps+1e-9));},n,1,0,int64_t(std::llround(1e7/effective)));
                check(r.droppedReal==0&&r.keptRepeats==0&&r.monotonic&&r.neverLate,
                      "content-rate matrix keeps every unique picture once with bounded monotonic PTS");
                const auto expected=int64_t(std::floor((n-1)*effective/captureFps+1e-9))+1;
                check(r.kept==expected,"content-rate matrix matches independent 24/25/29.97/30/40/45/50/60 picture truth");
            }
        }
        {
            ContentDedup missed;constexpr int64_t dt=166667;
            for(uint64_t i=1;i<=600;i+=2){const auto id=(1ull<<56)+i;missed.observe(&id,int64_t(i)*dt,dt,i==1,0,i);}
            check(std::abs(missed.contentFps()-60)<.1,
                  "capture picture serials distinguish engine mailbox losses from lower source content rate");
        }
        {
            ContentDedup forty;double maxError=0;
            for(int i=0;i<1200;++i){const uint64_t id=uint64_t(i*2/3);forty.observe(&id,i*166667,166667,i==0);if(i>120)maxError=std::max(maxError,std::abs(forty.contentFps()-40));}
            check(maxError<.1,"stable 40-in-60 reporting is not quantized into 40/41 FPS flicker");
        }
        {const auto r=run(60.0,[](int i){return int64_t(i/2);},n,0,0,333333);
         check(r.kept==n/2&&r.keptRepeats==0&&r.droppedReal==0,"dedup 30-in-60: every real picture kept once, every repeat dropped");
         check(r.monotonic&&r.neverLate&&r.regularSpans==r.spans,"dedup 30-in-60: content spans exactly 33.3 ms, never later than the sample");}
        {const auto r=run(58.0,[](int i){return int64_t(std::floor(i*30.0/58.0+1e-9));},n,0,0,333333);
         check(r.keptRepeats==0&&r.droppedReal==0&&std::abs(r.kept-int(std::floor((n-1)*30.0/58.0))-1)<=1,"dedup 30-in-58: all real pictures kept, no repeats");
         check(r.monotonic&&r.neverLate&&r.regularSpans*100>=r.spans*95,"dedup 30-in-58: uneven 34.5/17.2 ms samples become even 33.3 ms content spans");}
        {const auto r=run(60.0,[](int i){return int64_t(std::floor(i*40.0/60.0+1e-9));},n,0,0,250000);
         check(r.keptRepeats==0&&r.droppedReal==0&&std::abs(r.kept-n*2/3)<=1,"dedup 40-in-60: all real pictures kept, no repeats");
         check(r.monotonic&&r.neverLate&&r.regularSpans*100>=r.spans*95,"dedup 40-in-60: alternating 33/17 ms samples become even 25 ms content spans");}
        {
            // 40 unique pictures sampled at 60 Hz, with a two-step 3X GPU batch.
            // The presentation deadline of each batch must follow content PTS,
            // while readiness still depends on when the sampled picture arrives.
            struct TimingRun { double lowFps; int missed; };
            const auto present=[&](bool smooth, int contentRate){
                using namespace veyra::engine;
                ContentDedup cadence;
                LiveArrivalSmoother arrival;
                LivePairLatency phase;
                PresentationScheduler scheduler;
                FramePaceWindow window;
                constexpr int64_t transport=166667, hostStart=1000000;
                constexpr std::array<int64_t,3> gpuReady{60000,100000,25000};
                int64_t prevPts=0, prevPresent=0;
                int missed=0;
                for(int i=0;i<n;++i){
                    const int64_t sample=i*transport;
                    const uint64_t id=uint64_t(i*contentRate/60);
                    const auto frame=cadence.observe(&id,sample,transport,i==0);
                    if(!frame.keep)continue;
                    const auto callback=hostStart+sample;
                    const auto anchor=smooth?arrival.contentAnchor(frame.contentPts,sample,callback,transport):callback;
                    if(!frame.interval){prevPts=frame.contentPts;continue;}
                    const auto delay=phase.select(callback,frame.interval,frame.interval,3,smooth?transport/2:0);
                    scheduler.resetPair(1,frame.contentPts,anchor,delay);
                    int64_t requiredDelay=0;
                    for(unsigned j=0;j<gpuReady.size();++j){
                        const auto pts=j==2?frame.contentPts:
                            veyra::pipeline::FrameBatch::interpolate(prevPts,frame.contentPts,j+1,3);
                        const auto deadline=scheduler.deadline(pts);
                        const auto ready=callback+gpuReady[j];
                        requiredDelay=std::max(requiredDelay,ready-anchor+frame.contentPts-pts);
                        if(i>120){
                            missed+=ready>deadline;
                            prevPresent=std::max({prevPresent+1,deadline,ready});
                            window.complete(prevPresent);
                        }
                    }
                    phase.observe(callback,requiredDelay);
                    prevPts=frame.contentPts;
                }
                return TimingRun{window.lowFps(prevPresent).value_or(0),missed};
            };
            const auto legacy=present(false,40), fixed=present(true,40);
            check(legacy.lowFps<70&&fixed.lowFps>105&&fixed.missed==0,
                "dedup 40-in-60 3X: content anchor removes cross-batch stutter and retains readiness");
            const auto steady=present(true,30);
            check(steady.lowFps>88&&steady.missed==0,"dedup 30-in-60 3X: steady cadence stays smooth");
        }
        {const auto r=run(60.0,[](int i){return int64_t(i);},n,0,0,166667);
         check(r.kept==n&&r.regularSpans==r.spans,"dedup true 60: nothing dropped, timing unchanged");}
        {// +-1 per sample: two samples of one picture differ by up to 2, like the T911 (card_diff.py).
         const auto r=run(60.0,[](int i){return int64_t(i/2);},n,1,0,333333);
         check(r.kept==n/2&&r.keptRepeats==0&&r.droppedReal==0,"dedup 30-in-60 with capture noise inside the band: repeats dropped, real pictures kept");}
        {const auto r=run(60.0,[](int i){return int64_t(i/2);},n,6,0,333333);
         check(r.kept==n&&r.droppedReal==0,"dedup 30-in-60 with noise beyond the band: every sample kept, nothing lost");}
        {// Hitch: one picture shown for four samples, then the 30 fps cadence resumes one slot later.
         // 2.1.9 rule (A1): a game frame held 4 or 5 samples is no still, so no refresh splits it
         // into a hold plus a one-sample pair (2.2.0-2.2.3 kept one on the third sample).
         const auto r=run(60.0,[](int i){return int64_t(i<301?i/2:(i<304?150:(i-1)/2));},n,0,0,333333);
         check(r.keptRepeats==0&&r.droppedReal==0&&r.monotonic&&r.neverLate,"dedup hitch: a 4-sample frame gets no static refresh, no lost picture or nonmonotonic timestamp");
         const auto five=run(60.0,[](int i){return int64_t(i<301?i/2:(i<305?150:(i-2)/2));},n,0,0,333333);
         check(five.keptRepeats==0&&five.droppedReal==0&&five.monotonic&&five.neverLate,"dedup hitch: a 5-sample frame gets no static refresh either");
         const auto seven=run(60.0,[](int i){return int64_t(i<301?i/2:(i<307?150:(i-4)/2));},n,0,0,333333);
         check(seven.keptRepeats==1&&seven.droppedReal==0&&seven.monotonic&&seven.neverLate,"dedup hitch: a 7-sample frame is refreshed once, on the content beat");}
        {// Legacy rule switch (VEYRA_TEST_DEDUP_HOLD_PER_SAMPLE): the 2.2.0-2.2.3 refresh on the third sample.
         ContentDedup legacy;legacy.setLegacyHold(true);int held=0;
         for(int i=0;i<600;++i){const uint64_t shown=i<240?uint64_t(i/2):1000u;held+=legacy.observe(&shown,i*166667+1000,166667,i==0).holdInterval>0;}
         check(held==357,"legacy dedup rule refreshes a still on every sample after the third");}
        {
            ContentDedup cadence;
            constexpr int64_t slot=166667;
            int firstHold=0, held=0, missed=0;
            bool grid=true;
            uint64_t previous=0;
            for(int i=0;i<960;++i){
                const uint64_t picture=i<240?uint64_t(i/2+1):i<720?1000u:uint64_t(i/2+1000);
                const auto d=cadence.observe(&picture,i*slot,slot,i==0,0,i+1,true);
                if(picture!=previous&&!d.keep)++missed;
                previous=picture;
                if(d.holdInterval){
                    if(!firstHold)firstHold=i;
                    grid&=d.holdInterval==2*slot&&i%2==0;
                    ++held;
                }
            }
            // First refresh three content periods after the last new picture (2.5 periods,
            // rounded up to the beat), then one per period, all on the 30 Hz grid.
            check(firstHold==246&&held==237&&grid&&!missed,
                  "60 Hz Automatic keeps a learned 30 Hz still on its grid and retains every new picture");

            for(int sourceRate:{24,25,40,60}){
                ContentDedup differentCadence;
                uint64_t last=0;
                int changes=0, kept=0;
                for(int i=0;i<600;++i){
                    const uint64_t picture=uint64_t(i*sourceRate/60+1);
                    const auto d=differentCadence.observe(&picture,i*slot,slot,i==0,0,i+1,true);
                    changes+=picture!=last;
                    kept+=d.keep;
                    last=picture;
                }
                check(kept==changes,"Automatic cadence repair preserves every real 24/25/40/60 Hz picture");
            }
        }
        {
            // A one-refresh shift followed by a 60.01/59.94 Hz beat is
            // different from a game that actually stops producing frames.
            // The former must not snap the content clock a second time.
            const auto longestAfterShift=[](bool repaired,bool still){
                ContentDedup cadence;
                const double slot=1e7/60.01, refresh=1e7/59.94;
                int64_t longest=0;
                for(int i=0;i<7200;++i){
                    const auto time=i*slot+5000;
                    const double end=still?42.7:40.7;
                    const auto displayed=still&&time>40e7&&time<end*1e7?40e7:time;
                    const auto display=int64_t(displayed/refresh)+(time>end*1e7?(still?-1:1):0);
                    const uint64_t picture=uint64_t(display/2+1);
                    const auto d=cadence.observe(&picture,int64_t(time),int64_t(slot),i==0,0,0,repaired);
                    if(d.keep&&time>(end+0.25)*1e7)longest=std::max(longest,d.interval);
                }
                return longest;
            };
            const auto before=longestAfterShift(false,false), after=longestAfterShift(true,false);
            std::printf("CAPTURE_CLOCK_SHIFT beforeMs=%.3f afterMs=%.3f\n",before/1e4,after/1e4);
            check(before>500000&&after<370000,"content clock recovers from a one-refresh shift before the next beat");
            check(longestAfterShift(true,true)<410000,"motion after a still does not fit the clock to a synthetic hold");
        }
        {// Mailbox overwrite: the first sample of a picture is never read; its second still counts as new.
         ContentDedup dedup;int kept=0;
         for(int i=0;i<120;++i){if(i%4==2)continue;const uint64_t shown=uint64_t(i/2);kept+=dedup.observe(&shown,i*166667+1000,166667,i==0).keep;}
         check(kept==60,"dedup keeps a picture whose first sample the engine never read");}
        {// Still picture after 30 fps content refreshes on the content beat (A1, 2.1.9 rule):
         // 30 frame generation pairs a second, not 60.
         ContentDedup dedup;int kept=0;
         for(int i=0;i<600;++i){const uint64_t shown=i<240?uint64_t(i/2):1000u;const bool keep=dedup.observe(&shown,i*166667+1000,166667,i==0).keep;if(i>=300)kept+=keep;}
         check(kept==150&&dedup.stats().held==177,"dedup still picture after 30 fps content refreshes every second sample without gaps");}
        {
            ContentDedup recovering;constexpr int64_t dt=166667;const uint64_t picture=7;
            int64_t firstHeldSpan=0,firstHeldCadence=0;
            for(int i=0;i<30;++i){
                const auto d=recovering.observe(&picture,i*dt,dt,i==0);
                if(d.keep&&d.holdInterval&&!firstHeldSpan){firstHeldSpan=d.interval;firstHeldCadence=d.holdInterval;}
            }
            check(firstHeldSpan>firstHeldCadence&&firstHeldCadence==2*dt,
                  "static refresh distinguishes its preceding hole from the refresh cadence");
            const auto phase=veyra::engine::capturePairInterval100ns({firstHeldCadence,10000000},60,0,double(firstHeldSpan)/10000,true);
            check(phase==2*dt,"post-boundary static hold cannot stretch subsequent pair scheduling to the hitch duration");
        }
        {// Still picture after 40 fps content: the 25 ms beat rounds to two samples (30 Hz refresh).
         ContentDedup dedup;int kept=0;
         for(int i=0;i<600;++i){const uint64_t shown=i<240?uint64_t(std::floor(i*40.0/60.0+1e-9)):1000u;const bool keep=dedup.observe(&shown,i*166667+1000,166667,i==0).keep;if(i>=300)kept+=keep;}
         check(kept==150,"dedup still picture after 40 fps content refreshes every second sample");}
        {// Still picture from the start, no learned rate: refresh every second sample (2.1.9).
         ContentDedup dedup;const uint64_t shown=3;int kept=0;
         for(int i=0;i<240;++i)kept+=dedup.observe(&shown,i*166667+1000,166667,i==0).keep;
         check(kept==118,"dedup with no learned rate refreshes a still every second sample after six");}
        {
            ContentDedup dedup;
            constexpr int64_t transport=83333;
            const uint64_t picture=1;
            int firstHold=0;
            bool beat=true;
            for(int i=0;i<120;++i){
                const auto decision=dedup.observe(&picture,i*transport,transport,i==0);
                if(firstHold)beat&=decision.keep==((i-firstHold)%2==0)&&(!decision.keep||decision.holdInterval==2*transport);
                else if(decision.holdInterval)firstHold=i;
            }
            check(firstHold==6&&beat,
                  "dedup 120 Hz still picture refreshes at 60 Hz after one 24 Hz period");
        }
        {// A2: an off-beat small change (HUD clock) between 30 fps game frames is not its own pair.
         ContentDedup dedup;int kept=0,overlays=0;bool onBeat=true;
         for(int i=0;i<600;++i){
             // Game frame every second sample; a clock changes the odd samples from i=240.
             const uint64_t shown=i>=240&&i%2?uint64_t(100000+i):uint64_t(i/2);
             const bool tiny=i>=240&&i%2;
             const auto d=dedup.observe(&shown,i*166667+1000,166667,i==0,0,0,true,tiny);
             if(i>=240){kept+=d.keep;overlays+=!d.keep&&std::string_view(d.reason)=="overlay";onBeat&=!d.keep||i%2==0;}
         }
         check(kept==180&&overlays==180&&onBeat,"off-beat small changes on a 30 fps beat are folded into the next game frame");
         // The clock runs from the first sample: the beat comes from the large changes alone.
         ContentDedup fromStart;int keptStart=0;
         for(int i=0;i<600;++i){const uint64_t shown=i%2?uint64_t(100000+i):uint64_t(i/2);keptStart+=fromStart.observe(&shown,i*166667+1000,166667,i==0,0,0,true,i%2==1).keep;}
         check(keptStart>=295&&keptStart<=305,"an overlay clock running from the start is folded once the large-change beat is known");
         // Review P1: picture numbers count every new picture; folded ones must not inflate the content rate.
         ContentDedup counted;uint64_t number=1ull<<56;
         for(int i=0;i<600;++i){
             const bool overlayed=i>=240&&i%2;
             if(i%2==0||overlayed)++number;
             counted.observe(&number,i*166667+1000,166667,i==0,0,uint64_t(i+1),true,overlayed);
         }
         check(std::abs(counted.contentFps()-30.0)<1.0,"folded overlay pictures do not count as content (30 fps, not 60)");
         ContentDedup sixty;int keptSixty=0;
         for(int i=0;i<240;++i){const uint64_t shown=uint64_t(i);keptSixty+=sixty.observe(&shown,i*166667+1000,166667,i==0,0,0,true,i>=120).keep;}
         check(keptSixty==240,"small changes of 60 fps content are all kept");
         ContentDedup forty;int keptForty=0,changes=0;uint64_t last=~0ull;
         for(int i=0;i<600;++i){const uint64_t shown=uint64_t(std::floor(i*40.0/60.0+1e-9));changes+=shown!=last;keptForty+=forty.observe(&shown,i*166667+1000,166667,i==0,0,0,true,i>=240&&shown!=last).keep;last=shown;}
         check(keptForty==changes,"small changes of 40 fps content are all kept");}
        {
            ContentDedup menu;
            constexpr int64_t dt=333333;
            bool all=true;
            for(uint64_t i=0;i<360;++i){
                const auto picture=i/11;
                const auto frame=menu.observe(&picture,i*dt,dt,i==0);
                all&=frame.keep&&(!i||frame.interval==dt);
            }
            check(all,"near-static 30 Hz map with 2.7 new pictures per second keeps every transport slot");
        }
        {
            ContentDedup locked;
            constexpr int64_t dt=166667;
            uint64_t picture=0;
            for(uint64_t i=0;i<180;++i){
                // Noise makes some real repeats look like changes, always on
                // the repeat side of the 30-in-60 sampling pattern.
                if(i%2==0||i%6==1)++picture;
                locked.observe(&picture,i*dt,dt,i==0,0,i+1);
            }
            check(locked.suggestHalfRate(),"sporadic false new pictures retain the half-rate cadence hint");
            for(uint64_t i=180;i<300;++i)locked.observe(&picture,i*dt,dt,false,0,i+1);
            check(!locked.suggestHalfRate(),"still pictures on both parities do not trigger a lock-30 hint");
        }
        {// No CPU picture: everything is kept.
         ContentDedup dedup;int kept=0;for(int i=0;i<60;++i)kept+=dedup.observe(nullptr,i*166667+1000,166667,i==0).keep;
         check(kept==60,"dedup without a picture keeps every sample");}
        {// Wave 9A: nominalPeriod and smoothHalfCadence survive brief 30->24 fps dips without cliff collapse.
            ContentDedup dip;
            constexpr int64_t dt=166667;
            uint64_t pic=0;
            // Steady 30 fps for 2 seconds (120 transport slots).
            for(int i=0;i<120;++i){
                if(i%2==0)++pic;
                dip.observe(&pic,i*dt,dt,i==0,0,uint64_t(i+1),true);
            }
            const auto steadyNom=dip.nominalPeriod(dt);
            check(std::abs(steadyNom-dt*2)<20000,"nominalPeriod locks near 33.3 ms on steady 30-in-60");
            check(dip.smoothHalfCadence(dt),"smoothHalfCadence active at 30 fps");
            // Brief 2-pair dip to 20 fps (3-slot holds = 50 ms each): nominalPeriod must not jump to 50 ms
            // and smoothHalfCadence must stay latched through the dip.
            int slot=120;
            for(int d=0;d<2;++d){
                ++pic;
                for(int r=0;r<3;++r,++slot)dip.observe(&pic,slot*dt,dt,false,0,uint64_t(slot+1),true);
            }
            check(dip.nominalPeriod(dt)<420000,"brief 50 ms dips do not pull nominalPeriod up to 50 ms");
            check(dip.smoothHalfCadence(dt),"smoothHalfCadence stays latched across brief dips below 28 fps");
        }
    }
    {// 1% low of the presents (FramePaceWindow), as RTSS/PresentMon compute it.
        using veyra::engine::FramePaceWindow;
        FramePaceWindow pace;int64_t t=1000000;
        for(int i=0;i<60;++i){pace.complete(t);t+=166667;}
        check(!pace.lowFps(t),"1% low stays unknown until 100 present intervals");
        for(int i=0;i<600;++i){pace.complete(t);t+=166667;}
        const auto steady=pace.lowFps(t);
        check(steady&&std::abs(*steady-60.0)<0.1,"steady 60 Hz presents give a 60 fps 1% low");
        // 1 in 50 presents takes 50 ms: 2% of intervals, so the 99th percentile is one of them.
        FramePaceWindow hitch;t=1000000;
        for(int i=0;i<600;++i){hitch.complete(t);t+=(i%50==49)?500000:166667;}
        const auto low=hitch.lowFps(t);
        check(low&&std::abs(*low-20.0)<0.1,"hitches every 50 frames drag the 1% low to 20 fps");
        // A pause is not a slow frame: the gap is dropped and the run restarts.
        FramePaceWindow paused;t=1000000;
        for(int i=0;i<300;++i){paused.complete(t);t+=166667;}
        t+=30000000;
        for(int i=0;i<300;++i){paused.complete(t);t+=166667;}
        const auto resumed=paused.lowFps(t);
        check(resumed&&std::abs(*resumed-60.0)<0.1,"a three-second pause does not count as a slow frame");
        // Only the last ten seconds count.
        FramePaceWindow old;t=1000000;
        for(int i=0;i<300;++i){old.complete(t);t+=333333;}
        for(int i=0;i<700;++i){old.complete(t);t+=166667;}
        const auto recent=old.lowFps(t);
        check(recent&&std::abs(*recent-60.0)<0.1,"intervals older than ten seconds leave the 1% low");
        // Presents begun exactly on a 120 fps grid whose calls take 0.15-0.55 ms:
        // spaced by return, the call's own jitter sets the 1% low; by start, it does not.
        veyra::engine::FrameCompletionRates byStart(0),byReturn(0);t=1000000;
        veyra::diagnostics::FrameFlowMetrics startMetrics,returnMetrics;
        for(int i=0;i<1200;++i){const int64_t call=1500+(i*7919)%4000;byStart.presented(i%2==0,t+call,t);byReturn.presented(i%2==0,t+call);t+=83333;}
        byStart.snapshot(startMetrics,t);byReturn.snapshot(returnMetrics,t);
        check(startMetrics.presentLow1Fps&&*startMetrics.presentLow1Fps>119.9&&returnMetrics.presentLow1Fps&&*returnMetrics.presentLow1Fps<116,
              "1% low spaces presents by the call start, as RTSS and PresentMon, not by the call's return");
        check(std::abs(startMetrics.presentSubmitFps-returnMetrics.presentSubmitFps)<0.2,"the submit rate counts the same presents either way");
        const auto fullLow=startMetrics.presentLow1Fps;
        const auto fps=startMetrics.presentSubmitFps;
        byStart.snapshot(startMetrics,t,false);
        check(!startMetrics.presentLow1Fps&&startMetrics.presentSubmitFps==fps,"cheap stats skip the percentile and keep submit FPS");
        byStart.snapshot(startMetrics,t);
        check(startMetrics.presentLow1Fps==fullLow,"cheap stats preserve the history used by a full snapshot");
    }
    {
        veyra::engine::FrameFlowWindow fgPresentFlow(1,{4,5,6},0);
        fgPresentFlow.ready(1,true,2,0,1000000);
        check(!fgPresentFlow.snapshot(1000000).fgPresented,
            "ready generated frames do not report a presented multiplier");
        fgPresentFlow.presented(false,10,1100000,0,veyra::diagnostics::FgPresentedGroup{1100000,2,0,3});
        const auto notPresented=fgPresentFlow.snapshot(1100000).fgPresented;
        check(notPresented&&notPresented->submitted==0&&!notPresented->completeMultiplier(),
            "real present with all generated frames discarded reports zero");
        fgPresentFlow.presented(true,11,1200000);
        fgPresentFlow.presented(false,12,1300000,0,veyra::diagnostics::FgPresentedGroup{1300000,2,1,3});
        const auto partlyPresented=fgPresentFlow.snapshot(1300000).fgPresented;
        check(partlyPresented&&partlyPresented->submitted==1&&!partlyPresented->completeMultiplier(),
            "partial present does not claim the scheduled multiplier");
        fgPresentFlow.presented(true,13,1400000);
        fgPresentFlow.presented(false,14,1500000,0,veyra::diagnostics::FgPresentedGroup{1500000,1,1,1});
        const auto completelyPresented=fgPresentFlow.snapshot(1500000).fgPresented;
        check(completelyPresented&&completelyPresented->completeMultiplier()==2&&completelyPresented->vfgQuality==1,
            "complete reduced VFG group reports the submitted tier and 2X");
        check(!fgPresentFlow.snapshot(11500000).fgPresented,
            "a stale group does not continue to advertise a submitted multiplier");
    }
    {// PictureCompare.h: a new picture stops the comparison early; its reference copy can wait.
        using veyra::pipeline::PictureReference;using veyra::pipeline::PicturePlane;using veyra::pipeline::PictureComponents;
        std::vector<uint8_t> a(3840*64),b(3840*64);
        for(size_t i=0;i<a.size();++i){a[i]=uint8_t(40+(i*7919)%160);b[i]=uint8_t(a[i]+20);}
        PicturePlane pa{a.data(),3840,3840,64},pb{b.data(),3840,3840,64};
        PictureReference ref;const auto first=ref.observe(&pa,1,PictureComponents::Bytes,PictureReference::kBand8,true);
        check(first.commit&&!first.repeat,"a deferred new picture asks for its reference copy");
        ref.commit(&pa,1);
        const auto again=ref.observe(&pa,1,PictureComponents::Bytes,PictureReference::kBand8,true);
        check(again.repeat&&again.id==first.id&&!again.commit,"after commit the same picture repeats");
        const auto moved=ref.observe(&pb,1,PictureComponents::Bytes,PictureReference::kBand8,true);
        check(!moved.repeat&&moved.commit&&moved.over>=PictureReference::kDecidedOver&&moved.over<=2*3840&&moved.id!=first.id,
              "a frame changed everywhere is decided after kDecidedOver components, not after the whole picture");
        const auto uncommitted=ref.observe(&pb,1,PictureComponents::Bytes,PictureReference::kBand8,true);
        check(!uncommitted.repeat&&uncommitted.id!=moved.id,"a skipped commit makes the next sample new, never a false repeat");
        ref.commit(&pb,1);
        check(ref.observe(&pb,1,PictureComponents::Bytes).repeat,"the committed picture is the reference again");
        auto sparse=b;for(int k=0;k<200;++k)sparse[size_t(k)*997%sparse.size()]=uint8_t(sparse[size_t(k)*997%sparse.size()]+9);
        PicturePlane ps{sparse.data(),3840,3840,64};
        const auto few=ref.observe(&ps,1,PictureComponents::Bytes);
        check(!few.repeat&&few.over==200,"a small real change below kDecidedOver keeps its exact count");
        // Timing only (no assertion): what a 4K NV12 capture callback spends before it
        // can publish the frame, for a repeat and for a moving new picture.
        std::vector<uint8_t> y0(3840*2160),uv0(3840*1080),y1(y0.size()),uv1(uv0.size());
        for(size_t i=0;i<y0.size();++i){y0[i]=uint8_t(40+(i*7919)%160);y1[i]=uint8_t(y0[i]+9);}
        for(size_t i=0;i<uv0.size();++i){uv0[i]=uint8_t(90+(i*104729)%60);uv1[i]=uint8_t(uv0[i]+5);}
        PicturePlane f0[2]{{y0.data(),3840,3840,2160},{uv0.data(),3840,3840,1080}},f1[2]{{y1.data(),3840,3840,2160},{uv1.data(),3840,3840,1080}};
        const auto ms=[](auto a,auto b){return std::chrono::duration<double,std::milli>(b-a).count();};
        double repeatMs=1e9,deferredMs=1e9,commitMs=1e9,immediateMs=1e9;
        for(int k=0;k<12;++k){
            PictureReference timed;timed.observe(f0,2,PictureComponents::Bytes);
            auto t0=std::chrono::steady_clock::now();timed.observe(f0,2,PictureComponents::Bytes);auto t1=std::chrono::steady_clock::now();
            repeatMs=std::min(repeatMs,ms(t0,t1));
            t0=std::chrono::steady_clock::now();timed.observe(f1,2,PictureComponents::Bytes,PictureReference::kBand8,true);t1=std::chrono::steady_clock::now();
            timed.commit(f1,2);const auto t2=std::chrono::steady_clock::now();
            deferredMs=std::min(deferredMs,ms(t0,t1));commitMs=std::min(commitMs,ms(t1,t2));
            t0=std::chrono::steady_clock::now();timed.observe(f0,2,PictureComponents::Bytes);t1=std::chrono::steady_clock::now();
            immediateMs=std::min(immediateMs,ms(t0,t1));
        }
        std::printf("PICTURE_TIMING 4K NV12 repeatMs=%.3f newBeforePublishMs=%.3f deferredCopyMs=%.3f newImmediateMs=%.3f (best of 12)\n",repeatMs,deferredMs,commitMs,immediateMs);
    }
    {// 2026-12-03/04 full-pipeline review regressions (Bucket A + B):
        // 1. DisplayLockedPacing: Behind vs Held, integer vs non-integer 144 Hz pulldown, startup anchor grace.
        using veyra::engine::DisplayLockedPacing;
        // Real 60 Hz capture repro: the game delivers a 37.2/28.0 ms pair.
        // The original is ready early enough for its vblank. A 1.12-step
        // media deadline jitter must not defer B and discard the next G.
        {
            DisplayLockedPacing lock;
            const double period=1e7/60.0;
            const DisplayLockedPacing::Grid grid{0,period,15000.0};
            const auto vblank=[&](unsigned i){return int64_t(std::llround(i*period));};
            for(unsigned i=1;i<=4;++i){
                const auto media=vblank(i)-33400;
                const auto d=lock.decide(grid,media,media-30000,i%2!=0,
                    DisplayLockedPacing::kPreparedFlip100ns,0,0,1.0);
                lock.presented(d,media,d.release+5000,grid);
            }
            const auto mediaReal=vblank(5)-14100;
            const auto real=lock.decide(grid,mediaReal,mediaReal-140000,false,
                DisplayLockedPacing::kPreparedFlip100ns,0,0,1.0);
            check(real.target==vblank(5)&&!real.drop&&real.release<=vblank(5)-50000,
                  "DisplayLockedPacing: steady 60 Hz uses the reachable original slot across timestamp jitter");
            lock.presented(real,mediaReal,real.release+6000,grid);
            const auto mediaGenerated=mediaReal+140000;
            const auto generated=lock.decide(grid,mediaGenerated,real.release+6000,true,
                DisplayLockedPacing::kPreparedFlip100ns,0,mediaGenerated+140000,1.0);
            check(generated.target==vblank(6)&&!generated.drop,
                  "DisplayLockedPacing: the generated frame keeps its slot after the jittered original");
        }
        // A heavy 120 Hz graph can use more time inside the assigned slot
        // while still leaving the previous slot's vblank guard intact.
        {
            DisplayLockedPacing lock;
            const double period=1e7/120.0;
            const DisplayLockedPacing::Grid grid{0,period,10000.0};
            const int64_t previous=int64_t(std::llround(9*period));
            const int64_t target=int64_t(std::llround(10*period));
            const int64_t deadline=target-15000;
            const auto regular=lock.decide(grid,deadline,previous,false,
                DisplayLockedPacing::kUnpreparedFlip100ns,0,0,1.0);
            const auto heavy=lock.decide(grid,deadline,previous,false,
                DisplayLockedPacing::kUnpreparedFlip100ns,0,0,1.0,
                DisplayLockedPacing::kGraphOverlapReserve100ns);
            check(heavy.target==regular.target&&heavy.latest==regular.latest&&
                  heavy.release==regular.release-DisplayLockedPacing::kGraphOverlapReserve100ns&&
                  heavy.release>=previous+DisplayLockedPacing::kGuard100ns&&!heavy.drop,
                  "DisplayLockedPacing: heavy graph reserve advances the flip within the same guarded slot");
        }
        // A 60 fps original at 120 Hz was submitted after the next VFG batch
        // started. The guarded reserve reaches the same refresh earlier.
        {
            DisplayLockedPacing lock;
            const double period=1e7/120.0;
            const DisplayLockedPacing::Grid grid{0,period,5860.0};
            const auto previous=int64_t(std::llround(9*period));
            const auto target=int64_t(std::llround(10*period));
            const auto deadline=target-34000;
            const auto nextVfgBegin=target-57550;
            const auto regular=lock.decide(grid,deadline,previous,false,
                DisplayLockedPacing::kPreparedFlip100ns,0,0,2.0);
            const auto reserved=lock.decide(grid,deadline,previous,false,
                DisplayLockedPacing::kPreparedFlip100ns,0,0,2.0,
                DisplayLockedPacing::kGraphOverlapReserve100ns);
            check(regular.release>nextVfgBegin&&reserved.release<nextVfgBegin&&
                  regular.target==target&&reserved.target==target&&!reserved.drop&&
                  reserved.release>=previous+DisplayLockedPacing::kGuard100ns,
                  "DisplayLockedPacing: native VFG reserve preserves the 60 fps original's physical 120 Hz target");
        }
        // The release keeps a common phase when the same cadence alternates
        // between an early original and a generated frame prepared near its deadline.
        for(const double refreshHz : {60.0,120.0}){
            const double period=1e7/refreshHz;
            const unsigned stride=refreshHz==120.0?2u:1u;
            const DisplayLockedPacing::Grid grid{0,period,10000.0};
            DisplayLockedPacing lock;
            int64_t lastLead=0;
            for(unsigned i=0;i<12;++i){
                const auto target=int64_t(std::llround((4+i*stride)*period));
                const auto deadline=target-(i%2?47000:57000);
                const bool generated=i%2==1;
                const auto planned=lock.decide(grid,deadline,deadline-30000,generated,
                    DisplayLockedPacing::kUnpreparedFlip100ns);
                const auto prepared=lock.decide(grid,deadline,deadline-20000,generated,
                    DisplayLockedPacing::kPreparedFlip100ns);
                check(!planned.drop&&planned.target==target&&prepared.target==target&&prepared.release==planned.release,
                      "DisplayLockedPacing: preblit keeps the planned release and physical refresh");
                const auto lead=target-planned.release;
                if(i>=4)
                    check(std::abs(lead-lastLead)<=DisplayLockedPacing::kReleasePhaseStep100ns,
                          "DisplayLockedPacing: source/generated phase changes at most 0.2 ms per steady slot");
                lastLead=lead;
                lock.presented(prepared,deadline,prepared.release+DisplayLockedPacing::kPreparedFlip100ns,grid);
            }
        }
        {
            DisplayLockedPacing lock;
            const DisplayLockedPacing::Grid g60{0, 166666.667, 15000.0};
            // Anchor with kAnchorFrames clean frames so drops are armed.
            for (int i = 0; i < 4; ++i) {
                const int64_t dl = int64_t(i + 2) * 166667;
                const auto d = lock.decide(g60, dl, dl - 50000, i % 2 == 1);
                lock.presented(d, dl, std::max(dl - 50000, d.release), g60);
            }
            // A generated frame more than a full refresh behind lastTarget_ must be Behind & dropped, NEVER Held.
            const auto dBehind = lock.decide(g60, 166667, 6 * 166667, true);
            check(dBehind.kind == DisplayLockedPacing::Kind::Behind && dBehind.drop,
                  "DisplayLockedPacing: frame >1 refresh behind lastTarget is Behind and dropped (never Held)");
        }
        {
            // Startup anchor grace: unanchored generated frames are NOT dropped during warmup settle.
            DisplayLockedPacing lock;
            const DisplayLockedPacing::Grid g144{0, 69444.444, 15000.0};
            const auto d0 = lock.decide(g144, 200000, 180000, false);
            lock.presented(d0, 200000, 180000, g144);
            const auto dLateStartup = lock.decide(g144, 283333, 350000, true);
            check(dLateStartup.kind == DisplayLockedPacing::Kind::TooLate && !dLateStartup.drop,
                  "DisplayLockedPacing: startup anchor grace suppresses generated frame drops before anchor settles");
        }
        {
            // Non-integer 144 Hz pulldown (60/90/120 fps @ 144 Hz): zero forced Held, zero false Repeat.
            for (const double fps : {60.0, 90.0, 120.0}) {
                DisplayLockedPacing lock;
                const double p144 = 1e7 / 144.0;
                const DisplayLockedPacing::Grid g144{0, p144, 15000.0};
                const double step = 1e7 / fps;
                int held = 0, repeats = 0, nearInt = 0;
                int64_t prevTarget = 0;
                int badSteps = 0;
                const int minStep = fps < 75.0 ? 2 : 1;
                const int maxStep = fps < 75.0 ? 3 : 2;
                for (int i = 0; i < 240; ++i) {
                    const int64_t dl = 500000 + int64_t(std::llround(i * step));
                    const int64_t now = dl - 30000;
                    const auto d = lock.decide(g144, dl, now, i % 2 == 1, DisplayLockedPacing::kPreparedFlip100ns, 0);
                    if (i > 0) {
                        if (d.nearIntegerRatio) ++nearInt;
                        if (d.kind == DisplayLockedPacing::Kind::Held) ++held;
                        if (d.kind == DisplayLockedPacing::Kind::Repeat) ++repeats;
                        const int dr = int(std::llround(double(d.target - prevTarget) / p144));
                        if (dr < minStep || dr > maxStep) ++badSteps;
                    }
                    lock.presented(d, dl, std::max(now, d.release), g144);
                    prevTarget = d.target;
                }
                check(nearInt == 0 && held == 0 && repeats == 0 && badSteps == 0,
                      "DisplayLockedPacing: 144 Hz non-integer pulldown has 0 false repeats, 0 forced holds, exact pulldown steps");
            }
        }
        {
            // Integer-ratio 59.94 fps on 60 Hz with realistic 2X readiness (real frames ready
            // 16 ms early, generated frames ready 0.8 ms before deadline):
            //   1) single clean beat slip (<= 2 in 20 s) with 0 drops,
            //   2) symmetric bounded release keeps CPU Present() 1% low >= 50 fps (previously ~33-36 fps),
            //   3) max advance stays bounded (no 14+ ms jump / 2-refresh queue bloat).
            DisplayLockedPacing lock;
            const double p60 = 1e7 / 60.0;
            const DisplayLockedPacing::Grid g60{0, p60, 15000.0};
            const double step5994 = 1e7 / 59.94;
            int repeats = 0, behinds = 0, drops = 0;
            int64_t prevPresent = 0;
            int64_t maxAdvance = 0;
            std::vector<int64_t> intervals;
            intervals.reserve(1200);
            for (int i = 0; i < 1200; ++i) {
                const bool generated = (i % 2 == 1);
                const int64_t dl = 500000 + int64_t(std::llround(i * step5994));
                const int64_t readyAt = generated ? (dl - 8000) : (dl - 160000);
                const auto d = lock.decide(g60, dl, readyAt, generated, DisplayLockedPacing::kPreparedFlip100ns, 0);
                if (d.kind == DisplayLockedPacing::Kind::Repeat) ++repeats;
                if (d.kind == DisplayLockedPacing::Kind::Behind) ++behinds;
                if (d.drop) ++drops;
                const int64_t presentAt = std::max(readyAt, d.release);
                if (prevPresent > 0) intervals.push_back(presentAt - prevPresent);
                maxAdvance = std::max(maxAdvance, dl - presentAt);
                lock.presented(d, dl, presentAt, g60);
                prevPresent = presentAt;
            }
            std::sort(intervals.begin(), intervals.end());
            const int64_t p99 = intervals[size_t(std::ceil(0.99 * double(intervals.size()))) - 1];
            const double low1PctFps = 1e7 / double(p99);
            check(repeats >= 1 && repeats <= 2 && behinds == 0 && drops == 0,
                  "DisplayLockedPacing: 59.94 fps on 60 Hz produces single clean beat slip with 0 drops");
            check(low1PctFps >= 50.0 && maxAdvance <= 55000,
                  "DisplayLockedPacing: symmetric bounded release preserves 60 Hz 1% low >= 50 fps without full-refresh early jump");
        }
        {
            // Soft vs hard TooLate threshold: minor jitter inside conservative latchTicks is not
            // hard-dropped (avoids 30 fps stutter holes), whereas frames past target - kHardMiss100ns drop.
            DisplayLockedPacing lock;
            const DisplayLockedPacing::Grid g60{0, 166666.667, 15000.0};
            for (int i = 0; i < 4; ++i) {
                const int64_t dl = int64_t(i + 2) * 166667;
                const auto d = lock.decide(g60, dl, dl - 50000, i % 2 == 1);
                lock.presented(d, dl, std::max(dl - 50000, d.release), g60);
            }
            const int64_t dlNext = 6 * 166667;
            // Anchor landed at target = round(6*period); next frame (dl = 6*166667) targets round(7*period).
            const int64_t targetNext = int64_t(std::llround(7.0 * g60.period));
            // 0.6 ms past latch (still 0.9 ms before vblank): TooLate, NOT hard-dropped.
            const auto dSoft = lock.decide(g60, dlNext, targetNext - 9000, true);
            check(dSoft.target == targetNext && dSoft.kind == DisplayLockedPacing::Kind::TooLate && !dSoft.drop,
                  "DisplayLockedPacing: minor jitter inside conservative latch window is not hard-dropped");
            // Past target - kHardMiss100ns (physical miss): TooLate AND dropped.
            const auto dHard = lock.decide(g60, dlNext, targetNext - 1000, true);
            check(dHard.target == targetNext && dHard.kind == DisplayLockedPacing::Kind::TooLate && dHard.drop,
                  "DisplayLockedPacing: generated frame past physical flip cutoff is hard-dropped");
            // Negative salvage guard: on a steady 60 fps pair (next frame owns targetNext + period),
            // passing nextDeadline must STILL hard-drop instead of colliding with the next frame.
            const auto dSteadyHard = lock.decide(g60, dlNext, targetNext - 1000, true,
                DisplayLockedPacing::kPreparedFlip100ns, DisplayLockedPacing::kEarlyBand100ns, dlNext + 166667);
            check(dSteadyHard.kind == DisplayLockedPacing::Kind::TooLate && dSteadyHard.drop,
                  "DisplayLockedPacing: steady-pair hard-missed generated frame still drops (never collides with B)");
        }
        {
            // Bug A regression (2026-12-04): 50 ms stretched game-drop pairs (60->30 compatible + 2X VFG High)
            // on 60 Hz fixed refresh. Midpoint G finishes ~5 ms past its nominal midpoint deadline because
            // B arrived 50 ms after A while phaseMs is tuned for 33.3 ms (35 ms - 25 ms = 10 ms < 14.6 ms GPU).
            // Across every initial grid phase, DisplayLockedPacing must salvage G into the free refresh
            // slot before B (0 dropped generated frames, 0 unseen panel overwrites, 0 multi-refresh dR>=3 stalls).
            const double p60 = 1e7 / 60.0;
            const double latch = 15000.0; // 1.5 ms
            const int64_t phase100ns = 350000; // 35.0 ms steady phase
            const int64_t gpu100ns = 150000;   // 15.0 ms VFG High completion after B arrives
            int totalDropped = 0, totalUnseen = 0, totalMultiRepeats = 0;
            for (const double phaseMs : {0.0, 2.0, 4.0, 6.0, 8.0, 10.0, 12.0, 14.0, 15.5}) {
                DisplayLockedPacing lock;
                const int64_t v0 = 10000000;
                const DisplayLockedPacing::Grid g60{v0, p60, latch};
                struct SimF { int64_t flip = 0; bool dropped = false; };
                std::vector<SimF> sent;
                int64_t curArrival = v0 + int64_t(std::llround(phaseMs * 10000.0));
                int64_t lastPresent = 0;
                for (int pair = 0; pair < 60; ++pair) {
                    // Inject a 50 ms stretched game-drop pair every 8 pairs after warmup.
                    const bool stretched = (pair >= 6 && pair % 8 == 6);
                    const int64_t span = stretched ? 500000 : 333333;
                    const int64_t bArrival = curArrival + span;
                    const int64_t dlG = curArrival + span / 2 + phase100ns;
                    const int64_t dlB = bArrival + phase100ns;
                    const int64_t readyG = bArrival + gpu100ns; // steady: dlG - 3.3ms; stretched: dlG + 5.0ms
                    const int64_t readyB = bArrival + 15000;    // real frame ready ~1.5 ms after arrival
                    // 1) Generated frame G
                    {
                        const int64_t decideAt = std::max(readyG, lastPresent);
                        const auto dG = lock.decide(g60, dlG, decideAt, true,
                            DisplayLockedPacing::kPreparedFlip100ns, 0, dlB);
                        if (dG.drop) {
                            ++totalDropped;
                            sent.push_back({0, true});
                        } else {
                            const int64_t pres = std::max({dG.release, readyG, lastPresent + 1});
                            lock.presented(dG, dlG, pres, g60);
                            lastPresent = pres;
                            sent.push_back({pres + DisplayLockedPacing::kPreparedFlip100ns, false});
                        }
                    }
                    // 2) Real frame B
                    {
                        const int64_t decideAt = std::max(readyB, lastPresent);
                        const auto dB = lock.decide(g60, dlB, decideAt, false,
                            DisplayLockedPacing::kPreparedFlip100ns, 0, 0);
                        const int64_t pres = std::max({dB.release, readyB, lastPresent + 1});
                        lock.presented(dB, dlB, pres, g60);
                        lastPresent = pres;
                        sent.push_back({pres + DisplayLockedPacing::kPreparedFlip100ns, false});
                    }
                    curArrival = bArrival;
                }
                // Simulate physical 60 Hz scanout (real hardware latch 0.5 ms <= conservative 1.5 ms).
                int lastIdx = -1;
                int runWithoutNew = 0;
                std::vector<bool> seen(sent.size(), false);
                for (double v = double(v0) + p60; v < double(lastPresent) + 3.0 * p60; v += p60) {
                    int newest = lastIdx;
                    for (size_t k = size_t(std::max(0, lastIdx + 1)); k < sent.size(); ++k) {
                        if (sent[k].dropped) continue;
                        if (double(sent[k].flip) <= v - 5000.0) newest = int(k);
                        else break;
                    }
                    if (newest > lastIdx) {
                        seen[size_t(newest)] = true;
                        runWithoutNew = 0;
                    } else if (lastIdx >= 0 && size_t(lastIdx + 1) < sent.size()) {
                        ++runWithoutNew;
                        if (runWithoutNew >= 2) ++totalMultiRepeats; // dR >= 3 stall!
                    }
                    lastIdx = newest;
                }
                for (size_t k = 0; k + 2 < sent.size(); ++k) {
                    if (!sent[k].dropped && !seen[k]) ++totalUnseen;
                }
            }
            check(totalDropped == 0 && totalUnseen == 0 && totalMultiRepeats == 0,
                  "DisplayLockedPacing: 50 ms stretched game-drop pairs salvage G into free refresh (0 drops, 0 unseen, 0 dR>=3 stalls)");
        }
        {
            // Bug B regression (2026-12-04): post-slip backward hold hysteresis prevents Behind drops
            // and double beat crossings after (1) an unprepared Repeat crossing with phase jitter on
            // 59.94@60 Hz and (2) a soft-late presented() +1 refresh advance, while still dropping
            // genuine shortPairs (rawStep=0.5) and >1-refresh Behind frames.
            const double p60 = 1e7 / 60.0;
            const DisplayLockedPacing::Grid g60{0, p60, 15000.0};
            // Case 1: 59.94@60 Hz with +-0.5 ms phase jitter + unprepared flip across 25 s beat crossing.
            {
                DisplayLockedPacing lock;
                const double step5994 = 1e7 / 59.94;
                int behinds = 0, drops = 0, repeats = 0;
                for (int i = 0; i < 1500; ++i) {
                    const bool generated = (i % 2 == 1);
                    // Alternating +-0.5 ms jitter matching real live-anchor phaseMs fluctuation.
                    const int64_t jitter = ((i % 4) < 2) ? 5000 : -5000;
                    const int64_t dl = 500000 + int64_t(std::llround(i * step5994)) + jitter;
                    const int64_t readyAt = generated ? (dl - 6000) : (dl - 160000);
                    const int64_t expFlip = generated ? DisplayLockedPacing::kUnpreparedFlip100ns
                                                      : DisplayLockedPacing::kPreparedFlip100ns;
                    const auto d = lock.decide(g60, dl, readyAt, generated, expFlip, 0, dl + int64_t(std::llround(step5994)));
                    if (d.kind == DisplayLockedPacing::Kind::Behind) ++behinds;
                    if (d.drop) ++drops;
                    if (d.kind == DisplayLockedPacing::Kind::Repeat) ++repeats;
                    if (!d.drop) lock.presented(d, dl, std::max(readyAt, d.release), g60);
                }
                check(behinds == 0 && drops == 0 && repeats >= 1 && repeats <= 2,
                      "DisplayLockedPacing: 59.94@60 Hz beat crossing with phase jitter & unprepared flip has 0 Behind drops and no double crossing");
            }
            // 2026-12-06 (claude/vfg-smooth-20261206): 59.94 Hz 60->30 + 2X on a ~120 Hz panel with the
            // capture-arrival jitter measured on the PS5 PCIe card (deadline residuals p5..p95 -0.8..+1.1 ms,
            // p99 +2.1, max +4.3 ms; the model's tail is ~2.5x heavier). The old forward hold at 120 Hz
            // covered ~0.1 ms past the latch and one jittered step cleared the cadence, so a late original
            // near the beat crossing moved the grid a refresh later and the next frames snapped back:
            // 26 one-refresh frames and 25 extra 25 ms holds in a 600 s field run.
            {
                struct BeatStats { int singles = 0, triples = 0, other = 0, drops = 0, held = 0; double mean = 0, p50 = 0, p95 = 0, drift = 0; };
                const auto runBeat = [](double panelHz, uint32_t seed, int64_t phase100ns) {
                    BeatStats st;
                    const double p120 = 1e7 / panelHz;
                    const DisplayLockedPacing::Grid g120{0, p120, 9950.0};
                    const double step = 1e7 / 59.938;   // one output frame of a 29.97 Hz pair rate at 2X
                    uint32_t rng = seed;
                    const auto next01 = [&] { rng = rng * 1664525u + 1013904223u; return double(rng >> 8) / double(1u << 24); };
                    std::vector<int64_t> realJitter(4002);
                    for (auto& j : realJitter) {
                        const double u = next01();
                        j = u < 0.98 ? int64_t(std::llround((-0.9 + 2.0 * next01()) * 10000.0))
                                     : int64_t(std::llround((1.5 + 2.8 * next01()) * 10000.0));
                    }
                    DisplayLockedPacing lock;
                    int64_t lastPresent = 0, lastTarget = 0;
                    std::vector<double> latencyMs;
                    const int frames = 2 * 3600;
                    const bool dbg = std::getenv("VEYRA_TEST_BEAT_DUMP") != nullptr;
                    struct DbgRec { int i; bool gen; int64_t jit, dl, rel, tgt; int kind; };
                    DbgRec ring[6]{}; int ringN = 0;
                    for (int i = 0; i < frames; ++i) {
                        const bool generated = (i % 2 == 1);
                        const int pair = i / 2;
                        const int64_t jitter = generated ? (realJitter[pair] + realJitter[pair + 1]) / 2 : realJitter[pair];
                        const int64_t dl = phase100ns + int64_t(std::llround(i * step)) + jitter;
                        const int64_t nextDl = phase100ns + int64_t(std::llround((i + 1) * step)) +
                            (generated ? realJitter[pair + 1] : (realJitter[pair] + realJitter[pair + 1]) / 2);
                        // A generated frame can only start after its pair's second original arrives, so its
                        // readiness follows that arrival while its deadline is the pair midpoint (~0.6 ms slack
                        // at the learned phase). Originals are ready ~40 ms early. Field config (HDR+NR+VFG
                        // High 2X at 120 Hz) passes the 3 ms graph-overlap reserve.
                        const int64_t readyAt = generated ? dl - 6000 + (realJitter[pair + 1] - realJitter[pair]) / 2
                                                          : dl - 400000;
                        const int64_t reserve = DisplayLockedPacing::kGraphOverlapReserve100ns;
                        int64_t now = std::max(lastPresent, readyAt);
                        auto d = lock.decide(g120, dl, now, generated, DisplayLockedPacing::kPreparedFlip100ns, 0,
                                             generated ? nextDl : 0, 2.0, reserve);
                        if (!d.drop && now < d.release) {
                            now = d.release;
                            d = lock.decide(g120, dl, now, generated, DisplayLockedPacing::kPreparedFlip100ns, 0,
                                            generated ? nextDl : 0, 2.0, reserve);
                        }
                        if (d.drop) { if (i > 40) ++st.drops; continue; }
                        const int64_t presentAt = std::max(now, d.release);
                        const int64_t flipDone = presentAt + DisplayLockedPacing::kPreparedFlip100ns;
                        lock.presented(d, dl, flipDone, g120);
                        // What the panel shows: a flip that lands after the target's latch scans out on a
                        // later refresh (same rule as presented()).
                        int64_t shown = d.target;
                        if (flipDone > d.target - int64_t(std::llround(g120.latch)))
                            shown = std::max(d.target + int64_t(std::llround(p120)),
                                             int64_t(std::llround(std::ceil((double(flipDone) + g120.latch) / p120) * p120)));
                        ring[ringN % 6] = {i, generated, jitter, dl, d.release, shown, int(d.kind)}; ++ringN;
                        if (lastTarget && i > 40) {
                            const auto refreshes = std::llround(double(shown - lastTarget) / p120);
                            if (refreshes == 1) {
                                ++st.singles;
                                if (dbg) {
                                    for (int k = std::max(0, ringN - 6); k < ringN; ++k) {
                                        const auto& r = ring[k % 6];
                                        std::printf("  i=%d gen=%d jit=%.2fms dlIdx=%.3f tgtIdx=%.1f kind=%d\n", r.i, int(r.gen), r.jit / 1e4,
                                                    (double(r.dl) + 9950.0 + DisplayLockedPacing::kPreparedFlip100ns) / p120,
                                                    double(r.tgt) / p120, r.kind);
                                    }
                                    std::printf("  ---\n");
                                }
                            } else if (refreshes == 3) ++st.triples;
                            else if (refreshes != 2) ++st.other;
                        }
                        if (i > 40) {
                            latencyMs.push_back(double(shown - dl) / 1e4);
                            if (d.kind == DisplayLockedPacing::Kind::Held) ++st.held;
                        }
                        lastTarget = shown;
                        lastPresent = presentAt;
                    }
                    std::sort(latencyMs.begin(), latencyMs.end());
                    double sum = 0.0;
                    for (const double v : latencyMs) sum += v;
                    st.mean = sum / double(latencyMs.size());
                    st.p50 = latencyMs[latencyMs.size() / 2];
                    st.p95 = latencyMs[latencyMs.size() * 95 / 100];
                    // 3600 pairs drift (step*2 - 4*period) * 3600 = ~127 ms = ~15 refreshes -> ~15 beat holds.
                    st.drift = (2.0 * step - 4.0 * p120) * 3600.0 / p120;
                    return st;
                };
                for (const uint32_t seed : {0x9e3779b9u, 0x2545f491u, 0x6a09e667u}) {
                    const auto st = runBeat(119.995, seed, 2000000);
                    std::printf("120 Hz jitter beat seed=%08x: singles=%d triples=%d other=%d drops=%d held=%d beatCrossings=%.1f "
                                "latency mean=%.3f p50=%.3f p95=%.3f ms\n", seed, st.singles, st.triples, st.other, st.drops,
                                st.held, st.drift, st.mean, st.p50, st.p95);
                    // Old code on these seeds: 16/19/11 one-refresh frames and 30/33/25 triples against ~14.3
                    // beats, mean target-deadline 5.94/5.95/5.87 ms. The few left are forced: a generated frame
                    // whose original arrived >3 ms late cannot reach its slot ~3 ms before the crossing, and a
                    // later -0.9 ms frame exceeds the bounded post-slip hold. Latency budget: old mean + 1.0 ms.
                    check(st.singles <= 2 && st.drops == 0 && st.other == 0 && st.triples <= int(std::ceil(st.drift)) + 3 &&
                              st.mean <= 6.9,
                          "DisplayLockedPacing: 59.94@120 Hz with measured capture jitter crosses each beat ~once (no 1-refresh ping-pong)");
                }
                // Equal rate (59.94 fps pairs on 119.88 Hz): no beat to repay a hold, so nothing may stick a
                // refresh late; report only, the old behaviour is the reference.
                {
                    int singles = 0, triples = 0, other = 0, drops = 0;
                    double meanSum = 0.0, worstMean = 0.0;
                    for (int eighth = 0; eighth < 8; ++eighth) {
                        const auto st = runBeat(119.876, 0x9e3779b9u, 2000000 + int64_t(std::llround(eighth * (1e7 / 119.876) / 8.0)));
                        singles += st.singles; triples += st.triples; other += st.other; drops += st.drops;
                        meanSum += st.mean; worstMean = std::max(worstMean, st.mean);
                    }
                    std::printf("119.88 Hz jitter equal-rate 8 phases: singles=%d triples=%d other=%d drops=%d latency mean=%.3f worstPhaseMean=%.3f ms\n",
                                singles, triples, other, drops, meanSum / 8.0, worstMean);
                    // Old code: 217 singles over the 8 phases, mean 5.85 ms, worst phase 9.13 ms. No regression.
                    check(singles <= 217 && other == 0 && drops == 0 && meanSum / 8.0 <= 6.85 && worstMean <= 9.2,
                          "DisplayLockedPacing: 59.94@119.88 Hz equal rate is no worse than before (no stuck late hold)");
                }
            }
            // Case 2: Soft-late presented() bumps lastTarget_ +1 refresh; next steady frame 0.8 ms
            // before latchOf(lastVblank) is Held (not Behind/dropped), while shortPair & >1-refresh still drop.
            {
                DisplayLockedPacing lock;
                for (int i = 0; i < 4; ++i) {
                    const int64_t dl = int64_t(i + 2) * 166667;
                    const auto d = lock.decide(g60, dl, dl - 50000, i % 2 == 1, DisplayLockedPacing::kPreparedFlip100ns, 0);
                    lock.presented(d, dl, std::max(dl - 50000, d.release), g60);
                }
                // Anchor on target v6; real frame at v7 presents soft-late (0.9 ms before v7, > v7 - 1.5 ms latch).
                const int64_t dlR = int64_t(std::llround(7.0 * p60)) - 26500; // 0.8 ms before latchOf(v7)
                const auto dR = lock.decide(g60, dlR, dlR - 50000, false, DisplayLockedPacing::kPreparedFlip100ns, 0);
                lock.presented(dR, dlR, dR.target - 9000, g60); // late -> lastTarget_ = v8, postSlipGrace_ armed
                // Next steady generated frame (rawStep = 1.0) is 0.8 ms before latchOf(v8): Held onto v9, NOT dropped!
                const int64_t dlG = dlR + int64_t(std::llround(p60));
                const auto dG = lock.decide(g60, dlG, dlG - 10000, true, DisplayLockedPacing::kPreparedFlip100ns, 0);
                check(dG.kind == DisplayLockedPacing::Kind::Held && !dG.drop,
                      "DisplayLockedPacing: steady frame after soft-late advance is Held instead of cascading Behind drop");
                // Genuine shortPair (rawStep = 0.5) right after a slip MUST still be Behind and dropped!
                const int64_t dlShort = dlR + int64_t(std::llround(0.5 * p60));
                const auto dShort = lock.decide(g60, dlShort, dlShort - 10000, true, DisplayLockedPacing::kPreparedFlip100ns, 0);
                check(dShort.kind == DisplayLockedPacing::Kind::Behind && dShort.drop,
                      "DisplayLockedPacing: genuine shortPair (rawStep=0.5) still drops even during post-slip grace");
            }
            // Case 3: Optimistic LockEarlyAllowance (1.0 ms) must never pull a frame down into an
            // occupied lastIndex and condemn it as Behind when its real deadline already belongs to next.
            {
                DisplayLockedPacing lock;
                for (int i = 0; i < 4; ++i) {
                    const int64_t dl = int64_t(i + 2) * 166667;
                    const auto d = lock.decide(g60, dl, dl - 50000, i % 2 == 1, DisplayLockedPacing::kPreparedFlip100ns, 0);
                    lock.presented(d, dl, std::max(dl - 50000, d.release), g60);
                }
                // Frame at deadline = vblank(7) - 1.30 ms (0.55 ms PAST latchOf(v7)): with allowance=1.0 ms
                // it targets v7; presenting soft-late at v7 - 1.40 ms advances lastTarget_ to v8.
                const int64_t dl0 = int64_t(std::llround(7.0 * p60)) - 13000;
                const auto d0 = lock.decide(g60, dl0, dl0 - 10000, true, DisplayLockedPacing::kPreparedFlip100ns, 10000);
                lock.presented(d0, dl0, int64_t(std::llround(7.0 * p60)) - 14000, g60);
                // Next steady frames at dl0 + k*period (real deadline already past latchOf(lastVblank))
                // must be Held on next (0 Behind drops), even with allowance = 1.0 ms active!
                const int64_t dl1 = dl0 + int64_t(std::llround(p60));
                const auto d1 = lock.decide(g60, dl1, dl1 - 50000, false, DisplayLockedPacing::kPreparedFlip100ns, 10000);
                lock.presented(d1, dl1, std::max(dl1 - 50000, d1.release), g60);
                const int64_t dl2 = dl1 + int64_t(std::llround(p60));
                const auto d2 = lock.decide(g60, dl2, dl2 - 10000, true, DisplayLockedPacing::kPreparedFlip100ns, 10000);
                check(d1.kind == DisplayLockedPacing::Kind::Held && d2.kind == DisplayLockedPacing::Kind::Held && !d2.drop,
                      "DisplayLockedPacing: active LockEarlyAllowance (1.0 ms) does not cause false Behind drop after soft-late present");
            }
            // Case 4: Stretched-pair Behind salvage when prior A was soft-late (lastTarget_=v8, G natural=v8, B natural=v10 -> v9 is FREE).
            {
                DisplayLockedPacing lock;
                for (int i = 0; i < 4; ++i) {
                    const int64_t dl = int64_t(i + 2) * 166667;
                    const auto d = lock.decide(g60, dl, dl - 50000, i % 2 == 1, DisplayLockedPacing::kPreparedFlip100ns, 0);
                    lock.presented(d, dl, std::max(dl - 50000, d.release), g60);
                }
                const int64_t dlA = int64_t(std::llround(6.35 * p60)); // targets v7 (anchor ended on v6)
                const auto dA = lock.decide(g60, dlA, dlA - 50000, false, DisplayLockedPacing::kPreparedFlip100ns, 0);
                lock.presented(dA, dlA, dA.target - 5000, g60); // soft-late on v7 -> lastTarget_ = v8
                const int64_t dlG = dlA + 250000; // +25 ms -> 7.85*p60 -> natural=v8 == lastTarget_, rawStep=1.50 (Behind!)
                const int64_t dlB = dlA + 500000; // +50 ms -> 9.35*p60 -> natural=v10 (v9 is FREE!)
                const auto dG = lock.decide(g60, dlG, dlG + 20000, true, DisplayLockedPacing::kPreparedFlip100ns, 0, dlB);
                check(!dG.drop && dG.target == int64_t(std::llround(9.0 * p60)),
                      "DisplayLockedPacing: stretched-pair G after late A salvages onto free v9 instead of dropping as Behind");
            }
            // Case 5 (2026-12-05 real-60Hz beat-crossing regression):
            // On real 60.000 Hz panels (latch=1.5 ms), generated frames finishing near deadline with
            // inline Present() (0.45-0.85 ms) cross `target - latch` via `presentEnd + kPreparedFlip`
            // ~0.4-1.2 ms BEFORE `deadline` crosses `latchOf(target)`. The resulting near-latch late
            // beat slip on 59.94/59.96@60 Hz must NOT drop generated frames as Behind or double-repeat,
            // while faster-than-panel streams (60.06@60 Hz) still keep tight late grace.
            {
                struct Real60Case {
                    double outHz;
                    int64_t readyOffsetG;
                    int64_t presUnprep;
                    int64_t jitterAmp;
                    int maxRepeats;
                    const char* name;
                };
                const std::vector<Real60Case> realCases{
                    {59.94, 0,     4500, 0,    8, "59.94@60 ready=0ms pres=0.45ms"},
                    {59.94, 2000,  8500, 0,    8, "59.94@60 ready=-0.2ms pres=0.85ms"},
                    {59.94, -1000, 4500, 4000, 8, "59.94@60 ready=+0.1ms pres=0.45ms jit=0.4ms"},
                    {59.96, 0,     4500, 4000, 6, "59.96@60 slow-drift ready=0ms jit=0.4ms"},
                };
                for (const auto& rc : realCases) {
                    DisplayLockedPacing lock;
                    const int64_t v0 = 10000000;
                    const DisplayLockedPacing::Grid grid{v0, p60, 15000.0};
                    const double step = 1e7 / rc.outHz;
                    std::mt19937 rng(42);
                    std::uniform_real_distribution<double> jitDist(-double(rc.jitterAmp), double(rc.jitterAmp));
                    int behinds = 0, drops = 0;
                    int64_t lastPresent = 0;
                    struct F { int64_t dl = 0, flip = 0; bool dropped = false; };
                    std::vector<F> sent;
                    const int totalFrames = int(120.0 * rc.outHz);
                    sent.reserve(size_t(totalFrames));
                    for (int i = 0; i < totalFrames; ++i) {
                        const bool gen = (i % 2 == 1);
                        const int64_t jit = rc.jitterAmp > 0 ? int64_t(std::llround(jitDist(rng))) : 0;
                        const int64_t dl = v0 + 20000 + int64_t(std::llround(double(i) * step)) + jit;
                        const int64_t ready = dl - (gen ? rc.readyOffsetG : 160000);
                        const int64_t lockNow = std::max(ready, lastPresent);
                        auto d = lock.decide(grid, dl, lockNow, gen, DisplayLockedPacing::kUnpreparedFlip100ns, 0);
                        bool prepared = false;
                        if (!d.drop) {
                            const auto dPrep = lock.decide(grid, dl, lockNow, gen, DisplayLockedPacing::kPreparedFlip100ns, 0);
                            if (!dPrep.drop && lockNow < dPrep.release) {
                                prepared = true;
                                d = dPrep;
                            }
                        }
                        if (d.kind == DisplayLockedPacing::Kind::Behind) ++behinds;
                        if (d.drop) {
                            ++drops;
                            sent.push_back({dl, 0, true});
                            continue;
                        }
                        int64_t presentBegin = lockNow;
                        if (lockNow < d.release) {
                            prepared = true;
                            presentBegin = d.release;
                        } else {
                            presentBegin = std::max(ready, lastPresent + 1);
                        }
                        const int64_t presentEnd = presentBegin + (prepared ? 3000 : rc.presUnprep);
                        const int64_t flipComplete = presentEnd + DisplayLockedPacing::kPreparedFlip100ns;
                        lock.presented(d, dl, flipComplete, grid);
                        lastPresent = presentEnd;
                        sent.push_back({dl, flipComplete, false});
                    }
                    int lastIdx = -1, repeats = 0, multiRepeats = 0, runNoNew = 0, unseen = 0;
                    std::vector<bool> seen(sent.size(), false);
                    for (double v = double(v0) + p60; v < double(sent.back().dl); v += p60) {
                        int newest = lastIdx;
                        for (size_t k = size_t(std::max(0, lastIdx + 1)); k < sent.size(); ++k) {
                            if (sent[k].dropped) continue;
                            if (double(sent[k].flip) <= v - 15000.0) newest = int(k);
                            else break;
                        }
                        if (newest > lastIdx) {
                            seen[size_t(newest)] = true;
                            runNoNew = 0;
                        } else if (lastIdx >= 0) {
                            ++repeats;
                            if (++runNoNew >= 2) ++multiRepeats;
                        }
                        lastIdx = newest;
                    }
                    for (size_t k = 0; k + 3 < sent.size(); ++k) {
                        if (!sent[k].dropped && !seen[k]) ++unseen;
                    }
                    check(behinds == 0 && drops == 0 && unseen == 0 && multiRepeats == 0 && repeats <= rc.maxRepeats,
                          (std::string("DisplayLockedPacing real-60Hz beat crossing (") + rc.name +
                           ") has 0 Behind/drop/unseen/multiRepeat and beat-only repeats").c_str());
                }
            }
            // Case 6 (2026-12-05 universal N>=2 integer-multiple ping-pong regression):
            // Across all integer-multiple displays (60@120, 60@180, 48@144, 72@144, 30@60),
            // backward continuity hysteresis around `continuity = lastIndex + nearestInt` prevents
            // 3-1-3-1 beat-crossing ping-pong under +-0.4 ms jitter + allowance swings, while
            // faster-than-multiple streams (60.06@120) still absorb excess cleanly with 0 drops.
            {
                struct MultCase {
                    double panelHz;
                    double outHz;
                    int maxLong;
                    int maxShort;
                    const char* name;
                };
                const std::vector<MultCase> multCases{
                    {120.0, 59.94, 16, 0, "59.94@120 Hz (N=2)"},
                    {180.0, 59.94, 24, 0, "59.94@180 Hz (N=3)"},
                    {144.0, 47.95, 20, 0, "47.95@144 Hz (N=3)"},
                    {144.0, 71.93, 19, 0, "71.93@144 Hz (N=2)"},
                    {60.0,  29.97,  8, 0, "29.97@60 Hz (N=2)"},
                    {120.0, 60.06, 40, 55, "60.06@120 Hz (N=2 faster)"},
                };
                for (const auto& mc : multCases) {
                    DisplayLockedPacing lock;
                    const int64_t v0 = 10000000;
                    const double period = 1e7 / mc.panelHz;
                    const double step = 1e7 / mc.outHz;
                    const DisplayLockedPacing::Grid grid{v0, period, 15000.0};
                    std::mt19937 rng(7);
                    std::uniform_real_distribution<double> jitDist(-4000.0, 4000.0);
                    int drops = 0;
                    int64_t lastPresent = 0;
                    struct F { int64_t dl = 0, flip = 0; bool dropped = false; };
                    std::vector<F> sent;
                    const int totalFrames = int(120.0 * mc.outHz);
                    sent.reserve(size_t(totalFrames));
                    for (int i = 0; i < totalFrames; ++i) {
                        const bool gen = (i % 2 == 1);
                        const int64_t dl = v0 + 20000 + int64_t(std::llround(double(i) * step)) + int64_t(std::llround(jitDist(rng)));
                        const int64_t ready = dl - (gen ? 2000 : 160000);
                        const int64_t allowance = int64_t(std::llround((0.375 + 0.375 * std::sin(double(i) / 40.0)) * 10000.0));
                        const int64_t lockNow = std::max(ready, lastPresent);
                        const int64_t expFlip = (ready < dl - 30000) ? DisplayLockedPacing::kPreparedFlip100ns : DisplayLockedPacing::kUnpreparedFlip100ns;
                        const auto d = lock.decide(grid, dl, lockNow, gen, expFlip, allowance);
                        if (d.drop) {
                            ++drops;
                            sent.push_back({dl, 0, true});
                            continue;
                        }
                        const bool waited = lockNow < d.release;
                        const int64_t presentBegin = waited ? d.release : std::max(ready, lastPresent + 1);
                        const int64_t presentEnd = presentBegin + (waited ? 3000 : 4500);
                        const int64_t flipComplete = presentEnd + DisplayLockedPacing::kPreparedFlip100ns;
                        lock.presented(d, dl, flipComplete, grid);
                        lastPresent = presentEnd;
                        sent.push_back({dl, flipComplete, false});
                    }
                    int lastIdx = -1, longFrames = 0, shortFrames = 0, unseen = 0;
                    double prevShownV = -1.0;
                    const int nomRefreshes = int(std::llround(mc.panelHz / mc.outHz));
                    std::vector<bool> seen(sent.size(), false);
                    for (double v = double(v0) + period; v < double(sent.back().dl); v += period) {
                        int newest = lastIdx;
                        for (size_t k = size_t(std::max(0, lastIdx + 1)); k < sent.size(); ++k) {
                            if (sent[k].dropped) continue;
                            if (double(sent[k].flip) <= v - 15000.0) newest = int(k);
                            else break;
                        }
                        if (newest > lastIdx) {
                            seen[size_t(newest)] = true;
                            if (prevShownV >= 0.0) {
                                const int rStep = int(std::llround((v - prevShownV) / period));
                                if (rStep > nomRefreshes) ++longFrames;
                                else if (rStep < nomRefreshes) ++shortFrames;
                            }
                            prevShownV = v;
                        }
                        lastIdx = newest;
                    }
                    for (size_t k = 0; k + 3 < sent.size(); ++k) {
                        if (!sent[k].dropped && !seen[k]) ++unseen;
                    }
                    check(drops == 0 && unseen == 0 && longFrames <= mc.maxLong && shortFrames <= mc.maxShort,
                          (std::string("DisplayLockedPacing universal integer-multiple (") + mc.name +
                           ") eliminates 3-1-3-1 ping-pong with 0 drops and 0 unseen").c_str());
                }
            }
        }
        // 2. ContentDedup::reset() clears nominalPeriod_ (L1-A3).
        {
            veyra::engine::ContentDedup dedup;
            const int64_t dt = 166667;
            uint64_t pic = 1;
            for (int s = 0; s < 120; ++s) {
                if (s % 2 == 0) ++pic;
                dedup.observe(&pic, int64_t(s + 1) * dt, dt, false, 0, uint64_t(s + 1), true, false);
            }
            check(dedup.cadenceLearned(), "ContentDedup learns 30 fps cadence before reset");
            dedup.reset();
            check(!dedup.cadenceLearned() && dedup.nominalPeriod(dt) == dt,
                  "ContentDedup::reset clears nominalPeriod_ and cadenceLearned");
            uint64_t p1 = 1000, p2 = 1001;
            dedup.observe(&p1, 10000000, dt, true, 0, 1, true, false);
            const auto d2 = dedup.observe(&p2, 10000000 + dt, dt, false, 0, 2, true, true);
            check(d2.keep, "ContentDedup after reset does not drop 60 fps smallChange as stale 30 fps overlay");
        }
        // 3. CaptureHalfRate accepts retainedRepeat without dropping a new game frame (L1-D2).
        {
            veyra::engine::CaptureHalfRate hr;
            uint64_t p1 = 1, p2 = 2;
            const int64_t dt = 166667;
            check(hr.accept(dt, dt, true, &p1, 1), "CaptureHalfRate anchors first slot");
            check(hr.accept(dt * 2, dt, false, &p2, 2, true),
                  "CaptureHalfRate accepts preserved first-unread new picture when duplicate was retained");
        }
        // 4. PictureCompare BytesIgnore4th (L1-B2) & V210 1-LSB tolerance (L1-B3).
        {
            using veyra::pipeline::PictureReference;
            using veyra::pipeline::PicturePlane;
            using veyra::pipeline::PictureComponents;
            std::vector<uint8_t> bgra0(640 * 64 * 4, 0), bgra1(640 * 64 * 4, 0);
            for (size_t i = 0; i < bgra0.size(); i += 4) {
                bgra0[i] = bgra1[i] = 40;
                bgra0[i + 1] = bgra1[i + 1] = 100;
                bgra0[i + 2] = bgra1[i + 2] = 180;
                bgra0[i + 3] = 0x00;
                bgra1[i + 3] = 0xFF; // undefined X byte differs on every pixel
            }
            PicturePlane p0{bgra0.data(), 640 * 4, 640 * 4, 64};
            PicturePlane p1{bgra1.data(), 640 * 4, 640 * 4, 64};
            PictureReference ref;
            ref.observe(&p0, 1, PictureComponents::BytesIgnore4th, PictureReference::kBand8);
            const auto sameRgb = ref.observe(&p1, 1, PictureComponents::BytesIgnore4th, PictureReference::kBand8);
            check(sameRgb.repeat && sameRgb.over == 0,
                  "PictureCompare BytesIgnore4th ignores undefined 4th byte on BGR0/RGB32");
            for (size_t i = 0; i < 4000; i += 4) bgra1[i + 1] = 120;
            const auto diffRgb = ref.observe(&p1, 1, PictureComponents::BytesIgnore4th, PictureReference::kBand8);
            check(!diffRgb.repeat && diffRgb.over >= 1000,
                  "PictureCompare BytesIgnore4th detects real RGB changes");

            // V210: 3x10-bit per 32-bit word; 1-LSB noise tolerated, large change detected.
            auto packV210 = [](uint32_t c0, uint32_t c1, uint32_t c2) {
                return (c0 & 0x3FFu) | ((c1 & 0x3FFu) << 10) | ((c2 & 0x3FFu) << 20);
            };
            std::vector<uint32_t> v0(320 * 64, packV210(512, 512, 512));
            std::vector<uint32_t> v1 = v0;
            for (size_t i = 0; i < v1.size(); i += 7) v1[i] = packV210(513, 511, 512) | 0xC0000000u; // 1-LSB + unused top bits
            PicturePlane pv0{reinterpret_cast<const uint8_t*>(v0.data()), 320 * 4, 320 * 4, 64};
            PicturePlane pv1{reinterpret_cast<const uint8_t*>(v1.data()), 320 * 4, 320 * 4, 64};
            PictureReference vref;
            const unsigned vband = PictureReference::bandFor(10, 0);
            vref.observe(&pv0, 1, PictureComponents::V210, vband);
            const auto vSame = vref.observe(&pv1, 1, PictureComponents::V210, vband);
            check(vSame.repeat && vSame.over == 0,
                  "PictureCompare V210 tolerates 1-LSB 10-bit capture noise and ignores unused bits 30-31");
            for (size_t i = 0; i < 1500; ++i) v1[i] = packV210(600, 512, 512);
            const auto vDiff = vref.observe(&pv1, 1, PictureComponents::V210, vband);
            check(!vDiff.repeat && vDiff.over >= 1500,
                  "PictureCompare V210 detects real 10-bit pixel changes");
        }
        // 5. LiveDeadlineMargin adapts at 24 fps 2X (L2-2.1) & UltraLow pair lead stays >= 0.
        {
            veyra::engine::LiveDeadlineMargin margin;
            int64_t t = 10000000;
            for (int i = 0; i < 200; ++i) {
                t += 416667; // 24 fps (1 generated frame per 41.67 ms = 96 in 4 s window)
                const int64_t extra = margin.extra();
                margin.observe(t, t, t - extra + 15000, extra); // 1.5 ms late without extra
            }
            check(margin.extra() > veyra::engine::LiveDeadlineMargin::kStart100ns,
                  "LiveDeadlineMargin learns late frames at 24 fps 2X (kMinSamples <= 48)");
            check(veyra::engine::LivePairLatency::kMargin100ns / 2 >= veyra::engine::LiveArrivalSmoother::kPairLead100ns,
                  "UltraLow LivePairLatency margin is not cancelled negative by LiveArrivalSmoother pair lead");
        }
        // 6. FgCostSettling ignores reduced-tier observations (#496).
        {
            veyra::engine::FgCostSettling settling;
            int64_t now = 10000000;
            check(!settling.observe(false, true, now, true, true),
                  "FgCostSettling ignores reduced-tier observations");
            check(settling.observe(false, true, now + 166667, true, false),
                  "FgCostSettling still treats first full-tier observation as warmup after reduced-tier groups");
        }
        // 7. FramePaceWindow retains real 750 ms freezes in 1% low (L4-3.1).
        {
            veyra::engine::FramePaceWindow pace;
            int64_t t = 1000000;
            for (int i = 0; i < 200; ++i) {
                pace.complete(t);
                t += (i == 100 || i == 150) ? 7500000 : 166667; // two 750 ms freezes (>1% of 200)
            }
            const auto low = pace.lowFps(t);
            check(low && *low < 2.0,
                  "FramePaceWindow retains 750 ms real freezes in 1% low instead of dropping >500 ms gaps");
        }
    }
    // =========================================================================
    // Permanent 60/120 Hz Frame Pacing & True Scanout Regression Suite (2026-12-04)
    // Protects AGENTS.md permanent invariants:
    //   A) 40-second fixed-refresh panel scanout simulation + same-clock phase sweep
    //   B) LockEarlyAllowance unit tests
    //   C) DisplayLockedPacing::eligible(...) boundary matrix
    //   D) veyra::gfx::ScanoutTelemetryTracker true DXGI scanout unit tests
    // =========================================================================
    {
        // A. 40-second Fixed-Refresh Panel Scanout Simulation (true scanout metrics are
        //    the hard gate; CPU Present() 1% low is printed for diagnostics only).
        using veyra::engine::DisplayLockedPacing;
        using veyra::engine::LockEarlyAllowance;
        struct PanelSimResult {
            unsigned refreshes = 0, shown = 0, repeats = 0, lostUnseen = 0, dropped = 0;
            double latencyMs = 0.0;
            double scanoutLow1Fps = 0.0;
            double presentLow1Fps = 0.0; // diagnostic only
            double maxAdvanceMs = 0.0;
        };
        const auto p99Fps = [](std::vector<double> intervals100ns) -> double {
            if (intervals100ns.empty()) return 0.0;
            std::sort(intervals100ns.begin(), intervals100ns.end());
            const size_t idx = std::min(intervals100ns.size() - 1,
                size_t(std::ceil(0.99 * double(intervals100ns.size()))) - 1);
            return intervals100ns[idx] > 0.0 ? (1e7 / intervals100ns[idx]) : 0.0;
        };
        const auto simulate = [&](double outputHz, double panelHz, unsigned perPair,
                                  unsigned lateEvery, bool lockOn, double phaseMs,
                                  double seconds) -> PanelSimResult {
            const double period = 1e7 / panelHz;
            const double latch = 5000.0; // 0.5 ms panel latch
            const int64_t v0 = 10000000;
            const double interval = 1e7 / outputHz;
            std::mt19937 rng(11);
            std::uniform_real_distribution<double> jitter(-4000.0, 4000.0); // +-0.4 ms
            DisplayLockedPacing pacer;
            DisplayLockedPacing::Grid grid{v0, period, latch};
            LockEarlyAllowance allowance;
            struct Frame {
                int64_t deadline = 0, flip = 0;
                bool generated = false, dropped = false;
            };
            const unsigned count = unsigned(seconds * outputHz);
            std::vector<Frame> frames;
            frames.reserve(count);
            std::vector<double> presentIntervals;
            presentIntervals.reserve(count);
            int64_t lastPresent = 0;
            double maxAdvanceMs = 0.0;

            for (unsigned i = 0; i < count; ++i) {
                Frame f;
                f.deadline = v0 + int64_t(std::llround(phaseMs * 10000.0)) + int64_t(std::llround(double(i) * interval));
                f.generated = (i % perPair) != 0;
                const bool late = lateEvery && (i % lateEvery == lateEvery - 1);
                // Realistic 2X/4X readiness: real frame ready 16 ms early, generated ready 1.5 ms early
                // (0.5 ms for injected late subframe); pre-blitted in 0.25 ms (1.5 ms when late).
                const int64_t ready = f.deadline - (late ? 5000 : (f.generated ? 15000 : 160000));
                const int64_t blitDone = ready + (late ? 15000 : 2500);
                int64_t present = 0;
                if (lockOn) {
                    const int64_t decideAt = std::max(ready, lastPresent);
                    const auto d = pacer.decide(
                        grid, f.deadline, decideAt, f.generated,
                        blitDone <= decideAt ? DisplayLockedPacing::kPreparedFlip100ns : DisplayLockedPacing::kUnpreparedFlip100ns,
                        allowance.value());
                    if (d.drop) {
                        f.dropped = true;
                        frames.push_back(f);
                        continue;
                    }
                    present = std::max({d.release, ready, lastPresent});
                    if (blitDone > present && present < d.latest) present = std::min(blitDone, d.latest);
                    present = std::max(present + int64_t(std::llround(jitter(rng))), lastPresent + 1);
                    pacer.presented(d, f.deadline, present, grid);
                    if (f.generated) allowance.observe(f.deadline - std::max(blitDone, present + 2500));
                    maxAdvanceMs = std::max(maxAdvanceMs, double(f.deadline - present) / 10000.0);
                } else {
                    present = std::max(f.deadline + int64_t(std::llround(jitter(rng))), std::max(ready, lastPresent + 1));
                }
                if (lastPresent > 0) presentIntervals.push_back(double(present - lastPresent));
                lastPresent = present;
                f.flip = std::max(present + 2500, blitDone);
                frames.push_back(f);
            }

            PanelSimResult r;
            r.maxAdvanceMs = maxAdvanceMs;
            r.presentLow1Fps = p99Fps(presentIntervals);
            int last = -1;
            std::vector<bool> seen(frames.size(), false);
            std::vector<double> scanoutIntervals;
            scanoutIntervals.reserve(size_t(seconds * panelHz));
            double lastShownV = -1.0;

            for (double v = double(v0) + period; v < double(frames.back().deadline); v += period) {
                int newest = last;
                for (size_t k = size_t(std::max(0, last + 1)); k < frames.size(); ++k) {
                    if (frames[k].dropped) continue;
                    if (double(frames[k].flip) <= v - latch) newest = int(k);
                    else break;
                }
                ++r.refreshes;
                if (newest > last) {
                    ++r.shown;
                    seen[size_t(newest)] = true;
                    r.latencyMs += (v - double(frames[size_t(newest)].deadline)) / 1e4;
                    if (lastShownV >= 0.0) scanoutIntervals.push_back(v - lastShownV);
                    lastShownV = v;
                } else if (last >= 0) {
                    ++r.repeats;
                }
                last = newest;
            }
            for (size_t k = 0; k + 2 < frames.size() && double(frames[k].deadline) < double(frames.back().deadline) - 3.0 * period; ++k) {
                if (frames[k].dropped) ++r.dropped;
                else if (!seen[k]) ++r.lostUnseen;
            }
            r.latencyMs /= double(std::max(1u, r.shown));
            r.scanoutLow1Fps = p99Fps(scanoutIntervals);
            return r;
        };

        struct SimCase {
            double outHz, panelHz;
            unsigned perPair, lateEvery;
            double phaseMs;
            const char* label;
        };
        const std::vector<SimCase> cases{
            {59.94, 60.0, 2, 0, 2.0, "2X 59.94 on 60 Hz"},
            {60.06, 60.0, 2, 0, 2.0, "2X 60.06 on 60 Hz"},
            {59.95, 60.0, 2, 0, 2.0, "2X 59.95 on 60 Hz"},
            {119.88, 120.0, 4, 0, 2.0, "4X 119.88 on 120 Hz clean"},
            {119.88, 120.0, 4, 4, 2.0, "4X 119.88 on 120 Hz late middle subframe"},
            {120.12, 120.0, 4, 4, 2.0, "4X 120.12 on 120 Hz late middle subframe"},
        };
        for (const auto& c : cases) {
            const auto off = simulate(c.outHz, c.panelHz, c.perPair, c.lateEvery, false, c.phaseMs, 40.0);
            const auto on = simulate(c.outHz, c.panelHz, c.perPair, c.lateEvery, true, c.phaseMs, 40.0);
            std::printf(
                "PANEL_SIM %s: OFF rep=%u lost=%u lat=%.2fms scanL1=%.1f (diag submitL1=%.1f) | "
                "ON rep=%u lost=%u drp=%u lat=%.2fms scanL1=%.1f maxAdv=%.2fms (diag submitL1=%.1f)\n",
                c.label, off.repeats, off.lostUnseen, off.latencyMs, off.scanoutLow1Fps, off.presentLow1Fps,
                on.repeats, on.lostUnseen, on.dropped, on.latencyMs, on.scanoutLow1Fps, on.maxAdvanceMs, on.presentLow1Fps);
            if (c.lateEvery == 0) {
                check(on.lostUnseen == 0, "PanelSim: DisplayLockedPacing has 0 unseen overwritten frames on clean fixed-refresh stream");
                if (c.outHz <= c.panelHz) {
                    check(on.dropped == 0 && on.repeats <= 6,
                          "PanelSim: DisplayLockedPacing has 0 drops and beat-only repeats when outputHz <= panelHz");
                } else {
                    // Faster-than-panel beat (e.g. 60.06 on 60 Hz) produces +2.4 mathematical excess frames in 40 s.
                    check(on.repeats + on.dropped <= 6,
                          "PanelSim: DisplayLockedPacing slips/drops only the mathematical beat excess when outputHz > panelHz");
                }
                const double minScanoutLow1 = c.panelHz >= 115.0 ? 110.0 : 55.0;
                check(on.scanoutLow1Fps >= minScanoutLow1,
                      "PanelSim: true panel scanout 1% low meets 60 Hz (>=55) / 120 Hz (>=110) hard threshold");
            } else {
                check(on.repeats + on.lostUnseen + on.dropped <= off.repeats + off.lostUnseen,
                      "PanelSim: 120 Hz late-subframe lock never loses more frames than deadline pacing");
            }
            check(on.latencyMs <= off.latencyMs + 1.0,
                  "PanelSim: DisplayLockedPacing adds at most 1.0 ms panel latency over deadline pacing");
            check(on.maxAdvanceMs <= 5.5,
                  "PanelSim: symmetric bounded release keeps max advance bounded without full-refresh early jump");
        }

        // Same-clock 60.00 Hz on 60 Hz sweeping initial phase across the full refresh cycle
        // including latch-boundary worst case (15.8 ms where unlocked pacing collapses to 30 fps 1% low).
        for (const double phaseMs : {0.0, 3.3, 6.7, 10.0, 13.3, 15.0, 15.8}) {
            const auto off = simulate(60.0, 60.0, 2, 0, false, phaseMs, 40.0);
            const auto on = simulate(60.0, 60.0, 2, 0, true, phaseMs, 40.0);
            std::printf(
                "PANEL_SIM 2X 60.00@60 phase=%.1fms: OFF rep=%u lost=%u lat=%.2fms scanL1=%.1f | "
                "ON rep=%u lost=%u drp=%u lat=%.2fms scanL1=%.1f maxAdv=%.2fms (diag submitL1=%.1f)\n",
                phaseMs, off.repeats, off.lostUnseen, off.latencyMs, off.scanoutLow1Fps,
                on.repeats, on.lostUnseen, on.dropped, on.latencyMs, on.scanoutLow1Fps, on.maxAdvanceMs, on.presentLow1Fps);
            check(on.lostUnseen == 0 && on.dropped == 0 && on.repeats <= 1,
                  "PanelSim: 60.00@60 Hz phase sweep has 0 unseen drops, 0 lock drops, <=1 repeat");
            check(on.scanoutLow1Fps >= 55.0,
                  "PanelSim: 60.00@60 Hz phase sweep maintains true scanout 1% low >= 55 fps");
            check(on.latencyMs <= off.latencyMs + 1.0,
                  "PanelSim: 60.00@60 Hz phase sweep adds <= 1.0 ms panel latency");
            check(on.maxAdvanceMs <= 5.5,
                  "PanelSim: 60.00@60 Hz phase sweep keeps max advance bounded");
            if (std::abs(phaseMs - 15.8) < 0.05) {
                check(off.lostUnseen > 100 && off.scanoutLow1Fps < 40.0,
                      "PanelSim: latch-boundary phase 15.8 ms proves unlocked pacing reproduces 30 fps scanout collapse");
            }
        }
    }
    {
        // B. LockEarlyAllowance unit tests.
        using veyra::engine::DisplayLockedPacing;
        using veyra::engine::LockEarlyAllowance;
        LockEarlyAllowance allow;
        check(allow.value() == 0, "LockEarlyAllowance starts at 0");
        for (size_t i = 0; i < LockEarlyAllowance::kMinSamples - 1; ++i) allow.observe(8000);
        check(allow.value() == 0, "LockEarlyAllowance stays 0 before kMinSamples (30) observations");
        allow.observe(8000);
        check(allow.value() == 8000 - LockEarlyAllowance::kMargin100ns,
              "LockEarlyAllowance updates on kMinSamples to slack minus kMargin100ns");

        // Clamping to kEarlyBand100ns (1.0 ms).
        for (int i = 0; i < 120; ++i) allow.observe(25000);
        check(allow.value() == DisplayLockedPacing::kEarlyBand100ns,
              "LockEarlyAllowance clamps learned allowance to kEarlyBand100ns");

        // 5th-percentile selection and hysteresis suppression of sub-kStep100ns chatter.
        allow.reset();
        check(allow.value() == 0, "LockEarlyAllowance::reset restores 0");
        for (int i = 0; i < 10; ++i) allow.observe(9000);
        check(allow.value() == 0, "LockEarlyAllowance::reset clears sample count below kMinSamples");
        allow.reset();
        for (int i = 0; i < 113; ++i) allow.observe(9000);
        for (int i = 0; i < 7; ++i) allow.observe(5000); // 7/120 > 5% -> 5th-pct index (6) == 5000
        check(allow.value() == 3000, "LockEarlyAllowance learns 5th-percentile slack minus kMargin100ns");
        for (int i = 0; i < 120; ++i) allow.observe(5500); // target=3500 (+500 < kStep100ns=1000)
        check(allow.value() == 3000, "LockEarlyAllowance hysteresis suppresses upward sub-step chatter");
        for (int i = 0; i < 120; ++i) allow.observe(4500); // target=2500 (-500 > -kStep100ns)
        check(allow.value() == 3000, "LockEarlyAllowance hysteresis suppresses downward sub-step chatter");
        for (int i = 0; i < 120; ++i) allow.observe(6200); // target=4200 (+1200 >= kStep100ns)
        check(allow.value() == 4200, "LockEarlyAllowance steps once delta reaches kStep100ns");

        // Clean drop to 0 when slack vanishes.
        for (int i = 0; i < 120; ++i) allow.observe(1000); // target = clamp(-1000, 0, ...) = 0
        check(allow.value() == 0, "LockEarlyAllowance drops cleanly to 0 when generated slack vanishes");
    }
    {
        using veyra::engine::DisplayLockedPacing;
        // Replay observed fixed-60 timings where an on-time flip was predicted one refresh late.
        constexpr int64_t vblank=10'000'000, period=166'673;
        constexpr int64_t firstOriginalDue=vblank+135'197, nextGeneratedDue=vblank+303'376;
        constexpr int64_t nextOriginalDue=vblank+469'632;
        const DisplayLockedPacing::Grid grid{vblank,double(period),15'000.0};
        DisplayLockedPacing lock;
        for(int i=-6;i<0;++i){
            const auto due=vblank+i*period-47'786;
            const auto preceding=lock.decide(grid,due,due-10'000,false,3'500,0,0,1.0);
            lock.presented(preceding,due,preceding.release+3'500,grid);
        }
        const auto generated=lock.decide(grid,vblank-47'786,vblank-20'748,true,10'000,0,firstOriginalDue,1.0);
        lock.presented(generated,vblank-47'786,vblank-9'868,grid);
        const auto decideOriginal=[&](const auto& state){
            return state.decide(grid,firstOriginalDue,vblank+50'000,false,3'500,0,0,1.0);
        };
        check(generated.target==vblank&&!generated.drop&&decideOriginal(lock).target==vblank+2*period,
              "Conservative flip estimate reproduces the unused refresh before a ready original");
        check(!lock.confirmPreviousVblank(0,grid)&&lock.scanoutReviewTime()==vblank+50'000,
              "Unavailable scanout leaves a bounded review and the original prediction");
        auto genuineMiss=lock;
        check(!genuineMiss.confirmPreviousVblank(vblank+period,grid)&&
            decideOriginal(genuineMiss).target==vblank+2*period&&!genuineMiss.awaitingScanoutConfirmation(),
            "An observed late flip keeps the occupied slot reserved");
        check(lock.confirmPreviousVblank(vblank,grid)&&!lock.awaitingScanoutConfirmation(),
              "An observed on-time flip resolves the predicted miss");
        const auto original=decideOriginal(lock);
        lock.presented(original,firstOriginalDue,original.release+12'000,grid);
        const auto nextGenerated=lock.decide(grid,nextGeneratedDue,vblank+294'607,true,10'000,0,nextOriginalDue,1.0);
        const auto nextGeneratedCall=std::max(nextGenerated.release,vblank+294'607);
        lock.presented(nextGenerated,nextGeneratedDue,nextGeneratedCall+10'000,grid);
        const auto nextOriginal=lock.decide(grid,nextOriginalDue,vblank+294'607,false,3'500,0,0,1.0);
        check(original.target==vblank+period&&nextGenerated.target==vblank+2*period&&!nextGenerated.drop&&
            nextOriginal.target==vblank+3*period,"Confirmed flip restores the original and following generated slots without moving the next original");
    }
    {
        // C. DisplayLockedPacing::eligible(...) boundary matrix tests.
        using veyra::engine::DisplayLockedPacing;
        auto makeValid = [](double refreshHz, double sourceFps, unsigned batchCount) {
            DisplayLockedPacing::EligibilityInput in;
            in.appFg = true;
            in.liveStream = true;
            in.timelinePaced = true;
            in.pairFgHeld = false;
            in.disabled = false;
            in.hasLease = true;
            in.batchCount = batchCount;
            in.automaticSync = true;
            in.customOutputRate = false;
            in.providerOwnedPresentation = false;
            in.vrrSync = false;
            in.driverVrr = false;
            in.virtualGrid = false;
            in.gridMeasured = true;
            in.now100ns = 20000000;
            in.lastVblank100ns = 19900000;
            in.period100ns = 1e7 / refreshHz;
            in.nominalPeriod100ns = 1e7 / refreshHz;
            in.latch100ns = 15000.0; // 1.5 ms
            in.sourceIntervalMs = 1000.0 / sourceFps;
            return in;
        };

        // Positive valid fixed-refresh cases.
        check(DisplayLockedPacing::eligible(makeValid(60.0, 30.0, 2)),
              "DisplayLockedPacing::eligible accepts 60 Hz 2X (30->60 fps)");
        check(DisplayLockedPacing::eligible(makeValid(120.0, 30.0, 4)),
              "DisplayLockedPacing::eligible accepts 120 Hz 4X (30->120 fps)");
        check(DisplayLockedPacing::eligible(makeValid(120.0, 60.0, 2)),
              "DisplayLockedPacing::eligible accepts 120 Hz 2X (60->120 fps)");
        check(DisplayLockedPacing::eligible(makeValid(144.0, 30.0, 2)),
              "DisplayLockedPacing::eligible accepts 144 Hz 2X (30->60 fps, ratio 2.4 <= 2.6)");

        // High-refresh rejection (240 Hz & 320 Hz must NEVER enable lock).
        check(!DisplayLockedPacing::eligible(makeValid(240.0, 30.0, 2)),
              "DisplayLockedPacing::eligible rejects 240 Hz 2X");
        check(!DisplayLockedPacing::eligible(makeValid(240.0, 60.0, 4)),
              "DisplayLockedPacing::eligible rejects 240 Hz 4X (period < 5.5 ms & runway < 3 ms)");
        check(!DisplayLockedPacing::eligible(makeValid(320.0, 30.0, 2)),
              "DisplayLockedPacing::eligible rejects 320 Hz 2X");
        check(!DisplayLockedPacing::eligible(makeValid(320.0, 60.0, 4)),
              "DisplayLockedPacing::eligible rejects 320 Hz 4X");

        // Single-variable negative gate checks from valid 60 Hz baseline.
        { auto in = makeValid(60.0, 30.0, 2); in.vrrSync = true; check(!DisplayLockedPacing::eligible(in), "eligible rejects vrrSync"); }
        { auto in = makeValid(60.0, 30.0, 2); in.driverVrr = true; check(!DisplayLockedPacing::eligible(in), "eligible rejects driverVrr"); }
        { auto in = makeValid(60.0, 30.0, 2); in.automaticSync = false; check(!DisplayLockedPacing::eligible(in), "eligible rejects VSync/Tearing (!automaticSync)"); }
        { auto in = makeValid(60.0, 30.0, 2); in.customOutputRate = true; check(!DisplayLockedPacing::eligible(in), "eligible rejects customOutputRate"); }
        { auto in = makeValid(60.0, 30.0, 2); in.providerOwnedPresentation = true; check(!DisplayLockedPacing::eligible(in), "eligible rejects providerOwnedPresentation (XeSS)"); }
        { auto in = makeValid(60.0, 30.0, 2); in.batchCount = 1; check(!DisplayLockedPacing::eligible(in), "eligible rejects non-FG batchCount <= 1"); }
        { auto in = makeValid(60.0, 30.0, 2); in.appFg = false; check(!DisplayLockedPacing::eligible(in), "eligible rejects !appFg"); }
        { auto in = makeValid(60.0, 30.0, 2); in.pairFgHeld = true; check(!DisplayLockedPacing::eligible(in), "eligible rejects pairFgHeld fallback"); }
        { auto in = makeValid(60.0, 30.0, 2); in.liveStream = false; check(!DisplayLockedPacing::eligible(in), "eligible rejects non-live file stream"); }
        { auto in = makeValid(60.0, 30.0, 2); in.timelinePaced = false; check(!DisplayLockedPacing::eligible(in), "eligible rejects unpaced timeline"); }
        { auto in = makeValid(60.0, 30.0, 2); in.hasLease = false; check(!DisplayLockedPacing::eligible(in), "eligible rejects missing lease"); }
        { auto in = makeValid(60.0, 30.0, 2); in.disabled = true; check(!DisplayLockedPacing::eligible(in), "eligible rejects disabled switch"); }
        {
            auto in = makeValid(60.0, 30.0, 2);
            in.lastVblank100ns = in.now100ns - 10000000; // exactly 1.0 s stale
            check(!DisplayLockedPacing::eligible(in), "eligible rejects stale vblank >= 1 s old");
        }
        {
            auto in = makeValid(60.0, 30.0, 2);
            in.gridMeasured = false;
            in.virtualGrid = false;
            check(!DisplayLockedPacing::eligible(in), "eligible rejects unmeasured non-virtual grid");
            in.virtualGrid = true;
            check(DisplayLockedPacing::eligible(in), "eligible accepts virtualGrid without physical gridMeasured");
        }
        {
            auto in = makeValid(60.0, 30.0, 2);
            in.period100ns = in.nominalPeriod100ns * 1.025; // +2.5% > 2%
            check(!DisplayLockedPacing::eligible(in), "eligible rejects period deviating > +2% from nominal");
            in.period100ns = in.nominalPeriod100ns * 0.975; // -2.5% > 2%
            check(!DisplayLockedPacing::eligible(in), "eligible rejects period deviating > -2% from nominal");
            in.period100ns = in.nominalPeriod100ns * 1.015; // +1.5% <= 2%
            check(DisplayLockedPacing::eligible(in), "eligible accepts period within +-2% of nominal");
        }
        {
            // Period >= 5.5 ms and ratio == 1.0, but large latch shrinks runway below 3.0 ms.
            auto in = makeValid(60.0, 30.0, 2);
            in.period100ns = 60000.0;
            in.nominalPeriod100ns = 60000.0;
            in.latch100ns = 25000.0; // runway = 60000 - 25000 - 6500 = 28500 < 30000
            in.sourceIntervalMs = 12.0; // 12 ms / 2 = 6 ms -> ratio = 1.0
            check(!DisplayLockedPacing::eligible(in), "eligible rejects runway < 3.0 ms");
        }
        {
            // Ratio out of [0.9, 2.6] bounds.
            auto inTooFast = makeValid(60.0, 35.0, 2); // 70 fps on 60 Hz -> ratio = 0.857 < 0.9
            check(!DisplayLockedPacing::eligible(inTooFast), "eligible rejects output ratio < 0.9");
            auto inTooSlow = makeValid(165.0, 30.0, 2); // 60 fps on 165 Hz -> ratio = 2.75 > 2.6
            check(!DisplayLockedPacing::eligible(inTooSlow), "eligible rejects output ratio > 2.6");
        }
    }
    {
        // D. veyra::gfx::ScanoutTelemetryTracker unit tests.
        using veyra::gfx::ScanoutSampleInput;
        using veyra::gfx::ScanoutTelemetryTracker;
        constexpr double kQpcFreq = 10000000.0;
        constexpr double kPeriod60 = kQpcFreq / 60.0;
        const auto makeSample = [](uint32_t p, uint32_t pr, uint32_t sr, int64_t qpc, double periodQpc, bool vrr,
                                   int64_t observedQpc = 0) {
            ScanoutSampleInput s;
            s.presentCount = p;
            s.presentRefreshCount = pr;
            s.syncRefreshCount = sr;
            s.syncQpc = qpc;
            s.periodQpc = periodQpc;
            s.vrrActive = vrr;
            s.observedQpc = observedQpc;
            return s;
        };

        // 1. Clean 60 Hz stream (sub-vblank polled 4x per refresh for 10.5 s).
        {
            ScanoutTelemetryTracker tracker(kQpcFreq);
            const int64_t baseQpc = 10000000;
            int64_t lastQpc = baseQpc;
            for (uint32_t i = 1; i <= 630; ++i) {
                const int64_t vblankQpc = baseQpc + int64_t(std::llround(double(i) * kPeriod60));
                for (int sub = 0; sub < 4; ++sub) {
                    tracker.observe(makeSample(i, i, i, vblankQpc, kPeriod60, false));
                }
                lastQpc = vblankQpc;
            }
            const auto snap = tracker.snapshot(lastQpc, true, 2);
            check(snap.supported && snap.fixedRefreshSlotCounters && !snap.composed && snap.compositionMode == 2,
                  "ScanoutTelemetryTracker clean 60 Hz reports supported independent scanout");
            check(std::abs(snap.fps - 60.0) < 0.5 && snap.low1Fps && std::abs(*snap.low1Fps - 60.0) < 0.5,
                  "ScanoutTelemetryTracker clean 60 Hz reports ~60.0 fps and ~60.0 fps 1% low");
            check(snap.dropsTotal == 0 && snap.repeatsTotal == 0 && snap.displayedTotal == 629,
                  "ScanoutTelemetryTracker clean 60 Hz reports 0 drops, 0 repeats, exact displayedTotal");

            // Inactive (Tearing / XeSS) & composed mode checks.
            const auto inactive = tracker.snapshot(lastQpc, false, 2);
            check(!inactive.supported && !inactive.fixedRefreshSlotCounters && !inactive.low1Fps.has_value(),
                  "ScanoutTelemetryTracker inactive (Tearing/XeSS) reports supported=false and empty low1Fps");
            const auto composed = tracker.snapshot(lastQpc, true, 0);
            check(composed.supported && composed.composed && composed.compositionMode == 0,
                  "ScanoutTelemetryTracker flags compositionMode==0 as composed");
        }

        // 2. 59.94@60 Hz with 1 or 2 clean repeats (dR=2, dP=1) in 10 s: 0 drops,
        //    industry-standard slowest-1% average reacts smoothly (60 -> ~51.4 -> ~45.0 fps)
        //    instead of snapping strictly between 60.0 and 30.0.
        {
            ScanoutTelemetryTracker tracker(kQpcFreq);
            const int64_t baseQpc = 20000000;
            uint32_t p = 0, r = 0;
            int64_t lastQpc = baseQpc;
            for (int step = 0; step < 600; ++step) {
                if (step == 300) {
                    // Intermediate poll sees refresh r+1 still displaying p (confirmed repeat).
                    ++r;
                    const int64_t qpcRep = baseQpc + int64_t(std::llround(double(r) * kPeriod60));
                    tracker.observe(makeSample(p, r - 1, r, qpcRep, kPeriod60, false));
                }
                ++p;
                ++r;
                lastQpc = baseQpc + int64_t(std::llround(double(r) * kPeriod60));
                tracker.observe(makeSample(p, r, r, lastQpc, kPeriod60, false));
            }
            const auto snap = tracker.snapshot(lastQpc, true, 2);
            check(snap.supported && snap.dropsTotal == 0 && snap.repeatsTotal == 1,
                  "ScanoutTelemetryTracker 59.94@60 single clean beat repeat records 0 drops and 1 repeat");
            // 1 repeat (33.33 ms) + 5 normal (16.67 ms) -> avg 19.44 ms -> ~51.43 fps.
            check(snap.low1Fps && std::abs(*snap.low1Fps - 51.43) < 0.7,
                  "ScanoutTelemetryTracker slowest-1% avg reacts smoothly to 1 repeat in 10 s (~51.4 fps)");

            // Inject a second repeat inside the same 10 s window -> 2 repeats + 4 normal -> ~45.0 fps.
            ++r;
            tracker.observe(makeSample(p, r - 1, r, baseQpc + int64_t(std::llround(double(r) * kPeriod60)), kPeriod60, false));
            ++p;
            ++r;
            lastQpc = baseQpc + int64_t(std::llround(double(r) * kPeriod60));
            tracker.observe(makeSample(p, r, r, lastQpc, kPeriod60, false));
            const auto snap2 = tracker.snapshot(lastQpc, true, 2);
            check(snap2.supported && snap2.dropsTotal == 0 && snap2.repeatsTotal == 2,
                  "ScanoutTelemetryTracker 2 clean repeats in 10 s records 0 drops and 2 repeats");
            check(snap2.low1Fps && std::abs(*snap2.low1Fps - 45.0) < 0.7,
                  "ScanoutTelemetryTracker slowest-1% avg smoothly drops to ~45.0 fps on 2 repeats in 10 s");
        }

        // 3. DF 12-02 regression pattern: dP=2, dR=2 with intermediate poll seeing syncRefresh=R+1
        //    still displaying prevPresent -> confirmedRepeats=1, dropsTotal+=1, repeatsTotal+=1, low1Fps=30.0!
        {
            ScanoutTelemetryTracker tracker(kQpcFreq);
            const int64_t baseQpc = 30000000;
            uint32_t p = 1, r = 1;
            int64_t lastQpc = baseQpc + int64_t(std::llround(kPeriod60));
            tracker.observe(makeSample(p, r, r, lastQpc, kPeriod60, false));
            uint64_t expectedEvents = 0;
            for (int iter = 1; iter <= 580; ++iter) {
                if (iter % 29 == 0) {
                    // Refresh r+1 still shows old present p (confirmed repeat); next frame missed latch
                    // and was overwritten by p+2 before refresh r+2.
                    const int64_t qpcRep = baseQpc + int64_t(std::llround(double(r + 1) * kPeriod60));
                    tracker.observe(makeSample(p, r, r + 1, qpcRep, kPeriod60, false));
                    p += 2;
                    r += 2;
                    lastQpc = baseQpc + int64_t(std::llround(double(r) * kPeriod60));
                    tracker.observe(makeSample(p, r, r, lastQpc, kPeriod60, false));
                    ++expectedEvents;
                } else {
                    ++p;
                    ++r;
                    lastQpc = baseQpc + int64_t(std::llround(double(r) * kPeriod60));
                    tracker.observe(makeSample(p, r, r, lastQpc, kPeriod60, false));
                }
            }
            const auto snap = tracker.snapshot(lastQpc, true, 2);
            check(snap.supported && snap.dropsTotal == expectedEvents && snap.repeatsTotal == expectedEvents,
                  "ScanoutTelemetryTracker DF 12-02 (dP=2, dR=2 + confirmed repeat) counts exact drops and repeats");
            check(snap.low1Fps && std::abs(*snap.low1Fps - 30.0) < 0.5,
                  "ScanoutTelemetryTracker DF 12-02 repeat+drop oscillation pulls true scanout 1% low down to 30.0 fps");
        }

        // 4. VRR sync timestamps can be earlier than the submitted flips.
        //    Displayed IDs still provide a 200 ms low from their observations.
        {
            ScanoutTelemetryTracker tracker(kQpcFreq);
            constexpr double kPeriod75 = kQpcFreq / 75.0;
            int64_t qpc = 40000000;
            uint32_t p = 1, r = 1;
            for (int i = 0; i < 200; ++i) {
                tracker.observe(makeSample(p, r, r, qpc-(i%2?90000:1000), kPeriod75, true, qpc));
                ++p; ++r;
                qpc += int64_t(std::llround(kPeriod75));
            }
            const auto beforeDelayed = tracker.snapshot(qpc, true, 2);
            check(beforeDelayed.supported && !beforeDelayed.fixedRefreshSlotCounters && !beforeDelayed.low1Fps &&
                       beforeDelayed.displayedTotal == 200 && std::abs(beforeDelayed.fps - 75.0) < 1.0 &&
                      beforeDelayed.displayLow1Fps && std::abs(*beforeDelayed.displayLow1Fps - 75.0) < 1.0,
                  "VRR reports the displayed-ID rate without dating a flip from the driver sync clock");

            // A missed observation names only the newest ID. Retain the earlier timing history.
            for (int i = 0; i < 4; ++i) {
                p += 3; r += 3;
                qpc += 400000; // 40 ms
                tracker.observe(makeSample(p, r, r + 2, qpc, kPeriod75, true, qpc));
            }
            // Next exact VRR sync advances past the previously observed syncRefresh (r + 2).
            r += 2;
            for (int i = 0; i < 50; ++i) {
                ++p; ++r;
                qpc += int64_t(std::llround(kPeriod75));
                tracker.observe(makeSample(p, r, r, qpc, kPeriod75, true, qpc));
            }
            const auto afterDelayed = tracker.snapshot(qpc, true, 2);
            check(afterDelayed.supported && !afterDelayed.fixedRefreshSlotCounters &&
                       afterDelayed.displayedTotal == 254 && !afterDelayed.dropsTotal && !afterDelayed.repeatsTotal &&
                       !afterDelayed.low1Fps && afterDelayed.displayLow1Fps &&
                      std::abs(*afterDelayed.displayLow1Fps - 75.0) < 1.0,
                  "VRR delayed polls break continuity without fabricating 25 fps spikes or wiping history");
        }

        // Real DXGI observations from G-SYNC: three consecutive IDs share both refresh counters and SyncQpc.
        {
            ScanoutTelemetryTracker tracker(kQpcFreq);
            constexpr uint32_t refresh = 5990278;
            constexpr int64_t syncQpc = 3401009846579;
            tracker.observe(makeSample(3626, refresh, refresh, syncQpc, kPeriod60, true, 3401009949502));
            tracker.observe(makeSample(3627, refresh, refresh, syncQpc, kPeriod60, true, 3401010115891));
            tracker.observe(makeSample(3627, refresh, refresh, syncQpc, kPeriod60, true, 3401010264819));
            constexpr int64_t lastVrrPoll = 3401010275112;
            tracker.observe(makeSample(3628, refresh, refresh, syncQpc, kPeriod60, true, lastVrrPoll));
            const auto vrr = tracker.snapshot(lastVrrPoll, true, 2);
            check(vrr.supported && !vrr.fixedRefreshSlotCounters && vrr.displayedTotal == 3 &&
                       !vrr.dropsTotal && !vrr.repeatsTotal,
                  "VRR counts each observed ID once when the driver reports the same refresh and sync time");

            tracker.observe(makeSample(3628, refresh + 2, refresh + 2, lastVrrPoll + 2000, kPeriod60, false));
            tracker.observe(makeSample(3629, refresh + 3, refresh + 3, lastVrrPoll + 168673, kPeriod60, false));
            const auto fixed = tracker.snapshot(lastVrrPoll + 168673, true, 2);
            check(fixed.fixedRefreshSlotCounters && fixed.displayedTotal == 4 && !fixed.dropsTotal && !fixed.repeatsTotal,
                  "The same ID through a VRR-to-fixed transition starts a fresh refresh baseline");
            tracker.observe(makeSample(3629, refresh + 3, refresh + 3, lastVrrPoll + 168673, kPeriod60, true,
                                       lastVrrPoll + 169673));
            const auto returnedToVrr = tracker.snapshot(lastVrrPoll + 169673, true, 2);
            check(!returnedToVrr.fixedRefreshSlotCounters && returnedToVrr.displayedTotal == 4,
                  "Switching to VRR on the same ID does not count it twice");
        }

        // 5. observeDisjoint() and > 2 s idle gap avoid fabricating bogus intervals.
        {
            ScanoutTelemetryTracker tracker(kQpcFreq);
            int64_t qpc = 50000000;
            uint32_t p = 1, r = 1;
            for (int i = 0; i < 150; ++i) {
                tracker.observe(makeSample(p, r, r, qpc, kPeriod60, false));
                ++p; ++r;
                qpc += int64_t(std::llround(kPeriod60));
            }
            tracker.observeDisjoint(qpc);
            qpc += 4000000; // 400 ms disjoint jump (swapchain resize / focus switch)
            p += 5; r += 24;
            for (int i = 0; i < 60; ++i) {
                tracker.observe(makeSample(p, r, r, qpc, kPeriod60, false));
                ++p; ++r;
                qpc += int64_t(std::llround(kPeriod60));
            }
            const auto afterDisjoint = tracker.snapshot(qpc, true, 2);
            check(afterDisjoint.supported && afterDisjoint.low1Fps && std::abs(*afterDisjoint.low1Fps - 60.0) < 0.5,
                  "ScanoutTelemetryTracker::observeDisjoint avoids fabricating cross-disjoint interval spikes");

            // > 2.0 s idle / pause gap resets pace & rate cleanly without fake drops/repeats.
            qpc += 30000000; // 3.0 s idle gap
            p += 1; r += 180;
            const uint64_t dropsBeforeIdle = afterDisjoint.dropsTotal;
            const uint64_t repeatsBeforeIdle = afterDisjoint.repeatsTotal;
            for (int i = 0; i < 120; ++i) {
                tracker.observe(makeSample(p, r, r, qpc, kPeriod60, false));
                ++p; ++r;
                qpc += int64_t(std::llround(kPeriod60));
            }
            const auto afterIdle = tracker.snapshot(qpc, true, 2);
            check(afterIdle.supported && afterIdle.dropsTotal == dropsBeforeIdle && afterIdle.repeatsTotal == repeatsBeforeIdle,
                  "ScanoutTelemetryTracker >2 s idle gap does not fabricate fake drops or repeats");
            check(afterIdle.low1Fps && std::abs(*afterIdle.low1Fps - 60.0) < 0.5,
                  "ScanoutTelemetryTracker >2 s idle gap avoids fabricating 3 s freeze and recovers ~60.0 fps 1% low");
        }

        // 6. multiRepeatsTotal counts fixed-refresh gaps with dr >= 3 && dp >= 1, ignoring dr <= 2 and VRR.
        {
            ScanoutTelemetryTracker fixedTracker(kQpcFreq);
            int64_t qpc = 60000000;
            uint32_t p = 1, r = 1;
            fixedTracker.observe(makeSample(p, r, r, qpc, kPeriod60, false));
            // Normal 1-refresh step (dr=1, dp=1) -> must NOT increment multiRepeatsTotal.
            ++p; ++r; qpc += int64_t(std::llround(kPeriod60));
            fixedTracker.observe(makeSample(p, r, r, qpc, kPeriod60, false));
            // Single clean repeat (dr=2, dp=1) -> must NOT increment multiRepeatsTotal.
            ++p; r += 2; qpc += int64_t(std::llround(2.0 * kPeriod60));
            fixedTracker.observe(makeSample(p, r, r, qpc, kPeriod60, false));
            check(fixedTracker.snapshot(qpc, true, 2).multiRepeatsTotal == 0,
                  "ScanoutTelemetryTracker multiRepeatsTotal stays 0 for dr==1 and dr==2");
            // Multi-refresh stalls (dr=3, dp=1 and dr=4, dp=1) on fixed-refresh -> increments twice.
            ++p; r += 3; qpc += int64_t(std::llround(3.0 * kPeriod60));
            fixedTracker.observe(makeSample(p, r, r, qpc, kPeriod60, false));
            ++p; r += 4; qpc += int64_t(std::llround(4.0 * kPeriod60));
            fixedTracker.observe(makeSample(p, r, r, qpc, kPeriod60, false));
            check(fixedTracker.snapshot(qpc, true, 2).multiRepeatsTotal == 2,
                  "ScanoutTelemetryTracker multiRepeatsTotal increments for fixed-refresh dr>=3 && dp>=1");
            fixedTracker.reset(qpc);
            check(fixedTracker.snapshot(qpc, true, 2).multiRepeatsTotal == 0,
                  "ScanoutTelemetryTracker::reset clears multiRepeatsTotal");

            // VRR active: dr >= 3 && dp >= 1 must NEVER increment multiRepeatsTotal.
            ScanoutTelemetryTracker vrrTracker(kQpcFreq);
            int64_t vqpc = 70000000;
            uint32_t vp = 1, vr = 1;
            vrrTracker.observe(makeSample(vp, vr, vr, vqpc, kPeriod60, true, vqpc));
            ++vp; vr += 3; vqpc += int64_t(std::llround(3.0 * kPeriod60));
            vrrTracker.observe(makeSample(vp, vr, vr, vqpc, kPeriod60, true, vqpc));
            ++vp; vr += 5; vqpc += int64_t(std::llround(5.0 * kPeriod60));
            vrrTracker.observe(makeSample(vp, vr, vr, vqpc, kPeriod60, true, vqpc));
            const auto vrr = vrrTracker.snapshot(vqpc, true, 2);
            check(vrr.supported && !vrr.fixedRefreshSlotCounters && vrr.multiRepeatsTotal == 0,
                  "ScanoutTelemetryTracker multiRepeatsTotal stays 0 when VRR is active");
        }

        // 7. Monitor-agnostic 200 ms DXGI time-window 1% low (`displayLow1Fps`) vs raw (`low1Fps`):
        //    scales cleanly across 30-240+ fps and 60/75/120/144/165/320 Hz monitors (eliminating
        //    non-integer pulldown & phase-shift cliffs like 90@120 -> 68 fps, 60@144 -> 48 fps,
        //    150@320 -> 106 fps) while faithfully catching genuine sustained dips, freezes & DF 30 fps.
        {
            const auto runPattern = [&](double refreshHz, const std::vector<uint32_t>& refreshSteps, int repeatCycles) {
                ScanoutTelemetryTracker tracker(kQpcFreq);
                const double period = kQpcFreq / refreshHz;
                int64_t baseQpc = 80000000;
                uint32_t p = 1, r = 1;
                int64_t lastQpc = baseQpc + int64_t(std::llround(period));
                tracker.observe(makeSample(p, r, r, lastQpc, period, false));
                for (int c = 0; c < repeatCycles; ++c) {
                    for (uint32_t dr : refreshSteps) {
                        ++p;
                        r += dr;
                        lastQpc = baseQpc + int64_t(std::llround(double(r) * period));
                        tracker.observe(makeSample(p, r, r, lastQpc, period, false));
                    }
                }
                return tracker.snapshot(lastQpc, true, 2);
            };
            const auto runJitteredStream = [&](double refreshHz, double outHz, double jitterMs) {
                ScanoutTelemetryTracker tracker(kQpcFreq);
                const double period = kQpcFreq / refreshHz;
                const double step = kQpcFreq / outHz;
                std::mt19937 rng(123);
                std::uniform_real_distribution<double> jit(-jitterMs * 10000.0, jitterMs * 10000.0);
                int64_t baseQpc = 90000000;
                uint32_t p = 1, lastV = 0;
                int64_t lastQpc = baseQpc;
                const int total = int(15.0 * outHz);
                for (int i = 0; i < total; ++i) {
                    const double t = double(i) * step + jit(rng);
                    uint32_t v = uint32_t(std::max<int64_t>(int64_t(lastV) + 1, int64_t(std::ceil(t / period))));
                    lastQpc = baseQpc + int64_t(std::llround(double(v) * period));
                    tracker.observe(makeSample(p, v, v, lastQpc, period, false));
                    ++p;
                    lastV = v;
                }
                return tracker.snapshot(lastQpc, true, 2);
            };

            // Non-integer pulldown & high-refresh jittered streams stay close to true output FPS:
            const auto s60_144 = runJitteredStream(144.0, 59.94, 0.6);
            check(s60_144.low1Fps && *s60_144.low1Fps < 50.0 &&
                  s60_144.displayLow1Fps && *s60_144.displayLow1Fps >= 57.5,
                  "ScanoutTelemetryTracker 60@144 Hz pulldown: raw <50 fps, displayLow1Fps >=57.5 fps");

            const auto s60_75 = runJitteredStream(75.0, 59.94, 0.6);
            check(s60_75.low1Fps && *s60_75.low1Fps < 40.0 &&
                  s60_75.displayLow1Fps && *s60_75.displayLow1Fps >= 55.0,
                  "ScanoutTelemetryTracker 60@75 Hz pulldown: raw <40 fps, displayLow1Fps >=55.0 fps");

            // 90@120 Hz (3X on 120 Hz with real +-0.6 ms jitter & 2.78 s phase shifts):
            // raw=60 fps, fixed-4-frame dropped to ~68.6 fps, 200 ms time window stays >=85 fps!
            const auto s90_120 = runJitteredStream(120.0, 89.91, 0.6);
            check(s90_120.low1Fps && *s90_120.low1Fps < 62.0 &&
                  s90_120.displayLow1Fps && *s90_120.displayLow1Fps >= 85.0,
                  "ScanoutTelemetryTracker 90@120 Hz 3X pulldown: raw ~60 fps, displayLow1Fps >=85.0 fps (fixes 68 fps drop)");

            const auto s120_144 = runJitteredStream(144.0, 119.88, 0.6);
            check(s120_144.low1Fps && *s120_144.low1Fps < 75.0 &&
                  s120_144.displayLow1Fps && *s120_144.displayLow1Fps >= 115.0,
                  "ScanoutTelemetryTracker 120@144 Hz pulldown: raw ~72 fps, displayLow1Fps >=115.0 fps");

            const auto s120_165 = runJitteredStream(165.0, 119.88, 0.6);
            check(s120_165.low1Fps && *s120_165.low1Fps < 85.0 &&
                  s120_165.displayLow1Fps && *s120_165.displayLow1Fps >= 113.0,
                  "ScanoutTelemetryTracker 120@165 Hz pulldown: raw ~82.5 fps, displayLow1Fps >=113.0 fps");

            const auto s150_320 = runJitteredStream(320.0, 149.85, 0.6);
            check(s150_320.displayLow1Fps && *s150_320.displayLow1Fps >= 145.0,
                  "ScanoutTelemetryTracker 150@320 Hz 5X pulldown: displayLow1Fps >=145.0 fps");

            const auto s240_320 = runJitteredStream(320.0, 239.76, 0.6);
            check(s240_320.displayLow1Fps && *s240_320.displayLow1Fps >= 232.0,
                  "ScanoutTelemetryTracker 240@320 Hz pulldown: displayLow1Fps >=232.0 fps");

            // Genuine sustained DF 12-02 30 fps stutter on 60 Hz STILL drops displayLow1Fps to 30.0 fps!
            const auto sDfSevere = runPattern(60.0, {2}, 320);
            check(sDfSevere.low1Fps && std::abs(*sDfSevere.low1Fps - 30.0) < 0.5 &&
                  sDfSevere.displayLow1Fps && std::abs(*sDfSevere.displayLow1Fps - 30.0) < 0.5,
                  "ScanoutTelemetryTracker sustained 30 fps stutter drops both raw and displayLow1Fps to 30.0 fps");

            // Genuine 0.5 s real stutter on 120@120 Hz STILL drops displayLow1Fps to 60.0 fps,
            // and a 200 ms freeze on 60@60 Hz drops sharply below 15 fps!
            {
                std::vector<uint32_t> burst(1200, 1);
                for (size_t i = 900; i < 930; ++i) burst[i] = 2; // 0.5 s real 60 fps stutter
                const auto sRealBurst = runPattern(120.0, burst, 1);
                check(sRealBurst.displayLow1Fps && std::abs(*sRealBurst.displayLow1Fps - 60.0) < 0.8,
                      "ScanoutTelemetryTracker 120@120 Hz genuine 0.5 s stutter drops displayLow1Fps to 60.0 fps");

                std::vector<uint32_t> freeze60(600, 1);
                freeze60[450] = 12; // 200 ms real freeze
                const auto sFreeze = runPattern(60.0, freeze60, 1);
                check(sFreeze.displayLow1Fps && *sFreeze.displayLow1Fps < 15.0,
                      "ScanoutTelemetryTracker 60@60 Hz 200 ms freeze drops displayLow1Fps below 15 fps");
            }
        }
    }
    // =========================================================================
    // fgSmooth 3X Stretched-Pair DisplayLockedPacing + CudaSliceGuard Tests
    // =========================================================================
    {
        using veyra::engine::DisplayLockedPacing;
        using veyra::engine::LockEarlyAllowance;
        struct SmoothCase {
            double panelHz;
            int expectedRefreshesPerFrame;
            const char* label;
        };
        const std::vector<SmoothCase> smoothCases{
            {59.998, 1, "60 Hz (59.998 Hz, ratio=1.0)"},
            {119.995, 2, "120 Hz (119.995 Hz, ratio=2.0)"},
        };
        for (const auto& sc : smoothCases) {
            DisplayLockedPacing lock;
            LockEarlyAllowance allowance;
            const double period = 1e7 / sc.panelHz;
            const double latch = 15000.0; // 1.5 ms
            const int64_t v0 = 10000000;
            const int64_t transport = 166667; // 60 Hz capture slot
            const int64_t nominalPair = transport * 2; // 33.333 ms (30 fps)
            const int64_t smoothPhaseDelay = 591667; // ~59.17 ms (42.5 ms 2X + 16.67 ms offset)
            unsigned lockedBatchCount = 0;
            int resets = 0, ineligible = 0, drops = 0, unseen = 0, multiStalls = 0;
            int64_t lastPresent = 0;
            int64_t bPts = v0 + 100000;
            struct SentFrame { int64_t deadline = 0, flip = 0; bool dropped = false; };
            std::vector<SentFrame> sent;
            sent.reserve(300);

            for (int pair = 0; pair < 100; ++pair) {
                // Every 10th pair after startup is a 3-slot (50 ms) stretched drop promoted to 3X.
                const bool stretched3x = (pair >= 10) && (pair % 10 == 0);
                const int64_t rawPairSpan = stretched3x ? (transport * 3) : nominalPair;
                const int64_t aPts = bPts;
                bPts = aPts + rawPairSpan;
                const int64_t anchor = bPts;
                const unsigned batchCount = stretched3x ? 3u : 2u;
                const double lockSourceIntervalMs = stretched3x
                    ? (double(rawPairSpan) / 10000.0)
                    : (double(nominalPair) / 10000.0);
                const unsigned lockCadenceBatchCount = stretched3x ? 2u : batchCount;
                const int64_t bDeadline = anchor + smoothPhaseDelay;

                for (unsigned idx = 0; idx < batchCount; ++idx) {
                    const bool generated = (idx + 1u < batchCount);
                    const int64_t itemPts = generated
                        ? veyra::pipeline::FrameBatch::interpolate(aPts, bPts, idx + 1u, batchCount)
                        : bPts;
                    const int64_t deadline = bDeadline - (bPts - itemPts);
                    int64_t nextDeadline = 0;
                    if (generated) {
                        const int64_t nextPts = (idx + 2u < batchCount)
                            ? veyra::pipeline::FrameBatch::interpolate(aPts, bPts, idx + 2u, batchCount)
                            : bPts;
                        nextDeadline = bDeadline - (bPts - nextPts);
                    }
                    // Realistic RTX 5070 readiness: real B ready ~3 ms after anchor,
                    // G1 ready ~19.5 ms after anchor, G2 ready ~35.5 ms after anchor.
                    const int64_t readyOffset = generated ? (idx == 0 ? 195000 : 355000) : 30000;
                    const int64_t ready = anchor + readyOffset;
                    const int64_t lockNow = std::max(ready, lastPresent);

                    DisplayLockedPacing::EligibilityInput in;
                    in.appFg = true;
                    in.liveStream = true;
                    in.timelinePaced = true;
                    in.pairFgHeld = false;
                    in.disabled = false;
                    in.hasLease = true;
                    in.batchCount = batchCount;
                    in.automaticSync = true;
                    in.customOutputRate = false;
                    in.providerOwnedPresentation = false;
                    in.vrrSync = false;
                    in.driverVrr = false;
                    in.virtualGrid = false;
                    in.gridMeasured = true;
                    in.now100ns = lockNow;
                    in.lastVblank100ns = v0 + int64_t(std::llround(std::floor(double(lockNow - v0) / period) * period));
                    in.period100ns = period;
                    in.nominalPeriod100ns = period;
                    in.latch100ns = latch;
                    in.sourceIntervalMs = lockSourceIntervalMs;

                    if (!DisplayLockedPacing::eligible(in)) {
                        ++ineligible;
                        continue;
                    }
                    if (lockedBatchCount != 0 && lockedBatchCount != lockCadenceBatchCount) {
                        lock.reset();
                        allowance.reset();
                        ++resets;
                    }
                    lockedBatchCount = lockCadenceBatchCount;

                    const double nominalSlotStep = lockSourceIntervalMs * 10000.0 / (double(batchCount) * period);
                    const DisplayLockedPacing::Grid curGrid{in.lastVblank100ns, period, latch};
                    auto d = lock.decide(curGrid, deadline, lockNow, generated,
                        DisplayLockedPacing::kPreparedFlip100ns, allowance.value(), nextDeadline, nominalSlotStep);
                    if (d.drop) {
                        ++drops;
                        sent.push_back({deadline, 0, true});
                        continue;
                    }
                    const int64_t presentBegin = std::max(lockNow, d.release);
                    const int64_t presentEnd = presentBegin + 2500;
                    const int64_t flipComplete = presentEnd + DisplayLockedPacing::kPreparedFlip100ns;
                    lock.presented(d, deadline, flipComplete, curGrid);
                    if (generated) allowance.observe(deadline - flipComplete);
                    lastPresent = presentEnd;
                    sent.push_back({deadline, flipComplete, false});
                }
            }

            int lastIdx = -1;
            double prevShownV = -1.0;
            std::vector<bool> seen(sent.size(), false);
            for (double v = double(v0) + period; v < double(sent.back().deadline) + 2.0 * period; v += period) {
                int newest = lastIdx;
                for (size_t k = size_t(std::max(0, lastIdx + 1)); k < sent.size(); ++k) {
                    if (sent[k].dropped) continue;
                    if (double(sent[k].flip) <= v - latch) newest = int(k);
                    else break;
                }
                if (newest > lastIdx) {
                    seen[size_t(newest)] = true;
                    if (prevShownV >= 0.0) {
                        const int rStep = int(std::llround((v - prevShownV) / period));
                        if (rStep > sc.expectedRefreshesPerFrame + 1) ++multiStalls;
                    }
                    prevShownV = v;
                }
                lastIdx = newest;
            }
            for (size_t k = 0; k + 2 < sent.size(); ++k) {
                if (!sent[k].dropped && !seen[k]) ++unseen;
            }
            check(ineligible == 0 && resets == 0 && drops == 0 && unseen == 0 && multiStalls == 0,
                  (std::string("fgSmooth 3X stretched 50 ms pairs inside steady 2X stream on ") + sc.label +
                   ": 0 ineligible, 0 lock resets, 0 drops, 0 unseen, 0 multi-refresh stalls").c_str());
        }
    }
    {
        using veyra::engine::CudaSliceGuard;
        CudaSliceGuard g;
        check(g.enabled && g.lo100ns == 11000 && g.hi100ns == 23000 && g.probe100ns == 0,
              "CudaSliceGuard defaults to enabled with [1.1, 2.3] ms window and probe=0");
        const int64_t runStart = 10000000;
        check(g.holdUntil(0, runStart + 15000) == 0 && g.holdUntil(runStart, runStart - 1) == 0,
              "CudaSliceGuard::holdUntil returns 0 when idle or before runStart");
        check(g.holdUntil(runStart, runStart + 10999) == 0,
              "CudaSliceGuard::holdUntil returns 0 just below 1.1 ms");
        check(g.holdUntil(runStart, runStart + 11000) == runStart + 23000 &&
              g.holdUntil(runStart, runStart + 19700) == runStart + 23000 &&
              g.holdUntil(runStart, runStart + 22999) == runStart + 23000,
              "CudaSliceGuard::holdUntil holds packets inside [1.1, 2.3) ms until 2.3 ms");
        check(g.holdUntil(runStart, runStart + 23000) == 0,
              "CudaSliceGuard::holdUntil returns 0 at and past 2.3 ms");

        g.enabled = false;
        check(g.holdUntil(runStart, runStart + 11000) == 0 &&
              g.holdUntil(runStart, runStart + 19700) == 0,
              "CudaSliceGuard::holdUntil returns 0 when enabled=false and probe=0");

        g.probe100ns = 19700;
        check(g.holdUntil(runStart, runStart + 5000) == runStart + 19700 &&
              g.holdUntil(runStart, runStart + 19699) == runStart + 19700 &&
              g.holdUntil(runStart, runStart + 19700) == 0,
              "CudaSliceGuard::holdUntil honors probe100ns > 0 even when enabled=false");
    }
    return failed?1:0;
}
