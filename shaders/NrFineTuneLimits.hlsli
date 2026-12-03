#ifndef VEYRA_NR_FINE_TUNE_LIMITS
#define VEYRA_NR_FINE_TUNE_LIMITS

#include "NrCorrection.hlsli"

static const float3 kNrFineTuneLuma = float3(0.2126, 0.7152, 0.0722);

float2 NrLookChroma(float3 rgb, float y) {
    return float2((rgb.b - y) / 1.8556, (rgb.r - y) / 1.5748);
}

float3 NrLookRgb(float y, float2 chroma) {
    const float r = 1.5748 * chroma.y;
    const float b = 1.8556 * chroma.x;
    const float g = -(r * kNrFineTuneLuma.r + b * kNrFineTuneLuma.b) / kNrFineTuneLuma.g;
    return y + float3(r, g, b);
}

float3 NrLookFromLumaChroma(float y, float2 chroma, bool hdr) {
    const float3 result = NrLookRgb(y, chroma);
    if (all(result >= 0)) return result;

    // Keep the adjusted luma when a channel crosses the gamut boundary.
    // Signed Rec.709 is valid for HDR as long as its BT.2020 color is valid.
    const float3 gamut = hdr ? NrTo2020(result) : result;
    const float minimum = min(gamut.r, min(gamut.g, gamut.b));
    if (minimum >= 0) return result;
    return y > 0 ? y + (result - y) * saturate(y / (y - minimum)) : (hdr ? result : 0);
}

float3 NrLimitLook(float3 original, float3 candidate, bool hdr,
                   float maxBrighten, float maxDarken, float maxChroma) {
    if (maxBrighten == 0 && maxDarken == 0 && maxChroma == 0) return candidate;
    if (!all(isfinite(candidate))) return original;

    const float unit = NrUnit(hdr);
    const float originalY = dot(original, kNrFineTuneLuma);
    const float candidateY = dot(candidate, kNrFineTuneLuma);
    // A small reference near black keeps relative stops defined at zero.
    const float anchor = max(originalY, unit * 0.0001);
    float limitY = candidateY;
    if (maxBrighten > 0) limitY = min(limitY, originalY + anchor * (exp2(maxBrighten) - 1));
    if (maxDarken > 0) limitY = max(limitY, originalY - anchor * (1 - exp2(-maxDarken)));

    const float2 originalChroma = NrLookChroma(original, originalY);
    const float2 chroma = NrLookChroma(candidate, candidateY);
    const float2 change = chroma - originalChroma;
    const float chromaLimit = maxChroma * unit;
    const float sizeSquared = dot(change, change);
    const bool limitColor = maxChroma > 0 && sizeSquared > chromaLimit * chromaLimit;
    if (limitY == candidateY && !limitColor) return candidate;
    const float2 limitChroma = limitColor ? originalChroma + change * (chromaLimit * rsqrt(sizeSquared)) : chroma;
    const float3 mapped = NrLookFromLumaChroma(limitY, limitChroma, hdr);
    if (maxChroma == 0) return mapped;
    const float2 mappedChange = NrLookChroma(mapped, limitY) - originalChroma;
    if (dot(mappedChange, mappedChange) <= chromaLimit * chromaLimit * 1.000002) return mapped;

    // A fixed-luma gamut repair can shift away from the original chroma.
    // When that exceeds the budget, shorten the requested RGB change along
    // its source ray. The gamut, exposure interval and chroma ball are convex.
    const float3 target = NrLookRgb(limitY, limitChroma);
    const float3 startGamut = max(0, hdr ? NrTo2020(original) : original);
    const float3 targetGamut = hdr ? NrTo2020(target) : target;
    const float3 extents = select(targetGamut < 0,
        startGamut / max(startGamut - targetGamut, 1e-20), 1);
    return lerp(original, target, min(extents.r, min(extents.g, extents.b)));
}

#endif
