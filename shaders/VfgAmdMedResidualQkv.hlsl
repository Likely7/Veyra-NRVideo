// SPDX-License-Identifier: GPL-3.0-only
#include "VfgAmdWaveMatrix.hlsli"

cbuffer Shape : register(b0) { uint rows; }
ByteAddressBuffer parameters : register(t1);
#ifdef VEYRA_QKV_STAGE_ENTRY
ByteAddressBuffer state : register(t0);
RWByteAddressBuffer qkv : register(u0);
#else
ByteAddressBuffer residual : register(t0);
RWByteAddressBuffer state : register(u0);
RWByteAddressBuffer qkv : register(u1);
#endif

static const uint channels = VEYRA_MLP_CHANNELS;
groupshared uint2 normalized[channels / 4][16];

float4 unpackFour(uint2 v) {
    return f16tof32(uint4(v.x & 65535, v.x >> 16, v.y & 65535, v.y >> 16));
}
uint2 packFour(float4 v) {
    uint4 h = f32tof16(v);
    return uint2(h.x | (h.y << 16), h.z | (h.w << 16));
}
float4 readToken(uint address) {
#ifdef VEYRA_QKV_STAGE_ENTRY
    return unpackFour(state.Load2(address));
#else
    uint2 sum = packFour(unpackFour(state.Load2(address)) + unpackFour(residual.Load2(address)));
    state.Store2(address, sum);
    return unpackFour(sum);
#endif
}

[WaveSize(32)] [numthreads(256, 1, 1)]
void main(uint3 group : SV_GroupID, uint thread : SV_GroupIndex) {
    uint lane = WaveGetLaneIndex(), wave = thread / 32;
    const uint gainOffset = 6 * channels * channels;
    // Each wave normalizes one token at a time. The following matrix tiles
    // consume the rounded normalization results without a global memory pass.
    [unroll] for (uint halfGroup = 0; halfGroup < 2; ++halfGroup) {
        uint tileRow = wave + 8 * halfGroup, row = group.x * 16 + tileRow, channel = 4 * lane;
        float4 low = 0, high = 0;
        if (row < rows) {
            low = readToken(2 * (row * channels + channel));
            if (channels == 256) high = readToken(2 * (row * channels + channel + 128));
        }
        float inverseRms = rsqrt((WaveActiveSum(dot(low, low) + dot(high, high)) + .0001220703125) / channels);
        normalized[lane][tileRow] = packFour(low * inverseRms * unpackFour(parameters.Load2(gainOffset + 2 * channel)));
        if (channels == 256)
            normalized[lane + 32][tileRow] = packFour(high * inverseRms * unpackFour(parameters.Load2(gainOffset + 2 * (channel + 128))));
    }
    GroupMemoryBarrierWithGroupSync();
    static const uint panelsPerWave = 3 * channels / (16 * 8);
    MatrixAccumulator acc[panelsPerWave];
    [unroll] for (uint p = 0; p < panelsPerWave; ++p) acc[p] = (MatrixAccumulator)0;
    uint row = group.x * 16 + lane % 16, halfTile = lane / 16;
    [unroll] for (uint k = 0; k < channels / 16; ++k) {
        uint index = 4 * k + 2 * halfTile;
        uint4 input = uint4(normalized[index][lane % 16], normalized[index + 1][lane % 16]);
        [unroll] for (uint p = 0; p < panelsPerWave; ++p) {
            uint panel = wave * panelsPerWave + p;
            uint offset = ((panel * (channels / 16) + k) * 32 + lane) * 16;
            acc[p] = matrixMultiplyAdd(parameters.Load4(offset), input, acc[p]);
        }
    }
    if (row < rows) {
        [unroll] for (uint p = 0; p < panelsPerWave; ++p) {
            uint4 packed = 0;
            [unroll] for (uint i = 0; i < 8; ++i)
                packed[i / 2] |= f32tof16(acc[p].element[i]) << (16 * (i % 2));
            uint channel = (wave * panelsPerWave + p) * 16 + halfTile * 8;
            qkv.Store4(2 * (row * 3 * channels + channel), packed);
        }
    }
}
