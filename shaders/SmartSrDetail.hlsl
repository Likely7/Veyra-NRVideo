// SmartSrDetail: how fine the detail in a video file is (pipeline/SmartSrFile.h). A file that
// was enlarged before it was compressed no longer fits a scaler, but its edges stay as wide as
// the enlargement made them, and what compression adds above that is not tied to them. One group
// takes one window of 64 samples along a row or a column. For each of four heights: L is the line
// without anything above that height, S is L with both sides of every edge pulled to their extremes,
// Q is what S has above it. Writes the sums of (line - L) * Q and Q * Q over the samples with an
// edge. Rows first, then columns; two elements per window, two heights in each.
#include "SmartSrCoding.hlsli"

Texture2D<float4> sourceTex : register(t0);      // linear SR stage input
RWStructuredBuffer<float4> detail : register(u0);

cbuffer SmartSrDetailConstants : register(b0)
{
    uint sourceWidth;
    uint sourceHeight;
    uint lines;         // lines probed along each axis
    uint rowWindows;    // windows in one row
    uint columnWindows; // windows in one column
    uint shift;         // moves lines and windows from probe to probe
    uint domain;        // SmartSrCoding.hlsli: 0 sRGB (SDR), 1 PQ (HDR10)
};

static const int kSamples = 64;     // kSmartSrDetailSamples
static const int kReach = 3;        // kSmartSrDetailReach
static const int kMargin = 27;      // kSmartSrDetailMargin: 2 * 12 taps + kReach
static const float kEdge = 0.05;    // kSmartSrDetailEdge
// Low pass at 720, 900, 1080 and 1440 of 2160 lines: sinc in a cos^2 window, middle tap first.
static const float kTaps[4][13] = {
    { 0.3330502, 0.2714286, 0.1298279, 0.0000000, -0.0539866, -0.0373099, 0.0000000, 0.0173022, 0.0111101, 0.0000000, -0.0034634, -0.0014340, 0.0000000 }, // 720
    { 0.4167792, 0.3030784, 0.0750402, -0.0656099, -0.0540471, 0.0111629, 0.0297312, 0.0051767, -0.0111225, -0.0054025, 0.0020018, 0.0016013, 0.0000000 }, // 900
    { 0.4999727, 0.3136680, 0.0000000, -0.0927563, 0.0000000, 0.0431161, 0.0000000, -0.0199948, 0.0000000, 0.0076379, 0.0000000, -0.0016572, 0.0000000 }, // 1080
    { 0.6667019, 0.2716736, -0.1299452, 0.0000000, 0.0540353, -0.0373436, 0.0000000, 0.0173178, -0.0111201, 0.0000000, 0.0034665, -0.0014353, 0.0000000 }, // 1440
};
static const int kExtreme[4] = { 3, 2, 2, 2 };  // samples from an edge to its extremes: 2160 / height, rounded

groupshared float gLuma[kSamples + 2 * kMargin];
groupshared float gLow[kSamples + 2 * kMargin];
groupshared float gSharp[kSamples + 2 * kMargin];
groupshared float2 gSum[4][kSamples];

float LowPass(int at, uint height)
{
    float v = gLuma[at] * kTaps[height][0];
    for (int k = 1; k <= 12; ++k) {
        v += (gLuma[at - k] + gLuma[at + k]) * kTaps[height][k];
    }
    return v;
}

float LowPassSharp(int at, uint height)
{
    float v = gSharp[at] * kTaps[height][0];
    for (int k = 1; k <= 12; ++k) {
        v += (gSharp[at - k] + gSharp[at + k]) * kTaps[height][k];
    }
    return v;
}

[numthreads(64, 1, 1)]
void main(uint3 group : SV_GroupID, uint t : SV_GroupIndex)
{
    // The windows of all rows, then of all columns.
    const uint rowCount = lines * rowWindows;
    const uint index = group.x;
    const bool column = index >= rowCount;
    const uint per = column ? columnWindows : rowWindows;
    const uint inAxis = column ? index - rowCount : index;
    const uint across = column ? sourceWidth : sourceHeight;
    const uint along = column ? sourceHeight : sourceWidth;
    // pipeline/SmartSrFile.h smartSrDetailLine / smartSrDetailStart
    const uint spare = along - 1 - per * kSamples;
    const uint place = across / 20 + ((inAxis / per) * 16 + shift % 16) * (across * 9 / 10) / (lines * 16);
    const int start = int((inAxis % per) * kSamples + (shift * 7) % (spare + 1)) - kMargin;

    // Two samples a thread cover the 64 of the window and the margin on both sides.
    int i;
    for (i = int(t); i < kSamples + 2 * kMargin; i += kSamples) {
        const uint at = uint(clamp(start + i, 0, int(along) - 1));
        gLuma[i] = SmartSrCodedLuma(SmartSrEncode(sourceTex[column ? uint2(place, at) : uint2(at, place)].rgb, domain), domain);
    }
    [unroll]
    for (uint h = 0; h < 4; ++h) {
        const int s = kExtreme[h];
        GroupMemoryBarrierWithGroupSync();
        for (i = int(t) + 12; i < kSamples + 2 * kMargin - 12; i += kSamples) {
            gLow[i] = LowPass(i, h);
        }
        GroupMemoryBarrierWithGroupSync();
        for (i = int(t) + 12 + kReach; i < kSamples + 2 * kMargin - 12 - kReach; i += kSamples) {
            const float a = gLow[i - s], b = gLow[i], c = gLow[i + s], bend = a + c - 2.0 * b;
            gSharp[i] = bend < 0.0 ? max(max(a, b), c) : bend > 0.0 ? min(min(a, b), c) : b;
        }
        GroupMemoryBarrierWithGroupSync();
        const int x = int(t) + kMargin;
        const float a = gLow[x - s], b = gLow[x], c = gLow[x + s];
        const float want = max(max(a, b), c) - min(min(a, b), c) > kEdge ? gSharp[x] - LowPassSharp(x, h) : 0.0;
        gSum[h][t] = float2((gLuma[x] - b) * want, want * want);
    }
    GroupMemoryBarrierWithGroupSync();
    if (t < 2) {
        float4 sums = 0.0;
        for (int n = 0; n < kSamples; ++n) {
            sums += float4(gSum[t * 2][n], gSum[t * 2 + 1][n]);
        }
        detail[index * 2 + t] = sums;
    }
}
