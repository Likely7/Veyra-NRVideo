// Near a figure: which of two generated pictures strays less from the original, the one made of
// the whole pictures or the one made without the figures. What is torn strays more.
//   STEP 0: both differences at 960x540    STEP 1: mean over 7 points across
//   STEP 2: mean over 7 points down, share of the second picture
Texture2D<float4> Original : register(t0);
Texture2D<float4> Whole : register(t1);
Texture2D<float4> Clean : register(t2);
Texture2D<float2> In : register(t3);
Texture2D<float> Near : register(t4);
SamplerState Linear : register(s1);
#if STEP == 2
RWTexture2D<unorm float> Out : register(u0);
#else
RWTexture2D<float2> Out : register(u0);
#endif

float luma(Texture2D<float4> t, float2 uv) {
    const float2 o = .25 / float2(960, 540); float3 c = 0;
    c += t.SampleLevel(Linear, uv + float2(-o.x, -o.y), 0).rgb; c += t.SampleLevel(Linear, uv + float2(o.x, -o.y), 0).rgb;
    c += t.SampleLevel(Linear, uv + float2(-o.x, o.y), 0).rgb; c += t.SampleLevel(Linear, uv + float2(o.x, o.y), 0).rgb;
    return dot(c, float3(.2126, .7152, .0722)) * 219 / 4;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (id.x >= 960 || id.y >= 540) return;
    const int2 p = int2(id.xy); const float2 uv = (p + .5) / float2(960, 540);
#if STEP == 0
    const float o = luma(Original, uv);
    Out[p] = float2(abs(luma(Whole, uv) - o), abs(luma(Clean, uv) - o));
#else
    float2 s = 0;
    for (int i = -3; i <= 3; ++i) s += In.Load(int3(clamp(p + (STEP == 1 ? int2(i, 0) : int2(0, i)), 0, int2(959, 539)), 0));
#if STEP == 1
    Out[p] = s / 7;
#else
    Out[p] = saturate((s.x / 7 - s.y / 7 - 2) / 6) * Near.SampleLevel(Linear, uv, 0);
#endif
#endif
}
