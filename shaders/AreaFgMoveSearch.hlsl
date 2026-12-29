// How well a region (8 x 5 of them, 60x54 points on every 2nd one) is explained by one shift:
// column = shift number (33 x 33, up to 16 points each way), row = region.
Texture2D<float> P : register(t0);
Texture2D<float> Q : register(t1);
Texture2D<uint> Mask : register(t2);
RWTexture2D<float> Error : register(u0);
[numthreads(33, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (id.x >= 1089 || id.y >= 40) return;
    const int2 s = int2(id.x % 33, id.x / 33) - 16, base = int2(id.y % 8, id.y / 8) * int2(60, 54);
    float e = 0;
    for (int y = 0; y < 54; ++y) for (int x = 0; x < 60; ++x) {
        const int2 m = base + int2(x, y);
        if (!Mask.Load(int3(m, 0))) continue;
        const int2 p = m * 2;
        e += min(abs(Q.Load(int3(p, 0)) - P.Load(int3(clamp(p - s, 0, int2(959, 539)), 0))) * 255 * 255 / 219, 40);
    }
    Error[id.xy] = e;
}
