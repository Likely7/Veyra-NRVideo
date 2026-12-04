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

// Protects anti-aliased fringes, drop shadows, and outlines around static HUD glyphs/icons/bars
// (e.g. top-right ammo counter & weapon icon) from being ripped or overwritten by splats.
// Requires >= 6 static grid hits (out of 25 in +/-12px) with real contrast so random moving
// textures (where 2 isolated coincidental matches are common) never false-trigger.
bool nearStaticHud(int2 ip, int2 maxPt) {
    float eps = (outputMode == 2u) ? (3.5 / 255.0) : (4.0 / 255.0);
    float contrastMin = (outputMode == 2u) ? (12.0 / 255.0) : (18.0 / 255.0);
    float3 cMin = float3(1e9, 1e9, 1e9);
    float3 cMax = float3(-1e9, -1e9, -1e9);
    uint staticHits = 0u;
    [unroll] for (int dy = -12; dy <= 12; dy += 6) {
        [unroll] for (int dx = -12; dx <= 12; dx += 6) {
            const int2 q = clamp(ip + int2(dx, dy), int2(0, 0), maxPt);
            const float3 a = realA.Load(int3(q, 0)).rgb;
            const float3 b = realB.Load(int3(q, 0)).rgb;
            if (outputMode == 1u) {
                const float peak = max(1.0, max(max(abs(a.r), abs(a.g)), max(abs(a.b), max(abs(b.r), max(abs(b.g), abs(b.b))))));
                eps = 0.015 * peak;
                contrastMin = 0.06 * peak;
            }
            if (all(abs(a - b) <= eps)) {
                ++staticHits;
                cMin = min(cMin, min(a, b));
                cMax = max(cMax, max(a, b));
            }
        }
    }
    if (staticHits < 6u) return false;
    const float3 span = cMax - cMin;
    return max(span.r, max(span.g, span.b)) >= contrastMin;
}

void boxMinMax3x3(Texture2D<float4> tex, int2 center, float2 velDir, int2 minPt, int2 maxPt, out float3 outMin, out float3 outMax) {
    outMin = float3(1e9, 1e9, 1e9);
    outMax = float3(-1e9, -1e9, -1e9);
    [unroll] for (int dy = -3; dy <= 3; dy += 3) {
        [unroll] for (int dx = -3; dx <= 3; dx += 3) {
            const int2 q = clamp(center + int2(dx, dy), minPt, maxPt);
            const float3 c = tex.Load(int3(q, 0)).rgb;
            outMin = min(outMin, c);
            outMax = max(outMax, c);
        }
    }
    // Motion-line +/-7px taps handle small percentage NVOF speed errors on thin fast-moving
    // diagonal wires/antennae without expanding perpendicular to motion.
    const int2 step = int2(round(velDir * 7.0));
    if (step.x != 0 || step.y != 0) {
        const float3 cP = tex.Load(int3(clamp(center + step, minPt, maxPt), 0)).rgb;
        const float3 cM = tex.Load(int3(clamp(center - step, minPt, maxPt), 0)).rgb;
        outMin = min(outMin, min(cP, cM));
        outMax = max(outMax, max(cP, cM));
    }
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

    // Try coherent forward-splat resolution first; reject noisy zebra-shredded splats and
    // static HUD / anti-aliased HUD halo pixels so clean VFG edges & corner HUD stay intact.
    bool splatApplied = false;
    if (bestPack != 0u) {
        const float3 aHere = realA.Load(int3(p, 0)).rgb;
        const float3 bHere = realB.Load(int3(p, 0)).rgb;
        if (!staticPixel(ip, maxPt, aHere, bHere) && !nearStaticHud(ip, maxPt)) {
            const uint srcBit = (bestPack >> 23u) & 1u;
            const int2 srcCoord = clamp(decodeCoord(bestPack) + bestDelta, int2(0, 0), maxPt);
            const float3 srcA = realA.Load(int3(srcCoord, 0)).rgb;
            const float3 srcB = realB.Load(int3(srcCoord, 0)).rgb;
            if (!staticPixel(srcCoord, maxPt, srcA, srcB) && !nearStaticHud(srcCoord, maxPt)) {
                // 2D spatial coherence check in 5x5 TGSM cross neighborhood: require BOTH
                // horizontal AND vertical continuity (bridging 1px forward-splat rounding cracks
                // while rejecting 1D row-sheared zebra slices on palms/fences/towers).
                uint horizOk = 0u;
                uint vertOk = 0u;
                const int offs[4] = { -2, -1, 1, 2 };
                [unroll] for (int oi = 0; oi < 4; ++oi) {
                    const int d = offs[oi];
                    const uint nh = sSplat[cy][cx + d];
                    if (nh != 0u && ((nh >> 23u) & 1u) == srcBit) {
                        const int2 dSrc = abs(decodeCoord(nh) - (srcCoord + int2(d, 0)));
                        if (dSrc.x <= 2 && dSrc.y <= 2) ++horizOk;
                    }
                    const uint nv = sSplat[cy + d][cx];
                    if (nv != 0u && ((nv >> 23u) & 1u) == srcBit) {
                        const int2 dSrc = abs(decodeCoord(nv) - (srcCoord + int2(0, d)));
                        if (dSrc.x <= 2 && dSrc.y <= 2) ++vertOk;
                    }
                }
                if (horizOk >= 1u && vertOk >= 1u) {
                    const float3 color = (srcBit == 0u) ? srcA : srcB;
                    if (all(isfinite(color))) {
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
                        if (alpha > 0.0) {
                            const float4 gen = generatedTex[p];
                            float3 outRgb = (alpha >= 1.0) ? color : encodeColor(lerp(decodeColor(gen.rgb), decodeColor(color), alpha));
                            if (!all(isfinite(outRgb))) outRgb = gen.rgb;
                            generatedTex[p] = float4(outRgb, gen.a);
                            splatApplied = true;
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
                    }
                }
            }
        }
    }
    if (splatApplied) return;

    // Flow-guided outer-border anti-dark-shadow repair for pixels without a coherent splat
    // (covers Native CUDA VFG / DLSS / FSR / RIFE / DML VFG across 213x120 px at 4K, scaling
    // proportionally at 720p/1080p). Specifically targets neural dark-shadow dips (luma & channels
    // dipping below realA/realB) verified against measured optical-flow trajectories (3x3 box),
    // eliminating TOP/BOT/LEFT/RIGHT dark shadow ribbons AND 128-160 px fast-pan dark-rim seams
    // while keeping bright moving objects, towers, poles, wires, and textured pans 100% intact.
    const uint marginX = min(fullBandW, max(28u, workW / 18u));
    const uint marginY = min(fullBandH, max(28u, workH / 18u));
    const float distX = float(min(p.x, workW - 1u - p.x));
    const float distY = float(min(p.y, workH - 1u - p.y));
    const float edgeProx = max(
        1.0 - smoothstep(float(marginX) * 0.72, float(marginX), distX),
        1.0 - smoothstep(float(marginY) * 0.72, float(marginY), distY));
    if (edgeProx <= 0.0) return;

    const float3 pC = realA.Load(int3(ip, 0)).rgb;
    const float3 qC = realB.Load(int3(ip, 0)).rgb;
    // Keep static HUD, letterbox, and stationary borders bit-exact.
    if (staticPixel(ip, maxPt, pC, qC)) return;

    const float4 gen = generatedTex[p];
    const int r = clamp(int(min(workW, workH) / 360u), 2, 6);
    const int xL = (p.x >= uint(r + 3)) ? (int(p.x) - r) : int(p.x);
    const int xR = (p.x + uint(r + 3) < workW) ? (int(p.x) + r) : int(p.x);
    const int yU = (p.y >= uint(r + 3)) ? (int(p.y) - r) : int(p.y);
    const int yD = (p.y + uint(r + 3) < workH) ? (int(p.y) + r) : int(p.y);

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

    // PQ-calibrated thresholds: in HDR10 PQ, even a 1.5-3/255 code dip is a 8-14% luminance drop
    // in nits (clearly visible as a dark sky ribbon), whereas real moving objects verified via
    // 3x3 (+/-3px) flow-box matching have err <= 0.75/255.
    float eps = (outputMode == 2u) ? (0.5 / 255.0) : (1.5 / 255.0);
    float supportLo = (outputMode == 2u) ? (0.75 / 255.0) : (2.5 / 255.0);
    float supportHi = (outputMode == 2u) ? (2.25 / 255.0) : (7.0 / 255.0);
    if (outputMode == 1u) {
        const float peak = max(1.0, max(envMax.r, max(envMax.g, envMax.b)));
        eps = 0.005 * peak;
        supportLo = 0.010 * peak;
        supportHi = 0.028 * peak;
    }
    // Dark-shadow gate: only repair genuine luminance/shadow dips below envMin (never touch
    // pixels inside the envelope or bright/high-chroma foreground objects like bright bars).
    const float3 lumaW = float3(0.2627, 0.6780, 0.0593);
    const float genLuma = dot(gen.rgb, lumaW);
    const float envMinLuma = dot(envMin, lumaW);
    if (genLuma >= envMinLuma - eps || !all(gen.rgb <= envMax + eps * 2.0)) return;

    // Safe in-bounds rectangle excluding the outer 3px dark vignette/overscan rim.
    const int minXi = (p.x >= 3u && workW > 6u) ? 3 : 0;
    const int maxXi = (p.x + 3u < workW && workW > 6u) ? int(workW - 4u) : int(workW - 1u);
    const int minYi = (p.y >= 3u && workH > 6u) ? 3 : 0;
    const int maxYi = (p.y + 3u < workH && workH > 6u) ? int(workH - 4u) : int(workH - 1u);
    const int2 safeMinPt = int2(minXi, minYi);
    const int2 safeMaxPt = int2(maxXi, maxYi);
    const float t = clamp(interpT, 0.05, 0.95);
    const float2 fp = float2(p);

    const bool verticalEdge = (bandId == 0u || bandId == 1u);
    const float2 tanDir = verticalEdge ? float2(0.0, 1.0) : float2(1.0, 0.0);
    const float2 inDir = (bandId == 0u) ? float2(1.0, 0.0)
                       : (bandId == 1u) ? float2(-1.0, 0.0)
                       : (bandId == 2u) ? float2(0.0, 1.0) : float2(0.0, -1.0);

    // Probe measured optical flow at local + clean inward locations (scaled with work resolution).
    const float sScale = clamp(float(min(workW, workH)) / 2160.0, 0.35, 1.0);
    const float2 probeOffsets[7] = {
        float2(0.0, 0.0),
        inDir * (32.0 * sScale),
        inDir * (80.0 * sScale),
        inDir * (160.0 * sScale),
        inDir * (260.0 * sScale),
        inDir * (128.0 * sScale) - tanDir * (128.0 * sScale),
        inDir * (128.0 * sScale) + tanDir * (128.0 * sScale)
    };

    float bestErr = 1e6;
    float3 bestTarget = max(gen.rgb, envMin - eps);
    bool anyFlow = false;

    [unroll] for (int fi = 0; fi < 7; ++fi) {
        const float2 probePt = clamp(fp + probeOffsets[fi], float2(0.0, 0.0), float2(maxPt));
        const float4 cf = uCurTex.Load(flowCoord(uint2(round(probePt))));
        if (cf.z < 0.5 || !all(isfinite(cf.xy)) || dot(cf.xy, cf.xy) < 2.25) continue;
        anyFlow = true;
        const float2 vel = -cf.xy;
        const float velLen = length(vel);
        const float2 velDir = (velLen > 1e-3) ? (vel / velLen) : float2(0.0, 0.0);
        const float2 pA = fp - t * vel;
        const float2 pB = fp + (1.0 - t) * vel;
        const bool inA = (pA.x >= float(minXi) && pA.x <= float(maxXi) && pA.y >= float(minYi) && pA.y <= float(maxYi));
        const bool inB = (pB.x >= float(minXi) && pB.x <= float(maxXi) && pB.y >= float(minYi) && pB.y <= float(maxYi));
        if (inA && inB) {
            float3 minA, maxA, minB, maxB;
            boxMinMax3x3(realA, int2(round(pA)), velDir, safeMinPt, safeMaxPt, minA, maxA);
            boxMinMax3x3(realB, int2(round(pB)), velDir, safeMinPt, safeMaxPt, minB, maxB);
            // Bilateral dark-dip check: a genuine moving dark object (tower/wire/pole) exists in
            // BOTH realA(pA) and realB(pB), so max(minA, minB) is dark too. A hallucinated dark
            // border shadow on sky dips strictly below max(minA, minB).
            const float3 candMin = max(minA, minB);
            const float3 dip = max(candMin - gen.rgb, 0.0);
            const float err = max(dip.r, max(dip.g, dip.b));
            if (err < bestErr) {
                bestErr = err;
                bestTarget = max(gen.rgb, min(envMin, candMin) - eps);
                if (bestErr <= supportLo) break;
            }
        } else if (fi >= 2 && (inA != inB)) {
            // Clean inward-flow single-sided disocclusion: validate against the single in-bounds
            // frame (excluding the 3px dark rim). Keeps real entering/exiting dark objects sharp
            // while lifting dark-rim/OOB shadow seams directly to the true in-bounds sky/background.
            float3 boxMin, boxMax;
            if (inB) boxMinMax3x3(realB, int2(round(pB)), velDir, safeMinPt, safeMaxPt, boxMin, boxMax);
            else     boxMinMax3x3(realA, int2(round(pA)), velDir, safeMinPt, safeMaxPt, boxMin, boxMax);
            const float3 dip = max(boxMin - gen.rgb, 0.0);
            const float err = max(dip.r, max(dip.g, dip.b));
            if (err < bestErr) {
                bestErr = err;
                bestTarget = max(gen.rgb, boxMin - eps);
                if (bestErr <= supportLo) break;
            }
        }
    }
    if (bestErr <= supportLo) return;

    // If no valid motion probe existed (stationary or featureless uniform sky/wall), measure
    // dark dip directly against the local temporal envelope.
    if (!anyFlow) {
        const float3 dip = max(envMin - gen.rgb, 0.0);
        bestErr = max(dip.r, max(dip.g, dip.b));
        bestTarget = max(gen.rgb, envMin - eps);
    }

    const float fakeConf = smoothstep(supportLo, supportHi, bestErr);
    const float w = edgeProx * fakeConf;
    if (w <= 0.0) return;
    float3 outRgb = (w >= 1.0) ? bestTarget : encodeColor(lerp(decodeColor(gen.rgb), decodeColor(bestTarget), w));
    if (!all(isfinite(outRgb))) outRgb = gen.rgb;
    generatedTex[p] = float4(outRgb, gen.a);
}
