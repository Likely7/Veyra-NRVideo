// SPDX-License-Identifier: GPL-3.0-only
// Four Wave32 lanes share a 7x7 cross-frame attention query. Each lane
// evaluates 13 keys and reduces eight appearance plus two motion channels.
cbuffer Shape : register(b0) {
    uint windowCount, channels, headCount, motionChannels, height, width, shift;
};
ByteAddressBuffer qkv : register(t0);
ByteAddressBuffer coordinates : register(t1);
ByteAddressBuffer masks : register(t2);
RWByteAddressBuffer appearance : register(u0);
RWByteAddressBuffer motion : register(u1);

groupshared uint4 queries[49][4], keys[49][4], values[49][4];
groupshared uint positions[49][4];
groupshared float weights[49][52];

float2 unpack2(uint bits) { return f16tof32(uint2(bits & 65535, bits >> 16)); }
float4 unpack4(uint2 bits) { return float4(unpack2(bits.x), unpack2(bits.y)); }

float dot8(uint4 a, uint4 b) {
    half4 a0 = half4(unpack4(a.xy)), a1 = half4(unpack4(a.zw));
    half4 b0 = half4(unpack4(b.xy)), b1 = half4(unpack4(b.zw));
    return dot2add(a0.xy, b0.xy, dot2add(a0.zw, b0.zw, 0)) +
           dot2add(a1.xy, b1.xy, dot2add(a1.zw, b1.zw, 0));
}

// Model order concatenates (32 appearance, 8 position) per head, then
// splits the combined tensor at channels. Subtract coordinates after splitting.
void storePair(uint dst, uint coordRow, uint channel, float2 value) {
    if (channel >= channels)
        value -= unpack2(coordinates.Load((coordRow * motionChannels + channel - channels) * 2));
    uint2 bits = f32tof16(value);
    uint packed = bits.x | (bits.y << 16);
    if (channel < channels)
        appearance.Store((dst * channels + channel) * 2, packed);
    else
        motion.Store((dst * motionChannels + channel - channels) * 2, packed);
}

[WaveSize(32)] [numthreads(256, 1, 1)]
void main(uint3 group : SV_GroupID, uint thread : SV_GroupIndex) {
    uint row = thread / 4, part = thread % 4;
    uint head = group.x, window = group.y, frame = group.z;
    uint windowsX = (width + 6) / 7;
    uint paddedW = windowsX * 7, paddedH = ((height + 6) / 7) * 7;
    uint x = ((window % windowsX) * 7 + row % 7 + shift) % paddedW - (paddedW - width) / 2;
    uint y = ((window / windowsX) * 7 + row / 7 + shift) % paddedH - (paddedH - height) / 2;
    uint area = height * width;
    uint stride = area + uint(paddedW != width || paddedH != height);
    uint pixel = x < width && y < height ? y * width + x : area;
    uint coordRow = window * 49 + row;
    if (row < 49) {
        uint channel = head * 32 + part * 8;
        uint own = ((frame * stride + pixel) * 3 * channels + channel) * 2;
        uint other = (((1 - frame) * stride + pixel) * 3 * channels + channel) * 2;
        queries[row][part] = qkv.Load4(own);
        keys[row][part] = qkv.Load4(other + 2 * channels);
        values[row][part] = qkv.Load4(other + 4 * channels);
        positions[row][part] = coordinates.Load((coordRow * motionChannels + head * 8 + part * 2) * 2);
    }
    GroupMemoryBarrierWithGroupSync();

    float invSum = 0;
    if (row < 49) {
        uint4 q0 = queries[row][0], q1 = queries[row][1], q2 = queries[row][2], q3 = queries[row][3];
        uint2 mask = masks.Load2(coordRow * 8);
        float scores[13], maximum = -1e30;
        [unroll] for (uint j = 0; j < 13; ++j) {
            uint col = part * 13 + j, key = min(48u, col);
            uint masked = (key < 32 ? mask.x >> key : mask.y >> (key - 32)) & 1;
            float s = dot8(q0, keys[key][0]) + dot8(q1, keys[key][1]) +
                      dot8(q2, keys[key][2]) + dot8(q3, keys[key][3]) - 100.0 * masked;
            scores[j] = col < 49 ? s : -1e30;
            maximum = max(maximum, scores[j]);
        }
        uint first = WaveGetLaneIndex() & ~3u;
        maximum = max(max(WaveReadLaneAt(maximum, first), WaveReadLaneAt(maximum, first + 1)),
                      max(WaveReadLaneAt(maximum, first + 2), WaveReadLaneAt(maximum, first + 3)));
        float sum = 0;
        [unroll] for (uint j = 0; j < 13; ++j) {
            float weight = exp(scores[j] - maximum);
            weights[row][part * 13 + j] = weight;
            sum += weight;
        }
        invSum = rcp(WaveReadLaneAt(sum, first) + WaveReadLaneAt(sum, first + 1) +
                     WaveReadLaneAt(sum, first + 2) + WaveReadLaneAt(sum, first + 3));
    }
    GroupMemoryBarrierWithGroupSync();
    if (row >= 49 || pixel == area) return;

    float4 low = 0, high = 0;
    float2 pos = 0;
    [loop] for (uint j = 0; j < 49; ++j) {
        float w = weights[row][j];
        uint4 value = values[j][part];
        low += w * unpack4(value.xy);
        high += w * unpack4(value.zw);
        pos += w * unpack2(positions[j][part]);
    }
    low *= invSum;
    high *= invSum;
    pos *= invSum;
    uint dst = frame * area + pixel;
    uint channel = head * 40 + part * 8;
    storePair(dst, coordRow, channel, low.xy);
    storePair(dst, coordRow, channel + 2, low.zw);
    storePair(dst, coordRow, channel + 4, high.xy);
    storePair(dst, coordRow, channel + 6, high.zw);
    storePair(dst, coordRow, head * 40 + 32 + part * 2, pos);
}
