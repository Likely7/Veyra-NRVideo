// The picture without the drawn figures that keep the original: what the pictures before and
// after show at that place, else (FILL) the colours around. A frame generator that gets this
// picture cannot tear pieces of a figure into what slides past it.
//   FINAL 0: 960x540, colour * share known, share known
//   FINAL 1: full size, holes that are left take the filled small picture
cbuffer Params : register(b0) { uint w, h, before, after, before2; };     // which neighbours may be used
Texture2D<float4> Pictures[4] : register(t0);                    // this one, before, after, two before
Texture2D<float> Holes[4] : register(t4);
Texture2D<float4> Filled : register(t8);
SamplerState Linear : register(s1);
RWTexture2D<float4> Out : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (id.x >= w || id.y >= h) return;
    const float2 uv = (id.xy + .5) / float2(w, h);
    float left = saturate(2 * Holes[0].SampleLevel(Linear, uv, 0));
    float4 c = Pictures[0].SampleLevel(Linear, uv, 0);
    if (left > 0) {
        float3 sum = c.rgb * (1 - left);
        if (before) { const float f = left * (1 - saturate(2 * Holes[1].SampleLevel(Linear, uv, 0))); sum += f * Pictures[1].SampleLevel(Linear, uv, 0).rgb; left -= f; }
        if (after) { const float f = left * (1 - saturate(2 * Holes[2].SampleLevel(Linear, uv, 0))); sum += f * Pictures[2].SampleLevel(Linear, uv, 0).rgb; left -= f; }
        if (before2) { const float f = left * (1 - saturate(2 * Holes[3].SampleLevel(Linear, uv, 0))); sum += f * Pictures[3].SampleLevel(Linear, uv, 0).rgb; left -= f; }
        c.rgb = sum;
    }
#if FINAL
    if (left > 0) c.rgb += left * Filled.SampleLevel(Linear, uv, 0).rgb;
    Out[id.xy] = float4(c.rgb, 1);
#else
    Out[id.xy] = float4(c.rgb, 1 - left);
#endif
}
