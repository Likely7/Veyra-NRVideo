// SPDX-License-Identifier: GPL-3.0-only
// From elefterian's Veyra AMD issue #391 object-8 patch, 32bd05cbbfbe2454e6bc5a488d5e147394e0d90e.
// Veyra-AMD, XeSS depth experiment (VEYRA_AMD_XESS_LOWMV / VEYRA_AMD_XESS_DEPTH_OBJ): the depth XeSS-FG gets,
// at the size of its motion texture. 0.9 everywhere, and nearer (smaller is closer by default) on the exact
// object blocks of the thin-part growth (block mask > 0.9; 0.75 marks only the ring next to the object):
// 0.9 - 0.8 x smoothstep(0.45, 0.75, C) with the object confidence C of the thin grow memory (flat 0.9 while
// C < 0.45), or 0.1 without the confidence.
// The presented frame is assumed to show the work frame unzoomed (the normal full-screen view).
Texture2D<float> objectMask : register(t0);    // per 8x8 flow block, or a null view
Texture2D<float4> conf : register(t1);          // [0].x = C, or a null view (confOn 0)
RWTexture2D<float> depthOut : register(u0);

cbuffer Constants : register(b0)
{
    float outW, outH, gridW, gridH;
    float flowW, flowH, maskOn, confOn;
};

[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= uint(outW) || id.y >= uint(outH)) return;
    float d = 0.9;
    if (maskOn > 0.5)
    {
        const float2 uv = (float2(id.xy) + 0.5) / float2(outW, outH);
        const uint2 b = min(uint2(uv * float2(flowW, flowH) / 8.0), uint2(gridW - 1, gridH - 1));
        const float wd = confOn > 0.5 ? smoothstep(0.45, 0.75, saturate(conf.Load(int3(0, 0, 0)).x)) : 1.0;
        if (objectMask[b] > 0.9) d = 0.9 - 0.8 * wd;
    }
    depthOut[id.xy] = d;
}
