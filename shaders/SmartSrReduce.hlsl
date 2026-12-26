// SmartSrReduce: one separable pass of the inverse of the source's own upscale
// ("descale"). Smart SR uses it when the source
// enlarged its own render (a console's 1080p game sent as 4K): an area shrink
// blurs that render again, the inverse recovers it. The console scaled coded values, so the filter runs on coded
// samples (sRGB for SDR, PQ for HDR10: SmartSrCoding.hlsli): rows read the
// linear source and code each tap, columns decode what they write. One dispatch
// covers one tap phase: outputs phase, phase + q, ... along the filtered axis.
// Taps: pipeline/SmartSr.h smartSrInverseAxis.
#include "SmartSrCoding.hlsli"

static const float kSameLevel = 2.0 / 1023.0;

Texture2D<float4> inputTex : register(t0);
RWTexture2D<float4> outputTex : register(u0);

cbuffer SmartSrConstants : register(b0)
{
    uint inputLength;   // source samples along the filtered axis
    uint otherLength;   // lines across the axis to write
    uint outputLength;  // render samples along the filtered axis
    uint vertical;      // 0: filter rows (x), 1: filter columns (y)
    uint phase;         // render index modulo phaseCount handled here
    uint phaseCount;    // q render samples ...
    uint period;        // ... per p source samples
    uint coding;        // bit 0: input is linear, code each tap; bit 1: decode the output to linear;
                        // bit 2: PQ (HDR10) instead of sRGB codes; bit 3: the source was not enlarged
                        // from exactly this length (smartSrNearest), where the inverse rings: keep
                        // the result within the source samples up to one render sample away;
                        // bit 4: aligned 2x, see HeldChroma; bit 5: as bit 3, but only where the
                        // console cut its halos off (Lanczos-2), see CutOff
    uint legacyDirect;  // 1 forces legacy direct-load path (A/B benchmark switch)
    float4 taps[7];     // 28 taps over source samples centre-14 .. centre+13
};

// A Lanczos-2 halo cut off at the darkest or brightest level leaves a flat run beside the edge;
// a whole one is lower or higher than the ground behind it. The level need not be 0: HDR10
// black came from a Switch 2 as code 64 of 1023. Where three source samples in a row are at the
// lowest (highest) level in reach, the result is kept above (below) it. Everywhere else the
// inverse is exact: kept within the source samples there as well, a 1440-line render lost 3 %
// of its edge slope.
struct CutOff
{
    float4 low, high, atLow, atHigh, runLow, runHigh;
    void Add(float4 value)
    {
        atLow = select(value <= low + kSameLevel, atLow + 1.0, 0.0);
        atHigh = select(value >= high - kSameLevel, atHigh + 1.0, 0.0);
        runLow = max(runLow, atLow);
        runHigh = max(runHigh, atHigh);
    }
    float4 Keep(float4 sum)
    {
        sum = select(runLow > 2.5, max(sum, low), sum);
        return select(runHigh > 2.5, min(sum, high), sum);
    }
};
CutOff MakeCutOff(float4 low, float4 high)
{
    CutOff c = (CutOff)0;
    c.low = low;
    c.high = high;
    return c;
}

// The aligned 2x scaler takes a 4:2:2 signal (a console switched to 1080p output): it filters
// luma only, and holds each colour sample over two render columns. Colour lagged a render pixel
// behind luma in the odd columns: dark rims left of red shapes and right of white ones on red.
// Here colour is the source sample on the render sample. An odd column that repeats its left
// neighbour lies between it and the next one, as far as luma went from one to the other. A
// full-resolution colour sample is no repeat and stays.
float3 HeldChroma(float3 sum, float3 left, float3 here, float3 right, uint domain)
{
    const float3 luma = float3(SmartSrCodedLuma(left, domain), SmartSrCodedLuma(here, domain), SmartSrCodedLuma(right, domain));
    left -= luma.x;
    here -= luma.y;
    right -= luma.z;
    if (vertical == 0) {
        const float step = luma.z - luma.x;
        const float along = saturate(0.5 + (luma.y - luma.x - 0.5 * step) * step / (step * step + 1e-4));
        here = lerp(lerp(left, right, along), here, smoothstep(0.1, 0.3, length(here - left) / max(length(right - left), 1e-4)));
    }
    return SmartSrCodedLuma(sum, domain) + here;
}

// SR-6: LDS tiling across the 16-thread filtered-axis strip.
// Each thread steps by exactly `period` source samples:
//   centre(phase + (g + i)*q) = centre(phase + g*q) + i*p
// Total unique source pixels per line in a 16-thread strip = 15*p + 28.
// Stride 121 (odd, gcd(121, 32) == 1) avoids bank conflicts across both
// orientations; 4 * 16 * 121 * 4 bytes = 30,976 B <= 32 KB D3D12 LDS limit,
// covering all console ratios up to p <= 6 (1080p p=2, 1440p p=3, 720p p=3,
// 1620p p=4, 864p p=5, 1800p p=6).
static const uint kTileCap = 121u;
groupshared float tileR[16][kTileCap];
groupshared float tileG[16][kTileCap];
groupshared float tileB[16][kTileCap];
groupshared float tileA[16][kTileCap];

[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID, uint3 gid : SV_GroupID, uint3 gtid : SV_GroupThreadID)
{
    // Threads along x walk adjacent texels of the line for both orientations.
    const uint o = phase + (vertical != 0 ? id.y : id.x) * phaseCount;
    const uint k = vertical != 0 ? id.x : id.y;
    const bool active = (o < outputLength && k < otherLength);
    const int last = int(inputLength) - 1;
    const uint domain = (coding >> 2) & 1u;
    const uint span = 15u * period + 28u;

    if (legacyDirect == 0u && span <= kTileCap) {
        const uint lineIdx = vertical != 0 ? gtid.x : gtid.y;
        const uint axisIdx = vertical != 0 ? gtid.y : gtid.x;
        const uint oFirst = phase + ((vertical != 0 ? gid.y : gid.x) * 16u) * phaseCount;
        const int centre0 = int(((2u * oFirst + 1u) * period) / (2u * phaseCount));
        const int sBase = centre0 - 14;
        if (k < otherLength) {
            for (uint u = axisIdx; u < span; u += 16u) {
                const int s = clamp(sBase + int(u), 0, last);
                float4 value = vertical != 0 ? inputTex[uint2(k, s)] : inputTex[uint2(s, k)];
                if ((coding & 1u) != 0) {
                    value.rgb = SmartSrEncode(value.rgb, domain);
                }
                tileR[lineIdx][u] = value.r;
                tileG[lineIdx][u] = value.g;
                tileB[lineIdx][u] = value.b;
                tileA[lineIdx][u] = value.a;
            }
        }
        GroupMemoryBarrierWithGroupSync();
        if (!active) {
            return;
        }
        const uint baseU = axisIdx * period;
        float4 sum = 0.0;
        [unroll]
        for (uint t = 0u; t < 28u; ++t) {
            const float w = taps[t >> 2][t & 3];
            const uint u = baseU + t;
            sum += w * float4(tileR[lineIdx][u], tileG[lineIdx][u], tileB[lineIdx][u], tileA[lineIdx][u]);
        }
        if ((coding & 40u) != 0) {
            const uint reach = period / phaseCount;
            float4 low = 1e9, high = -1e9;
            for (uint n = 14u - reach; n <= 14u + reach; ++n) {
                const uint u = baseU + n;
                const float4 value = float4(tileR[lineIdx][u], tileG[lineIdx][u], tileB[lineIdx][u], tileA[lineIdx][u]);
                low = min(low, value);
                high = max(high, value);
            }
            if ((coding & 8u) != 0) {
                sum = clamp(sum, low, high);
            } else {
                CutOff cut = MakeCutOff(low, high);
                for (uint m = 12u - reach; m <= 16u + reach; ++m) {
                    const uint u = baseU + m;
                    cut.Add(float4(tileR[lineIdx][u], tileG[lineIdx][u], tileB[lineIdx][u], tileA[lineIdx][u]));
                }
                sum = cut.Keep(sum);
            }
        }
        if ((coding & 16u) != 0) {
            // Tap 13 is source sample 2 * o; 11 and 15 are the render samples beside it.
            const uint here = baseU + 13u, side = (o & 1u) * 2u;
            sum.rgb = HeldChroma(sum.rgb, float3(tileR[lineIdx][here - side], tileG[lineIdx][here - side], tileB[lineIdx][here - side]),
                float3(tileR[lineIdx][here], tileG[lineIdx][here], tileB[lineIdx][here]),
                float3(tileR[lineIdx][here + side], tileG[lineIdx][here + side], tileB[lineIdx][here + side]), domain);
        }
        if ((coding & 2u) != 0) {
            sum = float4(SmartSrDecode(sum.rgb, domain), saturate(sum.a));
        }
        if (vertical != 0) {
            outputTex[uint2(k, o)] = sum;
        } else {
            outputTex[uint2(o, k)] = sum;
        }
        return;
    }

    if (!active) {
        return;
    }
    const int centre = int(((2u * o + 1u) * period) / (2u * phaseCount));
    float4 sum = 0.0;
    [unroll]
    for (int t = 0; t < 28; ++t) {
        const int s = clamp(centre - 14 + t, 0, last);
        float4 value = vertical != 0 ? inputTex[uint2(k, s)] : inputTex[uint2(s, k)];
        if ((coding & 1u) != 0) {
            value.rgb = SmartSrEncode(value.rgb, domain);
        }
        sum += taps[t >> 2][t & 3] * value;
    }
    if ((coding & 40u) != 0) {
        const int reach = int(period / phaseCount);
        float4 low = 1e9, high = -1e9;
        for (int n = -reach; n <= reach; ++n) {
            const int s = clamp(centre + n, 0, last);
            float4 value = vertical != 0 ? inputTex[uint2(k, s)] : inputTex[uint2(s, k)];
            if ((coding & 1u) != 0) {
                value.rgb = SmartSrEncode(value.rgb, domain);
            }
            low = min(low, value);
            high = max(high, value);
        }
        if ((coding & 8u) != 0) {
            sum = clamp(sum, low, high);
        } else {
            CutOff cut = MakeCutOff(low, high);
            for (int m = -reach - 2; m <= reach + 2; ++m) {
                const int s = clamp(centre + m, 0, last);
                float4 value = vertical != 0 ? inputTex[uint2(k, s)] : inputTex[uint2(s, k)];
                if ((coding & 1u) != 0) {
                    value.rgb = SmartSrEncode(value.rgb, domain);
                }
                cut.Add(value);
            }
            sum = cut.Keep(sum);
        }
    }
    if ((coding & 16u) != 0) {
        float3 near[3];
        const int side = int(o & 1u) * 2;
        for (int n = 0; n < 3; ++n) {
            const int s = clamp(int(2u * o) + (n - 1) * side, 0, last);
            near[n] = vertical != 0 ? inputTex[uint2(k, s)].rgb : inputTex[uint2(s, k)].rgb;
            if ((coding & 1u) != 0) {
                near[n] = SmartSrEncode(near[n], domain);
            }
        }
        sum.rgb = HeldChroma(sum.rgb, near[0], near[1], near[2], domain);
    }
    if ((coding & 2u) != 0) {
        sum = float4(SmartSrDecode(sum.rgb, domain), saturate(sum.a));
    }
    if (vertical != 0) {
        outputTex[uint2(k, o)] = sum;
    } else {
        outputTex[uint2(o, k)] = sum;
    }
}
