// From the network's 7 values to one answer per point. STEP 0: shares (softmax); 1, 2: 9x9 average,
// across and down; 3: together with the answer of the picture before, whose place in the hold went on by one.
cbuffer Params : register(b0) { float sure, stay; uint first; };
Texture2DArray<float4> In : register(t0);
RWTexture2DArray<float4> Out : register(u0);
#if STEP == 3
Texture2DArray<float4> Before : register(t1);
RWTexture2D<uint> Answer : register(u1);
#endif

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    const int2 p = int2(id.xy);
#if STEP == 0
    const float4 a = In.Load(int4(p, 0, 0)); float4 b = In.Load(int4(p, 1, 0)); b.w = -1e4;
    const float4 m4 = max(a, b); const float m = max(max(m4.x, m4.y), max(m4.z, m4.w));
    const float4 x = exp(a - m); float4 y = exp(b - m); y.w = 0;
    const float s = dot(x, 1) + dot(y, 1);
    Out[uint3(p, 0)] = x / s; Out[uint3(p, 1)] = y / s;
#elif STEP == 1 || STEP == 2
    float4 a = 0, b = 0;
    [unroll] for (int i = -4; i <= 4; ++i) {          // outside the picture counts as nothing
        const int2 q = STEP == 1 ? p + int2(i, 0) : p + int2(0, i);
        a += In.Load(int4(q, 0, 0)); b += In.Load(int4(q, 1, 0));
    }
    Out[uint3(p, 0)] = a / 9; Out[uint3(p, 1)] = b / 9;
#else
    float4 a = In.Load(int4(p, 0, 0)), b = In.Load(int4(p, 1, 0));
    if (!first) {
        const float4 u = Before.Load(int4(p, 0, 0)), v = Before.Load(int4(p, 1, 0));
        a = max(a, 1e-4) * (stay * float4(u.x, u.y, u.w, u.z) + (1 - stay) / 7);
        b.xyz = max(b.xyz, 1e-4) * (stay * float3(v.z, v.x, v.y) + (1 - stay) / 7); b.w = 0;
        const float s = dot(a, 1) + dot(b, 1); a /= s; b /= s;
    }
    Out[uint3(p, 0)] = a; Out[uint3(p, 1)] = b;
    if (p.y < 2 || p.y >= 542) return;
    uint k = 0;
    if (1 - a.x > sure) {
        const float v[6] = { a.y, a.z, a.w, b.x, b.y, b.z }; k = 1;
        [unroll] for (uint i = 1; i < 6; ++i) if (v[i] > v[k - 1]) k = i + 1;
    }
    Answer[p - int2(0, 2)] = k;
#endif
}
