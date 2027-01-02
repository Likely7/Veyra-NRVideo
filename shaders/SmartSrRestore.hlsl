#include "HdrColor.hlsli"
// Smart SR: puts what RTX Video SR made of the render back on it and keeps the weight the
// console's own picture gives dark strokes. On HDR10 SR read an SDR proxy (SmartSrProxy), on
// SDR the render's own sRGB codes.
Texture2D<float4> hdrBase:register(t0);      // the render, linear; top-left baseWidth x baseHeight
Texture2D<float4> proxyInput:register(t1);   // in sRGB codes, as SR read it
Texture2D<float4> proxyOutput:register(t2);
Texture2D<float4> console:register(t3);      // the source picture the render was taken out of
RWTexture2D<float4> outputTex:register(u0);
// aligned: 1 where the source's scaler put its samples on the render's (aligned 2x), half a
// source pixel up and left of where SR puts them. proxyWhite: nits, 0 on SDR.
cbuffer RestoreConstants:register(b0){uint4 extents;float aligned;uint baseWidth,baseHeight;float proxyWhite;};
static const float kCodes=proxyWhite>0?80.0/proxyWhite:1;                  // linear to the codes' light
float Luma(float3 c){return dot(c,float3(.2126,.7152,.0722));}
// The console's light where SR drew the same thing. Compared half a pixel off, the weight below
// went to the upper left side of every stroke and left a bright rim on the lower right.
// The same happened wherever the output is no whole multiple of the source (1440 lines to 4K)
// and the sample was not taken at the output pixel's centre.
float ConsoleLight(int2 o,float2 size,float2 outputSize){
    const float2 pos=(float2(o)+.5)*size/outputSize-.5-(aligned>0?.5:0);
    const int2 last=int2(size)-1,a=int2(floor(pos)),p=clamp(a,int2(0,0),last),q=clamp(a+1,int2(0,0),last);const float2 f=pos-a;
    return lerp(lerp(Luma(console[p].rgb),Luma(console[int2(q.x,p.y)].rgb),f.x),
                lerp(Luma(console[int2(p.x,q.y)].rgb),Luma(console[q].rgb),f.x),f.y);
}
float3 Decode(float3 c){return select(c<=.04045,c/12.92,pow((c+.055)/1.055,2.4));}
float3 Encode(float3 c){const float3 a=abs(c);return sign(c)*select(a<=.0031308,a*12.92,1.055*pow(max(a,1e-9),1/2.4)-.055);}
// What SR changed against a bilinear enlargement of its own input, added to the same
// enlargement of the HDR render. All of it in sRGB codes, the curve SR works on: on an edge
// the two enlargements cancel and SR's own edge is left. A base mixed in PQ codes left the
// difference of the two curves behind, in step with the render's pixels: uneven strokes.
// SR's colour is taken too: it sharpens the capture's 4:2:0 chroma. Above the knee of the
// proxy the enlarged render stays.
float3 Restore(int2 o,uint w,uint h,uint sw,uint sh){
    const float2 pos=(float2(o)+.5)*float2(sw,sh)/float2(w,h)-.5;
    const int2 q=int2(floor(pos)),last=int2(sw,sh)-1;const float2 f=frac(pos);
    float3 base=0,proxy=0,darkest=1e30,brightest=-1e30;
    for(int y=-1;y<3;++y)for(int x=-1;x<3;++x){
        const int2 p=clamp(q+int2(x,y),int2(0,0),last);
        const float3 tap=hdrBase[p].rgb;darkest=min(darkest,tap);brightest=max(brightest,tap);
        if(any(int2(x,y)<0)||any(int2(x,y)>1))continue;
        const float weight=(x?f.x:1-f.x)*(y?f.y:1-f.y);
        base+=Encode(tap*kCodes)*weight;
        proxy+=proxyInput[p].rgb*weight;
    }
    const float gate=proxyWhite>0?1-smoothstep(.9,.995,Decode(max(max(proxy.r,proxy.g),proxy.b)).r):1;
    const float3 code=base+(proxyOutput[o].rgb-proxy)*gate;
    // Within the 4x4 render pixels around it: past them SR rings (a bright rim beside dark
    // strokes, near-black outlines and dots in grey ones). Within the nearest four only, thin
    // slanted strokes changed their strength from pixel to pixel.
    return clamp(sign(code)*Decode(abs(code))/kCodes,darkest,brightest);
}
// SR draws dark strokes on a bright page thinner than the console: its edges are narrower and
// the page beside them is brighter, so small text kept 68-78 % of its weight in light and
// looked faint. Each edge is moved outwards by a part of a pixel (towards the darkest of the
// 3x3 around it) until the neighbourhood has the console's light. The distance comes from
// blurred means, so a stroke stays as even as SR drew it. Only where dark strokes lie on a
// bright page (no bright skew; dense small text has next to none): light text on dark is not
// weaker than the console's.
static const int kTile=32,kReach=6,kSpan=kTile+2*kReach,kColor=kTile+2,kNode=8,kNodes=kTile/kNode+1;
static const float kBlur[6]={.2006,.1770,.1216,.0651,.0271,.0088};   // sigma 2
groupshared uint gLight[kSpan*kSpan];      // luma as two halves: restored, console
groupshared uint gLoss[kSpan*kSpan];       // luma as two halves: restored-console, restored-darkest
groupshared uint gRow[kTile*kSpan];        // gLoss blurred along x
groupshared uint2 gColor[kColor*kColor];   // restored, three halves
groupshared float gDark[kNodes*kNodes];    // 1 where dark strokes lie on a bright page
uint Pack(float2 v){return f32tof16(v.x)|(f32tof16(v.y)<<16);}
float2 Unpack(uint v){return f16tof32(uint2(v&0xffff,v>>16));}
float LightAt(int2 p){return f16tof32(gLight[p.y*kSpan+p.x]&0xffff);}
float3 ColorAt(int n){return f16tof32(uint3(gColor[n].x&0xffff,gColor[n].x>>16,gColor[n].y));}
[numthreads(kTile,kTile,1)]void main(int2 id:SV_DispatchThreadID,int2 group:SV_GroupID,uint index:SV_GroupIndex,int2 local:SV_GroupThreadID){
    uint w,h,sw,sh,cw,ch;outputTex.GetDimensions(w,h);hdrBase.GetDimensions(sw,sh);console.GetDimensions(cw,ch);
    if(baseWidth&&baseHeight){sw=min(sw,baseWidth);sh=min(sh,baseHeight);}
    const int2 origin=group*kTile-kReach,last=int2(w,h)-1;
    const uint cells=kSpan*kSpan,threads=kTile*kTile;uint i;int k;
    for(i=index;i<cells;i+=threads){
        const int2 p=int2(i%kSpan,i/kSpan),c=p-(kReach-1),o=clamp(origin+p,int2(0,0),last);
        const float3 v=Restore(o,w,h,sw,sh);
        gLight[i]=Pack(float2(Luma(v),ConsoleLight(o,float2(cw,ch),float2(w,h))));
        if(all(c>=0)&&all(c<kColor))gColor[c.y*kColor+c.x]=uint2(Pack(v.rg),f32tof16(v.b));
    }
    GroupMemoryBarrierWithGroupSync();
    for(i=index;i<cells;i+=threads){
        const int2 p=int2(i%kSpan,i/kSpan);float2 loss=0;
        if(all(p>0)&&all(p<kSpan-1)){
            const float2 here=Unpack(gLight[i]);
            const float side=min(min(LightAt(p+int2(1,0)),LightAt(p-int2(1,0))),min(LightAt(p+int2(0,1)),LightAt(p-int2(0,1))));
            const float corner=min(min(LightAt(p+1),LightAt(p-1)),min(LightAt(p+int2(1,-1)),LightAt(p+int2(-1,1))));
            loss=here.x-float2(here.y,min(here.x,min(side,lerp(here.x,corner,.7))));
        }
        gLoss[i]=Pack(loss);
    }
    if(index<uint(kNodes*kNodes)){
        const int2 c=int2(index%kNodes,index/kNodes)*kNode+kReach;float3 m=0;float sum=0;
        for(int y=-kReach;y<kReach;++y)for(int x=-kReach;x<kReach;++x){
            const float weight=exp(-((x+.5)*(x+.5)+(y+.5)*(y+.5))/32);
            const float v=Encode(max(Unpack(gLight[(c.y+y)*kSpan+c.x+x]).y*kCodes,0).xxx).x;
            m+=weight*float3(v,v*v,v*v*v);sum+=weight;
        }
        m/=sum;
        gDark[index]=1-smoothstep(-.1,.5,(m.z-3*m.x*m.y+2*m.x*m.x*m.x)/pow(max(m.y-m.x*m.x,1e-5),1.5));
    }
    GroupMemoryBarrierWithGroupSync();
    for(i=index;i<uint(kTile*kSpan);i+=threads){
        const int at=int(i/kTile*kSpan+i%kTile)+kReach;float2 sum=0;
        for(k=-5;k<=5;++k)sum+=kBlur[abs(k)]*Unpack(gLoss[at+k]);
        gRow[i]=Pack(sum);
    }
    GroupMemoryBarrierWithGroupSync();
    if(any(id>last))return;
    float2 loss=0;for(k=-5;k<=5;++k)loss+=kBlur[abs(k)]*Unpack(gRow[(local.y+kReach+k)*kTile+local.x]);
    const float2 at=(float2(local)+.5)/kNode;const int2 node=int2(at);const float2 f=at-node;const int d=node.y*kNodes+node.x;
    const float dark=lerp(lerp(gDark[d],gDark[d+1],f.x),lerp(gDark[d+kNodes],gDark[d+kNodes+1],f.x),f.y);
    // The darkest neighbour as a whole: the least of each channel is a colour of neither side,
    // near-black between blue and yellow or red and green.
    const int n=(local.y+1)*kColor+local.x+1;const float3 c=ColorAt(n);
    float3 darkest=c;float least=Luma(c);
    for(int y=-1;y<2;++y)for(int x=-1;x<2;++x){
        const float3 v=x&&y?lerp(c,ColorAt(n+y*kColor+x),.7):ColorAt(n+y*kColor+x);
        const float light=Luma(v);
        if(light<least){least=light;darkest=v;}
    }
    outputTex[id]=float4(lerp(c,darkest,saturate(loss.x/max(loss.y,1e-3))*dark),1);
}
