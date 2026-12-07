// SPDX-License-Identifier: GPL-3.0-only
// VFG DirectML + HLSL Medium (FGX_Medium) mid-stage warp & upsample pass.
// Implements the dynamic 24 channels of NVIDIA model_medium_depth_to_space2:
//   - ch  0..11: 2x2 supersampled 1/1-res warp of img_1x (0A, 1A, 0B, 1B) + 2x2 avgpool
//   - ch 12..15: bilinearly upsampled stage1_out[8..11] (4 blend logits)
//   - ch 16..23: bilinearly upsampled stage1_out[0..7] * 2.0 (4 flows scaled to 1/2-res px)

cbuffer Params : register(b0)
{
    uint padW;
    uint padH;
};

ByteAddressBuffer img1x       : register(t0); // [1, 6, padH, padW] FP16
ByteAddressBuffer stage1Out   : register(t1); // [1, 12, padH/4, padW/4] FP16
RWByteAddressBuffer midWarp   : register(u0); // [1, 24, padH/2, padW/2] FP16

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
    float r = sampleBilin(img1x, (framePlaneBase + 0u) * ps, padW, x0, x1, y0, y1, wx, wy);
    float g = sampleBilin(img1x, (framePlaneBase + 1u) * ps, padW, x0, x1, y0, y1, wx, wy);
    float b = sampleBilin(img1x, (framePlaneBase + 2u) * ps, padW, x0, x1, y0, y1, wx, wy);
    return float3(r, g, b);
}

void evalHalfPixel(uint hx, uint hy, out float ch[24])
{
    [unroll] for (uint i = 0u; i < 12u; ++i) ch[i] = 0.0f;

    uint w4 = padW >> 2u;
    uint h4 = padH >> 2u;
    uint ps4 = h4 * w4;

    // 1) 2x2 supersampled 1/1-res warp of img_1x using stage1 flows (* 4.0) + 2x2 avgpool
    [unroll] for (uint oy = 0u; oy < 2u; ++oy) {
        uint py = (hy << 1u) + oy;
        float qyC = clamp((float(py) + 0.5f) * 0.25f - 0.5f, 0.0f, float(h4 - 1u));
        uint qy0 = uint(floor(qyC));
        uint qy1 = min(qy0 + 1u, h4 - 1u);
        float qwy = qyC - float(qy0);

        [unroll] for (uint ox = 0u; ox < 2u; ++ox) {
            uint px = (hx << 1u) + ox;
            float qxC = clamp((float(px) + 0.5f) * 0.25f - 0.5f, 0.0f, float(w4 - 1u));
            uint qx0 = uint(floor(qxC));
            uint qx1 = min(qx0 + 1u, w4 - 1u);
            float qwx = qxC - float(qx0);

            float f0 = sampleBilin(stage1Out, 0u * ps4, w4, qx0, qx1, qy0, qy1, qwx, qwy) * 4.0f;
            float f1 = sampleBilin(stage1Out, 1u * ps4, w4, qx0, qx1, qy0, qy1, qwx, qwy) * 4.0f;
            float f2 = sampleBilin(stage1Out, 2u * ps4, w4, qx0, qx1, qy0, qy1, qwx, qwy) * 4.0f;
            float f3 = sampleBilin(stage1Out, 3u * ps4, w4, qx0, qx1, qy0, qy1, qwx, qwy) * 4.0f;
            float f4 = sampleBilin(stage1Out, 4u * ps4, w4, qx0, qx1, qy0, qy1, qwx, qwy) * 4.0f;
            float f5 = sampleBilin(stage1Out, 5u * ps4, w4, qx0, qx1, qy0, qy1, qwx, qwy) * 4.0f;
            float f6 = sampleBilin(stage1Out, 6u * ps4, w4, qx0, qx1, qy0, qy1, qwx, qwy) * 4.0f;
            float f7 = sampleBilin(stage1Out, 7u * ps4, w4, qx0, qx1, qy0, qy1, qwx, qwy) * 4.0f;

            float fpx = float(px);
            float fpy = float(py);
            float3 w0A = sampleWarpRgb(0u, fpx + f0, fpy + f1);
            float3 w1A = sampleWarpRgb(3u, fpx + f2, fpy + f3);
            float3 w0B = sampleWarpRgb(0u, fpx + f4, fpy + f5);
            float3 w1B = sampleWarpRgb(3u, fpx + f6, fpy + f7);

            ch[0]  += w0A.r; ch[1]  += w0A.g; ch[2]  += w0A.b;
            ch[3]  += w1A.r; ch[4]  += w1A.g; ch[5]  += w1A.b;
            ch[6]  += w0B.r; ch[7]  += w0B.g; ch[8]  += w0B.b;
            ch[9]  += w1B.r; ch[10] += w1B.g; ch[11] += w1B.b;
        }
    }
    [unroll] for (uint j = 0u; j < 12u; ++j) ch[j] *= 0.25f;

    // 2) Direct half_pixel bilinear upsample of stage1 logits (ch 12..15) and flows*2 (ch 16..23)
    float sxC = clamp((float(hx) + 0.5f) * 0.5f - 0.5f, 0.0f, float(w4 - 1u));
    float syC = clamp((float(hy) + 0.5f) * 0.5f - 0.5f, 0.0f, float(h4 - 1u));
    uint sx0 = uint(floor(sxC));
    uint sy0 = uint(floor(syC));
    uint sx1 = min(sx0 + 1u, w4 - 1u);
    uint sy1 = min(sy0 + 1u, h4 - 1u);
    float swx = sxC - float(sx0);
    float swy = syC - float(sy0);

    ch[12] = sampleBilin(stage1Out, 8u  * ps4, w4, sx0, sx1, sy0, sy1, swx, swy);
    ch[13] = sampleBilin(stage1Out, 9u  * ps4, w4, sx0, sx1, sy0, sy1, swx, swy);
    ch[14] = sampleBilin(stage1Out, 10u * ps4, w4, sx0, sx1, sy0, sy1, swx, swy);
    ch[15] = sampleBilin(stage1Out, 11u * ps4, w4, sx0, sx1, sy0, sy1, swx, swy);

    [unroll] for (uint k = 0u; k < 8u; ++k) {
        ch[16u + k] = sampleBilin(stage1Out, k * ps4, w4, sx0, sx1, sy0, sy1, swx, swy) * 2.0f;
    }
}

[numthreads(16, 16, 1)]
void main(uint3 dtid : SV_DispatchThreadID)
{
    uint w2 = padW >> 1u;
    uint h2 = padH >> 1u;
    uint hx0 = dtid.x * 2u;
    uint hy  = dtid.y;
    if (hx0 >= w2 || hy >= h2) return;

    float a[24];
    float b[24];
    evalHalfPixel(hx0,      hy, a);
    evalHalfPixel(hx0 + 1u, hy, b);

    uint planeStride = h2 * w2;
    uint rowOff = hy * w2 + hx0;
    [unroll] for (uint c = 0u; c < 24u; ++c) {
        uint packed = f32tof16(a[c]) | (f32tof16(b[c]) << 16u);
        midWarp.Store((c * planeStride + rowOff) * 2u, packed);
    }
}
