// PresentBlit: pixel-shader blit of the working frame onto a flip-model
// swapchain back buffer. Flip back buffers may only transition between
// PRESENT and RENDER_TARGET (not UAV), so the present path is a fullscreen
// triangle sample instead of a compute write.

#include "HdrColor.hlsli"
#include "PresentationRotation.hlsli"
#ifdef VEYRA_ADAPTIVE_WIDTH
#include "PresentationAdaptiveWidth.hlsli"
#endif
Texture2D<float4> sourceTex : register(t0);

cbuffer PresentBlitConstants : register(b0)
{
    // 64 = jitter before output (suppresses color banding when 12-bit source quantized to 10-bit swap chain).
    // 64 = dither before output (suppresses banding when a 12-bit source is quantised
    // onto a 10-bit swapchain). 1024 = 8-bit SDR resample dither (display only).
    float4 srcDims; // z flags: 1=sRGB encode, 2=fine, 4=PQ encode, 8=SDR white, 16=HDR curve, 32=PQ, 64/128=rotation, 256=alpha, 512=10-bit dither, 1024=8-bit resample dither
    float4 dstDims; // x/y=client extent z/w=view center
    // Custom: static HDR brightness curve, applied on absolute nits before the PQ
    // encode. See veyra/engine/HdrOutputTuning.h for the contract; every field is
    // a no-op at its default (lift 0, mid 203, start 0, cap 0).
    float4 curve0;  // x=shadow lift EV, y=shadow range nits, z=mid-gray nits, w=highlight start nits
    float4 curve1;  // x=roll-off scale nits, y=peak cap nits (0 = off)
                    // z=adaptive width ratio, w=unused
    // Custom: the per-pixel Dolby Vision expansion's two nits values. Kept in their
    // own float4 because curve1.z carries the adaptive width ratio (a 2.2.2 feature)
    // and the expansion still needs both the master peak and its ceiling.
    float4 extras;  // x=DV master peak nits, y=DV expansion ceiling nits (0 while off)
};

// Custom (Full B): Dolby Vision per-pixel highlight expansion.
//
// 257 entries of "nits of lift", packed four to a float4 (entry k -> k>>2, lane
// k&3) and sent as a constant-buffer root descriptor, not a texture: the host
// rebuilds the whole table every frame, and a dynamic index into a cbuffer is a
// constant load rather than a sampled fetch. The table is derived on the CPU
// (veyra/pipeline/DoviEnhancedCurve.h) from the same L1 levels the follow curve
// uses, so nothing here has to know about Dolby Vision itself.
cbuffer DoviExpansionTable : register(b1)
{
    float4 doviExtra[65];   // 260 floats; entries 0..256 are used
    // CB1's colour restraint: the 65-point circular hue table follows the
    // expansion entries, then the two global coefficients.
    float4 doviHue[17];     // 65 floats used
    float4 doviColor;       // x=chroma, y=saturation, z=1 when the table is live
};


// ST2084 encode, matching cm4NitsToPq on the CPU side.
float DoviPq(float nits)
{
    const float y = pow(saturate(nits / 10000.0), 2610.0 / 16384.0);
    return pow((0.8359375 + 18.8515625 * y) / (1.0 + 18.6875 * y), 2523.0 / 32.0);
}


float DoviExtraAt(int k)
{
    const float4 v = doviExtra[k >> 2];
    const int lane = k & 3;
    return lane == 0 ? v.x : (lane == 1 ? v.y : (lane == 2 ? v.z : v.w));
}

// CB1's cb1_dv_enhanced_pixel: look the lift up by the BT.2020 luminance, turn it
// into a ratio of that luminance, restrain it by the creative anchors' colour
// table, then cap the ratio with a soft knee so the expansion
// never overshoots the display ceiling in a single step. `dvp.x` is the master peak the table is indexed against, `dvp.y`
// the ceiling the picture may reach.

float DoviHueAt(int k)
{
    const float4 v = doviHue[k >> 2];
    const int lane = k & 3;
    return lane == 0 ? v.x : (lane == 1 ? v.y : (lane == 2 ? v.z : v.w));
}

// CB1's chroma gate. The lift is one luminance gain across all three channels, so
// a saturated highlight would carry its colour past what the display can show.
// Returns the fraction of the lift that survives, bounded to [0.65, 1]; neutral
// greys bypass the transform, exactly like doviColorRestraint() on the CPU.
float DoviColorRestraint(float3 nits, float masterNits)
{
    if (doviColor.z < 0.5) return 1.0;
    if (all(nits == nits.rrr)) return 1.0;
    static const float3x3 rgb2lms = {
        0.4122214708, 0.5363325363, 0.0514459929,
        0.2119034982, 0.6806995451, 0.1073969566,
        0.0883024619, 0.2817188376, 0.6299787005
    };
    const float3 lms = mul(rgb2lms, max(nits, 0.0));
    const float3 v = float3(DoviPq(lms.x), DoviPq(lms.y), DoviPq(lms.z));
    const float intensity = dot(v, float3(0.4, 0.4, 0.2));
    if (!(intensity > 1e-6)) return 1.0;
    const float ct = dot(v, float3(4.455, -4.851, 0.396));
    const float cp = dot(v, float3(0.8056, 0.3572, -1.1628));
    const float gate = smoothstep(0.0, 0.15, length(float2(ct, cp)) / intensity);
    const float z = saturate(intensity / DoviPq(masterNits));
    const float pos = (atan2(cp, ct) + 3.14159265) / 6.2831853 * 64.0;
    // clamp, not min: atan2 can return NaN for (0,0) input, and min() would keep a
    // negative index that reads doviHue out of bounds. idx+1 below needs 0..63.
    const int idx = clamp(int(pos), 0, 63);
    const float frac = saturate(pos - float(idx));
    const float hue = lerp(DoviHueAt(idx), DoviHueAt(idx + 1), frac);
    const float severity = doviColor.x * abs(2.0 * z - 1.0) + doviColor.y + hue;
    return max(0.65, 1.0 / (1.0 + 0.5 * gate * severity));
}

float3 DoviExpand(float3 nits, float4 dvp)
{
    const float y = dot(nits, float3(.2627, .6780, .0593));
    // Custom: the negated comparisons are the NaN-safe form. "y <= 10.0" is false
    // for NaN, so a NaN pixel (16F working texture, FG/NR/XeSS upstream may produce
    // one) would fall through, saturate(NaN) is undefined, and int(u) can be negative
    // - which indexes the b1 constant buffer out of bounds. "!(y > 10.0)" is true for
    // NaN and returns early, exactly like the CPU reference in DoviEnhancedCurve.h.
    if (!(y > 10.0) || !(dvp.x > 10.0)) return nits;
    const float u = saturate((y - 10.0) / max(dvp.x - 10.0, 1e-3)) * 256.0;
    // clamp, not min: min() would keep a negative index if u ever came out negative.
    const int index = clamp(int(u), 0, 255);
    float extra = lerp(DoviExtraAt(index), DoviExtraAt(index + 1), u - float(index));
    if (!(extra > 0.0)) return nits;
    // CB1 applies the colour gate before the soft knee.
    extra *= DoviColorRestraint(nits, dvp.x);
    // The knee is measured on the brightest channel, so a saturated highlight is
    // protected exactly like a neutral one.
    const float peak = max(max(nits.r, nits.g), nits.b);
    const float headroom = max(0.0, dvp.y / max(peak, 1e-3) - 1.0);
    const float knee = 0.9 * headroom, width = 0.1 * headroom;
    float delta = extra / y;   // the lift as a multiple of this pixel's luminance
    if (delta > knee) {
        const float tail = delta - knee;
        delta = knee + (width + tail > 0.0 ? width * tail / (width + tail) : 0.0);
    }
    return nits * (1.0 + delta);
}

// Lift the shadows without touching the highlights, move the mid-gray reference
// with the peak held fixed, then roll off and cap the top end.
float HdrCurveLuminance(float nits, float4 c0, float4 c1)
{
    // c1.y packs the ceiling in its integer part and the shoulder shape in its
    // fraction (+0.5 = BT.2390). Unpack once, up front: the mid-gray gamma below
    // needs the ceiling before the shoulder does. It used to live in c1.w, but
    // c1.w is the DV guard's envelope and is overwritten every frame, so the
    // shape never survived a real playback.
    const float ceiling = floor(c1.y);
    const int mode = (c1.y - ceiling >= 0.25) ? 1 : 0;
    if (c0.x != 0.0 && c0.y > 0.0) {
        const float w = saturate(1.0 - nits / c0.y);
        nits *= 1.0 + w * w * (exp2(c0.x) - 1.0);
    }
    if (c0.z > 0.0 && abs(c0.z - 203.0) > 0.5) {
        const float peak = ceiling > 0.0 ? ceiling : 1000.0;
        if (peak > c0.z + 1.0) {
            const float g = log(c0.z / peak) / log(203.0 / peak);
            nits = peak * pow(max(nits / peak, 0.0), g);
        }
    }
    // Custom (2026-12-01): highlight roll-off shape, selectable like mpv's
    // --tone-mapping. c1.w carries the mode (the slot was always 0.0 before):
    //   0 = the original rational soft knee (Veyra's own, kept as the default so
    //       every saved setting renders exactly as before)
    //   1 = BT.2390 Hermite-spline roll-off, the construction mpv's `bt2390` uses
    //
    // Both start compressing at c0.w and reach the ceiling smoothly; only the
    // shape between them differs. The rational knee's falloff is tuned by
    // rollOffPercent (c1.x); BT.2390 derives the whole segment from (knee, peak)
    // and therefore ignores c1.x.
    if (c0.w > 0.0 && nits > c0.w) {
        if (mode == 1) {
            // ITU-R BT.2390 EETF, Hermite-spline segment.
            //
            // Over [knee, peak] the curve must leave the knee with slope 1 (so the
            // detail just below it is untouched) and arrive at the peak with slope 0.
            // Writing x for the position across that segment, the cubic Hermite
            // basis gives
            //     P(x) = h00*ks + h10*(1-ks) + h01*1 + h11*0
            // with ks the knee as a fraction of the peak and the (1-ks) factor on the
            // entry tangent converting a slope of 1 into x-space.
            //
            // Solved exactly, this simplifies to the closed form below - evaluated
            // numerically before writing it down: monotonic, f(ks)=ks, f(1)=1, and
            // f'(ks)=1. It is NOT a smoothstep (that differs by ~0.013 mid-segment),
            // which is why the Hermite form is written out rather than approximated.
            //
            // 2026-12-02 (audit A/E): the peak is c0.w + c1.x, NOT the hard ceiling.
            // c1.x is `peak - start` in this mode (the CPU stops multiplying by
            // rollOffPercent here), and that `peak` is the one followDovi /
            // content-peak actually computed for this frame. Reading the ceiling
            // instead pinned the shoulder to the 1000-nit fallback whenever the
            // user had not set a hard cap, which is exactly when the dynamic
            // closing point matters most. The hard ceiling still applies at the end.
            const float peak = c0.w + c1.x;
            if (peak > c0.w + 1.0) {
                const float ks = saturate(c0.w / peak);
                const float t = saturate(nits / peak);
                if (t > ks) {
                    const float denom = max(1.0 - ks, 1e-4);
                    const float x = saturate((t - ks) / denom);
                    const float x2 = x * x;
                    const float x3 = x2 * x;
                    const float h00 = 2.0 * x3 - 3.0 * x2 + 1.0;
                    const float h10 = x3 - 2.0 * x2 + x;
                    const float h01 = -2.0 * x3 + 3.0 * x2;
                    const float spline = h00 * ks + h10 * (1.0 - ks) + h01;
                    nits = peak * saturate(spline);
                }
            }
        } else if (c1.x > 0.0) {
            nits = c0.w + (nits - c0.w) / (1.0 + (nits - c0.w) / c1.x);
        }
    }
    if (ceiling > 0.0) nits = min(nits, ceiling);
    return nits;
}

float3 HdrCurve(float3 nits, float4 c0, float4 c1)
{
    // A per-channel gamma/knee changes hue and clipping negative scRGB removes
    // BT.2020 colors outside BT.709. Apply one luminance gain to all components.
    const float y = dot(nits, float3(.212639, .715169, .072192));
    if (y <= 1e-6) return nits;
    float3 mapped = nits * (HdrCurveLuminance(y, c0, c1) / y);
    // Same unpacking as HdrCurveLuminance: c1.y is ceiling (+0.5 if BT.2390).
    const float ceiling = floor(c1.y);
    if (ceiling > 0.0) {
        const float3 rgb2020 = HdrTo2020(mapped);
        const float peak = max(max(rgb2020.r, rgb2020.g), rgb2020.b);
        if (peak > ceiling) mapped *= ceiling / peak;
    }
    return mapped;
}

SamplerState linearClamp : register(s0);

struct VSOut
{
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
};

VSOut vsMain(uint vertexId : SV_VertexID)
{
    VSOut o;
    const float2 uv = float2((vertexId << 1) & 2, vertexId & 2);
    o.pos = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    o.uv = uv;
    return o;
}

float4 CubicWeights(float t)
{
    float t2=t*t,t3=t2*t;
    return float4(-0.5*t+t2-0.5*t3,1.0-2.5*t2+1.5*t3,
                  0.5*t+2.0*t2-1.5*t3,-0.5*t2+0.5*t3);
}

#include "Lanczos2AA.hlsli"

// Up to 2:1 along one source axis the widened kernel covers at most eight
// texels: two in the left negative lobe, up to four in the positive lobe, two
// in the right negative lobe. Four taps, each pairing texels of one lobe, so
// one bilinear fetch blends each pair exactly. pos: tap positions in texels.
void MinifyAxis(float p,float scale,out float4 pos,out float4 weight)
{
    const float invScale=1.0/scale;
    const float first=floor(p-scale)+1.0;   // first texel of the positive lobe
    const float count=ceil(p+scale)-first;  // texels in it: 1..4
    const float4 start=float4(first-2.0,first,first+2.0,first+count);
    const float4 a=Lanczos2Weight((start-p)*invScale)*float4(1.0,1.0,count>=3.0?1.0:0.0,1.0);
    const float4 b=Lanczos2Weight((start+1.0-p)*invScale)*float4(1.0,count>=2.0?1.0:0.0,count>=4.0?1.0:0.0,1.0);
    weight=a+b;
    pos=start+select(weight!=0.0,b/weight,0.0);
}

// Anti-ringing for linear-light HDR: next to a highlight far above SDR white
// (scRGB output filters linear values, 1.0 = 80 nits) a negative lobe would
// draw a dark ring, so where any fetched sample exceeds 1.0 the result is held
// within the range of the positive-lobe samples. SDR-range pictures, and PQ
// surfaces whose code values never exceed 1.0, keep both Lanczos lobes.
float4 HoldRinging(float4 value,float4 lo,float4 hi,float peak)
{
    return peak>1.0?clamp(value,lo,hi):value;
}

// 16 fetches for any shrink up to 2:1 (4K on a 1440p or 1080p screen).
float4 MinifySampleFast(float2 p,float2 scale,float2 size)
{
    float4 px,wx,py,wy;
    MinifyAxis(p.x,scale.x,px,wx);
    MinifyAxis(p.y,scale.y,py,wy);
    float4 sum=0,lo=1e30,hi=-1e30;float peak=0;
    [unroll]for(int j=0;j<4;++j){
        [unroll]for(int i=0;i<4;++i){
            const float w=wx[i]*wy[j];
            if(w!=0.0){
                const float4 c=sourceTex.SampleLevel(linearClamp,(float2(px[i],py[j])+0.5)/size,0);
                sum+=c*w;
                peak=max(peak,max(c.r,max(c.g,c.b)));
                if(i>=1&&i<=2&&j>=1&&j<=2){lo=min(lo,c);hi=max(hi,c);}
            }
        }
    }
    return HoldRinging(sum/(dot(wx,1.0)*dot(wy,1.0)),lo,hi,peak);
}

// 2:1 to 4:1 (a large frame in a small window): the same lobe pairing with
// up to four left, eight positive and four right texels, 64 fetches.
void MinifyAxis8(float p,float scale,out float4 pos0,out float4 w0,out float4 pos1,out float4 w1)
{
    const float invScale=1.0/scale;
    const float first=floor(p-scale)+1.0;
    const float count=ceil(p+scale)-first;  // positive-lobe texels: 1..8
    const float right=first+count;
    const float4 s0=float4(first-4.0,first-2.0,first,first+2.0);
    const float4 s1=float4(first+4.0,first+6.0,right,right+2.0);
    const float4 a0=Lanczos2Weight((s0-p)*invScale)*float4(1.0,1.0,1.0,count>=3.0?1.0:0.0);
    const float4 b0=Lanczos2Weight((s0+1.0-p)*invScale)*float4(1.0,1.0,count>=2.0?1.0:0.0,count>=4.0?1.0:0.0);
    const float4 a1=Lanczos2Weight((s1-p)*invScale)*float4(count>=5.0?1.0:0.0,count>=7.0?1.0:0.0,1.0,1.0);
    const float4 b1=Lanczos2Weight((s1+1.0-p)*invScale)*float4(count>=6.0?1.0:0.0,count>=8.0?1.0:0.0,1.0,1.0);
    w0=a0+b0;w1=a1+b1;
    pos0=s0+select(w0!=0.0,b0/w0,0.0);
    pos1=s1+select(w1!=0.0,b1/w1,0.0);
}

// One row of the 8x8 pattern: eight taps along x at one y position. Every tap
// is fetched (zero-weight ones add nothing), so the fetches issue together.
void MinifyRow8(float y,float wy,bool center,float4 px0,float4 px1,float4 wx0,float4 wx1,float2 size,
                inout float4 sum,inout float4 lo,inout float4 hi,inout float peak)
{
    if(wy==0.0)return;
    [unroll]for(int i=0;i<8;++i){
        const float w=(i<4?wx0[i]:wx1[i-4])*wy;
        if(w!=0.0){
            const float4 c=sourceTex.SampleLevel(linearClamp,(float2(i<4?px0[i]:px1[i-4],y)+0.5)/size,0);
            sum+=c*w;
            peak=max(peak,max(c.r,max(c.g,c.b)));
            if(center&&i>=2&&i<=5){lo=min(lo,c);hi=max(hi,c);}
        }
    }
}

float4 MinifySampleFast8(float2 p,float2 scale,float2 size)
{
    float4 px0,wx0,px1,wx1,py0,wy0,py1,wy1;
    MinifyAxis8(p.x,scale.x,px0,wx0,px1,wx1);
    MinifyAxis8(p.y,scale.y,py0,wy0,py1,wy1);
    float4 sum=0,lo=1e30,hi=-1e30;float peak=0;
    [unroll]for(int j=0;j<4;++j)MinifyRow8(py0[j],wy0[j],j>=2,px0,px1,wx0,wx1,size,sum,lo,hi,peak);
    [unroll]for(int k=0;k<4;++k)MinifyRow8(py1[k],wy1[k],k<=1,px0,px1,wx0,wx1,size,sum,lo,hi,peak);
    return HoldRinging(sum/((dot(wx0,1.0)+dot(wx1,1.0))*(dot(wy0,1.0)+dot(wy1,1.0))),lo,hi,peak);
}

// Lanczos-2 AA widens by the source texels per output pixel. Detail finer
// than the screen can show is filtered before decimation. Weights are
// normalised and applied in the working frame's own encoding
// (sRGB code values for SDR output, linear for scRGB HDR, PQ for HDR10). Past
// 4:1 (a picture shown in a tiny window) taps that far apart miss the texture
// cache, so the 16-fetch pattern runs at its 2:1 width there: still filtered,
// at a bounded cost (RTX 5070: 4K into 640x360 0.19 ms instead of 0.7 ms).
float4 MinifySample(float2 p,float2 scale,float2 size)
{
    // Derivatives carry rounding, so an exact 2:1 can read 2.0000002.
    const float widest=max(scale.x,scale.y);
    if(widest<=2.001||widest>4.001)return MinifySampleFast(p,min(scale,2.0),size);
    return MinifySampleFast8(p,min(scale,4.0),size);
}

// Magnification and 1:1: a texel-exact copy when the grids line up, otherwise a
// Catmull-Rom cubic bounded to the local 2x2. Until 2026-11-18 only PS5 Remote
// Play presented through here; every other source was magnified bilinearly (soft).
float4 MagnifySample(float2 p,int2 last)
{
    if(all(abs(p-round(p))<0.0005))return sourceTex.Load(int3(clamp(int2(round(p)),int2(0,0),last),0));
    int2 base=int2(floor(p));float2 t=frac(p);
    float4 wx=CubicWeights(t.x),wy=CubicWeights(t.y);
    float4 result=0;
    float4 cMin=float4(1e30,1e30,1e30,1e30),cMax=float4(-1e30,-1e30,-1e30,-1e30);
    [unroll]for(int y=0;y<4;++y){
        [unroll]for(int x=0;x<4;++x){
            int2 q=clamp(base+int2(x-1,y-1),int2(0,0),last);
            float4 s=sourceTex.Load(int3(q,0));
            result+=s*wx[x]*wy[y];
            if((x==1||x==2)&&(y==1||y==2)){cMin=min(cMin,s);cMax=max(cMax,s);}
        }
    }
    // Bound cubic lobes to the local 2x2 neighborhood captured above (-4 Loads).
    return clamp(result,cMin,cMax);
}

// Ordered dither for the 12 -> 10 bit quantisation.
//
// The reconstruction produces 12 bits and the swapchain takes 10 (R10G10B10A2_UNORM).
// A 16-float texture is written by the shader and the hardware truncates it to 10 bits
// when the swapchain is resolved, so a smooth gradient that crosses one 10-bit step
// shows as a visible band. Adding a sub-LSB offset before that truncation turns the
// step into noise the eye averages away.
//
// The pattern is an 8x8 interleaved gradient noise (Jimenez 2014): cheap, no texture,
// and its visual character is stable under motion - a random offset would crawl.
// The amplitude is exactly one 10-bit step (1/1023) scaled to the shader's output
// domain, so the dither never moves a value by more than half a step either way.
float DitherOffset(uint2 pixel)
{
    float noise = frac(52.9829189 * frac(dot(float2(pixel), float2(0.06711056, 0.00583715))));
    return (noise - 0.5) / 1023.0;
}

// Half an 8-bit code, held just inside the UNORM rounding boundary so a
// value that is already an exact code stays that code. Filtered resamples
// land between codes; this turns the step into stable screen-space noise.
// One extra arithmetic sequence in the existing blit. No pass, no fetch.
float SdrResampleDither(uint2 pixel)
{
    float noise = frac(52.9829189 * frac(dot(float2(pixel), float2(0.06711056, 0.00583715))));
    return (noise - 0.5) * (0.998 / 255.0);
}

float4 psMain(VSOut input) : SV_Target
{
    // zoom==0 retains the original contract for diagnostic harness callers.
    float2 uv=input.uv;
    bool outside=false;
    if(srcDims.w>0){
        float fit=min(dstDims.x/srcDims.x,dstDims.y/srcDims.y)*srcDims.w;
        uv=(input.uv-.5)*dstDims.xy/(srcDims.xy*fit)+dstDims.zw;
        outside=any(uv<0)||any(uv>1);
    }
    uint flags=uint(srcDims.z+0.5);
#ifdef VEYRA_ADAPTIVE_WIDTH
    uv.x=PresentationRemapWidth(uv.x,curve1.z);
#endif
    uv=PresentationSourceUv(uv,(flags>>6)&3);
    // Texel position and its screen derivatives, taken before the letterbox exit
    // so every pixel of a quad still has them (derivatives in divergent flow are
    // undefined; the old cubic path measured them after it).
    uint width,height;sourceTex.GetDimensions(width,height);
    const float2 size=float2(width,height);
    const float2 p=uv*size-0.5;
    const float2 dx=ddx(p),dy=ddy(p);
    if(outside)return float4(0,0,0,(flags&256)?0:1);
    float4 color;
    bool resampled=true;
    if(flags&2){
        // Source texels per output pixel along each source axis (a quarter turn
        // swaps which screen axis drives which).
        const float2 scale=max(abs(dx),abs(dy));
        const int2 last=int2(width,height)-1;
        const bool magnify=all(scale<1.001);
        color=magnify?MagnifySample(p,last):MinifySample(p,max(scale,1.0),size);
        // 1:1 aligned pixels are a texel load. Leave them byte-exact.
        resampled=!magnify||any(abs(p-round(p))>=0.0005);
    }else color=sourceTex.SampleLevel(linearClamp,uv,0);
    if((flags&256)&&color.a>1e-6)color.rgb/=color.a;
    if(flags&32)color.rgb=HdrDecodePq(color.rgb);
    if(flags&8)color.rgb*=203.0/80.0; // SDR comparison white in an HDR output.
    // Custom: static HDR curve, on absolute nits (the working space is linear
    // scRGB, 1.0 = 80 nits), before the transfer function is encoded. The
    // per-pixel Dolby Vision expansion runs first, in the source's own nits, so
    // the curve then rolls off the expanded highlight instead of the original one.
    if(flags&16){
        float3 nits=color.rgb*80.0;
        // Custom (2026-11-30): CB1's whole-picture guard. The expansion either
        // applies to the entire frame or to none of it - "there is no per-pixel
        // mixture of expanded and unexpanded content". `extras.z` is that
        // per-frame verdict (0 = identity, 1 = expand), produced by the
        // DoviExpandGuard pass below from a bound check over every pixel.
        // Before this, a frame whose bright pixels saturated the envelope still
        // had its dark pixels lifted, which is exactly the mixture CB1 forbids.
        if((flags&1024)&&extras.z>0.5)nits=DoviExpand(nits,float4(extras.x,extras.y,0,0));
        color.rgb=HdrCurve(nits,curve0,curve1)/80.0;
    }
    if(flags&1){float3 c=max(color.rgb,0);color.rgb=lerp(1.055*pow(c,1.0/2.4)-0.055,c*12.92,step(c,0.0031308));}
    if(flags&4)color.rgb=HdrEncodePq(color.rgb);
    if(flags&256)color.rgb*=color.a;
    // Custom dither (moved off 256, which now carries the alpha round trip): the
    // offset belongs after the transfer encode, where one 10-bit step is exact.
    if(flags&512){
        const int2 p=int2(input.pos.xy);
        color.rgb=saturate(color.rgb+DitherOffset(uint2(p)));
    }
    // SDR swapchain is 8-bit. Dither only pixels the scaler actually mixed,
    // and only while every channel is still an SDR code. HDR values above 1
    // and exact 1:1 copies are left alone. The 8-bit video frame, screenshots
    // and the virtual camera do not go through this write.
    if((flags&1024)&&resampled&&all(color.rgb<=1.0001)){
        color.rgb=saturate(color.rgb+SdrResampleDither(uint2(input.pos.xy)));
    }
    return color;
}
