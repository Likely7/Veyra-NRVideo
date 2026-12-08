// SPDX-License-Identifier: GPL-3.0-only
// VFG DirectML + HLSL Medium (FGX_Medium) final residual warp & 4-way softmax blend pass.
// Implements NVIDIA model_medium_warp_coarse_kernel:
//   - Bilinearly upsamples stage2_out (1/2-res) and stage1_out (1/4-res)
//   - Scales each stage's flows to output-pixel units and SUMS flows + SUMS logits
//   - 4-way softmax blends prevTex/currTex bilinearly (SDR RGBA8 & HDR10 RGB10A2)
//   - On a detected scene cut (cutFlags[parity] != 0) or reset, passes currTex through.
//   - Frame edges: the warp is held a few pixels inside the source edge (makeWarpUv) so the thin
//     screen-locked dark rim is never dragged inward, and an off-frame tap is dropped only when its
//     colour clearly disagrees with the on-frame taps (offFrameKeep: content entering the frame).
//     Dropping every off-frame/rim tap (2.2.4) or a border clamp band measured worse against
//     dropped-frame ground truth (bright bottom/side seam, 2026-12-07).

cbuffer Params : register(b0)
{
    uint srcW;
    uint srcH;
    uint flowW;
    uint flowH;
    uint padW;
    uint padH;
    uint padL;
    uint padT;
    uint parity;
    uint resetFlag;
};

Texture2D<float4> prevTex     : register(t0);
Texture2D<float4> currTex     : register(t1);
#ifdef VEYRA_VFG_PACKED_FIELDS
Texture2D<float4> stage2Out   : register(t2);
Texture2D<float4> stage1Out   : register(t3);
#else
ByteAddressBuffer stage2Out   : register(t2); // [1, 12, padH/2, padW/2] FP16
ByteAddressBuffer stage1Out   : register(t3); // [1, 12, padH/4, padW/4] FP16
#endif
ByteAddressBuffer cutFlags    : register(t4);
RWTexture2D<float4> outTex    : register(u0);
SamplerState linearClamp      : register(s0);

#ifdef VEYRA_VFG_PACKED_FIELDS
// Each image holds three vertically stacked sets of four contiguous channels.
float samplePlane(Texture2D<float4> tex, uint planeIdx, uint bw, uint bh,
                  uint x0, uint x1, uint y0, uint y1, float wx, float wy)
{
    uint band = (planeIdx / 4u) * bh;
#ifdef VEYRA_VFG_SAMPLED_FIELDS
    float2 uv = float2((float(x0) + wx + 0.5f) / bw, (float(y0) + wy + 0.5f + band) / (3u * bh));
    return tex.SampleLevel(linearClamp, uv, 0)[planeIdx % 4u];
#else
    float4 top = lerp(tex.Load(int3(x0, band + y0, 0)), tex.Load(int3(x1, band + y0, 0)), wx);
    float4 bottom = lerp(tex.Load(int3(x0, band + y1, 0)), tex.Load(int3(x1, band + y1, 0)), wx);
    return lerp(top, bottom, wy)[planeIdx % 4u];
#endif
}
#else
float loadF16(ByteAddressBuffer buf, uint elemIdx)
{
    uint word = buf.Load((elemIdx >> 1u) << 2u);
    uint h = ((elemIdx & 1u) == 0u) ? (word & 0xFFFFu) : (word >> 16u);
    return f16tof32(h);
}

float samplePlane(ByteAddressBuffer buf, uint planeIdx, uint bw, uint bh,
                  uint x0, uint x1, uint y0, uint y1, float wx, float wy)
{
    uint base = planeIdx * bh * bw;
    uint r0 = base + y0 * bw + x0;
    uint r1 = base + y1 * bw + x0;
    float v00, v10, v01, v11;
    if (x1 == x0 + 1u) {
        if ((r0 & 1u) == 0u) {
            uint w0 = buf.Load(r0 * 2u);
            uint w1 = buf.Load(r1 * 2u);
            v00 = f16tof32(w0 & 0xFFFFu);
            v10 = f16tof32(w0 >> 16u);
            v01 = f16tof32(w1 & 0xFFFFu);
            v11 = f16tof32(w1 >> 16u);
        } else {
            uint2 w0 = buf.Load2((r0 - 1u) * 2u);
            uint2 w1 = buf.Load2((r1 - 1u) * 2u);
            v00 = f16tof32(w0.x >> 16u);
            v10 = f16tof32(w0.y & 0xFFFFu);
            v01 = f16tof32(w1.x >> 16u);
            v11 = f16tof32(w1.y & 0xFFFFu);
        }
    } else {
        v00 = loadF16(buf, r0);
        v10 = v00;
        v01 = loadF16(buf, r1);
        v11 = v01;
    }
    return lerp(lerp(v00, v10, wx), lerp(v01, v11, wx), wy);
}
#endif

// Real frames often carry a thin dark rim (capture scaler / overscan edge, about 2-3 px) that stays
// put while the picture moves. A warp never samples closer to the source edge than its own output
// pixel, nor inside the outer kRimInset px unless that pixel is itself there, so fast motion cannot
// pull the rim into the picture; rim pixels still sample the rim, where the real frames have it too.
// Same rule as VfgAmdFinalMerge.
static const float kRimInset = 3.0f;

float2 makeWarpUv(float ox, float oy, float dx, float dy)
{
    float maxX = float(srcW - 1u);
    float maxY = float(srcH - 1u);
    float loX = min(ox, kRimInset);
    float hiX = max(ox, maxX - kRimInset);
    float loY = min(oy, kRimInset);
    float hiY = max(oy, maxY - kRimInset);
    float sx = clamp(ox + dx, loX, hiX);
    float sy = clamp(oy + dy, loY, hiY);
    return float2((sx + 0.5f) / float(srcW), (sy + 0.5f) / float(srcH));
}

// How far (px) a warp target lies outside the source frame; 0 when it is inside.
float oobDist(float sx, float sy)
{
    float maxX = float(srcW - 1u);
    float maxY = float(srcH - 1u);
    return max(0.0f, -sx) + max(0.0f, sx - maxX)
         + max(0.0f, -sy) + max(0.0f, sy - maxY);
}

// Off-frame tap weight factor. The Medium model often points a tap off-frame for content that is
// entering the picture; its edge-clamped colour is then wrong and is dropped. It is dropped only
// when that colour clearly disagrees with what the on-frame taps show (largest channel difference
// fades in over 0.06-0.15), never when it only differs by edge shading such as a vignette, which
// would brighten the edge band the way 2.2.4 did. Without this the 12-02 bottom edge measured worse
// than 2.2.4 against dropped-frame ground truth (2026-12-07).
static const float kOffFrameDiffLo = 0.06f;
static const float kOffFrameDiffHi = 0.15f;

float offFrameKeep(float oob, float3 c, float3 ref)
{
    if (oob <= 0.5f) return 1.0f;
    float3 d = abs(c - ref);
    float g = smoothstep(kOffFrameDiffLo, kOffFrameDiffHi, max(d.r, max(d.g, d.b)));
    return exp(-g * min((oob - 0.5f) * 0.75f, 16.0f));
}

[numthreads(16, 16, 1)]
void main(uint3 dtid : SV_DispatchThreadID)
{
    uint ox = dtid.x;
    uint oy = dtid.y;
    if (ox >= srcW || oy >= srcH) return;

    if (resetFlag != 0u || cutFlags.Load(parity * 8u) != 0u) {
        outTex[uint2(ox, oy)] = float4(currTex.Load(int3(ox, oy, 0)).rgb, 1.0f);
        return;
    }

    uint s1WUnpad = (flowW + 3u) >> 2u;
    uint s1HUnpad = (flowH + 3u) >> 2u;
    uint s2WUnpad = s1WUnpad << 1u;
    uint s2HUnpad = s1HUnpad << 1u;

    uint s1WPad = padW >> 2u;
    uint s1HPad = padH >> 2u;
    uint s2WPad = padW >> 1u;
    uint s2HPad = padH >> 1u;

    float xOffS2 = 0.5f * float(s2WPad - s2WUnpad);
    float yOffS2 = 0.5f * float(s2HPad - s2HUnpad);
    float xOffS1 = 0.5f * float(s1WPad - s1WUnpad);
    float yOffS1 = 0.5f * float(s1HPad - s1HUnpad);

    float invSrcW = 1.0f / float(srcW);
    float invSrcH = 1.0f / float(srcH);

    // Stage 2 (1/2-res) bilinear coordinates
    float x2 = clamp((float(ox) + 0.5f) * (float(s2WUnpad) * invSrcW) - 0.5f + xOffS2, 0.0f, float(s2WPad - 1u));
    float y2 = clamp((float(oy) + 0.5f) * (float(s2HUnpad) * invSrcH) - 0.5f + yOffS2, 0.0f, float(s2HPad - 1u));
    uint x20 = uint(floor(x2));
    uint y20 = uint(floor(y2));
    uint x21 = min(x20 + 1u, s2WPad - 1u);
    uint y21 = min(y20 + 1u, s2HPad - 1u);
    float wx2 = x2 - float(x20);
    float wy2 = y2 - float(y20);

    // Stage 1 (1/4-res) bilinear coordinates
    float x1 = clamp((float(ox) + 0.5f) * (float(s1WUnpad) * invSrcW) - 0.5f + xOffS1, 0.0f, float(s1WPad - 1u));
    float y1 = clamp((float(oy) + 0.5f) * (float(s1HUnpad) * invSrcH) - 0.5f + yOffS1, 0.0f, float(s1HPad - 1u));
    uint x10 = uint(floor(x1));
    uint y10 = uint(floor(y1));
    uint x11 = min(x10 + 1u, s1WPad - 1u);
    uint y11 = min(y10 + 1u, s1HPad - 1u);
    float wx1 = x1 - float(x10);
    float wy1 = y1 - float(y10);

    float scale2X = float(srcW) / float(s2WUnpad);
    float scale2Y = float(srcH) / float(s2HUnpad);
    float scale1X = float(srcW) / float(s1WUnpad);
    float scale1Y = float(srcH) / float(s1HUnpad);

    float dx0A = samplePlane(stage2Out, 0u, s2WPad, s2HPad, x20, x21, y20, y21, wx2, wy2) * scale2X
               + samplePlane(stage1Out, 0u, s1WPad, s1HPad, x10, x11, y10, y11, wx1, wy1) * scale1X;
    float dy0A = samplePlane(stage2Out, 1u, s2WPad, s2HPad, x20, x21, y20, y21, wx2, wy2) * scale2Y
               + samplePlane(stage1Out, 1u, s1WPad, s1HPad, x10, x11, y10, y11, wx1, wy1) * scale1Y;

    float dx1A = samplePlane(stage2Out, 2u, s2WPad, s2HPad, x20, x21, y20, y21, wx2, wy2) * scale2X
               + samplePlane(stage1Out, 2u, s1WPad, s1HPad, x10, x11, y10, y11, wx1, wy1) * scale1X;
    float dy1A = samplePlane(stage2Out, 3u, s2WPad, s2HPad, x20, x21, y20, y21, wx2, wy2) * scale2Y
               + samplePlane(stage1Out, 3u, s1WPad, s1HPad, x10, x11, y10, y11, wx1, wy1) * scale1Y;

    float dx0B = samplePlane(stage2Out, 4u, s2WPad, s2HPad, x20, x21, y20, y21, wx2, wy2) * scale2X
               + samplePlane(stage1Out, 4u, s1WPad, s1HPad, x10, x11, y10, y11, wx1, wy1) * scale1X;
    float dy0B = samplePlane(stage2Out, 5u, s2WPad, s2HPad, x20, x21, y20, y21, wx2, wy2) * scale2Y
               + samplePlane(stage1Out, 5u, s1WPad, s1HPad, x10, x11, y10, y11, wx1, wy1) * scale1Y;

    float dx1B = samplePlane(stage2Out, 6u, s2WPad, s2HPad, x20, x21, y20, y21, wx2, wy2) * scale2X
               + samplePlane(stage1Out, 6u, s1WPad, s1HPad, x10, x11, y10, y11, wx1, wy1) * scale1X;
    float dy1B = samplePlane(stage2Out, 7u, s2WPad, s2HPad, x20, x21, y20, y21, wx2, wy2) * scale2Y
               + samplePlane(stage1Out, 7u, s1WPad, s1HPad, x10, x11, y10, y11, wx1, wy1) * scale1Y;

    float l0A = samplePlane(stage2Out, 8u,  s2WPad, s2HPad, x20, x21, y20, y21, wx2, wy2)
              + samplePlane(stage1Out, 8u,  s1WPad, s1HPad, x10, x11, y10, y11, wx1, wy1);
    float l1A = samplePlane(stage2Out, 9u,  s2WPad, s2HPad, x20, x21, y20, y21, wx2, wy2)
              + samplePlane(stage1Out, 9u,  s1WPad, s1HPad, x10, x11, y10, y11, wx1, wy1);
    float l0B = samplePlane(stage2Out, 10u, s2WPad, s2HPad, x20, x21, y20, y21, wx2, wy2)
              + samplePlane(stage1Out, 10u, s1WPad, s1HPad, x10, x11, y10, y11, wx1, wy1);
    float l1B = samplePlane(stage2Out, 11u, s2WPad, s2HPad, x20, x21, y20, y21, wx2, wy2)
              + samplePlane(stage1Out, 11u, s1WPad, s1HPad, x10, x11, y10, y11, wx1, wy1);

    float fOx = float(ox);
    float fOy = float(oy);

    float lMax = max(max(l0A, l1A), max(l0B, l1B));
    float w0A = exp(l0A - lMax);
    float w1A = exp(l1A - lMax);
    float w0B = exp(l0B - lMax);
    float w1B = exp(l1B - lMax);

    float3 c0A = prevTex.SampleLevel(linearClamp, makeWarpUv(fOx, fOy, dx0A, dy0A), 0.0f).rgb;
    float3 c1A = currTex.SampleLevel(linearClamp, makeWarpUv(fOx, fOy, dx1A, dy1A), 0.0f).rgb;
    float3 c0B = prevTex.SampleLevel(linearClamp, makeWarpUv(fOx, fOy, dx0B, dy0B), 0.0f).rgb;
    float3 c1B = currTex.SampleLevel(linearClamp, makeWarpUv(fOx, fOy, dx1B, dy1B), 0.0f).rgb;

    // Compare each off-frame tap with the weighted colour of the on-frame taps (skipped when all
    // taps are on-frame, or none is).
    float o0A = oobDist(fOx + dx0A, fOy + dy0A);
    float o1A = oobDist(fOx + dx1A, fOy + dy1A);
    float o0B = oobDist(fOx + dx0B, fOy + dy0B);
    float o1B = oobDist(fOx + dx1B, fOy + dy1B);
    float i0A = (o0A <= 0.5f) ? w0A : 0.0f;
    float i1A = (o1A <= 0.5f) ? w1A : 0.0f;
    float i0B = (o0B <= 0.5f) ? w0B : 0.0f;
    float i1B = (o1B <= 0.5f) ? w1B : 0.0f;
    float wIn = i0A + i1A + i0B + i1B;
    if (wIn > 1e-6f && wIn < (w0A + w1A + w0B + w1B)) {
        float3 ref = (i0A * c0A + i1A * c1A + i0B * c0B + i1B * c1B) / wIn;
        w0A *= offFrameKeep(o0A, c0A, ref);
        w1A *= offFrameKeep(o1A, c1A, ref);
        w0B *= offFrameKeep(o0B, c0B, ref);
        w1B *= offFrameKeep(o1B, c1B, ref);
    }
    float invSum = 1.0f / (w0A + w1A + w0B + w1B);

    float3 rgb = (w0A * c0A + w1A * c1A + w0B * c0B + w1B * c1B) * invSum;

    outTex[uint2(ox, oy)] = float4(rgb, 1.0f);
}
