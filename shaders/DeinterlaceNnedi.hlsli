// The line between two lines of a field, guessed by a small trained network that looks at
// 32x4 samples around it. HLSL port of the predictor in FFmpeg libavfilter/vf_nnedi.c (n9.0.2)
// for one network size, with its rounding left to the caller. Beside the picture the last sample
// repeats (there: mirrored), and the check for level stripes was added.
// Copyright (C) 2010-2011 Kevin Stone
// Copyright (C) 2016 Paul B Mahol
// Licensed under GPL-2.0-or-later; see THIRD_PARTY_NOTICES.md.
#include "DeinterlaceNnediWeights.hlsli"

// above: the pixel over the missing one, in lines of the field. Values are 0..255.
// Second value: how far to use it. Fine level stripes turn over with every line; the network
// then sees slanted edges that are not there, and the plain filter comes closer.
float2 nnediLine(Texture2D<float2> field, float2 fieldSize, int2 above)
{
    const float2 corner = float2(above - int2(15, 1)) + 1;
    float4 s[kVectors];
    float sum = 0, squares = 0;
    [unroll] for (uint i = 0; i < kVectors; ++i) {
        s[i] = 255 * field.GatherRed(pointClamp, (corner + float2(i % 16, i / 16) * 2) / fieldSize);
        sum += dot(s[i], 1);
        squares += dot(s[i], s[i]);
    }
    float turns = 0, steps = 0;
    [unroll] for (uint c = 0; c < 16; ++c) {
        // From line to line, two samples side by side.
        const float2 a = s[c].xy - s[c].wz, b = s[c + 16].wz - s[c].xy, d = s[c + 16].xy - s[c + 16].wz;
        turns += dot(min(min(abs(a), abs(b)), abs(d)), float2(and(a * b < 0, b * d < 0)));
        steps += dot(max(max(abs(a), abs(b)), abs(d)), 1);
    }
    const float use = saturate((0.2 - turns / (steps + 64)) / 0.15);
    if (use <= 0) return 0;
    const float mean = sum / (4 * kVectors), variance = squares / (4 * kVectors) - mean * mean;
    if (variance < 1e-3) return float2(mean, use);
    const float deviation = sqrt(variance);
    [unroll] for (uint j = 0; j < kVectors; ++j) s[j] = (s[j] - mean) / deviation;

    // Unrolled, the weights are part of the code; read from the arrays they took four times as long on an RTX 5070 Ti.
    float value = 0, total = 0;
    [unroll] for (uint n = 0; n < kNeurons; ++n) {
        float softmax = kSoftmaxBias[n / 4][n % 4], elliott = kElliottBias[n / 4][n % 4];
        [unroll] for (uint k = 0; k < kVectors; ++k) {
            softmax += dot(kSoftmax[n * kVectors + k], s[k]);
            elliott += dot(kElliott[n * kVectors + k], s[k]);
        }
        const float weight = exp(clamp(softmax, -80, 80));
        value += weight * elliott / (1 + abs(elliott));
        total += weight;
    }
    return float2(mean + 5 * deviation * value / total, use);
}
