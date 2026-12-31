// The line between two lines of a field, guessed by a small trained network that looks at
// 32x4 samples around it. HLSL port of the predictor in FFmpeg libavfilter/vf_nnedi.c (n9.0.2)
// for one network size, with its rounding left to the caller. Beside the picture the last sample
// repeats (there: mirrored).
// Copyright (C) 2010-2011 Kevin Stone
// Copyright (C) 2016 Paul B Mahol
// Licensed under GPL-2.0-or-later; see THIRD_PARTY_NOTICES.md.
#include "DeinterlaceNnediWeights.hlsli"

// Both from DeinterlaceNnediShare.hlsl, one row per line of the field.
Texture2D<float> nnediShare : register(t3);   // how much of the guess the missing line takes
Texture2D<float> fieldLines : register(t4);   // the lines there are, 0..255
SamplerState pointClamp : register(s0);

// above: the sample over the missing one, in lines of the field.
float nnediGuess(int2 above)
{
    const float2 size = float2(width, height / 2), corner = float2(above - int2(15, 1)) + 1;
    float4 s[kVectors];
    float sum = 0;
    [unroll] for (uint i = 0; i < kVectors; ++i) {
        s[i] = fieldLines.GatherRed(pointClamp, (corner + float2(i % 16, i / 16) * 2) / size);
        sum += dot(s[i], 1);
    }
    const float mean = sum / (4 * kVectors);
    float squares = 0;
    [unroll] for (uint m = 0; m < kVectors; ++m) {
        s[m] -= mean;
        squares += dot(s[m], s[m]);
    }
    const float variance = squares / (4 * kVectors);
    if (variance < 1e-3) return mean;
    const float deviation = sqrt(variance);
    [unroll] for (uint j = 0; j < kVectors; ++j) s[j] /= deviation;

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
    return mean + 5 * deviation * value / total;
}
