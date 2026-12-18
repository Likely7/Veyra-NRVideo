// SPDX-License-Identifier: GPL-3.0-only
// VFG sees the two intact pictures. Work only on generated pixels supported
// by fixed contours in those same pictures. Never re-use a previous HUD crop.
#include "HudLockWeight.hlsli"
Texture2D<float4> olderTex : register(t0);
Texture2D<float4> newerTex : register(t1);
Texture2D<float4> stateTex : register(t2);
Texture2D<uint> corners : register(t3);
Texture2D<float> dynamicMask : register(t4);
RWTexture2D<float4> generatedTex : register(u0);
cbuffer Constants : register(b0) {
    uint width, height, outputMode, lockStatic;
    uint dynamicCell, useNewer, flags, tBits;
};

float3 perceptual(float3 v) { return outputMode == 1 ? sqrt(max(v,0) / 2.5) : v; }
float maximum(float3 d) { return max(max(d.x,d.y),d.z); }
// Each row is a 32-bit bitmap: the tile plus an eight-pixel outline on each
// side. Match whole strokes without a large per-pixel texture search.
groupshared uint strokes[32];

// A compass marker can ride astride the border. Look along the rim for a
// compact, high-contrast symbol in either input. Cover both its old and its
// new footprint, including a marker rounding a corner, not the whole margin.
bool rimSymbol(int2 p, int2 tangent, int reach) {
    float2 low = 1.0, high = 0.0;
    [unroll] for (int i = -4; i <= 4; ++i) {
        int2 q = clamp(p + tangent * (i * reach / 4), 0, int2(width,height)-1);
        const float3 luma = float3(0.2126,0.7152,0.0722);
        float2 pair = float2(dot(perceptual(olderTex[q].rgb),luma),dot(perceptual(newerTex[q].rgb),luma));
        low = min(low,pair);
        high = max(high,pair);
    }
    return any(high - low > 0.30);
}

bool inPanel(uint2 p, float4 box) {
    float2 halfSize = 0.5 * (box.zw - box.xy);
    float shortAxis = min(halfSize.x,halfSize.y);
    float radius = shortAxis * 0.18;
    float2 delta = float2(p) - 0.5 * (box.xy + box.zw);
    float2 gap = abs(delta) - halfSize;
    float2 d = gap + radius;
    float edge = length(max(d,0.0)) + min(max(d.x,d.y),0.0) - radius;
    if (edge <= max(1.0,height / 720.0)) return true;
    int reach = int(ceil(shortAxis * 0.115));
    if (any(gap > reach)) return false;
    int2 border = int2(delta.x < 0 ? box.x : box.z, delta.y < 0 ? box.y : box.w);
    if (gap.x >= -radius && rimSymbol(int2(border.x,p.y),int2(0,1),reach)) return true;
    if (gap.y >= -radius && rimSymbol(int2(p.x,border.y),int2(1,0),reach)) return true;
    return false;
}

[numthreads(16,16,1)]
void main(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint3 id : SV_DispatchThreadID) {
    const uint2 size = uint2(width,height);
    const uint2 base = group.xy * 16u;
    const uint corner = uint((base.x + 8u) * 2u >= width) + 2u * uint((base.y + 8u) * 2u >= height);
    const uint life = corners[uint2(corner,0)];
    // Select the nearest point to the outer corner of this tile. Every lane
    // must agree about running the shared-memory pass, including padded lanes.
    const uint2 outer = min(size - 1u, base + uint2((corner & 1u) ? 15u : 0u,(corner & 2u) ? 15u : 0u));
    const bool moving = life != 0u && (flags & 2u) == 0u && inHudLockCorner(outer,width,height);
    if (moving) {
        uint tid = lane.y * 16u + lane.x;
        if (tid < 32u) strokes[tid] = 0u;
        GroupMemoryBarrierWithGroupSync();
        [unroll] for (uint j = 0; j < 4u; ++j) {
            uint i = tid + j * 256u;
            uint2 xy = uint2(i % 32u,i / 32u);
            int2 q = clamp(int2(base + xy) - 8, int2(0,0), int2(size) - 1);
            float4 s = stateTex[q];
            // The same stroke can be surrounded by flat road on one side and
            // moving buildings on the other. Use camera evidence for the pair
            // instead of punching independent motion holes through each glyph.
            bool strong = s.x >= 0.30 && s.y >= 0.25 && (s.x >= 0.65 || s.w >= 0.35);
            bool sustained = s.x >= 0.83 && s.w >= 0.22 &&
                             (s.y >= 0.135 || (s.y >= 0.045 && abs(s.z) >= 0.84));
            if (strong || sustained) InterlockedOr(strokes[xy.y],1u << xy.x);
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if (any(id.xy >= size)) return;
    uint2 p = id.xy;
    [branch] if (dynamicCell != 0u) {
        if (dynamicMask[p/dynamicCell] > 0.5) {
            float3 hud = useNewer ? newerTex[p].rgb : olderTex[p].rgb;
            generatedTex[p] = float4(hud,generatedTex[p].a);
            return;
        }
    }
    if (!moving || !inHudLockCorner(p,width,height)) return;

    float t = saturate(asfloat(tBits));
    uint hi = corners[uint2(corner,2)];
    if (hi != 0u) {
        // A rotating map and its markers must come from a single instant.
        // Ignore the external camera flow within a verified closed frame.
        uint lo = corners[uint2(corner,1)];
        float4 box = float4(lo & 65535u,lo >> 16,hi & 65535u,hi >> 16);
        if (inPanel(p,box)) {
            float3 hud = t >= 0.5 ? newerTex[p].rgb : olderTex[p].rgb;
            generatedTex[p] = float4(hud,generatedTex[p].a);
            return;
        }
    }

    const uint r = clamp((height + 135u) / 270u,2u,8u);
    uint columns = ((1u << (r * 2u + 1u)) - 1u) << (lane.x + 8u - r);
    uint support = 0;
    [loop] for (uint y = lane.y+8u-r; y <= lane.y+8u+r && support < r; ++y)
        support += countbits(strokes[y] & columns);
    if (support < r) return;
    float3 a = olderTex[p].rgb;
    float3 b = newerTex[p].rgb;
    // Release on movement or disappearance. Stable AA and glyph interiors
    // retain their screen coordinates even next to high-velocity flow.
    float change = maximum(abs(perceptual(a)-perceptual(b)));
    float w = 1.0 - smoothstep(0.022,0.070,change);
    // Nearby scenery can happen to match at A and B during a fast pan even
    // when its midpoint is different. Demand history for flat interiors and
    // use two-frame contrast to retain the AA fringe of a proven stroke.
    float4 self = stateTex[p];
    float outline = smoothstep(0.04,0.14,self.y) * smoothstep(0.08,0.29,self.x);
    w *= max(outline,smoothstep(0.26,0.65,self.x));
    if (w > 0.0) {
        float4 g = generatedTex[p];
        generatedTex[p] = float4(lerp(g.rgb,lerp(a,b,t),w),g.a);
    }
}
