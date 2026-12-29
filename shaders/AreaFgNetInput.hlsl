// Area network input, 960x544: brightness of pictures n-3 .. n+3, their changes, colour of n and n+1.
Texture2D<float> Y[7] : register(t0);
Texture2D<float4> C0 : register(t7);
Texture2D<float4> C1 : register(t8);
RWTexture2DArray<float4> Out : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    const int2 p = int2(id.x, clamp(int(id.y) - 2, 0, 539));
    float y[7];
    [unroll] for (uint i = 0; i < 7; ++i) y[i] = Y[i].Load(int3(p, 0));
    const float2 a = C0.Load(int3(p / 2, 0)).gb - .5, b = C1.Load(int3(p / 2, 0)).gb - .5;
    Out[uint3(id.xy, 0)] = float4(y[0], y[1], y[2], y[3]) - .5;
    Out[uint3(id.xy, 1)] = float4(y[4] - .5, y[5] - .5, y[6] - .5, 4 * (y[1] - y[0]));
    Out[uint3(id.xy, 2)] = 4 * float4(y[2] - y[1], y[3] - y[2], y[4] - y[3], y[5] - y[4]);
    Out[uint3(id.xy, 3)] = float4(4 * (y[6] - y[5]), a, b.x);
    Out[uint3(id.xy, 4)] = float4(b.y, 0, 0, 0);
}
