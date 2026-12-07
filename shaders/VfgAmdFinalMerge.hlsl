// SPDX-License-Identifier: GPL-3.0-only
// AMD VFG DirectML full-resolution 4-way softmax warp & merge pass
// (AMD-only 0x1002; never used on NVIDIA).
// Supports both 8-bit SDR (R8G8B8A8_UNORM) and 10-bit HDR10 (R10G10B10A2_UNORM).
// On a detected scene cut (cutFlags[parity] != 0) or reset, passes currTex through.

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

float2 makeWarpUv(float ox, float oy, float dx, float dy)
{
    float sx = clamp(ox + dx, 0.0f, float(srcW - 1u));
    float sy = clamp(oy + dy, 0.0f, float(srcH - 1u));
    return float2((sx + 0.5f) / float(srcW), (sy + 0.5f) / float(srcH));
}

float oobDist(float sx, float sy)
{
    float maxX = float(srcW - 1u);
    float maxY = float(srcH - 1u);
    return max(0.0f, -sx) + max(0.0f, sx - maxX)
         + max(0.0f, -sy) + max(0.0f, sy - maxY);
}

float rimContam(float sx, float sy, float fOx, float fOy)
{
    float d = oobDist(sx, sy);
    float maxX = float(srcW - 1u);
    float maxY = float(srcH - 1u);
    if (fOx >= 3.5f && sx < 3.0f) d += (3.0f - sx);
    if (fOx <= maxX - 3.5f && sx > maxX - 3.0f) d += (sx - (maxX - 3.0f));
    if (fOy >= 3.5f && sy < 3.0f) d += (3.0f - sy);
    if (fOy <= maxY - 3.5f && sy > maxY - 3.0f) d += (sy - (maxY - 3.0f));
    return d;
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
    float sx0 = fOx + dx0, sy0 = fOy + dy0;
    float sx1 = fOx + dx1, sy1 = fOy + dy1;
    float sx2 = fOx + dx2, sy2 = fOy + dy2;
    float sx3 = fOx + dx3, sy3 = fOy + dy3;

    float3 c0 = prevTex.SampleLevel(linearClamp, makeWarpUv(fOx, fOy, dx0, dy0), 0.0f).rgb;
    float3 c1 = currTex.SampleLevel(linearClamp, makeWarpUv(fOx, fOy, dx1, dy1), 0.0f).rgb;
    float3 c2 = prevTex.SampleLevel(linearClamp, makeWarpUv(fOx, fOy, dx2, dy2), 0.0f).rgb;
    float3 c3 = currTex.SampleLevel(linearClamp, makeWarpUv(fOx, fOy, dx3, dy3), 0.0f).rgb;

    float m0 = samplePlane(maskBuf, 8u, 0u, px0, px1, py0, py1, wx, wy);
    float m1 = samplePlane(maskBuf, 8u, 1u, px0, px1, py0, py1, wx, wy);
    float m2 = samplePlane(maskBuf, 8u, 2u, px0, px1, py0, py1, wx, wy);
    float m3 = samplePlane(maskBuf, 8u, 3u, px0, px1, py0, py1, wx, wy);

    // Out-of-bounds + dark-rim tap logit suppression across the ENTIRE frame:
    // shift softmax weight away from clamped OOB and dark 2.5px overscan/vignette rim taps
    // onto clean in-bounds taps so fast panning never drags dark edge shadows inward.
    float oob0 = oobDist(sx0, sy0);
    float oob1 = oobDist(sx1, sy1);
    float oob2 = oobDist(sx2, sy2);
    float oob3 = oobDist(sx3, sy3);
    float rim0 = rimContam(sx0, sy0, fOx, fOy);
    float rim1 = rimContam(sx1, sy1, fOx, fOy);
    float rim2 = rimContam(sx2, sy2, fOx, fOy);
    float rim3 = rimContam(sx3, sy3, fOx, fOy);
    m0 -= min(max(0.0f, oob0 - 0.5f) * 0.75f + max(0.0f, rim0 - oob0) * 3.0f, 16.0f);
    m1 -= min(max(0.0f, oob1 - 0.5f) * 0.75f + max(0.0f, rim1 - oob1) * 3.0f, 16.0f);
    m2 -= min(max(0.0f, oob2 - 0.5f) * 0.75f + max(0.0f, rim2 - oob2) * 3.0f, 16.0f);
    m3 -= min(max(0.0f, oob3 - 0.5f) * 0.75f + max(0.0f, rim3 - oob3) * 3.0f, 16.0f);

    float mMax = max(max(m0, m1), max(m2, m3));
    float e0 = exp(m0 - mMax);
    float e1 = exp(m1 - mMax);
    float e2 = exp(m2 - mMax);
    float e3 = exp(m3 - mMax);
    float invSum = 1.0f / (e0 + e1 + e2 + e3);

    float3 rgb = (c0 * e0 + c1 * e1 + c2 * e2 + c3 * e3) * invSum;

    // Outer-border soft envelope guard: covers neural receptive-field shadow bleed (120x108 px at 4K)
    // while whole-frame rimContam logit suppression above handles deep fast-pan dark-rim seams.
    // Uses bilateral warped support (both prev & curr agreeing on the same dark/bright side) so
    // fast-moving towers, poles, and thin wires near the border stay 100% crisp and unclipped.
    uint distX = min(ox, srcW - 1u - ox);
    uint distY = min(oy, srcH - 1u - oy);
    uint marginX = min(max(48u, srcW / 32u), srcW / 6u);
    uint marginY = min(max(48u, srcH / 20u), srcH / 6u);
    if (distX < marginX || distY < marginY) {
        int r = clamp(int(min(srcW, srcH) / 360u), 2, 6);
        int xL = (ox >= uint(r + 3)) ? (int(ox) - r) : int(ox);
        int xR = (ox + uint(r + 3) < srcW) ? (int(ox) + r) : int(ox);
        int yU = (oy >= uint(r + 3)) ? (int(oy) - r) : int(oy);
        int yD = (oy + uint(r + 3) < srcH) ? (int(oy) + r) : int(oy);

        float3 pC = prevTex.Load(int3(ox, oy, 0)).rgb;
        float3 qC = currTex.Load(int3(ox, oy, 0)).rgb;
        float3 pL = prevTex.Load(int3(xL, oy, 0)).rgb;
        float3 pR = prevTex.Load(int3(xR, oy, 0)).rgb;
        float3 pU = prevTex.Load(int3(ox, yU, 0)).rgb;
        float3 pD = prevTex.Load(int3(ox, yD, 0)).rgb;
        float3 qL = currTex.Load(int3(xL, oy, 0)).rgb;
        float3 qR = currTex.Load(int3(xR, oy, 0)).rgb;
        float3 qU = currTex.Load(int3(ox, yU, 0)).rgb;
        float3 qD = currTex.Load(int3(ox, yD, 0)).rgb;

        float3 envMin = min(min(min(pC, qC), min(pL, pR)), min(min(pU, pD), min(min(qL, qR), min(qU, qD))));
        float3 envMax = max(max(max(pC, qC), max(pL, pR)), max(max(pU, pD), max(max(qL, qR), max(qU, qD))));

        float rimWeight = (e0 * saturate(rim0 * 0.5f) + e1 * saturate(rim1 * 0.5f)
                         + e2 * saturate(rim2 * 0.5f) + e3 * saturate(rim3 * 0.5f)) * invSum;

        float wPrev = e0 + e2;
        float wCurr = e1 + e3;
        float minSide = min(wPrev, wCurr) * invSum;
        float2 fPrev = (wPrev > 1e-5f) ? (float2(dx0, dy0) * e0 + float2(dx2, dy2) * e2) / wPrev : float2(0.0f, 0.0f);
        float2 fCurr = (wCurr > 1e-5f) ? (float2(dx1, dy1) * e1 + float2(dx3, dy3) * e3) / wCurr : float2(0.0f, 0.0f);
        float3 prevRgb = (wPrev > 1e-5f) ? (c0 * e0 + c2 * e2) / wPrev : pC;
        float3 currRgb = (wCurr > 1e-5f) ? (c1 * e1 + c3 * e3) / wCurr : qC;

        bool prevOob = (oob0 > 0.5f || oob2 > 0.5f);
        bool currOob = (oob1 > 0.5f || oob3 > 0.5f);
        bool legitDisocc = (prevOob != currOob);

        float sameDir = saturate((dot(fPrev, fCurr) - 4.0f) * 0.125f) * saturate(minSide * 6.0f);
        float3 diffW = abs(prevRgb - currRgb);
        float warpDisagree = saturate((max(diffW.r, max(diffW.g, diffW.b)) - 0.025f) * 20.0f) * saturate(minSide * 10.0f);
        float badOneSided = (!legitDisocc) ? saturate((0.15f - minSide) * 10.0f) : 0.0f;
        float3 diffC = abs(pC - qC);
        float localStatic = (!legitDisocc || rimWeight > 0.05f)
            ? (1.0f - smoothstep(0.020f, 0.055f, max(diffC.r, max(diffC.g, diffC.b))))
            : 0.0f;

        // Bilateral clean motion support: when both prev and curr warp cleanly in-bounds
        // (opposite flow, zero rim contamination), expand the safe clamp envelope to include
        // colors jointly supported by BOTH prevRgb and currRgb (preserves moving towers/wires/poles
        // while still clamping one-sided dark shadow hallucinations back to envMin).
        float bilateralClean = (1.0f - saturate(rimWeight * 5.0f))
                             * (1.0f - saturate(sameDir * 2.0f))
                             * smoothstep(0.08f, 0.20f, minSide);
        float3 hiPair = max(prevRgb, currRgb);
        float3 loPair = min(prevRgb, currRgb);
        float3 bothDarkW = smoothstep(0.012f, 0.040f, envMin - hiPair);
        float3 bothBrightW = smoothstep(0.012f, 0.040f, loPair - envMax);
        float3 safeMin = lerp(envMin, min(envMin, lerp(hiPair, loPair, bothDarkW)), bilateralClean);
        float3 safeMax = lerp(envMax, max(envMax, lerp(loPair, hiPair, bothBrightW)), bilateralClean);

        float artifactRisk = max(max(rimWeight, sameDir), max(max(warpDisagree, badOneSided), localStatic));
        float edgeProx = max(
            1.0f - smoothstep(float(marginX) * 0.65f, float(marginX), float(distX)),
            1.0f - smoothstep(float(marginY) * 0.65f, float(marginY), float(distY)));
        float borderWeight = edgeProx * artifactRisk;

        float slack = (1.5f / 255.0f) * (1.0f - saturate(rimWeight * 2.0f));
        float3 clamped = clamp(rgb, safeMin - slack, safeMax + slack);
        rgb = lerp(rgb, clamped, borderWeight);
    }

    outTex[uint2(ox, oy)] = float4(rgb, 1.0f);
}
