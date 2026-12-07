// SPDX-License-Identifier: GPL-3.0-only
#include "VfgAmdWaveMatrix.hlsli"
#include "VfgAmdMatrixLayoutProbe.hlsli"

cbuffer Shape : register(b0) { uint windowCount, channels, headCount, motionChannels, height, width, shift; }
ByteAddressBuffer qkv : register(t0);
ByteAddressBuffer coordinates : register(t1);
ByteAddressBuffer masks : register(t2);
RWByteAddressBuffer appearance : register(u0);
RWByteAddressBuffer motion : register(u1);
groupshared uint4 queries[64][4], keys[64][4], values[64][4];
groupshared uint positions[64][4];

uint imagePixel(uint window, uint token) {
    uint windowsX = (width + 6) / 7, paddedW = windowsX * 7, paddedH = ((height + 6) / 7) * 7;
    uint x = ((window % windowsX) * 7 + token % 7 + shift) % paddedW - (paddedW - width) / 2;
    uint y = ((window / windowsX) * 7 + token / 7 + shift) % paddedH - (paddedH - height) / 2;
    return token < 49 && x < width && y < height ? y * width + x : width * height;
}

void storeChannelPair(uint dst, uint positionRow, uint channel, float2 value) {
    if (channel >= channels) {
        uint bits = coordinates.Load((positionRow * motionChannels + channel - channels) * 2);
        value -= f16tof32(uint2(bits & 65535, bits >> 16));
    }
    uint2 packed = f32tof16(value);
    uint word = packed.x | (packed.y << 16);
    if (channel < channels) appearance.Store((dst * channels + channel) * 2, word);
    else motion.Store((dst * motionChannels + channel - channels) * 2, word);
}

[WaveSize(32)] [numthreads(128, 1, 1)]
void main(uint3 group : SV_GroupID, uint thread : SV_GroupIndex) {
    uint lane = WaveGetLaneIndex(), wave = thread / 32;
    if (height == 0) {
        if (wave == 0) verifyMatrixLayout(lane, appearance);
        return;
    }
    uint head = group.x, window = group.y, frame = group.z, area = width * height;
    uint stride = area + uint(width % 7 != 0 || height % 7 != 0);
    [unroll] for (uint step = 0; step < 2; ++step) {
        uint item = thread + 128 * step, token = item / 4, part = item % 4;
        uint pixel = imagePixel(window, token);
        uint offset = (pixel * 3 * channels + head * 32 + part * 8) * 2;
        uint own = frame * stride * 6 * channels + offset, other = (1 - frame) * stride * 6 * channels + offset;
        queries[token][part] = token < 49 ? qkv.Load4(own) : 0;
        keys[token][part] = token < 49 ? qkv.Load4(other + channels * 2) : 0;
        values[token][part] = token < 49 ? qkv.Load4(other + channels * 4) : 0;
        positions[token][part] = token < 49 ? coordinates.Load(((window * 49 + token) * motionChannels + head * 8 + part * 2) * 2) : 0;
    }
    GroupMemoryBarrierWithGroupSync();
    uint local = lane % 16, halfTile = lane / 16, query = wave * 16 + local;
    uint2 mask = query < 49 ? masks.Load2((window * 49 + query) * 8) : 0;
    MatrixAccumulator scores[4];
    float maximum = -1e30;
    [unroll] for (uint tile = 0; tile < 4; ++tile) {
        uint key = tile * 16 + local;
        MatrixAccumulator score = matrixMultiplyAdd(keys[key][halfTile], queries[query][halfTile], (MatrixAccumulator)0);
        score = matrixMultiplyAdd(keys[key][2 + halfTile], queries[query][2 + halfTile], score);
        [unroll] for (uint i = 0; i < 8; ++i) {
            uint column = 16 * tile + 8 * halfTile + i;
            bool masked = ((mask[column / 32] >> (column % 32)) & 1) != 0;
            float value = column < 49 ? score.element[i] - 100.0 * masked : -1e30;
            scores[tile].element[i] = value;
            maximum = max(maximum, value);
        }
    }
    maximum = max(maximum, WaveReadLaneAt(maximum, lane ^ 16));
    MatrixAccumulator context[3];
    [unroll] for (uint j = 0; j < 3; ++j) context[j] = (MatrixAccumulator)0;
    float sum = 0;
    [unroll] for (uint tile = 0; tile < 4; ++tile) {
        uint4 probabilities = 0;
        [unroll] for (uint i = 0; i < 8; ++i) {
            float p = exp(scores[tile].element[i] - maximum);
            probabilities[i / 2] |= f32tof16(p) << (16 * (i % 2));
            sum += p;
        }
        // Two appearance fragments and one position fragment share the same softmax.
        [unroll] for (uint j = 0; j < 3; ++j) {
            uint4 fragment = 0;
            [unroll] for (uint i = 0; i < 8; ++i) {
                uint row = 16 * tile + halfTile * 8 + i, column = j * 16 + local;
                uint word = j < 2 ? values[row][column / 8][(column % 8) / 2] : positions[row][(local % 8) / 2];
                fragment[i / 2] |= ((word >> (16 * (column % 2))) & 65535) << (16 * (i % 2));
            }
            context[j] = matrixMultiplyAdd(probabilities, fragment, context[j]);
        }
    }
    float inverseSum = rcp(sum + WaveReadLaneAt(sum, lane ^ 16));
    [unroll] for (uint i = 0; i < 8; ++i) {
        uint row = halfTile * 8 + i, token = wave * 16 + row;
        uint pixel = imagePixel(window, token);
        float norm = WaveReadLaneAt(inverseSum, row);
        [unroll] for (uint j = 0; j < 3; ++j) {
            float a = context[j].element[i] * norm, b = WaveReadLaneAt(a, lane ^ 1);
            if (pixel < area && (local % 2) == 0 && (j < 2 || local < 8))
                storeChannelPair(frame * area + pixel, window * 49 + token, head * 40 + j * 16 + local, float2(a, b));
        }
    }
}
