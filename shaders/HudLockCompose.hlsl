// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DosukaSOL and the PushFPS contributors (https://github.com/DosukaSOL/PushFPS).
// Ported into Veyra on 2026-11-19 from PushFPS shaders/PushHudLockCompose.hlsl (commit 3be641ca) and adapted: renamed and wired
// into Veyra's settings, engine and interface.
// Live HUD Lock, step 2 (pipeline/HudLock.h): in-place UAV RMW with early-out before
// touching generatedTex (~95% of pixels never load/store generatedTex; no 4K scratch copy).
Texture2D<float4> heldTex : register(t0);
Texture2D<float2> stateTex : register(t1);
Texture2D<float> dynamicMask : register(t2);
Texture2D<float4> newerTex : register(t3);
RWTexture2D<float4> generatedTex : register(u0);
cbuffer Constants : register(b0) {
    uint width, height, outputMode, lockStatic;
    uint dynamicCell, useNewer, hasOtherReal, pad1;
};
#include "HudLockWeight.hlsli"
float3 perceptualRgb(float3 v) { return outputMode == 1 ? sqrt(max(v, 0.0) / 2.5) : v; }
[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (id.x >= width || id.y >= height) return;
    if (dynamicCell != 0 && dynamicMask[id.xy / dynamicCell] > 0.5) {
        const float3 hud = useNewer != 0 ? newerTex[id.xy].rgb : heldTex[id.xy].rgb;
        const float a = generatedTex[id.xy].a;
        generatedTex[id.xy] = float4(hud, a);
        return;
    }
    if (lockStatic == 0) return;
    float w = hudStaticWeight(stateTex, id.xy, width, height, outputMode);
    if (w < 0.99 && hasOtherReal != 0) {
        // Expand protection onto 1-px anti-aliased HUD text fringes via 3x3 max lock confidence
        // gated by temporal color similarity between realA and realB so moving scenery never ghosts.
        const float2 selfS = stateTex[id.xy];
        const float fringeEdge = (outputMode == 1) ? 0.025 : 0.035;
        if (selfS.y >= fringeEdge || selfS.x >= 0.25) {
            float nbrLock = 0.0;
            [unroll] for (int dy = -1; dy <= 1; ++dy) {
                [unroll] for (int dx = -1; dx <= 1; ++dx) {
                    if (dx == 0 && dy == 0) continue;
                    const int2 np = clamp(int2(id.xy) + int2(dx, dy), int2(0, 0), int2(width - 1, height - 1));
                    const float2 ns = stateTex[np];
                    nbrLock = max(nbrLock, stillOf(ns) * edgeOf(ns, outputMode));
                }
            }
            if (nbrLock > 0.0) {
                const float3 diff = abs(perceptualRgb(heldTex[id.xy].rgb) - perceptualRgb(newerTex[id.xy].rgb));
                const float dMax = max(diff.r, max(diff.g, diff.b));
                const float simGate = 1.0 - smoothstep(0.04, 0.11, dMax);
                w = max(w, nbrLock * simGate * 0.85);
            }
        }
    }
    if (w <= 0.0) return;
    const float4 g = generatedTex[id.xy];
    generatedTex[id.xy] = float4(lerp(g.rgb, heldTex[id.xy].rgb, w), g.a);
}
