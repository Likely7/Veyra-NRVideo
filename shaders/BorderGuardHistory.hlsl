// SPDX-License-Identifier: GPL-3.0-or-later
// BorderGuardHistory: captures per-frame work-extent optical flow (current->previous,
// rescaled from baseFlow extent to work pixels) packed with nearest-mapped confidence
// for two-frame edge extrapolation.
Texture2D<float2> baseFlow : register(t0);
Texture2D<float> confTex : register(t1);
RWTexture2D<float4> borderFlow : register(u0);

cbuffer Constants : register(b0) {
    uint workW;
    uint workH;
    uint flowW;
    uint flowH;
    uint confW;
    uint confH;
    uint pad0;
    uint pad1;
};

[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (id.x >= workW || id.y >= workH) return;
    const uint2 flowAt = min(
        uint2((float2(id.xy) + 0.5) * float2(flowW, flowH) / float2(workW, workH)),
        uint2(flowW - 1u, flowH - 1u));
    const uint2 confAt = min(
        uint2((float2(id.xy) + 0.5) * float2(confW, confH) / float2(workW, workH)),
        uint2(confW - 1u, confH - 1u));
    float2 f = baseFlow.Load(int3(flowAt, 0)) * float2(workW, workH) / float2(flowW, flowH);
    float c = confTex.Load(int3(confAt, 0));
    if (!all(isfinite(f))) { f = float2(0.0, 0.0); c = 0.0; }
    if (!isfinite(c)) c = 0.0;
    borderFlow[id.xy] = float4(f, saturate(c), 1.0);
}
