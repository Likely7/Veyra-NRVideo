// SPDX-License-Identifier: GPL-3.0-or-later
// BorderGuardResolve: resolves forward-splatted single-frame edge pixels onto the
// generated frame within the 4 border bands, with static-pixel protection, 3x3/5x5
// crack filling, 5x5 coverage feathering, SDR/scRGB/HDR10 blending, and diagnostics.
#include "HdrColor.hlsli"

Texture2D<float4> generatedTex : register(t0);
Texture2D<float4> realA : register(t1);
Texture2D<float4> realB : register(t2);
Texture2D<float4> uCurTex : register(t3);
Texture2D<uint> splatTex : register(t4);
ByteAddressBuffer disableFlag : register(t5);
RWTexture2D<float4> scratchOut : register(u0);
RWTexture2D<uint> diagCounters : register(u1); // [0..3] changed px, [4..7] max depth, [8] skippedCut

cbuffer Constants : register(b0) {
    uint workW;
    uint workH;
    uint bandOriginX;
    uint bandOriginY;
    uint bandW;
    uint bandH;
    uint bandId;        // 0=Left, 1=Right, 2=Top, 3=Bottom
    uint scratchOffsetX;
    uint scratchOffsetY;
    uint outputMode;    // 0=SDR sRGB, 1=scRGB linear FP16, 2=HDR10 PQ
    uint flags;         // bit1=checkDisableFlag
    uint pad0;
};

float3 decodeColor(float3 c) {
    if (outputMode == 2u) return HdrDecodePq(c);
    if (outputMode == 1u) return c;
    return select(c <= 0.04045, c / 12.92, pow((max(c, 0.0) + 0.055) / 1.055, 2.4));
}

float3 encodeColor(float3 c) {
    if (outputMode == 2u) return HdrEncodePq(c);
    if (outputMode == 1u) return c;
    return saturate(select(c <= 0.0031308, c * 12.92, 1.055 * pow(max(c, 0.0), 1.0 / 2.4) - 0.055));
}

int2 decodeCoord(uint pack) {
    const uint side = (pack >> 21u) & 3u;
    const int along = int((pack >> 8u) & 0x1FFFu);
    const int depth = int(pack & 0xFFu);
    if (side == 0u) return int2(depth, along);
    if (side == 1u) return int2(int(workW) - 1 - depth, along);
    if (side == 2u) return int2(along, depth);
    return int2(along, int(workH) - 1 - depth);
}

bool staticPixel(int2 ip, int2 maxPt, float3 a, float3 b, float2 curFlow) {
    float eps = 2.0 / 255.0;
    if (outputMode == 1u) {
        const float peak = max(1.0, max(max(abs(a.r), abs(a.g)), max(abs(a.b), max(abs(b.r), max(abs(b.g), abs(b.b))))));
        eps = 0.008 * peak;
    }
    if (!all(abs(a - b) <= eps)) return false;
    if (dot(curFlow, curFlow) < 0.25) return true;
    uint same = 0u;
    [unroll] for (int dy = -1; dy <= 1; ++dy) {
        [unroll] for (int dx = -1; dx <= 1; ++dx) {
            if (dx == 0 && dy == 0) continue;
            const int2 q = clamp(ip + int2(dx, dy), int2(0, 0), maxPt);
            if (all(abs(realA.Load(int3(q, 0)).rgb - realB.Load(int3(q, 0)).rgb) <= eps)) ++same;
        }
    }
    return same >= 3u;
}

[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (id.x >= bandW || id.y >= bandH) return;
    const uint2 p = uint2(bandOriginX + id.x, bandOriginY + id.y);
    if (p.x >= workW || p.y >= workH) return;
    const uint2 outCoord = uint2(scratchOffsetX + id.x, scratchOffsetY + id.y);

    const float4 gen = generatedTex.Load(int3(p, 0));

    if ((flags & 2u) != 0u && disableFlag.Load(0u) != 0u) {
        if (bandId == 0u && id.x == 0u && id.y == 0u) {
            uint ignored = 0u;
            InterlockedAdd(diagCounters[uint2(8u, 0u)], 1u, ignored);
        }
        scratchOut[outCoord] = gen;
        return;
    }

    const int2 maxPt = int2(int(workW) - 1, int(workH) - 1);
    const int2 ip = int2(p);

    // Static guard: preserve static HUD, letterbox, and stationary borders.
    const float3 aHere = realA.Load(int3(p, 0)).rgb;
    const float3 bHere = realB.Load(int3(p, 0)).rgb;
    const float4 curHere = uCurTex.Load(int3(p, 0));
    if (staticPixel(ip, maxPt, aHere, bHere, curHere.xy)) {
        scratchOut[outCoord] = gen;
        return;
    }

    uint bestPack = splatTex.Load(int3(p, 0));
    int2 bestDelta = int2(0, 0);
    const bool directHit = (bestPack != 0u);

    if (!directHit) {
        // 3x3 crack fill
        [unroll] for (int dy = -1; dy <= 1; ++dy) {
            [unroll] for (int dx = -1; dx <= 1; ++dx) {
                if (dx == 0 && dy == 0) continue;
                const int2 q = ip + int2(dx, dy);
                if (q.x < 0 || q.y < 0 || q.x > maxPt.x || q.y > maxPt.y) continue;
                const uint candidate = splatTex.Load(int3(q, 0));
                if (candidate > bestPack) {
                    bestPack = candidate;
                    bestDelta = int2(-dx, -dy);
                }
            }
        }
    }

    if (bestPack == 0u) {
        // 5x5 outer ring crack fill
        [unroll] for (int dy = -2; dy <= 2; ++dy) {
            [unroll] for (int dx = -2; dx <= 2; ++dx) {
                if (abs(dx) <= 1 && abs(dy) <= 1) continue;
                const int2 q = ip + int2(dx, dy);
                if (q.x < 0 || q.y < 0 || q.x > maxPt.x || q.y > maxPt.y) continue;
                const uint candidate = splatTex.Load(int3(q, 0));
                if (candidate > bestPack) {
                    bestPack = candidate;
                    bestDelta = int2(-dx, -dy);
                }
            }
        }
    }

    if (bestPack == 0u) {
        scratchOut[outCoord] = gen;
        return;
    }

    const uint srcBit = (bestPack >> 23u) & 1u;
    const int2 srcCoord = clamp(decodeCoord(bestPack) + bestDelta, int2(0, 0), maxPt);
    const float3 srcA = realA.Load(int3(srcCoord, 0)).rgb;
    const float3 srcB = realB.Load(int3(srcCoord, 0)).rgb;
    // Never transport a static HUD/letterbox source pixel onto moving background.
    if (staticPixel(srcCoord, maxPt, srcA, srcB, float2(1.0, 0.0))) {
        scratchOut[outCoord] = gen;
        return;
    }
    const float3 color = (srcBit == 0u) ? srcA : srcB;
    if (!all(isfinite(color))) {
        scratchOut[outCoord] = gen;
        return;
    }

    float alpha = 1.0;
    if (!directHit) {
        uint covered = 0u;
        [unroll] for (int dy = -2; dy <= 2; ++dy) {
            [unroll] for (int dx = -2; dx <= 2; ++dx) {
                const int2 q = ip + int2(dx, dy);
                if (q.x < 0 || q.y < 0 || q.x > maxPt.x || q.y > maxPt.y) continue;
                if (splatTex.Load(int3(q, 0)) != 0u) ++covered;
            }
        }
        alpha = saturate((float(covered) - 6.0) / 12.0);
    }

    if (alpha <= 0.0) {
        scratchOut[outCoord] = gen;
        return;
    }

    float3 outRgb = (alpha >= 1.0) ? color : encodeColor(lerp(decodeColor(gen.rgb), decodeColor(color), alpha));
    if (!all(isfinite(outRgb))) outRgb = gen.rgb;
    scratchOut[outCoord] = float4(outRgb, gen.a);

    if (alpha > 0.5) {
        uint ignored = 0u;
        InterlockedAdd(diagCounters[uint2(bandId, 0u)], 1u, ignored);
        uint depthPx = 0u;
        if (bandId == 0u) depthPx = p.x + 1u;
        else if (bandId == 1u) depthPx = workW - p.x;
        else if (bandId == 2u) depthPx = p.y + 1u;
        else depthPx = workH - p.y;
        InterlockedMax(diagCounters[uint2(4u + bandId, 0u)], depthPx, ignored);
    }
}
