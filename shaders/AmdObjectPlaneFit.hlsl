// SPDX-License-Identifier: GPL-3.0-only
// From elefterian's Veyra AMD issue #391 object-8 patch, 32bd05cbbfbe2454e6bc5a488d5e147394e0d90e.
// Veyra-AMD flow pyramid, ADVICE-4 3.1-3.3: per-tile affine motion models over the final block field.
// One group per tile of 16x16 blocks (128 px), one thread per block. Offline reference:
// tools/proto_plane.py (same steps, same thresholds).
//   model 1  affine v = P^T [X.y X.x 1] (X = block position in the tile / 16), first fitted to
//            the 64 px pyramid level (smooth: it does not hold floor-snapped block errors), then
//            3 rounds of weighted least squares over the blocks within 2 px of it (weight: block
//            contrast, capped).
//   rule     r(v) = mean |cur - prev(x + v)| / block contrast over 16x16 half-res px (4x4 samples,
//            bilinear, so fractional vectors count). r(model) < tr -> model vector; else
//            r(own) < tr -> own vector (another layer); else model vector (unreliable).
//   model 2  when the blocks model 1 does not explain are >= 12 and > 12 % of the tile: an affine
//            fitted to their own vectors; it takes the blocks it explains (r < tr, and not worse
//            than their own vector by more than 0.05).
// Output: float (dy, dx) per block, full px, current -> previous.
Texture2D<float> currentHalf : register(t0);
Texture2D<float> previousHalf : register(t1);
Texture2D<float2> blockField : register(t2);   // final block vectors (dy, dx)
Texture2D<float2> level64 : register(t3);      // 64 px window level (dy, dx)
RWTexture2D<float2> planeField : register(u0);

cbuffer Constants : register(b0)
{
    uint gridW, gridH;
    uint halfW, halfH;
    uint fullW, fullH;
    uint fwin, fnx, fny;
    float tr;
    uint pad0, pad1;
};

#define TS 16
#define NT (TS * TS)
groupshared float red[12][NT];
groupshared float sol[6];
groupshared uint cnt[2];

float centreOf(uint i, uint w, uint size) { return min(float(w / 2 + i * (w / 2)), float(size) - float(w / 2)); }

float gridIndex(float c, uint n, uint size)
{
    if (n <= 1) return 0;
    if (c <= centreOf(0, fwin, size)) return 0;
    for (uint i = 0; i + 1 < n; ++i)
    {
        const float a = centreOf(i, fwin, size), b = centreOf(i + 1, fwin, size);
        if (c <= b) return b > a ? i + (c - a) / (b - a) : i;
    }
    return n - 1;
}

float2 level64At(float cy, float cx)
{
    const float fy = gridIndex(cy, fny, fullH), fx = gridIndex(cx, fnx, fullW);
    const uint y0 = uint(floor(fy)), x0 = uint(floor(fx));
    const uint y1 = min(y0 + 1, fny - 1), x1 = min(x0 + 1, fnx - 1);
    const float wy = fy - y0, wx = fx - x0;
    return (1 - wy) * ((1 - wx) * level64[uint2(x0, y0)] + wx * level64[uint2(x1, y0)])
         + wy * ((1 - wx) * level64[uint2(x0, y1)] + wx * level64[uint2(x1, y1)]);
}

float prevAt(float y, float x)
{
    y = clamp(y, 0, float(halfH) - 1.001); x = clamp(x, 0, float(halfW) - 1.001);
    const uint y0 = uint(y), x0 = uint(x); const float ty = y - y0, tx = x - x0;
    return lerp(lerp(previousHalf[uint2(x0, y0)], previousHalf[uint2(x0 + 1, y0)], tx),
                lerp(previousHalf[uint2(x0, y0 + 1)], previousHalf[uint2(x0 + 1, y0 + 1)], tx), ty);
}

// normalised SAD of block b with vector v; cur samples and contrast are the caller's
float residual(uint2 b, float2 v, float c[16], float con)
{
    const float cy = (b.y * 8 + 4) / 2.0, cx = (b.x * 8 + 4) / 2.0;
    float s = 0; int n = 0;
    [unroll] for (int i = -8; i < 8; i += 4)
        [unroll] for (int j = -8; j < 8; j += 4)
        {
            s += abs(c[n] - prevAt(cy + i + v.x / 2, cx + j + v.y / 2)); ++n;
        }
    return s / 16.0 / con;
}

float2 model(float2 X)
{
    return float2(sol[0] * X.x + sol[1] * X.y + sol[2], sol[3] * X.x + sol[4] * X.y + sol[5]);
}

// weighted least squares of V over (X.x, X.y, 1); keeps the previous solution when the system
// is degenerate, falls back to the weighted mean when the slopes are not determined
void fit(uint t, float w, float2 X, float2 V)
{
    red[0][t] = w * X.x * X.x; red[1][t] = w * X.x * X.y; red[2][t] = w * X.x;
    red[3][t] = w * X.y * X.y; red[4][t] = w * X.y;       red[5][t] = w;
    red[6][t] = w * X.x * V.x; red[7][t] = w * X.y * V.x; red[8][t] = w * V.x;
    red[9][t] = w * X.x * V.y; red[10][t] = w * X.y * V.y; red[11][t] = w * V.y;
    GroupMemoryBarrierWithGroupSync();
    for (uint s = NT / 2; s > 0; s >>= 1)
    {
        if (t < s) [unroll] for (int k = 0; k < 12; ++k) red[k][t] += red[k][t + s];
        GroupMemoryBarrierWithGroupSync();
    }
    if (t == 0 && red[5][0] > 1e-4)
    {
        const float a = red[0][0], b = red[1][0], c = red[2][0], d = red[3][0], e = red[4][0], f = red[5][0];
        // symmetric [[a b c][b d e][c e f]]
        const float A00 = d * f - e * e, A01 = c * e - b * f, A02 = b * e - c * d;
        const float A11 = a * f - c * c, A12 = b * c - a * e, A22 = a * d - b * b;
        const float det = a * A00 + b * A01 + c * A02;
        if (abs(det) > 1e-6 * f * f * f)
        {
            [unroll] for (int comp = 0; comp < 2; ++comp)
            {
                const float r0 = red[6 + comp * 3][0], r1 = red[7 + comp * 3][0], r2 = red[8 + comp * 3][0];
                sol[comp * 3 + 0] = (A00 * r0 + A01 * r1 + A02 * r2) / det;
                sol[comp * 3 + 1] = (A01 * r0 + A11 * r1 + A12 * r2) / det;
                sol[comp * 3 + 2] = (A02 * r0 + A12 * r1 + A22 * r2) / det;
            }
        }
        else
        {
            sol[0] = sol[1] = sol[3] = sol[4] = 0;
            sol[2] = red[8][0] / f; sol[5] = red[11][0] / f;
        }
    }
    GroupMemoryBarrierWithGroupSync();
}

uint countIf(uint t, bool v, uint slot)
{
    if (t == 0) cnt[slot] = 0;
    GroupMemoryBarrierWithGroupSync();
    if (v) InterlockedAdd(cnt[slot], 1);
    GroupMemoryBarrierWithGroupSync();
    const uint n = cnt[slot];
    GroupMemoryBarrierWithGroupSync();
    return n;
}

[numthreads(NT, 1, 1)]
void main(uint3 gid : SV_GroupID, uint3 tid : SV_GroupThreadID)
{
    const uint t = tid.x;
    const uint2 b = uint2(gid.x * TS + t % TS, gid.y * TS + t / TS);
    const bool valid = b.x < gridW && b.y < gridH;
    const uint2 bc = min(b, uint2(gridW - 1, gridH - 1));
    const float2 X = float2((float(t / TS) - TS / 2) / TS, (float(t % TS) - TS / 2) / TS);   // (y, x)
    const float2 own = blockField[bc];
    const float2 v64 = level64At(bc.y * 8 + 4.0, bc.x * 8 + 4.0);

    float c[16]; float mean = 0; int n = 0;
    const float cy = (bc.y * 8 + 4) / 2.0, cx = (bc.x * 8 + 4) / 2.0;
    [unroll] for (int i = -8; i < 8; i += 4)
        [unroll] for (int j = -8; j < 8; j += 4)
        {
            c[n] = currentHalf[uint2(clamp(int(cx) + j, 0, int(halfW) - 1), clamp(int(cy) + i, 0, int(halfH) - 1))];
            mean += c[n]; ++n;
        }
    mean /= 16; float con = 0;
    [unroll] for (int k = 0; k < 16; ++k) con += abs(c[k] - mean);
    con = con / 16 + 2.0;
    const float w = valid ? min(con, 40.0) : 0.0;
    const float rOwn = residual(bc, own, c, con);
    const uint nValid = countIf(t, valid, 0);

    // model 1
    if (t == 0) { [unroll] for (int k = 0; k < 6; ++k) sol[k] = 0; }
    GroupMemoryBarrierWithGroupSync();
    fit(t, valid ? 1.0 : 0.0, X, v64);
    [loop] for (int it = 0; it < 3; ++it)
    {
        const float2 m = model(X);
        const bool inl = valid && max(abs(own.x - m.x), abs(own.y - m.y)) <= 2.0;
        if (countIf(t, inl, 1) < 6) break;
        fit(t, inl ? w : 0.0, X, own);
    }
    const float2 m1 = model(X);
    const float rM1 = residual(bc, m1, c, con);
    float2 res = rM1 < tr ? m1 : (rOwn < tr ? own : m1);
    const bool unexpl = valid && rM1 >= tr;

    // model 2
    const uint nUn = countIf(t, unexpl, 0);
    if (nUn >= 12 && float(nUn) > 0.12 * float(nValid))
    {
        fit(t, unexpl ? w : 0.0, X, own);
        [loop] for (int it2 = 0; it2 < 3; ++it2)
        {
            const float2 m = model(X);
            const bool inl = unexpl && max(abs(own.x - m.x), abs(own.y - m.y)) <= 2.0;
            if (countIf(t, inl, 1) < 6) break;
            fit(t, inl ? w : 0.0, X, own);
        }
        const float2 m2 = model(X);
        const float rM2 = residual(bc, m2, c, con);
        if (unexpl && rM2 < tr && rM2 < rOwn + 0.05) res = m2;
    }
    // object-5 (audit B4): a non-finite or oversized model vector (an extrapolated narrow fit) falls back to the block's own
    if (!((asuint(res.x) & 0x7F800000u) != 0x7F800000u && (asuint(res.y) & 0x7F800000u) != 0x7F800000u) || any(abs(res) > 1024.0)) res = own;
    if (valid) planeField[b] = res;
}
