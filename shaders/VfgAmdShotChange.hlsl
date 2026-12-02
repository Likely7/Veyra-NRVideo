// SPDX-License-Identifier: GPL-3.0-only
// Shot-change test for AMD VFG DirectML (VfgAmdDmlBackend, AMD-only 0x1002).
// Identical 64x36 luma histogram/SAD thresholds and 256-byte predication output
// layout as VfgShotChange.hlsl, reading Texture2D inputs directly (SDR & HDR10).

cbuffer Constants : register(b0)
{
    uint width;
    uint height;
    uint parity;
    uint compare;    // 0 when the pair has no valid A (reset): never a cut
    float cutSad;
    float cutHistogram;
    float replacementSad;
    float replacementHistogram;
    float flashSad;
    float flashHistogram;
};

Texture2D<float4> previousFrame : register(t0);
Texture2D<float4> currentFrame  : register(t1);
RWByteAddressBuffer flags       : register(u0);

static const uint kColumns = 64;
static const uint kRows = 36;
static const uint kSamples = kColumns * kRows;

groupshared uint histogramPrevious[256];
groupshared uint histogramCurrent[256];
groupshared uint sadSum;
groupshared uint histogramL1;

uint lumaAt(Texture2D<float4> frame, uint x, uint y)
{
    const float3 rgb = saturate(frame.Load(int3(x, y, 0)).rgb);
    const uint r = uint(round(rgb.r * 255.0f));
    const uint g = uint(round(rgb.g * 255.0f));
    const uint b = uint(round(rgb.b * 255.0f));
    return min(255u, (54u * r + 183u * g + 19u * b + 128u) >> 8);
}

[numthreads(256, 1, 1)]
void main(uint index : SV_GroupIndex)
{
    histogramPrevious[index] = 0;
    histogramCurrent[index] = 0;
    if (index == 0) {
        sadSum = 0;
        histogramL1 = 0;
    }
    GroupMemoryBarrierWithGroupSync();
    if (compare != 0) {
        uint localSad = 0;
        for (uint i = index; i < kSamples; i += 256) {
            const uint x = (i % kColumns) * width / kColumns;
            const uint y = (i / kColumns) * height / kRows;
            const uint a = lumaAt(previousFrame, x, y);
            const uint b = lumaAt(currentFrame, x, y);
            InterlockedAdd(histogramPrevious[a], 1);
            InterlockedAdd(histogramCurrent[b], 1);
            localSad += (a > b ? a - b : b - a);
        }
        const uint waveSad = WaveActiveSum(localSad);
        if (WaveIsFirstLane() && waveSad != 0u) InterlockedAdd(sadSum, waveSad);
    }
    GroupMemoryBarrierWithGroupSync();
    const uint p = histogramPrevious[index], c = histogramCurrent[index];
    const uint waveL1 = WaveActiveSum(p > c ? p - c : c - p);
    if (WaveIsFirstLane() && waveL1 != 0u) InterlockedAdd(histogramL1, waveL1);
    GroupMemoryBarrierWithGroupSync();
    if (index == 0) {
        const float sad = float(sadSum) / (255.0f * kSamples);
        const float histogram = float(histogramL1) / (2.0f * kSamples);
        const bool flash = sad > flashSad && histogram < flashHistogram;
        const bool cut = compare != 0 && !flash &&
            ((sad > cutSad && histogram > cutHistogram) ||
             (sad > replacementSad && histogram > replacementHistogram));
        flags.Store2(parity * 8, uint2(cut ? 1u : 0u, 0u));
        flags.Store3(16 + parity * 16, uint3(asuint(sad), asuint(histogram), compare));
        if (cut) {
            uint previousCount;
            flags.InterlockedAdd(48, 1, previousCount);
        }
    }
}
