// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DosukaSOL and the PushFPS contributors (https://github.com/DosukaSOL/PushFPS).
// Ported into Veyra on 2026-11-19 from PushFPS shaders/PushHudLockUpdate.hlsl (commit 3be641ca) and adapted: renamed and wired
// into Veyra's settings, engine and interface.
// Live HUD Lock, step 1 (pipeline/HudLock.h):
//   x: RGB temporal stillness [0..1] (strict initial patience, faster finish over moving scenery)
//   y: live two-frame spatial edge contrast (decays quickly so moving scenery leaves no stale edge trail)
//   z: signed two-sided translucent bar stillness [-1..+1] (+ bright ridge, - dark valley, zero flank echoes)
//   w: coherent surround-motion HUD proof [0..1] (rises only when broad surroundings move; decays when standing still)
#include "HudLockWeight.hlsli"

Texture2D<float4> currentTex : register(t0);
Texture2D<float4> previousTex : register(t1);
RWTexture2D<float4> stateTex : register(u0);
cbuffer Constants : register(b0) {
    uint width, height, reset, outputMode; // 0 sRGB, 1 scRGB (linear), 2 PQ
    uint allowDynamicPerimeter, pad1, pad2, pad3;
};
// A roughly perceptual value: sRGB and PQ are already encoded; scRGB is linear (1 = 80 nits).
float3 perceptual(float3 v) { return outputMode == 1 ? sqrt(max(v, 0) / 2.5) : v; }
float luma(float3 v) { return dot(v, float3(0.2126, 0.7152, 0.0722)); }
int2 clampPt(int2 p) { return clamp(p, int2(0, 0), int2(int(width) - 1, int(height) - 1)); }
float3 currAt(int2 p) { return perceptual(currentTex[clampPt(p)].rgb); }
float3 prevAt(int2 p) { return perceptual(previousTex[clampPt(p)].rgb); }

static const float kRiseSlow = 0.17;  // ~10 frames during initial patience
static const float kRiseFast = 0.30;  // accelerates after 4 consecutive still frames when surroundings coherently move
static const float kStill = 0.022;    // largest channel change still counted as the same pixel
static const float kJitter = 0.038;   // slight noise/slow-motion change releases lock within 1 frame
static const float kMove = 0.055;     // true motion immediately hard-resets stillness and proof
static const float kEdgeFade = 0.55;  // fast contrast decay prevents ghost trails on flat moving maps
static const float kBarRise = 0.28;   // ~6 frames for translucent bars (separators, semi-transparent rules)
static const float kProofRise = 0.25; // ~5 coherent moving frames to reach 0.76 >= 0.70
static const float kProofPartialHold = 0.96; // holds active HUD across brief low-contrast gravel frames without rising from 0
static const float kProofIdleDecay = 0.80; // disarms pre-FG inpaint within 2 completely still frames (~66 ms)

float twoSidedBar(float center, float a, float b) {
    const float d1 = center - a;
    const float d2 = center - b;
    const float pos = min(d1, d2);
    const float neg = min(-d1, -d2);
    return pos >= neg ? max(pos, 0.0) : -max(neg, 0.0);
}

[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (id.x >= width || id.y >= height) return;
    const bool inRegion = inHudLockCorner(id.xy, width, height) ||
                          (allowDynamicPerimeter != 0u && inDynamicHudPerimeterState(id.xy, width, height));
    if (reset != 0 || !inRegion) {
        stateTex[id.xy] = float4(0, 0, 0, 0);
        return;
    }
    const int2 p = int2(id.xy);
    const int scale = (height >= 1800u) ? 2 : 1;

    const float3 c = currAt(p);
    const float3 pr = prevAt(p);
    const float3 d = abs(c - pr);
    const float change = max(d.r, max(d.g, d.b));

    const bool isStill = change < kStill;
    const bool isJitter = !isStill && (change < kJitter);

    const float lc = luma(c);
    const float lp = luma(pr);
    float4 s = stateTex[id.xy];

    // Two-sided translucent signed bar detector on current frame first; only sample prev flanks if current is a bar.
    const int flank = 4 * scale;
    const float vc1 = twoSidedBar(lc, luma(currAt(p - int2(0, flank))), luma(currAt(p + int2(0, flank))));
    const float hc1 = twoSidedBar(lc, luma(currAt(p - int2(flank, 0))), luma(currAt(p + int2(flank, 0))));
    const bool useV1 = abs(vc1) >= abs(hc1);
    float bc = useV1 ? vc1 : hc1;
    bool useV = useV1;
    int activeFlank = flank;
    const float barMin = (outputMode == 1) ? 0.030 : 0.040;
    const float barKeepMin = (outputMode == 1) ? 0.018 : 0.025;
    const float prevAz = abs(s.z);
    // If an already-established translucent bar is temporarily masked at +/-4*scale by a moving pebble/shadow,
    // verify against +/-7*scale before dropping it; still drops to 0 immediately when the bar actually disappears.
    if (prevAz >= 0.60 && (abs(bc) < barMin || (s.z * bc <= 0.0))) {
        const int flank2 = 7 * scale;
        const float vc2 = twoSidedBar(lc, luma(currAt(p - int2(0, flank2))), luma(currAt(p + int2(0, flank2))));
        const float hc2 = twoSidedBar(lc, luma(currAt(p - int2(flank2, 0))), luma(currAt(p + int2(flank2, 0))));
        const bool v2Match = (s.z * vc2 > 0.0);
        const bool h2Match = (s.z * hc2 > 0.0);
        const float best2 = (v2Match && (!h2Match || abs(vc2) >= abs(hc2))) ? vc2 : (h2Match ? hc2 : 0.0);
        if (abs(best2) > abs(bc) || (s.z * bc <= 0.0 && abs(best2) >= barKeepMin)) {
            bc = best2;
            useV = v2Match && (!h2Match || abs(vc2) >= abs(hc2));
            activeFlank = flank2;
        }
    }

    bool barStrong = false;
    bool barKeep = false;
    if (abs(bc) >= barKeepMin) {
        const bool samePol = (prevAz <= 0.01) || (s.z * bc > 0.0);
        if (abs(bc) >= barMin && samePol) {
            const int2 fOff = useV ? int2(0, activeFlank) : int2(activeFlank, 0);
            const float bp = twoSidedBar(lp, luma(prevAt(p - fOff)), luma(prevAt(p + fOff)));
            barStrong = (bc * bp > 0.0) &&
                        (min(abs(bc), abs(bp)) >= barMin) &&
                        (abs(bc - bp) <= max(0.05, 0.45 * max(abs(bc), abs(bp))));
        }
        barKeep = !barStrong && (prevAz > 0.01) && (s.z * bc > 0.0);
    }
    // Release moving branches/wires immediately on barKeep (0.72x drops >=0.80 below threshold on frame 1).
    const float newAz = barStrong ? (prevAz + (1.0 - prevAz) * kBarRise)
                                  : (barKeep ? (isStill ? prevAz * 0.88 : prevAz * 0.72) : 0.0);
    s.z = (newAz > 0.001) ? ((bc >= 0.0 ? 1.0 : -1.0) * newAz) : 0.0;

    const bool alive = isStill || isJitter || barStrong || barKeep;
    if (!alive) {
        s.x = (change < kMove) ? s.x * 0.50 : 0.0;
        s.y = 0.0;
        s.z = 0.0;
        s.w = 0.0;
        stateTex[id.xy] = s;
        return;
    }

    // Live two-frame edge contrast (only computed for still/jitter pixels).
    float liveEdge = 0.0;
    if (isStill || isJitter) {
        float conC = max(max(abs(lc - luma(currAt(p + int2(1, 0)))), abs(lc - luma(currAt(p - int2(1, 0))))),
                         max(abs(lc - luma(currAt(p + int2(0, 1)))), abs(lc - luma(currAt(p - int2(0, 1))))));
        float conP = max(max(abs(lp - luma(prevAt(p + int2(1, 0)))), abs(lp - luma(prevAt(p - int2(1, 0))))),
                         max(abs(lp - luma(prevAt(p + int2(0, 1)))), abs(lp - luma(prevAt(p - int2(0, 1))))));
        if (scale > 1) {
            conC = max(conC, max(max(abs(lc - luma(currAt(p + int2(2, 0)))), abs(lc - luma(currAt(p - int2(2, 0))))),
                                 max(abs(lc - luma(currAt(p + int2(0, 2)))), abs(lc - luma(currAt(p - int2(0, 2)))))));
            conP = max(conP, max(max(abs(lp - luma(prevAt(p + int2(2, 0)))), abs(lp - luma(prevAt(p - int2(2, 0))))),
                                 max(abs(lp - luma(prevAt(p + int2(0, 2)))), abs(lp - luma(prevAt(p - int2(0, 2)))))));
        }
        liveEdge = min(conC, conP);
    }

    // Coherent surround-motion probe: combines 6 local surround probes with a 6-point inward
    // world fan toward screen center so even thick corner panels/minimaps see moving scenery
    // outside the HUD while rejecting isolated swaying leaves, idle breathing, TAA shimmer, and
    // paused maps. Evaluated continuously while still/barStrong so s.w decays cleanly when the
    // player stops moving, disarming pre-FG inpainting before the next camera turn.
    bool coherentNbrMove = false;
    uint moveHits = 0u;
    if (isStill || barStrong) {
        const int r1 = 16 * scale;
        const int r2 = 36 * scale;
        const int inX = (p.x * 2 < int(width)) ? 1 : -1;
        const int inY = (p.y * 2 < int(height)) ? 1 : -1;
        const int wx = max(32 * scale, int(width) / 5);
        const int wy = max(24 * scale, int(height) / 5);
        const int2 offs[12] = {
            int2(r1, r1), int2(-r1, r1), int2(r1, -r1), int2(-r1, -r1),
            int2(inX * r2, 0), int2(0, inY * r2),
            int2(inX * wx, 0), int2(0, inY * wy),
            int2(inX * wx, inY * wy), int2(inX * (wx * 3 / 2), inY * wy),
            int2(inX * wx, inY * (wy * 3 / 2)), int2(inX * (wx * 2), inY * (wy * 2))
        };
        // HDR10 PQ compresses midtone scenery (gravel/concrete/foliage) into a narrower code range
        // than sRGB, so use a slightly lower probe threshold in PQ while staying well above static noise.
        const float probeThr = (outputMode == 2u) ? 0.028 : 0.035;
        uint validProbes = 0u;
        uint worldHits = 0u;
        [unroll] for (int i = 0; i < 12; ++i) {
            const int2 q = p + offs[i];
            if (q.x < 0 || q.y < 0 || q.x >= int(width) || q.y >= int(height)) continue;
            ++validProbes;
            const float3 nd = abs(perceptual(currentTex[q].rgb) - perceptual(previousTex[q].rgb));
            if (max(nd.r, max(nd.g, nd.b)) >= probeThr) {
                ++moveHits;
                if (i >= 6) ++worldHits;
            }
        }
        coherentNbrMove = (validProbes >= 4u) && (moveHits >= 3u) && (worldHits >= 1u);
    }

    if (isStill) {
        const float rise = (s.x >= 0.48 && s.x < 0.90 && coherentNbrMove) ? kRiseFast : kRiseSlow;
        s.x = s.x + (1.0 - s.x) * rise;
        s.y = max(liveEdge, s.y * kEdgeFade);
    } else if (isJitter) {
        // Immediate 1-frame release on slow/accelerating camera motion (0.99 * 0.72 = 0.71 < 0.80).
        s.x = s.x * 0.72;
        s.y = max(liveEdge, s.y * kEdgeFade);
    } else if (change < kMove) {
        s.x = s.x * 0.50;
        s.y = 0.0;
    } else {
        s.x = 0.0;
        s.y = 0.0;
    }

    // Motion-witnessed HUD proof: rises only over coherent surrounding motion, gently holds
    // across brief low-contrast moving frames (never rising from 0 on isolated leaf sway),
    // disarms rapidly when completely still, and drops immediately on jitter or moving barKeep.
    if (coherentNbrMove && (isStill || barStrong)) {
        s.w = s.w + (1.0 - s.w) * kProofRise;
    } else if (isStill || barStrong) {
        s.w = s.w * ((moveHits > 0u) ? kProofPartialHold : kProofIdleDecay);
    } else if (isJitter) {
        s.w = s.w * 0.70;
    } else {
        s.w = s.w * 0.60;
    }
    if (s.w < 0.001) s.w = 0.0;

    stateTex[id.xy] = s;
}
