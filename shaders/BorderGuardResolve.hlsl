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
    float interpT;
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

bool staticPixel(int2 ip, int2 maxPt, float3 a, float3 b) {
    float eps = 2.0 / 255.0;
    if (outputMode == 1u) {
        const float peak = max(1.0, max(max(abs(a.r), abs(a.g)), max(abs(a.b), max(abs(b.r), max(abs(b.g), abs(b.b))))));
        eps = 0.008 * peak;
    }
    if (!all(abs(a - b) <= eps)) return false;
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

    const int2 maxPt = int2(int(workW) - 1, int(workH) - 1);
    const int2 ip = int2(p);

    // Outer-border temporal-envelope anti-shadow-flicker repair for pixels without a rigid splat
    // (covers neural border dark-shadow dips and bright halos on legacy CUDA VFG / DLSS / FSR / RIFE).
    // Uses symmetric temporal-pair verification (realA(p - t*D) ≈ gen(p) ≈ realB(p + (1-t)*D))
    // so genuine fast-moving foreground objects crossing the border remain crisp and unclipped,
    // while hallucinated out-of-bounds dark shadow ribbons and bright halos are clamped cleanly.
    if (bestPack == 0u) {
        const uint distEdge = min(min(p.x, workW - 1u - p.x), min(p.y, workH - 1u - p.y));
        const uint envMargin = min(max(28u, min(workW, workH) / 42u), min(fullBandW, fullBandH));
        if (distEdge >= envMargin) return;

        const float4 gen = generatedTex[p];
        const int r = max(2, int(envMargin / 9u));
        const int xL = (p.x >= uint(r + 2)) ? (int(p.x) - r) : int(p.x);
        const int xR = (p.x + uint(r + 2) < workW) ? (int(p.x) + r) : int(p.x);
        const int yU = (p.y >= uint(r + 2)) ? (int(p.y) - r) : int(p.y);
        const int yD = (p.y + uint(r + 2) < workH) ? (int(p.y) + r) : int(p.y);

        const float3 pC = realA.Load(int3(ip, 0)).rgb;
        const float3 qC = realB.Load(int3(ip, 0)).rgb;
        const float3 pL = realA.Load(int3(xL, ip.y, 0)).rgb;
        const float3 pR = realA.Load(int3(xR, ip.y, 0)).rgb;
        const float3 pU = realA.Load(int3(ip.x, yU, 0)).rgb;
        const float3 pD = realA.Load(int3(ip.x, yD, 0)).rgb;
        const float3 qL = realB.Load(int3(xL, ip.y, 0)).rgb;
        const float3 qR = realB.Load(int3(xR, ip.y, 0)).rgb;
        const float3 qU = realB.Load(int3(ip.x, yU, 0)).rgb;
        const float3 qD = realB.Load(int3(ip.x, yD, 0)).rgb;

        const float3 envMin = min(min(min(pC, qC), min(pL, pR)), min(min(pU, pD), min(min(qL, qR), min(qU, qD))));
        const float3 envMax = max(max(max(pC, qC), max(pL, pR)), max(max(pU, pD), max(max(qL, qR), max(qU, qD))));

        float eps = 3.5 / 255.0;
        float supportLo = 10.0 / 255.0;
        float supportHi = 20.0 / 255.0;
        if (outputMode == 1u) {
            const float peak = max(1.0, max(envMax.r, max(envMax.g, envMax.b)));
            eps = 0.014 * peak;
            supportLo = 0.040 * peak;
            supportHi = 0.080 * peak;
        }
        // Fast path: >99% of border pixels already lie within the local temporal envelope.
        if (all(gen.rgb >= envMin - eps) && all(gen.rgb <= envMax + eps)) return;

        // Safe in-bounds rectangle (excludes the outer 2px rim when p itself is inward).
        const float minX = (p.x >= 2u && workW > 4u) ? 2.0 : 0.0;
        const float maxX = (p.x + 2u < workW && workW > 4u) ? float(workW - 3u) : float(workW - 1u);
        const float minY = (p.y >= 2u && workH > 4u) ? 2.0 : 0.0;
        const float maxY = (p.y + 2u < workH && workH > 4u) ? float(workH - 3u) : float(workH - 1u);
        const float t = clamp(interpT, 0.05, 0.95);
        const float2 fp = float2(p);

        float bestErr = 1e6;

        // Step 1: Fast-path flow verification using local and inward border flow vectors.
        const bool verticalEdge = (bandId == 0u || bandId == 1u);
        const float2 tanDir = verticalEdge ? float2(0.0, 1.0) : float2(1.0, 0.0);
        const float2 inDir = (bandId == 0u) ? float2(1.0, 0.0)
                           : (bandId == 1u) ? float2(-1.0, 0.0)
                           : (bandId == 2u) ? float2(0.0, 1.0) : float2(0.0, -1.0);

        [unroll] for (int fi = 0; fi < 3; ++fi) {
            const float2 probePt = clamp(fp + inDir * float(fi * 32), float2(0.0, 0.0), float2(maxPt));
            const float4 cf = uCurTex.Load(flowCoord(uint2(round(probePt))));
            if (cf.z >= 0.5 && all(isfinite(cf.xy)) && dot(cf.xy, cf.xy) >= 2.25) {
                const float2 vel = -cf.xy;
                const float2 pA = fp - t * vel;
                const float2 pB = fp + (1.0 - t) * vel;
                if (pA.x >= minX && pA.x <= maxX && pA.y >= minY && pA.y <= maxY &&
                    pB.x >= minX && pB.x <= maxX && pB.y >= minY && pB.y <= maxY) {
                    const float3 cA = realA.Load(int3(int2(round(pA)), 0)).rgb;
                    const float3 cB = realB.Load(int3(int2(round(pB)), 0)).rgb;
                    const float3 dA = abs(gen.rgb - cA);
                    const float3 dB = abs(gen.rgb - cB);
                    const float err = max(max(dA.r, max(dA.g, dA.b)), max(dB.r, max(dB.g, dB.b)));
                    bestErr = min(bestErr, err);
                }
            }
        }
        if (bestErr <= supportLo) return;

        // Step 2: Coarse-to-fine symmetric trajectory search along the border for fast panning
        // objects (e.g. poles/railings crossing a uniform background where NVOF falls on background).
        const uint alongDim = verticalEdge ? workH : workW;
        const int maxHalfTan = clamp(int(alongDim / 36u), 32, 112);
        const int coarseStep = max(4, maxHalfTan / 13);
        const int normStep = max(4, int(envMargin / 4u));
        int bestTHalf = 0;
        int bestNHalf = 0;

        for (int ni = -1; ni <= 1; ++ni) {
            const int nHalf = ni * normStep;
            for (int tHalf = -maxHalfTan; tHalf <= maxHalfTan; tHalf += coarseStep) {
                const float2 fullDisp = tanDir * float(tHalf * 2) + inDir * float(nHalf * 2);
                const float2 pA = fp - t * fullDisp;
                const float2 pB = fp + (1.0 - t) * fullDisp;
                if (pA.x < minX || pA.x > maxX || pA.y < minY || pA.y > maxY ||
                    pB.x < minX || pB.x > maxX || pB.y < minY || pB.y > maxY) continue;
                const float3 cA = realA.Load(int3(int2(round(pA)), 0)).rgb;
                const float3 cB = realB.Load(int3(int2(round(pB)), 0)).rgb;
                const float3 dA = abs(gen.rgb - cA);
                const float3 dB = abs(gen.rgb - cB);
                const float err = max(max(dA.r, max(dA.g, dA.b)), max(dB.r, max(dB.g, dB.b)));
                if (err < bestErr) {
                    bestErr = err;
                    bestTHalf = tHalf;
                    bestNHalf = nHalf;
                    if (bestErr <= supportLo) break;
                }
            }
            if (bestErr <= supportLo) break;
        }
        if (bestErr <= supportLo) return;

        // Fine refinement around the best coarse candidate to catch thin high-contrast edges.
        const int fineN = max(2, normStep / 3);
        for (int dn = -1; dn <= 1; ++dn) {
            const int nHalf = bestNHalf + dn * fineN;
            for (int dt = -4; dt <= 4; ++dt) {
                const int tHalf = bestTHalf + dt;
                const float2 fullDisp = tanDir * float(tHalf * 2) + inDir * float(nHalf * 2);
                const float2 pA = fp - t * fullDisp;
                const float2 pB = fp + (1.0 - t) * fullDisp;
                if (pA.x < minX || pA.x > maxX || pA.y < minY || pA.y > maxY ||
                    pB.x < minX || pB.x > maxX || pB.y < minY || pB.y > maxY) continue;
                const float3 cA = realA.Load(int3(int2(round(pA)), 0)).rgb;
                const float3 cB = realB.Load(int3(int2(round(pB)), 0)).rgb;
                const float3 dA = abs(gen.rgb - cA);
                const float3 dB = abs(gen.rgb - cB);
                const float err = max(max(dA.r, max(dA.g, dA.b)), max(dB.r, max(dB.g, dB.b)));
                bestErr = min(bestErr, err);
                if (bestErr <= supportLo) break;
            }
            if (bestErr <= supportLo) break;
        }
        if (bestErr <= supportLo) return;

        const float fakeConf = smoothstep(supportLo, supportHi, bestErr);
        const float w = (1.0 - smoothstep(float(envMargin) * 0.70, float(envMargin), float(distEdge))) * fakeConf;
        if (w <= 0.0) return;
        const float3 clamped = clamp(gen.rgb, envMin - eps, envMax + eps);
        float3 outRgb = (w >= 1.0) ? clamped : encodeColor(lerp(decodeColor(gen.rgb), decodeColor(clamped), w));
        if (!all(isfinite(outRgb))) outRgb = gen.rgb;
        generatedTex[p] = float4(outRgb, gen.a);
        return;
    }

    // Static guard: preserve static HUD, letterbox, and stationary borders.
    const float3 aHere = realA.Load(int3(p, 0)).rgb;
    const float3 bHere = realB.Load(int3(p, 0)).rgb;
    if (staticPixel(ip, maxPt, aHere, bHere)) return;

    const uint srcBit = (bestPack >> 23u) & 1u;
    const int2 srcCoord = clamp(decodeCoord(bestPack) + bestDelta, int2(0, 0), maxPt);
    const float3 srcA = realA.Load(int3(srcCoord, 0)).rgb;
    const float3 srcB = realB.Load(int3(srcCoord, 0)).rgb;
    // Never transport a static HUD/letterbox source pixel onto moving background.
    if (staticPixel(srcCoord, maxPt, srcA, srcB)) return;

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
