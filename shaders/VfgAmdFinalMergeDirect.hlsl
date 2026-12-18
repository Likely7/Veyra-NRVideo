// SPDX-License-Identifier: GPL-3.0-only
// Direct High (FGXEMA32) full-resolution 4-way softmax warp & merge pass (SM 6.6).
// Samples b1Out (padH/2 x padW/2, * 2.0) and b0Out (padH/4 x padW/4, * 4.0) directly,
// eliminating 6 full-res DML Resample+Add dispatches and 12.5 MiB VRAM traffic per subframe!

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
    uint guardHud;
};

Texture2D<float4> prevTex  : register(t0);
Texture2D<float4> currTex  : register(t1);
ByteAddressBuffer b1Out    : register(t2); // [1, 12, padH/2, padW/2] FP16
ByteAddressBuffer b0Out    : register(t3); // [1, 12, padH/4, padW/4] FP16
ByteAddressBuffer cutFlags : register(t4);
RWTexture2D<float4> outTex : register(u0);
SamplerState linearClamp   : register(s0);
#include "VfgHudGuard.hlsli"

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

[WaveSize(32)]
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

    // Map output pixel -> padded full-res flow coordinate (align_corners=False / half_pixel)
    float fx = clamp((float(ox) + 0.5f) * (float(flowW) / float(srcW)) - 0.5f, 0.0f, float(flowW - 1u));
    float fy = clamp((float(oy) + 0.5f) * (float(flowH) / float(srcH)) - 0.5f, 0.0f, float(flowH - 1u));
    float px = fx + float(padL);
    float py = fy + float(padT);

    uint w2 = padW >> 1u;
    uint h2 = padH >> 1u;
    uint w4 = padW >> 2u;
    uint h4 = padH >> 2u;

    // b1Out (1/2-res) half_pixel coordinates
    float x2 = clamp((px + 0.5f) * 0.5f - 0.5f, 0.0f, float(w2 - 1u));
    float y2 = clamp((py + 0.5f) * 0.5f - 0.5f, 0.0f, float(h2 - 1u));
    uint x20 = uint(floor(x2));
    uint y20 = uint(floor(y2));
    uint x21 = min(x20 + 1u, w2 - 1u);
    uint y21 = min(y20 + 1u, h2 - 1u);
    float wx2 = x2 - float(x20);
    float wy2 = y2 - float(y20);

    // b0Out (1/4-res) half_pixel coordinates
    float x4 = clamp((px + 0.5f) * 0.25f - 0.5f, 0.0f, float(w4 - 1u));
    float y4 = clamp((py + 0.5f) * 0.25f - 0.5f, 0.0f, float(h4 - 1u));
    uint x40 = uint(floor(x4));
    uint y40 = uint(floor(y4));
    uint x41 = min(x40 + 1u, w4 - 1u);
    uint y41 = min(y40 + 1u, h4 - 1u);
    float wx4 = x4 - float(x40);
    float wy4 = y4 - float(y40);

    float scaleX = float(srcW) / float(flowW);
    float scaleY = float(srcH) / float(flowH);
    float s2X = 2.0f * scaleX, s2Y = 2.0f * scaleY;
    float s4X = 4.0f * scaleX, s4Y = 4.0f * scaleY;

    float dx0 = samplePlane(b1Out, 0u, w2, h2, x20, x21, y20, y21, wx2, wy2) * s2X
              + samplePlane(b0Out, 0u, w4, h4, x40, x41, y40, y41, wx4, wy4) * s4X;
    float dy0 = samplePlane(b1Out, 1u, w2, h2, x20, x21, y20, y21, wx2, wy2) * s2Y
              + samplePlane(b0Out, 1u, w4, h4, x40, x41, y40, y41, wx4, wy4) * s4Y;
    float dx1 = samplePlane(b1Out, 2u, w2, h2, x20, x21, y20, y21, wx2, wy2) * s2X
              + samplePlane(b0Out, 2u, w4, h4, x40, x41, y40, y41, wx4, wy4) * s4X;
    float dy1 = samplePlane(b1Out, 3u, w2, h2, x20, x21, y20, y21, wx2, wy2) * s2Y
              + samplePlane(b0Out, 3u, w4, h4, x40, x41, y40, y41, wx4, wy4) * s4Y;
    float dx2 = samplePlane(b1Out, 4u, w2, h2, x20, x21, y20, y21, wx2, wy2) * s2X
              + samplePlane(b0Out, 4u, w4, h4, x40, x41, y40, y41, wx4, wy4) * s4X;
    float dy2 = samplePlane(b1Out, 5u, w2, h2, x20, x21, y20, y21, wx2, wy2) * s2Y
              + samplePlane(b0Out, 5u, w4, h4, x40, x41, y40, y41, wx4, wy4) * s4Y;
    float dx3 = samplePlane(b1Out, 6u, w2, h2, x20, x21, y20, y21, wx2, wy2) * s2X
              + samplePlane(b0Out, 6u, w4, h4, x40, x41, y40, y41, wx4, wy4) * s4X;
    float dy3 = samplePlane(b1Out, 7u, w2, h2, x20, x21, y20, y21, wx2, wy2) * s2Y
              + samplePlane(b0Out, 7u, w4, h4, x40, x41, y40, y41, wx4, wy4) * s4Y;

    float fOx = float(ox);
    float fOy = float(oy);
    float2 uv0 = makeWarpUv(fOx, fOy, dx0, dy0);
    float2 uv1 = makeWarpUv(fOx, fOy, dx1, dy1);
    float2 uv2 = makeWarpUv(fOx, fOy, dx2, dy2);
    float2 uv3 = makeWarpUv(fOx, fOy, dx3, dy3);
    float3 c0 = prevTex.SampleLevel(linearClamp, uv0, 0.0f).rgb;
    float3 c1 = currTex.SampleLevel(linearClamp, uv1, 0.0f).rgb;
    float3 c2 = prevTex.SampleLevel(linearClamp, uv2, 0.0f).rgb;
    float3 c3 = currTex.SampleLevel(linearClamp, uv3, 0.0f).rgb;

    float m0 = samplePlane(b1Out, 8u,  w2, h2, x20, x21, y20, y21, wx2, wy2)
             + samplePlane(b0Out, 8u,  w4, h4, x40, x41, y40, y41, wx4, wy4);
    float m1 = samplePlane(b1Out, 9u,  w2, h2, x20, x21, y20, y21, wx2, wy2)
             + samplePlane(b0Out, 9u,  w4, h4, x40, x41, y40, y41, wx4, wy4);
    float m2 = samplePlane(b1Out, 10u, w2, h2, x20, x21, y20, y21, wx2, wy2)
             + samplePlane(b0Out, 10u, w4, h4, x40, x41, y40, y41, wx4, wy4);
    float m3 = samplePlane(b1Out, 11u, w2, h2, x20, x21, y20, y21, wx2, wy2)
             + samplePlane(b0Out, 11u, w4, h4, x40, x41, y40, y41, wx4, wy4);

    float mMax = max(max(m0, m1), max(m2, m3));
    float e0 = exp(m0 - mMax);
    float e1 = exp(m1 - mMax);
    float e2 = exp(m2 - mMax);
    float e3 = exp(m3 - mMax);
    float invSum = rcp(e0 + e1 + e2 + e3);

    float3 rgb = (c0 * e0 + c1 * e1 + c2 * e2 + c3 * e3) * invSum;
    [branch] if (guardHud)
        rgb = guardHudWarp(float2(fOx,fOy),rgb,float4(e0,e1,e2,e3),uv0,uv1,uv2,uv3,c0,c1,c2,c3);
    outTex[uint2(ox, oy)] = float4(rgb, 1.0f);
}
