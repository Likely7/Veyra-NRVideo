// Beauty node, final step: one pass over this frame's region.
//
//   P  = the node input with the original restored inside the faces (or already
//        restored in BeautyLiquify when kBeautySkipRestoreInApply is set)
//   B  = a * I + b, the guided-filter result of P's perceptual copy I (coefficients
//        from the statistics grid, bilinear)
//   SkinSoft smoothing + variance-adaptive GPUPixel blend on skin outside
//   eyes/brows/lips; followed by optional perceptual makeup (midfaceHighlight,
//   eyelinerBoost, lipTint) strictly weighted by BeautyTargetWeight.
#include "Beauty.hlsli"

Texture2D<float4> Input : register(t0);
Texture2D<float4> Original : register(t1);
StructuredBuffer<BeautyFace> Faces : register(t2);
ByteAddressBuffer Roi : register(t3);
Texture2D<float4> Coefficients : register(t4);
RWTexture2D<float4> Output : register(u0);

float BeautyUpperEyelidDistance(uint base, uint eyeOffset, float2 p, float2 size, out bool onUpperSide, float2 up) {
    // Vertices 8..15 -> 0 of kShapeLeftEye / kShapeRightEye trace the upper lash arc.
    const uint indices[9] = { 8u, 9u, 10u, 11u, 12u, 13u, 14u, 15u, 0u };
    float minD2 = 1e30;
    float2 bestDiff = float2(0.0, 0.0);
    for (uint k = 0; k < 8u; ++k) {
        const float2 a = Shapes[base + eyeOffset + indices[k]] * size;
        const float2 b = Shapes[base + eyeOffset + indices[k + 1u]] * size;
        const float2 ab = b - a;
        const float2 ap = p - a;
        const float t = saturate(dot(ap, ab) / max(dot(ab, ab), 1e-12));
        const float2 diff = p - (a + ab * t);
        const float d2 = dot(diff, diff);
        if (d2 < minD2) { minD2 = d2; bestDiff = diff; }
    }
    onUpperSide = dot(bestDiff, up) >= -0.35;
    return sqrt(minD2);
}

float3 applyPerceptualMakeup(StructuredBuffer<BeautyFace> faces, float2 p, float3 perceptual, float skinOnlyMask, float featureMask) {
    float3 c = perceptual;
    const uint count = min(faces[0].meta.x, kBeautyMaxFaces);
    const float2 size = float2(bWidth, bHeight);
    for (uint i = 0; i < count; ++i) {
        const BeautyFace f = faces[1 + i];
        const float w = f.shape.w * BeautyTargetWeight(i);
        if (f.shape.z < bMinConfidence || w <= 0.001) continue;
        const uint base = i * kShapeEntries;
        const float faceW = BeautyFaceWidth(f);
        const float faceH = max(2.0 * f.box.w * bHeight, 1.0);
        const float2 right = f.shape.xy;
        const float2 up = float2(f.shape.y, -f.shape.x);
        const bool hasMesh = Shapes[base].x >= 0.5;

        // 1. Midface highlight + under-eye dark-circle / tear-trough brightening (skin only).
        if (bMidfaceHighlight > 0.0) {
            const float2 boxCenter = f.box.xy * size;
            const float2 cheekL = hasMesh ? Shapes[base + kShapeCheekLeft] * size : (boxCenter - right * (0.18 * faceW) - up * (0.04 * faceH));
            const float2 cheekR = hasMesh ? Shapes[base + kShapeCheekRight] * size : (boxCenter + right * (0.18 * faceW) - up * (0.04 * faceH));
            const float2 eyeL = hasMesh ? Shapes[base + kShapeEyeLeftCenter] * size : (boxCenter - right * (0.19 * faceW) + up * (0.13 * faceH));
            const float2 eyeR = hasMesh ? Shapes[base + kShapeEyeRightCenter] * size : (boxCenter + right * (0.19 * faceW) + up * (0.13 * faceH));
            const float2 bridge = hasMesh
                ? lerp(Shapes[base + kShapeNoseBridge], Shapes[base + kShapeNoseTip], 0.45) * size
                : (boxCenter + up * (0.05 * faceH));
            const float rCheek = max(0.15 * faceW, 2.0);
            const float2 dL = p - cheekL, dR = p - cheekR;
            const float wCheekL = pow(saturate(1.0 - dot(dL, dL) / (rCheek * rCheek)), 2.0);
            const float wCheekR = pow(saturate(1.0 - dot(dR, dR) / (rCheek * rCheek)), 2.0);
            const float2 dB = p - bridge;
            const float rBridge = pow(dot(dB, right) / max(0.06 * faceW, 1.5), 2.0) + pow(dot(dB, up) / max(0.16 * faceH, 2.0), 2.0);
            const float wBridge = pow(saturate(1.0 - rBridge), 2.0);
            // Under-eye tear-trough / dark-circle concealer band right below both eyes.
            const float2 bagL = eyeL - up * (0.065 * faceH);
            const float2 bagR = eyeR - up * (0.065 * faceH);
            const float2 dbL = p - bagL, dbR = p - bagR;
            const float eBagL = pow(dot(dbL, right) / max(0.13 * faceW, 2.0), 2.0) + pow(dot(dbL, up) / max(0.055 * faceH, 1.5), 2.0);
            const float eBagR = pow(dot(dbR, right) / max(0.13 * faceW, 2.0), 2.0) + pow(dot(dbR, up) / max(0.055 * faceH, 1.5), 2.0);
            const float wBag = max(pow(saturate(1.0 - eBagL), 1.8), pow(saturate(1.0 - eBagR), 1.8));

            const float skinGuard = (1.0 - featureMask) * max(skinOnlyMask, hasMesh ? 0.45 : 0.0);
            const float hMask = max(max(wCheekL, wCheekR), wBridge) * skinGuard;
            const float bagMask = wBag * skinGuard;
            if (hMask > 0.0 || bagMask > 0.0) {
                const float lift = (0.30 * hMask + 0.38 * bagMask) * bMidfaceHighlight * w;
                // Warm peach-neutral lift counteracts greenish/greyish under-eye shadows.
                const float3 tint = float3(1.06, 1.01, 0.94);
                c += lift * tint * (1.0 - saturate(c)) * saturate(c * 2.2 + 0.14);
            }
        }

        // 2. Upper-eyelid lash line / eyeliner darkening.
        if (bEyelinerBoost > 0.0 && hasMesh) {
            const float thick = max(0.013 * faceW, 1.25);
            bool upperL = false, upperR = false;
            const float dL = BeautyUpperEyelidDistance(base, kShapeLeftEye, p - up * (0.003 * faceW), size, upperL, up);
            const float dR = BeautyUpperEyelidDistance(base, kShapeRightEye, p - up * (0.003 * faceW), size, upperR, up);
            const float mL = upperL ? (1.0 - smoothstep(0.30 * thick, thick, dL)) : 0.0;
            const float mR = upperR ? (1.0 - smoothstep(0.30 * thick, thick, dR)) : 0.0;
            const float lineMask = max(mL, mR) * w;
            if (lineMask > 0.0) {
                c = lerp(c, c * float3(0.28, 0.25, 0.27), 0.58 * bEyelinerBoost * lineMask);
            }
        }

        // 3. Perceptual lip tint brightening (with teeth / open-mouth guard).
        if (bLipTint > 0.0 && hasMesh) {
            if (all(p >= Shapes[base + 4u] * size - 0.05 * faceW) && all(p <= Shapes[base + 5u] * size + 0.05 * faceW)) {
                const float lipDist = BeautyOutlineDistance(base + kShapeLips, kShapeLipsCount, p);
                const float soft = max(0.014 * faceW, 1.0);
                const float lipInside = 1.0 - smoothstep(-soft, soft, lipDist);
                if (lipInside > 0.0) {
                    const float3 satRgb = saturate(c);
                    const float3 hsv = BeautyRgbToHsv(satRgb);
                    const float luma = BeautyLuma(satRgb);
                    // Guard white teeth (low chroma) and open-mouth dark cavity (very low luma).
                    const float lipGuard = smoothstep(0.03, 0.11, hsv.y) * smoothstep(0.04, 0.12, luma);
                    const float lipMask = lipInside * lipGuard * w;
                    if (lipMask > 0.0) {
                        const float3 rose = float3(min(1.0, satRgb.r * 1.26 + 0.075), satRgb.g * 1.03 + 0.015, satRgb.b * 1.02 + 0.02);
                        const float3 tinted = c + (rose - satRgb);
                        c = lerp(c, tinted, 0.78 * bLipTint * lipMask);
                    }
                }
            }
        }
    }
    return c;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    const uint2 extent = Roi.Load2(kRoiSize);
    if (any(id.xy >= extent)) return;
    const int2 p = int2(Roi.Load2(kRoiOrigin) + id.xy);
    const float4 c = Input.Load(int3(p, 0));
    const bool smoothing = (bFlags & (kBeautySmooth | kBeautyShowMask)) != 0u;
    const bool makeup = (bFlags & kBeautyMakeup) != 0u;
    const BeautyMaskSet masks = BeautyFaceMasks(Faces, float2(p) + 0.5, smoothing || makeup);
    float restoreMask;
    const float3 restored = BeautyRestoredIn(Input, Original, p, masks.restore, restoreMask);
    if ((bFlags & kBeautySkipRestoreInApply) && (bFlags & kBeautyShowMask) && (bFlags & kBeautyRestore) && (bFlags & kBeautyOriginal)) {
        restoreMask = masks.restore * bRestoreStrength;
        if (bFlags & kBeautyRestoreSkin) restoreMask *= BeautySkin(BeautyPerceptual(restored));
    }
    float3 result = restored;
    float smoothMask = 0.0;
    float skinValue = 0.0;
    if (smoothing || makeup) {
        const float3 i = BeautyPerceptual(restored);
        skinValue = BeautySkin(i);
        // Every skin pixel, or the faces' regions; the eyes, brows and lips of the faces stay out.
        float region = (bFlags & kBeautyAllSkin) ? 1.0 : masks.smooth;
        if ((bFlags & kBeautyAllSkin) && (bFlags & kBeautyTargetOnly))
            region *= 1.0 - BeautyUnmatchedFaceRegion(Faces, float2(p) + 0.5, kSmoothExpand + bRegionExpand, kSmoothFeather);
        const float features = (bFlags & kBeautyAllSkin) ? BeautyFeatureMask(Faces, float2(p) + 0.5) : masks.features;
        smoothMask = region > 0.0 ? region * skinValue * (1.0 - features) : 0.0;
        if ((bFlags & kBeautySmooth) && smoothMask > 0.0) {
            // Statistics cell centres sit at (cell + 0.5) * bScale; stay inside this frame's cells.
            const float2 lowOrigin = float2(Roi.Load2(kRoiLowOrigin)), lowExtent = float2(Roi.Load2(kRoiLowSize));
            const float2 grid = clamp((float2(p) + 0.5) / float(bScale), lowOrigin + 0.5, lowOrigin + lowExtent - 0.5);
            const float4 k = Coefficients.SampleLevel(bLinearSampler, grid / float2(bLowWidth, bLowHeight), 0);
            const float3 blurred = k.a * i + k.rgb;
            const float protection = 1.0 - smoothstep(0.02, 0.22, length(i - blurred) * bDetail * 3.0);
            const float3 smoothed = lerp(i, blurred, smoothMask * bSmoothAmount * protection);
            float3 retouched = lerp(smoothed, i, smoothMask * bTexture);
            if (bBrighten > 0.0) {
                const float y = BeautyLuma(retouched);
                if (y > 1e-4 && y < 1.0) retouched *= pow(y, 1.0 / (1.0 + 0.6 * bBrighten * smoothMask)) / y;
            }
            result = lerp(restored, BeautyLinear(retouched), bStrength);
        }
        if (makeup) {
            const float3 basePerceptual = ((bFlags & kBeautySmooth) && smoothMask > 0.0) ? BeautyPerceptual(result) : i;
            const float3 madeUp = applyPerceptualMakeup(Faces, float2(p) + 0.5, basePerceptual, skinValue, masks.features);
            if (any(madeUp != basePerceptual)) result = BeautyLinear(madeUp);
        }
    }
    if (bFlags & kBeautyShowMask) {
        const float white = 1.0 / bWorkingToWhite;
        result = lerp(result, float3(0.10, 0.35, 1.0) * white, 0.45 * saturate(restoreMask));
        result = lerp(result, float3(1.0, 0.15, 0.85) * white, 0.45 * saturate(smoothMask));
    }
    Output[p] = float4(result, c.a);
}
