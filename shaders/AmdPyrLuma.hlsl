// Veyra-AMD flow pyramid: half-resolution luma (0..255, Rec.601, 2x2 box) of the
// optical-flow input pair. Level 1 of the pyramid used by AmdPhaseFft / AmdWinSearch / AmdFlowFinal.
Texture2D<float4> previousColor : register(t0);
Texture2D<float4> currentColor : register(t1);
RWTexture2D<float> previousHalf : register(u0);
RWTexture2D<float> currentHalf : register(u1);

cbuffer Constants : register(b0)
{
    uint outW;
    uint outH;
    uint pad0, pad1, pad2, pad3, pad4, pad5;
};

float luma(Texture2D<float4> t, uint2 p)
{
    return dot(t[p].rgb, float3(0.299, 0.587, 0.114)) * 255.0;
}

[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= outW || id.y >= outH) return;
    const uint2 p = id.xy * 2;
    previousHalf[id.xy] = 0.25 * (luma(previousColor, p) + luma(previousColor, p + uint2(1, 0)) + luma(previousColor, p + uint2(0, 1)) + luma(previousColor, p + uint2(1, 1)));
    currentHalf[id.xy] = 0.25 * (luma(currentColor, p) + luma(currentColor, p + uint2(1, 0)) + luma(currentColor, p + uint2(0, 1)) + luma(currentColor, p + uint2(1, 1)));
}
