// SPDX-License-Identifier: GPL-3.0-only
cbuffer Shape : register(b0) { uint width, height; }
Texture2D<float4> images : register(t0);
Texture2D<float4> fields : register(t1);
RWByteAddressBuffer output : register(u0);
SamplerState linearClamp : register(s0);

float4 sampleField(uint band, float2 p) {
    float2 size = float2(width / 4, height / 4);
    float2 uv = (clamp(p, 0, size - 1) + 0.5) / size;
    return fields.SampleLevel(linearClamp, float2(uv.x, (uv.y + band) / 3), 0);
}
float3 sampleFrame(uint frame, float2 p) {
    float2 size = float2(width, height);
    float2 uv = (clamp(p, 0, size - 1) + 0.5) / size;
    return images.SampleLevel(linearClamp, float2(uv.x, (uv.y + frame) / 2), 0).rgb;
}

[WaveSize(32)] [numthreads(32, 4, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    uint2 size = uint2(width, height) / 2;
    if (any(id.xy >= size)) return;
    float values[24];
    [unroll] for (uint pair = 0; pair < 2; ++pair) {
        float3 a = 0, b = 0;
        [unroll] for (uint y = 0; y < 2; ++y) {
            [unroll] for (uint x = 0; x < 2; ++x) {
                float2 p = id.xy * 2 + uint2(x, y);
                float4 flow = sampleField(pair, (p + 0.5) * 0.25 - 0.5) * 4;
                a += sampleFrame(0, p + flow.xy);
                b += sampleFrame(1, p + flow.zw);
            }
        }
        [unroll] for (uint i = 0; i < 3; ++i) {
            values[pair * 6 + i] = a[i] * 0.25;
            values[pair * 6 + 3 + i] = b[i] * 0.25;
        }
    }
    float2 p = (float2(id.xy) + 0.5) * 0.5 - 0.5;
    float4 logits = sampleField(2, p), a = sampleField(0, p) * 2, b = sampleField(1, p) * 2;
    [unroll] for (uint i = 0; i < 4; ++i) {
        values[12 + i] = logits[i];
        values[16 + i] = a[i];
        values[20 + i] = b[i];
    }
    uint area = size.x * size.y, pos = id.y * size.x + id.x;
    // The padded half-width is even, so both pixels of each stored word exist.
    [unroll] for (uint i = 0; i < 24; ++i) {
        uint lo = f32tof16(values[i]);
        uint word = lo | (WaveReadLaneAt(lo, WaveGetLaneIndex() ^ 1) << 16);
        if ((id.x & 1) == 0) output.Store(2 * (i * area + pos), word);
    }
}
