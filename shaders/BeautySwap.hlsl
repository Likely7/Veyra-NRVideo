// Beauty node, targeted face swap (opt-in): replaces the locked target face
// with the matching enrolled source crop. Runs after the restore/smooth apply
// on the node's output texture, inside the same face region dispatch.
//
// The enrolled source crops are sRGB8 (pack texture array); they are decoded
// to the working space here (sRGB transfer, then / bWorkingToWhite so display
// white lands where the rest of the node puts it). The blend mask is the face
// contour region of the target slot (BeautyFaceRegion) scaled by the gate's
// confidence fade (bSwapFade) and the node's swap strength; the affine maps a
// node pixel into the enrolled crop's UV space (faceSwapAffine, host side).
#include "Beauty.hlsli"

Texture2DArray<float4> SwapSource : register(t1);
StructuredBuffer<BeautyFace> Faces : register(t2);
ByteAddressBuffer Roi : register(t3);
RWTexture2D<float4> Output : register(u0);

float3 BeautySrgbToWorking(float3 c) {
    const float3 s = abs(c);
    const float3 lo = s / 12.92;
    const float3 hi = pow(max(s - 0.055, 0.0) / 1.055, 2.4);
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
    float mask = f.shape.w * bSwapStrength * bSwapFade * BeautyFaceRegion(uint(bSwapSlot), f, pixel, bRegionExpand, bFeather);
    if (mask <= 0.0) return;
    const float2 uv = mul(float2x2(bSwapM00, bSwapM01, bSwapM10, bSwapM11), pixel) + float2(bSwapTx, bSwapTy);
    const float3 swapped = BeautySrgbToWorking(SwapSource.SampleLevel(bLinearSampler, float3(uv, float(bSwapEntry)), 0).rgb);
    const float4 current = Output[p];
    Output[p] = float4(lerp(current.rgb, swapped, saturate(mask)), current.a);
}
