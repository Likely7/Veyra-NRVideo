// Pieces of a filled figure that look like nothing in the drawings around it. For every marked
// point: is there, within RADIUS points, a place in one of the pictures that looks like it?
// Works on the 480x270 pictures; colours are video range, the comparison is in red, green, blue.
// FINISHED: the picture as it is shown (Made[0]), where areas of different rhythm meet; Where = the classes, 960x540.
// There a sliding area gets a second chance: fine letters that moved by a part of a point look like nothing
// at this size, but every colour lies between those beside its place in a drawing.
#define RADIUS 7
cbuffer Params : register(b0) { uint look, gaps; float limit; };     // bit i: Around[i] is of the same shot; bit g: Made[g - 1] is there
Texture2D<float4> Made[3] : register(t0);                       // the picture in the middle of the step, per gap
Texture2D<uint> Where : register(t3);                           // gap to look at, 0 nothing
Texture2D<float4> Around[6] : register(t4);
RWTexture2D<uint> Out : register(u0);

float3 made(uint gap, int2 p) {
    switch (gap) { case 1: return Made[0].Load(int3(p, 0)).rgb; case 2: return Made[1].Load(int3(p, 0)).rgb; default: return Made[2].Load(int3(p, 0)).rgb; }
}
float3 around(uint i, int2 p) {
    switch (i) {
        case 0: return Around[0].Load(int3(p, 0)).rgb; case 1: return Around[1].Load(int3(p, 0)).rgb; case 2: return Around[2].Load(int3(p, 0)).rgb;
        case 3: return Around[3].Load(int3(p, 0)).rgb; case 4: return Around[4].Load(int3(p, 0)).rgb; default: return Around[5].Load(int3(p, 0)).rgb;
    }
}

#if FINISHED
float3 rgb(float3 c) {
    const float l = c.x * 255 / 219 * 255, b = c.y * 255 / 224 * 255, r = c.z * 255 / 224 * 255;
    return float3(l + 1.5748 * r, l - .1873 * b - .4681 * r, l + 1.8556 * b);
}
bool between(float3 here[9], uint i, int2 p, int2 size) {
    float sum = 0;
    for (int k = 0; k < 9 && sum <= 9 * 4; ++k) {
        const float3 c = rgb(here[k]); float3 low = 1e9, high = -1e9;
        for (int n = 0; n < 9; ++n) {
            const float3 v = rgb(around(i, clamp(p + int2(k % 3, k / 3) + int2(n % 3, n / 3) - 2, 0, size - 1)));
            low = min(low, v); high = max(high, v);
        }
        const float3 d = max(max(low - c, c - high), 0); sum += max(d.x, max(d.y, d.z));
    }
    return sum <= 9 * 4;
}
#endif

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    const int2 size = int2(480, 270), p = int2(id.xy);
    if (any(p >= size)) return;
    Out[p] = 0;
#if FINISHED
    uint gap = 0; const uint own = Where.Load(int3(2 * p, 0));
    for (int n = 0; n < 9; ++n) gap |= Where.Load(int3(clamp(2 * p + 8 * (int2(n % 3, n / 3) - 1), 0, int2(959, 539)), 0)) != own ? 1 : 0;
#else
    const uint gap = Where.Load(int3(p, 0));
#endif
    if (!gap || !(gaps >> gap & 1)) return;
    int k; float3 here[9];
    for (k = 0; k < 9; ++k) here[k] = made(gap, clamp(p + int2(k % 3, k / 3) - 1, 0, size - 1));
    // The nearest places first: almost every point is found at once.
    static const uint order[6] = { 2, 3, 4, 1, 5, 0 };
    for (int ring = 0; ring <= RADIUS; ++ring) for (uint o = 0; o < 6; ++o) {
        if (!(look >> order[o] & 1)) continue;
        for (int y = -ring; y <= ring; ++y) for (int x = -ring; x <= ring; x += (abs(y) == ring || ring == 0) ? 1 : 2 * ring) {
            if (y * y + x * x > RADIUS * RADIUS) continue;
            float sum = 0;
            for (k = 0; k < 9 && sum <= 9 * limit; ++k) {
                const float3 d = (here[k] - around(order[o], clamp(p + int2(x, y) + int2(k % 3, k / 3) - 1, 0, size - 1))) * 255;
                const float l = d.x / 219 * 255, b = d.y / 224 * 255, r = d.z / 224 * 255;
                const float3 c = abs(float3(l + 1.5748 * r, l - .1873 * b - .4681 * r, l + 1.8556 * b));
                sum += max(c.x, max(c.y, c.z));
            }
            if (sum <= 9 * limit) return;
        }
    }
#if FINISHED
    if (own == 1) for (uint o = 0; o < 6; ++o) {
        if (!(look >> order[o] & 1)) continue;
        for (int y = -4; y <= 4; ++y) for (int x = -4; x <= 4; ++x) if (y * y + x * x <= 16 && between(here, order[o], p + int2(x, y), size)) return;
    }
#endif
    Out[p] = gap;
}
