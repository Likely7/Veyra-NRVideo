// SPDX-License-Identifier: GPL-3.0-only
// sub-pixel refinement of the refined + filled optical flow.
//
// FidelityFX optical flow yields one integer vector per 8x8 block. FlowRefine/FlowFill
// pick, per pixel, the best neighbouring block vector, but the result is still integer.
// This pass runs a small inverse-compositional Lucas-Kanade on luma around each pixel:
//   want  previous(q + v + d) == current(q)   for q in a 5x5 window around p
//   linearise with the *current* frame's gradient g (fixed across iterations), so
//   A = sum g g^T is computed once and each iteration only resamples the previous frame:
//   d = -A^-1 * sum g * (previous(q + v) - current(q)).
// Vectors are current -> previous in flow pixels (the shared Veyra convention).
//
// Safety: textureless windows (small minimum eigenvalue of A) keep the input vector,
// the correction is clamped to +-MaxDelta around the input, and the refined vector is
// kept only when it lowers the window's squared photometric error.
Texture2D<float2> inputFlow : register(t0);      // flow extent, current -> previous pixels
Texture2D<float4> previousColor : register(t1);  // flow extent
Texture2D<float4> currentColor : register(t2);   // flow extent
RWTexture2D<float2> outputFlow : register(u0);
SamplerState pointClamp : register(s0);
SamplerState linearClamp : register(s1);

cbuffer FlowSubpixelConstants : register(b0)
{
    uint flowW;
    uint flowH;
    uint iterations;  // 1..4
    float maxDelta;   // max |correction| per axis, flow pixels
    float minEigen;   // minimum eigenvalue of A (luma 0..1 units) to trust the window
    uint flags;       // reserved
    float pad0;
    float pad1;
};

#define GROUP 16
#define RADIUS 2                    // 5x5 window
#define APRON (RADIUS + 1)          // +1 for the central-difference gradient
#define TILE (GROUP + 2 * APRON)    // 22
groupshared float tileLuma[TILE * TILE];

float Luma(float3 c) { return dot(c, float3(0.299, 0.587, 0.114)); }

float PreviousLuma(float2 q, float2 v)
{
    const float2 uv = (q + 0.5 + v) / float2(flowW, flowH);
    return Luma(previousColor.SampleLevel(linearClamp, uv, 0).rgb);
}

[numthreads(GROUP, GROUP, 1)]
void main(uint3 id : SV_DispatchThreadID, uint3 local : SV_GroupThreadID, uint3 group : SV_GroupID)
{
    // Cooperative load of the current-frame luma tile (with apron), clamped at edges.
    const int2 origin = int2(group.xy) * GROUP - APRON;
    for (uint i = local.y * GROUP + local.x; i < TILE * TILE; i += GROUP * GROUP) {
        const int2 at = clamp(origin + int2(i % TILE, i / TILE), int2(0, 0), int2(flowW - 1, flowH - 1));
        tileLuma[i] = Luma(currentColor.Load(int3(at, 0)).rgb);
    }
    GroupMemoryBarrierWithGroupSync();
    if (id.x >= flowW || id.y >= flowH) return;

    const float2 v0 = inputFlow.Load(int3(id.xy, 0));
    if (!all(isfinite(v0))) { outputFlow[id.xy] = 0; return; }

    // Structure tensor from the current frame (fixed for all iterations).
    float gx[25], gy[25], cur[25];
    float a = 0, b = 0, c = 0;
    [unroll] for (int y = -RADIUS; y <= RADIUS; ++y) {
        [unroll] for (int x = -RADIUS; x <= RADIUS; ++x) {
            const int k = (y + RADIUS) * 5 + (x + RADIUS);
            const int2 t = int2(local.xy) + APRON + int2(x, y);
            const float l = tileLuma[t.y * TILE + t.x];
            const float dx = 0.5 * (tileLuma[t.y * TILE + t.x + 1] - tileLuma[t.y * TILE + t.x - 1]);
            const float dy = 0.5 * (tileLuma[(t.y + 1) * TILE + t.x] - tileLuma[(t.y - 1) * TILE + t.x]);
            gx[k] = dx; gy[k] = dy; cur[k] = l;
            a += dx * dx; b += dx * dy; c += dy * dy;
        }
    }
    const float half_trace = 0.5 * (a + c);
    const float minEig = half_trace - sqrt(max(0.0, 0.25 * (a - c) * (a - c) + b * b));
    const float det = a * c - b * b;
    if (minEig < minEigen || det <= 0) { outputFlow[id.xy] = v0; return; }
    const float inv = 1.0 / det;

    const float2 p = float2(id.xy);
    float2 v = v0;
    float error0 = 0;
    [loop] for (uint it = 0; it < iterations; ++it) {
        float bx = 0, by = 0, err = 0;
        [unroll] for (int y2 = -RADIUS; y2 <= RADIUS; ++y2) {
            [unroll] for (int x2 = -RADIUS; x2 <= RADIUS; ++x2) {
                const int k = (y2 + RADIUS) * 5 + (x2 + RADIUS);
                const float e = PreviousLuma(p + float2(x2, y2), v) - cur[k];
                bx += gx[k] * e; by += gy[k] * e; err += e * e;
            }
        }
        if (it == 0) error0 = err;
        // d = -A^-1 * b with A = [a b; b c]
        const float2 d = -float2(c * bx - b * by, a * by - b * bx) * inv;
        v = clamp(v + d, v0 - maxDelta, v0 + maxDelta);
    }

    // Keep the refinement only if it actually matches the previous frame better.
    float error1 = 0;
    [unroll] for (int y3 = -RADIUS; y3 <= RADIUS; ++y3) {
        [unroll] for (int x3 = -RADIUS; x3 <= RADIUS; ++x3) {
            const int k = (y3 + RADIUS) * 5 + (x3 + RADIUS);
            const float e = PreviousLuma(p + float2(x3, y3), v) - cur[k];
            error1 += e * e;
        }
    }
    outputFlow[id.xy] = (all(isfinite(v)) && error1 < error0) ? v : v0;
}
