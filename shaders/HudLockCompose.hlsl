// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DosukaSOL and the PushFPS contributors (https://github.com/DosukaSOL/PushFPS).
// Ported into Veyra on 2026-11-19 from PushFPS shaders/PushHudLockCompose.hlsl (commit 3be641ca) and adapted: renamed and wired
// into Veyra's settings, engine and interface.
// Live HUD Lock, step 4 (pipeline/HudLock.h): in-place UAV RMW with early-out before
// touching generatedTex (~95% of pixels never load/store generatedTex; no 4K scratch copy).
// Supports translucent-aware regression lerp(A, B, t) + m * (G - lerp(fA, fB, t)) when pre-FG
// inpainting is active, preserving moving scenery smoothly behind semi-transparent HUD lines
// and anti-aliased fringes while keeping opaque buttons and text razor-sharp.
Texture2D<float4> heldTex : register(t0);    // real[heldParity] (A)
Texture2D<float4> newerTex : register(t1);   // real[1 - heldParity] (B)
Texture2D<float> maskHeld : register(t2);    // lockMask[heldParity]
Texture2D<float> maskNewer : register(t3);   // lockMask[1 - heldParity]
Texture2D<float4> fillHeld : register(t4);   // fgInput[heldParity] (or heldTex when !hasFill)
Texture2D<float4> fillNewer : register(t5);  // fgInput[1 - heldParity] (or newerTex when !hasFill)
Texture2D<float> dynamicMask : register(t6); // protectionMask_
RWTexture2D<float4> generatedTex : register(u0);
cbuffer Constants : register(b0) {
    uint width, height, outputMode, lockStatic;
    uint dynamicCell, useNewer, flags, tBits;
};
static const uint kFlagHasFill = 1u;
static const uint kFlagHeldIsLatest = 2u;
static const uint kFlagHasOtherReal = 4u;
static const float kWeightFloor = 1e-4;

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

    const bool heldIsLatest = (flags & kFlagHeldIsLatest) != 0u;
    const float mHeld = maskHeld[id.xy].x;
    const float mNewer = maskNewer[id.xy].x;
    const float mCurr = heldIsLatest ? mHeld : mNewer;
    const float mPrev = heldIsLatest ? mNewer : mHeld;
    // Release immediately when the HUD disappeared or started moving on the latest real frame.
    if (mCurr <= 0.25) return;

    const int2 p = int2(id.xy);
    const float4 g = generatedTex[p];
    const bool hasFill = (flags & kFlagHasFill) != 0u;
    const bool hasOtherReal = (flags & kFlagHasOtherReal) != 0u;
    const float t = clamp(asfloat(tBits), 0.0, 1.0);

    // Standalone/no-inpaint mode (e.g. unit tests without FG input).
    if (!hasFill) {
        const float3 a = heldTex[p].rgb;
        if (mCurr > 0.75) {
            generatedTex[p] = float4(a, g.a);
            return;
        }
        float w = 0.85;
        if (hasOtherReal) {
            const float3 diff = abs(perceptualRgb(a) - perceptualRgb(newerTex[p].rgb));
            const float dMax = max(diff.r, max(diff.g, diff.b));
            w *= 1.0 - smoothstep(0.04, 0.11, dMax);
        }
        if (w <= 0.0) return;
        generatedTex[p] = float4(lerp(g.rgb, a, w), g.a);
        return;
    }

    const float3 a = heldTex[p].rgb;
    const float3 b = newerTex[p].rgb;

    // Steady locked HUD present on both real frames A and B.
    if (mPrev > 0.25 && !heldIsLatest) {
        // Fast opaque-steady path: unchanged HUD stroke/button pixel in both masks.
        if (mHeld > 0.75 && mNewer > 0.75 && all(abs(a - b) <= 0.015)) {
            generatedTex[p] = float4(lerp(a, b, t), g.a);
            return;
        }
        const float3 fa = fillHeld[p].rgb;
        const float3 fb = fillNewer[p].rgb;
        const int2 maxPt = int2(int(width) - 1, int(height) - 1);
        float num = 0.0, den = 0.0;
        [loop] for (int j = -2; j <= 2; ++j) {
            [loop] for (int i = -2; i <= 2; ++i) {
                const int2 q = clamp(p + int2(i, j), int2(0, 0), maxPt);
                if (maskHeld[q].x <= 0.25 || maskNewer[q].x <= 0.25) continue;
                const float3 dq = heldTex[q].rgb - newerTex[q].rgb;
                const float3 eq = fillHeld[q].rgb - fillNewer[q].rgb;
                num += dot(dq, eq);
                den += dot(eq, eq);
            }
        }
        const float m = clamp(num / (den + kWeightFloor), 0.0, 1.0);
        const float3 steadyCol = a + (b - a) * t + m * (g.rgb - (fa + (fb - fa) * t));
        if (mHeld <= 0.75 && mNewer <= 0.75) {
            // Outer fill skirt around steady HUD: preserve clean G on pure background pixels.
            const float3 ra = abs(a - fa), rb = abs(b - fb);
            const float res = max(max(ra.r, max(ra.g, ra.b)), max(rb.r, max(rb.g, rb.b)));
            const float blend = saturate((res - 0.015) / 0.06);
            generatedTex[p] = float4(lerp(g.rgb, steadyCol, blend), g.a);
            return;
        }
        generatedTex[p] = float4(steadyCol, g.a);
        return;
    }

    // First-locked warmup frame (mPrev <= 0.25) or heldIsLatest (resetFg).
    const float3 activeReal = heldIsLatest ? a : lerp(a, b, t);
    const float3 activeFill = heldIsLatest ? fillHeld[p].rgb : fillNewer[p].rgb;
    if (mCurr > 0.75) {
        generatedTex[p] = float4(activeReal, g.a);
        return;
    }
    const float3 r = abs((heldIsLatest ? a : b) - activeFill);
    const float res = max(r.r, max(r.g, r.b));
    const float alpha = saturate((res - 0.015) / 0.06);
    generatedTex[p] = float4(lerp(g.rgb, activeReal, alpha), g.a);
}
