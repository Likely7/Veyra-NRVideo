// SPDX-License-Identifier: GPL-3.0-only
// From elefterian's Veyra AMD issue #391 object-8 patch, 32bd05cbbfbe2454e6bc5a488d5e147394e0d90e.
// Veyra-AMD flow pyramid: final 8x8 block vector (replaces the raw FidelityFX field).
// pyr  = best of +-2 px (2 px steps) around the finest pyramid field (bilinear), cost over
//        16x16 half-res px; then the FidelityFX own vector replaces it when its cost over 32x32
//        half-res px is below fAmd x pyr's ("pm").
// With a valid previous field (temporal prediction, same block): best of +-6 px around it
// (16x16 cost) = v; pm replaces v when cost32(pm) < fPyr x cost32(v); then FidelityFX's own
// vector when cost32(amd) < fAmd x cost32(v). Without it: v = pm.
// Writes the block vector in the FidelityFX raw format (int2 dx, dy, current -> previous) and
// keeps (dy, dx) as float for the next frame's prediction.
Texture2D<float> currentHalf : register(t0);
Texture2D<float> previousHalf : register(t1);
Texture2D<float2> pyrField : register(t2);
Texture2D<float2> prevField : register(t3);
Texture2D<int2> amdRaw : register(t4);
RWTexture2D<int2> outRaw : register(u0);
RWTexture2D<float2> outField : register(u1);

cbuffer Constants : register(b0)
{
    uint gridW, gridH;      // 8x8 blocks
    uint halfW, halfH;
    uint fullW, fullH;
    uint fwin, fnx, fny;    // finest pyramid grid
    uint temporalValid;
    float fPyr, fAmd;
    uint cstep;             // cost sample step over 16x16 (half-res px)
    uint trad;              // temporal search radius (full px, even)
    uint cstep32;           // cost sample step over 32x32
    uint farFactors;        // 16.16: x1000 cost factor a candidate > 4 px away from the pyramid
                            // needs to win (low: temporal, high: FidelityFX)
};

float centreOf(uint i, uint w, uint size)
{
    return min(float(w / 2 + i * (w / 2)), float(size) - float(w / 2));
}

// object-3 (audit 3): the first i with c <= centre(i + 1), found from a guess on the uniform spacing and corrected (the
// centres are non-decreasing), instead of a scan over the grid; the same i and the same arithmetic as the scan
float gridIndex(float c, uint n, uint size)
{
    if (n <= 1) return 0;
    if (c <= centreOf(0, fwin, size)) return 0;
    const float h = float(fwin / 2);
    int i = clamp(int(ceil(c / h)) - 2, 0, int(n) - 1);
    [loop] while (i > 0 && c <= centreOf(uint(i), fwin, size)) --i;            // f(i - 1) true: go back
    [loop] while (i + 1 < int(n) && !(c <= centreOf(uint(i) + 1, fwin, size))) ++i;   // f(i) false: go on
    if (i + 1 >= int(n)) return n - 1;
    const float a = centreOf(uint(i), fwin, size), b = centreOf(uint(i) + 1, fwin, size);
    return b > a ? i + (c - a) / (b - a) : i;
}

float2 pyrAt(float cy, float cx)
{
    const float fy = gridIndex(cy, fny, fullH), fx = gridIndex(cx, fnx, fullW);
    const uint y0 = uint(floor(fy)), x0 = uint(floor(fx));
    const uint y1 = min(y0 + 1, fny - 1), x1 = min(x0 + 1, fnx - 1);
    const float wy = fy - y0, wx = fx - x0;
    return (1 - wy) * ((1 - wx) * pyrField[uint2(x0, y0)] + wx * pyrField[uint2(x1, y0)])
         + wy * ((1 - wx) * pyrField[uint2(x0, y1)] + wx * pyrField[uint2(x1, y1)]);
}

// object-3 (audit 3): the current half-res samples of a group's costs lie on a 4 px lattice (block centre 4 b + 2, offsets
// multiples of the 4 px step): read once per 8x8-block group into groupshared (15 x 15: offsets -16 .. +43 half px)
static const int LAT = 15, LAT0 = 4;
groupshared float gsCur[LAT * LAT];
static int2 gLat0;      // half px of lattice point (0, 0) of this group
static bool gLatOn;
float curAt(int x, int y, int xu, int yu)
{
    if (gLatOn && x == xu && y == yu)
    {
        const int2 l = (int2(x, y) - gLat0) / 4;
        if (all(l >= 0) && all(l < LAT) && all((int2(x, y) - gLat0) % 4 == 0)) return gsCur[l.y * LAT + l.x];
    }
    return currentHalf[uint2(x, y)];
}

float cost(uint2 b, float2 v, int ctx)
{
    const int cy = int((b.y * 8 + 4) / 2), cx = int((b.x * 8 + 4) / 2);
    const int vy = int(round(v.x / 2)), vx = int(round(v.y / 2));
    float s = 0; float n = 0;
    const int st = ctx > 16 ? int(cstep32) : int(cstep);
    for (int i = -ctx / 2; i < ctx / 2; i += st)
    {
        const int y = clamp(cy + i, 0, int(halfH) - 1), yp = clamp(cy + i + vy, 0, int(halfH) - 1);
        for (int j = -ctx / 2; j < ctx / 2; j += st)
        {
            const int x = clamp(cx + j, 0, int(halfW) - 1), xp = clamp(cx + j + vx, 0, int(halfW) - 1);
            s += abs(curAt(x, y, cx + j, cy + i) - previousHalf[uint2(xp, yp)]);
            n += 1;
        }
    }
    return s / n;
}

// The pyramid search (+-2 px, 3x3 candidates) keeps its 16x16 costs; the temporal search reuses
// every candidate the two 3x3 sets share (same 2 px grid), and skips the 32x32 cost when the
// temporal winner is the pyramid's. Same choices as evaluating everything.
float2 localSearch(uint2 b, float2 base, int rad, float2 knownBase, float knownCost[9], bool useKnown)
{
    base = round(base / 2) * 2;
    float best = 1e30; float2 out_ = base;
    for (int dy = -rad; dy <= rad; dy += 2)
        for (int dx = -rad; dx <= rad; dx += 2)
        {
            const float2 v = base + float2(dy, dx);
            const float2 d = (v - knownBase) / 2;
            float c;
            if (useKnown && all(abs(d) <= 1))
            {
                const int k = int(d.x + 1) * 3 + int(d.y + 1);
                c = knownCost[0];
                [unroll] for (int i = 1; i < 9; ++i) if (k == i) c = knownCost[i];
            }
            else c = cost(b, v, 16);
            if (c < best) { best = c; out_ = v; }
        }
    return out_;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID, uint3 gid : SV_GroupID, uint gi : SV_GroupIndex)
{
    gLatOn = cstep % 4 == 0 && cstep32 % 4 == 0;   // uniform
    gLat0 = int2(gid.xy) * 32 + 2 - 4 * LAT0;
    if (gLatOn)
    {
        for (uint k = gi; k < uint(LAT * LAT); k += 64)
        {
            const int2 q = gLat0 + 4 * int2(int(k % uint(LAT)), int(k / uint(LAT)));
            gsCur[k] = (q.x >= 0 && q.y >= 0 && q.x < int(halfW) && q.y < int(halfH)) ? currentHalf[uint2(q)] : 0.0;
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if (id.x >= gridW || id.y >= gridH) return;
    const uint2 b = id.xy;
    const int2 r = amdRaw[b];
    const float2 amd = float2(r.y, r.x);
    const float2 pb = round(pyrAt(b.y * 8 + 4.0, b.x * 8 + 4.0) / 2) * 2;
    float pc[9];
    float2 pyr = pb; float pbest = 1e30;
    [unroll] for (int i = 0; i < 9; ++i)
    {
        const float2 v = pb + float2((i / 3 - 1) * 2, (i % 3 - 1) * 2);
        pc[i] = cost(b, v, 16);
        if (pc[i] < pbest) { pbest = pc[i]; pyr = v; }
    }
    // On a periodic facade a vector one floor away costs about the same as the right one (SAD does
    // not tell floors apart; the phase-correlation pyramid does). A candidate more than 4 px from
    // the pyramid's vector therefore has to be clearly cheaper to win (ADVICE-4 1.2).
    const float farT = float(farFactors & 0xFFFFu) / 1000.0, farA = float(farFactors >> 16) / 1000.0;
    const float ca = cost(b, amd, 32);
    const float cp = all(pyr == amd) ? ca : cost(b, pyr, 32);
    const bool amdFar = any(abs(amd - pyr) > 4);
    const bool amdWins = ca < (amdFar ? farA : fAmd) * cp;
    float2 pm = amdWins ? amd : pyr;
    float2 v = pm;
    if (temporalValid != 0)
    {
        v = localSearch(b, prevField[b], int(trad), pb, pc, true);
        float cv = all(v == pyr) ? cp : (all(v == amd) ? ca : cost(b, v, 32));
        const float cpm = amdWins ? ca : cp;
        if (any(abs(v - pyr) > 4)) { if (!(cv < farT * cpm)) { v = pm; cv = cpm; } }
        else if (cpm < fPyr * cv) { v = pm; cv = cpm; }
        if (!all(v == amd) && ca < (any(abs(amd - pyr) > 4) ? farA : fAmd) * cv) v = amd;
    }
    outField[b] = v;
    outRaw[b] = int2(int(round(v.y)), int(round(v.x)));
}
