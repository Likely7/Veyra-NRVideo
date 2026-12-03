// SPDX-License-Identifier: GPL-3.0-only
// Adapted from elefterian's Veyra AMD issue #391 object-8 patch, 32bd05cbbfbe2454e6bc5a488d5e147394e0d90e.
// Veyra-AMD flow pyramid planes, VEYRA_AMD_THIN_GROW=1: the thin part's own vector (helicopter
// tail, a head) searched around the object it belongs to. GPU port of variant B of
// tools/fast_proto.py (Fable, 27.11): every candidate of the pyramid matches blocks over 16-32 px
// of context, so a thin part in front of a fast background ends up with the background's vector;
// the plane step then gives the whole tail the background vector. Here:
//  1 background reference: median of the plane field over 41x41 blocks (21x21 samples, stride 2)
//    on a 4x4-block cell grid, and the median deviation of plane from it (mad);
//  2 seed: blocks whose pyramid vector is far from the background (> max(16, 0.4 |bg|, 3 mad)),
//    explains its own 16x16 px (cost < tOwn, < 0.5 cost(bg)) and, where it disagrees with plane,
//    beats plane by 2x; the largest 8-connected part (>= nBlob blocks) is the object; one affine
//    model of its pyramid vectors (RANSAC 300, inlier 3 px, then least squares);
//  3 rounds: blocks outside the object, untested, within `reach` blocks of it, with cost(plane) >
//    tRef: search +-40 px step 4 (quarter luma) around the nearest object block's vector (within
//    4 blocks) or the model, refine +-2 (half luma); accept when cost < accept x cost(plane) and
//    the vector is within `agree` px of the median of object vectors within 4 blocks; smoothing
//    (>= 2 agreeing accepted neighbours: their median) and 2 ring passes (undecided candidates
//    next to accepted blocks try the neighbours' median);
//  4 output: plane; object blocks whose plane vector is > 8 px from the pyramid take the pyramid;
//    accepted blocks take the found vector.
// Costs: mean |cur - prev(x + v)| over the block's 16x16 px window (8x8 half-res samples, 4x4
// quarter-res for the coarse search), luma levels 0..255. Vectors (dy, dx) full px unless noted.
// One shader, the stage is a constant; every intermediate is a UAV (no state changes between stages).
Texture2D<float> curHalf : register(t0);
Texture2D<float> prevHalf : register(t1);
Texture2D<float> curQuarter : register(t2);
Texture2D<float> prevQuarter : register(t3);
Texture2D<float2> planeField : register(t4);     // (dy, dx)
RWTexture2D<int2> pyrField : register(u0);       // pyramid output (dx, dy)
RWTexture2D<float4> bgRef : register(u1);        // per cell: (dy, dx, mad, 0)
RWTexture2D<float4> costs : register(u2);        // (c_pyr, c_plane, c_bg, 0)
globallycoherent RWTexture2D<uint> lab0 : register(u3);   // union-find parents (block index + 1, 0 = not seed)
RWTexture2D<uint> lab1 : register(u4);           // component labels = root index + 1
RWTexture2D<uint> counts : register(u5);         // size of the component whose label - 1 is this block
RWTexture2D<uint> misc : register(u6);           // 8x1: [0] largest part (size << 17 | index), [1] object size, [2] best hypothesis (inliers << 9 | id), [3] candidates, [4..7] box (W-1-min x, H-1-min y, max x, max y)
RWTexture2D<uint> blobList : register(u7);       // [0], [1]: first / last grid row with an own vector (stage 36, for stage 37); [2 + 63 tid + j]: stage 37's per-thread list
RWTexture2D<float4> model : register(u8);        // 2x1: (dx coeffs, valid), (dy coeffs, 0) over (x/1000, y/1000, 1) px
RWTexture2D<float4> st0 : register(u9);          // (flags, F dy, F dx, 0); flags: 1 object seed, 2 accepted, 4 tested, 8 ring-tried
RWTexture2D<float4> st1 : register(u10);
RWTexture2D<uint> jfa0 : register(u11);          // nearest object block index + 1
RWTexture2D<uint> jfa1 : register(u12);
RWTexture2D<float4> rnd : register(u13);         // this round: (flags 1 candidate 2 accepted, v dy, v dx, 0)
RWTexture2D<float4> objF : register(u14);        // (vector dy, dx, is object, 0)
RWTexture2D<float2> baseField : register(u15);   // plane, or pyramid on object blocks far from plane
RWTexture2D<float2> outField : register(u16);    // result (dy, dx)
RWTexture2D<float> uiMaskOut : register(u18);     // VEYRA_AMD_THIN_UI: block mask (object blocks + 1 block) for the local protection
RWTexture2D<float> zoneOut : register(u20);       // VEYRA_AMD_ZONE_DEBUG: 0..1 per block, the zone treated as the object
RWTexture2D<float2> marginOut : register(u19);   // VEYRA_AMD_THIN_MARGIN: the object's vector carried M blocks around it
RWTexture2D<uint> candList : register(u17);      // CAND_MAX x 1 candidate block indices of this round (count in misc[3])
// VEYRA_AMD_THIN_MEMORY=1: the object block memory across frames (ping-pong by memP), the last valid object model
// (2x1: as `model`, age in [1].w) and per-component sums for the choice of the object part (4 x gridW per row:
// sum x, sum y, blocks next to the remembered object, blocks inside the centre ellipse)
RWTexture2D<float> mem0 : register(u21);
RWTexture2D<float> mem1 : register(u22);
RWTexture2D<float4> memModel : register(u23);
RWTexture2D<uint> compSums : register(u24);
RWTexture2D<float4> camModel : register(u25);
RWTexture2D<float4> confState : register(u26);
// VEYRA_AMD_THIN_FILL (with memory): closing ping-pong and the filled, single-part object mask the outputs use
RWTexture2D<float> fill0 : register(u27);
RWTexture2D<float> fill1 : register(u28);
RWTexture2D<float> fillOut : register(u29);
RWTexture2D<float> coarse : register(u30);
RWTexture2D<float4> ownVec : register(u31);
RWTexture2D<float> pinMap : register(u32);       // VEYRA_AMD_THIN_PIN: 1 pinned to the screen, 0.5 no pattern (undecided), 0 not      // VEYRA_AMD_THIN_VECSEL: object blocks' own vectors (dy, dx, has one, its cost)       // fill: 1/4 block grid, 0 empty, 1 object, 2 reached from the frame edge   // 1x1: (object confidence C, centre x, centre y of the object box in blocks, had an object)   // VEYRA_AMD_THIN_GLOBAL_BG: 2x1 camera affine model (dx coeffs, valid), (dy coeffs, residual scale)

SamplerState pointClamp : register(s0);
SamplerState linearClamp : register(s1);

cbuffer Constants : register(b0)
{
    uint gridW, gridH, halfW, halfH, quarterW, quarterH;
    uint stage, arg, cellW, cellH;
    float reach, agree, accept, tOwn, tRef;
    uint nBlob;
    uint workW, workH;      // unused
    float margin, marginZero;  // stage 21: margin in blocks (999: the object model for every block); marginZero 1: flat zero in the zone
    float memOn, memDecay, centreEdge;   // VEYRA_AMD_THIN_MEMORY: on, decay per frame (0 = forget, after a reset), part weight at the frame edge
    uint memP;                           // which of mem0 / mem1 is this frame's memory
    float tTex, tGap, ellRx, ellRy;      // with memory: seed texture floor, seed gap over the background, centre ellipse (0 = off)
    float globalOn, confOn, confForce, detector;   // camera-model background; object confidence (else C = 1), C forced (>= 0); detector 2
    float fillOn, fillR, fillD, tVeto;   // VEYRA_AMD_THIN_FILL: closing radius; fillD > 0: holes enclosed on 4 sides within fillD blocks,
                                         // memory before the fill; fillD 0: holes unreachable from the frame edge, memory after; veto
    float seedBg, resT, vecSel, pinOn;   // seed background (0 41x41, 1 camera, 2 either, 3 camera if its residual < resT); vector choice; pinned
    float pinK, pinMin, pinAgree, pinProj;   // pinned: |v| <= pinK |camera| (or, pinProj > 0, v along the camera <= pinProj |camera|),
                                              // camera >= pinMin px, pinAgree > 0: within pinAgree px of the object model
    float bypassOn, bypassCam, edgeCost, flatSearched;   // flatSearched: a block without a pattern prefers the nearest searched vector
    float colOn, tCol, tieOn, bgRestore;   // COLSEARCH: growth search over pixels like the block centre (|luma - centre| < tCol);
                                           // TIE: zero only when strictly better; BG_RESTORE: blocks of background restored around the zone
    float recheck, fillCur, pinFused, roiM;   // pinFused (budget): stage 38 also writes the pinned flags (stage 39); roiM: VEYRA_AMD_THIN_ROI   // fillCur (VEYRA_AMD_THIN_FILL_CUR): fill from this frame's object only, memory over it after   // VEYRA_AMD_THIN_RECHECK: remembered / filled patterned blocks the camera explains better leave the mask
                                                 // edgeCost: object blocks near the mask edge - 1 cost over mask pixels only, 2 window 8x8
    float testModel, pad57, pad58, pad59;   // object-3 test only (VEYRA_AMD_TEST_MODEL): 1 the object model's solution x 1e7, 2 the same without the sanity check
};

static const uint LIST_MAX = 4096;
static const uint CAND_MAX = 16384;   // candidates searched per round (one group each, 128 x 128 groups)
static const int CELL = 8;           // background reference cell, blocks
static const int TILE = 8;           // object tiles for the distance to the object, blocks
groupshared float2 gsv[441];
groupshared uint gsCount;
groupshared float gsSum[64][12];
groupshared float gsE[64];
groupshared uint gsK[64];

bool inGrid(int2 q) { return q.x >= 0 && q.y >= 0 && q.x < int(gridW) && q.y < int(gridH); }
int2 posOf(uint idx) { return int2(idx % gridW, idx / gridW); }
uint tilesW() { return (gridW + TILE - 1) / TILE; }
uint tilesH() { return (gridH + TILE - 1) / TILE; }
uint labAt(uint p, int2 q) { return p ? lab1[q] : lab0[q]; }
float memCur(int2 q) { return memP ? mem1[q] : mem0[q]; }
float memPrev(int2 q) { return memP ? mem0[q] : mem1[q]; }
uint jfaAt(uint p, int2 q) { return p ? jfa1[q] : jfa0[q]; }
float4 stAt(uint p, int2 q) { return p ? st1[q] : st0[q]; }
void stPut(uint p, int2 q, float4 v) { if (p) st1[q] = v; else st0[q] = v; }
float2 pyrAt(int2 q) { const int2 v = pyrField[q]; return float2(v.y, v.x); }
// the seed's own vector: the pyramid's, or with VEYRA_AMD_THIN_DETECTOR=2 the stay vector found by the seed (costs.xz)
float2 seedAt(int2 q) { if (memOn > 0.5 && detector > 1.5) { const float4 c = costs[q]; return float2(c.x, c.z); } return pyrAt(q); }
bool fillEnclose() { return fillOn > 0.5 && fillD > 0; }   // fill mode 1 (enclosed holes)
// VEYRA_AMD_THIN_ROI=<M blocks> (budget, with memory): seeds and the 41x41 median only in a box - the previous frame's object
// part box (blobList[4090..4093], valid [4094]) + M while the previous C > 0.5, else the centre ellipse's box + M
static const uint ROI_AT = 4090;
void roiBox(out int2 lo, out int2 hi)
{
    const int M = int(roiM);
    if (memDecay > 0 && confState[uint2(0, 0)].x > 0.5 && blobList[uint2(ROI_AT + 4, 0)] == 1u)   // object-3: not across a break
    {
        lo = int2(blobList[uint2(ROI_AT, 0)], blobList[uint2(ROI_AT + 1, 0)]) - M;
        hi = int2(blobList[uint2(ROI_AT + 2, 0)], blobList[uint2(ROI_AT + 3, 0)]) + M;
        return;
    }
    const float2 c = 0.5 * float2(gridW, gridH), r = float2(gridW, gridH) * (ellRx > 0 ? float2(ellRx, ellRy) : float2(0.5, 0.5));
    lo = int2(c - r) - M; hi = int2(c + r) + M;
}
bool inRoi(int2 q) { if (roiM <= 0 || memOn < 0.5) return true; int2 lo, hi; roiBox(lo, hi); return all(q >= lo) && all(q <= hi); }
bool memFirst() { return fillEnclose() && fillCur < 0.5; }     // mode 1: memory before the fill (else after, over the filled mask)
bool objOut(uint p, int2 q)
{
    if (memOn > 0.5 && memFirst()) return fillOut[q] > 0.5;
    return memOn > 0.5 ? memCur(q) > 0.5 : (uint(stAt(p, q).x) & 3u) != 0;
}

float prevAt(float y, float x)
{
    return prevHalf.SampleLevel(linearClamp, float2((x + 0.5) / halfW, (y + 0.5) / halfH), 0);
}

// the block's 16x16 px window = 8x8 half-res samples from (4b - 2)
// mean |horizontal| + |vertical| luma step over the same window (the block's pattern)
float texHalf(int2 b)
{
    float s = 0;
    [loop] for (int i = 0; i < 8; ++i)
    {
        const int cy = clamp(b.y * 4 - 2 + i, 0, int(halfH) - 2);
        [unroll] for (int j = 0; j < 8; ++j)
        {
            const int cx = clamp(b.x * 4 - 2 + j, 0, int(halfW) - 2);
            const float c = curHalf[uint2(cx, cy)];
            s += abs(curHalf[uint2(cx + 1, cy)] - c) + abs(curHalf[uint2(cx, cy + 1)] - c);
        }
    }
    return s / 64.0;
}

float costHalf(int2 b, float2 v)
{
    float s = 0;
    [loop] for (int i = 0; i < 8; ++i)
    {
        const int cy = clamp(b.y * 4 - 2 + i, 0, int(halfH) - 1);
        [unroll] for (int j = 0; j < 8; ++j)
        {
            const int cx = clamp(b.x * 4 - 2 + j, 0, int(halfW) - 1);
            s += abs(curHalf[uint2(cx, cy)] - prevAt(cy + v.x * 0.5, cx + v.y * 0.5));
        }
    }
    return s / 64.0;
}

// VEYRA_AMD_THIN_EDGECOST: the matching cost of an object block near the mask edge, without the background around it:
// 1 - over the window pixels whose block is in the object mask only (normalised; < 24 of 64 counted: 1e9),
// 2 - over the central 4x4 half-res samples (8x8 px) only
float costEdge(int2 b, float2 v, uint p)
{
    float s = 0, n = 0;
    [loop] for (int i = 0; i < 8; ++i)
    {
        const int cy = clamp(b.y * 4 - 2 + i, 0, int(halfH) - 1);
        [unroll] for (int j = 0; j < 8; ++j)
        {
            const int cx = clamp(b.x * 4 - 2 + j, 0, int(halfW) - 1);
            const bool use = edgeCost > 1.5 ? (i >= 2 && i < 6 && j >= 2 && j < 6) : objOut(p, int2(cx, cy) / 4);
            if (!use) continue;
            s += abs(curHalf[uint2(cx, cy)] - prevAt(cy + v.x * 0.5, cx + v.y * 0.5)); n += 1;
        }
    }
    return n >= (edgeCost > 1.5 ? 16.0 : 24.0) ? s / n : 1e9;
}

// VEYRA_AMD_THIN_COLSEARCH: costHalf over the window samples whose luma is within tCol of the block centre's (the part of
// the object the block is on, not the background behind a fin); normalised; < 16 of 64 such samples: the plain cost
float costHalfCol(int2 b, float2 v)
{
    float c = 0;
    [unroll] for (int i = 1; i <= 2; ++i) [unroll] for (int j = 1; j <= 2; ++j)
        c += curHalf[uint2(clamp(b.x * 4 + j, 0, int(halfW) - 1), clamp(b.y * 4 + i, 0, int(halfH) - 1))];
    c *= 0.25;
    float s = 0, n = 0, sa = 0;
    [loop] for (int i = 0; i < 8; ++i)
    {
        const int cy = clamp(b.y * 4 - 2 + i, 0, int(halfH) - 1);
        [unroll] for (int j = 0; j < 8; ++j)
        {
            const int cx = clamp(b.x * 4 - 2 + j, 0, int(halfW) - 1);
            const float cur = curHalf[uint2(cx, cy)];
            const float e = abs(cur - prevAt(cy + v.x * 0.5, cx + v.y * 0.5));
            sa += e;
            if (abs(cur - c) < tCol) { s += e; n += 1; }
        }
    }
    return n >= 16 ? s / n : sa / 64.0;
}

// budget 29.11: path halving (a block's parent becomes its grandparent, InterlockedMin, so only ever towards the root
// of the same tree); the roots and so the labels (the smallest block index of each part) stay the same, the chains
// over a large filled mask get short
// object-2 diagnostics: the union-find loops' caps hit, counted in blobList[4095] (never cleared; read back by the host)
void ufCapHit() { InterlockedAdd(blobList[uint2(4095, 0)], 1u); }
uint findRoot(uint x)
{
    [loop] for (int it = 0; it < 8192; ++it)
    {
        const uint p = lab0[posOf(x)] - 1;
        if (p == x) return x;
        const uint g = lab0[posOf(p)] - 1;
        if (g != p) InterlockedMin(lab0[posOf(x)], g + 1);
        x = g;
    }
    ufCapHit();
    return x;
}

void unite(uint a, uint b)
{
    [loop] for (int it = 0; it < 256; ++it)
    {
        a = findRoot(a); b = findRoot(b);
        if (a == b) return;
        if (a < b) { const uint s = a; a = b; b = s; }
        uint old; InterlockedMin(lab0[posOf(a)], b + 1, old);
        if (old == a + 1) return;
        a = old - 1;
    }
    ufCapHit();
}

float3 px(int2 b) { return float3((b.x * 8 + 4) / 1000.0, (b.y * 8 + 4) / 1000.0, 1.0); }
// object-3 (audit 1.3): an affine model is used only when it is finite and within MODEL_MAX flow px at the grid's four corners
// (an almost collinear sample passes inverse3's det test with huge coefficients)
static const float MODEL_MAX = 2048.0;
bool finiteF(float a) { return (asuint(a) & 0x7F800000u) != 0x7F800000u; }
// object-5 (audit B2): the sample positions must spread in both directions (smaller eigenvalue of their covariance above
// minPx^2, x / y in 1000 px), else the affine solve is rank-deficient and the fit falls back to the mean vector (translation)
bool wellSpread(float t[12], float minPx)
{
    const float n = t[5], mx = t[2] / n, my = t[4] / n;
    const float cxx = t[0] / n - mx * mx, cyy = t[3] / n - my * my, cxy = t[1] / n - mx * my;
    const float lmin = 0.5 * (cxx + cyy) - sqrt(0.25 * (cxx - cyy) * (cxx - cyy) + cxy * cxy);
    const float s = minPx / 1000.0; return lmin > s * s;
}
static const float SPREAD_CAM = 24.0, SPREAD_OBJ = 12.0;
bool modelSane(float3 cx, float3 cy)
{
    const int2 c[4] = { int2(0, 0), int2(int(gridW) - 1, 0), int2(0, int(gridH) - 1), int2(int(gridW) - 1, int(gridH) - 1) };
    [unroll] for (int i = 0; i < 4; ++i)
    {
        const float3 x = px(c[i]); const float vx = dot(x, cx), vy = dot(x, cy);
        if (!finiteF(vx) || !finiteF(vy) || abs(vx) > MODEL_MAX || abs(vy) > MODEL_MAX) return false;
    }
    return true;
}
// the camera model's vector at a block (dy, dx), and whether the model is there
bool camAt(int2 q, out float2 v)
{
    const float4 m0 = camModel[uint2(0, 0)], m1 = camModel[uint2(1, 0)]; const float3 x = px(q);
    v = float2(dot(x, m1.xyz), dot(x, m0.xyz));
    return memOn > 0.5 && globalOn > 0.5 && m0.w > 0;
}
// pinned to the screen (the owner's object stays in the frame): its own motion is small next to the camera's at that place
// and agrees with the object model (when there is one)
// the motion test alone: scalar |v| <= pinK |camera|, or (pinProj > 0) the part of v along the camera's motion <= pinProj
// |camera| - the background and parallax move along the camera (projection ~1 and more), a fin that swings across passes
bool pinVec(float2 v, float2 cv)
{
    const float lc = length(cv);
    if (pinProj > 0) return dot(v, cv / max(lc, 1e-4)) <= pinProj * lc;
    return length(v) <= pinK * lc;
}
bool pinnedAt(int2 q, float2 v)
{
    float2 cv;
    if (!camAt(q, cv) || length(cv) < pinMin || !pinVec(v, cv)) return false;
    const float4 m0 = memModel[uint2(0, 0)], m1 = memModel[uint2(1, 0)];
    if (pinAgree > 0 && memDecay > 0 && m0.w > 0 && m1.w <= 3) {   /* object-6 (1.1): not the kept model across a break */ const float3 x = px(q); if (length(v - float2(dot(x, m1.xyz), dot(x, m0.xyz))) > pinAgree) return false; }
    return true;
}

bool inverse3(float3 a, float3 b, float3 c, out float3x3 inv)
{
    const float3 r0 = cross(b, c), r1 = cross(c, a), r2 = cross(a, b);
    const float det = dot(a, r0);
    inv = (float3x3)0;
    if (abs(det) < 1e-12) return false;
    inv = transpose(float3x3(r0, r1, r2)) / det;
    return true;
}

uint pcg(uint v)
{
    const uint s = v * 747796405u + 2891336453u;
    const uint w = ((s >> ((s >> 28u) + 4u)) ^ s) * 277803737u;
    return (w >> 22u) ^ w;
}

// hypothesis g: affine model through 3 random object blocks; false when degenerate
// the object's bounding box (blocks), from misc[4..7]
void objectBox(out int2 lo, out int2 size)
{
    lo = int2(int(gridW) - 1 - int(misc[uint2(4, 0)]), int(gridH) - 1 - int(misc[uint2(5, 0)]));
    size = max(int2(misc[uint2(6, 0)], misc[uint2(7, 0)]) - lo + 1, int2(1, 1));
}

bool isBlob(int2 q) { return (uint(st0[q].x) & 1u) != 0; }

// order-independent: 3 object blocks drawn by rejection sampling in the bounding box
bool hypothesis(uint g, out float3 adx, out float3 ady)
{
    adx = 0; ady = 0;
    int2 lo, size; objectBox(lo, size);
    int2 pts[3] = { int2(0, 0), int2(0, 0), int2(0, 0) }; uint found = 0;
    [loop] for (uint a = 0; a < 96 && found < 3; ++a)
    {
        const uint r = pcg(g * 977u + a * 7919u + 1u);
        const int2 q = lo + int2(int(r % uint(size.x)), int((r >> 16) % uint(size.y)));
        if (!isBlob(q)) continue;
        if (found == 0) pts[0] = q; else if (found == 1) pts[1] = q; else pts[2] = q;
        ++found;
    }
    if (found < 3) return false;
    const int2 p0 = pts[0], p1 = pts[1], p2 = pts[2];
    float3x3 inv;
    if (!inverse3(px(p0), px(p1), px(p2), inv)) return false;
    const float2 v0 = seedAt(p0), v1 = seedAt(p1), v2 = seedAt(p2);
    adx = mul(inv, float3(v0.y, v1.y, v2.y)); ady = mul(inv, float3(v0.x, v1.x, v2.x));
    return true;
}

bool inlier(uint idx, float3 adx, float3 ady)
{
    const int2 p = posOf(idx); const float3 x = px(p); const float2 v = seedAt(p);
    return length(float2(dot(x, ady), dot(x, adx)) - v) < 3.0;
}

groupshared uint gsCount2;
// group median of both components of gsv[0..n) by bisection (12 steps over [lo, hi])
float2 groupMedian(uint tid, uint n, float lo, float hi)
{
    const uint need = (n + 1) / 2;
    float2 l = lo, h = hi;
    [loop] for (int it = 0; it < 12; ++it)
    {
        const float2 mid = 0.5 * (l + h);
        if (tid == 0) { gsCount = 0; gsCount2 = 0; }
        GroupMemoryBarrierWithGroupSync();
        uint c = 0, c2 = 0;
        for (uint k = tid; k < n; k += 64) { c += gsv[k].x <= mid.x ? 1u : 0u; c2 += gsv[k].y <= mid.y ? 1u : 0u; }
        InterlockedAdd(gsCount, c); InterlockedAdd(gsCount2, c2);
        GroupMemoryBarrierWithGroupSync();
        if (gsCount >= need) h.x = mid.x; else l.x = mid.x;
        if (gsCount2 >= need) h.y = mid.y; else l.y = mid.y;
        GroupMemoryBarrierWithGroupSync();
    }
    return h;
}

// k-th smallest (0-based) of v[0..n) component comp
float kth(float2 v[9], uint n, uint comp, uint k)
{
    float r = 0;
    [loop] for (uint i = 0; i < n; ++i)
    {
        const float a = comp ? v[i].y : v[i].x; uint less = 0, le = 0;
        for (uint j = 0; j < n; ++j) { const float b = comp ? v[j].y : v[j].x; less += b < a ? 1u : 0u; le += b <= a ? 1u : 0u; }
        if (less <= k && k < le) r = a;
    }
    return r;
}

float2 median9(float2 v[9], uint n)
{
    float2 m;
    [unroll] for (uint c = 0; c < 2; ++c)
    {
        const float x = (n & 1) ? kth(v, n, c, n / 2) : 0.5 * (kth(v, n, c, n / 2 - 1) + kth(v, n, c, n / 2));
        if (c == 0) m.x = x; else m.y = x;
    }
    return m;
}

// median of the object's vectors within 4 blocks (9x9), by bisection over the texture
bool objectMedian(int2 b, out float2 med)
{
    uint n = 0; float2 lo = 1e9, hi = -1e9;
    [loop] for (int dy = -4; dy <= 4; ++dy)
        [loop] for (int dx = -4; dx <= 4; ++dx)
        {
            const int2 q = b + int2(dx, dy);
            if (!inGrid(q)) continue;
            const float4 o = objF[q];
            if (o.z > 0) { ++n; lo = min(lo, o.xy); hi = max(hi, o.xy); }
        }
    med = 0;
    if (n == 0) return false;
    const uint need = (n + 1) / 2;
    [unroll] for (uint c = 0; c < 2; ++c)
    {
        float l = (c ? lo.y : lo.x) - 0.01, h = c ? hi.y : hi.x;
        [loop] for (int it = 0; it < 14; ++it)
        {
            const float mid = 0.5 * (l + h); uint cnt = 0;
            [loop] for (int dy = -4; dy <= 4; ++dy)
                [loop] for (int dx = -4; dx <= 4; ++dx)
                {
                    const int2 q = b + int2(dx, dy);
                    if (!inGrid(q)) continue;
                    const float4 o = objF[q];
                    if (o.z > 0 && (c ? o.y : o.x) <= mid) ++cnt;
                }
            if (cnt >= need) h = mid; else l = mid;
        }
        if (c == 0) med.x = h; else med.y = h;
    }
    return true;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID, uint3 gid : SV_GroupID, uint tid : SV_GroupIndex)
{
    const int2 b = int2(id.xy);
    if (stage == 0 || stage == 1)
    {
        // 0: background median per CELL x CELL-block cell; 1: median deviation of plane from it
        const int2 cell = int2(gid.xy);
        const int2 c0 = cell * CELL + CELL / 2;
        if (roiM > 0 && memOn > 0.5)   // VEYRA_AMD_THIN_ROI: only cells the ROI's seeds read (uniform per group)
        {
            int2 lo, hi; roiBox(lo, hi);
            const int G = stage == 0 ? 24 : 0;
            if (any(cell * CELL + CELL - 1 < lo - G) || any(cell * CELL > hi + G)) return;
        }
        for (uint k = tid; k < 441; k += 64)
        {
            const int2 q = clamp(c0 + 2 * int2(int(k % 21) - 10, int(k / 21) - 10), int2(0, 0), int2(gridW - 1, gridH - 1));
            const float2 v = planeField[uint2(q)];
            gsv[k] = stage == 0 ? v : float2(length(v - bgRef[q / CELL].xy), 0);
        }
        GroupMemoryBarrierWithGroupSync();
        if (stage == 0)
        {
            const float2 m = groupMedian(tid, 441, -1024, 1024);
            if (tid == 0) bgRef[cell] = float4(m, 0, 0);
        }
        else
        {
            const float m = groupMedian(tid, 441, 0, 1024).x;
            if (tid == 0) bgRef[cell] = float4(bgRef[cell].xy, m, 0);
        }
        return;
    }
    if (stage == 26)
    {
        // camera model (VEYRA_AMD_THIN_GLOBAL_BG): affine fit of the plane field over patterned blocks outside the centre
        // ellipse, every 8th block; least squares, then 5 IRLS passes with Cauchy weights (scale 16 -> 3 px), cut at 4 x scale
        const uint sw = (gridW + 7) / 8, sh = (gridH + 7) / 8, nS = sw * sh;
        // budget 29.11: the first pass lists each thread's samples (k, in its order) in blobList, the later passes go over
        // the list only (a thread with more than 63 scans again); the sums are the same
        float3 adx = 0, ady = 0; float sc = 16; bool okM = false;
        uint nL = 0; const uint L0 = 2 + tid * 63;
        [loop] for (int it = 0; it < 7; ++it)
        {
            float s[12];
            [unroll] for (int i = 0; i < 12; ++i) s[i] = 0;
            const bool scan = it == 0 || nL > 63;
            const uint kEnd = scan ? nS : nL;
            for (uint kk = scan ? tid : 0; kk < kEnd; kk += scan ? 64 : 1)
            {
                const uint k = scan ? kk : blobList[uint2(L0 + kk, 0)];
                const int2 q = int2(int(k % sw) * 8 + 4, int(k / sw) * 8 + 4);
                if (scan)
                {
                    if (!inGrid(q) || costs[q].w < tTex) continue;
                    const float2 e = ((float2(q) + 0.5) / float2(gridW, gridH) - 0.5) / max(float2(ellRx, ellRy), 1e-4);
                    if (ellRx > 0 && dot(e, e) <= 1.0) continue;
                    if (testModel > 2.5 && testModel < 5.5 && k / sw != (testModel > 4.5 ? 0u : sh - 4u)) continue;   // 5: the top sample row   // test 3 / 4: one sample row near the bottom (rank-deficient)
                    if (it == 0) { if (nL < 63) blobList[uint2(L0 + nL, 0)] = k; ++nL; }
                }
                const float2 v = planeField[q]; const float3 x = px(q);
                float w = 1;
                if (it > 0)
                {
                    const float r = length(v - float2(dot(x, ady), dot(x, adx)));
                    w = (okM && r <= 4.0 * sc) ? 1.0 / (1.0 + (r / sc) * (r / sc)) : (okM ? 0.0 : 1.0);
                }
                if (it == 6) { s[0] += w * length(v - float2(dot(x, ady), dot(x, adx))); s[1] += w; continue; }   // residual scale
                s[0] += w * x.x * x.x; s[1] += w * x.x * x.y; s[2] += w * x.x; s[3] += w * x.y * x.y; s[4] += w * x.y; s[5] += w;
                s[6] += w * x.x * v.y; s[7] += w * x.y * v.y; s[8] += w * v.y; s[9] += w * x.x * v.x; s[10] += w * x.y * v.x; s[11] += w * v.x;
            }
            [unroll] for (int j = 0; j < 12; ++j) gsSum[tid][j] = s[j];
            GroupMemoryBarrierWithGroupSync();
            if (tid == 0)
            {
                float t[12];
                [unroll] for (int j = 0; j < 12; ++j) t[j] = 0;
                for (uint r = 0; r < 64; ++r) [unroll] for (int j = 0; j < 12; ++j) t[j] += gsSum[r][j];
                if (it == 6) gsE[6] = t[1] > 0 ? t[0] / t[1] : 1e9;
                else
                {
                    float3x3 inv;
                    // object-6 (audit 1.2): the spread before the solve; a rank-deficient set gets the translation even when inverse3 fails
                    const bool hasN = t[5] >= 20, spread = hasN && (testModel > 3.5 || wellSpread(t, SPREAD_CAM)) && !(testModel > 5.5);   // test 6: as if inverse3 failed
                    const bool invOk = spread && inverse3(float3(t[0], t[1], t[2]), float3(t[1], t[3], t[4]), float3(t[2], t[4], t[5]), inv);
                    const float3 sx = invOk ? mul(inv, float3(t[6], t[7], t[8])) : float3(0, 0, hasN ? t[8] / t[5] : 0);
                    const float3 sy = invOk ? mul(inv, float3(t[9], t[10], t[11])) : float3(0, 0, hasN ? t[11] / t[5] : 0);
                    const bool ok = hasN && modelSane(sx, sy);
                    const float3 mdx = ok ? sx : adx, mdy = ok ? sy : ady;
                    gsE[0] = mdx.x; gsE[1] = mdx.y; gsE[2] = mdx.z; gsE[3] = mdy.x; gsE[4] = mdy.y; gsE[5] = mdy.z; gsE[7] = (ok || okM) ? 1 : 0;
                }
            }
            GroupMemoryBarrierWithGroupSync();
            adx = float3(gsE[0], gsE[1], gsE[2]); ady = float3(gsE[3], gsE[4], gsE[5]); okM = gsE[7] > 0;
            sc = max(sc * 0.6, 3.0);
            GroupMemoryBarrierWithGroupSync();
        }
        if (tid == 0 && gid.x == 0) { camModel[uint2(0, 0)] = float4(adx, okM ? 1 : 0); camModel[uint2(1, 0)] = float4(ady, gsE[6]); }
        return;
    }
    if (stage == 37)
    {
        // VEYRA_AMD_THIN_VECSEL: the object model refitted robustly (least squares, then 4 IRLS passes, Cauchy 8 -> 3 px)
        // over the object blocks with their own vector and a good cost (< tOwn), within the object box + 32 blocks;
        // replaces `model` when it fits
        if (misc[uint2(1, 0)] < 3) return;
        int2 lo, size; objectBox(lo, size);
        const int2 lo0 = lo; lo = max(lo0 - 32, int2(0, 0)); const int2 hi = min(lo0 + size + 32, int2(gridW, gridH)); size = hi - lo;   // object-3: hi from the unclamped lo
        const uint nb = uint(size.x * size.y);
        // budget 29.11: only the box rows that hold an own vector (stage 36); every thread still sums its own k (= tid
        // mod 64) in the same order, the rows left out have none to add (bit-exact)
        const int rMin = int(blobList[uint2(0, 0)]), rMax = int(blobList[uint2(1, 0)]);
        const int r0 = max(rMin - lo.y, 0), r1 = min(rMax - lo.y, size.y - 1);
        const uint kB = (rMin <= rMax && r0 <= r1) ? uint(r0 * size.x) : 0u, kE = (rMin <= rMax && r0 <= r1) ? min(uint((r1 + 1) * size.x), nb) : 0u;
        const uint kS0 = (kB & ~63u) + tid, kS = kS0 < kB ? kS0 + 64 : kS0;
        // budget 29.11: the first pass lists each thread's blocks (k, in its order) in blobList, the IRLS passes go over the
        // list only (a thread with more than 63 scans again); the sums are the same
        float3 adx = 0, ady = 0; float sc = 8; bool okM = false;
        uint nL = 0; const uint L0 = 2 + tid * 63;
        [loop] for (int it = 0; it < 5; ++it)
        {
            float s[12];
            [unroll] for (int i = 0; i < 12; ++i) s[i] = 0;
            const bool scan = it == 0 || nL > 63;
            const uint kEnd = scan ? kE : nL;
            for (uint kk = scan ? kS : 0; kk < kEnd; kk += scan ? 64 : 1)
            {
                const uint k = scan ? kk : blobList[uint2(L0 + kk, 0)];
                const int2 q = lo + int2(int(k % uint(size.x)), int(k / uint(size.x)));
                const float4 o = ownVec[q];
                if (scan)
                {
                    if (o.z < 0.5 || o.w >= tOwn) continue;
                    if (pinOn > 0.5) { float2 cv; if (!camAt(q, cv) || !pinVec(o.xy, cv)) continue; }
                    if (it == 0) { if (nL < 63) blobList[uint2(L0 + nL, 0)] = k; ++nL; }
                }
                const float3 x = px(q); const float2 v = o.xy;
                float w = 1;
                if (it > 0 && okM) { const float r = length(v - float2(dot(x, ady), dot(x, adx))); w = r <= 4.0 * sc ? 1.0 / (1.0 + (r / sc) * (r / sc)) : 0.0; }
                s[0] += w * x.x * x.x; s[1] += w * x.x * x.y; s[2] += w * x.x; s[3] += w * x.y * x.y; s[4] += w * x.y; s[5] += w;
                s[6] += w * x.x * v.y; s[7] += w * x.y * v.y; s[8] += w * v.y; s[9] += w * x.x * v.x; s[10] += w * x.y * v.x; s[11] += w * v.x;
            }
            [unroll] for (int j = 0; j < 12; ++j) gsSum[tid][j] = s[j];
            GroupMemoryBarrierWithGroupSync();
            if (tid == 0)
            {
                float t[12];
                [unroll] for (int j = 0; j < 12; ++j) t[j] = 0;
                for (uint r = 0; r < 64; ++r) [unroll] for (int j = 0; j < 12; ++j) t[j] += gsSum[r][j];
                float3x3 inv;
                const bool hasN = t[5] >= 6, spread = hasN && (testModel > 3.5 || wellSpread(t, SPREAD_OBJ));   // object-6 (1.2)
                const bool invOk = spread && inverse3(float3(t[0], t[1], t[2]), float3(t[1], t[3], t[4]), float3(t[2], t[4], t[5]), inv);
                const float3 sx = invOk ? mul(inv, float3(t[6], t[7], t[8])) : float3(0, 0, hasN ? t[8] / t[5] : 0);
                const float3 sy = invOk ? mul(inv, float3(t[9], t[10], t[11])) : float3(0, 0, hasN ? t[11] / t[5] : 0);
                const bool ok = hasN && modelSane(sx, sy);
                const float3 mdx = ok ? sx : adx, mdy = ok ? sy : ady;
                gsE[0] = mdx.x; gsE[1] = mdx.y; gsE[2] = mdx.z; gsE[3] = mdy.x; gsE[4] = mdy.y; gsE[5] = mdy.z; gsE[7] = (ok || okM) ? 1 : 0;
            }
            GroupMemoryBarrierWithGroupSync();
            adx = float3(gsE[0], gsE[1], gsE[2]); ady = float3(gsE[3], gsE[4], gsE[5]); okM = gsE[7] > 0;
            sc = max(sc * 0.6, 3.0);
            GroupMemoryBarrierWithGroupSync();
        }
        if (tid == 0 && gid.x == 0 && okM) { model[uint2(0, 0)] = float4(adx, 1); model[uint2(1, 0)] = float4(ady, 0); }
        return;
    }
    if (stage == 7)
    {
        // RANSAC: one hypothesis per group; inliers counted over the object's bounding box
        if (misc[uint2(1, 0)] < 3) return;
        float3 adx, ady;
        if (!hypothesis(gid.x, adx, ady)) return;
        int2 lo, size; objectBox(lo, size);
        const uint nb = uint(size.x * size.y);
        if (tid == 0) gsCount = 0;
        GroupMemoryBarrierWithGroupSync();
        uint c = 0;
        for (uint k = tid; k < nb; k += 64)
        {
            const int2 q = lo + int2(int(k % uint(size.x)), int(k / uint(size.x)));
            if (isBlob(q)) c += inlier(uint(q.y) * gridW + uint(q.x), adx, ady) ? 1u : 0u;
        }
        InterlockedAdd(gsCount, c);
        GroupMemoryBarrierWithGroupSync();
        if (tid == 0) InterlockedMax(misc[uint2(2, 0)], (min(gsCount, 8191u) << 9) | gid.x);
        return;
    }
    if (stage == 8)
    {
        // least squares over the best hypothesis' inliers (raster order per thread: deterministic sums)
        float3 adx = 0, ady = 0;
        const bool okH = misc[uint2(1, 0)] >= 3 && misc[uint2(2, 0)] != 0 && hypothesis(misc[uint2(2, 0)] & 511u, adx, ady);
        int2 lo, size; objectBox(lo, size);
        const uint nb = uint(size.x * size.y);
        float s[12];
        [unroll] for (int i = 0; i < 12; ++i) s[i] = 0;
        if (okH)
            for (uint k = tid; k < nb; k += 64)
            {
                const int2 q = lo + int2(int(k % uint(size.x)), int(k / uint(size.x)));
                const uint idx = uint(q.y) * gridW + uint(q.x);
                if (!isBlob(q) || !inlier(idx, adx, ady)) continue;
                const int2 p = posOf(idx); const float3 x = px(p); const float2 v = seedAt(p);
                s[0] += x.x * x.x; s[1] += x.x * x.y; s[2] += x.x; s[3] += x.y * x.y; s[4] += x.y; s[5] += 1;
                s[6] += x.x * v.y; s[7] += x.y * v.y; s[8] += v.y; s[9] += x.x * v.x; s[10] += x.y * v.x; s[11] += v.x;
            }
        [unroll] for (int j = 0; j < 12; ++j) gsSum[tid][j] = s[j];
        GroupMemoryBarrierWithGroupSync();
        if (tid == 0)
        {
            float t[12];
            [unroll] for (int j = 0; j < 12; ++j) t[j] = 0;
            for (uint r = 0; r < 64; ++r) [unroll] for (int j = 0; j < 12; ++j) t[j] += gsSum[r][j];
            float3x3 inv;
            const bool hasN = okH && t[5] >= 3, spread = hasN && (testModel > 3.5 || wellSpread(t, SPREAD_OBJ));   // object-6 (1.2)
            const bool invOk = spread && inverse3(float3(t[0], t[1], t[2]), float3(t[1], t[3], t[4]), float3(t[2], t[4], t[5]), inv);
            float3 sx = invOk ? mul(inv, float3(t[6], t[7], t[8])) : float3(0, 0, hasN ? t[8] / t[5] : 0);
            float3 sy = invOk ? mul(inv, float3(t[9], t[10], t[11])) : float3(0, 0, hasN ? t[11] / t[5] : 0);
            if (testModel > 0.5 && testModel < 2.5) { sx *= 1e7; sy *= 1e7; }   // test: an ill-conditioned solve
            const bool ok = hasN && ((testModel > 1.5 && testModel < 2.5) || modelSane(sx, sy));
            const float3 mdx = ok ? sx : 0, mdy = ok ? sy : 0;
            model[uint2(0, 0)] = float4(mdx, ok ? 1 : 0); model[uint2(1, 0)] = float4(mdy, 0);
        }
        return;
    }
    if (stage == 15)
    {
        // one group per candidate: +-40 px step 4 (quarter luma, 4x4 window by gathers), +-2 px refine
        // (half luma), acceptance: cost < accept x cost(plane) and within agree px of the median of the
        // object's vectors within 4 blocks
        const uint g = gid.y * 128 + gid.x;
        if (g >= min(misc[uint2(3, 0)], CAND_MAX)) return;
        const int2 cb = posOf(candList[uint2(g, 0)]);
        const float2 centre = rnd[cb].yz;
        const int2 c4 = int2(round(centre / 4.0));
        const float2 qs = 1.0 / float2(quarterW, quarterH);
        const int2 w0 = int2(cb.x * 2 - 1, cb.y * 2 - 1);
        float4 cg[4], cw[4];
        [unroll] for (int i = 0; i < 4; ++i) cg[i] = curQuarter.GatherRed(pointClamp, (float2(w0 + int2(i % 2, i / 2) * 2) + 1.0) * qs);
        // VEYRA_AMD_THIN_COLSEARCH: weights 1 on the quarter samples like the block centre (>= 6 of 16, else all)
        {
            const float cc = curQuarter.SampleLevel(linearClamp, (float2(cb * 2) + 1.0) * qs, 0);
            float nw = 0;
            [unroll] for (int i = 0; i < 4; ++i) { cw[i] = colOn > 0.5 ? float4(abs(cg[i] - cc) < tCol) : float4(1, 1, 1, 1); nw += dot(cw[i], 1); }
            if (nw < 6) [unroll] for (int i = 0; i < 4; ++i) cw[i] = float4(1, 1, 1, 1);
        }
        float eBest = 1e9; uint kBest = 0;
        for (uint k = tid; k < 441; k += 64)
        {
            const int2 vq = c4 + int2(int(k / 21) - 10, int(k % 21) - 10); float4 e4 = 0;
            [unroll] for (int i = 0; i < 4; ++i)
                e4 += cw[i] * abs(cg[i] - prevQuarter.GatherRed(pointClamp, (float2(w0 + int2(i % 2, i / 2) * 2 + int2(vq.y, vq.x)) + 1.0) * qs));
            const float e = e4.x + e4.y + e4.z + e4.w;
            if (e < eBest) { eBest = e; kBest = k; }
        }
        gsE[tid] = eBest; gsK[tid] = kBest;
        GroupMemoryBarrierWithGroupSync();
        if (tid == 0)
        {
            float be = gsE[0]; uint bk = gsK[0];
            for (uint r = 1; r < 64; ++r) if (gsE[r] < be || (gsE[r] == be && gsK[r] < bk)) { be = gsE[r]; bk = gsK[r]; }
            gsK[0] = bk;
        }
        GroupMemoryBarrierWithGroupSync();
        const uint kb = gsK[0];
        const float2 v0 = float2(c4 + int2(int(kb / 21) - 10, int(kb % 21) - 10)) * 4.0;
        GroupMemoryBarrierWithGroupSync();
        gsE[tid] = tid < 25 ? (colOn > 0.5 ? costHalfCol(cb, v0 + float2(int(tid / 5) - 2, int(tid % 5) - 2)) : costHalf(cb, v0 + float2(int(tid / 5) - 2, int(tid % 5) - 2))) : 1e9;
        GroupMemoryBarrierWithGroupSync();
        if (tid == 0)
        {
            float be = gsE[0]; uint bk = 0;
            for (uint r = 1; r < 25; ++r) if (gsE[r] < be) { be = gsE[r]; bk = r; }
            gsK[1] = bk; gsE[0] = be;
        }
        GroupMemoryBarrierWithGroupSync();
        const float2 vb = v0 + float2(int(gsK[1] / 5) - 2, int(gsK[1] % 5) - 2);
        const float eb = gsE[0];
        const float cRef = colOn > 0.5 ? costHalfCol(cb, planeField[cb]) : costs[cb].y;   // the plane's cost, same measure
        bool ok = eb < accept * cRef;
        if (ok)
        {
            // median of object vectors in the 9x9 window: entries tid and tid + 64
            float2 a[2]; bool has[2];
            [unroll] for (int j = 0; j < 2; ++j)
            {
                const uint e = tid + 64 * j; const int2 q = cb + int2(int(e % 9) - 4, int(e / 9) - 4);
                has[j] = e < 81 && inGrid(q); float4 o = 0;
                if (has[j]) o = objF[q];
                has[j] = has[j] && o.z > 0; a[j] = o.xy;
            }
            GroupMemoryBarrierWithGroupSync();
            if (tid == 0) gsCount = 0;
            GroupMemoryBarrierWithGroupSync();
            InterlockedAdd(gsCount, (has[0] ? 1u : 0u) + (has[1] ? 1u : 0u));
            GroupMemoryBarrierWithGroupSync();
            const uint n = gsCount;
            float2 pred = centre;
            if (n > 0)
            {
                const uint need = (n + 1) / 2;
                float2 l = -1024, h = 1024;
                [loop] for (int it = 0; it < 20; ++it)
                {
                    const float2 mid = 0.5 * (l + h);
                    GroupMemoryBarrierWithGroupSync();
                    if (tid == 0) { gsCount = 0; gsCount2 = 0; }
                    GroupMemoryBarrierWithGroupSync();
                    uint c = 0, c2 = 0;
                    [unroll] for (int j = 0; j < 2; ++j) if (has[j]) { c += a[j].x <= mid.x ? 1u : 0u; c2 += a[j].y <= mid.y ? 1u : 0u; }
                    InterlockedAdd(gsCount, c); InterlockedAdd(gsCount2, c2);
                    GroupMemoryBarrierWithGroupSync();
                    if (gsCount >= need) h.x = mid.x; else l.x = mid.x;
                    if (gsCount2 >= need) h.y = mid.y; else l.y = mid.y;
                }
                pred = h;
            }
            // a thin part moving its own way (a fin when the tail yaws): its own clearly good match, pinned, is enough
            ok = length(vb - pred) <= agree;
            if (!ok && bypassOn > 0 && memOn > 0.5 && pinOn > 0.5 && eb < bypassOn * cRef && pinnedAt(cb, vb))
            {
                float2 cv; ok = bypassCam < 0.5 || (camAt(cb, cv) && eb < 0.5 * costHalf(cb, cv));
            }
        }
        if (tid == 0) rnd[cb] = float4(ok ? 3 : 1, vb, 0);
        return;
    }
    if (stage == 16 || stage == 17)
    {
        // 16: object tiles (TILE x TILE blocks) -> jfa0; 17: jump flood on the tile grid, arg = step | source << 8
        const int2 tq = b;
        if (tq.x >= int(tilesW()) || tq.y >= int(tilesH())) return;
        const uint tIdx = uint(tq.y) * tilesW() + uint(tq.x);
        if (stage == 16)
        {
            bool any = false;
            [loop] for (int i = 0; i < TILE * TILE && !any; ++i)
            {
                const int2 q = tq * TILE + int2(i % TILE, i / TILE);
                any = inGrid(q) && objF[q].z > 0;
            }
            jfa0[tq] = any ? tIdx + 1 : 0;
            return;
        }
        const int step = int(arg & 255u); const uint src = arg >> 8;
        uint best = jfaAt(src, tq); float bd = 1e9;
        if (best) { const float2 d = float2(int2((best - 1) % tilesW(), (best - 1) / tilesW()) - tq); bd = dot(d, d); }
        [unroll] for (int dy = -1; dy <= 1; ++dy)
            [unroll] for (int dx = -1; dx <= 1; ++dx)
            {
                const int2 q = tq + int2(dx, dy) * step;
                if ((dx == 0 && dy == 0) || q.x < 0 || q.y < 0 || q.x >= int(tilesW()) || q.y >= int(tilesH())) continue;
                const uint sd = jfaAt(src, q);
                if (!sd) continue;
                const float2 d = float2(int2((sd - 1) % tilesW(), (sd - 1) / tilesW()) - tq); const float dd = dot(d, d);
                if (dd < bd) { bd = dd; best = sd; }
            }
        if (src) jfa0[tq] = best; else jfa1[tq] = best;
        return;
    }
    if (!inGrid(b)) return;
    const uint idx = uint(b.y) * gridW + uint(b.x);
    if (stage == 25)
    {
        // with memory: the pattern of the camera model's sample blocks (every 8th block; the seed computes its own)
        const int2 q = b * 8 + 4;
        if (inGrid(q)) costs[q] = float4(0, 0, 0, texHalf(q));
        return;
    }
    if (stage == 2)
    {
        // seed
        const float2 pyr = pyrAt(b), plane = planeField[b];
        // the background a block would have: gc moving with the camera model (spread = its residual scale), gl the 41x41
        // median; VEYRA_AMD_THIN_SEED_BG: 0 gl, 1 gc (the median is not computed then), 2 either differs, 3 gc while the
        // model's residual < resT, else gl
        const bool memCam = memOn > 0.5 && globalOn > 0.5;
        const float4 m0c = camModel[uint2(0, 0)], m1c = camModel[uint2(1, 0)];
        const bool camValid = memCam && m0c.w > 0;
        float4 gc = float4(0, 0, 0, 0);
        if (camValid) { const float3 x = px(b); gc = float4(dot(x, m1c.xyz), dot(x, m0c.xyz), m1c.w, 0); }
        uint sm = memCam ? uint(seedBg + 0.5) : 0u;
        if (sm == 3u) sm = (camValid && m1c.w < resT) ? 1u : 0u;
        const float4 gl = (sm != 1u && inRoi(b)) ? bgRef[b / CELL] : float4(0, 0, 0, 0);
        const bool noBg = (sm == 1u && !camValid) || !inRoi(b);   // no camera model this frame (or outside the ROI): no seed
        const float4 g = sm == 1u ? gc : gl;
        const bool camBg = camValid;
        float tex = 0;   // the block's pattern, computed only where a seed test needs it
        const float cPlane = costHalf(b, plane);
        if (memOn > 0.5 && detector > 1.5)
        {
            // VEYRA_AMD_THIN_DETECTOR=2: E_bg = the block's error moved with the camera model, E_stay = the least error
            // within +-16 px of no motion (step 8); an object block stays on screen: E_stay clearly below E_bg
            float eStay = 1e9; float2 vStay = 0;
            const bool test = !noBg && length(g.xy) > 16.0 && (tex = texHalf(b)) >= tTex;
            if (test)
            [loop] for (int sy = -2; sy <= 2; ++sy)
                [loop] for (int sx = -2; sx <= 2; ++sx)
                {
                    const float2 v = float2(sy, sx) * 8.0; const float e = costHalf(b, v);
                    if (e < eStay) { eStay = e; vStay = v; }
                }
            const float eBg = test ? costHalf(b, g.xy) : 0.0;
            const bool o2 = test && eStay < tOwn && eBg >= 2.0 * eStay + tGap && !(tVeto > 0 && eBg < tVeto);
            costs[b] = float4(vStay.x, cPlane, vStay.y, tex);   // the stay vector (dy, dx) for seedAt
            lab0[b] = o2 ? idx + 1 : 0;
            counts[b] = 0;
            if (idx < 8) misc[uint2(idx, 0)] = 0;
            if (memOn > 0.5) [unroll] for (uint k = 0; k < 4; ++k) compSums[uint2(b.x * 4 + k, b.y)] = 0;
            return;
        }
        const bool dCam = camValid && length(pyr - gc.xy) > max(max(16.0, 0.4 * length(gc.xy)), 3.0 * gc.z);
        const bool dLoc = sm != 1u && !noBg && length(pyr - gl.xy) > max(max(16.0, 0.4 * length(gl.xy)), 3.0 * gl.z);
        bool obj = !noBg && (sm == 1u ? dCam : sm == 2u ? (dCam || dLoc) : dLoc);
        float cPyr = 0, cBg = 0;
        if (obj)
        {
            cPyr = costHalf(b, pyr);
            cBg = sm == 1u ? costHalf(b, gc.xy) : sm == 2u ? min(dCam ? costHalf(b, gc.xy) : 1e9, dLoc ? costHalf(b, gl.xy) : 1e9) : costHalf(b, gl.xy);   // union: the background(s) it differs from
            obj = cPyr < tOwn && cPyr < 0.5 * cBg && (length(pyr - plane) <= 8.0 || cPyr < 0.5 * cPlane);
            // with memory: no seed without a pattern (sky, cloud, haze: any vector fits there) and the own vector must
            // explain the block clearly better than the background, not only by a ratio of two near-zero costs
            // the pattern floor only for a seed found through the camera model alone (sky); the gap always
            if (obj && memOn > 0.5) obj = (!(dCam && !dLoc) || (tex = texHalf(b)) >= tTex) && cBg >= 2.0 * cPyr + tGap;
            if (obj && memOn > 0.5 && pinOn > 0.5) { float2 cv; obj = camAt(b, cv) && length(cv) >= pinMin && pinVec(pyr, cv); }
            if (obj && camBg && tVeto > 0 && (sm == 1u ? cBg : costHalf(b, gc.xy)) < tVeto) obj = false;   // the camera explains it well
        }
        costs[b] = float4(cPyr, cPlane, cBg, tex);
        lab0[b] = obj ? idx + 1 : 0;
        counts[b] = 0;
        if (memOn > 0.5) [unroll] for (uint k = 0; k < 4; ++k) compSums[uint2(b.x * 4 + k, b.y)] = 0;
        if (idx < 8) misc[uint2(idx, 0)] = 0;
        return;
    }
    if (stage == 3)
    {
        // connected parts, union-find: link to the left / upper neighbours (larger root -> smaller root)
        if (!lab0[b]) return;
        const int2 nbs[4] = { int2(-1, 0), int2(-1, -1), int2(0, -1), int2(1, -1) };
        [unroll] for (int i = 0; i < 4; ++i)
        {
            const int2 q = b + nbs[i];
            if (inGrid(q) && lab0[q]) unite(idx, uint(q.y) * gridW + uint(q.x));
        }
        return;
    }
    if (stage == 18)
    {
        // labels = roots (block index + 1) into lab1
        lab1[b] = lab0[b] ? findRoot(idx) + 1 : 0;
        return;
    }
    if (stage == 4)
    {
        const uint l = labAt(arg, b);
        if (l) InterlockedAdd(counts[posOf(l - 1)], 1u);
        if (l && memOn > 0.5)
        {
            const int2 r = posOf(l - 1);
            InterlockedAdd(compSums[uint2(r.x * 4, r.y)], uint(b.x)); InterlockedAdd(compSums[uint2(r.x * 4 + 1, r.y)], uint(b.y));
            const float2 e = ((float2(b) + 0.5) / float2(gridW, gridH) - 0.5) / max(float2(ellRx, ellRy), 1e-4);
            if (ellRx > 0 && dot(e, e) <= 1.0) InterlockedAdd(compSums[uint2(r.x * 4 + 3, r.y)], 1u);
            float near = 0;
            if (memDecay > 0)   // object-6 (audit 1.1): no previous memory across a history break (stage 23 clears it later)
                [unroll] for (int dy = -1; dy <= 1; ++dy)
                    [unroll] for (int dx = -1; dx <= 1; ++dx)
                        if (inGrid(b + int2(dx, dy))) near = max(near, memPrev(b + int2(dx, dy)));
            if (near > 0.5) InterlockedAdd(compSums[uint2(r.x * 4 + 2, r.y)], 1u);
        }
        return;
    }
    if (stage == 5)
    {
        if (labAt(arg, b) != idx + 1) return;
        uint key = min(counts[b], 32767u);
        if (memOn > 0.5)
        {
            // score = size x centre weight (1 at the centre, centreEdge at the frame edge) x (1 + 2 x share next to the remembered object)
            // hard centre: only a part reaching into the centre ellipse can be the object
            if (ellRx > 0 && compSums[uint2(b.x * 4 + 3, b.y)] == 0) return;
            const float n = max(float(counts[b]), 1.0);
            const float2 c = float2(compSums[uint2(b.x * 4, b.y)], compSums[uint2(b.x * 4 + 1, b.y)]) / n;
            const float d = saturate(length((c + 0.5) / float2(gridW, gridH) * 2.0 - 1.0));
            const float score = n * lerp(1.0, centreEdge, d) * (1.0 + 2.0 * float(compSums[uint2(b.x * 4 + 2, b.y)]) / n);
            key = min(uint(score + 0.5), 32767u);
        }
        InterlockedMax(misc[uint2(0, 0)], (key << 17) | idx);
        return;
    }
    if (stage == 6)
    {
        // the object = the largest part if >= nBlob blocks; base field; its size and bounding box for the model
        const uint best = misc[uint2(0, 0)];
        const uint bestSize = memOn > 0.5 ? counts[posOf(best & 0x1FFFFu)] : (best >> 17);   // with memory the key is a score
        const bool blob = best != 0 && bestSize >= nBlob && labAt(arg, b) == (best & 0x1FFFFu) + 1;
        const float2 pyr = seedAt(b), plane = planeField[b];
        baseField[b] = blob && length(plane - pyr) > 8.0 ? pyr : plane;
        st0[b] = float4(blob ? 1 : 0, 0, 0, 0);
        if (blob)
        {
            InterlockedAdd(misc[uint2(1, 0)], 1u);
            InterlockedMax(misc[uint2(4, 0)], gridW - 1 - uint(b.x)); InterlockedMax(misc[uint2(5, 0)], gridH - 1 - uint(b.y));
            InterlockedMax(misc[uint2(6, 0)], uint(b.x)); InterlockedMax(misc[uint2(7, 0)], uint(b.y));
        }
        return;
    }
    if (stage == 9)
    {
        // round start: object vectors
        const float4 s = stAt(arg, b); const uint f = uint(s.x);
        const bool isObj = (f & 3u) != 0;
        objF[b] = float4((f & 2u) ? s.yz : baseField[b], isObj ? 1 : 0, 0);
        if (idx == 0) misc[uint2(3, 0)] = 0;
        return;
    }
    if (stage == 10)
    {
        // jump flood: arg = step | source << 8
        const int step = int(arg & 255u); const uint src = arg >> 8;
        uint best = jfaAt(src, b); float bd = 1e9;
        if (best) { const float2 d = float2(posOf(best - 1) - b); bd = dot(d, d); }
        [unroll] for (int dy = -1; dy <= 1; ++dy)
            [unroll] for (int dx = -1; dx <= 1; ++dx)
            {
                const int2 q = b + int2(dx, dy) * step;
                if ((dx == 0 && dy == 0) || !inGrid(q)) continue;
                const uint sd = jfaAt(src, q);
                if (!sd) continue;
                const float2 d = float2(posOf(sd - 1) - b); const float dd = dot(d, d);
                if (dd < bd) { bd = dd; best = sd; }
            }
        if (src) jfa0[b] = best; else jfa1[b] = best;
        return;
    }
    if (stage == 11)
    {
        // candidates: distance to the object (exact within the nearest object tile and the 9x9
        // window), centre of the search, appended to the list; arg = state parity | tile parity << 1
        const float4 s = stAt(arg & 1u, b); const uint f = uint(s.x);
        const float cPlane = costs[b].y;
        rnd[b] = 0;
        if (objF[b].z > 0 || (f & 4u) || !(cPlane > tRef)) return;
        const uint seedTile = jfaAt(arg >> 1, b / TILE);
        if (!seedTile) return;
        float2 cv;
        if (tVeto > 0 && camAt(b, cv) && costHalf(b, cv) < tVeto) return;   // background veto: no growth onto it
        float dist = 1e9; int2 nb = b;
        [loop] for (int dy = -4; dy <= 4; ++dy)
            [loop] for (int dx = -4; dx <= 4; ++dx)
            {
                const int2 q = b + int2(dx, dy);
                if (!inGrid(q) || objF[q].z <= 0) continue;
                const float d = length(float2(dx, dy));
                if (d < dist) { dist = d; nb = q; }
            }
        if (dist > 4.0)
        {
            const int2 t0 = int2((seedTile - 1) % tilesW(), (seedTile - 1) / tilesW()) * TILE;
            [loop] for (int i = 0; i < TILE * TILE; ++i)
            {
                const int2 q = t0 + int2(i % TILE, i / TILE);
                if (!inGrid(q) || objF[q].z <= 0) continue;
                dist = min(dist, length(float2(q - b)));
            }
        }
        if (dist > reach) return;
        float2 centre;
        if (dist <= 4.0) centre = objF[nb].xy;
        else { const float3 x = px(b); centre = float2(dot(x, model[uint2(1, 0)].xyz), dot(x, model[uint2(0, 0)].xyz)); }
        uint k; InterlockedAdd(misc[uint2(3, 0)], 1u, k);
        if (k < CAND_MAX) { candList[uint2(k, 0)] = idx; rnd[b] = float4(1, centre, 0); }
        else InterlockedAdd(blobList[uint2(4089, 0)], 1u);   // object-5 (B6): candidates dropped (diagnostic, read back by the host)
        return;
    }
    if (stage == 12)
    {
        // smoothing; arg = source state parity
        const float4 s = stAt(arg, b); uint f = uint(s.x); const float4 r = rnd[b]; const uint rf = uint(r.x);
        float2 F = s.yz;
        if (rf & 1u) f |= 4u;
        if (rf & 2u)
        {
            float2 v[9]; uint n = 0;
            [unroll] for (int dy = -1; dy <= 1; ++dy)
                [unroll] for (int dx = -1; dx <= 1; ++dx)
                {
                    const int2 q = b + int2(dx, dy);
                    if ((dx == 0 && dy == 0) || !inGrid(q)) continue;
                    const float4 sq = stAt(arg, q), rq = rnd[q];
                    const bool rAcc = (uint(rq.x) & 2u) != 0;
                    if (!rAcc && !(uint(sq.x) & 2u)) continue;
                    const float2 fq = rAcc ? rq.yz : sq.yz;
                    if (length(fq - r.yz) <= 6.0) v[n++] = fq;
                }
            if (n >= 2) { v[n++] = r.yz; F = median9(v, n); } else F = r.yz;
            f |= 2u;
        }
        stPut(arg ^ 1u, b, float4(f, F, 0));
        return;
    }
    if (stage == 13)
    {
        // ring: undecided candidates next to accepted blocks try the neighbours' median
        const float4 s = stAt(arg, b); uint f = uint(s.x); float2 F = s.yz;
        if ((uint(rnd[b].x) & 1u) && !(f & 2u) && !(f & 8u))
        {
            float2 v[9]; uint n = 0;
            [unroll] for (int dy = -1; dy <= 1; ++dy)
                [unroll] for (int dx = -1; dx <= 1; ++dx)
                {
                    const int2 q = b + int2(dx, dy);
                    if ((dx == 0 && dy == 0) || !inGrid(q)) continue;
                    const float4 sq = stAt(arg, q);
                    if (uint(sq.x) & 2u) v[n++] = sq.yz;
                }
            if (n)
            {
                f |= 8u;
                const float2 mv = median9(v, n);
                if (costHalf(b, mv) < accept * costs[b].y) { f |= 2u; F = mv; }
            }
        }
        stPut(arg ^ 1u, b, float4(f, F, 0));
        return;
    }
    if (stage == 20)
    {
        // UI block mask: 1 on the object's own blocks, 0.75 on the blocks next to them (both > 0.5 for the local
        // protection; > 0.9 = the exact object for the XeSS depth experiment); arg = state parity
        float m = 0;
        [unroll] for (int dy = -1; dy <= 1; ++dy)
            [unroll] for (int dx = -1; dx <= 1; ++dx)
            {
                const int2 r = b + int2(dx, dy);
                if (inGrid(r) && objOut(arg, r)) m = max(m, (dx == 0 && dy == 0) ? 1.0 : 0.75);
            }
        uiMaskOut[b] = m;
        return;
    }
    if (stage == 22)
    {
        // zone weight for the debug tint: object 1, margin 1, the 2-block blend 2/3 and 1/3; arg = state parity
        // with memory: faint while the depth is off (C < 0.45), full once it is fully on (C >= 0.75)
        if (objOut(arg, b)) { zoneOut[b] = memOn > 0.5 ? 0.3 + 0.7 * smoothstep(0.45, 0.75, confState[uint2(0, 0)].x) : 1; return; }
        const int R = int(min(margin, 30.0)) + 2;
        float best = 1e9;
        [loop] for (int dy = -R; dy <= R; ++dy)
            [loop] for (int dx = -R; dx <= R; ++dx)
            {
                const int2 q = b + int2(dx, dy);
                if (inGrid(q) && objOut(arg, q)) best = min(best, length(float2(dx, dy)));
            }
        zoneOut[b] = margin >= 999.0 ? 1.0 : margin <= 0 ? 0.0 : best <= margin ? 1.0 : best <= margin + 2.0 ? 1.0 - (best - margin) / 3.0 : 0.0;
        return;
    }
    if (stage == 21)
    {
        // margin: blocks within `margin` blocks of the object take the nearest object block's vector,
        // the next 2 blocks blend to the plane field; arg = state parity
        const float2 own = outField[b];
        if (uint(stAt(arg, b).x) & 3u) { marginOut[b] = marginZero > 0 ? float2(0, 0) : own; return; }
        if (margin >= 999.0)
        {
            const float4 m0 = model[uint2(0, 0)], m1 = model[uint2(1, 0)];
            const float3 x = px(b);
            marginOut[b] = m0.w > 0 ? float2(dot(x, m1.xyz), dot(x, m0.xyz)) : own;
            return;
        }
        const int R = int(margin) + 2;
        float best = 1e9; int2 nb = b;
        [loop] for (int dy = -R; dy <= R; ++dy)
            [loop] for (int dx = -R; dx <= R; ++dx)
            {
                const int2 q = b + int2(dx, dy);
                if (!inGrid(q) || !(uint(stAt(arg, q).x) & 3u)) continue;
                const float d = length(float2(dx, dy));
                if (d < best) { best = d; nb = q; }
            }
        if (best > margin + 2.0) { marginOut[b] = own; return; }
        const float w = best <= margin ? 1.0 : 1.0 - (best - margin) / 3.0;   // margin+1: 2/3, margin+2: 1/3
        marginOut[b] = lerp(own, marginZero > 0 ? float2(0, 0) : outField[nb], w);   // VEYRA_AMD_THIN_MARGIN_ZERO: a flat zero zone
        return;
    }
    if (stage == 34)
    {
        // coarse grid (4x4 blocks, max): 1 where the closed object is; empty cells on the frame edge start as reached (2)
        const uint cw = (gridW + 3) / 4, ch = (gridH + 3) / 4;
        if (id.x >= cw || id.y >= ch) return;
        float v = 0;
        [unroll] for (int y = 0; y < 4; ++y)
            [unroll] for (int x = 0; x < 4; ++x)
            {
                const int2 q = int2(id.xy) * 4 + int2(x, y);
                if (inGrid(q) && fill1[q] > 0.5) v = 1;
            }
        if (v < 0.5 && (id.x == 0 || id.y == 0 || id.x == cw - 1 || id.y == ch - 1)) v = 2;
        coarse[id.xy] = v;
        return;
    }
    if (stage == 35)
    {
        // reached-from-the-edge sweeps, one thread per row (arg 0 right, 1 left) or column (2 down, 3 up)
        const uint cw = (gridW + 3) / 4, ch = (gridH + 3) / 4;
        if (id.y != 0) return;
        const uint ln = id.x;
        const bool rows = arg < 2;
        if (ln >= (rows ? ch : cw)) return;
        const uint n = rows ? cw : ch;
        float prev = 2;
        [loop] for (uint i = 0; i < n; ++i)
        {
            const uint k = (arg & 1u) ? n - 1 - i : i;
            const uint2 q = rows ? uint2(k, ln) : uint2(ln, k);
            float v = coarse[q];
            if (v < 0.5 && prev > 1.5) { v = 2; coarse[q] = 2; }
            prev = v;
        }
        return;
    }
    if (stage == 28 || stage == 29)
    {
        // VEYRA_AMD_THIN_FILL closing of this frame's object (state flags 1 | 2): 28 dilate by fillR blocks into fill0,
        // 29 erode into fill1; arg = state parity
        const int R = int(fillR);
        float v = stage == 28 ? 0.0 : 1.0;
        [loop] for (int dy = -R; dy <= R; ++dy)
            [loop] for (int dx = -R; dx <= R; ++dx)
            {
                if (dx * dx + dy * dy > R * R) continue;
                const int2 q = b + int2(dx, dy);
                if (stage == 28) { if (inGrid(q) && (memFirst() ? memCur(q) > 0.5 : (uint(stAt(arg, q).x) & 3u) != 0) && (pinOn < 0.5 || pinMap[q] > 0.75)) v = 1.0; }
                else if (!inGrid(q) || fill0[q] < 0.5) v = 0.0;
            }
        if (stage == 28) fill0[b] = v; else fill1[b] = v;
        return;
    }
    if (stage == 30)
    {
        // filled object: the closed mask, or a coarse cell the frame edge cannot reach (a hole inside the object, any
        // size; a bay open to the edge stays background); then labels for the parts, counters cleared; arg unused
        bool on = fill1[b] > 0.5;
        if (!on && fillEnclose())
        {
            const int D = int(fillD); uint sides = 0;
            const int2 dirs[4] = { int2(1, 0), int2(-1, 0), int2(0, 1), int2(0, -1) };
            [loop] for (int k = 0; k < 4; ++k)
            {
                [loop] for (int i = 1; i <= D; ++i)
                {
                    const int2 q = b + dirs[k] * i;
                    if (!inGrid(q)) break;
                    if (fill1[q] > 0.5) { sides |= 1u << k; break; }
                }
                if (!(sides & (1u << k))) break;   // budget 29.11: one open side is enough (the same result)
            }
            on = sides == 15u;
        }
        else if (!on) on = coarse[b / 4] < 0.5;
        fill0[b] = on ? 1.0 : 0.0;
        lab0[b] = on ? idx + 1 : 0;
        counts[b] = 0; compSums[uint2(b.x * 4, b.y)] = 0;
        if (idx == 0) misc[uint2(3, 0)] = 0;
        return;
    }
    if (stage == 31)
    {
        // part sizes and their blocks of this frame's chosen seed part (state flag 1); arg = state parity
        const uint l = lab1[b];
        if (!l) return;
        const int2 r = posOf(l - 1);
        InterlockedAdd(counts[r], 1u);
        const bool core = memFirst() ? ((uint(stAt(arg, b).x) & 3u) != 0 || memCur(b) > 0.5) : fillCur > 0.5 ? (uint(stAt(arg, b).x) & 3u) != 0 : (uint(stAt(arg, b).x) & 1u) != 0;
        if (core) InterlockedAdd(compSums[uint2(r.x * 4, r.y)], 1u);   // mode 1: this frame's or remembered object; mode 2: the seed part
        return;
    }
    if (stage == 32)
    {
        // the part with the most object blocks (ties: the larger part); key in misc[3]
        if (lab1[b] != idx + 1) return;
        const uint core = min(compSums[uint2(b.x * 4, b.y)], 32767u);
        if (core > 0) InterlockedMax(misc[uint2(3, 0)], (core << 17) | idx);
        return;
    }
    if (stage == 33)
    {
        // keep only that part: filled blocks take the object model's vector; dropped blocks (islands, also remembered or
        // grown ones) go back to the base field; arg = state parity
        const uint best = misc[uint2(3, 0)];
        const bool keep = best != 0 && lab1[b] == (best & 0x1FFFFu) + 1;
        fillOut[b] = keep ? 1.0 : 0.0;
        const bool cur = (uint(stAt(arg, b).x) & 3u) != 0;
        const float4 m0 = memModel[uint2(0, 0)], m1 = memModel[uint2(1, 0)];
        const bool valid = m0.w > 0 && m1.w <= 3;
        if (keep && !cur && valid) { const float3 x = px(b); outField[b] = float2(dot(x, m1.xyz), dot(x, m0.xyz)); }
        else if (!keep && (cur || (memFirst() && memCur(b) > 0.5))) outField[b] = baseField[b];
        return;
    }
    if (stage == 27)
    {
        // the object confidence C for the soft fallback to the plain blur (VEYRA_AMD_THIN_CONF): the chosen part's size
        // (>= nBlob, rising to 4 nBlob, falling above a quarter of the frame) x the stability of its box centre
        // (shift 8 -> 30 blocks from the previous frame), smoothed over time (up 0.5, down 0.35 per frame)
        if (idx != 0) return;
        const float4 p = memDecay > 0 ? confState[uint2(0, 0)] : 0;
        const uint n = misc[uint2(1, 0)];
        float raw = 0, cx = p.y, cy = p.z; bool have = false;
        float2 cvC; const bool camStill = pinOn > 0.5 && (!camAt(int2(gridW / 2, gridH / 2), cvC) || length(cvC) < pinMin);
        if (n >= nBlob && !camStill)
        {
            const float x0 = float(gridW - 1 - misc[uint2(4, 0)]), y0 = float(gridH - 1 - misc[uint2(5, 0)]);
            cx = 0.5 * (x0 + float(misc[uint2(6, 0)])); cy = 0.5 * (y0 + float(misc[uint2(7, 0)])); have = true;
            if (roiM > 0)
            {
                blobList[uint2(ROI_AT, 0)] = uint(x0); blobList[uint2(ROI_AT + 1, 0)] = uint(y0);
                blobList[uint2(ROI_AT + 2, 0)] = misc[uint2(6, 0)]; blobList[uint2(ROI_AT + 3, 0)] = misc[uint2(7, 0)]; blobList[uint2(ROI_AT + 4, 0)] = 1u;
            }
            const float total = float(gridW * gridH);
            const float a = smoothstep(float(nBlob), 4.0 * float(nBlob), float(n)) * (1.0 - smoothstep(0.25 * total, 0.5 * total, float(n)));
            const float d = (memDecay > 0 && p.w > 0) ? length(float2(cx - p.y, cy - p.z)) : 0.0;   // object-3: no previous centre after a break
            raw = a * (1.0 - smoothstep(8.0, 30.0, d));
        }
        float C = 1.0;
        if (confOn > 0.5) C = memDecay > 0 ? lerp(p.x, raw, raw > p.x ? 0.5 : 0.35) : raw;
        if (confForce >= 0) C = confForce;
        confState[uint2(0, 0)] = float4(saturate(C), cx, cy, have ? 1 : 0);
        return;
    }
    if (stage == 36)
    {
        // VEYRA_AMD_THIN_VECSEL: each object block's own vector (grown: its search; seed part: the base field = the pyramid
        // where it differs from plane) and its cost; arg = state parity
        const float4 s = stAt(arg, b); const uint f = uint(s.x);
        if (!(f & 3u)) { ownVec[b] = float4(0, 0, 0, 1e9); return; }
        InterlockedMin(blobList[uint2(0, 0)], uint(b.y)); InterlockedMax(blobList[uint2(1, 0)], uint(b.y));
        const float2 v = (f & 2u) ? s.yz : baseField[b];
        ownVec[b] = float4(v, (f & 2u) ? 1 : 2, costHalf(b, v));   // z: 1 found by the growth search, 2 the seed's base field
        return;
    }
    if (stage == 42)
    {
        // after the pinned cut: labels of the final mask for one more part choice; counters cleared
        const bool on = objOut(arg, b);
        lab0[b] = on ? idx + 1 : 0;
        counts[b] = 0; compSums[uint2(b.x * 4, b.y)] = 0;
        if (idx == 0) misc[uint2(3, 0)] = 0;
        return;
    }
    if (stage == 43)
    {
        // keep the part with the most pinned blocks (the misc[3] key from stage 32); the rest leaves the mask
        if (!objOut(arg, b)) return;
        const uint best = misc[uint2(3, 0)];
        if (best != 0 && lab1[b] == (best & 0x1FFFFu) + 1) return;
        if (fillEnclose()) fillOut[b] = 0;
        if (memP) mem1[b] = 0; else mem0[b] = 0;
        outField[b] = baseField[b];
        return;
    }
    if (stage == 44)
    {
        // part sizes in pinned blocks (after the cut)
        const uint l = lab1[b];
        if (!l) return;
        const int2 r = posOf(l - 1);
        InterlockedAdd(counts[r], 1u);
        if (pinMap[b] > 0.75) InterlockedAdd(compSums[uint2(r.x * 4, r.y)], 1u);
        return;
    }
    if (stage == 49)
    {
        // VEYRA_AMD_THIN_RECHECK: a block of the final mask that is not this frame's object (remembered or filled) and has
        // a pattern is matched with its chosen (object) vector and with the camera's; if the camera explains it better it
        // is background (a facade next to the fin): out of the mask, the base field back, forgotten. Smooth blocks stay.
        if (!objOut(arg, b) || (uint(stAt(arg, b).x) & 3u)) return;
        if (texHalf(b) < tTex) return;
        float2 cv;
        if (!camAt(b, cv)) return;
        if (costHalf(b, cv) >= recheck * costHalf(b, outField[b])) return;   // recheck = how much better the camera must be (ratio)
        if (fillEnclose()) fillOut[b] = 0;
        if (memP) mem1[b] = 0; else mem0[b] = 0;
        outField[b] = baseField[b];
        return;
    }
    if (stage == 48)
    {
        // offline (VEYRA_TYPES_OUT): what each block of the final object mask is - 1/3 this frame's seed part or growth,
        // 2/3 filled, 3/3 remembered only, 0 not in the mask; into the zone texture; arg = state parity
        float code = 0;
        if (objOut(arg, b)) code = (uint(stAt(arg, b).x) & 3u) ? 1.0 : (memCur(b) > 0.5 ? 3.0 : 2.0);
        zoneOut[b] = code / 3.0;
        return;
    }
    if (stage == 45 || stage == 46)
    {
        // VEYRA_AMD_THIN_BG_RESTORE: the band within bgRestore blocks of the final object mask, separable max:
        // 45 rows (object -> fill0), 46 columns (fill0 -> fill1)
        const int R = int(bgRestore);
        float v = 0;
        [loop] for (int i = -R; i <= R && v < 0.5; ++i)
        {
            const int2 q = stage == 45 ? b + int2(i, 0) : b + int2(0, i);
            if (!inGrid(q)) continue;
            if (stage == 45 ? objOut(arg, q) : fill0[q] > 0.5) v = 1;
        }
        if (stage == 45) fill0[b] = v; else fill1[b] = v;
        return;
    }
    if (stage == 47)
    {
        // a non-object block in the band gets the camera model's vector (the background it shows), so the plane
        // field's smooth ramp across the object edge does not spread a halo; only while the object is trusted
        // (C >= 0.45) and the camera model fits there (residual scale < 8 px)
        if (objOut(arg, b) || fill1[b] < 0.5) return;
        if (confState[uint2(0, 0)].x < 0.45) return;
        float2 cv;
        if (!camAt(b, cv) || camModel[uint2(1, 0)].w >= 8.0) return;
        outField[b] = cv;
        return;
    }
    if (stage == 41)
    {
        // pinned flags before the fill (closing does not stitch through other blocks): this frame's or remembered object
        // blocks, with their own vector, else the object model's; arg = state parity
        const bool inObj = (uint(stAt(arg, b).x) & 3u) != 0 || memCur(b) > 0.5;
        float2 v = float2(0, 0);
        const float4 o = ownVec[b];
        if (o.z > 0.5) v = o.xy;
        else { const float4 m0 = memModel[uint2(0, 0)], m1 = memModel[uint2(1, 0)]; if (m0.w > 0) { const float3 x = px(b); v = float2(dot(x, m1.xyz), dot(x, m0.xyz)); } }
        pinMap[b] = inObj && pinnedAt(b, v) ? 1.0 : 0.0;
        return;
    }
    if (stage == 39)
    {
        // pinned flags of the final mask with the chosen vectors: 1 pinned, 0.5 no pattern (its vector is undefined), 0 not
        if (!objOut(arg, b)) { pinMap[b] = 0; return; }
        pinMap[b] = texHalf(b) < tTex ? 0.5 : (pinnedAt(b, outField[b]) ? 1.0 : 0.0);
        return;
    }
    if (stage == 40)
    {
        // a patterned block that is not pinned leaves the mask (the edge halo, ground and houses with parallax); a block
        // without a pattern stays as an inside (pinned blocks on all four sides within fillD (48) blocks) or as an edge
        // within 2 blocks of a pinned patterned block when its own vector is pinned (a smooth fin); a dropped
        // block gets the base field back and is forgotten
        if (!objOut(arg, b)) return;
        const float p = pinMap[b];
        bool keep = p > 0.75;
        if (p > 0.25 && p < 0.75)
        {
            const int D = int(max(fillD, 8.0)); uint sides = 0;
            const int2 dirs[4] = { int2(1, 0), int2(-1, 0), int2(0, 1), int2(0, -1) };
            [unroll] for (int k = 0; k < 4; ++k)
                [loop] for (int i = 1; i <= D; ++i)
                {
                    const int2 q = b + dirs[k] * i;
                    if (!inGrid(q)) break;
                    const float pq = pinMap[q];
                    if (pq > 0.75) { sides |= 1u << k; break; }
                    if (pq < 0.25) break;   // through a non-object or a not pinned block: open
                }
            keep = sides == 15u;
            const float2 vb = outField[b];
            if (!keep && pinnedAt(b, vb))
            {
                // the edge only where the block moves like a pinned patterned neighbour (within 3 px) and that vector
                // explains it at least as well as the camera's (a wall behind the head: the camera explains it better)
                bool near = false;
                [loop] for (int dy = -2; dy <= 2 && !near; ++dy)
                    [loop] for (int dx = -2; dx <= 2 && !near; ++dx)
                    {
                        const int2 q = b + int2(dx, dy);
                        if (inGrid(q) && pinMap[q] > 0.75 && length(outField[q] - vb) <= 3.0) near = true;
                    }
                float2 cv;
                keep = near && camAt(b, cv) && costHalf(b, vb) <= costHalf(b, cv);
            }
        }
        if (keep) return;
        if (fillEnclose()) fillOut[b] = 0;
        if (memP) mem1[b] = 0; else mem0[b] = 0;
        outField[b] = baseField[b];
        return;
    }
    if (stage == 38)
    {
        // VEYRA_AMD_THIN_VECSEL: the vector of every block of the final object mask, by the matching cost among its own,
        // up to 8 own vectors of object blocks within 3 blocks, the object model and zero; a block without a pattern takes
        // its own or the nearest object block's vector (smoothness over a cost that cannot tell them apart); arg = state parity
        if (!objOut(arg, b)) { if (pinFused > 0.5) pinMap[b] = 0; return; }
        const float4 o = ownVec[b];
        const float tex = texHalf(b);
        float2 cand[8]; uint nc = 0; float nd = 1e9; float2 nv = float2(0, 0); float ns = 1e9; float2 sv = float2(0, 0);
        [loop] for (int r = 1; r <= 3; ++r)
            [loop] for (int dy = -r; dy <= r; ++dy)
                [loop] for (int dx = -r; dx <= r; ++dx)
                {
                    if (max(abs(dx), abs(dy)) != r) continue;
                    const int2 q = b + int2(dx, dy);
                    if (!inGrid(q)) continue;
                    const float4 w = ownVec[q];
                    if (w.z < 0.5) continue;
                    const float d = float(dx * dx + dy * dy);
                    if (d < nd) { nd = d; nv = w.xy; }
                    if (w.z < 1.5 && d < ns && (colOn < 0.5 || w.w < 0.5 * costs[q].y)) { ns = d; sv = w.xy; }   // the nearest searched vector (confident with COLSEARCH)
                    if (nc < 8) { cand[nc] = w.xy; ++nc; }
                }
        // a block without a pattern: its own searched vector, else the nearest searched one, else its own / the nearest
        if (tex < tTex && (o.z > 0.5 || nd < 1e9))
        {
            outField[b] = (flatSearched > 0.5 || colOn > 0.5) ? ((o.z > 0.5 && o.z < 1.5) ? o.xy : ns < 1e9 ? sv : o.z > 0.5 ? o.xy : nv) : (o.z > 0.5 ? o.xy : nv);
            if (pinFused > 0.5) pinMap[b] = 0.5;   // stage 39: no pattern
            return;
        }
        // near the mask edge (a non-object block within 2): the edge cost, so the background behind a fin does not vote
        bool edge = false;
        if (edgeCost > 0.5)
            [loop] for (int ey = -2; ey <= 2 && !edge; ++ey)
                [loop] for (int ex = -2; ex <= 2 && !edge; ++ex)
                    if (!inGrid(b + int2(ex, ey)) || !objOut(arg, b + int2(ex, ey))) edge = true;
        float best = 1e9; float2 bv = outField[b];
        if (o.z > 0.5) { best = edge ? costEdge(b, o.xy, arg) : o.w; bv = o.xy; }
        [loop] for (uint i = 0; i < nc; ++i) { const float c = edge ? costEdge(b, cand[i], arg) : costHalf(b, cand[i]); if (c < best) { best = c; bv = cand[i]; } }
        const float4 m0 = memModel[uint2(0, 0)], m1 = memModel[uint2(1, 0)];
        if (m0.w > 0 && m1.w <= 3) { const float3 x = px(b); const float2 mv = float2(dot(x, m1.xyz), dot(x, m0.xyz)); const float c = edge ? costEdge(b, mv, arg) : costHalf(b, mv); if (c < best) { best = c; bv = mv; } }
        if (best >= 1e8 && nd < 1e9) bv = nv;   // too few object pixels to compare: the nearest object block's vector
        // nearly a tie with the nearest own vector (within 5 %): that one (smoothness)
        if (tieOn > 0.5 && nd < 1e9 && best < 1e8) { const float cn = edge ? costEdge(b, nv, arg) : costHalf(b, nv); if (cn <= best * 1.05) { best = cn; bv = nv; } }
        // zero: with VEYRA_AMD_THIN_TIE only when strictly better (not on a tie of a flat block)
        { const float c = edge ? costEdge(b, float2(0, 0), arg) : costHalf(b, float2(0, 0)); if (c < (tieOn > 0.5 ? 0.8 : 1.0) * best) { best = c; bv = float2(0, 0); } }
        outField[b] = bv;
        if (pinFused > 0.5) pinMap[b] = tex < tTex ? 0.5 : (pinnedAt(b, outField[b]) ? 1.0 : 0.0);   // stage 39
        return;
    }
    if (stage == 24)
    {
        // VEYRA_AMD_THIN_MEMORY: keep the last valid object model (age in frames in [1].w)
        if (idx != 0) return;
        const float4 m0 = model[uint2(0, 0)], m1 = model[uint2(1, 0)];
        if (memDecay <= 0 && m0.w <= 0)
        {
            memModel[uint2(0, 0)] = 0;
            memModel[uint2(1, 0)] = 0;
            return;
        }
        if (m0.w > 0) { memModel[uint2(0, 0)] = m0; memModel[uint2(1, 0)] = float4(m1.xyz, 0); }
        else { const float4 k = memModel[uint2(1, 0)]; memModel[uint2(1, 0)] = float4(k.xyz, k.w + 1); }
        return;
    }
    if (stage == 23)
    {
        // VEYRA_AMD_THIN_MEMORY: memory = max(object now, the previous memory moved by the object's motion x decay);
        // a block kept only by the memory takes the object model's vector (not the background's); arg = state parity
        const bool cur = (fillOn > 0.5 && !memFirst()) ? fillOut[b] > 0.5 : (uint(stAt(arg, b).x) & 3u) != 0;   // memory over the filled mask (mode 2, FILL_CUR)
        const float4 m0 = memModel[uint2(0, 0)], m1 = memModel[uint2(1, 0)];
        const bool valid = m0.w > 0 && m1.w <= 3;
        const float3 x = px(b);
        const float2 v = valid ? float2(dot(x, m1.xyz), dot(x, m0.xyz)) : float2(0, 0);   // (dy, dx) current -> previous px
        const int2 q = b + int2(round(v.y / 8.0), round(v.x / 8.0));
        const float prev = memDecay > 0 && inGrid(q) ? memPrev(q) : 0;
        float m = max(cur ? 1.0 : 0.0, prev * memDecay);
        // background veto (VEYRA_AMD_THIN_VETO): a remembered block with a pattern that the camera model explains well is
        // background now - forget it at once (no trail behind the fin over a facade)
        float2 cv;
        if (!cur && m > 0.5 && tVeto > 0 && camAt(b, cv) && texHalf(b) >= tTex && costHalf(b, cv) < tVeto) m = 0;
        if (memP) mem1[b] = m; else mem0[b] = m;
        if (!cur && m > 0.5 && valid) outField[b] = v;
        return;
    }
    if (stage == 14)
    {
        if (idx == 0) { blobList[uint2(0, 0)] = 0xFFFFFFFFu; blobList[uint2(1, 0)] = 0; }   // rows with an own vector (stage 36)
        const float4 s = stAt(arg, b);
        outField[b] = (uint(s.x) & 2u) ? s.yz : baseField[b];
        return;
    }
}
