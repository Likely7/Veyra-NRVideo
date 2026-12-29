// What is left of the change between two small pictures when every place may come from a little
// further away (all shifts within a circle of RADIUS), the worse of both directions.
// RING unset: brightness and colour, shares of the change; RGB set: plain colour difference.
#ifndef RADIUS
#define RADIUS 9
#define BOX 3                  // half width of the averaged square
#endif
#define TILE 24
#define PAD (TILE + 2 * BOX)
cbuffer Params : register(b0) { int w, h; };
Texture2D<float4> A : register(t0);
Texture2D<float4> B : register(t1);
RWTexture2D<float4> Out : register(u0);
groupshared float2 g_d[PAD * PAD];
groupshared float2 g_r[TILE * PAD];
groupshared float2 g_best[2][TILE * TILE];
groupshared float2 g_change[TILE * TILE];

float2 part(float3 x) { x = abs(x) * 255; return float2(x.x, x.x + x.y + x.z); }

[numthreads(TILE, TILE, 1)]
void main(uint3 group : SV_GroupID, uint3 t : SV_GroupThreadID, uint3 id : SV_DispatchThreadID) {
    const int2 base = int2(group.xy) * TILE - BOX, size = int2(w, h);
    const uint me = t.y * TILE + t.x;
    g_best[0][me] = 1e9; g_best[1][me] = 1e9; g_change[me] = 0;
    // Direction 2 is the unmoved difference; 0 and 1 search.
    for (int direction = 2; direction >= 0; --direction)
        for (int y = -RADIUS; y <= RADIUS; ++y) for (int x = -RADIUS; x <= RADIUS; ++x) {
            if (y * y + x * x > RADIUS * RADIUS || (direction == 2 && (x || y))) continue;
            GroupMemoryBarrierWithGroupSync();
            // PAD x PAD differences by TILE x TILE threads.
            for (uint k = me; k < PAD * PAD; k += TILE * TILE) {
                const int2 p = clamp(base + int2(k % PAD, k / PAD), 0, size - 1), q = clamp(p + int2(x, y), 0, size - 1);
                g_d[k] = direction == 1 ? part(A.Load(int3(p, 0)).rgb - B.Load(int3(q, 0)).rgb) : part(B.Load(int3(p, 0)).rgb - A.Load(int3(q, 0)).rgb);
            }
            GroupMemoryBarrierWithGroupSync();
            for (uint n = me; n < TILE * PAD; n += TILE * TILE) {
                float2 s = 0; const uint at = (n / TILE) * PAD + n % TILE;
                [unroll] for (uint i = 0; i <= 2 * BOX; ++i) s += g_d[at + i];
                g_r[n] = s;
            }
            GroupMemoryBarrierWithGroupSync();
            float2 s = 0;
            [unroll] for (uint i = 0; i <= 2 * BOX; ++i) s += g_r[me + i * TILE];
            s /= (2 * BOX + 1) * (2 * BOX + 1);
            if (direction == 2) g_change[me] = s; else g_best[direction][me] = min(g_best[direction][me], s);
        }
    if (int(id.x) >= w || int(id.y) >= h) return;
    const float2 r = max(g_best[0][me], g_best[1][me]), d = g_change[me];
#ifdef RGB
    Out[id.xy] = float4(r.y / 3, d.y / 3, 0, 0);
#else
    Out[id.xy] = round(saturate(float4(100 * r / max(d, 1), 4 * d) / 255) * 255) / 255;       // leftover in percent (brightness, all), change x 4
#endif
}
