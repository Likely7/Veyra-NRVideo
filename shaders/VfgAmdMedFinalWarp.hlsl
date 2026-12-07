// SPDX-License-Identifier: GPL-3.0-only
// VFG DirectML + HLSL Medium (FGX_Medium) final residual warp & 4-way softmax blend pass.
// Implements NVIDIA model_medium_warp_coarse_kernel:
//   - Bilinearly upsamples stage2_out (1/2-res) and stage1_out (1/4-res)
//   - Scales each stage's flows to output-pixel units and SUMS flows + SUMS logits
//   - 4-way softmax blends prevTex/currTex bilinearly (SDR RGBA8 & HDR10 RGB10A2)
//   - On a detected scene cut (cutFlags[parity] != 0) or reset, passes currTex through.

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

Texture2D<float4> prevTex     : register(t0);
Texture2D<float4> currTex     : register(t1);
#ifdef VEYRA_VFG_PACKED_FIELDS
Texture2D<float4> stage2Out   : register(t2);
Texture2D<float4> stage1Out   : register(t3);
#else
ByteAddressBuffer stage2Out   : register(t2); // [1, 12, padH/2, padW/2] FP16
ByteAddressBuffer stage1Out   : register(t3); // [1, 12, padH/4, padW/4] FP16
#endif
ByteAddressBuffer cutFlags    : register(t4);
RWTexture2D<float4> outTex    : register(u0);
SamplerState linearClamp      : register(s0);

#ifdef VEYRA_VFG_PACKED_FIELDS
// Each image holds three vertically stacked sets of four contiguous channels.
float samplePlane(Texture2D<float4> tex, uint planeIdx, uint bw, uint bh,
                  uint x0, uint x1, uint y0, uint y1, float wx, float wy)
{
    uint band = (planeIdx / 4u) * bh;
#ifdef VEYRA_VFG_SAMPLED_FIELDS
    float2 uv = float2((float(x0) + wx + 0.5f) / bw, (float(y0) + wy + 0.5f + band) / (3u * bh));
    return tex.SampleLevel(linearClamp, uv, 0)[planeIdx % 4u];
#else
    float4 top = lerp(tex.Load(int3(x0, band + y0, 0)), tex.Load(int3(x1, band + y0, 0)), wx);
    float4 bottom = lerp(tex.Load(int3(x0, band + y1, 0)), tex.Load(int3(x1, band + y1, 0)), wx);
    return lerp(top, bottom, wy)[planeIdx % 4u];
#endif
}
#else
float loadF16(ByteAddressBuffer buf, uint elemIdx)
{
    uint word = buf.Load((elemIdx >> 1u) << 2u);
    uint h = ((elemIdx & 1u) == 0u) ? (word & 0xFFFFu) : (word >> 16u);
    return f16tof32(h);
}

float samplePlane(ByteAddressBuffer buf, uint planeIdx, uint bw, uint bh,
                  uint x0, uint x1, uint y0, uint y1, float wx, float wy)
{
    uint base = planeIdx * bh * bw;
    uint r0 = base + y0 * bw + x0;
    uint r1 = base + y1 * bw + x0;
    float v00, v10, v01, v11;
    if (x1 == x0 + 1u) {
        if ((r0 & 1u) == 0u) {
            uint w0 = buf.Load(r0 * 2u);
            uint w1 = buf.Load(r1 * 2u);
            v00 = f16tof32(w0 & 0xFFFFu);
            v10 = f16tof32(w0 >> 16u);
            v01 = f16tof32(w1 & 0xFFFFu);
            v11 = f16tof32(w1 >> 16u);
        } else {
            uint2 w0 = buf.Load2((r0 - 1u) * 2u);
            uint2 w1 = buf.Load2((r1 - 1u) * 2u);
            v00 = f16tof32(w0.x >> 16u);
            v10 = f16tof32(w0.y & 0xFFFFu);
            v01 = f16tof32(w1.x >> 16u);
            v11 = f16tof32(w1.y & 0xFFFFu);
        }
    } else {
        v00 = loadF16(buf, r0);
        v10 = v00;
        v01 = loadF16(buf, r1);
        v11 = v01;
    }
    return lerp(lerp(v00, v10, wx), lerp(v01, v11, wx), wy);
}
#endif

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
void main(uint3 dtid : SV_DispatchThreadID)
{
    uint ox = dtid.x;
    uint oy = dtid.y;
    if (ox >= srcW || oy >= srcH) return;

    if (resetFlag != 0u || cutFlags.Load(parity * 8u) != 0u) {
        outTex[uint2(ox, oy)] = float4(currTex.Load(int3(ox, oy, 0)).rgb, 1.0f);
        return;
    }

    uint s1WUnpad = (flowW + 3u) >> 2u;
    uint s1HUnpad = (flowH + 3u) >> 2u;
    uint s2WUnpad = s1WUnpad << 1u;
    uint s2HUnpad = s1HUnpad << 1u;

    uint s1WPad = padW >> 2u;
    uint s1HPad = padH >> 2u;
    uint s2WPad = padW >> 1u;
    uint s2HPad = padH >> 1u;

    float xOffS2 = 0.5f * float(s2WPad - s2WUnpad);
    float yOffS2 = 0.5f * float(s2HPad - s2HUnpad);
    float xOffS1 = 0.5f * float(s1WPad - s1WUnpad);
    float yOffS1 = 0.5f * float(s1HPad - s1HUnpad);

    float invSrcW = 1.0f / float(srcW);
    float invSrcH = 1.0f / float(srcH);

    // Stage 2 (1/2-res) bilinear coordinates
    float x2 = clamp((float(ox) + 0.5f) * (float(s2WUnpad) * invSrcW) - 0.5f + xOffS2, 0.0f, float(s2WPad - 1u));
    float y2 = clamp((float(oy) + 0.5f) * (float(s2HUnpad) * invSrcH) - 0.5f + yOffS2, 0.0f, float(s2HPad - 1u));
    uint x20 = uint(floor(x2));
    uint y20 = uint(floor(y2));
    uint x21 = min(x20 + 1u, s2WPad - 1u);
    uint y21 = min(y20 + 1u, s2HPad - 1u);
    float wx2 = x2 - float(x20);
    float wy2 = y2 - float(y20);

    // Stage 1 (1/4-res) bilinear coordinates
    float x1 = clamp((float(ox) + 0.5f) * (float(s1WUnpad) * invSrcW) - 0.5f + xOffS1, 0.0f, float(s1WPad - 1u));
    float y1 = clamp((float(oy) + 0.5f) * (float(s1HUnpad) * invSrcH) - 0.5f + yOffS1, 0.0f, float(s1HPad - 1u));
    uint x10 = uint(floor(x1));
    uint y10 = uint(floor(y1));
    uint x11 = min(x10 + 1u, s1WPad - 1u);
    uint y11 = min(y10 + 1u, s1HPad - 1u);
    float wx1 = x1 - float(x10);
    float wy1 = y1 - float(y10);

    float scale2X = float(srcW) / float(s2WUnpad);
    float scale2Y = float(srcH) / float(s2HUnpad);
    float scale1X = float(srcW) / float(s1WUnpad);
    float scale1Y = float(srcH) / float(s1HUnpad);

    float dx0A = samplePlane(stage2Out, 0u, s2WPad, s2HPad, x20, x21, y20, y21, wx2, wy2) * scale2X
               + samplePlane(stage1Out, 0u, s1WPad, s1HPad, x10, x11, y10, y11, wx1, wy1) * scale1X;
    float dy0A = samplePlane(stage2Out, 1u, s2WPad, s2HPad, x20, x21, y20, y21, wx2, wy2) * scale2Y
               + samplePlane(stage1Out, 1u, s1WPad, s1HPad, x10, x11, y10, y11, wx1, wy1) * scale1Y;

    float dx1A = samplePlane(stage2Out, 2u, s2WPad, s2HPad, x20, x21, y20, y21, wx2, wy2) * scale2X
               + samplePlane(stage1Out, 2u, s1WPad, s1HPad, x10, x11, y10, y11, wx1, wy1) * scale1X;
    float dy1A = samplePlane(stage2Out, 3u, s2WPad, s2HPad, x20, x21, y20, y21, wx2, wy2) * scale2Y
               + samplePlane(stage1Out, 3u, s1WPad, s1HPad, x10, x11, y10, y11, wx1, wy1) * scale1Y;

    float dx0B = samplePlane(stage2Out, 4u, s2WPad, s2HPad, x20, x21, y20, y21, wx2, wy2) * scale2X
               + samplePlane(stage1Out, 4u, s1WPad, s1HPad, x10, x11, y10, y11, wx1, wy1) * scale1X;
    float dy0B = samplePlane(stage2Out, 5u, s2WPad, s2HPad, x20, x21, y20, y21, wx2, wy2) * scale2Y
               + samplePlane(stage1Out, 5u, s1WPad, s1HPad, x10, x11, y10, y11, wx1, wy1) * scale1Y;

    float dx1B = samplePlane(stage2Out, 6u, s2WPad, s2HPad, x20, x21, y20, y21, wx2, wy2) * scale2X
               + samplePlane(stage1Out, 6u, s1WPad, s1HPad, x10, x11, y10, y11, wx1, wy1) * scale1X;
    float dy1B = samplePlane(stage2Out, 7u, s2WPad, s2HPad, x20, x21, y20, y21, wx2, wy2) * scale2Y
               + samplePlane(stage1Out, 7u, s1WPad, s1HPad, x10, x11, y10, y11, wx1, wy1) * scale1Y;

    float l0A = samplePlane(stage2Out, 8u,  s2WPad, s2HPad, x20, x21, y20, y21, wx2, wy2)
              + samplePlane(stage1Out, 8u,  s1WPad, s1HPad, x10, x11, y10, y11, wx1, wy1);
    float l1A = samplePlane(stage2Out, 9u,  s2WPad, s2HPad, x20, x21, y20, y21, wx2, wy2)
              + samplePlane(stage1Out, 9u,  s1WPad, s1HPad, x10, x11, y10, y11, wx1, wy1);
    float l0B = samplePlane(stage2Out, 10u, s2WPad, s2HPad, x20, x21, y20, y21, wx2, wy2)
              + samplePlane(stage1Out, 10u, s1WPad, s1HPad, x10, x11, y10, y11, wx1, wy1);
    float l1B = samplePlane(stage2Out, 11u, s2WPad, s2HPad, x20, x21, y20, y21, wx2, wy2)
              + samplePlane(stage1Out, 11u, s1WPad, s1HPad, x10, x11, y10, y11, wx1, wy1);

    float fOx = float(ox);
    float fOy = float(oy);
    float sx0A = fOx + dx0A, sy0A = fOy + dy0A;
    float sx1A = fOx + dx1A, sy1A = fOy + dy1A;
    float sx0B = fOx + dx0B, sy0B = fOy + dy0B;
    float sx1B = fOx + dx1B, sy1B = fOy + dy1B;

    // Out-of-bounds + dark-rim tap logit suppression across the ENTIRE frame.
    float oob0A = oobDist(sx0A, sy0A);
    float oob1A = oobDist(sx1A, sy1A);
    float oob0B = oobDist(sx0B, sy0B);
    float oob1B = oobDist(sx1B, sy1B);
    float rim0A = rimContam(sx0A, sy0A, fOx, fOy);
    float rim1A = rimContam(sx1A, sy1A, fOx, fOy);
    float rim0B = rimContam(sx0B, sy0B, fOx, fOy);
    float rim1B = rimContam(sx1B, sy1B, fOx, fOy);
    l0A -= min(max(0.0f, oob0A - 0.5f) * 0.75f + max(0.0f, rim0A - oob0A) * 3.0f, 16.0f);
    l1A -= min(max(0.0f, oob1A - 0.5f) * 0.75f + max(0.0f, rim1A - oob1A) * 3.0f, 16.0f);
    l0B -= min(max(0.0f, oob0B - 0.5f) * 0.75f + max(0.0f, rim0B - oob0B) * 3.0f, 16.0f);
    l1B -= min(max(0.0f, oob1B - 0.5f) * 0.75f + max(0.0f, rim1B - oob1B) * 3.0f, 16.0f);

    float lMax = max(max(l0A, l1A), max(l0B, l1B));
    float w0A = exp(l0A - lMax);
    float w1A = exp(l1A - lMax);
    float w0B = exp(l0B - lMax);
    float w1B = exp(l1B - lMax);
    float invSum = 1.0f / (w0A + w1A + w0B + w1B);

    float cx = fOx + 0.5f;
    float cy = fOy + 0.5f;
    float3 c0A = prevTex.SampleLevel(linearClamp, float2((cx + dx0A) * invSrcW, (cy + dy0A) * invSrcH), 0.0f).rgb;
    float3 c1A = currTex.SampleLevel(linearClamp, float2((cx + dx1A) * invSrcW, (cy + dy1A) * invSrcH), 0.0f).rgb;
    float3 c0B = prevTex.SampleLevel(linearClamp, float2((cx + dx0B) * invSrcW, (cy + dy0B) * invSrcH), 0.0f).rgb;
    float3 c1B = currTex.SampleLevel(linearClamp, float2((cx + dx1B) * invSrcW, (cy + dy1B) * invSrcH), 0.0f).rgb;

    float3 rgb = (w0A * c0A + w1A * c1A + w0B * c0B + w1B * c1B) * invSum;

    // Outer-border soft envelope guard (120x108 px at 4K) with bilateral motion preservation.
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

        float rimWeight = (w0A * saturate(rim0A * 0.5f) + w1A * saturate(rim1A * 0.5f)
                         + w0B * saturate(rim0B * 0.5f) + w1B * saturate(rim1B * 0.5f)) * invSum;

        float wPrev = w0A + w0B;
        float wCurr = w1A + w1B;
        float minSide = min(wPrev, wCurr) * invSum;
        float2 fPrev = (wPrev > 1e-5f) ? (float2(dx0A, dy0A) * w0A + float2(dx0B, dy0B) * w0B) / wPrev : float2(0.0f, 0.0f);
        float2 fCurr = (wCurr > 1e-5f) ? (float2(dx1A, dy1A) * w1A + float2(dx1B, dy1B) * w1B) / wCurr : float2(0.0f, 0.0f);
        float3 prevRgb = (wPrev > 1e-5f) ? (c0A * w0A + c0B * w0B) / wPrev : pC;
        float3 currRgb = (wCurr > 1e-5f) ? (c1A * w1A + c1B * w1B) / wCurr : qC;

        bool prevOob = (oob0A > 0.5f || oob0B > 0.5f);
        bool currOob = (oob1A > 0.5f || oob1B > 0.5f);
        bool legitDisocc = (prevOob != currOob);

        float sameDir = saturate((dot(fPrev, fCurr) - 4.0f) * 0.125f) * saturate(minSide * 6.0f);
        float3 diffW = abs(prevRgb - currRgb);
        float warpDisagree = saturate((max(diffW.r, max(diffW.g, diffW.b)) - 0.025f) * 20.0f) * saturate(minSide * 10.0f);
        float badOneSided = (!legitDisocc) ? saturate((0.15f - minSide) * 10.0f) : 0.0f;
        float3 diffC = abs(pC - qC);
        float localStatic = (!legitDisocc || rimWeight > 0.05f)
            ? (1.0f - smoothstep(0.020f, 0.055f, max(diffC.r, max(diffC.g, diffC.b))))
            : 0.0f;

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
