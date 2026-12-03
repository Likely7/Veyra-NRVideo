// Shared 5-point ArcFace-128 alignment, pose confidence, contour/oval masks,
// sRGB <-> linear and YCbCr helpers for GPU zero-copy Face Swap passes.
#ifndef VEYRA_BEAUTY_SWAP_COMMON_HLSLI
#define VEYRA_BEAUTY_SWAP_COMMON_HLSLI

#include "BeautyFaces.hlsli"
#include "HdrColor.hlsli"

static const uint kSwapCropSize = 256u;

// ArcFace 128 template scaled directly to 256x256 (required by hyperswap_1b_256.onnx).
static const float2 kArcFace128Dst[5] = {
    float2(0.36167656, 0.40387734) * 256.0,
    float2(0.63696719, 0.40235469) * 256.0,
    float2(0.50019687, 0.56044219) * 256.0,
    float2(0.38710391, 0.72160547) * 256.0,
    float2(0.61507734, 0.72034453) * 256.0
};

float3 swapLinearToSrgb(float3 v) {
    const float3 s = saturate(v);
    return select(s <= 0.0031308, s * 12.92, 1.055 * pow(max(s, 0.0), 1.0 / 2.4) - 0.055);
}

float3 swapSrgbToLinear(float3 s) {
    const float3 c = saturate(s);
    return select(c <= 0.04045, c / 12.92, pow(max((c + 0.055) / 1.055, 0.0), 2.4));
}

float3 swapRgbToYCbCr(float3 c) {
    const float y  =  0.299000 * c.r + 0.587000 * c.g + 0.114000 * c.b;
    const float cb = -0.168736 * c.r - 0.331264 * c.g + 0.500000 * c.b;
    const float cr =  0.500000 * c.r - 0.418688 * c.g - 0.081312 * c.b;
    return float3(y, cb, cr);
}

float3 swapYCbCrToRgb(float3 ycc) {
    const float r = ycc.x + 1.402000 * ycc.z;
    const float g = ycc.x - 0.344136 * ycc.y - 0.714136 * ycc.z;
    const float b = ycc.x + 1.772000 * ycc.y;
    return float3(r, g, b);
}

int swapResolveSlot(StructuredBuffer<BeautyFace> faces, uint hintSlot, uint expectedTrackId) {
    const uint count = min(faces[0].meta.x, kBeautyMaxFaces);
    if (expectedTrackId != 0u) {
        for (uint i = 0; i < count; ++i) {
            if (faces[1 + i].meta.x == expectedTrackId) return int(i);
        }
        return -1;
    }
    return hintSlot < count ? int(hintSlot) : -1;
}

void swapExtract5Points(uint faceSlot, float2 size, StructuredBuffer<BeautyFace> faces,
                        StructuredBuffer<float2> shapes, out float2 src[5], out bool hasMesh) {
    const uint base = faceSlot * kShapeEntries;
    hasMesh = shapes[base].x >= 0.5;
    if (hasMesh) {
        src[0] = shapes[base + kShapeEyeLeftCenter] * size;
        src[1] = shapes[base + kShapeEyeRightCenter] * size;
        src[2] = shapes[base + kShapeNoseTip] * size;
        src[3] = shapes[base + kShapeLips + 0u] * size;
        src[4] = shapes[base + kShapeLips + 10u] * size;
    } else {
        const BeautyFace f = faces[1 + faceSlot];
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

struct SwapSimilarity {
    float2 muS;
    float2 muD;
    float a;
    float b;
    float invA;
    float invB;
    float scale;
};

SwapSimilarity swapBuildSimilarity(float2 src[5]) {
    SwapSimilarity s;
    float2 muS = 0.0, muD = 0.0;
    [unroll] for (uint k = 0; k < 5u; ++k) {
        muS += src[k];
        muD += kArcFace128Dst[k];
    }
    muS *= 0.2;
    muD *= 0.2;
    float numA = 0.0, numB = 0.0, denom = 0.0;
    [unroll] for (uint j = 0; j < 5u; ++j) {
        const float2 ps = src[j] - muS;
        const float2 pd = kArcFace128Dst[j] - muD;
        numA += dot(ps, pd);
        numB += ps.x * pd.y - ps.y * pd.x;
        denom += dot(ps, ps);
    }
    denom = max(denom, 1e-6);
    const float a = numA / denom;
    const float b = numB / denom;
    const float mag2 = max(a * a + b * b, 1e-8);
    s.muS = muS;
    s.muD = muD;
    s.a = a;
    s.b = b;
    s.invA = a / mag2;
    s.invB = b / mag2;
    s.scale = sqrt(mag2);
    return s;
}

float2 swapForward(SwapSimilarity s, float2 p) {
    const float2 dp = p - s.muS;
    return s.muD + float2(s.a * dp.x - s.b * dp.y, s.b * dp.x + s.a * dp.y);
}

float2 swapInverse(SwapSimilarity s, float2 q) {
    const float2 dq = q - s.muD;
    return s.muS + float2(s.invA * dq.x + s.invB * dq.y, -s.invB * dq.x + s.invA * dq.y);
}

// Smoothly attenuates swap weight on extreme side profiles / low mesh confidence.
float swapPoseConfidence(BeautyFace f, StructuredBuffer<float2> shapes, uint faceSlot,
                         float2 size, float2 src[5], bool hasMesh, float minConfidence) {
    if (!hasMesh) return 0.0;
    const float faceW = max(2.0 * f.box.z * size.x, 1.0);
    const float2 eyeVec = src[1] - src[0];
    const float eyeDist = length(eyeVec);
    const float2 eyeDir = eyeVec / max(eyeDist, 1e-4);
    const float2 eyeMid = 0.5 * (src[0] + src[1]);
    const float noseOffset = abs(dot(src[2] - eyeMid, eyeDir)) / max(eyeDist, 1.0);
    const float yawConf = 1.0 - smoothstep(0.58, 0.92, noseOffset);
    const float eyeRatioConf = smoothstep(0.19, 0.31, eyeDist / faceW);
    const float meshProb = hasMesh ? shapes[faceSlot * kShapeEntries].y : 0.85;
    const float meshConf = hasMesh ? smoothstep(0.18, 0.48, meshProb) : 0.85;
    const float detConf = smoothstep(minConfidence * 0.80, max(minConfidence, minConfidence * 0.80 + 0.12), f.shape.z);
    return saturate(yawConf * eyeRatioConf * meshConf * detConf);
}

float swapOutlineDistance(StructuredBuffer<float2> shapes, uint first, uint count, float2 p, float2 size) {
    float2 previous = shapes[first + count - 1u] * size;
    float nearest = 1e30;
    bool inside = false;
    for (uint i = 0; i < count; ++i) {
        const float2 v = shapes[first + i] * size;
        const float2 edge = previous - v, w = p - v;
        const float2 b = w - edge * saturate(dot(w, edge) / max(dot(edge, edge), 1e-12));
        nearest = min(nearest, dot(b, b));
        if ((v.y > p.y) != (previous.y > p.y) && p.x < edge.x * (p.y - v.y) / (previous.y - v.y) + v.x)
            inside = !inside;
        previous = v;
    }
    return inside ? -sqrt(nearest) : sqrt(nearest);
}

float swapFaceOval(BeautyFace f, float2 p, float2 size, float expand, float feather) {
    const float2 up = float2(f.shape.y, -f.shape.x);
    const float2 centre = f.box.xy * size + up * (0.06 * f.box.w * 2.0 * size.y);
    const float2 axes = max(f.box.zw * size * float2(1.0, 1.12) * (1.0 + expand), 1.0);
    const float2 d = p - centre;
    const float2 local = float2(dot(d, f.shape.xy), dot(d, float2(-f.shape.y, f.shape.x)));
    const float rho = length(local / axes);
    const float width = feather * 2.0 * f.box.z * size.x / min(axes.x, axes.y);
    const float edge = max(width * 0.5, 0.002);
    return 1.0 - smoothstep(1.0 - edge, 1.0 + edge, rho);
}

#endif
