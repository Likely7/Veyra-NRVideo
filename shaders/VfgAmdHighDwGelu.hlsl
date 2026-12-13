// SPDX-License-Identifier: GPL-3.0-only
// Pure-FP16 NHWC fused Depthwise Conv3x3 (zero-pad) + Bias + FastGELU for FGXEMA32 High MLP.
// Standard SM 6.6 HLSL (WaveSize 32, 128-bit Load4/Store4, FP32 accumulation, 4-pixel sliding window).
// Eliminates 16 NHWC<->NCHW transposes + 8 slow DirectML grouped DWConv dispatches per frame pair.

cbuffer Params : register(b0)
{
    uint H;   // H4 (padH/8) or H5 (padH/16)
    uint W;   // W4 (padW/8) or W5 (padW/16)
    uint C4;  // 1024 (b4) or 2048 (b5), multiple of 128
};

ByteAddressBuffer inBuf  : register(t0); // [2, H, W, C4] FP16 NHWC
ByteAddressBuffer wbBuf  : register(t1); // [9, C4] FP16 weights + [1, C4] FP16 bias
RWByteAddressBuffer outBuf : register(u0); // [2, H, W, C4] FP16 NHWC

void unpackF16x8(uint4 pk, out float4 lo, out float4 hi)
{
    lo = float4(f16tof32(pk.x & 0xFFFFu), f16tof32(pk.x >> 16u),
                f16tof32(pk.y & 0xFFFFu), f16tof32(pk.y >> 16u));
    hi = float4(f16tof32(pk.z & 0xFFFFu), f16tof32(pk.z >> 16u),
                f16tof32(pk.w & 0xFFFFu), f16tof32(pk.w >> 16u));
}

uint4 packF16x8(float4 lo, float4 hi)
{
    return uint4(
        f32tof16(lo.x) | (f32tof16(lo.y) << 16u),
        f32tof16(lo.z) | (f32tof16(lo.w) << 16u),
        f32tof16(hi.x) | (f32tof16(hi.y) << 16u),
        f32tof16(hi.z) | (f32tof16(hi.w) << 16u));
}

float4 evalFastGelu4(float4 x)
{
    // Safe overflow-free tanh-GELU matching DirectML/ONNX FastGelu
    float4 z = 0.7978845608f * x * (1.0f + 0.044715f * x * x);
    float4 az = min(abs(z), 10.0f);
    float4 e = exp(-2.0f * az);
    float4 t = (1.0f - e) / (1.0f + e);
    float4 s = select((z >= 0.0f), t, -t);
    return 0.5f * x * (1.0f + s);
}

void loadPixel8(uint rowByteBase, int sx, out float4 lo, out float4 hi)
{
    if (sx >= 0 && sx < int(W)) {
        uint4 pk = inBuf.Load4(rowByteBase + uint(sx) * (C4 * 2u));
        unpackF16x8(pk, lo, hi);
    } else {
        lo = float4(0.0f, 0.0f, 0.0f, 0.0f);
        hi = float4(0.0f, 0.0f, 0.0f, 0.0f);
    }
}

[WaveSize(32)]
[numthreads(16, 4, 1)]
void main(uint3 gid : SV_GroupID, uint3 gtid : SV_GroupThreadID)
{
    uint cBase = (gid.x * 16u + gtid.x) * 8u;
    uint x0    = (gid.y * 4u + gtid.y) * 4u;
    uint by    = gid.z;
    if (cBase >= C4 || x0 >= W || by >= 2u * H) return;

    uint b = (by >= H) ? 1u : 0u;
    uint y = by - b * H;

    float4 bLo, bHi;
    unpackF16x8(wbBuf.Load4((9u * C4 + cBase) * 2u), bLo, bHi);

    float4 accLo[4];
    float4 accHi[4];
    [unroll] for (uint k = 0u; k < 4u; ++k) {
        accLo[k] = bLo;
        accHi[k] = bHi;
    }

    uint batchBase = b * H * W * C4;

    [unroll] for (uint ky = 0u; ky < 3u; ++ky) {
        int sy = int(y) + int(ky) - 1;
        if (sy < 0 || sy >= int(H)) continue;

        float4 w0Lo, w0Hi, w1Lo, w1Hi, w2Lo, w2Hi;
        unpackF16x8(wbBuf.Load4(((ky * 3u + 0u) * C4 + cBase) * 2u), w0Lo, w0Hi);
        unpackF16x8(wbBuf.Load4(((ky * 3u + 1u) * C4 + cBase) * 2u), w1Lo, w1Hi);
        unpackF16x8(wbBuf.Load4(((ky * 3u + 2u) * C4 + cBase) * 2u), w2Lo, w2Hi);

        uint rowByteBase = (batchBase + uint(sy) * W * C4 + cBase) * 2u;
        float4 v0Lo, v0Hi, v1Lo, v1Hi, v2Lo, v2Hi;
        loadPixel8(rowByteBase, int(x0) - 1, v0Lo, v0Hi);
        loadPixel8(rowByteBase, int(x0) + 0, v1Lo, v1Hi);
        loadPixel8(rowByteBase, int(x0) + 1, v2Lo, v2Hi);

        [unroll] for (uint k = 0u; k < 4u; ++k) {
            accLo[k] += w0Lo * v0Lo + w1Lo * v1Lo + w2Lo * v2Lo;
            accHi[k] += w0Hi * v0Hi + w1Hi * v1Hi + w2Hi * v2Hi;
            if (k < 3u) {
                v0Lo = v1Lo; v0Hi = v1Hi;
                v1Lo = v2Lo; v1Hi = v2Hi;
                loadPixel8(rowByteBase, int(x0) + int(k) + 2, v2Lo, v2Hi);
            }
        }
    }

    uint outRowBase = (batchBase + y * W * C4 + cBase) * 2u;
    [unroll] for (uint k = 0u; k < 4u; ++k) {
        uint px = x0 + k;
        if (px < W) {
            float4 gLo = evalFastGelu4(accLo[k]);
            float4 gHi = evalFastGelu4(accHi[k]);
            outBuf.Store4(outRowBase + px * (C4 * 2u), packF16x8(gLo, gHi));
        }
    }
}
