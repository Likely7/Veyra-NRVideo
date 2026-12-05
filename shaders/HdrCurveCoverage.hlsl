// Sparse display statistics only: no pixel buffer ever leaves the GPU.
#include "HdrColor.hlsli"
#include "PresentationRotation.hlsli"
Texture2D<float4> sourceTex : register(t0);
RWBuffer<uint> stats : register(u0);
// Custom (2026-12-01): content peak detection histogram.
//
// libplacebo / mpv separate "how bright the display is" (a fixed user setting)
// from "how bright this scene actually is" (measured per frame, mpv's
// hdr-compute-peak). The second one is what lets a dark film stop being
// tone-mapped against a 446-nit ceiling it never approaches.
//
// The samples are already gathered here (64x36 grid), so the histogram is built
// on the GPU and only `kPeakHistogramBins` counters are read back - reading the
// 2304 luminance values back instead would cost far more per probe.
//
// Binning is in PQ, not linear nits: tone mapping and perception are perceptual,
// so a linear axis lets a handful of very bright pixels own the whole upper tail
// and the percentile stops meaning anything.
RWBuffer<uint> peakHistogram : register(u1);
cbuffer Params : register(b0) { float4 srcDims; float4 dstDims; float4 curve0; float4 curve1; };
// curve1.w = CB1's expansion envelope max(M,T), 0 while the expansion is off.
// The source's own values are compared against it so the CPU can decide identity
// for the whole frame; stats[5] counts the samples that fail either bound.
// stats[6] counts the samples that went into the histogram, so the CPU can scale
// the percentile against the real sample count.
#define kPeakHistogramBins 256
[numthreads(8,8,1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (id.x>=64 || id.y>=36) return;
    float2 uv=(float2(id.xy)+0.5)/float2(64,36);
    if(srcDims.w>0){
        float fit=min(dstDims.x/srcDims.x,dstDims.y/srcDims.y)*srcDims.w;
        uv=(uv-.5)*dstDims.xy/(srcDims.xy*fit)+dstDims.zw;
    }
    uint flags=uint(srcDims.z+0.5);
    float3 rgb=0;
    if(all(uv>=0)&&all(uv<=1)){
        uv=PresentationSourceUv(uv,(flags>>6)&3);
        uint width,height;sourceTex.GetDimensions(width,height);
        rgb=sourceTex.Load(int3(min(uint2(uv*float2(width,height)),uint2(width-1,height-1)),0)).rgb;
        if(flags&32)rgb=HdrDecodePq(rgb);
    }
    float3 nits=rgb*80.0;
    float y=dot(nits,float3(.212639,.715169,.072192));
    InterlockedAdd(stats[0],1);
    // Custom (2026-11-30): CB1's whole-picture expansion guard.
    //
    // "A whole-picture GPU guard selects identity if active luminance exceeds M
    //  or any channel exceeds the envelope... There is no per-pixel mixture of
    //  expanded and unexpanded content."
    //
    // curve1.w carries the envelope max(M,T) while the expansion is live; 0 turns
    // the check off. stats[5] counts samples where either test fails. The CPU
    // side then decides identity for the WHOLE frame instead of letting the
    // per-pixel path in PresentBlit skip some pixels and not others.
    //
    // The tolerances are CB1's: 0.01% of the envelope plus 0.001 nit, which
    // absorbs FP32 PQ decode error rather than rejecting almost every frame.
    if(curve1.w>0.0){
        const float envelope=curve1.w;
        const float slack=envelope*1e-4+1e-3;
        const float channel=max(max(nits.r,nits.g),nits.b);
        // `!(x <= c)` rather than `x > c` so a NaN sample counts as a violation
        // instead of silently passing - CB1 fails preparation on nonfinite input.
        if(!(y<=envelope+slack)||!(channel<=envelope+slack))InterlockedAdd(stats[5],1);
    }
    if(!isfinite(y)||y<=1e-6)return;
    InterlockedMax(stats[4],asuint(y));
    // Content peak histogram. Same black cutoff the CPU side uses (0.05 nit), so
    // letterbox bars and dither noise never enter the distribution.
    if(y>0.05){
        // ST 2084 encode, matching nitsToPq on the CPU side.
        const float p=pow(saturate(y/10000.0),2610.0/16384.0);
        const float pq=pow((0.8359375+18.8515625*p)/(1.0+18.6875*p),2523.0/32.0);
        const int bin=clamp(int(pq*float(kPeakHistogramBins-1)+0.5),0,kPeakHistogramBins-1);
        InterlockedAdd(peakHistogram[bin],1);
        InterlockedAdd(stats[6],1);
    }
    if(curve0.x!=0&&curve0.y>0&&y<curve0.y)InterlockedAdd(stats[3],1);
    float before=y;
    if(curve0.x!=0&&curve0.y>0){float w=saturate(1-y/curve0.y);y*=1+w*w*(exp2(curve0.x)-1);}
    // 2026-12-02 (audit H): curve1.y packs ceiling (integer) + shoulder shape
    // (fraction, +0.5 = BT.2390), same as PresentBlit.hlsl. The probe used to
    // read curve1.y raw, which both mis-read the ceiling by 0.5 nit in BT.2390
    // mode and (worse) applied the rational knee to a BT.2390 curve, so the
    // coverage counters described a curve that was not being rendered.
    const float ceiling=floor(curve1.y);
    const int mode=(curve1.y-ceiling>=0.25)?1:0;
    float peak=ceiling>0?ceiling:1000;
    if(curve0.z>0&&abs(curve0.z-203)>.5&&peak>curve0.z+1)y=peak*pow(max(y/peak,0),log(curve0.z/peak)/log(203/peak));
    if(curve0.w>0&&y>curve0.w){
        InterlockedAdd(stats[2],1);
        if(mode==1){
            // Peak = c0.w + c1.x, mirroring PresentBlit.hlsl (audit A/E): in this
            // mode c1.x is `peak - start` without the rollOffPercent factor.
            const float btPeak=curve0.w+curve1.x;
            if(btPeak>curve0.w+1){
                const float ks=saturate(curve0.w/btPeak);
                const float t=saturate(y/btPeak);
                if(t>ks){
                    const float denom=max(1-ks,1e-4);
                    const float x=saturate((t-ks)/denom);
                    const float x2=x*x,x3=x2*x;
                    const float h00=2*x3-3*x2+1,h10=x3-2*x2+x,h01=-2*x3+3*x2;
                    y=btPeak*saturate(h00*ks+h10*(1-ks)+h01);
                }
            }
        } else if(curve1.x>0) y=curve0.w+(y-curve0.w)/(1+(y-curve0.w)/curve1.x);
    }
    bool clipped=ceiling>0&&y>ceiling;
    // PresentBlit also caps the brightest BT.2020 channel to preserve hue.
    if(ceiling>0&&max(max(HdrTo2020(nits*y/before).r,HdrTo2020(nits*y/before).g),HdrTo2020(nits*y/before).b)>ceiling)clipped=true;
    if(clipped)InterlockedAdd(stats[1],1);
}
