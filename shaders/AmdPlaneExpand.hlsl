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
    uint pad0, pad1;
};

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
    motion[id.xy] = float2(v.y / scale.x, v.x / scale.y);
}
