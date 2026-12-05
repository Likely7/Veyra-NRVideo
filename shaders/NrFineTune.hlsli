#ifndef VEYRA_NR_FINE_TUNE
#define VEYRA_NR_FINE_TUNE

#include "NrFineTuneLimits.hlsli"

struct NrLookRing {
    float delta;
    float minSource;
    float maxSource;
    float2 gradient;
    float2 matchedDelta;
    float2 matchedWeight;
};

NrLookRing NrSampleLookRing(int2 center, int2 last, int radius,
                           float baseY, float centerDelta, float sampleScale,
                           float unit, bool stacked, bool collectHalo) {
    static const int2 axis[4] = {
        int2(-1, 0), int2(1, 0), int2(0, -1), int2(0, 1)
    };
    NrLookRing ring = (NrLookRing)0;
    ring.delta = 0.5 * centerDelta;
    ring.minSource = ring.maxSource = baseY;
    float4 sourceSamples = baseY;
    float sum = 0.5;
    [unroll] for (int k = 0; k < 4; ++k) {
        const int2 q = clamp(center + axis[k] * radius, 0, last);
        const float3 input = nrInput[q].rgb;
        const float3 output = stacked ? baseTex[q].rgb : nrFinal[q].rgb;
        const float sourceY = dot(stacked ? output : input, kNrFineTuneLuma);
        float3 delta = output - input;
        if (!isfinite(sourceY) || !all(isfinite(delta))) continue;
        ring.minSource = min(ring.minSource, sourceY);
        ring.maxSource = max(ring.maxSource, sourceY);

        // Use the original image's edge rather than the model's new detail.
        // A relative floor gives SDR and scRGB the same edge selectivity.
        const float edge = abs(sourceY - baseY) / max(unit * 0.0625, max(abs(baseY), abs(sourceY)));
        const float weight = 1 / (1 + 16 * edge);
        if (darken != 1 || brighten != 1) delta = min(delta, 0) * darken + max(delta, 0) * brighten;
        const float lumaChange = sampleScale * dot(delta, kNrFineTuneLuma);
        ring.delta += lumaChange * weight;
        sum += weight;
        [branch] if (collectHalo) {
            sourceSamples[k] = sourceY;
            const float matched = 1 - smoothstep(0.04, 0.18, edge);
            ring.matchedDelta[k / 2] += lumaChange * matched;
            ring.matchedWeight[k / 2] += matched;
        }
    }
    ring.delta /= sum;
    ring.gradient = abs(sourceSamples.yw - sourceSamples.xz);
    return ring;
}

float3 NrShapeLook(float3 original, float3 candidate, bool hdr, int2 center, int2 last,
                   float preShapeDelta, float sampleGain, bool stacked) {
    if (all(original == candidate)) return candidate;
    if (!all(isfinite(candidate))) return original;

    const float unit = NrUnit(hdr);
    const float baseY = dot(original, kNrFineTuneLuma);
    const float candidateY = dot(candidate, kNrFineTuneLuma);
    const float deltaY = candidateY - baseY;
    float shapedY = deltaY;
    float lowDelta = deltaY;
    float minSource = baseY;
    float maxSource = baseY;
    NrLookRing nearRing = (NrLookRing)0;
    NrLookRing broadRing = (NrLookRing)0;

    const float nearGain = fineClarity - fineTexture;
    const float broadGain = fineTone - fineClarity;
    const bool removeHalo = fineDarkHalo > 0 || fineBrightHalo > 0;
    [branch] if (fineTexture != 1 || nearGain != 0 || broadGain != 0 || removeHalo) {
        // Vary the bands of the accepted residual. Match their overall scale
        // to the current center after correction/protection, so neighboring
        // raw NR never cancels out an existing center-pixel protection.
        const float reference = abs(preShapeDelta) > unit * 1e-6 ? deltaY / preShapeDelta : 0;
        const float sampleScale = sampleGain * clamp(reference, 0, 4);
        // Scale spatial band separation proportionally above 720p so 1080p/1440p/4K
        // have consistent macro-tone and clarity separation (<=720p stays exact 1x).
        const float resScale = max(1.0, float(last.y + 1) / 720.0);
        const int nearStep = max(1, int(round(resScale)));
        const int broadStep = max(2, int(round(2.0 * fineRadius * resScale)));
        shapedY = deltaY * fineTexture;
        [branch] if (nearGain != 0 || removeHalo) {
            nearRing = NrSampleLookRing(center, last, nearStep, baseY, deltaY, sampleScale, unit, stacked, removeHalo);
            shapedY += nearGain * nearRing.delta;
            minSource = nearRing.minSource;
            maxSource = nearRing.maxSource;
        }
        [branch] if (broadGain != 0 || removeHalo) {
            broadRing = NrSampleLookRing(center, last, broadStep, baseY, deltaY, sampleScale, unit, stacked, removeHalo);
            lowDelta = broadRing.delta;
            shapedY += broadGain * lowDelta;
            minSource = min(minSource, broadRing.minSource);
            maxSource = max(maxSource, broadRing.maxSource);
        }
    }

    float zoneGain = 1;
    [branch] if (fineShadows != 1 || fineMidtones != 1 || fineHighlights != 1) {
        const float luminance = max(0, baseY / unit);
        const float shadow = 1 - smoothstep(0.035, 0.25, luminance);
        const float highlight = smoothstep(0.45, 0.95, luminance);
        zoneGain = shadow * fineShadows + (1 - shadow - highlight) * fineMidtones + highlight * fineHighlights;
    }
    shapedY = shapedY == deltaY && zoneGain == 1 ? candidateY : baseY + shapedY * zoneGain;
    if (removeHalo) {
        // Only repair overshoot around source edges. Preserve the broad NR
        // lighting change on both sides, even when it is intentional.
        const float sourceSpan = maxSource - minSource;
        const float contrast = sourceSpan / max(unit * 0.0625, max(abs(minSource), abs(maxSource)));
        const float edge = smoothstep(0.06, 0.30, contrast);
        const float margin = 0.002 * unit + 0.02 * sourceSpan;
        // Parallel taps can repeat the same long halo. Estimate the intended
        // lighting change from source-matched taps across the edge instead.
        const float2 nearGradient = nearRing.gradient;
        const float2 normal = dot(nearGradient, nearGradient) > 1e-8 * unit * unit ? nearGradient : broadRing.gradient;
        const float matched = dot(normal, nearRing.matchedWeight + broadRing.matchedWeight);
        const float edgeDelta = matched > 1e-6 * unit
            ? dot(normal, nearRing.matchedDelta + broadRing.matchedDelta) / matched
            : lowDelta;
        const float broad = edgeDelta * fineTone * zoneGain;
        shapedY -= fineBrightHalo * edge * max(0, shapedY - (maxSource + broad + margin));
        shapedY += fineDarkHalo * edge * max(0, (minSource + broad - margin) - shapedY);
    }

    const float2 baseChroma = NrLookChroma(original, baseY);
    float2 chroma = NrLookChroma(candidate, candidateY);
    if (zoneGain != 1) chroma = baseChroma + (chroma - baseChroma) * zoneGain;
    [branch] if (fineHue != 1) {
        const float confidence = smoothstep(unit * 0.002, unit * 0.015, min(length(baseChroma), length(chroma)));
        if (confidence > 0) {
            const float angle = atan2(baseChroma.x * chroma.y - baseChroma.y * chroma.x, dot(baseChroma, chroma));
            const float turn = (clamp(angle * fineHue, -3.14159265, 3.14159265) - angle) * confidence;
            float sine, cosine;
            sincos(turn, sine, cosine);
            chroma = float2(cosine * chroma.x - sine * chroma.y, sine * chroma.x + cosine * chroma.y);
        }
    }
    if (shapedY == candidateY && zoneGain == 1 && fineHue == 1) return candidate;
    return NrLookFromLumaChroma(shapedY, chroma, hdr);
}

#endif
