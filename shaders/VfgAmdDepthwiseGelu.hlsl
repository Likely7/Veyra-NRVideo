// SPDX-License-Identifier: GPL-3.0-only
// High MLP activations use [frame, y, x, channel] on both sides of this pass.
cbuffer Shape : register(b0) { uint width, height, channels; };
ByteAddressBuffer expanded : register(t0);
ByteAddressBuffer coefficients : register(t1);
RWByteAddressBuffer activated : register(u0);

struct Channels8 {
    float4 low;
    float4 high;
};

Channels8 unpackChannels(uint4 p)
{
    Channels8 result;
    result.low = f16tof32(uint4(p.x & 65535u, p.x >> 16, p.y & 65535u, p.y >> 16));
    result.high = f16tof32(uint4(p.z & 65535u, p.z >> 16, p.w & 65535u, p.w >> 16));
    return result;
}

Channels8 loadPixel(int x, int y, uint frame, uint channel)
{
    if (uint(x) >= width || uint(y) >= height) return (Channels8)0;
    uint offset = (((frame * height + y) * width + x) * channels + channel) * 2u;
    return unpackChannels(expanded.Load4(offset));
}

void accumulate(inout Channels8 sum, Channels8 input, Channels8 weights)
{
    sum.low = mad(input.low, weights.low, sum.low);
    sum.high = mad(input.high, weights.high, sum.high);
}

float4 fastGelu(float4 input)
{
    float4 x = f16tof32(f32tof16(input));
    return x * 0.5f * (1.0f + tanh(clamp(0.7978845608f * x * (1.0f + 0.044715f * x * x), -10.0f, 10.0f)));
}

uint4 packActivation(Channels8 value)
{
    uint4 a = f32tof16(fastGelu(value.low));
    uint4 b = f32tof16(fastGelu(value.high));
    return uint4(a.x | (a.y << 16), a.z | (a.w << 16), b.x | (b.y << 16), b.z | (b.w << 16));
}

[numthreads(64, 1, 1)]
void main(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID)
{
    uint channel = (group.x * 64u + lane.x) * 8u;
    uint frame = group.z / height;
    uint x = group.y * 2u;
    uint y = group.z % height;
    Channels8 left = unpackChannels(coefficients.Load4((9u * channels + channel) * 2u));
    Channels8 right = left;
    [unroll] for (int row = 0; row < 3; ++row) {
        int inputY = int(y) + row - 1;
        Channels8 a = loadPixel(int(x) - 1, inputY, frame, channel);
        Channels8 b = loadPixel(x, inputY, frame, channel);
        Channels8 c = loadPixel(x + 1, inputY, frame, channel);
        Channels8 d = loadPixel(x + 2, inputY, frame, channel);
        Channels8 k0 = unpackChannels(coefficients.Load4(((row * 3) * channels + channel) * 2u));
        Channels8 k1 = unpackChannels(coefficients.Load4(((row * 3 + 1) * channels + channel) * 2u));
        Channels8 k2 = unpackChannels(coefficients.Load4(((row * 3 + 2) * channels + channel) * 2u));
        accumulate(left, a, k0);
        accumulate(left, b, k1);
        accumulate(left, c, k2);
        accumulate(right, b, k0);
        accumulate(right, c, k1);
        accumulate(right, d, k2);
    }
    uint offset = (((frame * height + y) * width + x) * channels + channel) * 2u;
    activated.Store4(offset, packActivation(left));
    if (x + 1u < width) activated.Store4(offset + channels * 2u, packActivation(right));
}
