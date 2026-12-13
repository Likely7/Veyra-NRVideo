// SPDX-License-Identifier: GPL-3.0-only
// Compact Zero-Padding Tile-7 Flash-LDS 7x7 Window Cross-Attention for FGXEMA32 High.
// Standard SM 6.6 HLSL (WaveSize 32, 128-bit Load4/Store4, packed half8 uint4 LDS = 7 KiB,
// dot2add FP32-accumulated half2 dot products).
// Reads QKV directly from real [2, H*W, 3*C] tokens (using precomputed qkvPadConst for OOB borders)
// and scatters valid outputs directly to [2, H*W, C] and [2, H*W, md] -- eliminating all 32
// Gather/Concat dispatches and 8.1% wasted GEMM FLOPs with 100% mathematical equivalence.

cbuffer Params : register(b0)
{
    uint H;
    uint W;
    uint padL;
    uint padT;
    uint Hp;
    uint Wp;
    uint nWx;
    uint shift;
    uint C;
    uint md;
};

ByteAddressBuffer qkvRealBuf : register(t0); // [2, H*W, 3*C] FP16 (Q pre-scaled by 1/sqrt(32))
ByteAddressBuffer corBuf     : register(t1); // [nW, 49, md] FP16
ByteAddressBuffer maskBuf    : register(t2); // [nW, 49] uint2 (49-bit invalid-pair mask per row)
ByteAddressBuffer qkvPadBuf  : register(t3); // [3*C] FP16 constant QKV(LN1.bias)
RWByteAddressBuffer appReal  : register(u0); // [2, H*W, C] FP16
RWByteAddressBuffer motReal  : register(u1); // [2, H*W, md] FP16 (cor_win already subtracted)

// Packed half8 LDS: 7.05 KiB total (half the 14.1 KiB FP32 LDS -> 2x occupancy on RDNA 4!)
groupshared uint4 sK[49][4];
groupshared uint4 sV[49][4];
groupshared uint4 sCor[49];

float16_t2 unpackH2(uint w)
{
    return float16_t2(asfloat16(uint16_t(w & 0xFFFFu)), asfloat16(uint16_t(w >> 16u)));
}

float4 unpackF4(uint2 pk)
{
    return float4(f16tof32(pk.x & 0xFFFFu), f16tof32(pk.x >> 16u),
                  f16tof32(pk.y & 0xFFFFu), f16tof32(pk.y >> 16u));
}

uint4 packF16x8(float4 lo, float4 hi)
{
    return uint4(
        f32tof16(lo.x) | (f32tof16(lo.y) << 16u),
        f32tof16(lo.z) | (f32tof16(lo.w) << 16u),
        f32tof16(hi.x) | (f32tof16(hi.y) << 16u),
        f32tof16(hi.z) | (f32tof16(hi.w) << 16u));
}

[WaveSize(32)]
[numthreads(64, 1, 1)]
void main(uint3 gid : SV_GroupID, uint3 tid : SV_GroupThreadID)
{
    uint tok = tid.x;
    uint h   = gid.x;
    uint w   = gid.y;
    uint f   = gid.z;
    uint fOther = 1u - f;

    uint wy = w / nWx;
    uint wx = w - wy * nWx;

    uint strideQkv = 3u * C;
    uint hOff  = h * 32u;
    uint mdOff = h * 8u;
    uint hw = H * W;

    bool inBounds = false;
    uint realTok = 0u;
    if (tok < 49u) {
        uint ty = tok / 7u;
        uint tx = tok - ty * 7u;
        uint py = wy * 7u + ty + shift; if (py >= Hp) py -= Hp;
        uint px = wx * 7u + tx + shift; if (px >= Wp) px -= Wp;
        int y = int(py) - int(padT);
        int x = int(px) - int(padL);
        inBounds = (y >= 0 && y < int(H) && x >= 0 && x < int(W));
        if (inBounds) {
            realTok = uint(y) * W + uint(x);
            uint kvBase = (fOther * hw + realTok) * strideQkv;
            uint kByte  = (kvBase + C + hOff) * 2u;
            uint vByte  = (kvBase + 2u * C + hOff) * 2u;
            [unroll] for (uint d = 0u; d < 4u; ++d) {
                sK[tok][d] = qkvRealBuf.Load4(kByte + d * 16u);
                sV[tok][d] = qkvRealBuf.Load4(vByte + d * 16u);
            }
        } else {
            uint kByte = (C + hOff) * 2u;
            uint vByte = (2u * C + hOff) * 2u;
            [unroll] for (uint d = 0u; d < 4u; ++d) {
                sK[tok][d] = qkvPadBuf.Load4(kByte + d * 16u);
                sV[tok][d] = qkvPadBuf.Load4(vByte + d * 16u);
            }
        }
        uint corByte = ((w * 49u + tok) * md + mdOff) * 2u;
        sCor[tok] = corBuf.Load4(corByte);
    }
    GroupMemoryBarrierWithGroupSync();
    if (tok >= 49u || !inBounds) return;

    // Load Q (32 FP16 = 16x half2) with 4x 128-bit Load4
    float16_t2 q2[16];
    uint qByte = ((f * hw + realTok) * strideQkv + hOff) * 2u;
    [unroll] for (uint d = 0u; d < 4u; ++d) {
        uint4 pk = qkvRealBuf.Load4(qByte + d * 16u);
        q2[d * 4u + 0u] = unpackH2(pk.x);
        q2[d * 4u + 1u] = unpackH2(pk.y);
        q2[d * 4u + 2u] = unpackH2(pk.z);
        q2[d * 4u + 3u] = unpackH2(pk.w);
    }

    uint2 maskBits = maskBuf.Load2((w * 49u + tok) * 8u);

    float4 accV[8];
    [unroll] for (uint dv = 0u; dv < 8u; ++dv) accV[dv] = float4(0.0f, 0.0f, 0.0f, 0.0f);
    float4 accM0 = float4(0.0f, 0.0f, 0.0f, 0.0f);
    float4 accM1 = float4(0.0f, 0.0f, 0.0f, 0.0f);
    float mRun = -1e30f;
    float lRun = 0.0f;

    [loop] for (uint tb = 0u; tb < 49u; tb += 7u) {
        float sc[7];
        float mTile = mRun;
        [unroll] for (uint k = 0u; k < 7u; ++k) {
            uint j = tb + k;
            float s = 0.0f;
            [unroll] for (uint d = 0u; d < 4u; ++d) {
                uint4 pk = sK[j][d];
                s = dot2add(q2[d * 4u + 0u], unpackH2(pk.x), s);
                s = dot2add(q2[d * 4u + 1u], unpackH2(pk.y), s);
                s = dot2add(q2[d * 4u + 2u], unpackH2(pk.z), s);
                s = dot2add(q2[d * 4u + 3u], unpackH2(pk.w), s);
            }
            uint bit = (j < 32u) ? ((maskBits.x >> j) & 1u) : ((maskBits.y >> (j - 32u)) & 1u);
            s += (bit != 0u) ? -100.0f : 0.0f;
            sc[k] = s;
            mTile = max(mTile, s);
        }
        float alpha = exp(mRun - mTile);
        lRun *= alpha;
        [unroll] for (uint dv2 = 0u; dv2 < 8u; ++dv2) accV[dv2] *= alpha;
        accM0 *= alpha;
        accM1 *= alpha;
        mRun = mTile;

        [unroll] for (uint k2 = 0u; k2 < 7u; ++k2) {
            uint j = tb + k2;
            float p = exp(sc[k2] - mRun);
            lRun += p;
            [unroll] for (uint dv3 = 0u; dv3 < 4u; ++dv3) {
                uint4 vpk = sV[j][dv3];
                accV[dv3 * 2u + 0u] += p * unpackF4(vpk.xy);
                accV[dv3 * 2u + 1u] += p * unpackF4(vpk.zw);
            }
            uint4 cpk = sCor[j];
            accM0 += p * unpackF4(cpk.xy);
            accM1 += p * unpackF4(cpk.zw);
        }
    }

    float invL = rcp(lRun);
    uint outTok = f * hw + realTok;
    uint appBaseByte = outTok * C * 2u;
    uint motBaseByte = outTok * md * 2u;
    uint corRowByte  = (w * 49u + tok) * md * 2u;
    uint flatStart   = h * 40u;

    // All flatStart = h*40 and C in {256, 512} are multiples of 8 -> 100% 128-bit Store4!
    [unroll] for (uint dOut = 0u; dOut < 4u; ++dOut) {
        float4 vLo = accV[dOut * 2u + 0u] * invL;
        float4 vHi = accV[dOut * 2u + 1u] * invL;
        uint col = flatStart + dOut * 8u;
        if (col < C) {
            appReal.Store4(appBaseByte + col * 2u, packF16x8(vLo, vHi));
        } else {
            uint mc = col - C;
            uint4 cpk = corBuf.Load4(corRowByte + mc * 2u);
            vLo -= unpackF4(cpk.xy);
            vHi -= unpackF4(cpk.zw);
            motReal.Store4(motBaseByte + mc * 2u, packF16x8(vLo, vHi));
        }
    }
    {
        float4 vLo = accM0 * invL;
        float4 vHi = accM1 * invL;
        uint col = flatStart + 32u;
        if (col < C) {
            appReal.Store4(appBaseByte + col * 2u, packF16x8(vLo, vHi));
        } else {
            uint mc = col - C;
            uint4 cpk = corBuf.Load4(corRowByte + mc * 2u);
            vLo -= unpackF4(cpk.xy);
            vHi -= unpackF4(cpk.zw);
            motReal.Store4(motBaseByte + mc * 2u, packF16x8(vLo, vHi));
        }
    }
}
