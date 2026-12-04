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
ByteAddressBuffer flowBuf  : register(t2);
ByteAddressBuffer maskBuf  : register(t3);
ByteAddressBuffer cutFlags : register(t4);
RWTexture2D<float4> outTex : register(u0);
SamplerState linearClamp   : register(s0);

float loadF16(ByteAddressBuffer buf, uint elemIdx)
{
    uint word = buf.Load((elemIdx >> 1u) << 2u);
    uint h = ((elemIdx & 1u) == 0u) ? (word & 0xFFFFu) : (word >> 16u);
    return f16tof32(h);
}

float samplePlane(ByteAddressBuffer buf, uint planeIdx, uint px0, uint px1, uint py0, uint py1, float wx, float wy)
{
    uint base = planeIdx * padH * padW;
    uint r0 = base + py0 * padW;
    uint r1 = base + py1 * padW;
    float v00 = loadF16(buf, r0 + px0);
    float v10 = loadF16(buf, r0 + px1);
    float v01 = loadF16(buf, r1 + px0);
    float v11 = loadF16(buf, r1 + px1);
    return lerp(lerp(v00, v10, wx), lerp(v01, v11, wx), wy);
}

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
    if (fOx >= 2.0f && sx < 1.5f) d += (1.5f - sx);
    if (fOx <= maxX - 2.0f && sx > maxX - 1.5f) d += (sx - (maxX - 1.5f));
    if (fOy >= 2.0f && sy < 1.5f) d += (1.5f - sy);
    if (fOy <= maxY - 2.0f && sy > maxY - 1.5f) d += (sy - (maxY - 1.5f));
    return d;
}

[numthreads(16, 16, 1)]
void main(uint3 dtid : SV_DispatchThreadID)
{
    uint ox = dtid.x;
    uint oy = dtid.y;
    if (ox >= srcW || oy >= srcH) return;

    if (resetFlag != 0u || cutFlags.Load(parity * 8u) != 0u) {
        outTex[uint2(ox, oy)] = float4(currTex.Load(int3(ox, oy, 0)).rgb, 1.0f);
        return;
    }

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

    uint px0 = uint(ix0) + padL;
    uint px1 = uint(ix1) + padL;
    uint py0 = uint(iy0) + padT;
    uint py1 = uint(iy1) + padT;

    float scaleX = float(srcW) / float(flowW);
    float scaleY = float(srcH) / float(flowH);

    float dx0 = samplePlane(flowBuf, 0u, px0, px1, py0, py1, wx, wy) * scaleX;
    float dy0 = samplePlane(flowBuf, 1u, px0, px1, py0, py1, wx, wy) * scaleY;
    float dx1 = samplePlane(flowBuf, 2u, px0, px1, py0, py1, wx, wy) * scaleX;
    float dy1 = samplePlane(flowBuf, 3u, px0, px1, py0, py1, wx, wy) * scaleY;
    float dx2 = samplePlane(flowBuf, 4u, px0, px1, py0, py1, wx, wy) * scaleX;
    float dy2 = samplePlane(flowBuf, 5u, px0, px1, py0, py1, wx, wy) * scaleY;
    float dx3 = samplePlane(flowBuf, 6u, px0, px1, py0, py1, wx, wy) * scaleX;
    float dy3 = samplePlane(flowBuf, 7u, px0, px1, py0, py1, wx, wy) * scaleY;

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

    float m0 = samplePlane(maskBuf, 0u, px0, px1, py0, py1, wx, wy);
    float m1 = samplePlane(maskBuf, 1u, px0, px1, py0, py1, wx, wy);
    float m2 = samplePlane(maskBuf, 2u, px0, px1, py0, py1, wx, wy);
    float m3 = samplePlane(maskBuf, 3u, px0, px1, py0, py1, wx, wy);

    // Out-of-bounds tap logit suppression: shift softmax weight away from clamped edge taps
    // onto in-bounds taps instead of smearing dark border/vignette rows into the frame.
    float oob0 = oobDist(sx0, sy0);
    float oob1 = oobDist(sx1, sy1);
    float oob2 = oobDist(sx2, sy2);
    float oob3 = oobDist(sx3, sy3);
    m0 -= min(max(0.0f, oob0 - 0.5f) * 0.75f, 16.0f);
    m1 -= min(max(0.0f, oob1 - 0.5f) * 0.75f, 16.0f);
    m2 -= min(max(0.0f, oob2 - 0.5f) * 0.75f, 16.0f);
    m3 -= min(max(0.0f, oob3 - 0.5f) * 0.75f, 16.0f);

    float mMax = max(max(m0, m1), max(m2, m3));
    float e0 = exp(m0 - mMax);
    float e1 = exp(m1 - mMax);
    float e2 = exp(m2 - mMax);
    float e3 = exp(m3 - mMax);
    float invSum = 1.0f / (e0 + e1 + e2 + e3);

    float3 rgb = (c0 * e0 + c1 * e1 + c2 * e2 + c3 * e3) * invSum;

    // Outer-border soft envelope guard: suppresses wavy 30 Hz neural border dark-shadow dips
    // and bright halos within the outer margin while leaving interior and static pixels bit-exact.
    uint distEdge = min(min(ox, srcW - 1u - ox), min(oy, srcH - 1u - oy));
    uint margin = min(max(28u, min(srcW, srcH) / 48u), min(srcW, srcH) / 6u);
    if (distEdge < margin) {
        int r = max(2, int(margin / 8u));
        int xL = (ox >= uint(r + 2)) ? (int(ox) - r) : int(ox);
        int xR = (ox + uint(r + 2) < srcW) ? (int(ox) + r) : int(ox);
        int yU = (oy >= uint(r + 2)) ? (int(oy) - r) : int(oy);
        int yD = (oy + uint(r + 2) < srcH) ? (int(oy) + r) : int(oy);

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

        float rim0 = rimContam(sx0, sy0, fOx, fOy);
        float rim1 = rimContam(sx1, sy1, fOx, fOy);
        float rim2 = rimContam(sx2, sy2, fOx, fOy);
        float rim3 = rimContam(sx3, sy3, fOx, fOy);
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
        float localStatic = 1.0f - smoothstep(0.025f, 0.06f, max(diffC.r, max(diffC.g, diffC.b)));
        float symmetricWarpSupport = (1.0f - saturate(rimWeight * 4.0f))
            * (1.0f - saturate(sameDir * 2.0f))
            * (1.0f - saturate(warpDisagree * 2.0f))
            * smoothstep(0.10f, 0.25f, minSide)
            * smoothstep(2.0f, 6.0f, length(fPrev - fCurr));
        localStatic *= (1.0f - symmetricWarpSupport);

        float3 dip = max(envMin - rgb, 0.0f);
        float maxDip = max(dip.r, max(dip.g, dip.b));
        float severeDip = legitDisocc ? smoothstep(0.035f, 0.065f, maxDip) : 0.0f;

        float artifactRisk = max(max(rimWeight, sameDir), max(max(warpDisagree, badOneSided), max(localStatic, severeDip)));
        float borderWeight = (1.0f - smoothstep(float(margin) * 0.65f, float(margin), float(distEdge))) * artifactRisk;

        float slack = (1.5f / 255.0f) * (1.0f - saturate(rimWeight * 2.0f));
        float3 clamped = clamp(rgb, envMin - slack, envMax + slack);
        rgb = lerp(rgb, clamped, borderWeight);
    }

    outTex[uint2(ox, oy)] = float4(rgb, 1.0f);
}
