// SPDX-License-Identifier: GPL-3.0-only
// From elefterian's Veyra AMD issue #391 object-8 patch, 32bd05cbbfbe2454e6bc5a488d5e147394e0d90e.
// Veyra-AMD, VEYRA_AMD_PLANE_BLUR=<px>: the per-pixel XeSS motion (AmdPlaneExpand output) smoothed
// everywhere, with no edge threshold, so no step is left anywhere in the field (XeSS dislikes steps),
// at the price of wrong vectors in a band along motion edges. Cheap form of a wide Gaussian:
// 0 average 4x4 into a quarter-size field, 1 horizontal and 2 vertical Gaussian on it (radius = px / 4,
// sigma = radius / 2), 3 bilinear back to full size over the motion texture.
// maskOn (with VEYRA_AMD_THIN_GROW + VEYRA_AMD_XESS_DEPTH_OBJ): the object's blocks (block mask > 0.9, the same
// blocks that get the XeSS depth 0.1) keep their vectors untouched and are left out of the background blur
// (normalised convolution); outside them the field goes smoothly from the object's vector at the zone edge
// to the blurred background over about the blur radius. The result is mixed with the plain blur by the object
// confidence C (thin grow memory, confState): C = 0 gives exactly the plain blur of the plane field without the
// thin grow (VEYRA_AMD_PLANE_BLUR alone: same data, same arithmetic).
Texture2D<float> objectMask : register(t0);   // per 8x8 flow block (maskOn), else unused
RWTexture2D<float2> motion : register(u0);     // work size, (dx, dy) work px
RWTexture2D<float2> low0 : register(u1);       // quarter size: sum of v (the plain blur)
RWTexture2D<float2> low1 : register(u2);
RWTexture2D<float4> low2 : register(u3);       // maskOn: (sum of v * (1 - m), sum of 1 - m, sum of m)
RWTexture2D<float4> low3 : register(u4);
RWTexture2D<float4> confState : register(u5);  // maskOn: [0].x = the object confidence C (1 without the confidence)
RWTexture2D<float2> motionPlain : register(u6); // unused (the plain field is expanded inline in stage 0)
RWTexture2D<float2> planeRaw : register(u7);    // maskOn: the plane field without the thin grow, (dy, dx) flow px per block
RWTexture2D<float2> low4 : register(u8);       // VEYRA_AMD_THIN_OBV (audit 1.1): quarter size, sum of v m (the object's own vectors)
RWTexture2D<float2> low5 : register(u9);

cbuffer Constants : register(b0)
{
    uint workW, workH, lowW, lowH;
    uint stage, radius;    // radius in quarter-size px
    float sigma, maskOn;
    uint gridW, gridH, flowW, flowH;
    float edgeW, obvOn, testDump, pad2;   // obvOn (VEYRA_AMD_THIN_OBV): the ramp's object vector from the direct sum of v m; testDump: write obV   // VEYRA_AMD_THIN_EDGE_BLUR: object -> background ramp width outside the zone, px (< 0: the blur radius)
    float rx, ry, feather, centerOn; // VEYRA_AMD_CENTER_ZERO (the same as AmdPlaneExpand)
};

// budget 29.11: the plain field (AmdPlaneExpand over the plane field, R16G16 float) for one work pixel, the same
// arithmetic as AmdPlaneExpand.hlsl and the same half rounding as its store, instead of a second full-size pass
float centreWeight(uint2 p)
{
    const float2 c = (float2(p) + 0.5) / float2(workW, workH) - 0.5;
    const float r = length(c / float2(rx, ry));
    if (r <= 1.0) return 0.0;
    const float d = (r - 1.0) * min(rx, ry * float(workH) / float(workW));
    return smoothstep(0.0, max(feather, 1e-4), d);
}

float2 plainAt(uint2 id)
{
    const float2 scale = float2(float(flowW) / workW, float(flowH) / workH);     // work px -> flow px
    const float2 p = (float2(id.xy) + 0.5) * scale;                             // (x, y) flow px
    const float2 f = clamp(p / 8.0 - 0.5, 0, float2(gridW - 1, gridH - 1));
    const uint2 o = uint2(min(uint(round(f.x)), gridW - 1), min(uint(round(f.y)), gridH - 1));
    const float2 vo = planeRaw[o];
    const uint x0 = uint(f.x), y0 = uint(f.y), x1 = min(x0 + 1, gridW - 1), y1 = min(y0 + 1, gridH - 1);
    const float tx = f.x - x0, ty = f.y - y0;
    const uint2 q[4] = { uint2(x0, y0), uint2(x1, y0), uint2(x0, y1), uint2(x1, y1) };
    const float wq[4] = { (1 - tx) * (1 - ty), tx * (1 - ty), (1 - tx) * ty, tx * ty };
    float2 s = 0; float ws = 0;
    [unroll] for (int i = 0; i < 4; ++i)
    {
        const float2 v = planeRaw[q[i]];
        if (max(abs(v.x - vo.x), abs(v.y - vo.y)) <= 1.5) { s += wq[i] * v; ws += wq[i]; }
    }
    const float2 v = ws > 1e-4 ? s / ws : vo;                                    // (dy, dx) flow px
    const float w = centerOn > 0 ? centreWeight(id.xy) : 1.0;
    return f16tof32(f32tof16(w * float2(v.y / scale.x, v.x / scale.y)));
}

// object-3 (audit 1.3): every write to the XeSS motion is finite and within MOTION_MAX work px
static const float MOTION_MAX = 1024.0;
float2 saneMotion(float2 v)
{
    const bool f = (asuint(v.x) & 0x7F800000u) != 0x7F800000u && (asuint(v.y) & 0x7F800000u) != 0x7F800000u;
    return f ? clamp(v, -MOTION_MAX, MOTION_MAX) : float2(0, 0);
}

// budget 29.11: the edge ramp's object flags of the blocks around a 16x16 group, read once per group
groupshared uint gsObj[24 * 24];
groupshared uint gsAny;

int2 blockOf(uint2 p)
{
    const float2 fp = (float2(p) + 0.5) * float2(flowW, flowH) / float2(workW, workH);   // flow px
    return int2(fp / 8.0);
}

float objectAt(uint2 p)
{
    // VEYRA_AMD_THIN_OBV: the pixel centre (+0.5); object-2/3 put some x % 8 == 0 columns into the left block (rounding)
    const float2 pp = obvOn > 0.5 ? float2(p) + 0.5 : float2(p);
    const uint2 b = min(uint2(pp * float2(flowW, flowH) / float2(workW, workH)) / 8u, uint2(gridW - 1, gridH - 1));
    return objectMask[b] > 0.9 ? 1.0 : 0.0;
}

float2 bilinear2(RWTexture2D<float2> t, uint2 a, uint2 b, float2 f)
{
    return lerp(lerp(t[a], t[uint2(b.x, a.y)], f.x), lerp(t[uint2(a.x, b.y)], t[b], f.x), f.y);
}

float4 bilinear4(RWTexture2D<float4> t, uint2 a, uint2 b, float2 f)
{
    return lerp(lerp(t[a], t[uint2(b.x, a.y)], f.x), lerp(t[uint2(a.x, b.y)], t[b], f.x), f.y);
}

[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID, uint3 gid : SV_GroupID, uint gi : SV_GroupIndex)
{
    const bool masked = maskOn > 0.5;
    int2 gb0 = 0, gbn = 0; bool gsOn = false;
    if (stage == 3 && masked && edgeW > 0)   // uniform over the dispatch
    {
        const int R = int(edgeW / 8.0) + 1;
        gb0 = blockOf(gid.xy * 16) - R; gbn = blockOf(gid.xy * 16 + 15) + R - gb0 + 1;
        gsOn = gbn.x <= 24 && gbn.y <= 24;
        if (gsOn)
        {
            if (gi == 0) gsAny = 0;
            GroupMemoryBarrierWithGroupSync();
            for (uint i = gi; i < uint(gbn.x * gbn.y); i += 256)
            {
                const int2 q = gb0 + int2(i % uint(gbn.x), i / uint(gbn.x));
                const uint o = (q.x >= 0 && q.y >= 0 && q.x < int(gridW) && q.y < int(gridH) && objectMask[uint2(q)] > 0.9) ? 1u : 0u;
                gsObj[i] = o;
                if (o) InterlockedOr(gsAny, 1u);
            }
            GroupMemoryBarrierWithGroupSync();
        }
    }
    if (stage == 3)
    {
        if (id.x >= workW || id.y >= workH) return;
        const float2 p = (float2(id.xy) + 0.5) / 4.0 - 0.5;
        const float2 f = clamp(p, 0, float2(lowW - 1, lowH - 1));
        const uint2 a = uint2(f), b = min(a + 1, uint2(lowW - 1, lowH - 1));
        const float2 t = f - float2(a);
        const float2 plain = bilinear2(low0, a, b, t);
        if (!masked) { motion[id.xy] = saneMotion(plain); return; }
        const float C = saturate(confState[uint2(0, 0)].x);
        if (C <= 0) { motion[id.xy] = saneMotion(plain); return; }   // no confidence: the plain blur, unchanged
        float2 v;
        if (objectAt(id.xy) > 0.5) v = motion[id.xy];    // the object keeps its own vector
        else
        {
            const float4 bg = bilinear4(low2, a, b, t);    // (sum v (1-m), sum (1-m), sum m)
            // sum v m: by default plain - bg.xy (object-2; plain is the plane field without the object path, so this is
            // mostly the plane field on the object blocks - audit 1.1); VEYRA_AMD_THIN_OBV=1: the direct sum of v m
            const float2 ob = obvOn > 0.5 ? bilinear2(low4, a, b, t) : plain - bg.xy;
            const float2 bgV = bg.z > 1e-4 ? bg.xy / bg.z : plain;
            const float2 obV = bg.w > 1e-4 ? ob / bg.w : bgV;
            // bg.w is the blurred object fraction: about 0.5 at a wide zone's edge, 0 a radius away
            float w = saturate(2.0 * bg.w);
            if (edgeW >= 0)
            {
                // a ramp of edgeW px from the zone edge (0: a sharp edge exactly at the depth zone): distance to the
                // nearest object block, searched within edgeW / 8 + 1 blocks
                float d = 1e9;
                if (edgeW > 0 && (!gsOn || gsAny))
                {
                    const float2 fp = (float2(id.xy) + 0.5) * float2(flowW, flowH) / float2(workW, workH);   // flow px
                    const int2 pb = int2(fp / 8.0); const int R = int(edgeW / 8.0) + 1;
                    [loop] for (int dy = -R; dy <= R; ++dy)
                        [loop] for (int dx = -R; dx <= R; ++dx)
                        {
                            const int2 q = pb + int2(dx, dy);
                            if (gsOn) { const int2 l = q - gb0; if (!gsObj[l.y * gbn.x + l.x]) continue; }
                            else if (q.x < 0 || q.y < 0 || q.x >= int(gridW) || q.y >= int(gridH) || objectMask[uint2(q)] <= 0.9) continue;
                            const float2 lo = float2(q) * 8.0, hi = lo + 8.0;
                            const float2 o = max(max(lo - fp, fp - hi), 0.0);
                            d = min(d, length(o) * float(workW) / float(flowW));   // work px
                        }
                }
                w = edgeW > 0 ? saturate(1.0 - d / edgeW) : 0.0;
            }
            v = lerp(bgV, obV, w);
            if (testDump > 0.5) { motion[id.xy] = obV; return; }   // test: the ramp's object vector, unchecked
        }
        motion[id.xy] = saneMotion(C >= 1 ? v : lerp(plain, v, C));
        return;
    }
    if (id.x >= lowW || id.y >= lowH) return;
    if (stage == 0)
    {
        float2 s = 0, sb = 0, so = 0; float wb = 0, wo = 0;
        [unroll] for (int y = 0; y < 4; ++y)
            [unroll] for (int x = 0; x < 4; ++x)
            {
                const uint2 q = min(id.xy * 4 + uint2(x, y), uint2(workW - 1, workH - 1));
                const float2 v = motion[q];
                s += masked ? plainAt(q) : v;
                if (masked) { const float m = objectAt(q); sb += v * (1 - m); wb += 1 - m; wo += m; so += v * m; }
            }
        low0[id.xy] = s / 16.0;
        if (masked) low2[id.xy] = float4(sb / 16.0, wb / 16.0, wo / 16.0);
        if (masked && obvOn > 0.5) low4[id.xy] = so / 16.0;
        return;
    }
    // 1: low0 -> low1 (and low2 -> low3) horizontally; 2: low1 -> low0 (low3 -> low2) vertically
    const int2 dir = stage == 1 ? int2(1, 0) : int2(0, 1);
    float2 s = 0, s5 = 0; float4 s4 = 0; float ws = 0; const bool obv = masked && obvOn > 0.5;
    [loop] for (int i = -int(radius); i <= int(radius); ++i)
    {
        const int2 q = clamp(int2(id.xy) + dir * i, int2(0, 0), int2(lowW - 1, lowH - 1));
        const float w = exp(-0.5 * (i * i) / max(sigma * sigma, 1e-4));
        s += w * (stage == 1 ? low0[uint2(q)] : low1[uint2(q)]);
        if (masked) s4 += w * (stage == 1 ? low2[uint2(q)] : low3[uint2(q)]);
        if (obv) s5 += w * (stage == 1 ? low4[uint2(q)] : low5[uint2(q)]);
        ws += w;
    }
    if (stage == 1) { low1[id.xy] = s / ws; if (masked) low3[id.xy] = s4 / ws; if (obv) low5[id.xy] = s5 / ws; }
    else { low0[id.xy] = s / ws; if (masked) low2[id.xy] = s4 / ws; if (obv) low4[id.xy] = s5 / ws; }
}
