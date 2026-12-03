// SPDX-License-Identifier: GPL-3.0-or-later
// BorderGuardResolve: resolves forward-splatted single-frame edge pixels in-place onto
// the generated frame within the 4 border bands, using a 20x20 TGSM splat cache,
// early-out before touching generatedTex, SM 6.0 wave-reduced diagnostics, static-pixel
// protection, 3x3/5x5 crack filling, 5x5 coverage feathering, and SDR/scRGB/HDR10 blend.
#include "HdrColor.hlsli"

Texture2D<float4> realA : register(t0);
Texture2D<float4> realB : register(t1);
Texture2D<float4> uCurTex : register(t2);
Texture2D<uint> splatTex : register(t3);
ByteAddressBuffer disableFlag : register(t4);
RWTexture2D<float4> generatedTex : register(u0);
RWTexture2D<uint> diagCounters : register(u1); // [0..3] changed px, [4..7] max depth, [8] skippedCut

cbuffer Constants : register(b0) {
    uint workW;
    uint workH;
    uint bandOriginX;
    uint bandOriginY;
    uint bandW;
    uint bandH;
    uint bandId;        // 0=Left, 1=Right, 2=Top, 3=Bottom
    uint fullBandW;
    uint fullBandH;
    uint outputMode;    // 0=SDR sRGB, 1=scRGB linear FP16, 2=HDR10 PQ
    uint flags;         // bit1=checkDisableFlag
    uint flowW;
    uint flowH;
    uint pad0;
    uint pad1;
    uint pad2;
};

groupshared uint sSplat[20][20];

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

int3 flowCoord(uint2 wp) {
    const int2 fc = clamp(
        int2((float2(wp) + 0.5) * float2(flowW, flowH) / float2(workW, workH)),
        int2(0, 0), int2(int(flowW) - 1, int(flowH) - 1));
    return int3(fc, 0);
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
void main(uint3 id : SV_DispatchThreadID, uint3 gid : SV_GroupID, uint3 gtid : SV_GroupThreadID, uint gidx : SV_GroupIndex) {
    // Uniform across the entire dispatch: skip immediately on DLSS disable flag.
    if ((flags & 2u) != 0u && disableFlag.Load(0u) != 0u) {
        if (bandId == 0u && id.x == 0u && id.y == 0u) {
            uint ignored = 0u;
            InterlockedAdd(diagCounters[uint2(8u, 0u)], 1u, ignored);
        }
        return;
    }

    // Cooperative load of 20x20 splat neighborhood (16x16 tile + 2px apron) into TGSM.
    const int2 tileOrigin = int2(int(bandOriginX) + int(gid.x * 16u) - 2,
                                 int(bandOriginY) + int(gid.y * 16u) - 2);
    for (uint k = gidx; k < 400u; k += 256u) {
        const uint lx = k % 20u;
        const uint ly = k / 20u;
        const int2 gp = tileOrigin + int2(int(lx), int(ly));
        uint val = 0u;
        if (gp.x >= 0 && gp.y >= 0 && gp.x < int(workW) && gp.y < int(workH)) {
            const uint gx = uint(gp.x);
            const uint gy = uint(gp.y);
            if (gx < fullBandW || gx >= (workW - fullBandW) ||
                gy < fullBandH || gy >= (workH - fullBandH)) {
                val = splatTex.Load(int3(gp, 0));
            }
        }
        sSplat[ly][lx] = val;
    }
    GroupMemoryBarrierWithGroupSync();

    if (id.x >= bandW || id.y >= bandH) return;
    const uint2 p = uint2(bandOriginX + id.x, bandOriginY + id.y);
    if (p.x >= workW || p.y >= workH) return;

    const int cx = int(gtid.x) + 2;
    const int cy = int(gtid.y) + 2;

    uint bestPack = sSplat[cy][cx];
    int2 bestDelta = int2(0, 0);
    const bool directHit = (bestPack != 0u);

    if (!directHit) {
        // 3x3 crack fill from TGSM
        [unroll] for (int dy = -1; dy <= 1; ++dy) {
            [unroll] for (int dx = -1; dx <= 1; ++dx) {
                if (dx == 0 && dy == 0) continue;
                const uint candidate = sSplat[cy + dy][cx + dx];
                if (candidate > bestPack) {
                    bestPack = candidate;
                    bestDelta = int2(-dx, -dy);
                }
            }
        }
    }

    if (bestPack == 0u) {
        // 5x5 outer ring crack fill from TGSM
        [unroll] for (int dy = -2; dy <= 2; ++dy) {
            [unroll] for (int dx = -2; dx <= 2; ++dx) {
                if (abs(dx) <= 1 && abs(dy) <= 1) continue;
                const uint candidate = sSplat[cy + dy][cx + dx];
                if (candidate > bestPack) {
                    bestPack = candidate;
                    bestDelta = int2(-dx, -dy);
                }
            }
        }
    }

    // Fast path: 85-98% of band pixels have no splat within 5x5 -> never touch realA/realB/generatedTex!
    if (bestPack == 0u) return;

    const int2 maxPt = int2(int(workW) - 1, int(workH) - 1);
    const int2 ip = int2(p);

    // Static guard: preserve static HUD, letterbox, and stationary borders.
    const float3 aHere = realA.Load(int3(p, 0)).rgb;
    const float3 bHere = realB.Load(int3(p, 0)).rgb;
    const float4 curHere = uCurTex.Load(flowCoord(p));
    if (staticPixel(ip, maxPt, aHere, bHere, curHere.xy)) return;

    const uint srcBit = (bestPack >> 23u) & 1u;
    const int2 srcCoord = clamp(decodeCoord(bestPack) + bestDelta, int2(0, 0), maxPt);
    const float3 srcA = realA.Load(int3(srcCoord, 0)).rgb;
    const float3 srcB = realB.Load(int3(srcCoord, 0)).rgb;
    // Never transport a static HUD/letterbox source pixel onto moving background.
    if (staticPixel(srcCoord, maxPt, srcA, srcB, float2(1.0, 0.0))) return;

    const float3 color = (srcBit == 0u) ? srcA : srcB;
    if (!all(isfinite(color))) return;

    float alpha = 1.0;
    if (!directHit) {
        uint covered = 0u;
        [unroll] for (int dy = -2; dy <= 2; ++dy) {
            [unroll] for (int dx = -2; dx <= 2; ++dx) {
                if (sSplat[cy + dy][cx + dx] != 0u) ++covered;
            }
        }
        alpha = saturate((float(covered) - 6.0) / 12.0);
    }
    if (alpha <= 0.0) return;

    const float4 gen = generatedTex[p];
    float3 outRgb = (alpha >= 1.0) ? color : encodeColor(lerp(decodeColor(gen.rgb), decodeColor(color), alpha));
    if (!all(isfinite(outRgb))) outRgb = gen.rgb;
    generatedTex[p] = float4(outRgb, gen.a);

    if (alpha > 0.5) {
        uint depthPx = 0u;
        if (bandId == 0u) depthPx = p.x + 1u;
        else if (bandId == 1u) depthPx = workW - p.x;
        else if (bandId == 2u) depthPx = p.y + 1u;
        else depthPx = workH - p.y;
        const uint waveCount = WaveActiveCountBits(true);
        const uint waveMaxDepth = WaveActiveMax(depthPx);
        if (WaveIsFirstLane()) {
            uint ignored = 0u;
            InterlockedAdd(diagCounters[uint2(bandId, 0u)], waveCount, ignored);
            InterlockedMax(diagCounters[uint2(4u + bandId, 0u)], waveMaxDepth, ignored);
        }
    }
}
