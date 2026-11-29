#include "HdrColor.hlsli"
#include "NrProtection.hlsli"
#include "NrCorrection.hlsli"
Texture2D<float4> baseTex:register(t0);
Texture2D<float4> nrInput:register(t1);
Texture2D<float4> nrFinal:register(t2);
RWTexture2D<float4> outputTex:register(u0);
cbuffer Params:register(b0){
    float total;float darken;float brighten;float color;float luminance;float protectionEnabled;float featherPixels;float unused;float4 regions[4];
    float correctionEnabled;float hueProtection;float chromaProtection;float highlightProtection;
    float localCompression;float temporalStability;float correctionAutomatic;float correctionPad;
    float neutralProtection;float colorRetention;float luminanceRetention;float shadowProtection;
    float stackLimit;float stackDetail;float stackStrength;float residualStack;
    float outputEncodeMode;float outputDitherStep;
}
void WriteFinalOutput(uint2 pos,float4 value){
    if(outputEncodeMode>1.5){
        outputTex[pos]=float4(HdrEncodePq(value.rgb)+OutputDither(pos,outputDitherStep),value.a);
        return;
    }
    if(outputEncodeMode>0.5){
        const float3 c=max(value.rgb,0.0);
        outputTex[pos]=float4(select(c<=0.0031308,c*12.92,1.055*pow(c,1.0/2.4)-0.055)+OutputDither(pos,outputDitherStep),value.a);
        return;
    }
    outputTex[pos]=value;
}
static const float3 kResidualLuma=float3(0.2126,0.7152,0.0722);

float stackDetailWeight(int2 p,int2 last,float center){
    float4 neighbors=float4(
        dot(nrInput[int2(max(p.x-1,0),p.y)].rgb,kResidualLuma),
        dot(nrInput[int2(min(p.x+1,last.x),p.y)].rgb,kResidualLuma),
        dot(nrInput[int2(p.x,max(p.y-1,0))].rgb,kResidualLuma),
        dot(nrInput[int2(p.x,min(p.y+1,last.y))].rgb,kResidualLuma));
    float4 contrasts=abs(neighbors-center)/max(max(abs(neighbors),abs(center)),0.0625);
    return smoothstep(0.02,0.20,max(max(contrasts.x,contrasts.y),max(contrasts.z,contrasts.w)));
}
// Extrapolating a negative linear-light residual can cross zero even when
// both input images contain shadow detail. Continue below the unboosted
// endpoint with a positive, tangent-matched curve instead of hard clipping.
// Identity and 0..1 mixing remain exact. Signed HDR gamut components remain
// signed; this is a residual-strength safeguard, not an input/output gamma.
float shadowSafe(float base,float rawDelta,float requestedDelta){
    float anchorDelta=min(rawDelta,0.0);
    float anchor=base+anchorDelta;
    if(base>=0&&anchor>0&&requestedDelta<anchorDelta)
        return anchor/(1.0+(anchorDelta-requestedDelta)/anchor);
    return base+requestedDelta;
}
// Bilateral resampling of the change uses the preserved high-resolution base
// as the edge guide. It never interpolates the high-resolution base itself.
[numthreads(16,16,1)] void main(uint3 id:SV_DispatchThreadID){
    uint w,h,nw,nh;baseTex.GetDimensions(w,h);nrInput.GetDimensions(nw,nh);
    if(id.x>=w||id.y>=h)return;
    float4 base=baseTex[id.xy];
    if(residualStack>0){
        if(stackStrength==0){WriteFinalOutput(id.xy,base);return;}
        float3 original=nrInput[id.xy].rgb;
        if(!all(isfinite(base.rgb))||!all(isfinite(original))||all(base.rgb==original)){
            WriteFinalOutput(id.xy,base);return;
        }
        // Perceptual Oklab residual stacking: reuses upstream NR's change without
        // raw linear RGB clipping (which turns dark shadows cyan/magenta and clips
        // highlights to white/yellow). Tangent-matched shadow/highlight curves +
        // hue-locked chroma rebasing + constant-hue gamut mapping keep SDR/HDR natural.
        bool hdr=unused>0.5;
        float unit=NrUnit(hdr);
        float ceiling=NrCeiling(max(base.rgb,original),hdr);
        float cbrtCeiling=hdr?pow(ceiling,1.0/3.0):1.0;
        float3 o=NrLinearToLab(original/unit);
        float3 b=NrLinearToLab(base.rgb/unit);
        float3 dLab=b-o;
        float dL=dLab.x*(dLab.x<0?darken:brighten)*stackStrength*0.65;
        float2 dC=dLab.yz*color*stackStrength*0.45;
        // 以本段入口画面的局部亮度对比度选择细节，默认不读取邻域。
        [branch] if(stackDetail>0){
            float detailW=lerp(1.0,stackDetailWeight(int2(id.xy),int2(nw,nh)-1,dot(original,kResidualLuma)),stackDetail);
            dL*=detailW;
            dC*=detailW;
        }
        // Soft-limit excessive residual excursions; stackLimit [0..1] tightens the knee.
        float lumaKnee=lerp(0.18,0.06,saturate(stackLimit));
        dL*=NrSoftScale(abs(dL),lumaKnee,lumaKnee);
        float baseChroma=length(b.yz);
        float chromaKnee=lerp(0.014+0.18*baseChroma,0.005+0.08*baseChroma,saturate(stackLimit));
        dC*=NrSoftScale(length(dC),chromaKnee,chromaKnee*1.5);
        float newL=b.x;
        if(dL<0.0&&b.x>0.0){
            newL=b.x/(1.0+(-dL)/max(b.x,1e-4));
        }else if(dL>0.0&&b.x<cbrtCeiling){
            float room=cbrtCeiling-b.x;
            newL=cbrtCeiling-room/(1.0+dL/max(room,1e-4));
        }
        // Rebase upstream chroma to new lightness so darkening/brightening preserves hue.
        float2 rebasedC=b.yz*(newL/max(b.x,1e-4));
        float2 newC=rebasedC+dC;
        if(baseChroma>1e-4){
            float2 n=b.yz/baseChroma;
            float hueLock=smoothstep(0.0,0.025,baseChroma)*0.75;
            newC=lerp(newC,n*max(dot(newC,n),0.0),hueLock);
        }
        float3 result=NrMapLab(float3(newL,newC),ceiling,hdr,cbrtCeiling)*unit;
        WriteFinalOutput(id.xy,float4(hdr?result:max(0.0,result),base.a));
        return;
    }
    float protection=NrProtection(float2(id.xy)+0.5,uint2(w,h),protectionEnabled,featherPixels,regions);
    if(total==0||protection>=1){WriteFinalOutput(id.xy,base);return;}
    float3 delta;
    if(w==nw&&h==nh){
        // 1:1 native NR extent: exact direct tap (8 loads -> 2 loads/px, bit-exact).
        delta=nrFinal[id.xy].rgb-nrInput[id.xy].rgb;
    }else{
        float2 pos=(float2(id.xy)+0.5)*float2(nw,nh)/float2(w,h)-0.5;
        int2 origin=(int2)floor(pos);float2 f=frac(pos);delta=0;float weights=0;
        [unroll] for(int y=0;y<2;++y)[unroll] for(int x=0;x<2;++x){
            int2 q=clamp(origin+int2(x,y),int2(0,0),int2(nw-1,nh-1));
            float3 low=nrInput[q].rgb;
            float weight=(x?f.x:1-f.x)*(y?f.y:1-f.y);
            weight/=1+16*dot(abs(base.rgb-low),float3(0.2126,0.7152,0.0722));
            delta+=(nrFinal[q].rgb-low)*weight;weights+=weight;
        }
        delta/=max(weights,1e-6);
    }
    float3 rawDelta=delta;
    if(darken!=1||brighten!=1)delta=min(delta,0)*darken+max(delta,0)*brighten;
    if(color!=1||luminance!=1){float dy=dot(delta,float3(0.2126,0.7152,0.0722));delta=dy*luminance+(delta-dy)*color;}
    delta*=total*(1-protection);
    float3 result=float3(shadowSafe(base.r,rawDelta.r,delta.r),
                         shadowSafe(base.g,rawDelta.g,delta.g),
                         shadowSafe(base.b,rawDelta.b,delta.b));
    [branch] if(correctionEnabled>0.5)
        result=NrApplyCorrection(base.rgb,result,unused>0.5,hueProtection,chromaProtection,highlightProtection,localCompression,
            neutralProtection,colorRetention,luminanceRetention,shadowProtection);
    WriteFinalOutput(id.xy,float4(unused>0.5?result:max(0,result),base.a));
}
