#include "HdrColor.hlsli"
Texture2D<float4> rgb : register(t0);
#ifdef VEYRA_RECORD_HUD
Texture2D<float4> subOverlay : register(t1);
Texture2D<float4> hudOverlay : register(t2);
SamplerState linearClamp : register(s1);
#endif
RWTexture2D<float> yPlane : register(u0);
RWTexture2D<float2> uvPlane : register(u1);
cbuffer Constants : register(b0) {
    uint width; uint height; uint2 reserved;
    uint sourceWidth; uint sourceHeight; uint2 padding;
#ifdef VEYRA_RECORD_HUD
    float4 subRect; // normLeft, normTop, normWidth, normHeight; z <= 0 disables
    float4 hudRect; // normLeft, normTop, normWidth, normHeight; z <= 0 disables
#endif
};
// reserved.x = HDR/PQ target, reserved.y = output dither step in coded units
// (asfloat), so the colour grade's quantisation error becomes noise instead of
// banding. 0 keeps the exact legacy behaviour for every ungraded path.
float3 convert(float3 c) {
    if(reserved.x){
        float y=dot(c,float3(.2627,.6780,.0593));
        return round(float3(64+876*y,512+896*(c.b-y)/1.8814,512+896*(c.r-y)/1.4746))*64.0/65535.0;
    }
    float y=dot(c,float3(0.2126,0.7152,0.0722));
    return float3((16+219*y)/255.0, (128+224*(c.b-y)/1.8556)/255.0, (128+224*(c.r-y)/1.5748)/255.0);
}
#ifdef VEYRA_RECORD_HUD
// Qt and SubtitleOverlay supply premultiplied sRGB. Match preview blending in SDR;
// in HDR blend in linear scRGB light (1.0 = 80 nits) with configurable reference white (default 203 nits).
float3 blendOverlay(float3 c, Texture2D<float4> tex, float4 rect, float2 uv, uint hdrMode) {
    if (rect.z <= 0.0 || rect.w <= 0.0) return c;
    const float2 localUv = (uv - rect.xy) / rect.zw;
    if (any(localUv < 0.0) || any(localUv > 1.0)) return c;
    const float4 over = tex.SampleLevel(linearClamp, localUv, 0);
    if (over.a <= 1e-5) return c;
    if (hdrMode == 0) return saturate(c * (1.0 - over.a) + over.rgb);
    const float3 srgb = saturate(over.rgb / over.a);
    const float3 overLight = select(srgb <= 0.04045, srgb / 12.92, pow((srgb + 0.055) / 1.055, 2.4));
    const float nits = asfloat(padding.x) > 0.0 ? asfloat(padding.x) : 203.0;
    return lerp(c, overLight * (nits / 80.0), over.a);
}
#endif
float3 inputColor(uint2 p) {
    float3 c=rgb[p].rgb;
#ifdef VEYRA_RECORD_HUD
    if (subRect.z > 0.0 || hudRect.z > 0.0) {
        const float2 extent = float2(sourceWidth ? sourceWidth : width,
                                     sourceHeight ? sourceHeight : height);
        const float2 uv = (float2(p) + 0.5) / extent;
        if (reserved.x == 0) {
            c = saturate(c);
            c = blendOverlay(c, subOverlay, subRect, uv, 0);
            c = blendOverlay(c, hudOverlay, hudRect, uv, 0);
            return c;
        }
        float3 linearBg = reserved.x == 1 ? c : HdrDecodePq(c);
        linearBg = blendOverlay(linearBg, subOverlay, subRect, uv, reserved.x);
        linearBg = blendOverlay(linearBg, hudOverlay, hudRect, uv, reserved.x);
        return HdrEncodePq(linearBg);
    }
#endif
    return reserved.x==1?HdrEncodePq(c):saturate(c);
}
[numthreads(16,16,1)]
void main(uint3 id:SV_DispatchThreadID){
    if(id.x>=width||id.y>=height)return;
    // Export leaves the source extent zero and supplies an even-sized texture.
    const uint2 last = uint2(sourceWidth ? sourceWidth : width,
                             sourceHeight ? sourceHeight : height) - 1u;
    const uint2 pixel = min(id.xy, last);
    const float ditherStep=asfloat(reserved.y);
    const float3 color = inputColor(pixel);
    yPlane[id.xy]=convert(color).x+OutputDither(pixel,ditherStep);
    if((id.x&1)==0&&(id.y&1)==0){
        const float3 c = (color + inputColor(min(pixel + uint2(1,0), last)) +
            inputColor(min(pixel + uint2(0,1), last)) +
            inputColor(min(pixel + uint2(1,1), last))) * 0.25;
        uvPlane[id.xy/2]=convert(saturate(c)).yz+OutputDither(id.xy/2,ditherStep);
    }
}
