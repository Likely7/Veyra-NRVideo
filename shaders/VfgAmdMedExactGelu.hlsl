// SPDX-License-Identifier: GPL-3.0-only
// Unified VFG DirectML + HLSL Medium (FGX_Medium) in-place exact SASS polynomial GELU.
// Evaluates: z = clamp(h, -2, 2); act = h * (0.5 + z * (0.412109375 - 0.0810546875 * |z|))
// Vectorized 8x FP16 (16 bytes) per thread via Load4/Store4.

cbuffer Params : register(b0)
{
    uint totalF16x8; // (N * 4 * C) / 8 (always exact since 4*C is 512 or 1024)
};

RWByteAddressBuffer buf : register(u0);

float4 evalExactGelu4(float4 h)
{
    float4 z = clamp(h, -2.0f, 2.0f);
    return h * (0.5f + z * (0.412109375f - 0.0810546875f * abs(z)));
}

[numthreads(256, 1, 1)]
void main(uint3 dtid : SV_DispatchThreadID)
{
    uint idx = dtid.x;
    if (idx >= totalF16x8) return;
    uint byteOff = idx * 16u;
    uint4 pk = buf.Load4(byteOff);
    float4 lo = evalExactGelu4(float4(
        f16tof32(pk.x & 0xFFFFu), f16tof32(pk.x >> 16u),
        f16tof32(pk.y & 0xFFFFu), f16tof32(pk.y >> 16u)));
    float4 hi = evalExactGelu4(float4(
        f16tof32(pk.z & 0xFFFFu), f16tof32(pk.z >> 16u),
        f16tof32(pk.w & 0xFFFFu), f16tof32(pk.w >> 16u)));
    uint4 outPk = uint4(
        f32tof16(lo.x) | (f32tof16(lo.y) << 16u),
        f32tof16(lo.z) | (f32tof16(lo.w) << 16u),
        f32tof16(hi.x) | (f32tof16(hi.y) << 16u),
        f32tof16(hi.z) | (f32tof16(hi.w) << 16u));
    buf.Store4(byteOff, outPk);
}
