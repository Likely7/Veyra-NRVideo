// SPDX-License-Identifier: GPL-3.0-or-later
// FgAntiFlickerUsmReduce: Pass 1 on each generated frame.
//   1) Applies motion-gated, 3x3 cross neighborhood-clamped unsharp mask (zero ringing/halos,
//      bit-exact identity on stationary scenes) into scratchOut.
//   2) Simultaneously reduces post-USM physical linear luminance per 16x16 block into genLowOut.

Texture2D<float4> genIn : register(t0);
Texture2D<float2> realLowCur : register(t1);
ByteAddressBuffer disableFlag : register(t2);
RWTexture2D<float4> scratchOut : register(u0);
RWTexture2D<float> genLowOut : register(u1);
SamplerState sPoint : register(s0);
SamplerState sLinear : register(s1);

cbuffer Constants : register(b0) {
    uint workW;
    uint workH;
    uint gridW;
    uint gridH;
    uint outputMode;    // 0=SDR sRGB, 1=scRGB linear FP16, 2=HDR10 ST.2084 PQ
    uint flags;         // bit1=checkDisableFlag
    float usmStrength;  // default 0.80
    uint pad0;
};

groupshared float4 sTile[18][18];
groupshared float sLuma[256];
groupshared float sCount[256];

float3 srgbToLinear(float3 c) {
    float3 x = saturate(c);
    return select(x <= 0.04045, x / 12.92, pow((x + 0.055) / 1.055, 2.4));
}

float3 pqToNits2020(float3 pq) {
    float3 p = pow(saturate(pq), 32.0 / 2523.0);
    float3 num = max(p - 3424.0 / 4096.0, 0.0);
    float3 den = max(2413.0 / 128.0 - (2392.0 / 128.0) * p, 1e-6);
    return 10000.0 * pow(num / den, 16384.0 / 2610.0);
}

float linearLuma(float3 c) {
    if (outputMode == 2u) {
        return dot(pqToNits2020(c), float3(0.2627, 0.6780, 0.0593));
    }
    if (outputMode == 1u) {
        return max(dot(c, float3(0.2126, 0.7152, 0.0722)), 0.0);
    }
    return dot(srgbToLinear(c), float3(0.2126, 0.7152, 0.0722));
}

float sampleTentMotion(float2 uv, float2 invGrid) {
    const float2 h = 0.5 * invGrid;
    float m = realLowCur.SampleLevel(sLinear, uv + float2(-h.x, -h.y), 0.0).y;
    m += realLowCur.SampleLevel(sLinear, uv + float2( h.x, -h.y), 0.0).y;
    m += realLowCur.SampleLevel(sLinear, uv + float2(-h.x,  h.y), 0.0).y;
    m += realLowCur.SampleLevel(sLinear, uv + float2( h.x,  h.y), 0.0).y;
    return 0.25 * m;
}

[numthreads(16, 16, 1)]
void main(uint3 gid : SV_GroupID, uint3 gtid : SV_GroupThreadID, uint gidx : SV_GroupIndex) {
    if ((flags & 2u) != 0u && disableFlag.Load(0u) != 0u) return;
    if (gid.x >= gridW || gid.y >= gridH) return;

    const int2 tileOrigin = int2(int(gid.x * 16u) - 1, int(gid.y * 16u) - 1);
    const int2 maxPt = int2(int(workW) - 1, int(workH) - 1);

    // Cooperative load of 18x18 neighborhood (16x16 block + 1px apron) into TGSM.
    for (uint k = gidx; k < 324u; k += 256u) {
        const uint lx = k % 18u;
        const uint ly = k / 18u;
        const int2 gp = clamp(tileOrigin + int2(int(lx), int(ly)), int2(0, 0), maxPt);
        sTile[ly][lx] = genIn.Load(int3(gp, 0));
    }
    GroupMemoryBarrierWithGroupSync();

    const uint px = gid.x * 16u + gtid.x;
    const uint py = gid.y * 16u + gtid.y;

    float yVal = 0.0;
    float valid = 0.0;
    if (px < workW && py < workH) {
        const uint cx = gtid.x + 1u;
        const uint cy = gtid.y + 1u;
        const float4 c = sTile[cy][cx];

        const float2 invGrid = float2(1.0 / float(gridW), 1.0 / float(gridH));
        const float2 uv = (float2(float(px), float(py)) + 0.5) / (float2(float(gridW), float(gridH)) * 16.0);
        const float motion = sampleTentMotion(uv, invGrid);
        const float usmGate = smoothstep(0.004, 0.020, motion);

        float3 outRgb = c.rgb;
        if (usmGate > 1e-4 && all(isfinite(c.rgb))) {
            const float3 n = sTile[cy - 1u][cx].rgb;
            const float3 s = sTile[cy + 1u][cx].rgb;
            const float3 w = sTile[cy][cx - 1u].rgb;
            const float3 e = sTile[cy][cx + 1u].rgb;
            const float3 mn = min(min(min(n, s), min(w, e)), c.rgb);
            const float3 mx = max(max(max(n, s), max(w, e)), c.rgb);
            const float3 avg4 = 0.25 * (n + s + w + e);
            outRgb = clamp(c.rgb + (usmStrength * usmGate) * (c.rgb - avg4), mn, mx);
        }

        scratchOut[uint2(px, py)] = float4(outRgb, c.a);
        if (all(isfinite(outRgb))) {
            yVal = linearLuma(outRgb);
            valid = 1.0;
        }
    }

    sLuma[gidx] = yVal;
    sCount[gidx] = valid;
    GroupMemoryBarrierWithGroupSync();

    [unroll] for (uint stride = 128u; stride > 0u; stride >>= 1u) {
        if (gidx < stride) {
            sLuma[gidx] += sLuma[gidx + stride];
            sCount[gidx] += sCount[gidx + stride];
        }
        GroupMemoryBarrierWithGroupSync();
    }

    if (gidx == 0u) {
        const float inv = (sCount[0] > 0.0) ? (1.0 / sCount[0]) : 0.0;
        genLowOut[gid.xy] = min(sLuma[0] * inv, 60000.0);
    }
}
