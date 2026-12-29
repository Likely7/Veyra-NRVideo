// 3x3 convolution of the area network (AreaFgEye.cpp). Tensors are RGBA16F texture arrays,
// slice s holds channels 4s..4s+3. One dispatch writes one output slice; its weights are one
// constant buffer: W[0] bias, then for the input that is enlarged first (UP) 4 output
// parities x 4 taps per input slice, then 9 taps per input slice, 4 columns each.
// A thread writes 2x2 points, so neighbouring points share their reads.
cbuffer Params : register(b0) { uint outW, outH, outSlice, slicesA, slicesB, relu; };
cbuffer Weights : register(b1) { float4 W[4096]; };
Texture2DArray<float4> A : register(t0);
Texture2DArray<float4> B : register(t1);
RWTexture2DArray<float4> Out : register(u0);

float4 tap(float4 v, uint at) { return v.x * W[at] + v.y * W[at + 1] + v.z * W[at + 2] + v.w * W[at + 3]; }

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    const int2 p = int2(id.xy) * 2;
    if (p.x >= int(outW) || p.y >= int(outH)) return;
    float4 a00 = W[0], a10 = W[0], a01 = W[0], a11 = W[0];
    uint at = 1;
#ifdef UP
    // B is half as wide and high; every output point sees 2x2 of its points.
    for (uint q = 0; q < slicesB; ++q, at += 64) {
        const int2 c = int2(id.xy);
        const float4 t00 = B.Load(int4(c + int2(-1, -1), q, 0)), t10 = B.Load(int4(c + int2(0, -1), q, 0)), t20 = B.Load(int4(c + int2(1, -1), q, 0));
        const float4 t01 = B.Load(int4(c + int2(-1, 0), q, 0)), t11 = B.Load(int4(c, q, 0)), t21 = B.Load(int4(c + int2(1, 0), q, 0));
        const float4 t02 = B.Load(int4(c + int2(-1, 1), q, 0)), t12 = B.Load(int4(c + int2(0, 1), q, 0)), t22 = B.Load(int4(c + int2(1, 1), q, 0));
        a00 += tap(t00, at) + tap(t10, at + 4) + tap(t01, at + 8) + tap(t11, at + 12);
        a10 += tap(t10, at + 16) + tap(t20, at + 20) + tap(t11, at + 24) + tap(t21, at + 28);
        a01 += tap(t01, at + 32) + tap(t11, at + 36) + tap(t02, at + 40) + tap(t12, at + 44);
        a11 += tap(t11, at + 48) + tap(t21, at + 52) + tap(t12, at + 56) + tap(t22, at + 60);
    }
#endif
    for (uint s = 0; s < slicesA; ++s, at += 36) {
#ifdef DOWN
        float4 t[5][5];
        const int2 o = p * 2 - 1;
        [unroll] for (uint y = 0; y < 5; ++y) [unroll] for (uint x = 0; x < 5; ++x) t[y][x] = A.Load(int4(o + int2(x, y), s, 0));
        [unroll] for (uint k = 0; k < 9; ++k) {
            const uint i = k / 3, j = k % 3, w = at + 4 * k;
            a00 += tap(t[i][j], w); a10 += tap(t[i][j + 2], w); a01 += tap(t[i + 2][j], w); a11 += tap(t[i + 2][j + 2], w);
        }
#else
        float4 t[4][4];
        const int2 o = p - 1;
        [unroll] for (uint y = 0; y < 4; ++y) [unroll] for (uint x = 0; x < 4; ++x) t[y][x] = A.Load(int4(o + int2(x, y), s, 0));
        [unroll] for (uint k = 0; k < 9; ++k) {
            const uint i = k / 3, j = k % 3, w = at + 4 * k;
            a00 += tap(t[i][j], w); a10 += tap(t[i][j + 1], w); a01 += tap(t[i + 1][j], w); a11 += tap(t[i + 1][j + 1], w);
        }
#endif
    }
    if (relu) { a00 = max(a00, 0); a10 = max(a10, 0); a01 = max(a01, 0); a11 = max(a11, 0); }
    Out[uint3(p, outSlice)] = a00;
    Out[uint3(p + int2(1, 0), outSlice)] = a10;
    Out[uint3(p + int2(0, 1), outSlice)] = a01;
    Out[uint3(p + int2(1, 1), outSlice)] = a11;
}
