// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DosukaSOL and the PushFPS contributors (https://github.com/DosukaSOL/PushFPS).
// Ported into Veyra on 2026-11-19 from PushFPS shaders/PushHudLockUpdate.hlsl (commit 3be641ca) and adapted: renamed and wired
// into Veyra's settings, engine and interface.
// Live HUD Lock, step 1 (pipeline/HudLock.h):
//   x: RGB temporal stillness [0..1] (strict initial patience, faster finish over moving scenery)
//   y: live two-frame spatial edge contrast (decays quickly so moving scenery leaves no stale edge trail)
//   z: signed two-sided translucent bar stillness [-1..+1] (+ bright ridge, - dark valley, zero flank echoes)
//   w: motion-witnessed HUD proof [0..1] (rises only when pixel persists while local background moves)
Texture2D<float4> currentTex : register(t0);
Texture2D<float4> previousTex : register(t1);
RWTexture2D<float4> stateTex : register(u0);
cbuffer Constants : register(b0) {
    uint width, height, reset, outputMode; // 0 sRGB, 1 scRGB (linear), 2 PQ
    uint pad0, pad1, pad2, pad3;
};
// A roughly perceptual value: sRGB and PQ are already encoded; scRGB is linear (1 = 80 nits).
float3 perceptual(float3 v) { return outputMode == 1 ? sqrt(max(v, 0) / 2.5) : v; }
float luma(float3 v) { return dot(v, float3(0.2126, 0.7152, 0.0722)); }
int2 clampPt(int2 p) { return clamp(p, int2(0, 0), int2(int(width) - 1, int(height) - 1)); }
float3 currAt(int2 p) { return perceptual(currentTex[clampPt(p)].rgb); }
float3 prevAt(int2 p) { return perceptual(previousTex[clampPt(p)].rgb); }

static const float kRiseSlow = 0.17;  // ~12 frames on still/paused scenes and during initial 4-frame patience
static const float kRiseFast = 0.30;  // accelerates after 4 consecutive still frames when surrounding scenery moves (~7 frames total)
static const float kStill = 0.025;    // largest channel change still counted as the same pixel
static const float kJitter = 0.045;   // single-frame compression/noise spike decays gently
static const float kMove = 0.08;      // true motion immediately hard-resets stillness
static const float kEdgeFade = 0.55;  // fast contrast decay prevents ghost trails on flat moving maps
static const float kBarRise = 0.28;   // ~6 frames for translucent bars (separators, semi-transparent rules)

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
    if (reset != 0) { stateTex[id.xy] = float4(0, 0, 0, 0); return; }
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
    const float newAz = barStrong ? (prevAz + (1.0 - prevAz) * kBarRise) : (barKeep ? prevAz * 0.90 : 0.0);
    s.z = (newAz > 0.001) ? ((bc >= 0.0 ? 1.0 : -1.0) * newAz) : 0.0;

    const bool alive = isStill || isJitter || barStrong || barKeep;
    if (!alive) {
        if (change < kMove) {
            s.x = s.x * 0.55;
        } else {
            s.x = 0.0;
        }
        s.y = 0.0;
        s.w = 0.0;
        stateTex[id.xy] = s;
        return;
    }

    // Live two-frame edge contrast (only computed for still/jitter/bar pixels, skipping >85% of moving pixels).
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

    // Probe neighborhood motion only while warming up stillness (>0.48) or motion-proof (<0.85).
    bool hasNbrMove = false;
    if ((isStill && s.x >= 0.48 && s.x < 0.90) || ((isStill || barStrong) && s.w < 0.85)) {
        const int r1 = 12 * scale;
        const int r2 = 30 * scale;
        float nm = 0.0;
        const int2 offs[8] = {
            int2(r1, 0), int2(-r1, 0), int2(0, r1), int2(0, -r1),
            int2(r2, 0), int2(-r2, 0), int2(0, r2), int2(0, -r2)
        };
        [unroll] for (int i = 0; i < 8; ++i) {
            const float3 nd = abs(currAt(p + offs[i]) - prevAt(p + offs[i]));
            nm = max(nm, max(nd.r, max(nd.g, nd.b)));
        }
        hasNbrMove = (nm >= 0.055);
    }

    if (isStill) {
        const float rise = (s.x >= 0.48 && s.x < 0.90 && hasNbrMove) ? kRiseFast : kRiseSlow;
        s.x = s.x + (1.0 - s.x) * rise;
        s.y = max(liveEdge, s.y * kEdgeFade);
    } else if (isJitter) {
        s.x = s.x * (s.x < 0.60 ? 0.78 : 0.90);
        s.y = max(liveEdge, s.y * kEdgeFade);
    } else if (change < kMove) {
        s.x = s.x * 0.55;
        s.y = 0.0;
    } else {
        s.x = 0.0;
        s.y = 0.0;
    }

    // Motion-witnessed HUD proof: never rises on paused scenes/maps, latches once proven, resets on motion.
    if (hasNbrMove && (isStill || barStrong)) {
        s.w = s.w + (1.0 - s.w) * 0.30;
    }

    stateTex[id.xy] = s;
}
