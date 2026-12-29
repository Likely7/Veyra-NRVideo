// One finished picture: every point comes from the picture of its class, the borders between
// classes are softened over one point of the 960x540 map (as in the offline version).
cbuffer Params : register(b0) { uint w, h, useClean; };
Texture2D<float4> Pictures[7] : register(t0);          // per class; 0 is the original picture
Texture2D<uint> Classes : register(t7);
Texture2D<float4> Clean : register(t8);                // class 1 without the figures that keep the original
Texture2D<float> CleanShare : register(t9);
SamplerState Linear : register(s1);
RWTexture2D<float4> Out : register(u0);

float4 pick(uint k, int2 p, float share) {
    float4 c;
    switch (k) {
        case 1: c = Pictures[1].Load(int3(p, 0)); if (share > .002) c = lerp(c, Clean.Load(int3(p, 0)), share); return c;
        case 2: return Pictures[2].Load(int3(p, 0));
        case 3: return Pictures[3].Load(int3(p, 0));
        case 4: return Pictures[4].Load(int3(p, 0));
        case 5: return Pictures[5].Load(int3(p, 0));
        case 6: return Pictures[6].Load(int3(p, 0));
        default: return Pictures[0].Load(int3(p, 0));
    }
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (id.x >= w || id.y >= h) return;
    const int2 p = int2(id.xy);
    const float2 uv = (p + .5) / float2(w, h), at = uv * float2(960, 540) - .5;
    const int2 a = int2(floor(at)); const float2 f = at - a;
    const uint k00 = Classes.Load(int3(clamp(a, 0, int2(959, 539)), 0)), k10 = Classes.Load(int3(clamp(a + int2(1, 0), 0, int2(959, 539)), 0));
    const uint k01 = Classes.Load(int3(clamp(a + int2(0, 1), 0, int2(959, 539)), 0)), k11 = Classes.Load(int3(clamp(a + int2(1, 1), 0, int2(959, 539)), 0));
    float share = 0;
    if (useClean) for (int i = 0; i < 4; ++i) share += .25 * CleanShare.SampleLevel(Linear, uv + (float2(i & 1, i >> 1) - .5) / float2(960, 540), 0);
    if (k00 == k10 && k00 == k01 && k00 == k11) { Out[p] = pick(k00, p, share); return; }
    Out[p] = pick(k00, p, share) * (1 - f.x) * (1 - f.y) + pick(k10, p, share) * f.x * (1 - f.y) +
             pick(k01, p, share) * (1 - f.x) * f.y + pick(k11, p, share) * f.x * f.y;
}
