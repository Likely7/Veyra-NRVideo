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
    uint pad0, pad1, pad2;
};

groupshared float costs[128];
groupshared uint ids[128];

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

[numthreads(128, 1, 1)]
void main(uint3 gid : SV_GroupID, uint3 tid : SV_GroupThreadID)
{
    const uint ix = gid.x, iy = gid.y, t = tid.x;
    const float cy = centreOf(iy, win, fullH), cx = centreOf(ix, win, fullW);
    const int ty = int((cy - win / 2) / scale), tx = int((cx - win / 2) / scale);
    const int wl = int(win / scale);
    const float2 pf = parentAt(cy, cx);
    const int py = int(round(pf.x / scale)), px = int(round(pf.y / scale));
    const int side = int(2 * radius + 1);
    float cost = 1e30;
    if (t < uint(side * side))
    {
        const int dy = int(t) / side - int(radius), dx = int(t) % side - int(radius);
        const int yy = ty + py + dy, xx = tx + px + dx;
        if (yy >= 0 && xx >= 0 && yy + wl <= int(levelH) && xx + wl <= int(levelW))
        {
            float s = 0; uint n = 0;
            for (int i = 0; i < wl; i += int(step))
                for (int j = 0; j < wl; j += int(step))
                {
                    s += abs(currentLevel[uint2(tx + j, ty + i)] - previousLevel[uint2(xx + j, yy + i)]);
                    ++n;
                }
            cost = s / n;
        }
    }
    costs[t] = cost; ids[t] = t;
    GroupMemoryBarrierWithGroupSync();
    for (uint s2 = 64; s2 > 0; s2 >>= 1)
    {
        if (t < s2)
        {
            const float o = costs[t + s2]; const uint oi = ids[t + s2];
            if (o < costs[t] || (o == costs[t] && oi < ids[t])) { costs[t] = o; ids[t] = oi; }
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if (t == 0)
    {
        float2 v = float2(py * int(scale), px * int(scale));
        if (costs[0] < 1e29)
        {
            const int b = int(ids[0]);
            v = float2((py + b / side - int(radius)) * int(scale), (px + b % side - int(radius)) * int(scale));
        }
        outField[uint2(ix, iy)] = v;
    }
}
