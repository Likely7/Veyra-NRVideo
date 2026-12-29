// The best shift of every region, refined to a quarter of a point.
Texture2D<float> P : register(t0);
Texture2D<float> Q : register(t1);
Texture2D<uint> Mask : register(t2);
Texture2D<float> Error : register(t3);
RWTexture2D<float4> Out : register(u0);              // down, right, share of the change that is left, points
SamplerState Linear : register(s1);
[numthreads(8, 5, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    const uint region = id.y * 8 + id.x; const int2 base = int2(id.xy) * int2(60, 54);
    uint best = 0; float e = 1e9;
    for (uint i = 0; i < 1089; ++i) { const float v = Error.Load(int3(i, region, 0)); if (v < e - 1e-6) { e = v; best = i; } }
    const float e0 = Error.Load(int3(16 * 33 + 16, region, 0));
    float2 s = float2(int2(best % 33, best / 33) - 16);
    float count = 0;
    for (float step = .5; step > .2; step *= .5) {
        float v[9] = { 0, 0, 0, 0, 0, 0, 0, 0, 0 }; count = 0;
        for (int y = 0; y < 54; ++y) for (int x = 0; x < 60; ++x) {
            const int2 m = base + int2(x, y);
            if (!Mask.Load(int3(m, 0))) continue;
            const float q = Q.Load(int3(m * 2, 0)); ++count;
            [unroll] for (uint k = 0; k < 9; ++k) if (k != 4) {
                const float2 at = m * 2 - s - step * (float2(k % 3, k / 3) - 1);
                v[k] += min(abs(q - P.SampleLevel(Linear, (at + .5) / float2(960, 540), 0)) * 255 * 255 / 219, 40);
            }
        }
        const float2 centre = s;
        for (uint k = 0; k < 9; ++k) if (k != 4 && v[k] < e - 1e-3) { e = v[k]; s = centre + step * (float2(k % 3, k / 3) - 1); }
    }
    Out[id.xy] = float4(s.y, s.x, e / max(e0, 1e-6), count);
}
