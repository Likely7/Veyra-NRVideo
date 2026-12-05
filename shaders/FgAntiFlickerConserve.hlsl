// SPDX-License-Identifier: GPL-3.0-or-later
// FgAntiFlickerConserve: Pass 2 on each generated frame.
//   Restores physical linear-light luminance lost to nonlinear (sRGB / ST.2084 PQ)
//   blending (Jensen's inequality) on moving fine detail such as foliage, using a
//   motion-safe target bounded by min(lowA, lowB) on fast-moving edges so there is
//   zero overshoot on camera pans, fades, or scene cuts, and bit-exact identity on
//   stationary scenes. Scalar linear-RGB gain preserves exact chromaticity / hue.

Texture2D<float4> scratchIn : register(t0);
Texture2D<float2> realLowA : register(t1);
Texture2D<float2> realLowB : register(t2);
Texture2D<float> genLow : register(t3);
ByteAddressBuffer disableFlag : register(t4);
RWTexture2D<float4> genOut : register(u0);
SamplerState sPoint : register(s0);
SamplerState sLinear : register(s1);

cbuffer Constants : register(b0) {
    uint workW;
    uint workH;
    uint gridW;
    uint gridH;
    uint outputMode; // 0=SDR sRGB, 1=scRGB linear FP16 (1=80 nits), 2=HDR10 ST.2084 PQ
    uint flags;      // bit1=checkDisableFlag
    float interpT;   // subframe interpolation phase in (0, 1)
    float maxGain;   // safety ceiling (default 1.35)
};

float3 srgbToLinear(float3 c) {
    float3 x = saturate(c);
    return select(x <= 0.04045, x / 12.92, pow((x + 0.055) / 1.055, 2.4));
}

float3 linearToSrgb(float3 l) {
    float3 x = saturate(l);
    return saturate(select(x <= 0.0031308, x * 12.92, 1.055 * pow(max(x, 0.0), 1.0 / 2.4) - 0.055));
}

// Direct ST.2084 PQ <-> BT.2020 normalized linear [0..1] (1.0 = 10000 nits).
float3 pqToLinear2020(float3 pq) {
    float3 p = pow(saturate(pq), 32.0 / 2523.0);
    float3 num = max(p - 3424.0 / 4096.0, 0.0);
    float3 den = max(2413.0 / 128.0 - (2392.0 / 128.0) * p, 1e-6);
    return pow(num / den, 16384.0 / 2610.0);
}

float3 linear2020ToPq(float3 lin) {
    float3 p = pow(saturate(lin), 2610.0 / 16384.0);
    return pow((3424.0 / 4096.0 + (2413.0 / 128.0) * p) / (1.0 + (2392.0 / 128.0) * p), 2523.0 / 32.0);
}

float2 sampleTent2(Texture2D<float2> tex, float2 uv, float2 invGrid) {
    const float2 h = 0.5 * invGrid;
    float2 v = tex.SampleLevel(sLinear, uv + float2(-h.x, -h.y), 0.0);
    v += tex.SampleLevel(sLinear, uv + float2( h.x, -h.y), 0.0);
    v += tex.SampleLevel(sLinear, uv + float2(-h.x,  h.y), 0.0);
    v += tex.SampleLevel(sLinear, uv + float2( h.x,  h.y), 0.0);
    return 0.25 * v;
}

float sampleTent1(Texture2D<float> tex, float2 uv, float2 invGrid) {
    const float2 h = 0.5 * invGrid;
    float v = tex.SampleLevel(sLinear, uv + float2(-h.x, -h.y), 0.0);
    v += tex.SampleLevel(sLinear, uv + float2( h.x, -h.y), 0.0);
    v += tex.SampleLevel(sLinear, uv + float2(-h.x,  h.y), 0.0);
    v += tex.SampleLevel(sLinear, uv + float2( h.x,  h.y), 0.0);
    return 0.25 * v;
}

[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if ((flags & 2u) != 0u && disableFlag.Load(0u) != 0u) return;
    if (id.x >= workW || id.y >= workH) return;

    const float4 pxVal = scratchIn.Load(int3(id.xy, 0));
    if (!all(isfinite(pxVal.rgb))) {
        genOut[id.xy] = pxVal;
        return;
    }

    const float2 invGrid = float2(1.0 / float(gridW), 1.0 / float(gridH));
    const float2 uv = (float2(float(id.x), float(id.y)) + 0.5) / (float2(float(gridW), float(gridH)) * 16.0);

    const float lowA = sampleTent2(realLowA, uv, invGrid).x;
    const float2 bSample = sampleTent2(realLowB, uv, invGrid);
    const float lowB = bSample.x;
    const float motion = bSample.y;
    const float lowG = sampleTent1(genLow, uv, invGrid);

    const float motionGate = smoothstep(0.004, 0.020, motion);
    // Luminance floors in each mode's native units:
    //   HDR10 PQ: nits (1 nit floor, 5 nit agree scale)
    //   scRGB FP16: 1=80 nits (0.0125 = 1 nit, 0.0625 = 5 nits)
    //   SDR sRGB: [0..1] linear (0.005 floor, 0.020 agree scale)
    const float epsFloor = (outputMode == 2u) ? 1.0 : (outputMode == 1u ? 0.0125 : 0.005);
    const float epsAgree = (outputMode == 2u) ? 5.0 : (outputMode == 1u ? 0.0625 : 0.020);

    const float lerpTarget = lerp(lowA, lowB, interpT);
    const float minAB = min(lowA, lowB);
    // When lowA and lowB agree (slow pan / textured foliage), conserve toward lerpTarget.
    // When a high-contrast object sweeps across the tile (fast pan / fade), clamp target
    // down to min(lowA, lowB) so we only restore genuine Jensen darkening, never overshoot.
    const float agree = 1.0 - saturate(abs(lowA - lowB) / max(lerpTarget, epsAgree) * 1.75);
    const float safeTarget = lerp(minAB, lerpTarget, agree);

    const float rawGain = clamp(safeTarget / max(lowG, epsFloor), 1.0, maxGain);
    const float darkGate = smoothstep(epsFloor * 1.5, epsFloor * 8.0, lowG);
    const float effGain = 1.0 + (rawGain - 1.0) * darkGate * motionGate;

    // Bit-exact fast path when no luminance compensation is required.
    if (effGain <= 1.0001) {
        genOut[id.xy] = pxVal;
        return;
    }

    float3 outRgb = pxVal.rgb;
    if (outputMode == 2u) {
        const float3 lin = pqToLinear2020(pxVal.rgb);
        const float maxComp = max(lin.r, max(lin.g, lin.b));
        const float pixelGain = (maxComp > 1e-6) ? max(1.0, min(effGain, 1.0 / maxComp)) : effGain;
        outRgb = linear2020ToPq(lin * pixelGain);
    } else if (outputMode == 1u) {
        outRgb = pxVal.rgb * effGain;
    } else {
        const float3 lin = srgbToLinear(pxVal.rgb);
        const float maxComp = max(lin.r, max(lin.g, lin.b));
        const float pixelGain = (maxComp > 1e-6) ? max(1.0, min(effGain, 1.0 / maxComp)) : effGain;
        outRgb = linearToSrgb(lin * pixelGain);
    }

    genOut[id.xy] = float4(outRgb, pxVal.a);
}
