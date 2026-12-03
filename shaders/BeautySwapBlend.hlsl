// Beauty node: inverse-warp HyperSwap output with Catmull-Rom anti-ringing,
// inner-contour + learned mask + crop-border feathering, pose confidence gating,
// YCbCr Reinhard skin color alignment, and HDR scRGB reconstruction.
// Pixels outside the face mask exit without writing Output so Output stays bit-identical.
#include "BeautySwapCommon.hlsli"

cbuffer SwapBlendParams : register(b0) {
    uint cWidth;
    uint cHeight;
    uint cHdr;
    uint cFaceSlot;
    float cSwapStrength;
    float cColorMatch;
    float cTargetWeight;
    float cMinConfidence;
    uint cTargetTrackId;
    uint cHasXseg;
    float cReserved1;
    float cReserved2;
};

Texture2D<float4> Input : register(t0);
StructuredBuffer<BeautyFace> Faces : register(t1);
StructuredBuffer<float2> Shapes : register(t2);
StructuredBuffer<float> SwapOutTensor : register(t3);
StructuredBuffer<float> SwapMaskTensor : register(t4);
StructuredBuffer<float4> SwapStats : register(t5);
StructuredBuffer<float> XsegMaskTensor : register(t6);
RWTexture2D<float4> Output : register(u0);

float3 fetchSwapSrgb(int x, int y) {
    const uint cx = uint(clamp(x, 0, int(kSwapCropSize) - 1));
    const uint cy = uint(clamp(y, 0, int(kSwapCropSize) - 1));
    const uint p = cy * kSwapCropSize + cx;
    const uint plane = kSwapCropSize * kSwapCropSize;
    return saturate(float3(SwapOutTensor[p], SwapOutTensor[plane + p], SwapOutTensor[2u * plane + p]) * 0.5 + 0.5);
}

float4 catmullWeights(float f) {
    const float f2 = f * f;
    const float f3 = f2 * f;
    return float4(
        -0.5 * f + f2 - 0.5 * f3,
        1.0 - 2.5 * f2 + 1.5 * f3,
        0.5 * f + 2.0 * f2 - 1.5 * f3,
        -0.5 * f2 + 0.5 * f3);
}

float3 sampleSwapBicubic(float2 q) {
    const int2 i0 = int2(floor(q));
    const float2 f = q - float2(i0);
    const float4 wx = catmullWeights(f.x);
    const float4 wy = catmullWeights(f.y);

    float3 sum = 0.0;
    float3 lo = 1.0, hi = 0.0;
    [unroll] for (int dy = -1; dy <= 2; ++dy) {
        const float wRow = dy == -1 ? wy.x : dy == 0 ? wy.y : dy == 1 ? wy.z : wy.w;
        [unroll] for (int dx = -1; dx <= 2; ++dx) {
            const float wCol = dx == -1 ? wx.x : dx == 0 ? wx.y : dx == 1 ? wx.z : wx.w;
            const float3 c = fetchSwapSrgb(i0.x + dx, i0.y + dy);
            sum += c * (wRow * wCol);
            if ((dx == 0 || dx == 1) && (dy == 0 || dy == 1)) {
                lo = min(lo, c);
                hi = max(hi, c);
            }
        }
    }
    return clamp(sum, lo, hi);
}

float sampleMaskBilinear(float2 q) {
    const int2 i0 = int2(floor(q));
    const float2 t = q - float2(i0);
    const int2 i0c = clamp(i0, int2(0, 0), int2(int(kSwapCropSize) - 1, int(kSwapCropSize) - 1));
    const int2 i1c = clamp(i0 + 1, int2(0, 0), int2(int(kSwapCropSize) - 1, int(kSwapCropSize) - 1));
    const float m00 = SwapMaskTensor[uint(i0c.y) * kSwapCropSize + uint(i0c.x)];
    const float m10 = SwapMaskTensor[uint(i0c.y) * kSwapCropSize + uint(i1c.x)];
    const float m01 = SwapMaskTensor[uint(i1c.y) * kSwapCropSize + uint(i0c.x)];
    const float m11 = SwapMaskTensor[uint(i1c.y) * kSwapCropSize + uint(i1c.x)];
    return lerp(lerp(m00, m10, t.x), lerp(m01, m11, t.x), t.y);
}

float sampleXsegBilinear(float2 q) {
    const int2 i0 = int2(floor(q));
    const float2 t = q - float2(i0);
    const int2 i0c = clamp(i0, int2(0, 0), int2(int(kSwapCropSize) - 1, int(kSwapCropSize) - 1));
    const int2 i1c = clamp(i0 + 1, int2(0, 0), int2(int(kSwapCropSize) - 1, int(kSwapCropSize) - 1));
    const float m00 = XsegMaskTensor[uint(i0c.y) * kSwapCropSize + uint(i0c.x)];
    const float m10 = XsegMaskTensor[uint(i0c.y) * kSwapCropSize + uint(i1c.x)];
    const float m01 = XsegMaskTensor[uint(i1c.y) * kSwapCropSize + uint(i0c.x)];
    const float m11 = XsegMaskTensor[uint(i1c.y) * kSwapCropSize + uint(i1c.x)];
    return lerp(lerp(m00, m10, t.x), lerp(m01, m11, t.x), t.y);
}

[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (id.x >= cWidth || id.y >= cHeight) return;
    if (cTargetWeight <= 0.001 || cSwapStrength <= 0.001) return;

    const int slot = swapResolveSlot(Faces, cFaceSlot, cTargetTrackId);
    if (slot < 0) return;

    const BeautyFace f = Faces[1 + uint(slot)];
    if (f.shape.z < cMinConfidence || f.shape.w <= 0.0) return;

    const float2 size = float2(cWidth, cHeight);
    const uint base = uint(slot) * kShapeEntries;
    const bool hasMesh = Shapes[base].x >= 0.5;
    const float faceW = max(2.0 * f.box.z * size.x, 1.0);

    float2 boxLo, boxHi;
    if (hasMesh) {
        const float margin = 0.06 * faceW + 4.0;
        boxLo = Shapes[base + 2u] * size - margin;
        boxHi = Shapes[base + 3u] * size + margin;
    } else {
        const float radius = max(f.box.z * size.x, f.box.w * size.y * 1.15) * 1.25 + 6.0;
        boxLo = f.box.xy * size - radius;
        boxHi = f.box.xy * size + radius;
    }

    const float2 p = float2(id.xy) + 0.5;
    if (any(p < boxLo) || any(p > boxHi)) return;

    float2 src[5];
    bool meshUnused = false;
    swapExtract5Points(uint(slot), size, Faces, Shapes, src, meshUnused);
    const float poseConf = swapPoseConfidence(f, Shapes, uint(slot), size, src, hasMesh, cMinConfidence);
    if (poseConf <= 0.001) return;

    const SwapSimilarity sim = swapBuildSimilarity(src);
    const float2 q = swapForward(sim, p);
    if (q.x <= 4.0 || q.x >= float(kSwapCropSize) - 5.0 ||
        q.y <= 4.0 || q.y >= float(kSwapCropSize) - 5.0) {
        return;
    }

    const float edgeDist = min(min(q.x, float(kSwapCropSize - 1u) - q.x),
                               min(q.y, float(kSwapCropSize - 1u) - q.y));
    const float borderFade = smoothstep(4.0, 40.0, edgeDist);
    const float rawMask = sampleMaskBilinear(q);
    float learnedMask = smoothstep(0.18, 0.82, rawMask);
    if (cHasXseg != 0u) {
        const float xsegCenter = sampleXsegBilinear(q);
        // Wide multi-ring blur softens the sharp XSeg hairline/forehead cutoff,
        // while min() with xsegCenter keeps thin hair strands crossing the face crisp.
        const float xsegRing1 = 0.25 * (
            sampleXsegBilinear(q + float2( 6.0,  0.0)) +
            sampleXsegBilinear(q + float2(-6.0,  0.0)) +
            sampleXsegBilinear(q + float2( 0.0,  6.0)) +
            sampleXsegBilinear(q + float2( 0.0, -6.0)));
        const float xsegRing2 = 0.25 * (
            sampleXsegBilinear(q + float2( 10.0,  10.0)) +
            sampleXsegBilinear(q + float2(-10.0,  10.0)) +
            sampleXsegBilinear(q + float2( 10.0, -10.0)) +
            sampleXsegBilinear(q + float2(-10.0, -10.0)));
        const float xsegBlur = 0.20 * xsegCenter + 0.45 * xsegRing1 + 0.35 * xsegRing2;
        learnedMask *= min(smoothstep(0.15, 0.65, xsegCenter), smoothstep(0.32, 0.88, xsegBlur));
    }
    if (borderFade <= 0.001 || learnedMask <= 0.001) return;

    float regionMask;
    if (hasMesh) {
        const float d = swapOutlineDistance(Shapes, base + kShapeContour, kShapeContourCount, p, size);
        regionMask = 1.0 - smoothstep(-0.18 * faceW, -0.015 * faceW, d);
    } else {
        regionMask = swapFaceOval(f, p, size, -0.05, 0.14);
    }
    const float alpha = saturate(borderFade * learnedMask * regionMask *
                                 cSwapStrength * cTargetWeight * f.shape.w * poseConf);
    if (alpha <= 0.0005) return;

    const float3 swapDisplay = sampleSwapBicubic(q);
    float3 finalDisplay = swapDisplay;
    const float3 muT = SwapStats[0].xyz;
    const float3 stdT = SwapStats[1].xyz;
    const float3 muS = SwapStats[2].xyz;
    const float3 stdS = SwapStats[3].xyz;
    const float sumW = SwapStats[0].w;
    if (cColorMatch > 0.001 && sumW >= 16.0) {
        const float3 yccS = swapRgbToYCbCr(swapDisplay);
        const float3 ratio = float3(
            clamp(stdT.x / max(stdS.x, 1e-3), 0.35, 1.65),
            clamp(stdT.y / max(stdS.y, 1e-3), 0.35, 1.45),
            clamp(stdT.z / max(stdS.z, 1e-3), 0.35, 1.45));
        const float3 yccMatched = (yccS - muS) * ratio + muT;
        finalDisplay = lerp(swapDisplay, saturate(swapYCbCrToRgb(yccMatched)), cColorMatch);
    }

    const float4 dst = Input.Load(int3(id.xy, 0));
    const float3 swapLin = swapSrgbToLinear(finalDisplay);
    float3 outRgb;
    if (cHdr != 0u) {
        const float3 proxy = HdrProxy(dst.rgb);
        outRgb = HdrRestore(dst.rgb, proxy, lerp(proxy, swapLin, alpha));
    } else {
        outRgb = lerp(dst.rgb, swapLin, alpha);
    }
    Output[id.xy] = float4(outRgb, dst.a);
}
