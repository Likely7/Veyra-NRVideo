// SPDX-License-Identifier: GPL-3.0-only
// Shot-change test for one RIFE input pair (RifeDmlBackend), motion compensated.
// Mode 0: coalesced 2D box-average directly from packed R8G8B8A8 inputTex (1 threadgroup
// per 128x72 cell with WaveActiveSum -> 100% exact box average, 3x less bandwidth, 0 stride stalls).
// Mode 1: matches 32 blocks of 16x18 within +-12 x +-6 px. Mode 2: median decision.

cbuffer Constants : register(b0)
{
    uint width;          // colour frame
    uint height;
    uint paddedWidth;    // model tensor
    uint paddedHeight;
    uint mode;
    uint current;        // luma slot of this frame (0/1); the other holds A
    uint compare;        // 0 when the pair has no valid A: never a cut
    float threshold;     // median best-match error (0..1) above which a pair is a cut
};

Texture2D<float4> inputTex : register(t0);   // packed RGBA8 colour frame (mode 0)
RWByteAddressBuffer planes : register(u0);   // unused in mode 0 (kept for table layout)
RWByteAddressBuffer work : register(u1);     // luma[2][128*72], errors[32]
RWByteAddressBuffer flags : register(u2);

static const uint kW = 128;
static const uint kH = 72;
static const uint kPixels = kW * kH;
static const uint kBlockW = 16;
static const uint kBlockH = 18;
static const uint kBlocks = (kW / kBlockW) * (kH / kBlockH);   // 32
static const int kRangeX = 12;
static const int kRangeY = 6;
static const uint kWindowW = kBlockW + 2 * kRangeX;   // 40
static const uint kWindowH = kBlockH + 2 * kRangeY;   // 30
static const uint kCandidates = (kRangeX + 1) * (kRangeY + 1);   // steps of 2: 13 x 7

groupshared float blockA[kBlockW * kBlockH];
groupshared float windowB[kWindowW * kWindowH];
groupshared float candidate[256];

float lumaLoad(uint slot, uint x, uint y) { return asfloat(work.Load((slot * kPixels + y * kW + x) * 4)); }

[numthreads(256, 1, 1)]
void main(uint3 group : SV_GroupID, uint index : SV_GroupIndex)
{
    if (mode == 0) {
        const uint x = group.x, y = group.y;
        if (x >= kW || y >= kH) return;
        const uint i = y * kW + x;
        const uint x0 = x * width / kW, x1 = max(x0 + 1, (x + 1) * width / kW);
        const uint y0 = y * height / kH, y1 = max(y0 + 1, (y + 1) * height / kH);
        const uint cellW = x1 - x0;
        const uint cellPixels = cellW * (y1 - y0);
        float sum = 0.0;
        for (uint k = index; k < cellPixels; k += 256u) {
            const uint xx = x0 + (k % cellW);
            const uint yy = y0 + (k / cellW);
            const float3 rgb = inputTex.Load(int3(xx, yy, 0)).rgb;
            sum += 0.299 * rgb.r + 0.587 * rgb.g + 0.114 * rgb.b;
        }
        const float wsum = WaveActiveSum(sum);
        const uint laneCount = WaveGetLaneCount();
        if (WaveIsFirstLane()) candidate[index / laneCount] = wsum;
        GroupMemoryBarrierWithGroupSync();
        if (index == 0) {
            const uint waves = (256u + laneCount - 1u) / laneCount;
            float total = 0.0;
            for (uint w = 0; w < waves; ++w) total += candidate[w];
            work.Store((current * kPixels + i) * 4, asuint(total / float(cellPixels)));
        }
        return;
    }
    if (mode == 1) {
        const uint previous = 1 - current;
        const uint bx = (group.x % (kW / kBlockW)) * kBlockW, by = (group.x / (kW / kBlockW)) * kBlockH;
        for (uint k = index; k < kBlockW * kBlockH; k += 256)
            blockA[k] = lumaLoad(previous, bx + k % kBlockW, by + k / kBlockW);
        for (uint k = index; k < kWindowW * kWindowH; k += 256) {
            const int wx = int(bx) - kRangeX + int(k % kWindowW), wy = int(by) - kRangeY + int(k / kWindowW);
            windowB[k] = (wx >= 0 && wy >= 0 && wx < int(kW) && wy < int(kH)) ? lumaLoad(current, uint(wx), uint(wy)) : 0;
        }
        GroupMemoryBarrierWithGroupSync();
        float error = 1e9;
        if (index < kCandidates) {
            const int dx = -kRangeX + 2 * int(index % (kRangeX + 1)), dy = -kRangeY + 2 * int(index / (kRangeX + 1));
            if (int(bx) + dx >= 0 && int(by) + dy >= 0 && int(bx) + dx + int(kBlockW) <= int(kW) && int(by) + dy + int(kBlockH) <= int(kH)) {
                float sad = 0;
                for (uint k = 0; k < kBlockW * kBlockH; ++k) {
                    const uint kx = k % kBlockW, ky = k / kBlockW;
                    sad += abs(blockA[k] - windowB[(uint(dy + kRangeY) + ky) * kWindowW + uint(dx + kRangeX) + kx]);
                }
                error = sad / float(kBlockW * kBlockH);
            }
        }
        candidate[index] = error;
        GroupMemoryBarrierWithGroupSync();
        if (index == 0) {
            float best = 1e9;
            for (uint c = 0; c < kCandidates; ++c) best = min(best, candidate[c]);
            work.Store((2 * kPixels + group.x) * 4, asuint(best));
        }
        return;
    }
    if (index != 0) return;
    if (compare == 0) {
        flags.Store2(0, uint2(0u, 0u));
        flags.Store(8, asuint(0.0f));
        return;
    }
    float v[kBlocks];
    for (uint b = 0; b < kBlocks; ++b) v[b] = asfloat(work.Load((2 * kPixels + b) * 4));
    for (uint i = 1; i < kBlocks; ++i) {
        const float key = v[i];
        int j = int(i) - 1;
        while (j >= 0 && v[j] > key) { v[j + 1] = v[j]; --j; }
        v[j + 1] = key;
    }
    const float median = 0.5 * (v[kBlocks / 2 - 1] + v[kBlocks / 2]);
    const bool cut = median > threshold;
    flags.Store2(0, uint2(cut ? 1u : 0u, 0u));
    flags.Store(8, asuint(median));
    if (cut) {
        uint previousCount;
        flags.InterlockedAdd(16, 1, previousCount);
    }
}
