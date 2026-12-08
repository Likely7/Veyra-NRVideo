// SPDX-License-Identifier: GPL-3.0-only
// AMD VFG DirectML full-resolution 4-way softmax warp & merge pass
// (AMD-only 0x1002; never used on NVIDIA).
// Supports both 8-bit SDR (R8G8B8A8_UNORM) and 10-bit HDR10 (R10G10B10A2_UNORM).
// On a detected scene cut (cutFlags[parity] != 0) or reset, passes currTex through.
// Frame edges: the model's own 4-tap softmax is kept as is. Only the warp is held a few pixels
// inside the source edge (makeWarpUv), so the thin screen-locked dark rim of real frames is never
// dragged inward. Suppressing off-frame/rim taps (2.2.4), clamping a border band toward the
// co-located pixels, or dropping only colour-mismatched off-frame taps (kept for the Medium pass)
// all measured worse here against dropped-frame ground truth (bright bottom/side seam, 2026-12-07).

cbuffer Params : register(b0)
{
    uint srcW;
    uint srcH;
    uint flowW;
    uint flowH;
    uint padW;
    uint padH;
    uint padL;
    uint padT;
    uint parity;
    uint resetFlag;
};

Texture2D<float4> prevTex  : register(t0);
Texture2D<float4> currTex  : register(t1);
#ifdef VEYRA_VFG_HIGH_SAMPLED_FIELDS
Texture2D<float4> flowBuf  : register(t2);
Texture2D<float4> maskBuf  : register(t3);
#else
ByteAddressBuffer flowBuf  : register(t2);
ByteAddressBuffer maskBuf  : register(t3);
#endif
ByteAddressBuffer cutFlags : register(t4);
RWTexture2D<float4> outTex : register(u0);
SamplerState linearClamp   : register(s0);

#ifdef VEYRA_VFG_HIGH_SAMPLED_FIELDS
float samplePlane(Texture2D<float4> texture, uint first, uint channel, uint x, uint x1, uint y, uint y1, float wx, float wy) {
    uint band = (first + channel) / 4u;
    float2 uv = (float2(x, y + band * padH) + float2(wx, wy) + 0.5) / float2(padW, 3 * padH);
    return texture.SampleLevel(linearClamp, uv, 0)[channel % 4u];
}
#else
float loadF16(ByteAddressBuffer buf, uint elemIdx)
{
    uint word = buf.Load((elemIdx >> 1u) << 2u);
    uint h = ((elemIdx & 1u) == 0u) ? (word & 0xFFFFu) : (word >> 16u);
    return f16tof32(h);
}

#ifdef VEYRA_VFG_TILE_FIELDS
// At up to quarter resolution each 16x16 workgroup touches at most 6x6
// flow pixels, including the bilinear halo at non-integral scale factors.
groupshared float fieldTile[12][36];
void loadFieldTile(uint2 origin, uint lane)
{
    for (uint i = lane; i < 12u * 36u; i += 256u) {
        uint plane = i / 36u, pos = i % 36u;
        uint2 pixel = min(origin + uint2(pos % 6u, pos / 6u), uint2(flowW - 1, flowH - 1)) + uint2(padL, padT);
        uint index = pixel.y * padW + pixel.x;
        fieldTile[plane][pos] = plane < 8
            ? loadF16(flowBuf, plane * padH * padW + index)
            : loadF16(maskBuf, (plane - 8) * padH * padW + index);
    }
    GroupMemoryBarrierWithGroupSync();
}
#endif

float samplePlane(ByteAddressBuffer buf, uint tileOffset, uint planeIdx, uint px0, uint px1, uint py0, uint py1, float wx, float wy)
{
#ifdef VEYRA_VFG_TILE_FIELDS
    uint p = tileOffset + planeIdx;
    return lerp(lerp(fieldTile[p][py0 * 6 + px0], fieldTile[p][py0 * 6 + px1], wx),
                lerp(fieldTile[p][py1 * 6 + px0], fieldTile[p][py1 * 6 + px1], wx), wy);
#else
    uint base = planeIdx * padH * padW;
    uint r0 = base + py0 * padW;
    uint r1 = base + py1 * padW;
    float v00 = loadF16(buf, r0 + px0);
    float v10 = loadF16(buf, r0 + px1);
    float v01 = loadF16(buf, r1 + px0);
    float v11 = loadF16(buf, r1 + px1);
    return lerp(lerp(v00, v10, wx), lerp(v01, v11, wx), wy);
#endif
}

#endif

// Real frames often carry a thin dark rim (capture scaler / overscan edge, about 2-3 px) that stays
// put while the picture moves. A warp never samples closer to the source edge than its own output
// pixel, nor inside the outer kRimInset px unless that pixel is itself there, so fast motion cannot
// pull the rim into the picture; rim pixels still sample the rim, where the real frames have it too.
static const float kRimInset = 3.0f;

float2 makeWarpUv(float ox, float oy, float dx, float dy)
{
    float maxX = float(srcW - 1u);
    float maxY = float(srcH - 1u);
    float loX = min(ox, kRimInset);
    float hiX = max(ox, maxX - kRimInset);
    float loY = min(oy, kRimInset);
    float hiY = max(oy, maxY - kRimInset);
    float sx = clamp(ox + dx, loX, hiX);
    float sy = clamp(oy + dy, loY, hiY);
    return float2((sx + 0.5f) / float(srcW), (sy + 0.5f) / float(srcH));
}

[numthreads(16, 16, 1)]
void main(uint3 dtid : SV_DispatchThreadID, uint3 group : SV_GroupID, uint lane : SV_GroupIndex)
{
    uint ox = dtid.x;
    uint oy = dtid.y;
#ifndef VEYRA_VFG_TILE_FIELDS
    if (ox >= srcW || oy >= srcH) return;
#endif
    if (resetFlag != 0u || cutFlags.Load(parity * 8u) != 0u) {
        outTex[uint2(ox, oy)] = float4(currTex.Load(int3(ox, oy, 0)).rgb, 1.0f);
        return;
    }
#ifdef VEYRA_VFG_TILE_FIELDS
    float2 ratio = float2(float(flowW) / float(srcW), float(flowH) / float(srcH));
    uint2 origin = uint2(max(0.0, floor((float2(group.xy * 16) + 0.5) * ratio - 0.5)));
    loadFieldTile(origin, lane);
    if (ox >= srcW || oy >= srcH) return;
#endif

    // Bilinear upsample coordinates matching PyTorch align_corners=False (half_pixel)
    float fx = (float(ox) + 0.5f) * (float(flowW) / float(srcW)) - 0.5f;
    float fy = (float(oy) + 0.5f) * (float(flowH) / float(srcH)) - 0.5f;
    float fxC = clamp(fx, 0.0f, float(flowW - 1u));
    float fyC = clamp(fy, 0.0f, float(flowH - 1u));

    int ix0 = int(floor(fxC));
    int iy0 = int(floor(fyC));
    int ix1 = min(ix0 + 1, int(flowW) - 1);
    int iy1 = min(iy0 + 1, int(flowH) - 1);
    float wx = fxC - float(ix0);
    float wy = fyC - float(iy0);

#ifdef VEYRA_VFG_TILE_FIELDS
    uint px0 = uint(ix0) - origin.x;
    uint px1 = uint(ix1) - origin.x;
    uint py0 = uint(iy0) - origin.y;
    uint py1 = uint(iy1) - origin.y;
#else
    uint px0 = uint(ix0) + padL;
    uint px1 = uint(ix1) + padL;
    uint py0 = uint(iy0) + padT;
    uint py1 = uint(iy1) + padT;
#endif

    float scaleX = float(srcW) / float(flowW);
    float scaleY = float(srcH) / float(flowH);

    float dx0 = samplePlane(flowBuf, 0u, 0u, px0, px1, py0, py1, wx, wy) * scaleX;
    float dy0 = samplePlane(flowBuf, 0u, 1u, px0, px1, py0, py1, wx, wy) * scaleY;
    float dx1 = samplePlane(flowBuf, 0u, 2u, px0, px1, py0, py1, wx, wy) * scaleX;
    float dy1 = samplePlane(flowBuf, 0u, 3u, px0, px1, py0, py1, wx, wy) * scaleY;
    float dx2 = samplePlane(flowBuf, 0u, 4u, px0, px1, py0, py1, wx, wy) * scaleX;
    float dy2 = samplePlane(flowBuf, 0u, 5u, px0, px1, py0, py1, wx, wy) * scaleY;
    float dx3 = samplePlane(flowBuf, 0u, 6u, px0, px1, py0, py1, wx, wy) * scaleX;
    float dy3 = samplePlane(flowBuf, 0u, 7u, px0, px1, py0, py1, wx, wy) * scaleY;

    float fOx = float(ox);
    float fOy = float(oy);
    float3 c0 = prevTex.SampleLevel(linearClamp, makeWarpUv(fOx, fOy, dx0, dy0), 0.0f).rgb;
    float3 c1 = currTex.SampleLevel(linearClamp, makeWarpUv(fOx, fOy, dx1, dy1), 0.0f).rgb;
    float3 c2 = prevTex.SampleLevel(linearClamp, makeWarpUv(fOx, fOy, dx2, dy2), 0.0f).rgb;
    float3 c3 = currTex.SampleLevel(linearClamp, makeWarpUv(fOx, fOy, dx3, dy3), 0.0f).rgb;

    float m0 = samplePlane(maskBuf, 8u, 0u, px0, px1, py0, py1, wx, wy);
    float m1 = samplePlane(maskBuf, 8u, 1u, px0, px1, py0, py1, wx, wy);
    float m2 = samplePlane(maskBuf, 8u, 2u, px0, px1, py0, py1, wx, wy);
    float m3 = samplePlane(maskBuf, 8u, 3u, px0, px1, py0, py1, wx, wy);

    float mMax = max(max(m0, m1), max(m2, m3));
    float e0 = exp(m0 - mMax);
    float e1 = exp(m1 - mMax);
    float e2 = exp(m2 - mMax);
    float e3 = exp(m3 - mMax);
    float invSum = 1.0f / (e0 + e1 + e2 + e3);

    float3 rgb = (c0 * e0 + c1 * e1 + c2 * e2 + c3 * e3) * invSum;

    outTex[uint2(ox, oy)] = float4(rgb, 1.0f);
}
