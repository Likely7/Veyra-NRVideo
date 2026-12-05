// SPDX-License-Identifier: GPL-3.0-only
// From elefterian's Veyra AMD issue #391 object-8 patch, 32bd05cbbfbe2454e6bc5a488d5e147394e0d90e.
// Veyra-AMD flow pyramid, ADVICE-4 1.1/1.3: block field -> per-pixel motion for XeSS without
// 8x8 steps. Bilinear between block centres, but only over neighbours whose vector is within
// 1.5 px of the pixel's own block (same surface); across a motion edge the nearest block wins,
// so an object keeps a sharp boundary instead of a halo.
// Output: (dx, dy) current -> previous in work pixels (the layout of fgBaseFlow / FlowAdapt).
Texture2D<float2> planeField : register(t0);   // (dy, dx) full flow px per 8x8 block
RWTexture2D<float2> motion : register(u0);

cbuffer Constants : register(b0)
{
    uint gridW, gridH;
    uint flowW, flowH;
    uint workW, workH;
    uint testInf, pad1;   // testInf (object-3 test only, VEYRA_AMD_TEST_MOTION_INF): inf on every 16th column before the check
    float rx, ry, feather, centerOn;   // VEYRA_AMD_CENTER_ZERO: zero motion in the centre ellipse (fractions of the frame)
};

// 0 inside the centre ellipse, smooth rise to 1 over `feather` (frame widths) outside it
float centreWeight(uint2 p)
{
    const float2 c = (float2(p) + 0.5) / float2(workW, workH) - 0.5;
    const float r = length(c / float2(rx, ry));
    if (r <= 1.0) return 0.0;
    const float d = (r - 1.0) * min(rx, ry * float(workH) / float(workW));
    return smoothstep(0.0, max(feather, 1e-4), d);
}

// object-3 (audit 1.3): every write to the XeSS motion is finite and within MOTION_MAX work px
static const float MOTION_MAX = 1024.0;
float2 saneMotion(float2 v)
{
    const bool f = (asuint(v.x) & 0x7F800000u) != 0x7F800000u && (asuint(v.y) & 0x7F800000u) != 0x7F800000u;
    return f ? clamp(v, -MOTION_MAX, MOTION_MAX) : float2(0, 0);
}

[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= workW || id.y >= workH) return;
    const float2 scale = float2(float(flowW) / workW, float(flowH) / workH);     // work px -> flow px
    const float2 p = (float2(id.xy) + 0.5) * scale;                             // (x, y) flow px
    const float2 f = clamp(p / 8.0 - 0.5, 0, float2(gridW - 1, gridH - 1));
    const uint2 o = uint2(min(uint(round(f.x)), gridW - 1), min(uint(round(f.y)), gridH - 1));
    const float2 vo = planeField[o];
    const uint x0 = uint(f.x), y0 = uint(f.y), x1 = min(x0 + 1, gridW - 1), y1 = min(y0 + 1, gridH - 1);
    const float tx = f.x - x0, ty = f.y - y0;
    const uint2 q[4] = { uint2(x0, y0), uint2(x1, y0), uint2(x0, y1), uint2(x1, y1) };
    const float wq[4] = { (1 - tx) * (1 - ty), tx * (1 - ty), (1 - tx) * ty, tx * ty };
    float2 s = 0; float ws = 0;
    [unroll] for (int i = 0; i < 4; ++i)
    {
        const float2 v = planeField[q[i]];
        if (max(abs(v.x - vo.x), abs(v.y - vo.y)) <= 1.5) { s += wq[i] * v; ws += wq[i]; }
    }
    const float2 v = ws > 1e-4 ? s / ws : vo;                                    // (dy, dx) flow px
    const float w = centerOn > 0 ? centreWeight(id.xy) : 1.0;
    const float2 mv = (testInf != 0u && (id.x & 15u) == 0u) ? float2(asfloat(0x7F800000u), -asfloat(0x7F800000u)) : w * float2(v.y / scale.x, v.x / scale.y);
    motion[id.xy] = saneMotion(mv);
}
