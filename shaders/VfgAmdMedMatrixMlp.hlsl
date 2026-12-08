// SPDX-License-Identifier: GPL-3.0-only
#include "VfgAmdWaveMatrix.hlsli"

ByteAddressBuffer input : register(t0);
ByteAddressBuffer parameters : register(t1);
RWByteAddressBuffer output : register(u0);
#ifdef VEYRA_MLP_SHUFFLE
ByteAddressBuffer residual : register(t2);
RWByteAddressBuffer shuffled : register(u1);
cbuffer Shape : register(b0) { uint rows; uint tokenWidth; }
#else
cbuffer Shape : register(b0) { uint rows; }
#endif

static const uint channels = VEYRA_MLP_CHANNELS;
static const uint hiddenChannels = 4 * channels;
static const uint matrixBytes = 2 * channels * hiddenChannels;
#ifdef VEYRA_MLP_WIDE_GROUP
static const uint waves = 16;
static const uint panelsPerWave = 2;
#else
static const uint waves = 8;
static const uint panelsPerWave = 4;
#endif
// A group computes all hidden channels for 16 tokens. The rounded GELU
// outputs go directly into the fragment layout of the contraction.
groupshared uint4 hidden[hiddenChannels / 16][32];

uint4 biasAndPack(MatrixAccumulator value, uint4 bias, bool activate) {
    uint4 packed = 0;
    [unroll] for (uint i = 0; i < 8; ++i) {
        float h = value.element[i] + f16tof32((bias[i / 2] >> (16 * (i % 2))) & 65535);
        if (activate) {
            h = f16tof32(f32tof16(h));
            float z = clamp(h, -2.0, 2.0);
            h *= 0.5 + z * (0.412109375 - 0.0810546875 * abs(z));
        }
        packed[i / 2] |= f32tof16(h) << (16 * (i % 2));
    }
    return packed;
}

#ifdef VEYRA_MLP_SHUFFLE
// Two depth-to-space shuffles map one group of 16 adjacent channels to a 4x4
// patch. The two lanes for a token each own two complete output rows.
void storeTransition(uint row, uint channel, uint4 projected) {
    uint address = 2 * (row * channels + channel);
    uint4 skip = residual.Load4(address), added = 0;
    [unroll] for (uint i = 0; i < 8; ++i) {
        uint shift = 16 * (i % 2);
        float a = f16tof32((projected[i / 2] >> shift) & 65535);
        float b = f16tof32((skip[i / 2] >> shift) & 65535);
        added[i / 2] |= f32tof16(a + b) << shift;
    }
    // The first stage also feeds the second stage's downsampling convolution.
    if (channels == 128) output.Store4(address, added);
    uint plane = (channel / 16) * rows * 16;
    uint x = (row % tokenWidth) * 4, y = (row / tokenWidth) * 4 + (channel % 16) / 8;
    [unroll] for (uint j = 0; j < 4; ++j) {
        uint shift = 16 * (j % 2);
        uint left = (added[j / 2] >> shift) & 65535, right = (added[2 + j / 2] >> shift) & 65535;
        uint index = plane + (y + 2 * (j / 2)) * (4 * tokenWidth) + x + 2 * (j % 2);
        shuffled.Store(2 * index, left | (right << 16));
    }
}
#endif

[WaveSize(32)] [numthreads(32 * waves, 1, 1)]
void main(uint3 group : SV_GroupID, uint thread : SV_GroupIndex) {
    uint wave = thread / 32, lane = WaveGetLaneIndex();
    uint row = group.x * 16 + lane % 16, halfTile = (lane / 16) * 8;
    // Each wave shares its activation load across adjacent output panels.
    for (uint panel = wave * panelsPerWave; panel < hiddenChannels / 16; panel += waves * panelsPerWave) {
        MatrixAccumulator expanded[panelsPerWave];
        [unroll] for (uint j = 0; j < panelsPerWave; ++j) expanded[j] = (MatrixAccumulator)0;
        [unroll] for (uint k = 0; k < channels / 16; ++k) {
            uint4 x = row < rows ? input.Load4(2 * (row * channels + k * 16 + halfTile)) : 0;
            [unroll] for (uint j = 0; j < panelsPerWave; ++j) {
                uint weightOffset = (((panel + j) * (channels / 16) + k) * 32 + lane) * 16;
                expanded[j] = matrixMultiplyAdd(parameters.Load4(weightOffset), x, expanded[j]);
            }
        }
        [unroll] for (uint j = 0; j < panelsPerWave; ++j) {
            uint channel = (panel + j) * 16 + halfTile;
            uint4 bias = parameters.Load4(2 * matrixBytes + 2 * channel);
            hidden[panel + j][lane] = biasAndPack(expanded[j], bias, true);
        }
    }
    GroupMemoryBarrierWithGroupSync();
    for (uint panel = wave; panel < channels / 16; panel += waves) {
        MatrixAccumulator value = (MatrixAccumulator)0;
        [loop] for (uint chunk = 0; chunk < hiddenChannels / 16; chunk += 4) {
            [unroll] for (uint j = 0; j < 4; ++j) {
                uint k = chunk + j;
                uint weightOffset = matrixBytes + ((panel * (hiddenChannels / 16) + k) * 32 + lane) * 16;
                value = matrixMultiplyAdd(parameters.Load4(weightOffset), hidden[k][lane], value);
            }
        }
        uint channel = panel * 16 + halfTile;
        uint4 bias = parameters.Load4(2 * matrixBytes + 2 * (hiddenChannels + channel));
#ifdef VEYRA_MLP_SHUFFLE
        if (row < rows) storeTransition(row, channel, biasAndPack(value, bias, false));
#else
        if (row < rows) output.Store4(2 * (row * channels + channel), biasAndPack(value, bias, false));
#endif
    }
}
