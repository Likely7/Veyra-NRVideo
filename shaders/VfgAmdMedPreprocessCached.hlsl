// SPDX-License-Identifier: GPL-3.0-only
// Advance the three Medium input pyramids by one frame. Each thread owns whole
// FP16 pairs, so it can move the preceding current values before replacing them.
#include "VfgAmdMedPreprocessCommon.hlsli"

groupshared float3 pixels[8][16];

uint packPair(float left, float right)
{
    return f32tof16(left) | (f32tof16(right) << 16u);
}

float3 averageBox(uint x, uint y)
{
    return 0.25f * (pixels[y][x] + pixels[y][x + 1u] +
                    pixels[y + 1u][x] + pixels[y + 1u][x + 1u]);
}

void advancePair(RWByteAddressBuffer pyramid, uint planeSize, uint pixelOffset,
                 float3 left, float3 right)
{
    [unroll] for (uint channel = 0u; channel < 3u; ++channel) {
        uint previous = (channel * planeSize + pixelOffset) * 2u;
        uint current = previous + 3u * planeSize * 2u;
        uint priorValue = pyramid.Load(current);
        pyramid.Store(previous, priorValue);
        pyramid.Store(current, packPair(left[channel], right[channel]));
    }
}

[numthreads(8, 8, 1)]
void main(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint index : SV_GroupIndex)
{
    // The Medium graph pads both axes to multiples of 16.
    uint x = group.x * 16u + lane.x * 2u;
    uint y = group.y * 8u + lane.y;
    float invW = 1.0f / float(flowW);
    float invH = 1.0f / float(flowH);
    float3 unused, left, right;
    samplePairPixel(int(x), int(y), true, invW, invH, unused, left);
    samplePairPixel(int(x + 1u), int(y), true, invW, invH, unused, right);
    uint area = padW * padH;
    advancePair(img1x, area, y * padW + x, left, right);

    // The original graph rounds to FP16 before computing both smaller levels.
    pixels[lane.y][lane.x * 2u] = f16tof32(f32tof16(left));
    pixels[lane.y][lane.x * 2u + 1u] = f16tof32(f32tof16(right));
    GroupMemoryBarrierWithGroupSync();

    if (index < 16u) {
        uint tileX = (index % 4u) * 4u;
        uint tileY = (index / 4u) * 2u;
        uint row = group.y * 4u + tileY / 2u;
        uint col = group.x * 8u + tileX / 2u;
        advancePair(img2x, area / 4u, row * (padW / 2u) + col,
                    averageBox(tileX, tileY), averageBox(tileX + 2u, tileY));
    }
    if (index < 4u) {
        uint tileX = (index % 2u) * 8u;
        uint tileY = (index / 2u) * 4u;
        uint row = group.y * 2u + tileY / 4u;
        uint col = group.x * 4u + tileX / 4u;
        advancePair(img4x, area / 16u, row * (padW / 4u) + col,
                    averageBox(tileX + 1u, tileY + 1u), averageBox(tileX + 5u, tileY + 1u));
    }
}
