// SPDX-License-Identifier: GPL-3.0-only
// AMD VFG DirectML Tile-7 Flash-LDS 7x7 Window Cross-Attention shader
// (AMD-only 0x1002; never used on NVIDIA).
// Computes 7x7 cross-frame window attention inside LDS without materialising
// the 49x49 attention matrix in VRAM, outputting both appearance and motion diff.

cbuffer Params : register(b0)
{
    uint nW;
    uint C;
    uint numHeads;
    uint md;
#ifdef VEYRA_VFG_IMAGE_ORDER
    uint imageH;
    uint imageW;
    uint shift;
#endif
};

ByteAddressBuffer qkvBuf  : register(t0); // [2, nW, 49, 3*C] FP16 (Q pre-scaled by 1/sqrt(32))
ByteAddressBuffer corBuf  : register(t1); // [nW, 49, md] FP16
ByteAddressBuffer maskBuf : register(t2); // [nW, 49] uint2 (49-bit invalid-pair mask per row)
RWByteAddressBuffer appBuf : register(u0); // [2, nW*49, C] FP16
RWByteAddressBuffer motBuf : register(u1); // [2, nW*49, md] FP16 (cor_win already subtracted)

groupshared float4 sK[49][8];
groupshared float4 sV[49][8];
groupshared float4 sCor[49][2];

float4 loadF16x4(ByteAddressBuffer b, uint byteOff)
{
    uint2 w = b.Load2(byteOff);
    return float4(f16tof32(w.x & 0xFFFFu), f16tof32(w.x >> 16u),
                  f16tof32(w.y & 0xFFFFu), f16tof32(w.y >> 16u));
}

[numthreads(64, 1, 1)]
void main(uint3 gid : SV_GroupID, uint3 tid : SV_GroupThreadID)
{
    uint tok = tid.x;
    uint h   = gid.x;
    uint w   = gid.y;
    uint f   = gid.z;
    uint fOther = 1u - f;

    uint strideQkv = 3u * C;
    uint hOff  = h * 32u;
    uint mdOff = h * 8u;

#ifdef VEYRA_VFG_IMAGE_ORDER
    uint windowsX = (imageW + 6u) / 7u;
    uint paddedW = windowsX * 7u;
    uint paddedH = ((imageH + 6u) / 7u) * 7u;
    uint x = ((w % windowsX) * 7u + tok % 7u + shift) % paddedW - (paddedW - imageW) / 2u;
    uint y = ((w / windowsX) * 7u + tok / 7u + shift) % paddedH - (paddedH - imageH) / 2u;
    bool validQuery = x < imageW && y < imageH;
    uint imageTokens = imageW * imageH;
    // Padded keys share the projected bias token. Only real queries produce outputs.
    uint token = validQuery ? y * imageW + x : imageTokens;
    uint frameStride = imageTokens + uint(paddedW != imageW || paddedH != imageH);
#else
    bool validQuery = true;
#endif
    if (tok < 49u) {
#ifdef VEYRA_VFG_IMAGE_ORDER
        uint kvBase = (fOther * frameStride + token) * strideQkv;
#else
        uint kvBase = ((fOther * nW + w) * 49u + tok) * strideQkv;
#endif
        uint kByte  = (kvBase + C + hOff) * 2u;
        uint vByte  = (kvBase + 2u * C + hOff) * 2u;
        [unroll] for (uint d = 0u; d < 8u; ++d) {
            sK[tok][d] = loadF16x4(qkvBuf, kByte + d * 8u);
            sV[tok][d] = loadF16x4(qkvBuf, vByte + d * 8u);
        }
        uint corByte = ((w * 49u + tok) * md + mdOff) * 2u;
        sCor[tok][0] = loadF16x4(corBuf, corByte);
        sCor[tok][1] = loadF16x4(corBuf, corByte + 8u);
    }
    GroupMemoryBarrierWithGroupSync();
    if (tok >= 49u || !validQuery) return;

    float4 q4[8];
#ifdef VEYRA_VFG_IMAGE_ORDER
    uint qByte = ((f * frameStride + token) * strideQkv + hOff) * 2u;
#else
    uint qByte = (((f * nW + w) * 49u + tok) * strideQkv + hOff) * 2u;
#endif
    [unroll] for (uint d = 0u; d < 8u; ++d) q4[d] = loadF16x4(qkvBuf, qByte + d * 8u);

    uint2 maskBits = maskBuf.Load2((w * 49u + tok) * 8u);

    float4 accV[8];
    [unroll] for (uint dv = 0u; dv < 8u; ++dv) accV[dv] = float4(0, 0, 0, 0);
    float4 accM0 = float4(0, 0, 0, 0);
    float4 accM1 = float4(0, 0, 0, 0);
    float mRun = -1e30f;
    float lRun = 0.0f;

    [loop] for (uint tb = 0u; tb < 49u; tb += 7u) {
        float sc[7];
        float mTile = mRun;
        [unroll] for (uint k = 0u; k < 7u; ++k) {
            uint j = tb + k;
            float s = dot(q4[0], sK[j][0]) + dot(q4[1], sK[j][1]) + dot(q4[2], sK[j][2]) + dot(q4[3], sK[j][3])
                    + dot(q4[4], sK[j][4]) + dot(q4[5], sK[j][5]) + dot(q4[6], sK[j][6]) + dot(q4[7], sK[j][7]);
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
            [unroll] for (uint dv3 = 0u; dv3 < 8u; ++dv3) accV[dv3] += p * sV[j][dv3];
            accM0 += p * sCor[j][0];
            accM1 += p * sCor[j][1];
        }
    }

    float invL = 1.0f / lRun;
#ifdef VEYRA_VFG_IMAGE_ORDER
    uint tokIdx = f * imageTokens + token;
#else
    uint tokIdx = (f * nW + w) * 49u + tok;
#endif
    uint appBaseByte = tokIdx * C * 2u;
    uint motBaseByte = tokIdx * md * 2u;
    uint corRowByte  = (w * 49u + tok) * md * 2u;
    uint flatStart   = h * 40u;

    [unroll] for (uint dOut = 0u; dOut < 8u; ++dOut) {
        float4 v = accV[dOut] * invL;
        uint col = flatStart + dOut * 4u;
        if (col < C) {
            uint2 pk = uint2(f32tof16(v.x) | (f32tof16(v.y) << 16u),
                             f32tof16(v.z) | (f32tof16(v.w) << 16u));
            appBuf.Store2(appBaseByte + col * 2u, pk);
        } else {
            uint mc = col - C;
            v -= loadF16x4(corBuf, corRowByte + mc * 2u);
            uint2 pk = uint2(f32tof16(v.x) | (f32tof16(v.y) << 16u),
                             f32tof16(v.z) | (f32tof16(v.w) << 16u));
            motBuf.Store2(motBaseByte + mc * 2u, pk);
        }
    }
    [unroll] for (uint mOut = 0u; mOut < 2u; ++mOut) {
        float4 v = ((mOut == 0u) ? accM0 : accM1) * invL;
        uint col = flatStart + 32u + mOut * 4u;
        if (col < C) {
            uint2 pk = uint2(f32tof16(v.x) | (f32tof16(v.y) << 16u),
                             f32tof16(v.z) | (f32tof16(v.w) << 16u));
            appBuf.Store2(appBaseByte + col * 2u, pk);
        } else {
            uint mc = col - C;
            v -= loadF16x4(corBuf, corRowByte + mc * 2u);
            uint2 pk = uint2(f32tof16(v.x) | (f32tof16(v.y) << 16u),
                             f32tof16(v.z) | (f32tof16(v.w) << 16u));
            motBuf.Store2(motBaseByte + mc * 2u, pk);
        }
    }
}
