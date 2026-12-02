// Beauty node: sparse-landmark local inverse-displacement liquify pass, executed
// BEFORE smoothing and perceptual makeup so skin texture and fine lash lines are
// not sheared by geometric warping. If face restore is enabled, Original is also
// sampled at the matching unwarped coordinate pSrc so restore never ghosts over warp.
#include "Beauty.hlsli"

Texture2D<float4> Input : register(t0);
Texture2D<float4> Original : register(t1);
StructuredBuffer<BeautyFace> Faces : register(t2);
ByteAddressBuffer Roi : register(t3);
RWTexture2D<float4> Output : register(u0);

float2 localPushOffset(float2 p, float2 center, float2 dir, float radius, float strengthPx) {
    if (abs(strengthPx) <= 1e-6 || radius <= 1.0) return float2(0.0, 0.0);
    const float2 delta = p - center;
    const float d2 = dot(delta, delta) / (radius * radius);
    if (d2 >= 1.0) return float2(0.0, 0.0);
    const float w = 1.0 - d2;
    return dir * (strengthPx * w * w);
}

float2 eyeZoomOffset(float2 p, float2 eyeCenter, float2 right, float2 up, float rx, float ry, float strength) {
    if (strength <= 0.0 || rx <= 1.0 || ry <= 1.0) return float2(0.0, 0.0);
    const float2 delta = p - eyeCenter;
    const float lx = dot(delta, right);
    const float ly = dot(delta, up);
    const float r2 = (lx / rx) * (lx / rx) + (ly / ry) * (ly / ry);
    if (r2 >= 1.0) return float2(0.0, 0.0);
    const float w = 1.0 - r2;
    const float factor = w * w * strength;
    // Vertical-biased enlargement ("偏重纵向提神"), tuned gently to avoid distortion after Face Swap.
    return right * (lx * 0.14 * factor) + up * (ly * 0.30 * factor);
}

float2 faceLiquifyOffset(uint slot, BeautyFace f, float2 p, float2 size) {
    const uint base = slot * kShapeEntries;
    const bool hasMesh = Shapes[base].x >= 0.5;
    const float faceW = max(2.0 * f.box.z * bWidth, 1.0);
    const float faceH = max(2.0 * f.box.w * bHeight, 1.0);
    const float2 right = f.shape.xy;
    const float2 up = float2(f.shape.y, -f.shape.x);
    const float2 boxCenter = f.box.xy * size;

    float2 jawL, jawR, chin, eyeL, eyeR, browL, browR, alarL, alarR, noseTip, hairline;
    if (hasMesh) {
        jawL = Shapes[base + kShapeJawLeft] * size;
        jawR = Shapes[base + kShapeJawRight] * size;
        chin = Shapes[base + kShapeChin] * size;
        eyeL = Shapes[base + kShapeEyeLeftCenter] * size;
        eyeR = Shapes[base + kShapeEyeRightCenter] * size;
        browL = 0.5 * (Shapes[base + kShapeRightBrow + 2u] + Shapes[base + kShapeRightBrow + 7u]) * size;
        browR = 0.5 * (Shapes[base + kShapeLeftBrow + 2u] + Shapes[base + kShapeLeftBrow + 7u]) * size;
        alarL = Shapes[base + kShapeNoseLeft] * size;
        alarR = Shapes[base + kShapeNoseRight] * size;
        noseTip = Shapes[base + kShapeNoseTip] * size;
        hairline = Shapes[base + kShapeHairline] * size;
    } else {
        jawL = boxCenter - right * (0.36 * faceW) - up * (0.18 * faceH);
        jawR = boxCenter + right * (0.36 * faceW) - up * (0.18 * faceH);
        chin = boxCenter - up * (0.45 * faceH);
        eyeL = boxCenter - right * (0.19 * faceW) + up * (0.13 * faceH);
        eyeR = boxCenter + right * (0.19 * faceW) + up * (0.13 * faceH);
        browL = eyeL + up * (0.12 * faceH);
        browR = eyeR + up * (0.12 * faceH);
        alarL = boxCenter - right * (0.08 * faceW) - up * (0.04 * faceH);
        alarR = boxCenter + right * (0.08 * faceW) - up * (0.04 * faceH);
        noseTip = boxCenter - up * (0.04 * faceH);
        hairline = boxCenter + up * (0.44 * faceH);
    }

    float2 disp = float2(0.0, 0.0);

    // 1. Jaw slimming (bilateral upper jaw + lower jawline inward + subtle chin V-taper).
    if (bJawSlim > 0.0) {
        const float2 midJaw = 0.5 * (jawL + jawR);
        const float ampUpper = 0.052 * faceW * bJawSlim;
        const float ampLower = 0.038 * faceW * bJawSlim;
        disp += localPushOffset(p, jawL, normalize(midJaw - jawL + right * 1e-3), 0.28 * faceW, ampUpper);
        disp += localPushOffset(p, jawR, normalize(midJaw - jawR - right * 1e-3), 0.28 * faceW, ampUpper);
        const float2 lowL = lerp(jawL, chin, 0.48);
        const float2 lowR = lerp(jawR, chin, 0.48);
        const float2 midLow = 0.5 * (lowL + lowR);
        disp += localPushOffset(p, lowL, normalize(midLow - lowL + right * 1e-3), 0.23 * faceW, ampLower);
        disp += localPushOffset(p, lowR, normalize(midLow - lowR - right * 1e-3), 0.23 * faceW, ampLower);
        // Subtle chin lift to soften long/square lower face.
        disp += localPushOffset(p, chin, up, 0.17 * faceW, 0.015 * faceH * bJawSlim);
    }

    // 2. Vertical-biased eye enlargement.
    if (bEyeZoom > 0.0) {
        const float rx = 0.18 * faceW;
        const float ry = 0.14 * faceH;
        disp += eyeZoomOffset(p, eyeL, right, up, rx, ry, bEyeZoom);
        disp += eyeZoomOffset(p, eyeR, right, up, rx, ry, bEyeZoom);
    }

    // 3. Brow arch lift (increasing eye-to-brow distance).
    if (bBrowLift > 0.0) {
        const float ampBrow = 0.042 * faceH * bBrowLift;
        const float2 dL = p - browL;
        const float rL2 = pow(dot(dL, right) / (0.16 * faceW), 2.0) + pow(dot(dL, up) / (0.085 * faceH), 2.0);
        if (rL2 < 1.0) {
            const float w = 1.0 - rL2;
            disp += up * (ampBrow * w * w);
        }
        const float2 dR = p - browR;
        const float rR2 = pow(dot(dR, right) / (0.16 * faceW), 2.0) + pow(dot(dR, up) / (0.085 * faceH), 2.0);
        if (rR2 < 1.0) {
            const float w = 1.0 - rR2;
            disp += up * (ampBrow * w * w);
        }
    }

    // 4. Virtual skull-top / crown lift: strictly ZERO displacement at or below hairline P10 (h <= 0),
    // capped at <= 3.5% face height above P10, smoothly fading to 0 by 0.55 * faceHeight (< 0.60 * faceHeight ROI).
    if (bSkullTopLift > 0.0) {
        const float2 rel = p - hairline;
        const float h = dot(rel, up);
        if (h > 0.0) {
            const float hNorm = h / (0.55 * faceH);
            const float xNorm = abs(dot(rel, right)) / (0.55 * faceW);
            if (hNorm < 1.0 && xNorm < 1.0) {
                const float archH = 16.0 * hNorm * hNorm * (1.0 - hNorm) * (1.0 - hNorm);
                const float wX = (1.0 - xNorm * xNorm);
                const float liftPx = min(bSkullTopLift, 1.0) * (0.035 * faceH) * archH * wX * wX;
                disp += up * liftPx;
            }
        }
    }

    // 5. Nasal alar narrowing + subtle nose-tip lift.
    if (bNoseSlim > 0.0) {
        const float ampNose = 0.032 * faceW * bNoseSlim;
        const float2 midNose = float2(dot(noseTip, right), dot(0.5 * (alarL + alarR), up));
        const float2 targetCenter = right * midNose.x + up * midNose.y;
        disp += localPushOffset(p, alarL, normalize(targetCenter - alarL + right * 1e-3), 0.13 * faceW, ampNose);
        disp += localPushOffset(p, alarR, normalize(targetCenter - alarR - right * 1e-3), 0.13 * faceW, ampNose);
        disp += localPushOffset(p, noseTip, up, 0.10 * faceW, 0.010 * faceH * bNoseSlim);
    }

    return disp;
}

float3 sampleRestoredAt(float2 pSrc, int2 pInt, bool exactPixel) {
    float3 c = exactPixel
        ? Input.Load(int3(pInt, 0)).rgb
        : Input.SampleLevel(bLinearSampler, pSrc / float2(bWidth, bHeight), 0).rgb;
    if ((bFlags & kBeautyRestore) == 0u || (bFlags & kBeautyOriginal) == 0u) return c;
    float mask = BeautyFaceMasks(Faces, pSrc, false).restore * bRestoreStrength;
    if (mask <= 0.0) return c;
    const float3 o = (exactPixel && bWidth == bSrcWidth && bHeight == bSrcHeight)
        ? Original.Load(int3(pInt, 0)).rgb
        : Original.SampleLevel(bLinearSampler, pSrc / float2(bWidth, bHeight), 0).rgb;
    if (bFlags & kBeautyRestoreSkin) mask *= BeautySkin(BeautyPerceptual(o));
    return mask >= 1.0 ? o : lerp(c, o, mask);
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    const uint2 extent = Roi.Load2(kRoiSize);
    if (any(id.xy >= extent)) return;
    const int2 p = int2(Roi.Load2(kRoiOrigin) + id.xy);
    const float2 pCenter = float2(p) + 0.5;
    const float2 size = float2(bWidth, bHeight);

    float2 totalDisp = float2(0.0, 0.0);
    if (bFlags & kBeautyLiquify) {
        const uint count = min(Faces[0].meta.x, kBeautyMaxFaces);
        for (uint i = 0; i < count; ++i) {
            const BeautyFace f = Faces[1 + i];
            const float weight = f.shape.w * BeautyTargetWeight(i);
            if (f.shape.z < bMinConfidence || weight <= 0.001) continue;
            totalDisp += faceLiquifyOffset(i, f, pCenter, size) * weight;
        }
        const float maxDisp = 0.08 * min(size.x, size.y);
        const float len = length(totalDisp);
        if (len > maxDisp) totalDisp *= maxDisp / len;
    }

    const float4 baseAlpha = Input.Load(int3(p, 0));
    const bool exact = dot(totalDisp, totalDisp) < 1e-8;
    const float2 pSrc = clamp(pCenter - totalDisp, float2(0.5, 0.5), size - 0.5);
    const float3 rgb = sampleRestoredAt(pSrc, p, exact);
    Output[p] = float4(rgb, baseAlpha.a);
}
