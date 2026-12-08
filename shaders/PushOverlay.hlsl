// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DosukaSOL and the PushFPS contributors. Part of PushFPS, a modified version of Veyra.
// PushFPS Subtitle Hold, the steps of one real frame:
//   0 blocks        t0 curr, t1 prev, t2 prevMask
//                   u0 per 16x16 block: (moving, currCrisp, lostConfirmedSub, prevMovingLoose)
//   1 decide        t0 blocks
//                   u0 1x1 summary: (zoneMoving, zoneSubTransition, 0, 0)
//   2 count         t0 curr, t1 moving, t2 blocks, t3 prevMask, t4 prev
//                   u0 counts (4 kinds), u1 crisp state (0 none, 1 static, 1.5 appeared, 2 stayedTentative)
//   3 judge         t0 counts, t1 memoryBefore, t2 blocks, t3 crisp, t4 moving
//                   u0 accepted bars (1.0 confirmed, 0.5 tentative), u1 memoryAfter
//   4 mask          t0 accepted bars
//                   u0 4-level mask (1.0 confirmed core, 0.75 tentative core, 0.5 confirmed skirt, 0.35 tentative skirt)
//   5 reconcilePrev t0 curr, t1 prev, t2 currMask
//                   u0 prevMask (promotes static warmup pixels; demotes unconfirmed tentative masks that moved)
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
// Looser outlined thresholds for detecting moving/fading-in world UI or stickers in prev frame.
static const float kLooseLumaMin = 0.26;
static const float kLooseFlankMax = 0.34;
static const float kLooseContrastMin = 0.11;

// 4-level mask classification helpers (exact separation of confirmed vs tentative).
bool isConfirmedCore(float m) { return m > 0.90; }
bool isConfirmedAny(float m)  { return m > 0.90 || (m > 0.45 && m < 0.60); }
bool isTentativeCore(float m) { return m > 0.65 && m < 0.85; }
bool isTentativeAny(float m)  { return (m > 0.65 && m < 0.85) || (m > 0.28 && m < 0.42); }
int resolutionScale()         { return max(1, int(blocksY) / 16); } // 1 at <=1440p, 2 at 4K

float perceptual1(float v) { return outputMode == 1 ? sqrt(max(v, 0) / 2.5) : v; }
float3 perceptual3(float3 c) { return outputMode == 1 ? sqrt(max(c, 0.0) / 2.5) : c; }
float lumaOf(float3 c) { return 0.2126 * perceptual1(c.r) + 0.7152 * perceptual1(c.g) + 0.0722 * perceptual1(c.b); }
bool inZone(int2 p) { return p.x >= 0 && p.y >= 0 && p.x < int(zoneSize) && p.y < int(zoneHeight); }
float lumaA(int2 p) { return lumaOf(texA[p + int2(zoneX, zoneY)].rgb); }   // the frame in t0, at a pixel of the zone
float lumaB(int2 p) { return lumaOf(texB[p + int2(zoneX, zoneY)].rgb); }   // the frame in t1
float lumaE(int2 p) { return lumaOf(texE[p + int2(zoneX, zoneY)].rgb); }   // the prev frame in t4 (stage 2)

// Detects when a newly-appeared white outlined stroke sits on a bright white background:
// the white stroke center itself may barely change (|curr - prev| <= 0.035), while its
// dark outline flank dropped sharply (>= 0.08) from bright background to dark outline.
bool outlineAppearedInPrev(int2 p, int kind) {
    const int2 d = (kind & 1) != 0 ? int2(0, 1) : int2(1, 0);
    float minL = 1e30, minR = 1e30;
    int2 posL = p, posR = p;
    bool hasL = false, hasR = false;
    [loop] for (int i = 1; i <= int(flank) && i <= kMaxFlank; ++i) {
        const int2 q = p - i * d, r = p + i * d;
        if (inZone(q)) {
            const float lq = lumaA(q);
            if (lq < minL) { minL = lq; posL = q; hasL = true; }
        }
        if (inZone(r)) {
            const float lr = lumaA(r);
            if (lr < minR) { minR = lr; posR = r; hasR = true; }
        }
    }
    const bool appL = hasL && (lumaE(posL) - minL >= kContrast);
    const bool appR = hasR && (lumaE(posR) - minR >= kContrast);
    return appL || appR;
}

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
bool looseOutlinedInPrev(int2 fullPos, int fw, int fh) {
    const float center = lumaOf(texB[fullPos].rgb);
    if (center < kLooseLumaMin) return false;
    [unroll] for (int kind = 0; kind < 2; ++kind) {
        const int2 d = (kind != 0) ? int2(0, 1) : int2(1, 0);
        float a = 1e30, b = 1e30;
        [loop] for (int i = 1; i <= int(flank) && i <= kMaxFlank; ++i) {
            const int2 q = fullPos - i * d, r = fullPos + i * d;
            if (q.x >= 0 && q.y >= 0 && q.x < fw && q.y < fh) a = min(a, lumaOf(texB[q].rgb));
            if (r.x >= 0 && r.y >= 0 && r.x < fw && r.y < fh) b = min(b, lumaOf(texB[r].rgb));
        }
        const float outerFlank = max(a, b);
        if (center - a >= kContrast && center - b >= kContrast &&
            outerFlank <= kLooseFlankMax && (center - outerFlank) >= kLooseContrastMin) {
            return true;
        }
    }
    return false;
}
bool isCrispOutlined(bool bar, float luma, float outerFlank) {
    return bar && luma >= kCrispLumaMin && outerFlank <= kCrispFlankMax && (luma - outerFlank) >= kCrispContrastMin;
}
float nextCount(float count, bool bar, bool moving, bool stable) {
    if (bar) {
        if (!stable) return 1.0; // present on this frame (allows frame-1 instant), but cannot accumulate stand while changing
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

// Scale-invariant horizontal outlined-text row check for frame-1 subtitle pop-ins and line scrolls.
// Rejects moving world-space UI / world stickers by verifying no unconfirmed moving outlined
// features existed nearby in the previous frame (including outside the zone boundary).
bool inOutlinedTextRow(int2 p, bool zoneSubTransition) {
    const int s = resolutionScale();
    const float s2 = float(s * s);
    const int stripH = 2 * s;
    // Widen horizontal scan window to 3*s so line-end blocks still overlap 3*s+1 text columns
    // (fixes 4K cold-start line-end blind spot where radX=2*s=4 gave at most 5 < 6 columns).
    const int radX = 3 * s;
    const int2 b = min(p / kBlock, int2(int(blocks) - 1, int(blocksY) - 1));
    const int x0 = max(b.x - radX, 0), x1 = min(b.x + radX, int(blocks) - 1);

    float bestRowCrisp = 0;
    int bestActive = 0;
    int bestY0 = b.y;
    const int startMin = max(0, b.y - stripH + 1);
    const int startMax = min(int(blocksY) - 1, b.y);
    [loop] for (int r0 = startMin; r0 <= startMax; ++r0) {
        const int r1 = min(r0 + stripH - 1, int(blocksY) - 1);
        float rowCrisp = 0;
        int active = 0;
        [loop] for (int x = x0; x <= x1; ++x) {
            float colCrisp = 0;
            [loop] for (int ry = r0; ry <= r1; ++ry) colCrisp += texC[int2(x, ry)].y;
            rowCrisp += colCrisp;
            if (colCrisp >= 8.0 * float(s)) ++active;
        }
        if (rowCrisp > bestRowCrisp) {
            bestRowCrisp = rowCrisp;
            bestActive = active;
            bestY0 = r0;
        }
    }

    // Sum unconfirmed moving loose-outlined pixels in prev frame across the local neighborhood.
    // Limit downward scan to 2*s blocks so a fading bottom objective prompt cannot veto dialogue rows above.
    const int nx0 = max(b.x - 6 * s, 0), nx1 = min(b.x + 6 * s, int(blocks) - 1);
    const int ny0 = max(bestY0 - 3 * s, 0), ny1 = min(bestY0 + stripH - 1 + 2 * s, int(blocksY) - 1);
    float nearPrevMoving = 0;
    [loop] for (int ny = ny0; ny <= ny1; ++ny)
        [loop] for (int nx = nx0; nx <= nx1; ++nx)
            nearPrevMoving += texC[int2(nx, ny)].w;

    if (zoneSubTransition) {
        // Confirmed-static subtitle just changed/scrolled: protect all rows (1-4 lines),
        // while rejecting a moving world-UI cluster whose prevMovingLoose dominates currCrisp.
        return bestActive >= 2 * s && bestRowCrisp >= 24.0 * s2 &&
               nearPrevMoving < max(24.0 * s2, bestRowCrisp * 0.65);
    }
    // Cold-start pop-in from empty subtitle zone: protect lower 75% of zone (lines 1-3+),
    // require a strong horizontal text run, and keep world-UI rejection strict (prevMoving << currCrisp)
    // without letting minor HDR foliage/noise veto a 2000-px subtitle line.
    if (b.y < int(blocksY) / 4) return false;
    const int minColdActive = (s > 1) ? 5 : 3;
    return bestActive >= minColdActive && bestRowCrisp >= 44.0 * s2 &&
           nearPrevMoving < max(24.0 * s2, bestRowCrisp * 0.12);
}

// x: accept level (0 none, 0.5 tentative frame-1, 1.0 confirmed static), y: write memory (1/0)
float2 judge(int2 p, int kind, bool allowInstant, bool zoneSubTransition) {
    const float own = pick(texA[p], kind);
    if (!isBar(own)) return float2(0, 0);
    const int2 d = (kind & 1) != 0 ? int2(1, 0) : int2(0, 1);
    bool stood = hasStood(own);
    int length = 1;
    int known = (reset == 0 && pick(texB[p], kind) > 0) ? 1 : 0;
    const float ownCrisp = texD[p].x;
    const bool isDarkKind = (kind >= 2);
    const bool ownInstantCrisp = isDarkKind ? (ownCrisp > 1.55 && ownCrisp < 1.65) : (ownCrisp > 0.5);
    const bool ownAppearedCrisp = isDarkKind ? (ownCrisp > 1.55 && ownCrisp < 1.65) : (ownCrisp > 1.25 && ownCrisp < 1.75);
    int crispLen = (allowInstant && ownInstantCrisp) ? 1 : 0;
    int appearedLen = (allowInstant && ownAppearedCrisp) ? 1 : 0;
    int stayedTentLen = (kind < 2 && ownCrisp > 1.75) ? 1 : 0;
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
            const float qc = texD[q].x;
            if (allowInstant && (isDarkKind ? (qc > 1.55 && qc < 1.65) : (qc > 0.5))) ++crispLen;
            if (allowInstant && (isDarkKind ? (qc > 1.55 && qc < 1.65) : (qc > 1.25 && qc < 1.75))) ++appearedLen;
            if (kind < 2 && qc > 1.75) ++stayedTentLen;
        }
        if (!ended) return float2(0, 0);
    }
    if (length < int(shortest)) return float2(0, 0);
    if (stood && longNoBar(beyond0) && longNoBar(beyond1)) return float2(1.0, 1.0);
    // Unlike expanding crosshair reticles, subtitles do not spread outward: keep followed tight
    // (<= 1 px growth and short memory) and never fire on newly-moved crisp strokes.
    const bool movedCrisp = (ownCrisp > 1.25 && ownCrisp < 1.75);
    if (!movedCrisp && known >= int(shortest) && length - known <= 1) return float2(1.0, 0.0);
    // Tentative frame-1 subtitle bar stayed pixel-exact on frame 2 -> proven static screen subtitle!
    if (stayedTentLen >= int(shortest)) return float2(1.0, 1.0);
    // Tentative frame-1 instant lock for crisp outlined subtitle pop-in / scroll.
    // Cold-start requires newly appeared strokes so a stationary camera never masks world UI.
    if (allowInstant && crispLen >= int(shortest) && (zoneSubTransition || appearedLen >= 1))
        return float2(0.5, 0.0);
    return float2(0, 0);
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    const int2 p = int2(id.xy);
    if (stage == 0) {                       // per-block motion, currCrisp, lostConfirmedSub, prevMovingLoose
        if (id.x >= blocks || id.y >= blocksY) return;
        uint fwU = 0, fhU = 0;
        texB.GetDimensions(fwU, fhU);
        const int fw = int(fwU), fh = int(fhU);
        const int2 zone = int2(zoneX, zoneY);
        float change = 0, detail = 0;
        float crispCount = 0, lostConfCount = 0, prevMovingCount = 0;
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
                    if (abs(dd) > 0.008 || g < 0.04) detail += g * 0.5;
                    const float pm = texC[q].x;
                    if (isConfirmedCore(pm) && abs(dd) >= 0.08) lostConfCount += 1.0;
                    // Moving world-UI leaves its previous bright stroke behind (before - now >= 0.035);
                    // a fading-in static bottom objective prompt brightens in place (now > before) and must not veto dialogue.
                    if (!isConfirmedAny(pm) && (before - now) >= 0.035 && before >= kLooseLumaMin) {
                        if (looseOutlinedInPrev(q + zone, fw, fh)) prevMovingCount += 1.0;
                    }
                }
                if (now >= kCrispLumaMin) {
                    float f0, l0, f1, l1;
                    const bool b0 = barAt(q, 0, f0, l0);
                    const bool b1 = barAt(q, 1, f1, l1);
                    if (isCrispOutlined(b0, l0, f0) || isCrispOutlined(b1, l1, f1)) {
                        crispCount += 1.0;
                    }
                }
            }
        // On top/left/right zone-border blocks, inspect a 3*scale-block apron outside the zone in prev frame
        // so moving world-UI crossing into the subtitle zone from above/left/right is rejected on frame 1.
        // Skip bottom border so bottom-edge objective prompts never self-veto dialogue lines above them.
        if (reset == 0 && (p.x == 0 || p.x == int(blocks) - 1 || p.y == 0)) {
            const int apron = 3 * resolutionScale() * kBlock;
            int ax0 = p.x * kBlock, ax1 = ax0 + kBlock;
            int ay0 = p.y * kBlock, ay1 = ay0 + kBlock;
            if (p.x == 0) ax0 -= apron;
            if (p.x == int(blocks) - 1) ax1 += apron;
            if (p.y == 0) ay0 -= apron;
            [loop] for (int ay = ay0; ay < ay1; ay += 2)
                [loop] for (int ax = ax0; ax < ax1; ax += 2) {
                    if (ax >= 0 && ax < int(zoneSize) && ay >= 0 && ay < int(zoneHeight)) continue;
                    const int2 fp = int2(ax, ay) + zone;
                    if (fp.x < 0 || fp.y < 0 || fp.x >= fw || fp.y >= fh) continue;
                    const float before = lumaOf(texB[fp].rgb);
                    if (before < kLooseLumaMin) continue;
                    const float now = lumaOf(texA[fp].rgb);
                    if ((before - now) >= 0.035 && looseOutlinedInPrev(fp, fw, fh)) {
                        prevMovingCount += 4.0;
                    }
                }
        }
        const float n = float(kBlock * kBlock);
        change /= n; detail /= n;
        const float moving = (reset == 0 && change > kMoveFloor && change >= kMoveRatio * (detail + 1e-7)) ? 1.0 : 0.0;
        outA[p] = float4(moving, crispCount, lostConfCount, prevMovingCount);
        return;
    }
    if (stage == 1) {                       // zone-level motion and confirmed-subtitle transition summary
        if (id.x != 0 || id.y != 0) return;
        int moving = 0;
        float totalLostConf = 0;
        [loop] for (uint y = 0; y < blocksY; ++y)
            [loop] for (uint x = 0; x < blocks; ++x) {
                const float4 blk = texA[int2(x, y)];
                moving += blk.x > 0.5 ? 1 : 0;
                totalLostConf += blk.z;
            }
        const float s = float(resolutionScale());
        const float zoneMoving = (reset == 0 && moving * kMoveShareDivisor >= int(blocks * blocksY)) ? 1.0 : 0.0;
        const float zoneSubTransition = (reset == 0 && totalLostConf >= 16.0 * s * s) ? 1.0 : 0.0;
        outA[int2(0, 0)] = float4(zoneMoving, zoneSubTransition, 0, 0);
        return;
    }
    if (id.x >= zoneSize || id.y >= zoneHeight) return;
    if (stage == 2) {                       // per-pixel counts + crisp state map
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
        const int2 zp = p + int2(zoneX, zoneY);
        const float3 diffRgb = (reset == 0) ? abs(perceptual3(texA[zp].rgb) - perceptual3(texE[zp].rgb)) : float3(0, 0, 0);
        const float maxDiff = max(diffRgb.r, max(diffRgb.g, diffRgb.b));
        const bool staticMatch = (reset == 0) && maxDiff <= 0.035;
        // A stationary overlay pixel either stays fixed (opaque, maxDiff <= 0.035) or changes
        // strictly less than its immediate background flank (translucent overlay over moving world).
        // This rejects low-contrast/dimmed moving world UI sliding over a stationary foreground/shirt.
        float flankDiffX = 0.0, flankDiffY = 0.0;
        if (reset == 0 && maxDiff > 0.035 && maxDiff <= 0.10) {
            const int fl = min(int(flank), kMaxFlank);
            const int2 lx = p - int2(fl, 0), rx = p + int2(fl, 0);
            const int2 uy = p - int2(0, fl), dy = p + int2(0, fl);
            if (inZone(lx)) flankDiffX = max(flankDiffX, abs(lumaA(lx) - lumaOf(texE[lx + int2(zoneX, zoneY)].rgb)));
            if (inZone(rx)) flankDiffX = max(flankDiffX, abs(lumaA(rx) - lumaOf(texE[rx + int2(zoneX, zoneY)].rgb)));
            if (inZone(uy)) flankDiffY = max(flankDiffY, abs(lumaA(uy) - lumaOf(texE[uy + int2(zoneX, zoneY)].rgb)));
            if (inZone(dy)) flankDiffY = max(flankDiffY, abs(lumaA(dy) - lumaOf(texE[dy + int2(zoneX, zoneY)].rgb)));
        }
        const bool stableX = (reset != 0) || (maxDiff <= 0.035) || (!crisp0 && maxDiff <= 0.10 && maxDiff <= 0.65 * flankDiffX);
        const bool stableY = (reset != 0) || (maxDiff <= 0.035) || (!crisp1 && maxDiff <= 0.10 && maxDiff <= 0.65 * flankDiffY);
        // Bright outlined strokes (dark outline <= 0.22) still count when the subtitle zone moves,
        // while dimmed prompts over bright/midtone foreground clothing (outline > 0.22) require local motion.
        const bool darkBand0 = zoneMoving && ((crisp0 && f0 <= 0.22) || (!b0 && l0 <= 0.22));
        const bool darkBand1 = zoneMoving && ((crisp1 && f1 <= 0.22) || (!b1 && l1 <= 0.22));
        outA[p] = float4(nextCount(c.x, b0, nearMoving || darkBand0, stableX),
                         nextCount(c.y, b1, nearMoving || darkBand1, stableY),
                         nextCount(c.z, b2, nearMoving, stableX),
                         nextCount(c.w, b3, nearMoving, stableY));
        float crispState = 0.0;
        if (crisp0 || crisp1) {
            if (reset != 0) {
                crispState = 1.0;
            } else {
                const float prevM = texD[p].x;
                const bool wasCore = isConfirmedCore(prevM) || isTentativeCore(prevM);
                if (wasCore && staticMatch) {
                    crispState = 2.0;
                } else if (!staticMatch) {
                    crispState = 1.5;
                } else {
                    const bool outlineApp = (crisp0 && outlineAppearedInPrev(p, 0)) ||
                                            (crisp1 && outlineAppearedInPrev(p, 1));
                    crispState = outlineApp ? 1.5 : 1.0;
                }
            }
        } else if (reset == 0 &&
                   ((b2 && l2 <= 0.14 && -f2 >= 0.52) || (b3 && l3 <= 0.14 && -f3 >= 0.52)) &&
                   (lumaE(p) - lumaA(p)) >= 0.25) {
            // Newly appeared pitch-black subtitle outline flanked on both sides by bright white
            // (e.g. white glyph over bright white strut/shirt): mark 1.6 for frame-1 capture while
            // rejecting midtone moving shadows over tarmac/foliage.
            crispState = 1.6;
        } else if (reset == 0 && ((b0 && !stableX) || (b1 && !stableY) || (b2 && !stableX) || (b3 && !stableY))) {
            // Non-crisp (e.g. dimmed/translucent or dark-icon) bar that moved on this frame.
            crispState = -1.0;
        }
        outB[p] = float4(crispState, 0, 0, 0);
        return;
    }
    if (stage == 3) {                       // found, followed, stayedTentative, and tentative instant bars
        const float4 before = reset != 0 ? float4(0, 0, 0, 0) : texB[p];
        const bool zoneSubTransition = (reset == 0 && texE[int2(0, 0)].y > 0.5);
        const bool rowInstant = (reset == 0) && inOutlinedTextRow(p, zoneSubTransition);
        const float subMemory = min(float(memory), 4.0);
        float4 after;
        float acceptLevel = 0.0;
        float4 foundFlags = float4(0, 0, 0, 0);
        const bool ownDarkOutlineApp = (texD[p].x > 1.55 && texD[p].x < 1.65);
        [unroll] for (int kind = 0; kind < 4; ++kind) {
            const bool instantOk = rowInstant && (kind < 2 || ownDarkOutlineApp);
            const float2 j = judge(p, kind, instantOk, zoneSubTransition);
            acceptLevel = max(acceptLevel, j.x);
            if (kind == 0) foundFlags.x = j.y; else if (kind == 1) foundFlags.y = j.y;
            else if (kind == 2) foundFlags.z = j.y; else foundFlags.w = j.y;
        }
        // Coherent-text rigidity check for temporal confirmed accept:
        // when a world-space UI (e.g. dimmed interact prompt) slides over itself, ~20-30% of
        // uniform-color strokes accidentally overlap while 50-80% of strokes in the same neighborhood
        // move violently. Protect confirmed static crisp-outlined subtitles (ownCrisp > 1.75) from
        // moving textured background (qc == -1.0) or a newly popping second subtitle line on another row.
        if (reset == 0 && acceptLevel > 0.75) {
            const bool ownStaticCrisp = (texD[p].x > 1.75);
            const int s = resolutionScale();
            const int step = 6 * s;
            int localMoving = 0, localStatic = 0;
            [loop] for (int dy = -2; dy <= 2; ++dy)
                [loop] for (int dx = -3; dx <= 3; ++dx) {
                    const int2 q = p + int2(dx * step, dy * step);
                    if (!inZone(q)) continue;
                    const float qc = texD[q].x;
                    if (ownStaticCrisp) {
                        if (abs(dy) <= 1 && qc > 1.25 && qc < 1.75) ++localMoving;
                        else if (qc > 1.75) ++localStatic;
                    } else if (qc < -0.5 || (qc > 1.25 && qc < 1.75)) {
                        ++localMoving;
                    } else {
                        const float4 qs = texA[q];
                        if (hasStood(qs.x) || hasStood(qs.y) || hasStood(qs.z) || hasStood(qs.w) || qc > 1.75) ++localStatic;
                    }
                }
            if (localMoving >= 4 && localMoving * 2 >= (localMoving + localStatic)) {
                acceptLevel = 0.0;
                foundFlags = float4(0, 0, 0, 0);
            }
        }
        after.x = foundFlags.x > 0.5 ? subMemory : max(before.x - 1.0, 0.0);
        after.y = foundFlags.y > 0.5 ? subMemory : max(before.y - 1.0, 0.0);
        after.z = foundFlags.z > 0.5 ? subMemory : max(before.z - 1.0, 0.0);
        after.w = foundFlags.w > 0.5 ? subMemory : max(before.w - 1.0, 0.0);
        outA[p] = float4(acceptLevel, 0, 0, 0);
        outB[p] = after;
        return;
    }
    if (stage == 4) {                       // 4-level mask: 1.0 conf core, 0.75 tent core, 0.5 conf skirt, 0.35 tent skirt
        bool confCore = false, tentCore = false, confSkirt = false, tentSkirt = false;
        const int g = min(int(grow), kMaxGrow);
        const int cg = max(1, g - 1);
        const int g2 = g * g + 1;
        const int cg2 = cg * cg + 1;
        [loop] for (int j = -g; j <= g; ++j)
            [loop] for (int i = -g; i <= g; ++i) {
                const int d2 = i * i + j * j;
                if (d2 > g2) continue;
                const int2 q = p + int2(i, j);
                if (!inZone(q)) continue;
                const float acc = texA[q].x;
                if (acc > 0.75) {
                    confSkirt = true;
                    if (d2 <= cg2) confCore = true;
                } else if (acc > 0.25) {
                    tentSkirt = true;
                    if (d2 <= cg2) tentCore = true;
                }
            }
        if (!confCore) {                    // inside a small closed shape: an accepted bar near on all four sides
            static const int2 dirs[4] = {int2(1, 0), int2(-1, 0), int2(0, 1), int2(0, -1)};
            const int h = min(int(hole), kMaxHole);
            bool allAny = true, allConf = true;
            [loop] for (int n = 0; n < 4; ++n) {
                bool hitAny = false, hitConf = false;
                [loop] for (int k = 1; k <= h; ++k) {
                    const int2 q = p + dirs[n] * k;
                    if (!inZone(q)) continue;
                    const float acc = texA[q].x;
                    if (acc > 0.25) {
                        hitAny = true;
                        if (acc > 0.75) hitConf = true;
                        break;
                    }
                }
                if (!hitAny) { allAny = false; allConf = false; break; }
                if (!hitConf) allConf = false;
            }
            if (allConf) confCore = true;
            else if (allAny) tentCore = true;
        }
        const float outMask = confCore ? 1.0 : (tentCore ? 0.75 : (confSkirt ? 0.5 : (tentSkirt ? 0.35 : 0.0)));
        outA[p] = float4(outMask, 0, 0, 0);
        return;
    }
    {                                       // stage 5: pair-consistent reconciliation of prevMask
        if (reset != 0) return;
        const float mNow = texC[p].x;
        const float mPrev = outA[p].x;
        const int2 zp = p + int2(zoneX, zoneY);
        const bool staticMatch = all(abs(perceptual3(texA[zp].rgb) - perceptual3(texB[zp].rgb)) <= 0.035);
        // 1) Promote newly confirmed static subtitle pixels into prevMask (fixes warmup B->C pop-out ghosts).
        if (isConfirmedCore(mNow) && !isConfirmedCore(mPrev) && staticMatch) {
            outA[p] = float4(1.0, 0, 0, 0);
            return;
        }
        if (isConfirmedAny(mNow) && !isConfirmedAny(mPrev) && !isTentativeCore(mPrev) && staticMatch) {
            outA[p] = float4(0.5, 0, 0, 0);
            return;
        }
        // 2) Demote unconfirmed tentative prevMask pixels ONLY when outlined text actually moved
        //    nearby in curr (moving world UI safety net), NOT when a 1-frame-shifted subtitle simply
        //    disappeared cleanly (prevents shattering pop-out frames like 多字幕 f886->887).
        if (isTentativeAny(mPrev) && mNow <= 0.25 && !staticMatch) {
            const bool zoneSubTransition = (texE[int2(0, 0)].y > 0.5);
            if (!zoneSubTransition) {
                const int s = resolutionScale();
                const int2 b = min(p / kBlock, int2(int(blocks) - 1, int(blocksY) - 1));
                float nearCurrCrisp = 0.0;
                [loop] for (int ny = max(b.y - s, 0); ny <= min(b.y + s, int(blocksY) - 1); ++ny)
                    [loop] for (int nx = max(b.x - s, 0); nx <= min(b.x + s, int(blocks) - 1); ++nx)
                        nearCurrCrisp += texD[int2(nx, ny)].y;
                if (nearCurrCrisp >= 16.0 * float(s * s)) {
                    outA[p] = float4(0.0, 0, 0, 0);
                }
            }
        }
        return;
    }
}
