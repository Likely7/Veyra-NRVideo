// The last step of PictureFill.h for one plane of a decoded picture: a picture that was lost between two of a pan.
cbuffer Params : register(b0) { int2 size; uint second, unused; float2 nearBy, farBy; };   // second: the nearer one is the one after it
Texture2DArray<float2> Before : register(t0);
Texture2DArray<float2> After : register(t1);
RWTexture2D<unorm float2> Out : register(u0);
RWByteAddressBuffer Stands : register(u1);                          // of PictureRhythmStill.hlsl. 1: in the picture before, 2: in the one after

static const int2 kSize = int2(960, 540);

float2 at(bool after, int2 p) {
    p = clamp(p, 0, size - 1);
    return after ? After.Load(int4(p, 0, 0)) : Before.Load(int4(p, 0, 0));
}
bool stands(bool after, int2 p) { const int2 at = p * kSize / size; return (Stands.Load(64 + 4 * (at.y * kSize.x + at.x)) & (after ? 2 : 1)) != 0; }
bool usable(bool after, int2 p) { return all(p >= 0) && all(p < size) && !stands(after, p); }

float4 weights(float t) {                                           // Catmull-Rom
    const float a = t * t, b = a * t;
    return float4(-.5 * t + a - .5 * b, 1 - 2.5 * a + 1.5 * b, .5 * t + 2 * a - 1.5 * b, -.5 * a + .5 * b);
}
float2 moved(bool after, int2 p, float2 by) {
    const float2 whole = floor(-by), t = -by - whole;
    const float4 wx = weights(t.x), wy = weights(t.y);
    float2 sum = 0;
    for (int y = 0; y < 4; ++y) for (int x = 0; x < 4; ++x) sum += wy[y] * wx[x] * at(after, p + int2(whole) + int2(x, y) - 1);
    return saturate(sum);
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    const int2 p = min(int2(id.xy), size - 1);                      // what the decoder has beyond the picture repeats its edge
    const bool near = second != 0;
    float2 r = at(near, p);
    if (!stands(near, p)) {
        if (usable(near, p + int2(floor(.5 - nearBy)))) r = moved(near, p, nearBy);
        else if (usable(!near, p + int2(floor(.5 - farBy)))) r = moved(!near, p, farBy);
    }
    Out[id.xy] = r;
}
