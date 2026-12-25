// GPU subtitle & GameSub HUD overlay compositor.
// Draws a tight-cropped quad over dstRect with SDR, scRGB, HDR10 PQ linear-light
// background blend, or HDR10 PQ standalone premultiplied UI output (XeSS).
#include "HdrColor.hlsli"

Texture2D<float4> overlayTex : register(t0);
Texture2D<float4> bgTex : register(t1);
SamplerState linearClamp : register(s0);

cbuffer OverlayConstants : register(b0)
{
    float4 dstRect;   // x=left, y=top, z=width, w=height in RT pixels
    float2 rtSize;    // width, height of destination RT
    float2 bgOrigin;  // pixel offset of bgTex origin = floor(dstRect.xy) for mode == 2
    uint mode;        // 0=SDR, 1=scRGB, 2=HDR10 PQ linear blend over bgTex, 3=HDR10 PQ standalone UI
    float hdrOverlayNits; // HDR reference white in nits for sRGB overlays (default 203.0)
    uint2 reserved;
};

struct VSOut
{
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
};

VSOut vsMain(uint vertex : SV_VertexID)
{
    static const float2 kUv[6] = {
        float2(0.0, 0.0), float2(1.0, 0.0), float2(0.0, 1.0),
        float2(1.0, 0.0), float2(1.0, 1.0), float2(0.0, 1.0),
    };
    const float2 uv = kUv[vertex];
    const float2 px = dstRect.xy + uv * dstRect.zw;
    const float2 ndc = float2((px.x / rtSize.x) * 2.0 - 1.0, 1.0 - (px.y / rtSize.y) * 2.0);
    VSOut o;
    o.pos = float4(ndc, 0.0, 1.0);
    o.uv = uv;
    return o;
}

float3 srgbToLinear(float3 c)
{
    return select(c <= 0.04045, c / 12.92, pow(max((c + 0.055) / 1.055, 0.0), 2.4));
}

float4 psMain(VSOut input) : SV_Target
{
    const float4 over = overlayTex.Sample(linearClamp, input.uv);
    if (over.a <= 1e-5) discard;

    if (mode == 0u) {
        return saturate(over);
    }

    const float3 srgb = saturate(over.rgb / over.a);
    const float nits = hdrOverlayNits > 0.0 ? hdrOverlayNits : 203.0;
    const float3 hudLin = srgbToLinear(srgb) * (nits / 80.0);

    if (mode == 1u) {
        return float4(hudLin * over.a, over.a);
    }

    if (mode == 2u) {
        uint bgW = 0, bgH = 0;
        bgTex.GetDimensions(bgW, bgH);
        const int2 maxCoord = int2(max(int(bgW) - 1, 0), max(int(bgH) - 1, 0));
        const int2 bgCoord = clamp(int2(floor(input.pos.xy - bgOrigin)), int2(0, 0), maxCoord);
        const float3 bgPq = bgTex.Load(int3(bgCoord, 0)).rgb;
        const float3 bgLin = HdrDecodePq(bgPq);
        return float4(HdrEncodePq(lerp(bgLin, hudLin, over.a)), 1.0);
    }

    // mode == 3u: HDR10 PQ standalone premultiplied UI for XeSS exclusionUiTarget_
    return float4(HdrEncodePq(hudLin) * over.a, over.a);
}
