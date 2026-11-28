// SPDX-License-Identifier: GPL-3.0-or-later
// BorderGuardHistory: captures per-frame flow-extent optical flow (current->previous,
// rescaled from baseFlow units to work pixels) packed with nearest-mapped confidence
// for two-frame edge extrapolation. Stored at flow extent (histW x histH) to cut VRAM
// and bandwidth by up to 16x while staying bit-exact under nearest work->flow lookup.
Texture2D<float2> baseFlow : register(t0);
Texture2D<float> confTex : register(t1);
RWTexture2D<float4> borderFlow : register(u0);

cbuffer Constants : register(b0) {
    uint histW;
    uint histH;
    uint baseW;
    uint baseH;
    uint confW;
    uint confH;
    uint workW;
    uint workH;
};

[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (id.x >= histW || id.y >= histH) return;
    const uint2 baseAt = (baseW == histW && baseH == histH) ? id.xy : min(
        uint2((float2(id.xy) + 0.5) * float2(baseW, baseH) / float2(histW, histH)),
        uint2(baseW - 1u, baseH - 1u));
    const uint2 confAt = (confW == histW && confH == histH) ? id.xy : min(
        uint2((float2(id.xy) + 0.5) * float2(confW, confH) / float2(histW, histH)),
        uint2(confW - 1u, confH - 1u));
    float2 f = baseFlow.Load(int3(baseAt, 0)) * float2(workW, workH) / float2(baseW, baseH);
    float c = confTex.Load(int3(confAt, 0));
    if (!all(isfinite(f))) { f = float2(0.0, 0.0); c = 0.0; }
    if (!isfinite(c)) c = 0.0;
    borderFlow[id.xy] = float4(f, saturate(c), 1.0);
}
