// A single dispatch retains the linear FP16 NR input and encodes its UNORM8
// proxy. Still round at the old texture boundary before encoding the proxy.
#include "HdrColor.hlsli"

Texture2D<float4> linearTex : register(t0);
RWTexture2D<float4> outputTex : register(u0);
RWTexture2D<unorm float4> proxyTex : register(u1);

cbuffer Dims : register(b0) {
    uint sourceW, sourceH, outW, outH;
    float hdr;
    uint tileW, tileH, unused;
}

float4 ReadLinear(uint2 p) { return linearTex[p]; }

void WriteReducedAndProxy(uint2 p, float4 reduced) {
    outputTex[p] = reduced;
    const float4 stored = f16tof32(f32tof16(reduced));
    float3 mapped;
    [branch] if (hdr > 0.5) {
        mapped = HdrProxy(stored.rgb);
    } else {
        const float3 sourceRgb = max(stored.rgb, 0);
        const float3 shoulder = 0.75 + 0.25 * (1 - exp(-5.7780 * (sourceRgb - 0.75)));
        mapped = select(sourceRgb <= 0.75, sourceRgb, shoulder);
    }
    const float3 coded = select(mapped <= 0.0031308, 12.92 * mapped, 1.055 * pow(mapped, 1.0 / 2.4) - 0.055);
    // Dither the 8-bit HDR proxy by 1 LSB (TPDF) so 0.05..1.0 nit shadows do not
    // quantize into harsh 14-step contours that stacked DLSS NR sharpens into blocks.
    const float3 outCoded = hdr > 0.5 ? saturate(coded + OutputDither(p, 1.0 / 255.0)) : coded;
    proxyTex[p] = float4(outCoded, stored.a);
}

#define VEYRA_WRITE_REDUCED(p, v) WriteReducedAndProxy((p), (v))
#include "Lanczos2Reduce.hlsli"
