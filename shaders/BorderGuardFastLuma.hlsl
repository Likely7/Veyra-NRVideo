// SPDX-License-Identifier: GPL-3.0-or-later
// BorderGuardFastLuma: downsamples work-space real frame (SDR/scRGB/HDR10) to a compact
// perceptual RGB plane (mode 0, max 640x360) and its 2x coarse level (mode 1, max 320x180)
// for direct-queue border-only motion estimation. Preserving chroma prevents red/blue
// foreground bars from blending into mid-gray backgrounds.
Texture2D<float4> srcTex : register(t0);
RWTexture2D<unorm float4> colorOut : register(u0);

cbuffer Constants : register(b0) {
    uint srcW;
    uint srcH;
    uint dstW;
    uint dstH;
    uint outputMode; // 0=SDR sRGB, 1=scRGB linear FP16, 2=HDR10 PQ
    uint passMode;   // 0=real->fastColor, 1=fastColor->coarseColor (2x box filter)
    uint pad1;
    uint pad2;
};

float3 perceptualRgb(float3 rgb) {
    if (outputMode == 2u) return saturate(rgb); // PQ is already perceptually uniform
    if (outputMode == 1u) {
        const float3 c = max(rgb, 0.0);
        return saturate(pow(c / (1.0 + c), 1.0 / 2.2));
    }
    return saturate(rgb); // SDR sRGB is already gamma-encoded
}

[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (id.x >= dstW || id.y >= dstH) return;
    if (passMode == 1u) {
        // Anti-aliased 6x6 Gaussian downsample: fastColor (640x360) -> coarseColor (160x90).
        // Suppresses Nyquist aliasing on 8px lattice textures under half-coarse-pixel shifts.
        const int2 origin = int2(id.xy) * 4 - int2(1, 1);
        const int2 maxPt = int2(int(srcW) - 1, int(srcH) - 1);
        static const float w[6] = { 1.0, 4.0, 7.0, 7.0, 4.0, 1.0 }; // sum = 24
        float3 sum = float3(0.0, 0.0, 0.0);
        [unroll] for (int oy = 0; oy < 6; ++oy) {
            float3 row = float3(0.0, 0.0, 0.0);
            [unroll] for (int ox = 0; ox < 6; ++ox) {
                row += w[ox] * srcTex.Load(int3(clamp(origin + int2(ox, oy), int2(0, 0), maxPt), 0)).rgb;
            }
            sum += w[oy] * row;
        }
        colorOut[id.xy] = float4(sum * (1.0 / (24.0 * 24.0)), 1.0);
        return;
    }

    const float2 scale = float2(srcW, srcH) / float2(dstW, dstH);
    const float2 center = (float2(id.xy) + 0.5) * scale;
    const float2 q = max(scale * 0.25, float2(0.25, 0.25));
    const int2 maxPt = int2(int(srcW) - 1, int(srcH) - 1);

    const int2 p0 = clamp(int2(center + float2(-q.x, -q.y)), int2(0, 0), maxPt);
    const int2 p1 = clamp(int2(center + float2( q.x, -q.y)), int2(0, 0), maxPt);
    const int2 p2 = clamp(int2(center + float2(-q.x,  q.y)), int2(0, 0), maxPt);
    const int2 p3 = clamp(int2(center + float2( q.x,  q.y)), int2(0, 0), maxPt);

    const float3 c0 = perceptualRgb(srcTex.Load(int3(p0, 0)).rgb);
    const float3 c1 = perceptualRgb(srcTex.Load(int3(p1, 0)).rgb);
    const float3 c2 = perceptualRgb(srcTex.Load(int3(p2, 0)).rgb);
    const float3 c3 = perceptualRgb(srcTex.Load(int3(p3, 0)).rgb);
    colorOut[id.xy] = float4(0.25 * (c0 + c1 + c2 + c3), 1.0);
}
