// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DosukaSOL and the PushFPS contributors (https://github.com/DosukaSOL/PushFPS).
// Ported into Veyra on 2026-11-19 from PushFPS shaders/PushHudLockUpdate.hlsl (commit 3be641ca) and adapted: renamed and wired
// into Veyra's settings, engine and interface.
// Live HUD Lock, step 1 (pipeline/HudLock.h): per pixel, how long it has stayed the
// same (x, 0..1) and how much contrast it has with its neighbours (y, a held maximum that fades).
Texture2D<float4> currentTex : register(t0);
Texture2D<float4> previousTex : register(t1);
RWTexture2D<float2> stateTex : register(u0);
cbuffer Constants : register(b0) {
    uint width, height, reset, outputMode; // 0 sRGB, 1 scRGB (linear), 2 PQ
    uint pad0, pad1, pad2, pad3;
};
// A roughly perceptual value: sRGB and PQ are already encoded; scRGB is linear (1 = 80 nits).
float3 perceptual(float3 v) { return outputMode == 1 ? sqrt(max(v, 0) / 2.5) : v; }
float luma(float3 v) { return dot(v, float3(0.2126, 0.7152, 0.0722)); }
float3 at(int2 p) { return perceptual(currentTex[clamp(p, int2(0, 0), int2(width - 1, height - 1))].rgb); }

// 1/0.17: ~12 frames (~0.4 s at 30 FPS) to reach 0.89 and ~15 frames (~0.5 s) to reach 0.94.
static const float kRise = 0.17;
static const float kStill = 0.025;  // largest channel change still counted as the same pixel (tolerates capture noise)
static const float kJitter = 0.045; // single-frame compression/noise spike decays gently instead of hard zero
static const float kMove = 0.08;    // true motion immediately hard-resets stillness to avoid ghosting
static const float kFade = 0.97;    // held contrast fades about 3 % per frame

[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (id.x >= width || id.y >= height) return;
    if (reset != 0) { stateTex[id.xy] = float2(0, 0); return; }
    const int2 p = int2(id.xy);
    const float3 c = at(p);
    const float3 d = abs(c - perceptual(previousTex[id.xy].rgb));
    const float change = max(d.r, max(d.g, d.b));
    const float l = luma(c);
    const float contrast = max(max(abs(l - luma(at(p + int2(1, 0)))), abs(l - luma(at(p - int2(1, 0))))),
                               max(abs(l - luma(at(p + int2(0, 1)))), abs(l - luma(at(p - int2(0, 1))))));
    float2 s = stateTex[id.xy];
    if (change < kStill) {
        s.x = s.x + (1.0 - s.x) * kRise;
        s.y = max(contrast, s.y * kFade);
    } else if (change < kJitter) {
        s.x = s.x * 0.90;
        s.y = max(contrast, s.y * kFade);
    } else if (change < kMove) {
        // Drops immediately below the 0.80 lock threshold while keeping partial memory if noise settles.
        s.x = s.x * 0.55;
        s.y = contrast;
    } else {
        s.x = 0.0;
        s.y = contrast;
    }
    stateTex[id.xy] = s;
}
