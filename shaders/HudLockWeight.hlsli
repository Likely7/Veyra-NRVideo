// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DosukaSOL and the PushFPS contributors (https://github.com/DosukaSOL/PushFPS).
// Ported into Veyra on 2026-11-19 from PushFPS shaders/PushHudLockCompose.hlsl (commit 3be641ca) and adapted: renamed and wired
// into Veyra's settings, engine and interface.

// Fixed game HUD elements live in the four screen corners (top-left/top-right: 32%x30%;
// bottom-left/bottom-right: 28%x34%). Restricting static HudLock to the four corners keeps
// central gameplay scenery (trees, buildings, characters), full-screen panning maps, and the
// bottom-center subtitle band completely free of HUD-lock interference.
bool inHudLockCorner(uint2 p, uint width, uint height) {
    const bool top = p.y * 100u < height * 30u;
    const bool bottom = p.y * 100u >= height * 66u;
    if (top) return (p.x * 100u < width * 32u) || (p.x * 100u >= width * 68u);
    if (bottom) return (p.x * 100u < width * 28u) || (p.x * 100u >= width * 72u);
    return false;
}

// Dynamic HUD meters/bars live around the screen perimeter (top 28% strip, left 28% strip,
// right 28% strip), excluding the central gameplay/map viewport and bottom-center subtitle zone.
bool inDynamicHudPerimeter(uint2 p, uint width, uint height) {
    return (p.y * 100u < height * 28u) || (p.x * 100u < width * 28u) || (p.x * 100u >= width * 72u);
}

// Slightly padded perimeter for HudLockUpdate's temporal state texture so HudLockDynamic's
// outward rail/anchor probes from cells near the 28% perimeter boundary always read live state.
bool inDynamicHudPerimeterState(uint2 p, uint width, uint height) {
    const uint padX = max(24u, width / 24u);
    const uint padY = max(24u, height / 24u);
    const uint topBound = (height * 28u) / 100u + padY;
    const uint leftBound = (width * 28u) / 100u + padX;
    const uint rightStart = (width * 72u) / 100u;
    const uint rightBound = (rightStart > padX) ? (rightStart - padX) : 0u;
    return (p.y < topBound) || (p.x < leftBound) || (p.x >= rightBound);
}

float stillOf(float4 s) { return smoothstep(0.80, 0.95, s.x); }
float proofOf(float4 s) { return smoothstep(0.60, 0.75, s.w); }
float edgeOf(float4 s, uint outputMode) {
    const float edge = outputMode == 1 ? 0.03 : 0.04;
    return smoothstep(edge, edge * 2.5, s.y);
}
float hudStaticWeight(Texture2D<float4> stateTex, uint2 pixel, uint width, uint height, uint outputMode) {
    if (!inHudLockCorner(pixel, width, height)) return 0.0;
    const float4 self = stateTex[pixel];
    const float still = stillOf(self) * proofOf(self);
    if (still <= 0.0) return 0.0;
    const int2 maxPt = int2(int(width) - 1, int(height) - 1);
    float edge = 0.0;
    [unroll] for (int y = -1; y <= 1; ++y)
        [unroll] for (int x = -1; x <= 1; ++x) {
            const float4 q = stateTex[clamp(int2(pixel) + int2(x, y), int2(0, 0), maxPt)];
            edge = max(edge, edgeOf(q, outputMode) * stillOf(q) * proofOf(q));
        }
    if (edge > 0.0) return still * edge;

    // Solid HUD interiors (buttons, badges, thick 4K strokes): accept when enclosed by static edges
    // along either opposite stroke walls or >= 3 cardinal button walls without crossing moving scenery.
    const int scale = (height >= 1800u) ? 2 : 1;
    const int stepPx = 2 * scale;
    const int maxSteps = 12;
    const float minEdge = outputMode == 1 ? 0.03 : 0.04;
    static const int2 dirs[4] = {int2(1, 0), int2(-1, 0), int2(0, 1), int2(0, -1)};
    int dists[4] = {999, 999, 999, 999};
    uint hits = 0u;
    [unroll] for (int d = 0; d < 4; ++d) {
        [loop] for (int k = 1; k <= maxSteps; ++k) {
            const int2 q = int2(pixel) + dirs[d] * (k * stepPx);
            if (q.x < 0 || q.y < 0 || q.x > maxPt.x || q.y > maxPt.y) break;
            const float4 qs = stateTex[q];
            if (qs.x >= 0.80 && qs.y >= minEdge && qs.w >= 0.70) {
                dists[d] = k * stepPx;
                ++hits;
                break;
            }
            if (qs.x < 0.72) break;
        }
    }
    const bool enclosed = (hits >= 3u) || ((dists[0] + dists[1]) <= 12 * scale) || ((dists[2] + dists[3]) <= 12 * scale);
    return enclosed ? still : 0.0;
}
