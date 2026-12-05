// SPDX-License-Identifier: GPL-3.0-only
// VFG DirectML + HLSL Medium (FGX_Medium) preprocess pass.
// Implements NVIDIA model_medium_downscale_kernel:
//   - Reflect101 center padding from (flowW, flowH) to (padW, padH)
//   - Single linear tap at native resolution, or 3x3 binomial [1,2,1;2,4,2;1,2,1]/16 when downscaling
//   - Writes img_1x [1, 6, padH, padW], img_2x [1, 6, padH/2, padW/2] (2x2 box avg),
//     and img_4x [1, 6, padH/4, padW/4] (center 2x2 avg at (4y+1..2, 4x+1..2)) in a single pass.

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

groupshared uint sImg4x[8][8][6];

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

[numthreads(8, 8, 1)]
void main(uint3 dtid : SV_DispatchThreadID, uint3 gtid : SV_GroupThreadID)
{
    uint w4 = padW >> 2u;
    uint h4 = padH >> 2u;
    uint x4 = dtid.x;
    uint y4 = dtid.y;
    bool inBounds = (x4 < w4 && y4 < h4);

    if (inBounds) {
        bool downscale = (flowW != srcW || flowH != srcH);
        float invW = 1.0f / float(flowW);
        float invH = 1.0f / float(flowH);

        uint w2 = padW >> 1u;
        uint h2 = padH >> 1u;
        uint ps1 = padH * padW;
        uint ps2 = h2 * w2;

        // Quantize to FP16 matching img_1x storage before 2x2 / center-2x2 reductions.
        float p1[4][4][6];
        [unroll] for (uint ry = 0u; ry < 4u; ++ry) {
            uint py = (y4 << 2u) + ry;
            [unroll] for (uint rx = 0u; rx < 4u; ++rx) {
                uint px = (x4 << 2u) + rx;
                float3 c0, c1;
                samplePairPixel(int(px), int(py), downscale, invW, invH, c0, c1);
                p1[ry][rx][0] = f16tof32(f32tof16(c0.r));
                p1[ry][rx][1] = f16tof32(f32tof16(c0.g));
                p1[ry][rx][2] = f16tof32(f32tof16(c0.b));
                p1[ry][rx][3] = f16tof32(f32tof16(c1.r));
                p1[ry][rx][4] = f16tof32(f32tof16(c1.g));
                p1[ry][rx][5] = f16tof32(f32tof16(c1.b));
            }
        }

        // Write img_1x: 4 rows x 4 pixels (2 packed uints = 8 bytes per row per channel)
        [unroll] for (uint c = 0u; c < 6u; ++c) {
            uint cBase1 = c * ps1;
            [unroll] for (uint ry = 0u; ry < 4u; ++ry) {
                uint py = (y4 << 2u) + ry;
                uint rowOff1 = cBase1 + py * padW + (x4 << 2u);
                uint2 pk = uint2(
                    f32tof16(p1[ry][0][c]) | (f32tof16(p1[ry][1][c]) << 16u),
                    f32tof16(p1[ry][2][c]) | (f32tof16(p1[ry][3][c]) << 16u));
                img1x.Store2(rowOff1 * 2u, pk);
            }

            // Write img_2x: exact 2x2 box average of img_1x
            uint cBase2 = c * ps2;
            [unroll] for (uint qy = 0u; qy < 2u; ++qy) {
                uint r0 = qy * 2u;
                float v0 = 0.25f * (p1[r0][0][c] + p1[r0][1][c] + p1[r0 + 1u][0][c] + p1[r0 + 1u][1][c]);
                float v1 = 0.25f * (p1[r0][2][c] + p1[r0][3][c] + p1[r0 + 1u][2][c] + p1[r0 + 1u][3][c]);
                uint rowOff2 = cBase2 + ((y4 << 1u) + qy) * w2 + (x4 << 1u);
                img2x.Store(rowOff2 * 2u, f32tof16(v0) | (f32tof16(v1) << 16u));
            }

            // Stage img_4x: exact center 2x2 average (4y+1..2, 4x+1..2) of img_1x
            float v4 = 0.25f * (p1[1][1][c] + p1[1][2][c] + p1[2][1][c] + p1[2][2][c]);
            sImg4x[gtid.y][gtid.x][c] = f32tof16(v4);
        }
    }

    GroupMemoryBarrierWithGroupSync();

    // w4 = padW / 4 is always a multiple of 4 (even), so x4 even implies x4 + 1 < w4.
    if (inBounds && ((gtid.x & 1u) == 0u)) {
        uint ps4 = h4 * w4;
        uint off4 = y4 * w4 + x4;
        [unroll] for (uint c = 0u; c < 6u; ++c) {
            uint pk4 = sImg4x[gtid.y][gtid.x][c] | (sImg4x[gtid.y][gtid.x + 1u][c] << 16u);
            img4x.Store((c * ps4 + off4) * 2u, pk4);
        }
    }
}
