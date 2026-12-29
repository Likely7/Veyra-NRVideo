#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <numeric>
#include <optional>
#include <vector>
#include "veyra/pipeline/ResolutionPlan.h"

namespace veyra::pipeline {
// Smart SR (EnhancementSettings::smartSr): a source that upscaled its own render
// (a console's 1080p game sent as 4K) is measured for that render extent,
// reduced back to it by inverting the upscale ("descale"), and the single RTX
// Video SR pass enlarges it again in place of the console's scaler. Native and
// reconstructed frames keep the ordinary SR path.
// The coded domain the source's own scaler enlarged in (shaders/SmartSrCoding.hlsli):
// sRGB codes for SDR, PQ codes for an HDR10 source kept as HDR (Switch 2 TV mode:
// 51.1-51.7 dB fit in PQ, no fit in linear light). HLG, linear float (scRGB)
// sources and HDR tone-mapped to SDR at ingest are not descaled.
enum class SmartSrCoding : uint32_t { Srgb = 0, Pq = 1, None = 2 };
constexpr SmartSrCoding smartSrCoding(bool hdrInput,bool hdrWorking,bool pq,bool scRgb){
    if(scRgb)return SmartSrCoding::None;
    if(!hdrInput)return SmartSrCoding::Srgb;
    return hdrWorking&&pq?SmartSrCoding::Pq:SmartSrCoding::None;
}
// Render extent of this source at the given height, same aspect and even
// sizes, or an empty extent when that is not a reduction.
inline Extent smartSrRenderExtent(Extent source,uint32_t height){
    height&=~1u;
    if(!height||!source.valid()||height>=source.height)return {};
    const uint32_t width=std::max(2u,uint32_t((uint64_t(source.width)*height+source.height/2)/source.height)&~1u);
    return {width,height};
}

// How the source was enlarged.
//   Bilinear:  pixel-centre bilinear, any ratio. Switch 2 TV mode: re-upscaling the
//              least-squares inverse reproduces the capture at 45.85 dB.
//   Aligned2x: exactly twice. Even samples sit on the render samples, odd ones half
//              way, both through one symmetric 8-tap filter. Measured on Switch 2 HOME
//              captured as 4K HDR10 (GC573) while a game that switches the output mode
//              stays open (2026-11-26): odd samples follow from the even ones within
//              0.33 ten-bit codes on both axes, so the fit is at the rounding noise.
//              Bilinear finds no height there (knee x2.5). Whether the console or the
//              capture card scales is not known.
//   Lanczos2:  pixel-centre Lanczos-2, any ratio. A Switch game's 720p title screen on
//              Switch 2 (HDR10, 2026-12-20): weights estimated from the capture 0.784,
//              0.340, -0.090, -0.029 at 1/3, 2/3, 4/3, 5/3 render samples, Lanczos-2
//              0.790, 0.342, -0.086, -0.032. Its halos beside every edge left the bilinear
//              fit of 720 at knee x2.9, notch x1.3.
enum class SmartSrScaler : uint32_t { Bilinear = 0, Aligned2x = 1, Lanczos2 = 2 };
inline const char* smartSrScalerLabel(SmartSrScaler scaler){
    return scaler==SmartSrScaler::Aligned2x?" aligned 2x":scaler==SmartSrScaler::Lanczos2?" sharp":"";
}
inline constexpr std::array<double,4> kSmartSrAlignedEven{0.7856,0.1121,-0.0126,0.0077};  // 0, 1, 2, 3 render samples away
inline constexpr std::array<double,4> kSmartSrAlignedOdd{0.5362,-0.0599,0.0214,0.0023};   // 0.5, 1.5, 2.5, 3.5
// Weight of render sample i in source sample j of the aligned scaler.
inline double smartSrAlignedWeight(uint32_t j,int i){
    const int k=int(j/2);
    if(!(j&1)){const int d=std::abs(i-k);return d<4?kSmartSrAlignedEven[size_t(d)]:0.0;}
    const int d=i<=k?k-i:i-k-1;
    return d<4?kSmartSrAlignedOdd[size_t(d)]:0.0;
}

// The four render samples from `first` on (and weights) source sample j reads in the
// Lanczos-2 upscale; the weights sum to one, samples past the edges repeat the edge.
inline void smartSrLanczos(uint32_t j,uint32_t high,uint32_t low,int& first,std::array<double,4>& w){
    constexpr double pi=3.14159265358979323846;
    const double x=(j+0.5)*double(low)/double(high)-0.5,f=std::floor(x);
    double sum=0.0;
    for(int k=0;k<4;++k){
        const double d=(x-f+1.0-k)*pi;
        w[size_t(k)]=std::abs(d)<1e-6?1.0:std::abs(d)<2*pi?2.0*std::sin(d)*std::sin(d/2)/(d*d):0.0;
        sum+=w[size_t(k)];
    }
    for(double& v:w)v/=sum;
    first=int(f)-1;
}

// ---- reduction back to the render extent ----------------------------------
// A plain box/bilinear reduction blurs the render again; the least-squares
// inverse of the upscale recovers it. Per axis, render sample i is a fixed
// filter over source samples centre(i)-14 .. centre(i)+13; the filter repeats
// every q render samples (p source samples), one row per phase i % q.
inline constexpr uint32_t kSmartSrTaps=28;
inline constexpr int kSmartSrTapOrigin=14;     // taps start at centre - 14
inline constexpr uint32_t kSmartSrConstants=40; // SmartSrReduce.hlsl: 9 uints, 3 pad, 28 taps
inline constexpr uint32_t kSmartSrMaxPhases=16; // one dispatch per phase; a larger q is not descaled
inline constexpr uint32_t kSmartSrProbePhases=32; // nor probed above this one: 16:9 sources have at most 15
inline constexpr uint32_t smartSrPhases(uint32_t high,uint32_t low){return low/std::gcd(high,low);}
// Whether the descale can take this source back to a render extent.
inline bool smartSrFits(Extent source,Extent render){
    return render.valid()&&smartSrPhases(source.width,render.width)<=kSmartSrMaxPhases&&
        smartSrPhases(source.height,render.height)<=kSmartSrMaxPhases;
}
// The width probed for a render width: its own, or where that has too many phases (sources
// that are not 16:9 had up to 900 for each height) the nearest one with few. No descale to it
// follows, but the verdict on the heights beside it needs its residual. 0: none near.
inline uint32_t smartSrProbeWidth(uint32_t source,uint32_t width){
    for(uint32_t d=0;d*64<=width;++d)for(const uint32_t w:{width-d,width+d})
        if(w&&w<source&&smartSrPhases(source,w)<=kSmartSrProbePhases)return w;
    return 0;
}
struct SmartSrAxis {
    uint32_t highLength=0,lowLength=0,p=0,q=0;  // p source samples per q render samples
    SmartSrScaler scaler=SmartSrScaler::Bilinear;
    std::vector<std::array<float,kSmartSrTaps>> taps;
};
// Source sample holding the centre of render sample i.
inline uint32_t smartSrCentre(uint32_t i,uint32_t p,uint32_t q){return uint32_t((uint64_t(2*i+1)*p)/(2*q));}
// The two render samples (and weights) source sample j reads in the upscale.
inline void smartSrBilinear(uint32_t j,uint32_t high,uint32_t low,int& i0,double& w0,int& i1,double& w1){
    const double x=(j+0.5)*double(low)/double(high)-0.5;
    const double f=std::floor(x);
    w1=x-f;w0=1.0-w1;
    i0=std::clamp(int(f),0,int(low)-1);i1=std::clamp(int(f)+1,0,int(low)-1);
}
// The 28 taps that give one render sample back from its own source samples whatever the
// neighbours are (minimum norm, with a ridge far below the source's own rounding noise).
// up: rows of the upscale under the taps, over the render samples around it; at: its column.
inline constexpr size_t kSmartSrReach=kSmartSrTaps;  // render samples either side
using SmartSrRows=std::array<std::array<double,2*kSmartSrReach+1>,kSmartSrTaps>;
inline std::array<float,kSmartSrTaps> smartSrLeastNormTaps(const SmartSrRows& up,size_t at){
    constexpr size_t n=kSmartSrTaps;
    // (U U^T + ridge) taps = U e: symmetric positive definite.
    std::array<std::array<double,n+1>,n> m{};
    for(size_t a=0;a<n;++a){
        for(size_t b=0;b<n;++b)for(size_t i=0;i<up[a].size();++i)m[a][b]+=up[a][i]*up[b][i];
        m[a][a]+=1e-5;m[a][n]=up[a][at];
    }
    for(size_t c=0;c<n;++c)for(size_t r=c+1;r<n;++r){
        const double f=m[r][c]/m[c][c];
        for(size_t k=c;k<=n;++k)m[r][k]-=f*m[c][k];
    }
    std::array<double,n> x{};double sum=0.0;
    for(size_t r=n;r-->0;){
        double v=m[r][n];
        for(size_t k=r+1;k<n;++k)v-=m[r][k]*x[k];
        x[r]=v/m[r][r];sum+=x[r];
    }
    std::array<float,kSmartSrTaps> taps{};
    for(size_t t=0;t<n;++t)taps[t]=float(x[t]+(1.0-sum)/double(n));  // sums to exactly one, as below
    return taps;
}
inline SmartSrAxis smartSrAlignedInverseAxis(uint32_t high){
    SmartSrAxis axis;
    if(high<2*kSmartSrTaps||(high&1))return axis;
    axis.highLength=high;axis.lowLength=high/2;axis.p=2;axis.q=1;axis.scaler=SmartSrScaler::Aligned2x;
    // Around render sample kSmartSrReach (source sample 2*kSmartSrReach).
    SmartSrRows up{};
    const uint32_t base=uint32_t(2*kSmartSrReach+1)-uint32_t(kSmartSrTapOrigin);
    for(size_t t=0;t<up.size();++t)for(size_t i=0;i<up[t].size();++i)up[t][i]=smartSrAlignedWeight(base+uint32_t(t),int(i));
    axis.taps.push_back(smartSrLeastNormTaps(up,kSmartSrReach));
    return axis;
}
inline SmartSrAxis smartSrLanczosInverseAxis(uint32_t high,uint32_t low){
    SmartSrAxis axis;
    if(low<4*kSmartSrReach||smartSrPhases(high,low)>kSmartSrProbePhases)return axis;
    const uint32_t g=std::gcd(high,low);
    axis.highLength=high;axis.lowLength=low;axis.p=high/g;axis.q=low/g;axis.scaler=SmartSrScaler::Lanczos2;
    for(uint32_t phase=0;phase<axis.q;++phase){
        // An interior render sample of this phase, away from edge effects.
        const uint32_t row=(low/2/axis.q)*axis.q+phase;
        const int base=int(smartSrCentre(row,axis.p,axis.q))-kSmartSrTapOrigin,left=int(row)-int(kSmartSrReach);
        SmartSrRows up{};
        for(size_t t=0;t<up.size();++t){
            int first;std::array<double,4> w;smartSrLanczos(uint32_t(base+int(t)),high,low,first,w);
            for(int k=0;k<4;++k)up[t][size_t(first+k-left)]=w[size_t(k)];
        }
        axis.taps.push_back(smartSrLeastNormTaps(up,kSmartSrReach));
    }
    return axis;
}
inline SmartSrAxis smartSrInverseAxis(uint32_t high,uint32_t low,SmartSrScaler scaler=SmartSrScaler::Bilinear,uint32_t most=kSmartSrProbePhases){
    SmartSrAxis axis;
    if(!low||low>=high||smartSrPhases(high,low)>most)return axis;
    if(scaler==SmartSrScaler::Aligned2x)return high==2*low?smartSrAlignedInverseAxis(high):axis;
    if(scaler==SmartSrScaler::Lanczos2)return smartSrLanczosInverseAxis(high,low);
    const uint32_t g=std::gcd(high,low);
    axis.highLength=high;axis.lowLength=low;axis.p=high/g;axis.q=low/g;
    // U^T U of the bilinear upscale is tridiagonal: diag[i], off[i] couples i and i+1.
    std::vector<double> diag(low,0.0),off(low,0.0);
    for(uint32_t j=0;j<high;++j){
        int i0,i1;double w0,w1;smartSrBilinear(j,high,low,i0,w0,i1,w1);
        if(i0==i1){diag[i0]+=(w0+w1)*(w0+w1);continue;}
        diag[i0]+=w0*w0;diag[i1]+=w1*w1;off[std::min(i0,i1)]+=w0*w1;
    }
    std::vector<double> c(low),d(low),z(low);
    for(uint32_t phase=0;phase<axis.q;++phase){
        // An interior render sample of this phase, away from edge effects.
        uint32_t row=(low/2/axis.q)*axis.q+phase;
        if(row>=axis.q&&row+kSmartSrReach>low)row-=axis.q;  // only two periods long (files, SmartSrFile.h)
        // Row of the pseudo-inverse: solve (U^T U) z = e_row (Thomas), then U z.
        for(uint32_t i=0;i<low;++i){
            const double b=diag[i]-(i?off[i-1]*c[i-1]:0.0);
            const double rhs=(i==row?1.0:0.0)-(i?off[i-1]*d[i-1]:0.0);
            c[i]=i+1<low?off[i]/b:0.0;d[i]=rhs/b;
        }
        for(uint32_t i=low;i-->0;)z[i]=d[i]-(i+1<low?c[i]*z[i+1]:0.0);
        std::array<double,kSmartSrTaps> row28{};
        double sum=0.0;uint32_t inside=0;
        const int base=int(smartSrCentre(row,axis.p,axis.q))-kSmartSrTapOrigin;
        for(uint32_t t=0;t<kSmartSrTaps;++t){
            const int j=base+int(t);
            if(j<0||j>=int(high))continue;
            int i0,i1;double w0,w1;smartSrBilinear(uint32_t(j),high,low,i0,w0,i1,w1);
            row28[t]=w0*z[i0]+w1*z[i1];sum+=row28[t];++inside;
        }
        // Cutting the inverse at 28 taps loses a little of its sum, a different amount per
        // scale ratio (7e-3 at 576, 5e-4 at 1080, 3e-5 at 1152). On an almost flat picture that
        // gain error was all the probes measured and looked like a render height (live
        // 2026-11-24: 1152, knee x992.6, notch x1.1). Every row sums to exactly one.
        std::array<float,kSmartSrTaps> taps{};
        for(uint32_t t=0;t<kSmartSrTaps;++t){
            const int j=base+int(t);
            if(j>=0&&j<int(high))taps[t]=float(row28[t]+(1.0-sum)/double(inside));
        }
        axis.taps.push_back(taps);
    }
    return axis;
}
// ---- render detection ------------------------------------------------------
// Every kSmartSrProbeInterval frames the graph re-upscales kSmartSrProbeRows
// source rows from each candidate width (inverse taps, then bilinear) and reads
// back the residuals (SmartSrProbeReduce/Residual.hlsl). Heights have exact
// 16:9 widths; their scales are ratios p/q with p <= 15. A frame upscaled from
// height h fits h almost exactly and the next height up worse ("notch"), and
// every lower height much worse ("knee"); native and reconstructed (DLSS/TAA)
// frames lose error smoothly. Rules as res-probe/resprobe.py, validated on rows
// with res-probe/m2_validate.py (synthetic 9/9, Switch 2 captures 13/13).
inline constexpr std::array<uint32_t,22> kSmartSrCandidates{540,576,648,720,810,864,900,1008,1080,1152,1260,
    1296,1350,1440,1512,1584,1620,1728,1800,1872,1944,2016};
// One more probe behind the candidates: half the source height through the aligned scaler.
inline constexpr size_t kSmartSrAlignedProbe=kSmartSrCandidates.size();
// Behind it the candidates again, through the Lanczos-2 scaler.
inline constexpr size_t kSmartSrSharpProbe=kSmartSrAlignedProbe+1;
inline constexpr size_t kSmartSrProbes=kSmartSrSharpProbe+kSmartSrCandidates.size();
// The probe that measures this height with this scaler; kSmartSrProbes when none does.
inline size_t smartSrProbeOf(uint32_t height,SmartSrScaler scaler){
    if(scaler==SmartSrScaler::Aligned2x)return kSmartSrAlignedProbe;
    const size_t at=size_t(std::find(kSmartSrCandidates.begin(),kSmartSrCandidates.end(),height)-kSmartSrCandidates.begin());
    return at==kSmartSrCandidates.size()?kSmartSrProbes:scaler==SmartSrScaler::Lanczos2?kSmartSrSharpProbe+at:at;
}
inline constexpr uint32_t kSmartSrProbeRows=96;
inline constexpr uint32_t kSmartSrProbeInterval=30;  // frames between probes
inline constexpr uint32_t kSmartSrProbeStreak=3;     // equal verdicts before the render extent changes
inline constexpr uint32_t kSmartSrOffStreak=6;       // verdicts without one before a render extent is dropped
// HDR10 smart SR feeds RTX Video SR an sRGB proxy that is linear up to 0.9 of its white
// (SmartSrProxy in HdrColor.hlsli); above that the console's own enlargement stays. The
// white follows the picture: the 98th percentile of its brightest channel over 0.9, so
// most of the picture is linear and only sparse highlights are left out, between
// kSmartSrHdrWhite (the Switch 2 HOME page, 213 nits, and icon bar, 231, stay linear)
// and kSmartSrHdrWhiteMax. A console set to a brighter paper white otherwise left
// everything above 300 nits without SR (HOME at 2x and 3x its light: detail there x1.00).
// VEYRA_TEST_SMART_SR_HDR_WHITE fixes it instead (100-2000).
inline constexpr float kSmartSrHdrWhite=280.0f;
inline constexpr float kSmartSrHdrWhiteMax=1000.0f;
inline constexpr double kSmartSrHdrWhitePercentile=0.98;
// SmartSrWhite.hlsl: a 64x36 grid of the source, binned by the PQ code of its brightest
// channel; the bins sit behind the probe statistics and come back with them.
inline constexpr uint32_t kSmartSrWhiteBins=256;
inline constexpr uint32_t kSmartSrWhiteColumns=64,kSmartSrWhiteRows=36;
inline double smartSrPqToNits(double code){
    constexpr double m1=2610.0/16384,m2=2523.0/32,c1=3424.0/4096,c2=2413.0/128,c3=2392.0/128;
    const double p=std::pow(std::clamp(code,0.0,1.0),1.0/m2);
    return 10000.0*std::pow(std::max(p-c1,0.0)/(c2-c3*p),1.0/m1);
}
// The white a histogram of SmartSrWhite asks for; kSmartSrHdrWhite without samples.
inline float smartSrHdrWhiteTarget(const uint32_t* bins,size_t count){
    const double total=std::accumulate(bins,bins+count,0.0);
    if(total<=0.0)return kSmartSrHdrWhite;
    const double wanted=total*kSmartSrHdrWhitePercentile;
    double below=0.0,code=1.0;
    for(size_t i=0;i<count;++i){
        if(below+bins[i]>=wanted){code=(double(i)+(wanted-below)/std::max(double(bins[i]),1.0))/double(count);break;}
        below+=bins[i];
    }
    return float(std::clamp(smartSrPqToNits(code)/0.9,double(kSmartSrHdrWhite),double(kSmartSrHdrWhiteMax)));
}
// One probe's step towards the target: half way in ratio, none within 5 %, so the white
// settles in a few probes and does not move with every frame's highlights.
inline float smartSrHdrWhiteStep(float current,float target){
    if(!(current>0.0f))return target;
    const float ratio=target/current;
    if(ratio<1.05f&&ratio>1.0f/1.05f)return current;
    return std::clamp(current*std::sqrt(ratio),kSmartSrHdrWhite,kSmartSrHdrWhiteMax);
}
inline constexpr uint32_t kSmartSrReportProbes=40;   // one summary line per this many probes
// Probed rows that vary less than this (standard deviation of the coded luma: two
// 8-bit steps) hold only quantisation and rounding noise: no evidence either way.
inline constexpr double kSmartSrMinDeviation=0.008;
// fit: where the error curve rises most, with or without the start rules below;
// height: the same once the rise is a knee.
struct SmartSrVerdict { uint32_t height=0; double knee=1.0,notch=1.0; bool spatial=false; uint32_t fit=0;
                        SmartSrScaler scaler=SmartSrScaler::Bilinear; };
// One scaler's error curve over the candidates.
using SmartSrErrors=std::array<double,kSmartSrCandidates.size()>;
inline SmartSrVerdict smartSrDecideCurve(const SmartSrErrors& errors){
    SmartSrVerdict v;constexpr size_t n=kSmartSrCandidates.size();
    double best=-1e30;size_t at=n;
    for(size_t i=0;i+1<n;++i){
        if(!(errors[i+1]<=0.02))continue;  // the fit at the render height stays under 2%
        size_t below=i;while(below&&!std::isfinite(errors[below]))--below;  // not probed: smartSrProbeWidth found no width
        if(!std::isfinite(errors[below]))continue;
        const double rise=std::log10(std::max(errors[below],1e-7))-std::log10(std::max(errors[i+1],1e-7));
        if(rise>best){best=rise;at=i;}
    }
    if(at==n)return v;
    v.knee=std::pow(10.0,best);v.fit=kSmartSrCandidates[at+1];
    const bool next=at+2<n&&std::isfinite(errors[at+2]);
    v.notch=next?std::max(errors[at+2],1e-7)/std::max(errors[at+1],1e-7):1.0;
    if(v.knee<3.0)return v;
    v.height=v.fit;
    // An upscale fits its own height better than the next one up; a smooth picture fits
    // everything above some height alike, however large the knee. Every true detection so
    // far has notch x2.1 or more. Only where no height above was measured the knee decides.
    v.spatial=next?v.notch>=2.0:v.knee>=20.0;
    return v;
}
// errors[c]: residual of candidate c over the probed rows' energy; NaN where c
// was not measured (not a reduction of this source). aligned: the same for half the
// source height through the aligned scaler, NaN when not measured. Its knee is the gain
// over the bilinear fit of the same height, its notch the gain over the next height up.
// Measured: x61 and more on that picture, at most x2.3 on every other one (native,
// bilinear from all candidates, HDR10 and SDR captures, almost flat pictures).
inline constexpr double kSmartSrAlignedKnee=3.0,kSmartSrAlignedWeakKnee=2.5;
inline SmartSrErrors smartSrNoErrors(){SmartSrErrors e;e.fill(std::numeric_limits<double>::quiet_NaN());return e;}
// The bilinear curve against the Lanczos-2 one: the same rules for both, and where both tell
// something the one that fits better. Exactly 2x stays bilinear: there its inverse explains a
// Lanczos-2 picture too (knee x5 and more on every test picture).
inline SmartSrVerdict smartSrDecideSharp(const SmartSrErrors& errors,const SmartSrErrors& sharp,uint32_t halfHeight){
    const auto v=smartSrDecideCurve(errors);
    auto s=smartSrDecideCurve(sharp);s.scaler=SmartSrScaler::Lanczos2;
    if(!s.fit||s.fit==halfHeight)return v;
    const auto errorAt=[](const SmartSrErrors& curve,uint32_t height){
        return curve[size_t(std::find(kSmartSrCandidates.begin(),kSmartSrCandidates.end(),height)-kSmartSrCandidates.begin())];
    };
    const double fit=errorAt(sharp,s.fit);
    if(!(fit<errorAt(errors,s.fit)))return v;             // no better than bilinear at its own height
    // Where both curves show the same height either one settles it, and the better fit the scaler.
    if(v.spatial&&s.fit==v.height){s.height=v.height;s.spatial=true;return s;}
    if(v.spatial&&(!s.spatial||!(fit<errorAt(errors,v.height))))return v;
    return s.spatial||s.knee>v.knee?s:v;
}
inline SmartSrVerdict smartSrDecide(const SmartSrErrors& errors,
                                    double aligned=std::numeric_limits<double>::quiet_NaN(),uint32_t alignedHeight=0,
                                    const SmartSrErrors& sharp=smartSrNoErrors()){
    const auto v=smartSrDecideSharp(errors,sharp,alignedHeight);
    const auto same=std::find(kSmartSrCandidates.begin(),kSmartSrCandidates.end(),alignedHeight);
    if(same==kSmartSrCandidates.end()||!(aligned<=0.02))return v;
    const size_t at=size_t(same-kSmartSrCandidates.begin());
    if(!std::isfinite(errors[at]))return v;
    // Another render height that fits better is the render: detail at 720 lines and soft
    // Lanczos-2 pictures from above 1080 also gain from the aligned filter at 1080.
    if(v.spatial&&(v.height<alignedHeight||v.scaler==SmartSrScaler::Lanczos2)){
        const size_t own=size_t(std::find(kSmartSrCandidates.begin(),kSmartSrCandidates.end(),v.height)-kSmartSrCandidates.begin());
        if((v.scaler==SmartSrScaler::Lanczos2?sharp[own]:errors[own])<aligned)return v;
    }
    const double fit=std::max(aligned,1e-7);
    SmartSrVerdict a;a.scaler=SmartSrScaler::Aligned2x;a.fit=alignedHeight;
    a.knee=errors[at]/fit;
    a.notch=at+1<errors.size()&&std::isfinite(errors[at+1])?errors[at+1]/fit:a.knee;
    const double least=std::min(a.knee,a.notch);
    if(least>=kSmartSrAlignedKnee){a.height=alignedHeight;a.spatial=true;return a;}
    return !v.spatial&&least>=kSmartSrAlignedWeakKnee?a:v;
}
// The render height and scaler a probe votes for, given the ones in use (0: none). Live
// Switch 2 HDR (2026-11-22): a dimmed, almost black picture has a weak knee
// (x2.8-3.1) and flipped smart SR on and off every few seconds, so a fit at the
// height in use counts for it below the start rules. A weak fit anywhere else is
// no support for it: kept as such it held a wrong 1152 for minutes (2026-11-24).
// Native frames are smooth (knee about x1.6) and turn it off.
// known: the height this capture last settled on, in use or not. A weak fit there counts
// for it too, while a probe met the start rules for it in the last kSmartSrRecallSeconds
// (EnhanceGraph's SmartSrMemory).
// quiet: the picture has nothing above the height in use (smartSrQuiet), so its best fit is
// picked by noise and is no vote against that height. A game's blurred menu (2026-12-19,
// 720p, live fits 720 and 2016 with knees x1.6-3.1) otherwise turned smart SR off within
// seconds, and no such picture meets the start rules again. Quiet only holds a height; it
// does not bring one back, or calm scenes of a native game would switch it on.
inline constexpr double kSmartSrKeepKnee=2.0;
inline constexpr uint32_t kSmartSrRecallSeconds=600;
// A new graph for the same capture (a settings change) starts with the extent in use
// when a probe voted for it in the last this many seconds.
inline constexpr uint32_t kSmartSrHandOverSeconds=30;
struct SmartSrTarget {
    uint32_t height=0;
    SmartSrScaler scaler=SmartSrScaler::Bilinear;
    bool limited=false;  // the render has another height (smartSrNearest): SmartSrReduce must not ring
    bool operator==(const SmartSrTarget&) const=default;
};
// nearest: the candidate for a low render height that is not on the list (smartSrNearest).
// It also stands against a spatial verdict at a multiple of that height: three times 360,
// 504 or 540 lines fit 1080, 1512 and 1620 exactly as well, where SR has nothing to do. And
// against one below leastHeight, from where RTX Video SR (4x at most) does not reach a 5K-8K output.
inline SmartSrTarget smartSrVote(const SmartSrVerdict& v,SmartSrTarget current,SmartSrTarget known={},bool quiet=false,
                                 SmartSrTarget nearest={},uint32_t leastHeight=0){
    if(nearest.height&&(!v.spatial||v.height*2>=nearest.height*3||v.height<leastHeight))return nearest;
    for(const SmartSrTarget held:{current,known})
        if(held.height&&v.fit==held.height&&v.scaler==held.scaler&&v.knee>=kSmartSrKeepKnee)
            return {held.height,held.scaler,held.limited&&!v.spatial};  // start rules met: the render has exactly this height
    if(v.spatial)return {v.height,v.scaler};
    return quiet?current:SmartSrTarget{};
}
// Whether descaling to one probed height loses nothing: the residual of every probed row
// (stats: the kSmartSrProbeRows float4 of SmartSrProbeResidual) is within this rms, in coded
// luma (1.5 of 1023). Per row, so a little native text over a blurred picture counts.
// Measured per row at 720: that menu at most 0.81 codes, 8-bit rounding 0.75; one
// 24-pixel label drawn at 4K over it 4.94, native 4K text 57.
inline constexpr double kSmartSrQuietResidual=1.5/1023;
inline bool smartSrQuiet(const float* stats,uint32_t sourceWidth){
    const double limit=kSmartSrQuietResidual*kSmartSrQuietResidual*sourceWidth;
    for(uint32_t r=0;r<kSmartSrProbeRows;++r)if(!(stats[r*4]<=limit))return false;
    return true;
}
// ---- render heights that are not candidates --------------------------------
// Dynamic resolution renders at any height (600, 684, ...). The residuals see such a picture
// as a smooth curve, like a native one, and a candidate per height would need a tap row per
// render sample. The knots of the enlargement tell it apart (SmartSrKnots.hlsl): bins[w] is
// the cosine sum at render width w, bins[0] the total. Simulated on five pictures at 17
// heights in 10 bits, the right height came out every time.
struct SmartSrKnots { double height=0.0,strength=0.0,ratio=0.0; };  // ratio: of the source height
// Widths from an eighth of the source to 25/27 of it (2000 of 2160 lines). The sum at
// width - w is the one at w with the opposite sign, so the widths up to half hold them all.
// Closer to the source the HOME pictures show a weak pattern of their own (0.15 at 2060).
inline SmartSrKnots smartSrFindKnots(const float* bins,Extent source){
    SmartSrKnots k;
    if(!source.valid()||!(bins[0]>0.0f))return k;
    const auto take=[&](uint32_t width,double strength){
        if(strength>k.strength)k={double(width)*source.height/source.width,strength,double(width)/source.width};
    };
    for(uint32_t w=1;w<=source.width/2;++w){
        const double strength=-double(bins[w])/double(bins[0]);
        if(w>=source.width/8)take(w,strength);
        if(uint64_t(source.width-w)*27<=uint64_t(source.width)*25)take(source.width-w,-strength);
    }
    return k;
}
// Pixel art enlarged by repeating samples (3 to 16 times): its columns step at every k-th one
// only. steps[x]: squared steps from column x to the next. It looks like a smooth enlargement
// from the mirrored width (three times: 1440 of 2160 lines, knee x7-12; six times: 1800,
// x340-410), and undoing that spoils its pixels. Not for twice: that seldom meets the start
// rules, and a smooth 1080-line render has most of its steps at every second column as well,
// with 1-pixel dithering nearly all (0.998).
inline bool smartSrPixelArt(const float* steps,uint32_t width){
    const double total=std::accumulate(steps,steps+width,0.0);
    for(uint32_t k=3;k<=16;++k){
        if(width%k)continue;
        double at=0.0;for(uint32_t x=k-1;x<width;x+=k)at+=steps[x];
        if(total>0.0&&at>=0.9*total)return true;
    }
    return false;
}
// Strength needed to start. Up to half the source height sharp bilinear pictures have at
// least 0.59 (10 bits), bicubic and Lanczos at most 0.52, 600 lines with native text on 5 %
// of the rows 0.17-0.46. Above it the knots are closer than two source samples and the
// pattern fades: at least 0.46 at 1130 lines, 0.32 at 1480, 0.26 at 1700. Native pictures
// and screenshots have at most 0.09.
inline double smartSrKnotsStart(double ratio){return ratio<=0.5?0.55:std::max(0.2,0.45-1.1*(ratio-0.5));}
// Blurred and dark pictures are weaker, so less keeps the height in use.
inline double smartSrKnotsKeep(double ratio){return std::max(0.12,0.55*smartSrKnotsStart(ratio));}
// The candidate nearest to the height the knots show, none when they do not show one.
// errors: as for smartSrDecide. leastHeight: RTX Video SR enlarges up to 4x.
inline SmartSrTarget smartSrNearest(const SmartSrKnots& knots,const SmartSrErrors& errors,
                                    uint32_t leastHeight=0,SmartSrTarget current={}){
    constexpr size_t n=kSmartSrCandidates.size();
    if(!(knots.strength>=smartSrKnotsKeep(knots.ratio)))return {};
    const auto distance=[&](size_t i){return std::abs(double(kSmartSrCandidates[i])-knots.height);};
    size_t first=n,at=n,held=n;
    for(size_t i=0;i<n;++i){
        if(!std::isfinite(errors[i])||kSmartSrCandidates[i]<leastHeight)continue;
        if(first==n)first=i;
        if(at==n||distance(i)<=distance(at))at=i;
        if(current.scaler==SmartSrScaler::Bilinear&&kSmartSrCandidates[i]==current.height)held=i;
    }
    if(at==n)return {};
    // A candidate's own height is the residuals' to find. The lowest one is not: no
    // candidate below it gives it a knee.
    if(at!=first&&distance(at)<1.0)return {};
    // Between two candidates (5.9 % off at most) the one in use stays, so a render height
    // that moves around the middle does not switch back and forth.
    if(held!=n&&distance(held)<=0.08*knots.height)at=held;
    if(at!=held&&knots.strength<smartSrKnotsStart(knots.ratio))return {};
    if(!(errors[at]<=0.02))return {};  // as a fit: a pattern of the picture itself is no enlargement
    return {kSmartSrCandidates[at],SmartSrScaler::Bilinear,distance(at)>=1.0};
}
// Equal votes needed to act: dropping the height in use for none takes longer
// than finding one, so a few unclear frames do not switch it off.
inline uint32_t smartSrVotesNeeded(SmartSrTarget vote,SmartSrTarget current){
    return !vote.height&&current.height?kSmartSrOffStreak:kSmartSrProbeStreak;
}
// Nothing above the limit (EnhancementSettings::smartSrLimit, 0: any).
inline SmartSrTarget smartSrWithin(SmartSrTarget target,uint32_t limit){
    return limit&&target.height>limit?SmartSrTarget{}:target;
}
// Dynamic resolution may never give three equal votes. The last votes for a height tell:
// with three changes among eight the render height keeps moving, and the highest of the last
// three is used. Too high a height only leaves SR less to do, too low a one drops detail, so
// it goes up with the next probe and down after three. One wrong vote makes two changes, a
// new scene one; both keep the rule of equal votes.
struct SmartSrMovingVotes {
    static constexpr size_t kVotes=8,kChanges=3,kHighest=3;
    std::array<SmartSrTarget,kVotes> last{};  // newest first
    size_t count=0;
    void add(SmartSrTarget vote,SmartSrTarget current){
        if(!vote.height){if(!current.height)count=0;return;}  // to start, the votes have to follow each other
        std::copy_backward(last.begin(),last.end()-1,last.end());
        last[0]=vote;count=std::min(count+1,kVotes);
    }
    // The height to use while it moves; none while it does not.
    SmartSrTarget height() const{
        size_t changes=0,aligned=0;
        for(size_t i=0;i<count;++i){
            aligned+=last[i].scaler==SmartSrScaler::Aligned2x;
            changes+=i&&last[i].height!=last[i-1].height;
        }
        // A frame of soft detail may pass for an aligned 2x one and counts as its height. Mostly
        // aligned ones are an output of 1080 lines, which does not move.
        if(changes<kChanges||aligned*2>=count)return {};
        uint32_t highest=0;
        for(size_t i=0;i<kHighest;++i)highest=std::max(highest,last[i].height);
        return {highest,SmartSrScaler::Bilinear,true};  // most frames have another height
    }
};
// What smart SR does with the votes of one graph, probe after probe: the extent follows equal
// votes, and moving ones under dynamic resolution. Votes for one height and scaler are equal
// whether the render has exactly that height or one near it (limited): around a candidate
// dynamic resolution gives both in turn. limited changes once three votes in a row say so.
struct SmartSrVotes {
    struct Action { bool act=false,moving=false; SmartSrTarget target{}; };
    SmartSrMovingVotes moving{};
    SmartSrTarget last{};
    uint32_t streak=0,limitedVotes=0;    // limitedVotes: of the last three equal ones, newest in bit 0
    std::optional<SmartSrTarget> done{}; // what this streak was acted on with
    Action add(SmartSrTarget vote,SmartSrTarget current){
        if(vote.height!=last.height||vote.scaler!=last.scaler){streak=limitedVotes=0;done.reset();}
        ++streak;limitedVotes=((limitedVotes<<1)|uint32_t(vote.limited))&7u;last=vote;
        moving.add(vote,current);
        // After the height stopped moving its equal votes have to settle it again: the moving
        // rule only knows bilinear and limited.
        if(const SmartSrTarget m=vote.height?moving.height():SmartSrTarget{};m.height){done.reset();return {true,true,m};}
        if(streak<smartSrVotesNeeded(vote,current))return {};
        SmartSrTarget settled=vote;
        settled.limited=limitedVotes==7u||(limitedVotes&&(!done||done->limited));
        if(done&&*done==settled)return {};  // act, and log, once per settled verdict
        done=settled;if(!vote.height)moving={};
        return {true,false,settled};
    }
};
// Source row probed for row r (both probe shaders use the same formula).
inline uint32_t smartSrProbeRow(uint32_t r,uint32_t height){
    return height/10+uint32_t(uint64_t(r)*(height*8/10)/kSmartSrProbeRows);
}

// Largest error recovering an interior render signal from its own upscale
// with these taps.
inline double smartSrSelfCheck(const SmartSrAxis& axis){
    if(axis.taps.empty())return 1.0;
    std::vector<double> a(axis.lowLength),y(axis.highLength);
    for(uint32_t i=0;i<axis.lowLength;++i)a[i]=0.5+0.35*std::sin(i*0.73)+0.15*std::cos(i*2.11);
    for(uint32_t j=0;j<axis.highLength;++j){
        if(axis.scaler==SmartSrScaler::Aligned2x){
            for(int i=int(j/2)-3;i<=int(j/2)+4;++i)
                y[j]+=smartSrAlignedWeight(j,i)*a[size_t(std::clamp(i,0,int(axis.lowLength)-1))];
            continue;
        }
        if(axis.scaler==SmartSrScaler::Lanczos2){
            int first;std::array<double,4> w;smartSrLanczos(j,axis.highLength,axis.lowLength,first,w);
            for(int k=0;k<4;++k)y[j]+=w[size_t(k)]*a[size_t(std::clamp(first+k,0,int(axis.lowLength)-1))];
            continue;
        }
        int i0,i1;double w0,w1;smartSrBilinear(j,axis.highLength,axis.lowLength,i0,w0,i1,w1);
        y[j]=w0*a[i0]+w1*a[i1];
    }
    double worst=0.0;
    for(uint32_t i=16;i+16<axis.lowLength;++i){
        const auto& taps=axis.taps[i%axis.q];
        const int base=int(smartSrCentre(i,axis.p,axis.q))-kSmartSrTapOrigin;
        double v=0.0;
        for(uint32_t t=0;t<kSmartSrTaps;++t)v+=taps[t]*y[std::clamp(base+int(t),0,int(axis.highLength)-1)];
        worst=std::max(worst,std::abs(v-a[i]));
    }
    return worst;
}
}
