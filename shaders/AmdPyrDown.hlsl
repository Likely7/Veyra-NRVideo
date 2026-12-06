// Veyra-AMD flow pyramid: 2x2 box downsample of a luma pair (next pyramid level).
Texture2D<float> previousIn : register(t0);
Texture2D<float> currentIn : register(t1);
RWTexture2D<float> previousOut : register(u0);
RWTexture2D<float> currentOut : register(u1);

cbuffer Constants : register(b0)
{
    uint outW;
    uint outH;
    uint pad0, pad1, pad2, pad3, pad4, pad5;
};

[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= outW || id.y >= outH) return;
    const uint2 p = id.xy * 2;
    previousOut[id.xy] = 0.25 * (previousIn[p] + previousIn[p + uint2(1, 0)] + previousIn[p + uint2(0, 1)] + previousIn[p + uint2(1, 1)]);
    currentOut[id.xy] = 0.25 * (currentIn[p] + currentIn[p + uint2(1, 0)] + currentIn[p + uint2(0, 1)] + currentIn[p + uint2(1, 1)]);
}
