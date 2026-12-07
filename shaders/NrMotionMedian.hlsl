// SPDX-License-Identifier: GPL-3.0-only
// 3x3 component-wise median of the motion handed to the AMD NR runtime's
// Fast History. In textureless regions (dark fabric) the refined FidelityFX flow picks
// an almost random neighbouring block vector per pixel; those isolated outliers made the
// runtime's motion-discontinuity test see "edges" everywhere and drop history, which
// flickered. A median removes isolated outliers but keeps a real step edge (a head in
// front of a passing car) where it is.
Texture2D<float2> inputMotion : register(t0);
RWTexture2D<float2> outputMotion : register(u0);
cbuffer Dims : register(b0) { uint width; uint height; uint pad0; uint pad1; float4 unused; };

void Sort2(inout float2 a, inout float2 b) { const float2 t = min(a, b); b = max(a, b); a = t; }

[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= width || id.y >= height) return;
    float2 v[9];
    [unroll] for (int y = -1; y <= 1; ++y)
        [unroll] for (int x = -1; x <= 1; ++x)
            v[(y + 1) * 3 + (x + 1)] = inputMotion.Load(int3(clamp(int2(id.xy) + int2(x, y), int2(0, 0), int2(width - 1, height - 1)), 0));
    // Median of 9 per component (Paeth's 19-exchange network), x and y independently.
    Sort2(v[1], v[2]); Sort2(v[4], v[5]); Sort2(v[7], v[8]);
    Sort2(v[0], v[1]); Sort2(v[3], v[4]); Sort2(v[6], v[7]);
    Sort2(v[1], v[2]); Sort2(v[4], v[5]); Sort2(v[7], v[8]);
    Sort2(v[0], v[3]); Sort2(v[5], v[8]); Sort2(v[4], v[7]);
    Sort2(v[3], v[6]); Sort2(v[1], v[4]); Sort2(v[2], v[5]);
    Sort2(v[4], v[7]); Sort2(v[4], v[2]); Sort2(v[6], v[4]);
    Sort2(v[4], v[2]);
    outputMotion[id.xy] = all(isfinite(v[4])) ? v[4] : float2(0, 0);
}
