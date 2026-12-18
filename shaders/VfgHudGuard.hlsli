// SPDX-License-Identifier: GPL-3.0-only
// Keep foreign HUD samples out of the background *before* the four motion
// hypotheses are merged. The panel itself is resolved separately by HudLock.
Texture2D<uint> hudLayout : register(t5);

#include "HudPanel.hlsli"

float backgroundWeight(float2 q, float4 box, float inset, float2 mark, float radius) {
    float edge = panelDistance(q,box) - inset;
    if (radius > 0.0) edge = min(edge,length(q-mark)-radius);
    return smoothstep(0.0,2.0,edge);
}

float3 guardHudWarp(float2 p, float3 merged, float4 weights,
                    float2 uv0, float2 uv1, float2 uv2, float2 uv3,
                    float3 c0, float3 c1, float3 c2, float3 c3) {
    float2 extent = float2(srcW,srcH);
    uint corner = uint(p.x * 2 >= srcW) + 2u * uint(p.y * 2 >= srcH);
    uint hi = hudLayout[uint2(corner,2)];
    if (hi == 0u) return merged;
    uint lo = hudLayout[uint2(corner,1)];
    float4 box = float4(lo & 65535u,lo >> 16,hi & 65535u,hi >> 16);
    float inset = max(1.0,srcH / 720.0);
    uint metadata = hudLayout[uint2(corner,5)];
    uint transition = metadata & kTransitionMask;
    bool inside = panelDistance(p,box) <= inset;
    if (inside && transition != kLeave) return merged;
    float2 a = markerCenter(hudLayout[uint2(corner,3)]);
    float2 b = markerCenter(hudLayout[uint2(corner,4)]);
    float radius = float(metadata & 255u) * 0.55;
    // Most pixels see four valid background taps. Avoid four rounded-distance
    // evaluations when even the nearest warped footprint misses the panel.
    float2 q0 = uv0*extent - 0.5, q1 = uv1*extent - 0.5;
    float2 q2 = uv2*extent - 0.5, q3 = uv3*extent - 0.5;
    float margin = max(inset,radius*2.0)+2.0;
    if (!inside && (any(max(max(q0,q1),max(q2,q3)) < box.xy-margin) ||
                    any(min(min(q0,q1),min(q2,q3)) > box.zw+margin))) return merged;
    float4 safe = float4(backgroundWeight(q0,box,inset,a,radius),
                         backgroundWeight(q1,box,inset,b,radius),
                         backgroundWeight(q2,box,inset,a,radius),
                         backgroundWeight(q3,box,inset,b,radius));
    if (transition == kLeave) {
        if (inside) safe.xz = 0.0;
        safe.yw = 1.0;
    }
    if (transition == kEnter) safe.xz = 1.0;
    if (all(safe == 1.0)) return merged;
    float4 w = weights * safe;
    float valid = dot(w,1.0);
    if (valid < 0.0001) {
        if (radius == 0.0 || transition == kLeave || length(p-b) >= radius+1.5) return currTex[uint2(p)].rgb;
        if (length(p-a) >= radius+1.5) return prevTex[uint2(p)].rgb;
        float2 q = clamp(b + (p-b) / max(length(p-b),0.001) * (radius+2),0.0,extent-1);
        return currTex[uint2(q)].rgb;
    }
    return (c0*w.x + c1*w.y + c2*w.z + c3*w.w) / valid;
}
