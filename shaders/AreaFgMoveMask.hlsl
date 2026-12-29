// The points a sliding movement is measured on: every 2nd point that slides and changes.
Texture2D<float> P : register(t0);
Texture2D<float> Q : register(t1);
Texture2D<uint> Answer : register(t2);
RWTexture2D<uint> Mask : register(u0);
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    const int2 p = int2(id.xy) * 2;
    float s = 0;
    [unroll] for (int y = -3; y <= 3; ++y) [unroll] for (int x = -3; x <= 3; ++x) {
        const int3 q = int3(clamp(p + int2(x, y), 0, int2(959, 539)), 0);
        s += abs(Q.Load(q) - P.Load(q));
    }
    Mask[id.xy] = Answer.Load(int3(p, 0)) == 1 && s / 49 * 255 * 255 / 219 > 6;
}
