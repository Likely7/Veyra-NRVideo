// Beauty node, targeted face swap (opt-in): replaces the locked target face
// with the matching enrolled source crop. Runs after the restore/smooth apply
// on the node's output texture, inside the same face region dispatch.
//
// Two warps, both mapping a node pixel into the enrolled crop's UV space:
// the Delaunay triangle warp (the classic landmark warp: the pack's triangle
// topology over the mesh outline points, barycentric interpolation per
// triangle - features bend to the target instead of one rigid affine), and
// the host affine (faceSwapAffine / landmark fit) as the fallback outside
// the triangulated hull or without triangles. The enrolled source crops are
// sRGB8 (pack texture array); they are decoded to the working space here
// (sRGB transfer, then / bWorkingToWhite). The blend mask is the target
// slot's contour region (BeautyFaceRegion, slightly eroded) intersected with
// a central-face ellipse in crop space, scaled by the gate's confidence fade
// (bSwapFade) and the node's swap strength.
#include "Beauty.hlsli"

Texture2DArray<float4> SwapSource : register(t1);
Texture2D<float4> SwapGan : register(t7);
StructuredBuffer<BeautyFace> Faces : register(t2);
ByteAddressBuffer Roi : register(t3);
StructuredBuffer<uint4> SwapTris : register(t4);
StructuredBuffer<float2> SwapPoints : register(t0);
StructuredBuffer<float2> SwapLandmarks : register(t6);
RWTexture2D<float4> Output : register(u0);

float3 BeautySrgbToWorking(float3 c) {
    const float3 s = abs(c);
    const float3 lo = s / 12.92;
    const float3 hi = pow(max(s + 0.055, 0.0) / 1.055, 2.4);
    const float3 lin = lerp(hi, lo, step(s, 0.04045));
    return lin / bWorkingToWhite;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    const uint2 extent = Roi.Load2(kRoiSize);
    if (any(id.xy >= extent)) return;
    const int2 p = int2(Roi.Load2(kRoiOrigin) + id.xy);
    if (bSwapSlot < 0 || (bFlags & kBeautySwap) == 0) return;
    const BeautyFace f = Faces[1 + uint(bSwapSlot)];
    if (f.shape.z < bMinConfidence || f.shape.w <= 0.0) return;
    const float2 pixel = float2(p) + 0.5;
    const bool gan = (bSwapFlags & 1u) != 0;
    // GAN mode keeps the full contour (no erosion) so the generated
    // brows/eye corners fully replace the target's at the edges (the warp
    // path keeps the erosion, with the enrolled source alpha doing the
    // edge cutting there).
    float mask = f.shape.w * bSwapStrength * bSwapFade * BeautyFaceRegion(uint(bSwapSlot), f, pixel,
                                                                           gan ? bRegionExpand - 0.03 : bRegionExpand - 0.04, bFeather * 1.6);
    if (mask <= 0.0) return;
    // Host convention: uv.x = M00*x + M01*y + Tx, uv.y = M10*x + M11*y + Ty.
    // HLSL matrix constructors fill row by row, so (M00, M01, M10, M11) is correct.
    float2 uv = mul(float2x2(bSwapM00, bSwapM01, bSwapM10, bSwapM11), pixel) + float2(bSwapTx, bSwapTy);
    if (bSwapTriCount > 0) {
        // Delaunay warp: live 468 mesh points (SwapLandmarks, source fractions,
        // same frame, no readback lag) against the enrolled triangle topology;
        // barycentric interpolation in crop UV.
        const uint lmBase = uint(bSwapSlot) * 468u;
        const float2 size = float2(bWidth, bHeight);
        for (uint ti = 0; ti < bSwapTriCount; ++ti) {
            const uint4 tri = SwapTris[bSwapTriBase + ti];
            const float2 p0 = SwapLandmarks[lmBase + tri.x] * size;
            const float2 p1 = SwapLandmarks[lmBase + tri.y] * size;
            const float2 p2 = SwapLandmarks[lmBase + tri.z] * size;
            const float2 s0 = SwapPoints[bSwapPointBase + tri.x];
            const float2 s1 = SwapPoints[bSwapPointBase + tri.y];
            const float2 s2 = SwapPoints[bSwapPointBase + tri.z];
            if (any(pixel < min(min(p0, p1), p2) - 1.0) || any(pixel > max(max(p0, p1), p2) + 1.0)) continue;
            const float2 v0 = p1 - p0, v1 = p2 - p0, v2 = pixel - p0;
            const float den = v0.x * v1.y - v1.x * v0.y;
            if (abs(den) < 1e-9) continue;
            // A triangle that flipped between the enrolled source and the live
            // mesh would fold the sampling; skip it (the affine below covers).
            const float2 sv0 = s1 - s0, sv1 = s2 - s0;
            if (den * (sv0.x * sv1.y - sv1.x * sv0.y) <= 0.0) continue;
            const float a = (v2.x * v1.y - v1.x * v2.y) / den;
            const float b = (v0.x * v2.y - v2.x * v0.y) / den;
            if (a < -0.01 || b < -0.01 || a + b > 1.01) continue;
            uv = s0 + a * (s1 - s0) + b * (s2 - s0);
            break;
        }
    }
    // Central-face ellipse in crop space: keeps the source photo's own head
    // sides, hair and shadow out of the blend (they land outside the ellipse),
    // so the transition happens where both faces are skin. The radial
    // compression beforehand stretches the (often smaller) source face out to
    // the target contour: features near the centre barely move, edges pull
    // inward in UV so source skin fills the target outline instead of leaving
    // a ring of target skin around a smaller pasted face.
    {
        const float2 ed = (uv - bSwapEllipseC) / max(bSwapEllipseR, 1e-4);
        const float r2 = dot(ed, ed);
        uv = bSwapEllipseC + (uv - bSwapEllipseC) * (1.0 - bSwapExpand * r2);
        mask *= 1.0 - (gan ? smoothstep(1.05, 1.60, length(ed)) : smoothstep(0.95, 1.25, length(ed)));
        if (mask <= 0.0) return;
    }
    // Mip LOD from the affine scale (texels per pixel), so minified faces do
    // not alias at the blend edges. The GAN output is a single 128 texture
    // sampled at LOD 0 (bSwapFlags bit 0); its lighting already follows the
    // target, so the per-channel gain matching is skipped there.
    const float texelsPerPixel = max(length(float2(bSwapM00, bSwapM10)), length(float2(bSwapM01, bSwapM11))) * 256.0;
    const float lod = gan ? 0.0 : clamp(log2(max(texelsPerPixel, 1.0)), 0.0, 8.0);
    const float4 srcTex = gan ? SwapGan.SampleLevel(bLinearSampler, uv, 0.0)
                              : SwapSource.SampleLevel(bLinearSampler, float3(uv, float(bSwapEntry)), lod);
    // The enrolled source alpha (feathered face contour) cuts the source
    // photo's own hair/background out of the blend at the edges (alpha is 1
    // for the GAN texture, where the ellipse + contour mask do the cutting).
    mask *= srcTex.a;
    if (mask <= 0.0) return;
    float3 swapped = BeautySrgbToWorking(srcTex.rgb);
    if (!gan) swapped *= clamp(float3(bSwapGainR, bSwapGainG, bSwapGainB), 0.05, 4.0);
    const float4 current = Output[p];
    Output[p] = float4(lerp(current.rgb, swapped, saturate(mask)), current.a);
}
