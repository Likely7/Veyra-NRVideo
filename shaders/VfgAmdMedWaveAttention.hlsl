// SPDX-License-Identifier: GPL-3.0-only
// Each group handles an 8x8 shifted window for one head. Four lanes share
// each query; every lane computes 16 weights and eight output channels.
cbuffer Shape : register(b0) { uint height, width, channels, headCount, shift, windowsX; };
ByteAddressBuffer qkv : register(t0);
ByteAddressBuffer relativeBias : register(t1);
RWByteAddressBuffer output : register(u0);
groupshared uint4 queries[64][4], keys[64][4], values[64][4];
groupshared float weights[64][64];

float4 unpack4(uint2 p) {
    return f16tof32(uint4(p.x & 65535, p.x >> 16, p.y & 65535, p.y >> 16));
}
float dot8(uint4 a, uint4 b) {
    half4 a0 = half4(unpack4(a.xy)), a1 = half4(unpack4(a.zw));
    half4 b0 = half4(unpack4(b.xy)), b1 = half4(unpack4(b.zw));
    return dot2add(a0.xy, b0.xy, dot2add(a0.zw, b0.zw, 0)) +
           dot2add(a1.xy, b1.xy, dot2add(a1.zw, b1.zw, 0));
}
// Keep the model's FP16 score quantization and exponent bit construction.
float attentionWeight(float score) {
    float u = clamp(f16tof32(f32tof16(score)) * 0.017181396484375, -0.55615234375, 0.55615234375);
    float y = 1.375 + u * (0.92724609375 - u * u);
    return f16tof32((f32tof16(y) << 5) & 0x7fe0);
}
[WaveSize(32)] [numthreads(256, 1, 1)]
void main(uint3 group : SV_GroupID, uint thread : SV_GroupIndex) {
    uint head = group.x, row = thread / 4, part = thread % 4;
    int x = int(group.y * 8 + row % 8) - int(shift);
    int y = int(group.z * 8 + row / 8) - int(shift);
    bool valid = uint(x) < width && uint(y) < height;
    uint offset = ((y * width + x) * 3 * channels + head * 32 + 8 * part) * 2;
    queries[row][part] = valid ? qkv.Load4(offset) : 0;
    keys[row][part] = valid ? qkv.Load4(offset + channels * 2) : 0;
    values[row][part] = valid ? qkv.Load4(offset + channels * 4) : 0;
    GroupMemoryBarrierWithGroupSync();

    uint4 q0 = queries[row][0], q1 = queries[row][1], q2 = queries[row][2], q3 = queries[row][3];
    uint biasOffset = ((head * 64 + row) * 64 + part * 16) * 2;
    float sum = 0;
    [unroll] for (uint chunk = 0; chunk < 2; ++chunk) {
        uint4 packed = relativeBias.Load4(biasOffset + chunk * 16);
        float4 low = unpack4(packed.xy), high = unpack4(packed.zw);
        [unroll] for (uint j = 0; j < 8; ++j) {
            uint key = part * 16 + chunk * 8 + j;
            float score = dot8(q0, keys[key][0]) + dot8(q1, keys[key][1]) +
                          dot8(q2, keys[key][2]) + dot8(q3, keys[key][3]) +
                          (j < 4 ? low[j % 4] : high[j % 4]);
            float w = attentionWeight(score);
            weights[row][key] = w;
            sum += w;
        }
    }
    uint first = WaveGetLaneIndex() & ~3u;
    float invSum = rcp(WaveReadLaneAt(sum, first) + WaveReadLaneAt(sum, first + 1) +
                       WaveReadLaneAt(sum, first + 2) + WaveReadLaneAt(sum, first + 3));
    GroupMemoryBarrierWithGroupSync();
    if (!valid) return;
    float4 low = 0, high = 0;
#ifdef VEYRA_VFG_CHUNKED_VALUES
    [loop] for (uint base = 0; base < 64; base += 8) {
      [unroll] for (uint i = 0; i < 8; ++i) {
        uint j = base + i;
#else
    [loop] for (uint j = 0; j < 64; ++j) {
#endif
        float w = weights[row][j];
        uint4 v = values[j][part];
        low += w * unpack4(v.xy);
        high += w * unpack4(v.zw);
    }
#ifdef VEYRA_VFG_CHUNKED_VALUES
    }
#endif
    uint4 a = f32tof16(low * invSum), b = f32tof16(high * invSum);
    output.Store4(((y * width + x) * channels + head * 32 + part * 8) * 2,
                  uint4(a.x | (a.y << 16), a.z | (a.w << 16), b.x | (b.y << 16), b.z | (b.w << 16)));
}
