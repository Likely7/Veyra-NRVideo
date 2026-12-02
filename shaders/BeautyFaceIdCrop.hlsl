// Beauty node: Face ID 5-point similarity alignment and 112x112 RGB NCHW crop
// for InsightFace w600k_mbf.onnx (mean=127.5, std=127.5 -> srgb * 2.0 - 1.0).
#include "BeautyFaces.hlsli"
#include "HdrColor.hlsli"

cbuffer FaceIdCropParams : register(b0) {
    uint cWidth;
    uint cHeight;
    uint cHdr;
    uint cFaceSlot;
    uint cUseManualPoints;
    uint cReserved0;
    uint cReserved1;
    uint cReserved2;
    float4 cManualPt01; // xy = viewer-left eye, zw = viewer-right eye (pixels)
    float4 cManualPt23; // xy = nose tip, zw = viewer-left mouth corner (pixels)
    float4 cManualPt4;  // xy = viewer-right mouth corner (pixels)
};

Texture2D<float4> Source : register(t0);
StructuredBuffer<BeautyFace> Faces : register(t1);
StructuredBuffer<float2> Shapes : register(t2);
RWStructuredBuffer<float> OutTensor : register(u0);

static const uint kCropSize = 112u;
static const float2 kArcFaceDst[5] = {
    float2(38.2946, 51.6963),
    float2(73.5318, 51.5014),
    float2(56.0252, 71.7366),
    float2(41.5493, 92.3655),
    float2(70.7299, 92.2041)
};

float3 sampleDisplay(int2 p) {
    const float3 c = Source.Load(int3(clamp(p, int2(0, 0), int2(cWidth, cHeight) - 1), 0)).rgb;
    const float3 v = saturate(cHdr != 0u ? HdrProxy(c) : c);
    return select(v <= 0.0031308, v * 12.92, 1.055 * pow(v, 1.0 / 2.4) - 0.055);
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (id.x >= kCropSize || id.y >= kCropSize) return;

    const float2 size = float2(cWidth, cHeight);
    float2 src[5];
    if (cUseManualPoints != 0u) {
        src[0] = cManualPt01.xy;
        src[1] = cManualPt01.zw;
        src[2] = cManualPt23.xy;
        src[3] = cManualPt23.zw;
        src[4] = cManualPt4.xy;
    } else {
        const uint slot = min(cFaceSlot, kBeautyMaxFaces - 1u);
        const uint base = slot * kShapeEntries;
        if (Shapes[base].x >= 0.5) {
            src[0] = Shapes[base + kShapeEyeLeftCenter] * size;
            src[1] = Shapes[base + kShapeEyeRightCenter] * size;
            src[2] = Shapes[base + kShapeNoseTip] * size;
            src[3] = Shapes[base + kShapeLips + 0u] * size;
            src[4] = Shapes[base + kShapeLips + 10u] * size;
        } else {
            const BeautyFace f = Faces[1 + slot];
            const float2 ctr = f.box.xy * size;
            const float fw = max(2.0 * f.box.z * size.x, 2.0);
            const float fh = max(2.0 * f.box.w * size.y, 2.0);
            const float2 r = f.shape.xy;
            const float2 u = float2(r.y, -r.x);
            src[0] = ctr - r * (0.18 * fw) + u * (0.12 * fh);
            src[1] = ctr + r * (0.18 * fw) + u * (0.12 * fh);
            src[2] = ctr - u * (0.04 * fh);
            src[3] = ctr - r * (0.15 * fw) - u * (0.22 * fh);
            src[4] = ctr + r * (0.15 * fw) - u * (0.22 * fh);
        }
    }

    float2 muS = 0.0, muD = 0.0;
    [unroll] for (uint k = 0; k < 5; ++k) {
        muS += src[k];
        muD += kArcFaceDst[k];
    }
    muS *= 0.2;
    muD *= 0.2;

    float numA = 0.0, numB = 0.0, denom = 0.0;
    [unroll] for (uint j = 0; j < 5; ++j) {
        const float2 ps = src[j] - muS;
        const float2 pd = kArcFaceDst[j] - muD;
        numA += dot(ps, pd);
        numB += ps.x * pd.y - ps.y * pd.x;
        denom += dot(ps, ps);
    }
    denom = max(denom, 1e-6);
    const float a = numA / denom;
    const float b = numB / denom;
    const float mag2 = max(a * a + b * b, 1e-8);
    const float invA = a / mag2;
    const float invB = b / mag2;

    const float2 d = float2(id.xy) - muD;
    const float2 p = muS + float2(invA * d.x + invB * d.y, -invB * d.x + invA * d.y);
    const int2 i0 = int2(floor(p));
    const float2 t = p - float2(i0);
    const float3 rgb = lerp(lerp(sampleDisplay(i0), sampleDisplay(i0 + int2(1, 0)), t.x),
                            lerp(sampleDisplay(i0 + int2(0, 1)), sampleDisplay(i0 + int2(1, 1)), t.x), t.y);
    const float3 normRgb = rgb * 2.0 - 1.0;

    const uint pixel = id.y * kCropSize + id.x;
    const uint plane = kCropSize * kCropSize;
    OutTensor[0u * plane + pixel] = normRgb.r;
    OutTensor[1u * plane + pixel] = normRgb.g;
    OutTensor[2u * plane + pixel] = normRgb.b;
}
