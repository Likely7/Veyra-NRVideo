// SPDX-License-Identifier: GPL-3.0-only
// One Wave32 owns 16 queries. Computing K * Q^T leaves the columns
// of the score fragment in exactly the layout needed by the following AV.
#include "VfgAmdWaveMatrix.hlsli"
#include "VfgAmdMatrixLayoutProbe.hlsli"

cbuffer Shape : register(b0) { uint height, width, channels, headCount, shift, windowsX; };
ByteAddressBuffer qkv : register(t0);
ByteAddressBuffer relativeBias : register(t1);
RWByteAddressBuffer output : register(u0);

uint imageRow(uint token, uint2 window) {
    uint x = window.x * 8 + token % 8 - shift;
    uint y = window.y * 8 + token / 8 - shift;
    return x < width && y < height ? y * width + x : 0xffffffffu;
}

uint4 loadFragment(uint row, uint offset) {
    return row == 0xffffffffu ? 0 : qkv.Load4((row * 3 * channels + offset) * 2);
}

float exponentWeight(float score) {
    float u = clamp(f16tof32(f32tof16(score)) * 0.017181396484375, -0.55615234375, 0.55615234375);
    return f16tof32((f32tof16(1.375 + u * (0.92724609375 - u * u)) << 5) & 0x7fe0);
}

#ifdef VEYRA_VFG_CACHE_VALUES
// Four query waves consume the same 64x32 value matrix. Read it in token
// order once, then store the transposed fragments in native WMMA lane order.
// The extra word of row stride offsets successive rows across LDS banks.
groupshared uint valueWords[64][17];
groupshared uint4 transposedValues[4][2][32];

uint4 transposeValueFragment(uint tile, uint column, uint halfTile) {
    uint4 fragment = 0;
    [unroll] for (uint i = 0; i < 8; ++i) {
        uint word = valueWords[tile * 16 + halfTile + i][column / 2];
        uint bits = (word >> (16 * (column % 2))) & 65535u;
        fragment[i / 2] |= bits << (16 * (i % 2));
    }
    return fragment;
}
#endif

[WaveSize(32)] [numthreads(128, 1, 1)]
void main(uint3 group : SV_GroupID, uint thread : SV_GroupIndex) {
    uint lane = WaveGetLaneIndex(), wave = thread / 32;
    if (height == 0) {
        if (wave == 0) verifyMatrixLayout(lane, output);
        return;
    }
    uint head = group.x, local = lane % 16, halfTile = (lane / 16) * 8;
    uint query = wave * 16 + local, qRow = imageRow(query, group.yz);
    uint offset = head * 32 + halfTile;
    uint4 q0 = loadFragment(qRow, offset), q1 = loadFragment(qRow, offset + 16);
#ifdef VEYRA_VFG_CACHE_VALUES
    [unroll] for (uint panel = 0; panel < 2; ++panel) {
        uint4 words = loadFragment(qRow, 2 * channels + offset + 16 * panel);
        [unroll] for (uint i = 0; i < 4; ++i)
            valueWords[query][8 * panel + halfTile / 2 + i] = words[i];
    }
    GroupMemoryBarrierWithGroupSync();
    [unroll] for (uint panel = 0; panel < 2; ++panel)
        transposedValues[wave][panel][lane] = transposeValueFragment(wave, 16 * panel + local, halfTile);
    GroupMemoryBarrierWithGroupSync();
#endif
    MatrixAccumulator context[2] = { (MatrixAccumulator)0, (MatrixAccumulator)0 };
    float sum = 0;
    [unroll] for (uint tile = 0; tile < 4; ++tile) {
        uint kRow = imageRow(tile * 16 + local, group.yz);
        MatrixAccumulator dots = matrixMultiplyAdd(loadFragment(kRow, channels + offset), q0, (MatrixAccumulator)0);
        dots = matrixMultiplyAdd(loadFragment(kRow, channels + offset + 16), q1, dots);
        uint4 bias = relativeBias.Load4(((head * 64 + query) * 64 + tile * 16 + halfTile) * 2);
        uint4 probs = 0;
        [unroll] for (uint i = 0; i < 8; ++i) {
            float w = exponentWeight(dots.element[i] + f16tof32((bias[i / 2] >> (16 * (i % 2))) & 65535));
            probs[i / 2] |= f32tof16(w) << (16 * (i % 2));
            sum += w;
        }
        [unroll] for (uint j = 0; j < 2; ++j) {
#ifdef VEYRA_VFG_CACHE_VALUES
            uint4 values = transposedValues[tile][j][lane];
#else
            uint4 values = 0;
            uint column = j * 16 + local;
            [unroll] for (uint i = 0; i < 8; ++i) {
                uint row = imageRow(tile * 16 + halfTile + i, group.yz);
                uint addr = (row * 3 * channels + 2 * channels + head * 32 + (column & ~1u)) * 2;
                uint bits = row == 0xffffffffu ? 0 : qkv.Load(addr);
                values[i / 2] |= ((bits >> (16 * (column % 2))) & 65535) << (16 * (i % 2));
            }
#endif
            context[j] = matrixMultiplyAdd(probs, values, context[j]);
        }
    }
    float inverse = rcp(sum + WaveReadLaneAt(sum, lane ^ 16));
    [unroll] for (uint i = 0; i < 8; ++i) {
        uint queryInTile = halfTile + i, row = imageRow(16 * wave + queryInTile, group.yz);
        float scale = WaveReadLaneAt(inverse, queryInTile);
        [unroll] for (uint j = 0; j < 2; ++j) {
            uint bits = f32tof16(context[j].element[i] * scale);
            uint pair = bits | (WaveReadLaneAt(bits, lane ^ 1) << 16);
            if (row != 0xffffffffu && local % 2 == 0)
                output.Store((row * channels + head * 32 + j * 16 + local) * 2, pair);
        }
    }
}
