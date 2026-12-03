// Beauty node: 5-point ArcFace-128 aligned 256x256 RGB NCHW [-1, 1] crop
// for HyperSwap (hyperswap_1b_256.onnx) input tensor in zero-copy D3D12 buffer.
#include "BeautySwapCommon.hlsli"

cbuffer SwapCropParams : register(b0) {
    uint cWidth;
    uint cHeight;
    uint cHdr;
    uint cFaceSlot;
    uint cTargetTrackId;
    uint cWriteXseg;
    uint cReserved1;
    uint cReserved2;
};

Texture2D<float4> Source : register(t0);
StructuredBuffer<BeautyFace> Faces : register(t1);
StructuredBuffer<float2> Shapes : register(t2);
RWStructuredBuffer<float> OutTensor : register(u0);
RWStructuredBuffer<float> OutXsegTensor : register(u1);

float3 sampleDisplayTexel(int2 p) {
    const float3 c = Source.Load(int3(clamp(p, int2(0, 0), int2(cWidth, cHeight) - 1), 0)).rgb;
    const float3 v = saturate(cHdr != 0u ? HdrProxy(c) : c);
    return swapLinearToSrgb(v);
}

float3 sampleDisplayBilinear(float2 continuousNodePos) {
    const float2 grid = continuousNodePos - 0.5;
    const int2 i0 = int2(floor(grid));
    const float2 t = grid - float2(i0);
    return lerp(
        lerp(sampleDisplayTexel(i0), sampleDisplayTexel(i0 + int2(1, 0)), t.x),
        lerp(sampleDisplayTexel(i0 + int2(0, 1)), sampleDisplayTexel(i0 + int2(1, 1)), t.x),
        t.y);
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (id.x >= kSwapCropSize || id.y >= kSwapCropSize) return;
    const int slot = swapResolveSlot(Faces, cFaceSlot, cTargetTrackId);
    const uint pixel = id.y * kSwapCropSize + id.x;
    const uint plane = kSwapCropSize * kSwapCropSize;
    if (slot < 0) {
        OutTensor[0u * plane + pixel] = 0.0;
        OutTensor[1u * plane + pixel] = 0.0;
        OutTensor[2u * plane + pixel] = 0.0;
        if (cWriteXseg != 0u) {
            OutXsegTensor[pixel * 3u + 0u] = 0.0;
            OutXsegTensor[pixel * 3u + 1u] = 0.0;
            OutXsegTensor[pixel * 3u + 2u] = 0.0;
        }
        return;
    }

    const float2 size = float2(cWidth, cHeight);
    float2 src[5];
    bool hasMesh = false;
    swapExtract5Points(uint(slot), size, Faces, Shapes, src, hasMesh);
    const SwapSimilarity sim = swapBuildSimilarity(src);

    const float2 q = float2(id.xy);
    const float invStep = 1.0 / max(sim.scale, 1e-4);
    float3 rgb;
    if (invStep > 1.35) {
        // 2x2 sub-pixel box filter prevents moire / aliasing when downsampling closeups.
        rgb = 0.25 * (
            sampleDisplayBilinear(swapInverse(sim, q + float2(-0.25, -0.25))) +
            sampleDisplayBilinear(swapInverse(sim, q + float2( 0.25, -0.25))) +
            sampleDisplayBilinear(swapInverse(sim, q + float2(-0.25,  0.25))) +
            sampleDisplayBilinear(swapInverse(sim, q + float2( 0.25,  0.25))));
    } else {
        rgb = sampleDisplayBilinear(swapInverse(sim, q));
    }

    const float3 normRgb = rgb * 2.0 - 1.0;
    OutTensor[0u * plane + pixel] = normRgb.r;
    OutTensor[1u * plane + pixel] = normRgb.g;
    OutTensor[2u * plane + pixel] = normRgb.b;
    if (cWriteXseg != 0u) {
        // XSeg expects NHWC [1, 256, 256, 3] BGR in [0, 1].
        OutXsegTensor[pixel * 3u + 0u] = rgb.b;
        OutXsegTensor[pixel * 3u + 1u] = rgb.g;
        OutXsegTensor[pixel * 3u + 2u] = rgb.r;
    }
}
