// SmartSrWhite: how bright the picture smart SR enlarges on HDR10 is. Bins a 64x36 grid
// of the linear SR stage input (scRGB, 1.0 = 80 nits) by the PQ code of its brightest
// channel, which SmartSrProxy and the gate in HdrVideoSrRestore compare against the white.
// The CPU takes the 98th percentile (pipeline/SmartSr.h smartSrHdrWhiteTarget). One group
// writes every bin, so the buffer needs no clearing.
#include "HdrColor.hlsli"

Texture2D<float4> sourceTex : register(t0);
RWStructuredBuffer<uint4> bins : register(u0); // 256 bins, 4 per element

cbuffer SmartSrWhiteConstants : register(b0)
{
    uint sourceWidth;
    uint sourceHeight;
};

#define kBins 256
#define kColumns 64
#define kRows 36
groupshared uint histogram[kBins];

[numthreads(256, 1, 1)]
void main(uint3 id : SV_GroupThreadID)
{
    if (id.x < kBins) histogram[id.x] = 0;
    GroupMemoryBarrierWithGroupSync();
    for (uint i = id.x; i < kColumns * kRows; i += 256) {
        const uint2 cell = uint2(i % kColumns, i / kColumns);
        const uint2 p = min(uint2((float2(cell) + .5) * float2(sourceWidth, sourceHeight) / float2(kColumns, kRows)),
                            uint2(sourceWidth, sourceHeight) - 1);
        const float3 c = sourceTex[p].rgb;
        const float brightest = max(max(max(c.r, c.g), c.b), 0);
        const float code = HdrEncodePq(brightest.xxx).r; // grey: the same in BT.709 and BT.2020
        InterlockedAdd(histogram[min(uint(code * kBins), kBins - 1)], 1);
    }
    GroupMemoryBarrierWithGroupSync();
    if (id.x < kBins / 4)
        bins[id.x] = uint4(histogram[id.x * 4], histogram[id.x * 4 + 1], histogram[id.x * 4 + 2], histogram[id.x * 4 + 3]);
}
