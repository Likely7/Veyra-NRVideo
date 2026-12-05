// SPDX-License-Identifier: GPL-3.0-only
// From elefterian's Veyra AMD issue #391 object-8 patch, 32bd05cbbfbe2454e6bc5a488d5e147394e0d90e.
// Veyra-AMD flow pyramid: window motion search around the coarser level's field.
// Windows of `win` full-res px, centres every win/2 (the last one aligned to the edge).
// Every window takes the parent field (bilinear between the parent windows' centres) as its
// prediction and tests all offsets within +-radius level px of it (mean |cur - prev(x + v)|
// over the window, every `step`-th level pixel); the best offset wins (first in raster order on
// ties). One thread group per window, one thread per offset. Field texels: (dy, dx) full px.
Texture2D<float> currentLevel : register(t0);
Texture2D<float> previousLevel : register(t1);
Texture2D<float2> parentField : register(t2);
RWTexture2D<float2> outField : register(u0);

cbuffer Constants : register(b0)
{
    uint levelW, levelH;    // level image size
    uint scale;             // level px -> full px
    uint win;               // window, full px
    uint fullW, fullH;
    uint nx, ny;            // own window grid
    uint pwin;              // parent window, full px
    uint pnx, pny;          // parent grid
    uint radius;            // level px
    uint step;              // sample step, level px
    uint perGroup;          // object-3 (audit 3): windows per group (128 / segment, the segment = side^2 rounded up to a power of 2)
    uint pad1, pad2;
};

groupshared float costs[128];
groupshared uint ids[128];
groupshared float gsCur[1024];   // object-3: the windows' current-level samples, read once per group (same values, same order)

float centreOf(uint i, uint w, uint size)
{
    return min(float(w / 2 + i * (w / 2)), float(size) - float(w / 2));
}

// np.interp of position c over the parent centres -> fractional parent index
float parentIndex(float c, uint n, uint size)
{
    if (n <= 1) return 0;
    if (c <= centreOf(0, pwin, size)) return 0;
    for (uint i = 0; i + 1 < n; ++i)
    {
        const float a = centreOf(i, pwin, size), b = centreOf(i + 1, pwin, size);
        if (c <= b) return b > a ? i + (c - a) / (b - a) : i;
    }
    return n - 1;
}

float2 parentAt(float cy, float cx)
{
    const float fy = parentIndex(cy, pny, fullH), fx = parentIndex(cx, pnx, fullW);
    const uint y0 = uint(floor(fy)), x0 = uint(floor(fx));
    const uint y1 = min(y0 + 1, pny - 1), x1 = min(x0 + 1, pnx - 1);
    const float wy = fy - y0, wx = fx - x0;
    return (1 - wy) * ((1 - wx) * parentField[uint2(x0, y0)] + wx * parentField[uint2(x1, y0)])
         + wy * ((1 - wx) * parentField[uint2(x0, y1)] + wx * parentField[uint2(x1, y1)]);
}

void windowOf(uint ix, uint iy, out int tx, out int ty)
{
    const float cy = centreOf(iy, win, fullH), cx = centreOf(ix, win, fullW);
    ty = int((cy - win / 2) / scale); tx = int((cx - win / 2) / scale);
}

[numthreads(128, 1, 1)]
void main(uint3 gid : SV_GroupID, uint3 tid : SV_GroupThreadID)
{
    // object-3 (audit 3): perGroup windows per group, each on a segment of SEG = 128 / perGroup threads (one per offset); the
    // reduction within a segment keeps the rule (lowest cost, then the lowest offset index), so the result is the same
    const uint SEG = 128 / max(perGroup, 1u), w = tid.x / SEG, t = tid.x % SEG;
    const uint ix = gid.x * max(perGroup, 1u) + w, iy = gid.y;
    const bool inWin = ix < nx;
    const int wl = int(win / scale), cols = (wl + int(step) - 1) / int(step), m = cols * cols;
    const bool cache = perGroup > 1 && uint(m) * perGroup <= 1024;   // uniform; one window per group: the texture cache does as well
    if (cache)
    {
        for (uint k = tid.x; k < uint(m) * max(perGroup, 1u); k += 128)
        {
            const uint ww = k / uint(m), kk = k % uint(m); const uint wx = gid.x * max(perGroup, 1u) + ww;
            float c = 0;
            if (wx < nx)
            {
                int tx0, ty0; windowOf(wx, iy, tx0, ty0);
                c = currentLevel[uint2(tx0 + int(kk % uint(cols)) * int(step), ty0 + int(kk / uint(cols)) * int(step))];
            }
            gsCur[k] = c;
        }
        GroupMemoryBarrierWithGroupSync();
    }
    int tx = 0, ty = 0; if (inWin) windowOf(ix, iy, tx, ty);
    const float cy = centreOf(iy, win, fullH), cx = centreOf(min(ix, nx - 1), win, fullW);
    const float2 pf = inWin ? parentAt(cy, cx) : float2(0, 0);
    const int py = int(round(pf.x / scale)), px = int(round(pf.y / scale));
    const int side = int(2 * radius + 1);
    float cost = 1e30;
    if (inWin && t < uint(side * side))
    {
        const int dy = int(t) / side - int(radius), dx = int(t) % side - int(radius);
        const int yy = ty + py + dy, xx = tx + px + dx;
        if (yy >= 0 && xx >= 0 && yy + wl <= int(levelH) && xx + wl <= int(levelW))
        {
            float s = 0; uint n = 0; uint k = w * uint(m);
            for (int i = 0; i < wl; i += int(step))
                for (int j = 0; j < wl; j += int(step))
                {
                    const float c = cache ? gsCur[k] : currentLevel[uint2(tx + j, ty + i)]; ++k;
                    s += abs(c - previousLevel[uint2(xx + j, yy + i)]);
                    ++n;
                }
            cost = s / n;
        }
    }
    costs[tid.x] = cost; ids[tid.x] = t;
    GroupMemoryBarrierWithGroupSync();
    for (uint s2 = SEG / 2; s2 > 0; s2 >>= 1)
    {
        if (t < s2)
        {
            const float o = costs[tid.x + s2]; const uint oi = ids[tid.x + s2];
            if (o < costs[tid.x] || (o == costs[tid.x] && oi < ids[tid.x])) { costs[tid.x] = o; ids[tid.x] = oi; }
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if (t == 0 && inWin)
    {
        float2 v = float2(py * int(scale), px * int(scale));
        if (costs[tid.x] < 1e29)
        {
            const int b = int(ids[tid.x]);
            v = float2((py + b / side - int(radius)) * int(scale), (px + b % side - int(radius)) * int(scale));
        }
        outField[uint2(ix, iy)] = v;
    }
}
