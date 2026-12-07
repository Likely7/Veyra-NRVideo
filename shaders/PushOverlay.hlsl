// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DosukaSOL and the PushFPS contributors. Part of PushFPS, a modified version of Veyra.
// PushFPS Subtitle Hold, the steps of one real frame:
//   0 blocks      t0 curr, t1 prev, t2 prevMask              u0 per 16x16 block: (moving, crispOutlined, lostPrevSub, appearedOutlined)
//   1 decide      t0 blocks                                   u0 1x1 summary: (zoneMoving, zoneSubTransition, 0, 0)
//   2 count       t0 curr, t1 moving, t2 blocks               u0 counts (4 kinds), u1 crispOutlined pixel map
//   3 judge       t0 counts, t1 memoryBefore, t2 blocks, t3 crisp, t4 moving
//                                                             u0 accepted bars, u1 memoryAfter
//   4 mask        t0 accepted bars                            u0 2-level mask (1.0 core + holes, 0.5 outer fill skirt)
//   5 promotePrev t0 curr, t1 prev, t2 currMask               u0 prevMask (retroactive static-pixel promotion for warmup pair)
Texture2D<float4> texA : register(t0);
Texture2D<float4> texB : register(t1);
Texture2D<float4> texC : register(t2);
Texture2D<float4> texD : register(t3);
Texture2D<float4> texE : register(t4);
RWTexture2D<float4> outA : register(u0);
RWTexture2D<float4> outB : register(u1);
cbuffer Constants : register(b0) {
    uint zoneX, zoneY, zoneSize, stage;
    uint outputMode, reset, flank, stand;      // outputMode: 0 sRGB, 1 scRGB (linear), 2 PQ
    uint longest, shortest, fresh, memory;
    uint grow, reach, blocks, hole;
    uint zoneHeight, blocksY, pad0, pad1;
};
static const float kContrast = 0.08;
static const float kMoveRatio = 1.25;
static const float kMoveFloor = 0.0025 * 0.0025;
static const int kMoveShareDivisor = 16;
static const int kBlock = 16;
static const int kNearBlocks = 2;      // a frame counts for a pixel when a block this near to its own moves
static const int kMaxFlank = 10, kMaxGrow = 6, kMaxLongest = 160, kMaxHole = 16;
// Crisp outlined subtitle stroke thresholds (covers white & colored speaker prefixes with dark outline/shadow).
static const float kCrispLumaMin = 0.35;
static const float kCrispFlankMax = 0.28;
static const float kCrispContrastMin = 0.18;

float perceptual1(float v) { return outputMode == 1 ? sqrt(max(v, 0) / 2.5) : v; }
float lumaOf(float3 c) { return 0.2126 * perceptual1(c.r) + 0.7152 * perceptual1(c.g) + 0.0722 * perceptual1(c.b); }
bool inZone(int2 p) { return p.x >= 0 && p.y >= 0 && p.x < int(zoneSize) && p.y < int(zoneHeight); }
float lumaA(int2 p) { return lumaOf(texA[p + int2(zoneX, zoneY)].rgb); }   // the frame in t0, at a pixel of the zone
float lumaB(int2 p) { return lumaOf(texB[p + int2(zoneX, zoneY)].rgb); }   // the frame in t1

bool barAt(int2 p, int kind, out float outerFlank, out float centerLuma) {
    const float sign = kind < 2 ? 1.0 : -1.0;
    const int2 d = (kind & 1) != 0 ? int2(0, 1) : int2(1, 0);
    centerLuma = lumaA(p);
    const float here = sign * centerLuma;
    float a = 1e30, b = 1e30;
    [loop] for (int i = 1; i <= int(flank) && i <= kMaxFlank; ++i) {
        const int2 q = p - i * d, r = p + i * d;
        if (inZone(q)) a = min(a, sign * lumaA(q));
        if (inZone(r)) b = min(b, sign * lumaA(r));
    }
    outerFlank = max(a, b);
    return here - a >= kContrast && here - b >= kContrast;
}
bool isCrispOutlined(bool bar, float luma, float outerFlank) {
    return bar && luma >= kCrispLumaMin && outerFlank <= kCrispFlankMax && (luma - outerFlank) >= kCrispContrastMin;
}
float nextCount(float count, bool bar, bool moving) {
    if (bar) {
        const float c = count >= 1.0 ? count : 1.0;
        return moving ? min(c + 1.0, 255.0) : c;
    }
    const float c = count <= -1.0 ? count : -1.0;
    return moving ? max(c - 1.0, -float(stand) - 1.0) : c;
}
bool isBar(float count) { return count >= 1.0; }
bool hasStood(float count) { return count >= float(stand) + 1.0; }
bool longNoBar(float count) { return count <= -float(stand) - 1.0; }
float pick(float4 v, int kind) { return kind == 0 ? v.x : kind == 1 ? v.y : kind == 2 ? v.z : v.w; }

// Instant horizontal outlined-text row check for frame-1 subtitle pop-ins and line scrolls.
// Evaluates the best 2-block-tall (32 px) horizontal strip across [bx-2..bx+2] so text
// straddling a 16-px block seam is never split in half.
bool inOutlinedTextRow(int2 p, bool zoneSubTransition) {
    const int2 b = min(p / kBlock, int2(int(blocks) - 1, int(blocksY) - 1));
    const float ownCrisp = texC[b].y;
    const int x0 = max(b.x - 2, 0), x1 = min(b.x + 2, int(blocks) - 1);
    float bestRowCrisp = 0, bestRowAppeared = 0;
    int bestActive = 0;
    [unroll] for (int dy = -1; dy <= 0; ++dy) {
        const int r0 = clamp(b.y + dy, 0, int(blocksY) - 1);
        const int r1 = clamp(r0 + 1, 0, int(blocksY) - 1);
        float rowCrisp = 0, rowAppeared = 0;
        int active = 0;
        [loop] for (int x = x0; x <= x1; ++x) {
            const float4 v0 = texC[int2(x, r0)];
            const float4 v1 = (r1 != r0) ? texC[int2(x, r1)] : float4(0, 0, 0, 0);
            const float colCrisp = v0.y + v1.y;
            rowCrisp += colCrisp;
            rowAppeared += v0.w + v1.w;
            if (colCrisp >= 8.0) ++active;
        }
        if (rowCrisp > bestRowCrisp) {
            bestRowCrisp = rowCrisp;
            bestRowAppeared = rowAppeared;
            bestActive = active;
        }
    }
    if (zoneSubTransition && bestActive >= 2 && bestRowCrisp >= 24.0) return true;
    return bestActive >= 3 && bestRowCrisp >= 48.0 && (bestRowAppeared >= 16.0 || ownCrisp >= 14.0);
}

// x: accepted, y: found
float2 judge(int2 p, int kind, bool allowInstant) {
    const float own = pick(texA[p], kind);
    if (!isBar(own)) return float2(0, 0);
    const int2 d = (kind & 1) != 0 ? int2(1, 0) : int2(0, 1);
    bool stood = hasStood(own);
    int length = 1;
    int known = (reset == 0 && pick(texB[p], kind) > 0) ? 1 : 0;
    int crispLen = (allowInstant && texD[p].x > 0.5) ? 1 : 0;
    float beyond0 = 0, beyond1 = 0;
    [loop] for (int side = 0; side < 2; ++side) {
        const int way = side != 0 ? 1 : -1;
        int2 q = p;
        bool ended = false;
        [loop] for (int i = 0; i <= kMaxLongest; ++i) {
            q += way * d;
            if (!inZone(q)) return float2(0, 0);                 // the bar reaches the zone's edge
            const float c = pick(texA[q], kind);
            if (!isBar(c)) { if (side == 0) beyond0 = c; else beyond1 = c; ended = true; break; }
            if (++length > int(longest)) return float2(0, 0);
            stood = stood && hasStood(c);
            known += (reset == 0 && pick(texB[q], kind) > 0) ? 1 : 0;
            if (allowInstant && texD[q].x > 0.5) ++crispLen;
        }
        if (!ended) return float2(0, 0);
    }
    if (length < int(shortest)) return float2(0, 0);
    if (stood && longNoBar(beyond0) && longNoBar(beyond1)) return float2(1, 1);
    if (known >= int(shortest) && length - known <= int(fresh)) return float2(1, 0);
    // Frame-1 instant lock for crisp outlined subtitle bars inside a confirmed horizontal text row.
    // Returns found=0 so transient highlights never pollute the 60-frame memory; real subtitles confirm on frame 2.
    if (allowInstant && crispLen >= int(shortest)) return float2(1, 0);
    return float2(0, 0);
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    const int2 p = int2(id.xy);
    if (stage == 0) {                       // per-block motion + crisp outlined text & subtitle-change telemetry
        if (id.x >= blocks || id.y >= blocksY) return;
        float change = 0, detail = 0;
        float crispCount = 0, lostPrevCount = 0, appearedCount = 0;
        [loop] for (int y = 0; y < kBlock; ++y)
            [loop] for (int x = 0; x < kBlock; ++x) {
                const int2 q = p * kBlock + int2(x, y);
                const float now = lumaA(q);
                const float before = reset == 0 ? lumaB(q) : now;
                if (reset == 0) {
                    const float dd = before - now;
                    change += dd * dd;
                    float g = 0;
                    if (q.x > 0) { const float u = before - lumaB(q - int2(1, 0)), v = now - lumaA(q - int2(1, 0)); g += u * u + v * v; }
                    if (q.y > 0) { const float u = before - lumaB(q - int2(0, 1)), v = now - lumaA(q - int2(0, 1)); g += u * u + v * v; }
                    // Exclude static high-contrast subtitle stroke edges from inflating spatial detail
                    // and suppressing motion detection inside semi-transparent subtitle backing bars.
                    if (abs(dd) > 0.008 || g < 0.04) detail += g * 0.5;
                    if (texC[q].x > 0.75 && abs(dd) >= 0.12) lostPrevCount += 1.0;
                }
                if (now >= kCrispLumaMin) {
                    float f0, l0, f1, l1;
                    const bool b0 = barAt(q, 0, f0, l0);
                    const bool b1 = barAt(q, 1, f1, l1);
                    if (isCrispOutlined(b0, l0, f0) || isCrispOutlined(b1, l1, f1)) {
                        crispCount += 1.0;
                        if (reset == 0 && (now - before) >= 0.14) appearedCount += 1.0;
                    }
                }
            }
        const float n = float(kBlock * kBlock);
        change /= n; detail /= n;
        const float moving = (reset == 0 && change > kMoveFloor && change >= kMoveRatio * (detail + 1e-7)) ? 1.0 : 0.0;
        outA[p] = float4(moving, crispCount, lostPrevCount, appearedCount);
        return;
    }
    if (stage == 1) {                       // zone-level motion and subtitle transition summary
        if (id.x != 0 || id.y != 0) return;
        int moving = 0;
        float totalLostPrev = 0;
        [loop] for (uint y = 0; y < blocksY; ++y)
            [loop] for (uint x = 0; x < blocks; ++x) {
                const float4 blk = texA[int2(x, y)];
                moving += blk.x > 0.5 ? 1 : 0;
                totalLostPrev += blk.z;
            }
        const float zoneMoving = (reset == 0 && moving * kMoveShareDivisor >= int(blocks * blocksY)) ? 1.0 : 0.0;
        const float zoneSubTransition = (reset == 0 && totalLostPrev >= 16.0) ? 1.0 : 0.0;
        outA[int2(0, 0)] = float4(zoneMoving, zoneSubTransition, 0, 0);
        return;
    }
    if (id.x >= zoneSize || id.y >= zoneHeight) return;
    if (stage == 2) {                       // per-pixel counts + crisp outlined stroke map
        const bool zoneMoving = (reset == 0 && texB[int2(0, 0)].x > 0.5);
        bool nearMoving = false;
        if (zoneMoving) {
            const int2 b = min(p / kBlock, int2(int(blocks) - 1, int(blocksY) - 1));
            [loop] for (int j = max(b.y - kNearBlocks, 0); j <= min(b.y + kNearBlocks, int(blocksY) - 1); ++j)
                [loop] for (int i = max(b.x - kNearBlocks, 0); i <= min(b.x + kNearBlocks, int(blocks) - 1); ++i)
                    if (texC[int2(i, j)].x > 0.5) nearMoving = true;
        }
        const float4 c = reset != 0 ? float4(0, 0, 0, 0) : outA[p];
        float f0, l0, f1, l1, f2, l2, f3, l3;
        const bool b0 = barAt(p, 0, f0, l0);
        const bool b1 = barAt(p, 1, f1, l1);
        const bool b2 = barAt(p, 2, f2, l2);
        const bool b3 = barAt(p, 3, f3, l3);
        const bool crisp0 = isCrispOutlined(b0, l0, f0);
        const bool crisp1 = isCrispOutlined(b1, l1, f1);
        // Bright text strokes inside a semi-transparent or opaque dark subtitle backing bar still
        // count whenever the subtitle zone moves, and dark backing pixels at bar ends count down.
        const bool darkBand0 = zoneMoving && (crisp0 || (!b0 && l0 <= kCrispFlankMax));
        const bool darkBand1 = zoneMoving && (crisp1 || (!b1 && l1 <= kCrispFlankMax));
        outA[p] = float4(nextCount(c.x, b0, nearMoving || darkBand0), nextCount(c.y, b1, nearMoving || darkBand1),
                         nextCount(c.z, b2, nearMoving), nextCount(c.w, b3, nearMoving));
        outB[p] = float4((crisp0 || crisp1) ? 1.0 : 0.0, 0, 0, 0);
        return;
    }
    if (stage == 3) {                       // found, followed, and instant outlined-text bars; updated memory
        const float4 before = reset != 0 ? float4(0, 0, 0, 0) : texB[p];
        const bool zoneSubTransition = (reset == 0 && texE[int2(0, 0)].y > 0.5);
        const bool rowInstant = inOutlinedTextRow(p, zoneSubTransition);
        float4 after;
        bool accepted = false;
        [unroll] for (int kind = 0; kind < 4; ++kind) {
            const float2 j = judge(p, kind, rowInstant && kind < 2);
            accepted = accepted || j.x > 0.5;
            const float m = j.y > 0.5 ? float(memory) : max(pick(before, kind) - 1.0, 0.0);
            if (kind == 0) after.x = m; else if (kind == 1) after.y = m; else if (kind == 2) after.z = m; else after.w = m;
        }
        outA[p] = float4(accepted ? 1 : 0, 0, 0, 0);
        outB[p] = after;
        return;
    }
    if (stage == 4) {                       // 2-level mask: 1.0 core (stroke + outline + holes), 0.5 outer fill skirt
        bool core = false, skirt = false;
        const int g = min(int(grow), kMaxGrow);
        const int cg = max(1, g - 1);
        const int g2 = g * g + 1;
        const int cg2 = cg * cg + 1;
        [loop] for (int j = -g; j <= g; ++j)
            [loop] for (int i = -g; i <= g; ++i) {
                const int d2 = i * i + j * j;
                if (d2 > g2) continue;
                const int2 q = p + int2(i, j);
                if (inZone(q) && texA[q].x > 0.5) {
                    skirt = true;
                    if (d2 <= cg2) core = true;
                }
            }
        if (!core) {                        // inside a small closed shape: an accepted bar near on all four sides
            static const int2 dirs[4] = {int2(1, 0), int2(-1, 0), int2(0, 1), int2(0, -1)};
            const int h = min(int(hole), kMaxHole);
            bool all = true;
            [loop] for (int n = 0; n < 4; ++n) {
                bool hit = false;
                [loop] for (int k = 1; k <= h; ++k) {
                    const int2 q = p + dirs[n] * k;
                    if (inZone(q) && texA[q].x > 0.5) { hit = true; break; }
                }
                if (!hit) { all = false; break; }
            }
            if (all) core = true;
        }
        outA[p] = float4(core ? 1.0 : (skirt ? 0.5 : 0.0), 0, 0, 0);
        return;
    }
    {                                       // stage 5: promote newly confirmed static subtitle pixels into prevMask
        if (reset != 0) return;
        const float mNow = texC[p].x;
        if (mNow <= 0.25) return;
        const float mPrev = outA[p].x;
        if (mPrev >= mNow) return;
        const int2 zp = p + int2(zoneX, zoneY);
        const float3 cNow = texA[zp].rgb;
        const float3 cPrev = texB[zp].rgb;
        if (all(abs(cNow - cPrev) <= 0.03)) {
            outA[p] = float4(mNow, 0, 0, 0);
        }
        return;
    }
}
