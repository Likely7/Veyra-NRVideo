// Holes get the colours around them, coarse to fine.
//   UP 0: half the size, mean of what is known      UP 1: what is known, else the coarser picture
cbuffer Params : register(b0) { uint w, h; };
Texture2D<float4> In : register(t0);
Texture2D<float4> Coarse : register(t1);
SamplerState Linear : register(s1);
RWTexture2D<float4> Out : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (id.x >= w || id.y >= h) return;
#if UP
    const float4 c = In.Load(int3(id.xy, 0));
    Out[id.xy] = c.a >= 1 ? c : float4(c.rgb + (1 - c.a) * Coarse.SampleLevel(Linear, (id.xy + .5) / float2(w, h), 0).rgb, 1);
#else
    const int2 p = int2(id.xy) * 2;
    const float4 s = In.Load(int3(p, 0)) + In.Load(int3(p + int2(1, 0), 0)) + In.Load(int3(p + int2(0, 1), 0)) + In.Load(int3(p + int2(1, 1), 0));
    Out[id.xy] = s.a > .004 ? float4(s.rgb / s.a, 1) : float4(0, 0, 0, 0);
#endif
}
