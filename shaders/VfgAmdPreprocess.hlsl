// SPDX-License-Identifier: GPL-3.0-only
// AMD VFG DirectML preprocess pass (AMD-only 0x1002; never used on NVIDIA).
// Bilinearly resizes prevTex and currTex to (flowW, flowH) with edge-clamp
// padding to (padW, padH) and writes packed FP16 NCHW [2, 3, padH, padW].

cbuffer Params : register(b0)
{
    uint flowW;
    uint flowH;
    uint padW;
    uint padH;
    uint padL;
    uint padT;
};

Texture2D<float4> prevTex : register(t0);
Texture2D<float4> currTex : register(t1);
RWByteAddressBuffer imgsPad : register(u0);
SamplerState linearClamp : register(s0);

[numthreads(16, 16, 1)]
void main(uint3 dtid : SV_DispatchThreadID)
{
    uint px0 = dtid.x * 2u;
    uint py  = dtid.y;
    uint f   = dtid.z;
    if (px0 >= padW || py >= padH || f >= 2u) return;

    int fx0 = clamp(int(px0)      - int(padL), 0, int(flowW) - 1);
    int fx1 = clamp(int(px0 + 1u) - int(padL), 0, int(flowW) - 1);
    int fy  = clamp(int(py)       - int(padT), 0, int(flowH) - 1);

    float invW = 1.0f / float(flowW);
    float invH = 1.0f / float(flowH);
    float2 uv0 = float2((float(fx0) + 0.5f) * invW, (float(fy) + 0.5f) * invH);
    float2 uv1 = float2((float(fx1) + 0.5f) * invW, (float(fy) + 0.5f) * invH);

    float3 rgb0 = (f == 0u) ? prevTex.SampleLevel(linearClamp, uv0, 0.0f).rgb
                            : currTex.SampleLevel(linearClamp, uv0, 0.0f).rgb;
    float3 rgb1 = (f == 0u) ? prevTex.SampleLevel(linearClamp, uv1, 0.0f).rgb
                            : currTex.SampleLevel(linearClamp, uv1, 0.0f).rgb;

    uint planeStride = padH * padW;
    uint frameBase   = f * 3u * planeStride;
    uint rowOff      = py * padW + px0;

    uint rPack = f32tof16(rgb0.r) | (f32tof16(rgb1.r) << 16u);
    uint gPack = f32tof16(rgb0.g) | (f32tof16(rgb1.g) << 16u);
    uint bPack = f32tof16(rgb0.b) | (f32tof16(rgb1.b) << 16u);

    imgsPad.Store((frameBase + 0u * planeStride + rowOff) * 2u, rPack);
    imgsPad.Store((frameBase + 1u * planeStride + rowOff) * 2u, gPack);
    imgsPad.Store((frameBase + 2u * planeStride + rowOff) * 2u, bPack);
}
