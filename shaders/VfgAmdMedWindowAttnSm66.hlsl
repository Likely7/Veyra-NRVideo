// SPDX-License-Identifier: GPL-3.0-only
// Native DirectML Medium (FGX_Medium) SM 6.6 Flash-LDS 8x8 Shifted Window Attention.
// Halves LDS from 16 KiB -> 8 KiB via packed uint4 (half8) storage (doubling RDNA 4 wave
// occupancy) and uses dot2add (v_dot2_f32_f16, FP32 accumulation) with exact NVIDIA SASS
// bit-shift fast_exp Softmax.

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

groupshared uint4 sK[64][4]; // 4 KiB
groupshared uint4 sV[64][4]; // 4 KiB

float16_t2 unpackH2(uint w)
{
    return float16_t2(asfloat16(uint16_t(w & 0xFFFFu)), asfloat16(uint16_t(w >> 16u)));
}

float4 unpackF4(uint2 pk)
{
    return float4(f16tof32(pk.x & 0xFFFFu), f16tof32(pk.x >> 16u),
                  f16tof32(pk.y & 0xFFFFu), f16tof32(pk.y >> 16u));
}

[WaveSize(32)]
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

    float16_t2 q2[16];
    if (inBounds) {
        uint base  = rowIdx * 3u * C;
        uint qByte = (base + hOff) * 2u;
        uint kByte = (base + C + hOff) * 2u;
        uint vByte = (base + 2u * C + hOff) * 2u;
        [unroll] for (uint d = 0u; d < 4u; ++d) {
            uint4 qpk = qkvBuf.Load4(qByte + d * 16u);
            q2[d * 4u + 0u] = unpackH2(qpk.x);
            q2[d * 4u + 1u] = unpackH2(qpk.y);
            q2[d * 4u + 2u] = unpackH2(qpk.z);
            q2[d * 4u + 3u] = unpackH2(qpk.w);
            sK[tok][d] = qkvBuf.Load4(kByte + d * 16u);
            sV[tok][d] = qkvBuf.Load4(vByte + d * 16u);
        }
    } else {
        [unroll] for (uint d = 0u; d < 4u; ++d) {
            sK[tok][d] = uint4(0u, 0u, 0u, 0u);
            sV[tok][d] = uint4(0u, 0u, 0u, 0u);
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (!inBounds) return;

    uint rpbRowByte = ((h * 64u + tok) * 64u) * 2u;
    float4 acc[8];
    [unroll] for (uint d0 = 0u; d0 < 8u; ++d0) acc[d0] = float4(0.0f, 0.0f, 0.0f, 0.0f);
    float sumW = 0.0f;

    [loop] for (uint j = 0u; j < 64u; j += 8u) {
        uint4 rpk = rpbBuf.Load4(rpbRowByte + j * 2u);
        float4 rLo = unpackF4(rpk.xy);
        float4 rHi = unpackF4(rpk.zw);
        float rpb8[8] = { rLo.x, rLo.y, rLo.z, rLo.w, rHi.x, rHi.y, rHi.z, rHi.w };
        [unroll] for (uint k = 0u; k < 8u; ++k) {
            uint jj = j + k;
            float s = rpb8[k];
            [unroll] for (uint d = 0u; d < 4u; ++d) {
                uint4 kpk = sK[jj][d];
                s = dot2add(q2[d * 4u + 0u], unpackH2(kpk.x), s);
                s = dot2add(q2[d * 4u + 1u], unpackH2(kpk.y), s);
                s = dot2add(q2[d * 4u + 2u], unpackH2(kpk.z), s);
                s = dot2add(q2[d * 4u + 3u], unpackH2(kpk.w), s);
            }
            // Exact NVIDIA FGX_Medium SASS fast_exp (clamps w to [2^-14, 256.0], no row-max):
            float s16 = f16tof32(f32tof16(s));
            float u   = clamp(s16 * 0.017181396484375f, -0.55615234375f, 0.55615234375f);
            float y   = 1.375f + u * (0.92724609375f - u * u);
            uint bits = (f32tof16(y) << 5u) & 0x7FE0u;
            float w   = f16tof32(bits);
            sumW += w;
            [unroll] for (uint dv = 0u; dv < 4u; ++dv) {
                uint4 vpk = sV[jj][dv];
                acc[dv * 2u + 0u] += w * unpackF4(vpk.xy);
                acc[dv * 2u + 1u] += w * unpackF4(vpk.zw);
            }
        }
    }

    float invSum = rcp(sumW);
    uint outBaseByte = (rowIdx * C + hOff) * 2u;
    [unroll] for (uint dOut = 0u; dOut < 4u; ++dOut) {
        float4 a = acc[dOut * 2u + 0u] * invSum;
        float4 b = acc[dOut * 2u + 1u] * invSum;
        uint4 pk = uint4(
            f32tof16(a.x) | (f32tof16(a.y) << 16u),
            f32tof16(a.z) | (f32tof16(a.w) << 16u),
            f32tof16(b.x) | (f32tof16(b.y) << 16u),
            f32tof16(b.z) | (f32tof16(b.w) << 16u));
        outBuf.Store4(outBaseByte + dOut * 16u, pk);
    }
}
