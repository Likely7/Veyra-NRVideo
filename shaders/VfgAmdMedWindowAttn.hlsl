// SPDX-License-Identifier: GPL-3.0-only
// Unified VFG DirectML + HLSL Medium (FGX_Medium) Flash-LDS 8x8 Shifted Window Attention.
// Fuses zero-padded 8x8 shifted window gather, Q@K^T + pre-scaled RPB, NVIDIA's exact
// 4-instruction FP16 bit-shift fast_exp Softmax (single pass, no row-max subtraction),
// Attn@V, and un-window scatter inside 16 KiB LDS without materialising any 64x64 matrix.

cbuffer Params : register(b0)
{
    uint H;        // padH/8 (attn1) or padH/16 (attn2)
    uint W;        // padW/8 (attn1) or padW/16 (attn2)
    uint C;        // 128 (attn1) or 256 (attn2)
    uint numHeads; // 4 (attn1) or 8 (attn2)
    uint shift;    // 0 (even blocks) or 4 (odd blocks)
    uint nWx;      // (W + shift + 7) / 8
};

ByteAddressBuffer qkvBuf   : register(t0); // [H * W, 3 * C] FP16 (row-major [Q(C), K(C), V(C)])
ByteAddressBuffer rpbBuf   : register(t1); // [numHeads, 64, 64] FP16 (pre-scaled by 0.5 * sqrt(32))
RWByteAddressBuffer outBuf : register(u0); // [H * W, C] FP16

groupshared float4 sK[64][8]; // 8 KiB
groupshared float4 sV[64][8]; // 8 KiB

void loadF16x8(ByteAddressBuffer b, uint byteOff, out float4 lo, out float4 hi)
{
    uint4 w = b.Load4(byteOff);
    lo = float4(f16tof32(w.x & 0xFFFFu), f16tof32(w.x >> 16u),
                f16tof32(w.y & 0xFFFFu), f16tof32(w.y >> 16u));
    hi = float4(f16tof32(w.z & 0xFFFFu), f16tof32(w.z >> 16u),
                f16tof32(w.w & 0xFFFFu), f16tof32(w.w >> 16u));
}

[numthreads(64, 1, 1)]
void main(uint3 gid : SV_GroupID, uint3 tid : SV_GroupThreadID)
{
    uint tok = tid.x;
    uint h   = gid.x;
    uint wx  = gid.y;
    uint wy  = gid.z;

    int gy = int(wy * 8u + (tok >> 3u)) - int(shift);
    int gx = int(wx * 8u + (tok & 7u))  - int(shift);
    bool inBounds = (gy >= 0 && gy < int(H) && gx >= 0 && gx < int(W));

    uint hOff   = h * 32u;
    uint rowIdx = inBounds ? (uint(gy) * W + uint(gx)) : 0u;

    float4 q4[8];
    if (inBounds) {
        uint base  = rowIdx * 3u * C;
        uint qByte = (base + hOff) * 2u;
        uint kByte = (base + C + hOff) * 2u;
        uint vByte = (base + 2u * C + hOff) * 2u;
        [unroll] for (uint d = 0u; d < 4u; ++d) {
            loadF16x8(qkvBuf, qByte + d * 16u, q4[d * 2u],      q4[d * 2u + 1u]);
            loadF16x8(qkvBuf, kByte + d * 16u, sK[tok][d * 2u], sK[tok][d * 2u + 1u]);
            loadF16x8(qkvBuf, vByte + d * 16u, sV[tok][d * 2u], sV[tok][d * 2u + 1u]);
        }
    } else {
        [unroll] for (uint d = 0u; d < 8u; ++d) {
            q4[d]      = float4(0.0f, 0.0f, 0.0f, 0.0f);
            sK[tok][d] = float4(0.0f, 0.0f, 0.0f, 0.0f);
            sV[tok][d] = float4(0.0f, 0.0f, 0.0f, 0.0f);
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (!inBounds) return;

    uint rpbRowByte = ((h * 64u + tok) * 64u) * 2u;
    float4 acc[8];
    [unroll] for (uint d0 = 0u; d0 < 8u; ++d0) acc[d0] = float4(0.0f, 0.0f, 0.0f, 0.0f);
    float sumW = 0.0f;

    [loop] for (uint j = 0u; j < 64u; j += 8u) {
        float4 rLo, rHi;
        loadF16x8(rpbBuf, rpbRowByte + j * 2u, rLo, rHi);
        float rpb8[8] = { rLo.x, rLo.y, rLo.z, rLo.w, rHi.x, rHi.y, rHi.z, rHi.w };
        [unroll] for (uint k = 0u; k < 8u; ++k) {
            uint jj = j + k;
            float s = dot(q4[0], sK[jj][0]) + dot(q4[1], sK[jj][1]) + dot(q4[2], sK[jj][2]) + dot(q4[3], sK[jj][3])
                    + dot(q4[4], sK[jj][4]) + dot(q4[5], sK[jj][5]) + dot(q4[6], sK[jj][6]) + dot(q4[7], sK[jj][7])
                    + rpb8[k];
            // Exact NVIDIA FGX_Medium SASS fast_exp (clamps w to [2^-14, 256.0], no row-max):
            float s16 = f16tof32(f32tof16(s));
            float u   = clamp(s16 * 0.017181396484375f, -0.55615234375f, 0.55615234375f);
            float y   = 1.375f + u * (0.92724609375f - u * u);
            uint bits = (f32tof16(y) << 5u) & 0x7FE0u;
            float w   = f16tof32(bits);
            sumW += w;
            [unroll] for (uint dv = 0u; dv < 8u; ++dv) acc[dv] += w * sV[jj][dv];
        }
    }

    float invSum = rcp(sumW);
    uint outBaseByte = (rowIdx * C + hOff) * 2u;
    [unroll] for (uint dOut = 0u; dOut < 4u; ++dOut) {
        float4 a = acc[dOut * 2u]      * invSum;
        float4 b = acc[dOut * 2u + 1u] * invSum;
        uint4 pk = uint4(
            f32tof16(a.x) | (f32tof16(a.y) << 16u),
            f32tof16(a.z) | (f32tof16(a.w) << 16u),
            f32tof16(b.x) | (f32tof16(b.y) << 16u),
            f32tof16(b.z) | (f32tof16(b.w) << 16u));
        outBuf.Store4(outBaseByte + dOut * 16u, pk);
    }
}
