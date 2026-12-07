// SPDX-License-Identifier: GPL-3.0-only
cbuffer Params : register(b0)
{
    uint srcW;
    uint srcH;
    uint flowW;
    uint flowH;
    uint padW;
    uint padH;
    uint padL;
    uint padT;
};

Texture2D<float4> prevTex   : register(t0);
Texture2D<float4> currTex   : register(t1);
RWByteAddressBuffer img1x   : register(u0); // [1, 6, padH, padW] FP16
RWByteAddressBuffer img2x   : register(u1); // [1, 6, padH/2, padW/2] FP16
RWByteAddressBuffer img4x   : register(u2); // [1, 6, padH/4, padW/4] FP16
SamplerState linearClamp    : register(s0);

int reflect101(int i, int n)
{
    if (n < 2) return 0;
    if (i < 0) i = -i;
    if (i >= n) i = 2 * n - 2 - i;
    return clamp(i, 0, n - 1);
}

void samplePairPixel(int px, int py, bool downscale, float invW, float invH, out float3 rgb0, out float3 rgb1)
{
    int xs = reflect101(px - int(padL), int(flowW));
    int ys = reflect101(py - int(padT), int(flowH));

    if (!downscale) {
        float2 uv = float2((float(xs) + 0.5f) * invW, (float(ys) + 0.5f) * invH);
        rgb0 = prevTex.SampleLevel(linearClamp, uv, 0.0f).rgb;
        rgb1 = currTex.SampleLevel(linearClamp, uv, 0.0f).rgb;
        return;
    }

    float u[3];
    u[0] = float(xs) * invW;
    u[1] = (float(xs) + 0.5f) * invW;
    u[2] = (float(xs) + 1.0f) * invW;

    float v[3];
    v[0] = float(ys) * invH;
    v[1] = (float(ys) + 0.5f) * invH;
    v[2] = (float(ys) + 1.0f) * invH;

    const float wy[3] = { 1.0f, 2.0f, 1.0f };
    const float wx[3] = { 1.0f, 2.0f, 1.0f };

    float3 acc0 = float3(0.0f, 0.0f, 0.0f);
    float3 acc1 = float3(0.0f, 0.0f, 0.0f);
    [unroll] for (uint j = 0u; j < 3u; ++j) {
        [unroll] for (uint i = 0u; i < 3u; ++i) {
            float w = wy[j] * wx[i];
            float2 uv = float2(u[i], v[j]);
            acc0 += w * prevTex.SampleLevel(linearClamp, uv, 0.0f).rgb;
            acc1 += w * currTex.SampleLevel(linearClamp, uv, 0.0f).rgb;
        }
    }
    rgb0 = acc0 * (1.0f / 16.0f);
    rgb1 = acc1 * (1.0f / 16.0f);
}
