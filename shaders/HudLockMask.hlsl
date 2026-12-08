// SPDX-License-Identifier: GPL-3.0-or-later
// Live HUD Lock, step 2 (pipeline/HudLock.h): builds the 2-level per-pixel HUD mask
// (1.0 core, 0.5 outer dilation skirt for pre-FG AA/shadow removal, 0.0 untouched):
//   stage 0: classifies confirmed HUD core pixels (static edges, enclosed button/stroke
//            interiors, and static-HUD-anchored translucent bars) into coreMask.
//   stage 1: dilates coreMask by grow pixels via groupshared LDS tile into lockMask[parity].
#include "HudLockWeight.hlsli"

Texture2D<float4> stateTex : register(t0);   // stage 0: HudLockUpdate state
Texture2D<float> coreTex : register(t1);     // stage 1: core mask from stage 0
RWTexture2D<float> outMask : register(u0);   // stage 0 -> coreMask, stage 1 -> lockMask[parity]
cbuffer Constants : register(b0) {
    uint width, height, stage, outputMode;
    uint reset, requireMotionProof, pad0, pad1;
};

groupshared float sCoreTile[24][24];

bool isStaticEdge(float4 q, float minEdge, float minProof) {
    return q.x >= 0.80 && q.y >= minEdge && q.w >= minProof;
}

void runCore(uint2 id) {
    if (id.x >= width || id.y >= height) return;
    if (reset != 0 || !inHudLockCorner(id, width, height)) { outMask[id] = 0.0; return; }

    const float4 st = stateTex[id];
    const float minProof = (requireMotionProof != 0) ? 0.70 : 0.0;
    if (st.w < minProof || (st.x < 0.80 && abs(st.z) < 0.50)) {
        outMask[id] = 0.0;
        return;
    }

    const int2 p = int2(id);
    const int2 maxPt = int2(int(width) - 1, int(height) - 1);
    const int scale = (height >= 1800u) ? 2 : 1;
    const float minEdge = (outputMode == 1) ? 0.03 : 0.04;

    bool isCore = false;
    if (st.x >= 0.80) {
        // 1. Confirmed static edge (reject isolated 1-px speckles by requiring >= 1 neighboring static edge).
        if (st.y >= minEdge) {
            uint nbrEdges = 0u;
            [unroll] for (int dy = -1; dy <= 1; ++dy)
                [unroll] for (int dx = -1; dx <= 1; ++dx) {
                    if (dx == 0 && dy == 0) continue;
                    const float4 q = stateTex[clamp(p + int2(dx, dy), int2(0, 0), maxPt)];
                    if (q.x >= 0.80 && q.y >= minEdge * 0.70 && q.w >= minProof) ++nbrEdges;
                }
            if (nbrEdges >= 1u) isCore = true;
        }
        // 2. Adjacent 1*scale px beside >= 2 static edge pixels (fills AA border pixels cleanly).
        if (!isCore) {
            uint edgeHits = 0u;
            [unroll] for (int dy = -1; dy <= 1; ++dy)
                [unroll] for (int dx = -1; dx <= 1; ++dx) {
                    if (dx == 0 && dy == 0) continue;
                    const float4 q = stateTex[clamp(p + int2(dx, dy) * scale, int2(0, 0), maxPt)];
                    if (isStaticEdge(q, minEdge, minProof)) ++edgeHits;
                }
            if (edgeHits >= 2u) isCore = true;
        }
        // 3. Enclosed HUD interiors: solid buttons (X, R2, L2, dot) and thick CJK strokes.
        if (!isCore) {
            static const int2 dirs[4] = {int2(1, 0), int2(-1, 0), int2(0, 1), int2(0, -1)};
            const int stepPx = 2 * scale;
            const int maxSteps = 13; // up to 52 px at 4K (26 px at 1080p)
            int dists[4] = {999, 999, 999, 999};
            uint hits = 0u;
            [unroll] for (int d = 0; d < 4; ++d) {
                [loop] for (int k = 1; k <= maxSteps; ++k) {
                    const int2 q = p + dirs[d] * (k * stepPx);
                    if (q.x < 0 || q.y < 0 || q.x > maxPt.x || q.y > maxPt.y) break;
                    const float4 qs = stateTex[q];
                    if (isStaticEdge(qs, minEdge, minProof)) {
                        dists[d] = k * stepPx;
                        ++hits;
                        break;
                    }
                    if (qs.x < 0.72) break;
                }
            }
            if (hits >= 3u || (dists[0] + dists[1]) <= 12 * scale || (dists[2] + dists[3]) <= 12 * scale)
                isCore = true;
        }
    }

    // 4. Anchored translucent bar (e.g. semi-transparent horizontal/vertical HUD separator):
    //    accept confirmed bars (|z|>=0.80) or short pebble-occluded gaps (|z|>=0.50 bridged by
    //    same-polarity |z|>=0.80 on both sides along X or Y), gated to nearby confirmed static HUD.
    if (!isCore && abs(st.z) >= 0.50) {
        bool barConfirmed = abs(st.z) >= 0.80;
        if (!barConfirmed) {
            bool leftHit = false, rightHit = false, upHit = false, downHit = false;
            [loop] for (int k = 3 * scale; k <= 18 * scale; k += 3 * scale) {
                const float4 ql = stateTex[clamp(p - int2(k, 0), int2(0, 0), maxPt)];
                const float4 qr = stateTex[clamp(p + int2(k, 0), int2(0, 0), maxPt)];
                if (ql.w >= minProof && abs(ql.z) >= 0.80 && (ql.z * st.z > 0.0)) leftHit = true;
                if (qr.w >= minProof && abs(qr.z) >= 0.80 && (qr.z * st.z > 0.0)) rightHit = true;
                const float4 qu = stateTex[clamp(p - int2(0, k), int2(0, 0), maxPt)];
                const float4 qd = stateTex[clamp(p + int2(0, k), int2(0, 0), maxPt)];
                if (qu.w >= minProof && abs(qu.z) >= 0.80 && (qu.z * st.z > 0.0)) upHit = true;
                if (qd.w >= minProof && abs(qd.z) >= 0.80 && (qd.z * st.z > 0.0)) downHit = true;
            }
            barConfirmed = (leftHit && rightHit) || (upHit && downHit);
        }
        if (barConfirmed) {
            static const int2 adirs[8] = {
                int2(0, -1), int2(0, 1), int2(-1, 0), int2(1, 0),
                int2(-1, -1), int2(1, -1), int2(-1, 1), int2(1, 1)
            };
            static const int steps[5] = {8, 16, 24, 34, 44};
            bool anchored = false;
            [loop] for (int sIdx = 0; sIdx < 5 && !anchored; ++sIdx) {
                const int r = steps[sIdx] * scale;
                [unroll] for (int d = 0; d < 8; ++d) {
                    const int2 q = p + adirs[d] * r;
                    if (q.x < 0 || q.y < 0 || q.x > maxPt.x || q.y > maxPt.y) continue;
                    if (isStaticEdge(stateTex[q], minEdge, minProof)) {
                        anchored = true;
                        break;
                    }
                }
            }
            if (anchored) isCore = true;
        }
    }

    outMask[id] = isCore ? 1.0 : 0.0;
}

void runDilate(uint2 groupId, uint2 localId, uint2 id) {
    if (reset != 0) {
        if (id.x < width && id.y < height) outMask[id] = 0.0;
        return;
    }
    const int apron = 4;
    const int2 base = int2(groupId * 16u) - int2(apron, apron);
    const int2 maxPt = int2(int(width) - 1, int(height) - 1);
    const uint flat = localId.y * 16u + localId.x;
    [loop] for (uint idx = flat; idx < 576u; idx += 256u) {
        const uint ty = idx / 24u;
        const uint tx = idx - ty * 24u;
        const int2 sp = clamp(base + int2(int(tx), int(ty)), int2(0, 0), maxPt);
        sCoreTile[ty][tx] = coreTex[sp].x;
    }
    GroupMemoryBarrierWithGroupSync();

    if (id.x >= width || id.y >= height) return;
    const int cx = int(localId.x) + apron;
    const int cy = int(localId.y) + apron;
    if (sCoreTile[cy][cx] > 0.75) {
        outMask[id] = 1.0;
        return;
    }
    const int grow = (height >= 1800u) ? 4 : ((height >= 720u) ? 2 : 1);
    const int maxR2 = grow * grow + 1;
    bool nearCore = false;
    [loop] for (int dy = -grow; dy <= grow && !nearCore; ++dy) {
        [loop] for (int dx = -grow; dx <= grow; ++dx) {
            if (dx * dx + dy * dy > maxR2) continue;
            if (sCoreTile[cy + dy][cx + dx] > 0.75) {
                nearCore = true;
                break;
            }
        }
    }
    outMask[id] = nearCore ? 0.5 : 0.0;
}

[numthreads(16, 16, 1)]
void main(uint3 groupId : SV_GroupID, uint3 localId : SV_GroupThreadID, uint3 id : SV_DispatchThreadID) {
    if (stage == 0u) runCore(id.xy);
    else runDilate(groupId.xy, localId.xy, id.xy);
}
