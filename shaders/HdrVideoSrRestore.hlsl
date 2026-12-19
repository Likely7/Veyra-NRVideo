#include "HdrColor.hlsli"
Texture2D<float4> hdrBase:register(t0);
Texture2D<float4> proxyInput:register(t1);
Texture2D<float4> proxyOutput:register(t2);
RWTexture2D<float4> outputTex:register(u0);
// Root constants as the callers bind them: [4] a float, [5]/[6] the extent of
// hdrBase/proxyInput the SR read (smart SR: its render extent, the top-left of
// source-sized textures); 0 uses the whole texture. [7] proxyWhite: 0 for
// HdrProxy/HdrRestore; smart SR on HDR10 passes the white of its SmartSrProxy.
// Smart SR always enlarges, so its base is enlarged in PQ codes, as the console
// enlarges its own HDR10 picture. Enlarged in linear light, bright pixels spread over
// the edge: dark strokes on a 211-nit HOME background kept 70-79 % of their area,
// bright ones on black grew to 109 %.
cbuffer RestoreConstants:register(b0){uint4 extents;float mode;uint baseWidth,baseHeight;float proxyWhite;};
float3 Decode(float3 c){return select(c<=.04045,c/12.92,pow((c+.055)/1.055,2.4));}
// Smart SR adds what RTX Video SR changed against a bilinear enlargement of its own input
// to that PQ-enlarged base: the console's stroke weight with SR's edges. Below the knee
// the proxy is linear, so the change adds in light exactly; above it the base stays.
// The result stays between the darkest and the brightest of the four render pixels
// around it. Past them SR rings: above, a bright rim beside dark strokes; below, a dark
// outline round grey shapes and dark dots where strokes end or cross, which turned grey
// settings text into thin pen lines and read as sharpening (play test 2026-12-19).
// Both sides of an edge must get SR: keeping the base on the bright side of strokes
// (tried to hold grey text's weight in light) left every edge as wide as the console's,
// and the next play test saw no SR at all. RTX Video SR's own output, used as it is,
// turns grey text into near-black lines and thin rules into dotted ones.
float3 SmartRestore(float3 base,float3 reference,float3 enhanced,float white,float3 darkest,float3 brightest){
    const float gate=1-smoothstep(.9,.995,max(max(reference.r,reference.g),reference.b));
    const float3 b=HdrTo2020(base);
    const float3 restored=base+HdrTo709(max(b+HdrTo2020((enhanced-reference)*(white/80.0)*gate),0)-b);
    return clamp(restored,min(darkest,base),max(brightest,base));
}
// SR sharpens in sRGB codes: an edge keeps its mean in codes but gets brighter in light,
// so grey text kept 61 % of its ink (settings page). The mean of the change over 5x5
// output pixels is taken back off (gated like the change, then bounded as above): SR
// keeps the shape, the console keeps how much light the area has (grey text 87 %, HOME
// 95-106 %, a play test saw SR on HOME and in a game). Each 16x16 group works out the
// change over its tile and a 2-pixel apron once, in groupshared memory.
struct SmartPixel{float3 base,restored,lo,hi;float gate;};
SmartPixel SmartAt(int2 o,uint w,uint h,uint sw,uint sh,bool coded){
    o=clamp(o,int2(0,0),int2(w,h)-1);
    float2 pos=(float2(o)+.5)*float2(sw,sh)/float2(w,h)-.5;
    int2 q=int2(floor(pos)),last=int2(sw,sh)-1;float2 f=frac(pos);
    float3 base=0,proxy=0,darkest=1e30,brightest=-1e30;
    for(int y=0;y<2;++y)for(int x=0;x<2;++x){
        int2 p=clamp(q+int2(x,y),int2(0,0),last);
        float weight=(x?f.x:1-f.x)*(y?f.y:1-f.y);
        const float3 tap=hdrBase[p].rgb;darkest=min(darkest,tap);brightest=max(brightest,tap);
        base+=(coded?HdrEncodePq(tap):tap)*weight;
        proxy+=proxyInput[p].rgb*weight;
    }
    if(coded)base=HdrDecodePq(base);
    const float3 reference=Decode(proxy);
    SmartPixel r;r.gate=1-smoothstep(.9,.995,max(max(reference.r,reference.g),reference.b));
    r.base=base;r.lo=min(darkest,base);r.hi=max(brightest,base);
    r.restored=SmartRestore(base,reference,Decode(proxyOutput[o].rgb),proxyWhite,darkest,brightest);
    return r;
}
static const int kApron=2,kSpan=16+2*kApron;
groupshared float3 smartChange[kSpan*kSpan];
[numthreads(16,16,1)]void main(uint3 id:SV_DispatchThreadID,uint3 group:SV_GroupID,uint index:SV_GroupIndex,uint3 local:SV_GroupThreadID){
    uint w,h,sw,sh;outputTex.GetDimensions(w,h);hdrBase.GetDimensions(sw,sh);
    if(baseWidth&&baseHeight){sw=min(sw,baseWidth);sh=min(sh,baseHeight);}
    const bool coded=baseWidth&&baseHeight;
    if(proxyWhite>0){
        const int2 origin=int2(group.xy)*16-kApron;
        for(uint i=index;i<uint(kSpan*kSpan);i+=256){
            const SmartPixel n=SmartAt(origin+int2(i%kSpan,i/kSpan),w,h,sw,sh,coded);
            smartChange[i]=n.restored-n.base;
        }
        GroupMemoryBarrierWithGroupSync();
        if(id.x>=w||id.y>=h)return;
        float3 mean=0;
        for(int y=0;y<=2*kApron;++y)for(int x=0;x<=2*kApron;++x)mean+=smartChange[(local.y+y)*kSpan+local.x+x];
        mean/=float((2*kApron+1)*(2*kApron+1));
        const SmartPixel c=SmartAt(int2(id.xy),w,h,sw,sh,coded);
        outputTex[id.xy]=float4(clamp(c.restored-mean*c.gate,c.lo,c.hi),1);
        return;
    }
    if(id.x>=w||id.y>=h)return;
    float2 pos=(float2(id.xy)+.5)*float2(sw,sh)/float2(w,h)-.5;
    int2 q=int2(floor(pos)),last=int2(sw,sh)-1;float2 f=frac(pos);
    float3 base=0,proxy=0;
    for(int y=0;y<2;++y)for(int x=0;x<2;++x){
        int2 p=clamp(q+int2(x,y),int2(0,0),last);
        float weight=(x?f.x:1-f.x)*(y?f.y:1-f.y);
        const float3 tap=hdrBase[p].rgb;
        base+=(coded?HdrEncodePq(tap):tap)*weight;
        proxy+=proxyInput[p].rgb*weight;
    }
    if(coded)base=HdrDecodePq(base);
    outputTex[id.xy]=float4(HdrRestore(base,coded?HdrProxy(base):Decode(proxy),Decode(proxyOutput[id.xy].rgb)),1);
}
