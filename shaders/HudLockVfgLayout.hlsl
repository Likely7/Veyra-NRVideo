// SPDX-License-Identifier: GPL-3.0-only
// Recompute from A and B. Each group sees the same camera-motion witnesses but
// searches only its own corner for a closed, screen-aligned instrument panel.
#include "HudLockWeight.hlsli"
Texture2D<float4> currentTex : register(t0);
Texture2D<float4> previousTex : register(t1);
RWTexture2D<uint> corners : register(u0);
cbuffer Constants : register(b0) {
    uint width, height, reset, outputMode;
    uint allowDynamic, pad1, pad2, pad3;
};

float level(float3 c) {
    if (outputMode == 1) c = sqrt(max(0.0, c) / 2.5);
    return dot(c, float3(0.2126, 0.7152, 0.0722));
}

// A border has two opposed gradients at the same place, with the same
// polarity in both frames. Single scenery edges cannot vote for a side.
float ridge(Texture2D<float4> tex, int2 p, int2 offset) {
    float c = level(tex[p].rgb);
    float a = c - level(tex[p - offset].rgb);
    float b = c - level(tex[p + offset].rgb);
    return max(min(a, b), 0.0) - max(min(-a, -b), 0.0);
}
float vote(int2 p, int2 offset) {
    float a = ridge(previousTex, p, offset);
    float b = ridge(currentTex, p, offset);
    return a * b > 0.0 ? saturate((min(abs(a),abs(b)) - 0.012) * 20.0) : 0.0;
}

groupshared uint moving[4];
groupshared uint peaks[2];
groupshared uint second[2];
groupshared uint sides[4];
groupshared uint3 previous;
static const uint kLanes = 128;
static const uint kSamples = 32;

// A few frames around a change of direction may contain very little camera
// motion even though the map is still rotating. Only revalidate a previously
// proven frame there. Never learn a new box or keep old pixels in a still shot.
void saveLayout(uint corner, uint life, uint2 lo, uint2 hi) {
    corners[uint2(corner,0)] = life;
    corners[uint2(corner,1)] = lo.x | (lo.y << 16);
    corners[uint2(corner,2)] = hi.x | (hi.y << 16);
}

[numthreads(256,1,1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint corner = group.x;
    if (reset != 0u) {
        if (lane == 0u) saveLayout(corner,0,0,0);
        return;
    }
    if (lane == 0u) previous = uint3(corners[uint2(corner,0)],
                                      corners[uint2(corner,1)],corners[uint2(corner,2)]);
    if (lane < 4u) { moving[lane] = 0; sides[lane] = 0; }
    if (lane < 2u) { peaks[lane] = 0; second[lane] = 0; }
    GroupMemoryBarrierWithGroupSync();

    // Distributed evidence disarms all regions when the camera stops.
    // Local character animation alone must not activate the shop walls.
    uint2 extent = uint2(width,height);
    uint2 grid = uint2(lane % 16u, lane / 16u);
    uint2 p = ((grid * 2u + 1u) * extent) / 32u;
    // The overlay itself and a character moving in the middle of an idle
    // shot are not evidence of camera motion. Sample the remaining cross.
    bool center = grid.x >= 6u && grid.x < 10u && grid.y >= 5u && grid.y < 11u;
    if (!center && !inHudLockCorner(p,width,height) &&
        abs(level(previousTex[p].rgb) - level(currentTex[p].rgb)) > 0.025)
        InterlockedAdd(moving[grid.x / 8u + 2u * (grid.y / 8u)], 1u);
    GroupMemoryBarrierWithGroupSync();
    uint active = 0, total = 0;
    [unroll] for (uint i = 0; i < 4; ++i) {
        total += moving[i];
        if (moving[i] >= 2u) ++active;
    }
    bool camera = total >= 6u && active >= 3u;
    uint life = camera ? 12u : (max(1u,previous.x) - 1u);
    if (life == 0u || (!camera && previous.z == 0u)) {
        if (lane == 0u) saveLayout(corner,life,0,0);
        return;
    }

    const bool bottom = (corner & 2u) != 0;
    const uint2 span = extent * (bottom ? uint2(28,34) : uint2(32,30)) / 100u;
    const uint2 origin = uint2((corner & 1u) ? width - span.x : 0, bottom ? height - span.y : 0);
    const uint axis = lane / kLanes;
    const uint radius = max(1u,(height+215u)/432u);
    const int2 offset = axis == 0u ? int2(radius,0) : int2(0,radius);

    // Each lane owns a narrow strip, so parallel lines on opposite sides
    // cannot suppress one another. Sort by support first, coordinate second.
    const uint start = (lane % kLanes) * span[axis] / kLanes;
    const uint end = camera ? (lane % kLanes + 1u) * span[axis] / kLanes : 0u;
    uint best = 0;
    [loop] for (uint k = max(start, radius); k < end && k + radius < span[axis]; ++k) {
        float score = 0;
        [loop] for (uint s = 0; s < kSamples; ++s) {
            uint other = ((s * 2 + 1) * span[1-axis]) / (2*kSamples);
            uint2 q = origin + (axis == 0 ? uint2(k,other) : uint2(other,k));
            score += vote(int2(q), offset);
        }
        best = max(best,(uint(round(score * 256.0)) << 16u) | (origin[axis]+k));
    }
    InterlockedMax(peaks[axis],best);
    GroupMemoryBarrierWithGroupSync();
    int distancePx = abs(int(best & 65535u) - int(peaks[axis] & 65535u));
    if (distancePx > int(span[axis] / 5u)) InterlockedMax(second[axis],best);
    GroupMemoryBarrierWithGroupSync();
    uint2 first = uint2(peaks[0],peaks[1]) & 65535u;
    uint2 next = uint2(second[0],second[1]) & 65535u;
    uint2 lo = min(first,next), hi = max(first,next);
    if (!camera) {
        lo = uint2(previous.y & 65535u, previous.y >> 16);
        hi = uint2(previous.z & 65535u, previous.z >> 16);
    } else if ((min(second[0],second[1]) >> 16u) < 4u * 256u) {
        if (lane == 0u) saveLayout(corner,life,0,0);
        return;
    }
    // Re-score *between* the proposed intersections, rejecting unrelated
    // horizontal and vertical lines, open shapes and text baselines.
    uint side = lane / 64u;
    uint2 samplePos = lo + ((hi - lo) * (2u * (lane % 64u) + 1u)) / 128u;
    samplePos[axis] = (side & 1u) ? hi[axis] : lo[axis];
    if (vote(int2(samplePos),offset) > 0.22) InterlockedAdd(sides[side],1u);
    GroupMemoryBarrierWithGroupSync();
    if (lane == 0u) {
        bool closed = min(min(sides[0],sides[1]),min(sides[2],sides[3])) >= 23u;
        saveLayout(corner,life,closed ? lo : 0,closed ? hi : 0);
    }
}
