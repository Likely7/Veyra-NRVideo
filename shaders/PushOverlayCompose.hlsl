// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DosukaSOL and the PushFPS contributors. Part of PushFPS, a modified version of Veyra.
// PushFPS Subtitle Hold, generated-frame composition:
//   - Steady subtitles (same text in A and B): translucent-aware regression
//         lerp(A, B, t) + m * (G - lerp(fA, fB, t))
//     with outer-skirt feathering into G to prevent moving-background halos.
//   - Subtitle transitions (pop-in, pop-out, upward scroll, or line replacement):
//     crisp endpoint snap (hold A for t <= 0.5, snap to B for t > 0.5) so subtitles
//     pop cleanly like native instead of 50/50 cross-fading or sliding up from the bottom.
Texture2D<float4> genTex : register(t0);     // the zone of the generated frame, as it was made (the zone's size)
Texture2D<float4> realA : register(t1);      // the older real frame
Texture2D<float4> realB : register(t2);      // the newer
Texture2D<float4> fillA : register(t3);      // what frame generation was given of the older
Texture2D<float4> fillB : register(t4);      // and of the newer
Texture2D<float4> maskA : register(t5);      // 4-level mask (1.0/0.75 core, 0.5/0.35 fill skirt) for A
Texture2D<float4> maskB : register(t6);      // 4-level mask (1.0/0.75 core, 0.5/0.35 fill skirt) for B
RWTexture2D<float4> outTex : register(u0);   // the generated frame
cbuffer Constants : register(b0) {
    uint zoneX, zoneY, zoneSize, zoneHeight;
    float t;
    uint outputMode, pad2, pad3;
};
static const float kWeightFloor = 1e-4;
bool inZone(int2 p) { return p.x >= 0 && p.y >= 0 && p.x < int(zoneSize) && p.y < int(zoneHeight); }
float3 perceptualRgb(float3 v) { return outputMode == 1u ? sqrt(max(v, 0.0) / 2.5) : v; }

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (id.x >= zoneSize || id.y >= zoneHeight) return;
    const int2 p = int2(id.xy);
    const float mA = maskA[p].x;
    const float mB = maskB[p].x;
    const bool inA = mA > 0.25;
    const bool inB = mB > 0.25;
    if (!inA && !inB) return;

    const int2 zone = int2(zoneX, zoneY);
    const float3 a = realA[p + zone].rgb, b = realB[p + zone].rgb;
    const float3 fa = fillA[p + zone].rgb, fb = fillB[p + zone].rgb;
    const float4 g = genTex[p];

    bool steady = inA && inB;
    float m = 0.0;
    if (steady) {
        // Fast opaque-steady path: unchanged stroke in both masks.
        if (mA > 0.65 && mB > 0.65 && all(abs(perceptualRgb(a) - perceptualRgb(b)) <= 0.015)) {
            outTex[p + zone] = float4(lerp(a, b, t), g.a);
            return;
        }
        float num = 0, den = 0;
        [loop] for (int j = -2; j <= 2; ++j)
            [loop] for (int i = -2; i <= 2; ++i) {
                const int2 q = p + int2(i, j);
                if (!inZone(q) || !(maskA[q].x > 0.25 && maskB[q].x > 0.25)) continue;
                const float3 d = realA[q + zone].rgb - realB[q + zone].rgb;
                const float3 e = fillA[q + zone].rgb - fillB[q + zone].rgb;
                num += dot(d, e); den += dot(e, e);
            }
        m = clamp(num / (den + kWeightFloor), 0.0, 1.0);

        // Verify the steady-overlay regression actually explains the local 3x3:
        // if mask membership flips or (A - B) disagrees sharply with m * (fA - fB),
        // the subtitle text itself changed between A and B.
        float maxFitErr = 0.0;
        [loop] for (int j = -1; j <= 1; ++j)
            [loop] for (int i = -1; i <= 1; ++i) {
                const int2 q = p + int2(i, j);
                if (!inZone(q)) continue;
                const bool qa = maskA[q].x > 0.25, qb = maskB[q].x > 0.25;
                if (qa != qb) { maxFitErr = 1.0; continue; }
                if (!qa) continue;
                const float3 dq = perceptualRgb(realA[q + zone].rgb) - perceptualRgb(realB[q + zone].rgb);
                const float3 eq = perceptualRgb(fillA[q + zone].rgb) - perceptualRgb(fillB[q + zone].rgb);
                const float3 err = abs(dq - m * eq);
                maxFitErr = max(maxFitErr, max(err.r, max(err.g, err.b)));
            }
        if (maxFitErr > 0.06) steady = false;
    }

    if (steady) {
        const float3 steadyCol = a + (b - a) * t + m * (g.rgb - (fa + (fb - fa) * t));
        if (mA <= 0.65 && mB <= 0.65) {
            // Outer dilation skirt around steady glyphs: preserve clean G on pure background pixels.
            const float3 ra = abs(perceptualRgb(a) - perceptualRgb(fa));
            const float3 rb = abs(perceptualRgb(b) - perceptualRgb(fb));
            const float res = max(max(ra.r, max(ra.g, ra.b)), max(rb.r, max(rb.g, rb.b)));
            const float blend = saturate((res - 0.015) / 0.06);
            outTex[p + zone] = float4(lerp(g.rgb, steadyCol, blend), g.a);
            return;
        }
        outTex[p + zone] = float4(steadyCol, g.a);
        return;
    }

    // Transition (pop-in, pop-out, scroll, or line replacement): crisp endpoint snap.
    const bool useB = (t > 0.5);
    const float activeMask = useB ? mB : mA;
    if (activeMask <= 0.25) {
        outTex[p + zone] = g;
        return;
    }
    const float3 activeReal = useB ? b : a;
    const float3 activeFill = useB ? fb : fa;
    if (activeMask > 0.65) {
        outTex[p + zone] = float4(activeReal, g.a);
        return;
    }
    const float3 r = abs(perceptualRgb(activeReal) - perceptualRgb(activeFill));
    const float res = max(r.r, max(r.g, r.b));
    const float alpha = saturate((res - 0.015) / 0.06);
    outTex[p + zone] = float4(lerp(g.rgb, activeReal, alpha), g.a);
}
