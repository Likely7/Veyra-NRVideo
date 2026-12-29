#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include "veyra/pipeline/ResolutionPlan.h"
#include "veyra/pipeline/SmartSr.h"

namespace veyra::pipeline {
// Smart SR on video files (EnhancementSettings::smartSrFile). A file made from a lower resolution
// (360p sold as 1080p, 1080p as 4K) was compressed after the enlargement, so it seldom fits a
// scaler as exactly as SmartSr.h needs. What compression leaves is how fine the detail is: this
// measures up to which height the picture holds any, or takes the height the user states. The frame is then
// reduced to that height by the inverse of a bilinear upscale and enlarged by RTX Video SR, in two
// passes where one does not reach the work size. A smooth filter instead of the inverse softens the
// edges a second time: measured, the result was then worse than the file. An estimated height keeps
// the inverse within the samples around it.
// Live sources never come here; a file that does fit a scaler keeps the exact inverse.
enum class SmartSrOrigin : uint32_t { None, Exact, Estimated, Manual };  // of the extent in use
enum class SmartSrFileState : uint32_t {
    None,       // a live source, a stated height in use, or no shader to estimate with
    Off,        // left alone, as the user asked
    Measuring,  // no answer yet
    Estimated,  // detail up to a lower height
    Native,     // detail up to the height of the source: left as it is
    Small,      // too few lines to estimate from
    Refused     // the stated height is no reduction of this source
};

// The height people name a picture size by: 2160 for a 3840x1608 film, a 2880x2160 series and
// a 2160x3840 phone video.
inline uint32_t smartSrFileClass(Extent s){
    const uint32_t shortSide=std::min(s.width,s.height),longSide=std::max(s.width,s.height);
    // A film cut to 1920x720 or 3840x1440 is still a 1080 or 2160 one. Wider than 2.8:1 is a wide screen.
    for(const uint32_t w:{1280u,1920u,3840u,7680u})if(longSide==w&&longSide*5<=shortSide*14)return std::max(shortSide,w*9/16);
    for(const uint32_t h:{480u,576u,720u,900u,1080u,1200u,1440u,1800u,2160u,2880u,4320u})if(shortSide==h)return h;
    return std::max(shortSide,uint32_t((uint64_t(longSide)*9+8)/16));
}
// The even length nearest to the wanted one, within 1 %, that the inverse of an upscale reaches in
// few passes (SmartSr.h, one dispatch per phase); where there is none, the one within 1.5 % that needs
// the fewest: 1920x800 at 720 lines 35 instead of 135, 4096x2160 at 1440 lines 45 instead of 1367.
inline uint32_t smartSrFileSide(uint32_t from,uint32_t wanted){
    const uint32_t v=std::max(2u,wanted&~1u);uint32_t best=v,least=~0u;
    for(uint32_t d=0;d*200<=v*3;d+=2)for(const uint32_t l:{v+d,v-d}){
        if(l>=from)continue;
        const uint32_t phases=smartSrPhases(from,l);
        if(phases<=kSmartSrMaxPhases&&d*100<=v)return l;
        if(phases<least){least=phases;best=l;}
    }
    return best;
}
// Whether a height is far enough below the source's own to take it back there. Closer than 5/6 the
// inverse of the upscale has little to give back and mostly raises the noise.
inline bool smartSrFileBelow(Extent s,uint32_t height){return s.valid()&&height&&uint64_t(height)*6<=uint64_t(smartSrFileClass(s))*5;}
// The source at that named height, same aspect and even sizes; empty when that is no reduction.
inline Extent smartSrFileExtent(Extent s,uint32_t height){
    if(!smartSrFileBelow(s,height))return {};
    const uint32_t from=smartSrFileClass(s);
    const auto side=[&](uint32_t v){return smartSrFileSide(v,uint32_t((uint64_t(v)*height+from/2)/from));};
    return {side(s.width),side(s.height)};
}
// Compression moves the fit of a bilinear upscale towards the sharp scaler: on recordings with known
// scalers the wrong ones fitted with a knee of 2.7-4.1, the right ones with 12. The height was right
// in all of them. A weak sharp fit of a file is taken for bilinear; the scaler in use needs more to
// change.
inline constexpr double kSmartSrFileSharpKnee=6;
inline SmartSrVerdict smartSrFileVerdict(SmartSrVerdict v,SmartSrTarget inUse={}){
    const double least=kSmartSrFileSharpKnee*(inUse.height!=v.height?1:inUse.scaler==SmartSrScaler::Lanczos2?.75:4./3);
    if(v.spatial&&v.scaler==SmartSrScaler::Lanczos2&&v.knee<least)v.scaler=SmartSrScaler::Bilinear;
    return v;
}
inline bool smartSrFileReaches(Extent render,Extent to){  // RTX Video SR enlarges up to 4x in a pass
    return render.valid()&&uint64_t(render.width)*4>=to.width&&uint64_t(render.height)*4>=to.height;
}
// Where one pass falls short of the work size (360 lines shown in 4K) a first one goes to 1080 lines:
// half of 4K, a quarter of 8K. For 5K the half looked the same and took twice the time.
inline Extent smartSrFileFirst(Extent work){
    const uint64_t of=std::clamp(smartSrFileClass(work),2160u,4320u);
    return {uint32_t((uint64_t(work.width)*1080+of-1)/of),uint32_t((uint64_t(work.height)*1080+of-1)/of)};
}
inline bool smartSrFileTwice(Extent render,Extent work){return render.valid()&&!smartSrFileReaches(render,work);}
// What the source is reduced to for the SR passes to the work size: the extent at that height or, where
// two passes fall short as well (240 lines shown in 4K), the lowest one that reaches it. Empty when that
// is no reduction worth its price.
inline Extent smartSrFileExtent(Extent s,uint32_t height,Extent work){
    Extent e=smartSrFileExtent(s,height);
    if(!e.valid()||!work.valid()||smartSrFileReaches(e,smartSrFileFirst(work)))return e;
    const uint64_t from=smartSrFileClass(s);
    const Extent first=smartSrFileFirst(work);
    const auto least=[&](uint64_t to,uint64_t side){return uint32_t((from*to+4*side-1)/(4*side));};
    for(uint32_t h=std::max({height,least(first.width,s.width),least(first.height,s.height)});smartSrFileBelow(s,h);++h)
        if(smartSrFileReaches(e=smartSrFileExtent(s,h),first))return e;
    return {};
}

// ---- how fine the detail is (SmartSrDetail.hlsl) ---------------------------
// Compression noise and grain reach up to the finest frequencies in any file, so how much there is
// above a height tells little. Whether it belongs to the picture does: the fine part of a real edge
// is what a sharper version of the same edge would have, noise is unrelated to it. For each height h,
// along rows and columns: L is the line without anything above h, S is L with both sides of every edge
// pulled to their extremes, Q is what S has above h. The sums of (line - L) * Q and Q * Q give the
// share of a sharp edge that the picture really holds above h.
inline constexpr uint32_t kSmartSrDetailLines=96,kSmartSrDetailSamples=64;       // samples in one window
inline constexpr size_t kSmartSrDetailHeights=4,kSmartSrDetailValues=2*kSmartSrDetailHeights;
inline constexpr std::array<uint32_t,kSmartSrDetailHeights> kSmartSrDetailHeight{720,900,1080,1440}; // of 2160
inline constexpr uint32_t kSmartSrDetailTaps=12;   // of the low pass to each side: sinc in a cos^2 window
inline constexpr uint32_t kSmartSrDetailReach=3;   // farthest extreme, 2160/720 samples
inline constexpr uint32_t kSmartSrDetailMargin=2*kSmartSrDetailTaps+kSmartSrDetailReach;  // samples read to each side of a window
inline constexpr float kSmartSrDetailEdge=0.05f;   // least difference between the extremes, coded luma
inline constexpr uint32_t smartSrDetailWindows(uint32_t along){return along?(along-1)/kSmartSrDetailSamples:0;}  // in one line
// The outer two windows of a line do not count (smartSrDetailOf): any picture from 321 lines up has some left.
inline constexpr uint32_t kSmartSrDetailLeastWindows=5;
inline bool smartSrFileEstimates(Extent s){
    return s.valid()&&std::min(smartSrDetailWindows(s.width),smartSrDetailWindows(s.height))>=kSmartSrDetailLeastWindows;
}
inline constexpr uint32_t smartSrDetailGroups(Extent s){
    return kSmartSrDetailLines*(smartSrDetailWindows(s.width)+smartSrDetailWindows(s.height));
}
inline constexpr uint64_t smartSrDetailBytes(Extent s){return uint64_t(smartSrDetailGroups(s))*kSmartSrDetailValues*sizeof(float);}
// Lines within the middle 90 % and the first sample of a window; shift moves both from probe to probe.
inline constexpr uint32_t smartSrDetailLine(uint32_t line,uint32_t across,uint32_t shift){
    return across/20+(line*16+shift%16)*(across*9/10)/(kSmartSrDetailLines*16);
}
inline constexpr uint32_t smartSrDetailStart(uint32_t window,uint32_t along,uint32_t shift){
    const uint32_t spare=along-1-smartSrDetailWindows(along)*kSmartSrDetailSamples;
    return window*kSmartSrDetailSamples+(shift*7)%(spare+1);
}
// One window as the shader computes it, from its samples with the margin on both sides.
inline std::array<float,kSmartSrDetailValues> smartSrDetailWindow(const float* luma){
    constexpr double pi=3.141592653589793;
    constexpr int R=int(kSmartSrDetailTaps),M=int(kSmartSrDetailMargin),N=int(kSmartSrDetailSamples);
    std::array<float,kSmartSrDetailValues> out{};
    for(size_t i=0;i<kSmartSrDetailHeights;++i){
        const double q=double(kSmartSrDetailHeight[i])/2160.0;
        std::array<double,size_t(2*R+1)> taps{};double sum=0.0;
        for(int k=-R;k<=R;++k){
            const double x=pi*q*k,w=std::cos(pi*k/(2.0*(R+1)));
            sum+=taps[size_t(k+R)]=(k?std::sin(x)/x:1.0)*w*w;
        }
        const int s=int(2160.0/kSmartSrDetailHeight[i]+0.5);
        std::array<double,size_t(N+2*M)> low{},sharp{};
        const auto pass=[&](const auto& from,int at){double v=0.0;for(int k=-R;k<=R;++k)v+=taps[size_t(k+R)]*double(from[size_t(at+k)]);return v/sum;};
        for(int x=M-R-s;x<M+N+R+s;++x)low[size_t(x)]=pass(luma,x);
        const auto least=[&](int x){return std::min({low[size_t(x-s)],low[size_t(x)],low[size_t(x+s)]});};
        const auto most=[&](int x){return std::max({low[size_t(x-s)],low[size_t(x)],low[size_t(x+s)]});};
        for(int x=M-R;x<M+N+R;++x){
            const double bend=low[size_t(x-s)]+low[size_t(x+s)]-2.0*low[size_t(x)];
            sharp[size_t(x)]=bend<0.0?most(x):bend>0.0?least(x):low[size_t(x)];
        }
        double dq=0.0,qq=0.0;
        for(int x=M;x<M+N;++x){
            if(!(most(x)-least(x)>double(kSmartSrDetailEdge)))continue;
            const double want=sharp[size_t(x)]-pass(sharp,x);
            dq+=(double(luma[x])-low[size_t(x)])*want;qq+=want*want;
        }
        out[2*i]=float(dq);out[2*i+1]=float(qq);
    }
    return out;
}

// What one probe tells: the share of a sharp edge the picture holds above each height, the larger one
// of rows and columns. A caption drawn over an enlarged picture counts like any other edge and leaves
// the file as it is.
struct SmartSrDetail {
    double edges=0.0;                                     // sum of Q * Q at the lowest height: how much there was to go by
    std::array<double,kSmartSrDetailHeights> share{};
};
inline constexpr double kSmartSrDetailLeast=3.0;          // edges for a verdict
inline SmartSrDetail smartSrDetailOf(const float* values,Extent source){
    SmartSrDetail d;size_t first=0;bool any=false;
    for(const uint32_t along:{source.width,source.height}){
        const uint32_t per=smartSrDetailWindows(along);
        const auto at=[&](uint32_t line,uint32_t w){return values+(first+size_t(line)*per+w)*kSmartSrDetailValues;};
        // Bars added after the enlargement end in one hard edge across the whole picture. It lies in
        // the first window behind the empty ones; that one and its neighbour do not count.
        const auto empty=[&](uint32_t w){
            uint32_t n=0;for(uint32_t l=0;l<kSmartSrDetailLines;++l)n+=!(at(l,w)[1]>0.0f);
            return n*10>=kSmartSrDetailLines*9;
        };
        uint32_t from=0,to=per;
        while(from<to&&empty(from))++from;
        while(to>from&&empty(to-1))--to;
        std::array<double,kSmartSrDetailValues> sum{};
        for(uint32_t l=0;l<kSmartSrDetailLines;++l)for(uint32_t w=from+2;w+2<to;++w)
            for(size_t i=0;i<sum.size();++i)sum[i]+=double(at(l,w)[i]);
        first+=size_t(kSmartSrDetailLines)*per;
        d.edges+=sum[1];
        if(!(sum[1]>=0.5))continue;
        for(size_t i=0;i<kSmartSrDetailHeights;++i){
            const double share=sum[2*i]/std::max(sum[2*i+1],1e-9);
            d.share[i]=any?std::max(d.share[i],share):share;
        }
        any=true;
    }
    return d;
}
// evidence: the picture has edges fine enough to tell. height: up to which named height it holds
// detail, 0 up to its own.
struct SmartSrFileVerdict { bool evidence=false; uint32_t height=0; };
// Limits fitted on labelled clips (docs/SMART_SR_DEV.md). A picture made for few lines uses them up
// to the last one more often than a 4K one does, so an enlargement stands out more: wider limits, in
// between for the sizes between. With a height in use they are wider still, so a file at the limit does
// not go back and forth.
inline constexpr std::array<double,kSmartSrDetailHeights> kSmartSrDetailLimit{0.015,0.0175,0.015,0.015},  // from 2160 lines up
    kSmartSrDetailLimitSmall{0.015,0.02,0.025,0.025};     // up to 1080 lines
inline double smartSrDetailLimit(size_t i,uint32_t lines){
    const double toSmall=std::clamp((2160.0-double(lines))/1080.0,0.0,1.0);
    return kSmartSrDetailLimit[i]+(kSmartSrDetailLimitSmall[i]-kSmartSrDetailLimit[i])*toSmall;
}
inline constexpr uint32_t kSmartSrFileMost=1080;          // of 2160: closer to its own size than half is left as it is
inline SmartSrFileVerdict smartSrFileJudge(const SmartSrDetail& d,Extent source,uint32_t inUse=0){
    if(!(d.edges>=kSmartSrDetailLeast)||!smartSrFileEstimates(source))return {};
    const uint32_t full=smartSrFileClass(source);
    size_t i=kSmartSrDetailHeights;
    while(i>0&&d.share[i-1]<smartSrDetailLimit(i-1,full)*(inUse&&kSmartSrDetailHeight[i-1]*full/2160>=inUse?1.25:1.0))--i;
    if(i==kSmartSrDetailHeights||kSmartSrDetailHeight[i]>kSmartSrFileMost)return {true,0};
    return {true,kSmartSrDetailHeight[i]*full/2160};
}

// Probe after probe: takes a height after a few verdicts in a row that found nothing above it,
// goes up (or back to the source as it is) after two that did, and never down, so a soft scene
// changes nothing. A file that began with real detail, and each time some turned up afterwards, needs
// twice as many to start: a few soft shots in a sharp film are no enlargement.
inline constexpr uint32_t kSmartSrFileStart=4,kSmartSrFileStop=2;
struct SmartSrFileVotes {
    uint32_t height=0;      // in use, 0: none
    bool settled=false;     // there was an answer
    uint32_t streak=0,highest=0,above=0,aboveHighest=0,returns=0;
    uint32_t needed() const {return kSmartSrFileStart<<std::min(returns,4u);}
    bool add(SmartSrFileVerdict v){  // whether the height in use changed
        if(!v.evidence)return false;
        const uint32_t seen=v.height?v.height:~0u;
        if(height&&seen<=height){above=aboveHighest=0;return false;}
        if(!height&&v.height){
            above=aboveHighest=0;highest=std::max(highest,v.height);
            if(++streak<needed())return false;
            height=highest;settled=true;streak=highest=0;return true;
        }
        streak=highest=0;aboveHighest=std::max(aboveHighest,seen);
        if(++above<kSmartSrFileStop)return false;
        const uint32_t next=aboveHighest==~0u?0:aboveHighest,before=height;
        above=aboveHighest=0;
        if(!next&&(before||!settled))++returns;
        settled=true;
        height=next;return next!=before;
    }
};
}
