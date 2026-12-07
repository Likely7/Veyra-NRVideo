// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DosukaSOL and the PushFPS contributors (https://github.com/DosukaSOL/PushFPS).
// Ported into Veyra on 2026-11-19 from PushFPS shaders/PushHudLockCompose.hlsl (commit 3be641ca) and adapted: renamed and wired
// into Veyra's settings, engine and interface.
float stillOf(float4 s) { return smoothstep(0.80, 0.95, s.x); }
float edgeOf(float4 s, uint outputMode) {
    const float edge = outputMode == 1 ? 0.03 : 0.04;
    return smoothstep(edge, edge * 2.5, s.y);
}
float hudStaticWeight(Texture2D<float4> stateTex, uint2 pixel, uint width, uint height, uint outputMode) {
    const float4 self = stateTex[pixel];
    const float still = stillOf(self);
    if (still <= 0.0) return 0.0;
    const int2 maxPt = int2(int(width) - 1, int(height) - 1);
    float edge = 0.0;
    [unroll] for (int y = -1; y <= 1; ++y)
        [unroll] for (int x = -1; x <= 1; ++x) {
            const float4 q = stateTex[clamp(int2(pixel) + int2(x, y), int2(0, 0), maxPt)];
            edge = max(edge, edgeOf(q, outputMode) * stillOf(q));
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
            if (qs.x >= 0.80 && qs.y >= minEdge) {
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
