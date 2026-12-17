// SPDX-License-Identifier: GPL-3.0-only
// Native DirectML High (FGXEMA32) fused 4-way backward warp + 2x2 downsample reading
// separate cached endpoint buffers imgPrev/imgCurr [1, 3, padH, padW] directly (zero pair concat copy!).

cbuffer Params : register(b0)
{
    uint padW;
    uint padH;
};

ByteAddressBuffer b0Out     : register(t0); // [1, 12, padH/4, padW/4] FP16
RWByteAddressBuffer b1Extra : register(u0); // [1, 30, padH/2, padW/2] FP16
RWByteAddressBuffer imgPrev : register(u1); // [1, 3, padH, padW] FP16 (read-only UAV; zero state transitions!)
RWByteAddressBuffer imgCurr : register(u2); // [1, 3, padH, padW] FP16 (read-only UAV; zero state transitions!)

float loadF16Ro(ByteAddressBuffer buf, uint elemIdx)
{
    uint word = buf.Load((elemIdx >> 1u) << 2u);
    uint h = ((elemIdx & 1u) == 0u) ? (word & 0xFFFFu) : (word >> 16u);
    return f16tof32(h);
}

float loadF16Rw(RWByteAddressBuffer buf, uint elemIdx)
{
    uint word = buf.Load((elemIdx >> 1u) << 2u);
    uint h = ((elemIdx & 1u) == 0u) ? (word & 0xFFFFu) : (word >> 16u);
    return f16tof32(h);
}

float sampleBilinRo(ByteAddressBuffer buf, uint planeBase, uint bw, uint x0, uint x1, uint y0, uint y1, float wx, float wy)
{
    uint r0 = planeBase + y0 * bw + x0;
    uint r1 = planeBase + y1 * bw + x0;
    float v00, v10, v01, v11;
    if (x1 == x0 + 1u) {
        if ((r0 & 1u) == 0u) {
            uint w0 = buf.Load(r0 * 2u);
            uint w1 = buf.Load(r1 * 2u);
            v00 = f16tof32(w0 & 0xFFFFu);
            v10 = f16tof32(w0 >> 16u);
            v01 = f16tof32(w1 & 0xFFFFu);
            v11 = f16tof32(w1 >> 16u);
        } else {
            uint2 w0 = buf.Load2((r0 - 1u) * 2u);
            uint2 w1 = buf.Load2((r1 - 1u) * 2u);
            v00 = f16tof32(w0.x >> 16u);
            v10 = f16tof32(w0.y & 0xFFFFu);
            v01 = f16tof32(w1.x >> 16u);
            v11 = f16tof32(w1.y & 0xFFFFu);
        }
    } else {
        v00 = loadF16Ro(buf, r0);
        v10 = v00;
        v01 = loadF16Ro(buf, r1);
        v11 = v01;
    }
    return lerp(lerp(v00, v10, wx), lerp(v01, v11, wx), wy);
}

float sampleBilinRw(RWByteAddressBuffer buf, uint planeBase, uint bw, uint x0, uint x1, uint y0, uint y1, float wx, float wy)
{
    uint r0 = planeBase + y0 * bw + x0;
    uint r1 = planeBase + y1 * bw + x0;
    float v00, v10, v01, v11;
    if (x1 == x0 + 1u) {
        if ((r0 & 1u) == 0u) {
            uint w0 = buf.Load(r0 * 2u);
            uint w1 = buf.Load(r1 * 2u);
            v00 = f16tof32(w0 & 0xFFFFu);
            v10 = f16tof32(w0 >> 16u);
            v01 = f16tof32(w1 & 0xFFFFu);
            v11 = f16tof32(w1 >> 16u);
        } else {
            uint2 w0 = buf.Load2((r0 - 1u) * 2u);
            uint2 w1 = buf.Load2((r1 - 1u) * 2u);
            v00 = f16tof32(w0.x >> 16u);
            v10 = f16tof32(w0.y & 0xFFFFu);
            v01 = f16tof32(w1.x >> 16u);
            v11 = f16tof32(w1.y & 0xFFFFu);
        }
    } else {
        v00 = loadF16Rw(buf, r0);
        v10 = v00;
        v01 = loadF16Rw(buf, r1);
        v11 = v01;
    }
    return lerp(lerp(v00, v10, wx), lerp(v01, v11, wx), wy);
}

float3 sampleWarpRgb(RWByteAddressBuffer imgBuf, float sx, float sy)
{
    float cx = clamp(sx, 0.0f, float(padW - 1u));
    float cy = clamp(sy, 0.0f, float(padH - 1u));
    uint x0 = uint(floor(cx));
    uint y0 = uint(floor(cy));
    uint x1 = min(x0 + 1u, padW - 1u);
    uint y1 = min(y0 + 1u, padH - 1u);
    float wx = cx - float(x0);
    float wy = cy - float(y0);
    uint ps = padH * padW;
    float r = sampleBilinRw(imgBuf, 0u * ps, padW, x0, x1, y0, y1, wx, wy);
    float g = sampleBilinRw(imgBuf, 1u * ps, padW, x0, x1, y0, y1, wx, wy);
    float b = sampleBilinRw(imgBuf, 2u * ps, padW, x0, x1, y0, y1, wx, wy);
    return float3(r, g, b);
}

void evalHalfPixel(uint hx, uint hy, out float ch[30])
{
    [unroll] for (uint i = 0u; i < 30u; ++i) ch[i] = 0.0f;

    uint w4 = padW >> 2u;
    uint h4 = padH >> 2u;
    uint ps4 = h4 * w4;
    uint psImg = padH * padW;

    [loop] for (uint oy = 0u; oy < 2u; ++oy) {
        uint py = (hy << 1u) + oy;
        float qyC = clamp((float(py) + 0.5f) * 0.25f - 0.5f, 0.0f, float(h4 - 1u));
        uint qy0 = uint(floor(qyC));
        uint qy1 = min(qy0 + 1u, h4 - 1u);
        float qwy = qyC - float(qy0);

        [loop] for (uint ox = 0u; ox < 2u; ++ox) {
            uint px = (hx << 1u) + ox;
            float qxC = clamp((float(px) + 0.5f) * 0.25f - 0.5f, 0.0f, float(w4 - 1u));
            uint qx0 = uint(floor(qxC));
            uint qx1 = min(qx0 + 1u, w4 - 1u);
            float qwx = qxC - float(qx0);

            float f0 = sampleBilinRo(b0Out, 0u * ps4, w4, qx0, qx1, qy0, qy1, qwx, qwy) * 4.0f;
            float f1 = sampleBilinRo(b0Out, 1u * ps4, w4, qx0, qx1, qy0, qy1, qwx, qwy) * 4.0f;
            float f2 = sampleBilinRo(b0Out, 2u * ps4, w4, qx0, qx1, qy0, qy1, qwx, qwy) * 4.0f;
            float f3 = sampleBilinRo(b0Out, 3u * ps4, w4, qx0, qx1, qy0, qy1, qwx, qwy) * 4.0f;
            float f4 = sampleBilinRo(b0Out, 4u * ps4, w4, qx0, qx1, qy0, qy1, qwx, qwy) * 4.0f;
            float f5 = sampleBilinRo(b0Out, 5u * ps4, w4, qx0, qx1, qy0, qy1, qwx, qwy) * 4.0f;
            float f6 = sampleBilinRo(b0Out, 6u * ps4, w4, qx0, qx1, qy0, qy1, qwx, qwy) * 4.0f;
            float f7 = sampleBilinRo(b0Out, 7u * ps4, w4, qx0, qx1, qy0, qy1, qwx, qwy) * 4.0f;

            float m0 = sampleBilinRo(b0Out, 8u  * ps4, w4, qx0, qx1, qy0, qy1, qwx, qwy);
            float m1 = sampleBilinRo(b0Out, 9u  * ps4, w4, qx0, qx1, qy0, qy1, qwx, qwy);
            float m2 = sampleBilinRo(b0Out, 10u * ps4, w4, qx0, qx1, qy0, qy1, qwx, qwy);
            float m3 = sampleBilinRo(b0Out, 11u * ps4, w4, qx0, qx1, qy0, qy1, qwx, qwy);

            uint pixOff = py * padW + px;
            ch[0] += loadF16Rw(imgPrev, 0u * psImg + pixOff);
            ch[1] += loadF16Rw(imgPrev, 1u * psImg + pixOff);
            ch[2] += loadF16Rw(imgPrev, 2u * psImg + pixOff);
            ch[3] += loadF16Rw(imgCurr, 0u * psImg + pixOff);
            ch[4] += loadF16Rw(imgCurr, 1u * psImg + pixOff);
            ch[5] += loadF16Rw(imgCurr, 2u * psImg + pixOff);

            float fpx = float(px);
            float fpy = float(py);
            float3 wp0 = sampleWarpRgb(imgPrev, fpx + f0, fpy + f1);
            float3 wc0 = sampleWarpRgb(imgCurr, fpx + f2, fpy + f3);
            float3 wp1 = sampleWarpRgb(imgPrev, fpx + f4, fpy + f5);
            float3 wc1 = sampleWarpRgb(imgCurr, fpx + f6, fpy + f7);

            ch[6]  += wp0.r; ch[7]  += wp0.g; ch[8]  += wp0.b;
            ch[9]  += wc0.r; ch[10] += wc0.g; ch[11] += wc0.b;
            ch[12] += wp1.r; ch[13] += wp1.g; ch[14] += wp1.b;
            ch[15] += wc1.r; ch[16] += wc1.g; ch[17] += wc1.b;

            ch[18] += m0; ch[19] += m1; ch[20] += m2; ch[21] += m3;
            ch[22] += f0 * 0.5f; ch[23] += f1 * 0.5f; ch[24] += f2 * 0.5f; ch[25] += f3 * 0.5f;
            ch[26] += f4 * 0.5f; ch[27] += f5 * 0.5f; ch[28] += f6 * 0.5f; ch[29] += f7 * 0.5f;
        }
    }

    [unroll] for (uint j = 0u; j < 30u; ++j) ch[j] *= 0.25f;
}

[WaveSize(32)]
[numthreads(16, 16, 1)]
void main(uint3 dtid : SV_DispatchThreadID)
{
    uint w2 = padW >> 1u;
    uint h2 = padH >> 1u;
    uint hx0 = dtid.x * 2u;
    uint hy  = dtid.y;
    if (hx0 >= w2 || hy >= h2) return;

    float a[30];
    float b[30];
    evalHalfPixel(hx0,      hy, a);
    evalHalfPixel(hx0 + 1u, hy, b);

    uint planeStride = h2 * w2;
    uint rowOff = hy * w2 + hx0;
    [unroll] for (uint c = 0u; c < 30u; ++c) {
        uint packed = f32tof16(a[c]) | (f32tof16(b[c]) << 16u);
        b1Extra.Store((c * planeStride + rowOff) * 2u, packed);
    }
}
