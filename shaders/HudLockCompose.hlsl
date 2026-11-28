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
    uint dynamicCell, useNewer, pad0, pad1;
};
#include "HudLockWeight.hlsli"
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
    const float w = hudStaticWeight(stateTex, id.xy, width, height, outputMode);
    if (w <= 0.0) return;
    const float4 g = generatedTex[id.xy];
    generatedTex[id.xy] = float4(lerp(g.rgb, heldTex[id.xy].rgb, w), g.a);
}
