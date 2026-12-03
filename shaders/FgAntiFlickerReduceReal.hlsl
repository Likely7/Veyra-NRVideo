// SPDX-License-Identifier: GPL-3.0-or-later
// FgAntiFlickerReduceReal: reduces a real frame into a 1/16 grid (16x16 blocks) of
//   x = mean physical linear luminance (SDR: [0..1], scRGB: 1=80 nits, HDR10 PQ: nits [0..10000])
//   y = mean encoded abs-diff against the previous real frame (0 on reset)
// Both channels are stored in R16G16_FLOAT for universal hardware bilinear filtering.

Texture2D<float4> curReal : register(t0);
Texture2D<float4> prevReal : register(t1);
RWTexture2D<float2> outLow : register(u0);

cbuffer Constants : register(b0) {
    uint workW;
    uint workH;
    uint gridW;
    uint gridH;
    uint outputMode; // 0=SDR sRGB, 1=scRGB linear FP16 (1=80 nits), 2=HDR10 ST.2084 PQ
    uint resetFlag;  // 1 on first frame / scene reset (no previous frame)
    uint pad0;
    uint pad1;
};

groupshared float sLuma[256];
groupshared float sDiff[256];
groupshared float sCount[256];

float3 srgbToLinear(float3 c) {
    float3 x = saturate(c);
    return select(x <= 0.04045, x / 12.92, pow((x + 0.055) / 1.055, 2.4));
}

// Direct ST.2084 PQ -> BT.2020 linear luminance in nits [0..10000].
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

float perceptualDiff(float3 a, float3 b) {
    if (outputMode == 1u) {
        float3 d = abs(a - b) / (0.15 + max(abs(a), abs(b)));
        return (d.r + d.g + d.b) * (1.0 / 3.0);
    }
    float3 d = abs(a - b);
    return (d.r + d.g + d.b) * (1.0 / 3.0);
}

[numthreads(16, 16, 1)]
void main(uint3 gid : SV_GroupID, uint3 gtid : SV_GroupThreadID, uint gidx : SV_GroupIndex) {
    if (gid.x >= gridW || gid.y >= gridH) return;
    const uint px = gid.x * 16u + gtid.x;
    const uint py = gid.y * 16u + gtid.y;

    float yVal = 0.0;
    float dVal = 0.0;
    float valid = 0.0;
    if (px < workW && py < workH) {
        const float3 cur = curReal.Load(int3(px, py, 0)).rgb;
        if (all(isfinite(cur))) {
            yVal = linearLuma(cur);
            if (resetFlag == 0u) {
                const float3 prev = prevReal.Load(int3(px, py, 0)).rgb;
                if (all(isfinite(prev))) {
                    dVal = perceptualDiff(cur, prev);
                }
            }
            valid = 1.0;
        }
    }

    sLuma[gidx] = yVal;
    sDiff[gidx] = dVal;
    sCount[gidx] = valid;
    GroupMemoryBarrierWithGroupSync();

    [unroll] for (uint stride = 128u; stride > 0u; stride >>= 1u) {
        if (gidx < stride) {
            sLuma[gidx] += sLuma[gidx + stride];
            sDiff[gidx] += sDiff[gidx + stride];
            sCount[gidx] += sCount[gidx + stride];
        }
        GroupMemoryBarrierWithGroupSync();
    }

    if (gidx == 0u) {
        const float inv = (sCount[0] > 0.0) ? (1.0 / sCount[0]) : 0.0;
        outLow[gid.xy] = float2(min(sLuma[0] * inv, 60000.0), saturate(sDiff[0] * inv));
    }
}
