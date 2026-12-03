// SPDX-License-Identifier: GPL-3.0-only
// AMD VFG DirectML fused 4-way backward warp + 2x2 downsample between
// flow_head block.0 (H/4) and block.1 (H/2) (AMD-only 0x1002; never on NVIDIA).
// Eliminates ONNX GridSample and FP32 casts from DirectML graph execution.

cbuffer Params : register(b0)
{
    uint padW;
    uint padH;
};

ByteAddressBuffer imgsPad : register(t0);
ByteAddressBuffer b0Out   : register(t1);
RWByteAddressBuffer b1Extra : register(u0);

float loadF16(ByteAddressBuffer buf, uint elemIdx)
{
    uint word = buf.Load((elemIdx >> 1u) << 2u);
    uint h = ((elemIdx & 1u) == 0u) ? (word & 0xFFFFu) : (word >> 16u);
    return f16tof32(h);
}

float sampleBilin(ByteAddressBuffer buf, uint planeBase, uint bw, uint x0, uint x1, uint y0, uint y1, float wx, float wy)
{
    uint r0 = planeBase + y0 * bw;
    uint r1 = planeBase + y1 * bw;
    float v00 = loadF16(buf, r0 + x0);
    float v10 = loadF16(buf, r0 + x1);
    float v01 = loadF16(buf, r1 + x0);
    float v11 = loadF16(buf, r1 + x1);
    return lerp(lerp(v00, v10, wx), lerp(v01, v11, wx), wy);
}

float3 sampleWarpRgb(uint framePlaneBase, float sx, float sy)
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
    float r = sampleBilin(imgsPad, (framePlaneBase + 0u) * ps, padW, x0, x1, y0, y1, wx, wy);
    float g = sampleBilin(imgsPad, (framePlaneBase + 1u) * ps, padW, x0, x1, y0, y1, wx, wy);
    float b = sampleBilin(imgsPad, (framePlaneBase + 2u) * ps, padW, x0, x1, y0, y1, wx, wy);
    return float3(r, g, b);
}

void evalHalfPixel(uint hx, uint hy, out float ch[30])
{
    for (uint i = 0u; i < 30u; ++i) ch[i] = 0.0f;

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

            float f0 = sampleBilin(b0Out, 0u * ps4, w4, qx0, qx1, qy0, qy1, qwx, qwy) * 4.0f;
            float f1 = sampleBilin(b0Out, 1u * ps4, w4, qx0, qx1, qy0, qy1, qwx, qwy) * 4.0f;
            float f2 = sampleBilin(b0Out, 2u * ps4, w4, qx0, qx1, qy0, qy1, qwx, qwy) * 4.0f;
            float f3 = sampleBilin(b0Out, 3u * ps4, w4, qx0, qx1, qy0, qy1, qwx, qwy) * 4.0f;
            float f4 = sampleBilin(b0Out, 4u * ps4, w4, qx0, qx1, qy0, qy1, qwx, qwy) * 4.0f;
            float f5 = sampleBilin(b0Out, 5u * ps4, w4, qx0, qx1, qy0, qy1, qwx, qwy) * 4.0f;
            float f6 = sampleBilin(b0Out, 6u * ps4, w4, qx0, qx1, qy0, qy1, qwx, qwy) * 4.0f;
            float f7 = sampleBilin(b0Out, 7u * ps4, w4, qx0, qx1, qy0, qy1, qwx, qwy) * 4.0f;

            float m0 = sampleBilin(b0Out, 8u  * ps4, w4, qx0, qx1, qy0, qy1, qwx, qwy);
            float m1 = sampleBilin(b0Out, 9u  * ps4, w4, qx0, qx1, qy0, qy1, qwx, qwy);
            float m2 = sampleBilin(b0Out, 10u * ps4, w4, qx0, qx1, qy0, qy1, qwx, qwy);
            float m3 = sampleBilin(b0Out, 11u * ps4, w4, qx0, qx1, qy0, qy1, qwx, qwy);

            uint pixOff = py * padW + px;
            ch[0] += loadF16(imgsPad, 0u * psImg + pixOff);
            ch[1] += loadF16(imgsPad, 1u * psImg + pixOff);
            ch[2] += loadF16(imgsPad, 2u * psImg + pixOff);
            ch[3] += loadF16(imgsPad, 3u * psImg + pixOff);
            ch[4] += loadF16(imgsPad, 4u * psImg + pixOff);
            ch[5] += loadF16(imgsPad, 5u * psImg + pixOff);

            float fpx = float(px);
            float fpy = float(py);
            float3 wp0 = sampleWarpRgb(0u, fpx + f0, fpy + f1);
            float3 wc0 = sampleWarpRgb(3u, fpx + f2, fpy + f3);
            float3 wp1 = sampleWarpRgb(0u, fpx + f4, fpy + f5);
            float3 wc1 = sampleWarpRgb(3u, fpx + f6, fpy + f7);

            ch[6]  += wp0.r; ch[7]  += wp0.g; ch[8]  += wp0.b;
            ch[9]  += wc0.r; ch[10] += wc0.g; ch[11] += wc0.b;
            ch[12] += wp1.r; ch[13] += wp1.g; ch[14] += wp1.b;
            ch[15] += wc1.r; ch[16] += wc1.g; ch[17] += wc1.b;

            ch[18] += m0; ch[19] += m1; ch[20] += m2; ch[21] += m3;
            ch[22] += f0 * 0.5f; ch[23] += f1 * 0.5f; ch[24] += f2 * 0.5f; ch[25] += f3 * 0.5f;
            ch[26] += f4 * 0.5f; ch[27] += f5 * 0.5f; ch[28] += f6 * 0.5f; ch[29] += f7 * 0.5f;
        }
    }

    for (uint j = 0u; j < 30u; ++j) ch[j] *= 0.25f;
}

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
    for (uint c = 0u; c < 30u; ++c) {
        uint packed = f32tof16(a[c]) | (f32tof16(b[c]) << 16u);
        b1Extra.Store((c * planeStride + rowOff) * 2u, packed);
    }
}
