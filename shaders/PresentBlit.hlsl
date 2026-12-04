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
    // 64 = 输出前加抖动（12 位源量化到 10 位交换链时抑制色带）。
    // 64 = dither before output (suppresses banding when a 12-bit source is quantised
    // onto a 10-bit swapchain). 1024 = 8-bit SDR resample dither (display only).
    float4 srcDims; // z flags: 1=sRGB encode, 2=fine, 4=PQ encode, 8=SDR white, 16=HDR curve, 32=PQ, 64/128=rotation, 256=alpha, 512=10-bit dither, 1024=8-bit resample dither
    float4 dstDims; // x/y=client extent z/w=view center
    // Custom: static HDR brightness curve, applied on absolute nits before the PQ
    // encode. See veyra/engine/HdrOutputTuning.h for the contract; every field is
    // a no-op at its default (lift 0, mid 203, start 0, cap 0).
    float4 curve0;  // x=shadow lift EV, y=shadow range nits, z=mid-gray nits, w=highlight start nits
    float4 curve1;  // x=roll-off scale nits, y=peak cap nits (0 = off)
};

// Lift the shadows without touching the highlights, move the mid-gray reference
// with the peak held fixed, then roll off and cap the top end.
float HdrCurveLuminance(float nits, float4 c0, float4 c1)
{
    if (c0.x != 0.0 && c0.y > 0.0) {
        const float w = saturate(1.0 - nits / c0.y);
        nits *= 1.0 + w * w * (exp2(c0.x) - 1.0);
    }
    if (c0.z > 0.0 && abs(c0.z - 203.0) > 0.5) {
        const float peak = c1.y > 0.0 ? c1.y : 1000.0;
        if (peak > c0.z + 1.0) {
            const float g = log(c0.z / peak) / log(203.0 / peak);
            nits = peak * pow(max(nits / peak, 0.0), g);
        }
    }
    if (c0.w > 0.0 && c1.x > 0.0 && nits > c0.w) nits = c0.w + (nits - c0.w) / (1.0 + (nits - c0.w) / c1.x);
    if (c1.y > 0.0) nits = min(nits, c1.y);
    return nits;
}

float3 HdrCurve(float3 nits, float4 c0, float4 c1)
{
    // A per-channel gamma/knee changes hue and clipping negative scRGB removes
    // BT.2020 colors outside BT.709. Apply one luminance gain to all components.
    const float y = dot(nits, float3(.212639, .715169, .072192));
    if (y <= 1e-6) return nits;
    float3 mapped = nits * (HdrCurveLuminance(y, c0, c1) / y);
    if (c1.y > 0.0) {
        const float3 rgb2020 = HdrTo2020(mapped);
        const float peak = max(max(rgb2020.r, rgb2020.g), rgb2020.b);
        if (peak > c1.y) mapped *= c1.y / peak;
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
    [unroll]for(int i=0;i<8;++i){
        const float w=(i<4?wx0[i]:wx1[i-4])*wy;
        const float4 c=sourceTex.SampleLevel(linearClamp,(float2(i<4?px0[i]:px1[i-4],y)+0.5)/size,0);
        sum+=c*w;
        const bool used=w!=0.0;
        peak=used?max(peak,max(c.r,max(c.g,c.b))):peak;
        if(center&&i>=2&&i<=5&&used){lo=min(lo,c);hi=max(hi,c);}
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
    [unroll]for(int y=0;y<4;++y){
        [unroll]for(int x=0;x<4;++x){
            int2 q=clamp(base+int2(x-1,y-1),int2(0,0),last);
            result+=sourceTex.Load(int3(q,0))*wx[x]*wy[y];
        }
    }
    // Bound cubic lobes to the local 2x2 neighborhood to avoid bright/dark
    // halos. Keep negative/HDR values when present in the actual neighborhood.
    float4 a=sourceTex.Load(int3(clamp(base,int2(0,0),last),0));
    float4 b=sourceTex.Load(int3(clamp(base+int2(1,0),int2(0,0),last),0));
    float4 c=sourceTex.Load(int3(clamp(base+int2(0,1),int2(0,0),last),0));
    float4 d=sourceTex.Load(int3(clamp(base+int2(1,1),int2(0,0),last),0));
    return clamp(result,min(min(a,b),min(c,d)),max(max(a,b),max(c,d)));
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
    // scRGB, 1.0 = 80 nits), before the transfer function is encoded.
    if(flags&16)color.rgb=HdrCurve(color.rgb*80.0,curve0,curve1)/80.0;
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
