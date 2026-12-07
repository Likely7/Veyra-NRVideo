// SPDX-License-Identifier: GPL-3.0-only
#include "VfgAmdWaveMatrix.hlsli"

cbuffer Shape : register(b0) { uint rows; }
ByteAddressBuffer attention : register(t0);
ByteAddressBuffer parameters : register(t1);
ByteAddressBuffer residual : register(t2);
RWByteAddressBuffer state : register(u0);
RWByteAddressBuffer normalized : register(u1);

static const uint channels = VEYRA_MLP_CHANNELS;
static const uint panels = channels / 16;
// Each group holds one row tile in matrix-fragment order. One wave later
// reduces each token in the same four-channel chunks as the standalone RMSNorm.
groupshared uint4 projected[panels][32];

float4 unpack4(uint2 packed) {
    return f16tof32(uint4(packed.x & 65535, packed.x >> 16, packed.y & 65535, packed.y >> 16));
}
uint2 pack4(float4 values) {
    uint4 bits = f32tof16(values);
    return uint2(bits.x | (bits.y << 16), bits.z | (bits.w << 16));
}

[WaveSize(32)] [numthreads(256, 1, 1)]
void main(uint3 group : SV_GroupID, uint thread : SV_GroupIndex) {
    uint wave = thread / 32, lane = WaveGetLaneIndex();
    uint row = group.x * 16 + lane % 16, halfTile = (lane / 16) * 8;
    for (uint panel = wave; panel < panels; panel += 8) {
        MatrixAccumulator value = (MatrixAccumulator)0;
        [unroll] for (uint k = 0; k < panels; ++k) {
            uint4 x = row < rows ? attention.Load4(2 * (row * channels + 16 * k + halfTile)) : 0;
            uint addr = ((panel * panels + k) * 32 + lane) * 16;
            value = matrixMultiplyAdd(parameters.Load4(addr), x, value);
        }
        uint channel = panel * 16 + halfTile;
        uint addr = 2 * (row * channels + channel);
        uint4 bias = parameters.Load4(2 * (channels * channels + channel));
        uint4 skip = row < rows ? residual.Load4(addr) : 0;
        uint4 added = 0;
        [unroll] for (uint i = 0; i < 8; ++i) {
            uint shift = 16 * (i % 2);
            float p = f16tof32(f32tof16(value.element[i] + f16tof32((bias[i / 2] >> shift) & 65535)));
            added[i / 2] |= f32tof16(p + f16tof32((skip[i / 2] >> shift) & 65535)) << shift;
        }
        projected[panel][lane] = added;
        if (row < rows) state.Store4(addr, added);
    }
    GroupMemoryBarrierWithGroupSync();
    for (uint token = wave; token < 16; token += 8) {
        uint r = group.x * 16 + token;
        float4 values[channels / 128];
        float sum = 0;
        [unroll] for (uint i = 0; i < channels / 128; ++i) {
            uint c = 4 * lane + 128 * i;
            uint4 packed = projected[c / 16][token + 16 * ((c / 8) % 2)];
            values[i] = unpack4((c & 4) ? packed.zw : packed.xy);
            sum += dot(values[i], values[i]);
        }
        float invRms = rsqrt((WaveActiveSum(sum) + 0.0001220703125) / channels);
        if (r < rows) {
            [unroll] for (uint i = 0; i < channels / 128; ++i) {
                uint c = 4 * lane + 128 * i;
                float4 gain = unpack4(parameters.Load2(2 * (channels * channels + channels + c)));
                normalized.Store2(2 * (r * channels + c), pack4(values[i] * invRms * gain));
            }
        }
    }
}
