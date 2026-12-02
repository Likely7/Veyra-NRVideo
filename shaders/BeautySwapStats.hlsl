// Beauty node: weighted YCbCr mean/std statistics of the interior face region
// between TargetTensor and SwapOutTensor for Reinhard skin color alignment.
#include "BeautySwapCommon.hlsli"

cbuffer SwapStatsParams : register(b0) {
    uint sCropMargin; // interior margin in crop pixels (default 20)
    uint sReserved0;
    uint sReserved1;
    uint sReserved2;
    uint sReserved3;
    uint sReserved4;
    uint sReserved5;
    uint sReserved6;
};

StructuredBuffer<float> TargetTensor : register(t0);
StructuredBuffer<float> SwapOutTensor : register(t1);
StructuredBuffer<float> SwapMaskTensor : register(t2);
RWStructuredBuffer<float4> SwapStats : register(u0); // [0]=muT.xyz,sumW [1]=stdT.xyz,0 [2]=muS.xyz,0 [3]=stdS.xyz,0

groupshared float4 gSumT[256];
groupshared float4 gSumS[256];
groupshared float3 gVarT[256];
groupshared float3 gVarS[256];
groupshared float3 gMuT;
groupshared float3 gMuS;
groupshared float gTotalW;

[numthreads(256, 1, 1)]
void main(uint t : SV_GroupIndex) {
    const uint margin = (sCropMargin >= 8u && sCropMargin < 100u) ? sCropMargin : 20u;
    const uint lo = margin;
    const uint hi = kSwapCropSize - margin;
    const uint plane = kSwapCropSize * kSwapCropSize;

    float3 sumT = 0.0, sumS = 0.0;
    float sumW = 0.0;
    if (t >= lo && t < hi) {
        for (uint x = lo; x < hi; ++x) {
            const uint p = t * kSwapCropSize + x;
            const float w = smoothstep(0.30, 0.75, SwapMaskTensor[p]);
            if (w <= 0.001) continue;
            const float3 rgbT = saturate(float3(TargetTensor[p], TargetTensor[plane + p], TargetTensor[2u * plane + p]) * 0.5 + 0.5);
            const float3 rgbS = saturate(float3(SwapOutTensor[p], SwapOutTensor[plane + p], SwapOutTensor[2u * plane + p]) * 0.5 + 0.5);
            sumT += swapRgbToYCbCr(rgbT) * w;
            sumS += swapRgbToYCbCr(rgbS) * w;
            sumW += w;
        }
    }
    gSumT[t] = float4(sumT, sumW);
    gSumS[t] = float4(sumS, 0.0);
    GroupMemoryBarrierWithGroupSync();

    [unroll] for (uint stride = 128u; stride > 0u; stride >>= 1u) {
        if (t < stride) {
            gSumT[t] += gSumT[t + stride];
            gSumS[t].xyz += gSumS[t + stride].xyz;
        }
        GroupMemoryBarrierWithGroupSync();
    }

    if (t == 0u) {
        gTotalW = gSumT[0].w;
        const float inv = gTotalW > 1e-3 ? (1.0 / gTotalW) : 0.0;
        gMuT = gSumT[0].xyz * inv;
        gMuS = gSumS[0].xyz * inv;
    }
    GroupMemoryBarrierWithGroupSync();

    const float3 muT = gMuT;
    const float3 muS = gMuS;
    float3 varT = 0.0, varS = 0.0;
    if (gTotalW >= 16.0 && t >= lo && t < hi) {
        for (uint x = lo; x < hi; ++x) {
            const uint p = t * kSwapCropSize + x;
            const float w = smoothstep(0.30, 0.75, SwapMaskTensor[p]);
            if (w <= 0.001) continue;
            const float3 rgbT = saturate(float3(TargetTensor[p], TargetTensor[plane + p], TargetTensor[2u * plane + p]) * 0.5 + 0.5);
            const float3 rgbS = saturate(float3(SwapOutTensor[p], SwapOutTensor[plane + p], SwapOutTensor[2u * plane + p]) * 0.5 + 0.5);
            const float3 dT = swapRgbToYCbCr(rgbT) - muT;
            const float3 dS = swapRgbToYCbCr(rgbS) - muS;
            varT += dT * dT * w;
            varS += dS * dS * w;
        }
    }
    gVarT[t] = varT;
    gVarS[t] = varS;
    GroupMemoryBarrierWithGroupSync();

    [unroll] for (uint s2 = 128u; s2 > 0u; s2 >>= 1u) {
        if (t < s2) {
            gVarT[t] += gVarT[t + s2];
            gVarS[t] += gVarS[t + s2];
        }
        GroupMemoryBarrierWithGroupSync();
    }

    if (t == 0u) {
        if (gTotalW >= 16.0) {
            const float3 stdT = sqrt(max(gVarT[0] / gTotalW, 1e-5));
            const float3 stdS = sqrt(max(gVarS[0] / gTotalW, 1e-5));
            SwapStats[0] = float4(muT, gTotalW);
            SwapStats[1] = float4(stdT, 0.0);
            SwapStats[2] = float4(muS, 0.0);
            SwapStats[3] = float4(stdS, 0.0);
        } else {
            SwapStats[0] = float4(0.5, 0.0, 0.0, 0.0);
            SwapStats[1] = float4(0.15, 0.05, 0.05, 0.0);
            SwapStats[2] = float4(0.5, 0.0, 0.0, 0.0);
            SwapStats[3] = float4(0.15, 0.05, 0.05, 0.0);
        }
    }
}
