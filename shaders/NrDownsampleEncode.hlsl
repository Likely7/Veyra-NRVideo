// Fused NR Lanczos-2 Downsample + RenoDX Parity Encode (Wave 9D-F1).
// Writes both the linear FP16 NR input (u0) and sRGB UNORM8 proxy (u1) in a
// single compute pass, avoiding a full FP16 round-trip through VRAM per NR layer.
// Proxy math stays bit-identical to ParityEncode.hlsl (paperWhiteScale = 1.0).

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

float SrgbEncode1(float c)
{
    c = max(c, 0.0);
    return c <= 0.0031308 ? 12.92 * c : 1.055 * pow(c, 1.0 / 2.4) - 0.055;
}

float3 SrgbEncode(float3 c)
{
    return float3(SrgbEncode1(c.r), SrgbEncode1(c.g), SrgbEncode1(c.b));
}

void WriteInputAndProxy(uint2 p, float4 reduced)
{
    outputTex[p] = reduced;
    if (hdr > 0.5) {
        proxyTex[p] = float4(SrgbEncode(HdrProxy(reduced.rgb)), reduced.a);
        return;
    }
    const float3 linearRgb = max(reduced.rgb, 0.0);
    const float3 shouldered = 0.75 + 0.25 * (1.0 - exp(-5.7780 * (linearRgb - 0.75)));
    const float3 mapped = select(linearRgb <= 0.75, linearRgb, shouldered);
    proxyTex[p] = float4(SrgbEncode(mapped), reduced.a);
}

#define VEYRA_WRITE_REDUCED(p, v) WriteInputAndProxy((p), (v))
#include "Lanczos2Reduce.hlsli"
