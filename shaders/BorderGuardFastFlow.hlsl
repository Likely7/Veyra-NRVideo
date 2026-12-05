// SPDX-License-Identifier: GPL-3.0-or-later
// BorderGuardFastFlow: 2-level RGB coarse-to-fine direct-queue border-only motion estimator
// with edge-aware matching, minimum-displacement aperture regularization, and
// forward-backward (A<->B) consistency rejection for sole-consumer BorderGuard.
//
// passMode 0: Coarse B->A search (coarseW x coarseH, max 320x180, +-32 coarse px = +-128px @ 720p / +-384px @ 4K)
// passMode 1: Coarse A->B search (coarseW x coarseH, wider band for forward-backward rejection)
// passMode 2: Fine B->A refinement (histW x histH, max 640x360, 3x3 coarse candidates + +-2 fine + parabolic + FB check)
// passMode 3: 3x3 confidence-weighted spatial median filter (histW x histH -> borderFlow_[parity])
Texture2D<float4> srcColor : register(t0);     // Mode 0/2: curColor; Mode 1: prevColor
Texture2D<float4> refColor : register(t1);     // Mode 0/2: prevColor; Mode 1: curColor
Texture2D<float4> auxFlowA : register(t2);     // Mode 2: coarseFwd; Mode 3: borderFlowRaw
Texture2D<float4> auxFlowB : register(t3);     // Mode 2: coarseBwd
RWTexture2D<float4> outFlow : register(u0);

cbuffer Constants : register(b0) {
    uint workW;
    uint workH;
    uint outW;      // coarseW (modes 0,1) or histW (modes 2,3)
    uint outH;      // coarseH (modes 0,1) or histH (modes 2,3)
    uint bandW;
    uint bandH;
    uint passMode;  // 0=coarseFwd, 1=coarseBwd, 2=fine+FB, 3=median3x3
    uint coarseW;
    uint coarseH;
    uint pad0;
    uint pad1;
    uint pad2;
};

bool inActiveBorder(uint2 p, uint marginExtra) {
    const float wx = (float(p.x) + 0.5) * float(workW) / float(outW);
    const float wy = (float(p.y) + 0.5) * float(workH) / float(outH);
    const float mx = float(bandW + marginExtra);
    const float my = float(bandH + marginExtra);
    return wx < mx || wx >= (float(workW) - mx) || wy < my || wy >= (float(workH) - my);
}

bool inFrame(int2 q, int w, int h) {
    return q.x >= 0 && q.y >= 0 && q.x < w && q.y < h;
}

float rgbDiff(float3 a, float3 b) {
    const float3 d = abs(a - b);
    return (d.r + d.g + d.b) * (1.0 / 3.0);
}

// Edge-aware 3x3 dense RGB SAD using preloaded srcColor patch (cuts src loads ~1000x).
float patchSad3x3Cached(float3 sp[9], bool spIn[9], int2 p, int2 d, int w, int h) {
    const int2 q = p + d;
    float s = 0.0;
    float cnt = 0.0;
    uint idx = 0u;
    [unroll] for (int oy = -1; oy <= 1; ++oy) {
        [unroll] for (int ox = -1; ox <= 1; ++ox) {
            const int2 qs = q + int2(ox, oy);
            if (spIn[idx] && inFrame(qs, w, h)) {
                s += rgbDiff(sp[idx], refColor.Load(int3(qs, 0)).rgb);
                cnt += 1.0;
            }
            ++idx;
        }
    }
    return (cnt >= 4.0) ? (s / cnt) : 1.0;
}

// Edge-aware 5x5 13-tap RGB SAD using preloaded srcColor patch.
float patchSad5x5Cached(float3 sp[13], bool spIn[13], int2 p, int2 d, int w, int h) {
    const int2 q = p + d;
    float s = 0.0;
    float cnt = 0.0;
    uint idx = 0u;
    [unroll] for (int oy = -1; oy <= 1; ++oy) {
        [unroll] for (int ox = -1; ox <= 1; ++ox) {
            const int2 qs = q + int2(ox, oy);
            if (spIn[idx] && inFrame(qs, w, h)) {
                s += rgbDiff(sp[idx], refColor.Load(int3(qs, 0)).rgb);
                cnt += 1.0;
            }
            ++idx;
        }
    }
    const int2 ring[4] = { int2(-2, 0), int2(2, 0), int2(0, -2), int2(0, 2) };
    [unroll] for (int i = 0; i < 4; ++i) {
        const int2 qs = q + ring[i];
        if (spIn[9u + i] && inFrame(qs, w, h)) {
            s += 0.5 * rgbDiff(sp[9u + i], refColor.Load(int3(qs, 0)).rgb);
            cnt += 0.5;
        }
    }
    return (cnt >= 4.0) ? (s / cnt) : 1.0;
}

float localContrast(int2 p, int w, int h, int radius) {
    float3 lo = float3(1.0, 1.0, 1.0);
    float3 hi = float3(0.0, 0.0, 0.0);
    for (int oy = -radius; oy <= radius; ++oy) {
        for (int ox = -radius; ox <= radius; ++ox) {
            const int2 q = clamp(p + int2(ox, oy), int2(0, 0), int2(w - 1, h - 1));
            const float3 c = srcColor.Load(int3(q, 0)).rgb;
            lo = min(lo, c);
            hi = max(hi, c);
        }
    }
    const float3 span = hi - lo;
    return max(span.r, max(span.g, span.b));
}

// Tiny minimum-displacement penalty breaks ties cleanly along 1D vertical/horizontal bars
// (solves the aperture problem without biasing genuine texture matches).
float regPenalty(int2 d) {
    return 0.00035 * length(float2(d));
}

[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (id.x >= outW || id.y >= outH) return;

    // Mode 3: 3x3 confidence-weighted spatial median filter (suppresses isolated outliers).
    if (passMode == 3u) {
        if (!inActiveBorder(id.xy, 160u)) {
            outFlow[id.xy] = float4(0.0, 0.0, 0.0, 1.0);
            return;
        }
        float xs[9], ys[9], cs[9];
        uint n = 0u;
        const int2 lim = int2(int(outW) - 1, int(outH) - 1);
        [unroll] for (int dy = -1; dy <= 1; ++dy) {
            [unroll] for (int dx = -1; dx <= 1; ++dx) {
                const int2 q = clamp(int2(id.xy) + int2(dx, dy), int2(0, 0), lim);
                const float4 v = auxFlowA.Load(int3(q, 0));
                if (v.z >= 0.45 && all(isfinite(v.xy))) {
                    xs[n] = v.x;
                    ys[n] = v.y;
                    cs[n] = v.z;
                    ++n;
                }
            }
        }
        if (n < 5u) {
            outFlow[id.xy] = float4(0.0, 0.0, 0.0, 1.0);
            return;
        }
        for (uint i = 1u; i < n; ++i) {
            const float kx = xs[i], ky = ys[i], kc = cs[i];
            int j = int(i) - 1;
            while (j >= 0 && xs[j] > kx) { xs[j + 1] = xs[j]; --j; }
            xs[j + 1] = kx;
            j = int(i) - 1;
            while (j >= 0 && ys[j] > ky) { ys[j + 1] = ys[j]; --j; }
            ys[j + 1] = ky;
            j = int(i) - 1;
            while (j >= 0 && cs[j] > kc) { cs[j + 1] = cs[j]; --j; }
            cs[j + 1] = kc;
        }
        const uint mid = n / 2u;
        // Reject locally chaotic neighborhoods (spread > 6 work px) so noisy matches never
        // get amplified by BorderGuardSplat's second-order acceleration.
        const float spread = max(xs[n - 1u] - xs[0], ys[n - 1u] - ys[0]);
        const float coherent = 1.0 - smoothstep(6.0, 14.0, spread);
        outFlow[id.xy] = float4(xs[mid], ys[mid], saturate(cs[mid] * coherent), 1.0);
        return;
    }

    // Modes 0 & 1: Register-cached exhaustive step-1 coarse RGB search on max 160x90
    // over [-16, +16] (+-128px @ 720p / +-384px @ 4K) + parabolic sub-coarse refinement.
    if (passMode <= 1u) {
        const uint extra = (passMode == 1u) ? 320u : 180u;
        if (!inActiveBorder(id.xy, extra)) {
            outFlow[id.xy] = float4(0.0, 0.0, 0.0, 1.0);
            return;
        }
        const int2 p = int2(id.xy);
        const int W = int(outW), H = int(outH);
        float3 sp[9];
        bool spIn[9];
        float3 lo = float3(1.0, 1.0, 1.0);
        float3 hi = float3(0.0, 0.0, 0.0);
        uint idx = 0u;
        [unroll] for (int oy = -1; oy <= 1; ++oy) {
            [unroll] for (int ox = -1; ox <= 1; ++ox) {
                const int2 ps = p + int2(ox, oy);
                spIn[idx] = inFrame(ps, W, H);
                const float3 c = srcColor.Load(int3(clamp(ps, int2(0, 0), int2(W - 1, H - 1)), 0)).rgb;
                sp[idx] = c;
                lo = min(lo, c);
                hi = max(hi, c);
                ++idx;
            }
        }
        const float3 span = hi - lo;
        const float contrast = max(span.r, max(span.g, span.b));
        const float sad0 = patchSad3x3Cached(sp, spIn, p, int2(0, 0), W, H);
        if (contrast < 0.010 || sad0 < 0.003) {
            outFlow[id.xy] = float4(0.0, 0.0, (contrast >= 0.015 && sad0 < 0.003) ? 0.9 : 0.0, 1.0);
            return;
        }

        int2 bestD = int2(0, 0);
        float bestSad = sad0;
        float bestCost = sad0 * 0.98;
        for (int dy = -16; dy <= 16; ++dy) {
            for (int dx = -16; dx <= 16; ++dx) {
                if (dx == 0 && dy == 0) continue;
                const int2 d = int2(dx, dy);
                if (!inFrame(p + d, W, H)) continue;
                const float s = patchSad3x3Cached(sp, spIn, p, d, W, H);
                const float c = s + regPenalty(d) * 2.0;
                if (c < bestCost) { bestCost = c; bestSad = s; bestD = d; }
            }
        }
        float subX = 0.0, subY = 0.0;
        if (inFrame(p + bestD + int2(-1, 0), W, H) && inFrame(p + bestD + int2(1, 0), W, H)) {
            const float sL = patchSad3x3Cached(sp, spIn, p, bestD + int2(-1, 0), W, H);
            const float sR = patchSad3x3Cached(sp, spIn, p, bestD + int2( 1, 0), W, H);
            const float denom = sL - 2.0 * bestSad + sR;
            if (denom > 1e-4) subX = clamp(0.5 * (sL - sR) / denom, -0.5, 0.5);
        }
        if (inFrame(p + bestD + int2(0, -1), W, H) && inFrame(p + bestD + int2(0, 1), W, H)) {
            const float sU = patchSad3x3Cached(sp, spIn, p, bestD + int2(0, -1), W, H);
            const float sD = patchSad3x3Cached(sp, spIn, p, bestD + int2(0,  1), W, H);
            const float denom = sU - 2.0 * bestSad + sD;
            if (denom > 1e-4) subY = clamp(0.5 * (sU - sD) / denom, -0.5, 0.5);
        }
        const float relErr = bestSad / max(contrast * 0.60, 0.025);
        const float conf = (bestSad <= 0.095) ? saturate(1.0 - relErr) : 0.0;
        outFlow[id.xy] = float4(float2(bestD) + float2(subX, subY), conf, 1.0);
        return;
    }

    // Mode 2: Register-cached fine B->A refinement on max 640x360 + Forward-Backward consistency check.
    if (!inActiveBorder(id.xy, 160u)) {
        outFlow[id.xy] = float4(0.0, 0.0, 0.0, 1.0);
        return;
    }
    const int2 p = int2(id.xy);
    const int W = int(outW), H = int(outH);
    float3 sp[13];
    bool spIn[13];
    float3 lo = float3(1.0, 1.0, 1.0);
    float3 hi = float3(0.0, 0.0, 0.0);
    uint idx = 0u;
    [unroll] for (int oy = -1; oy <= 1; ++oy) {
        [unroll] for (int ox = -1; ox <= 1; ++ox) {
            const int2 ps = p + int2(ox, oy);
            spIn[idx] = inFrame(ps, W, H);
            const float3 c = srcColor.Load(int3(clamp(ps, int2(0, 0), int2(W - 1, H - 1)), 0)).rgb;
            sp[idx] = c;
            lo = min(lo, c);
            hi = max(hi, c);
            ++idx;
        }
    }
    const int2 ring[4] = { int2(-2, 0), int2(2, 0), int2(0, -2), int2(0, 2) };
    [unroll] for (int i = 0; i < 4; ++i) {
        const int2 ps = p + ring[i];
        spIn[9u + i] = inFrame(ps, W, H);
        const float3 c = srcColor.Load(int3(clamp(ps, int2(0, 0), int2(W - 1, H - 1)), 0)).rgb;
        sp[9u + i] = c;
        lo = min(lo, c);
        hi = max(hi, c);
    }
    const float3 span = hi - lo;
    const float contrast = max(span.r, max(span.g, span.b));
    const float sad0 = patchSad5x5Cached(sp, spIn, p, int2(0, 0), W, H);
    if (contrast < 0.012 || sad0 < 0.004) {
        outFlow[id.xy] = float4(0.0, 0.0, (contrast >= 0.02 && sad0 < 0.004) ? 0.9 : 0.0, 1.0);
        return;
    }

    // Gather 3x3 coarse B->A candidates around p/4 (scaled x4) PLUS direct small-motion grid [-6,+6] step 3.
    const int2 cLim = int2(int(coarseW) - 1, int(coarseH) - 1);
    const int2 cp = clamp(p / 4, int2(0, 0), cLim);
    int2 bestD = int2(0, 0);
    float bestSad = sad0;
    float bestCost = sad0 * 0.98;
    [unroll] for (int dy = -1; dy <= 1; ++dy) {
        [unroll] for (int dx = -1; dx <= 1; ++dx) {
            const float4 cf = auxFlowA.Load(int3(clamp(cp + int2(dx, dy), int2(0, 0), cLim), 0));
            if (cf.z <= 0.05) continue;
            const int2 d = int2(round(cf.xy * 4.0));
            if (!inFrame(p + d, W, H)) continue;
            const float s = patchSad5x5Cached(sp, spIn, p, d, W, H);
            const float c = s + regPenalty(d) * 0.35;
            if (c < bestCost) { bestCost = c; bestSad = s; bestD = d; }
        }
    }
    [unroll] for (int sy = -6; sy <= 6; sy += 3) {
        [unroll] for (int sx = -6; sx <= 6; sx += 3) {
            if (sx == 0 && sy == 0) continue;
            const int2 d = int2(sx, sy);
            if (!inFrame(p + d, W, H)) continue;
            const float s = patchSad5x5Cached(sp, spIn, p, d, W, H);
            const float c = s + regPenalty(d) * 0.35;
            if (c < bestCost) { bestCost = c; bestSad = s; bestD = d; }
        }
    }

    // 2-step fine search around winning coarse candidate: step 2 in [-4, +4], then step 1 in [-1, +1]
    int2 midD = bestD;
    float midSad = bestSad;
    float midCost = bestCost;
    [unroll] for (int dy = -4; dy <= 4; dy += 2) {
        [unroll] for (int dx = -4; dx <= 4; dx += 2) {
            if (dx == 0 && dy == 0) continue;
            const int2 d = bestD + int2(dx, dy);
            if (!inFrame(p + d, W, H)) continue;
            const float s = patchSad5x5Cached(sp, spIn, p, d, W, H);
            const float c = s + regPenalty(d) * 0.35;
            if (c < midCost) { midCost = c; midSad = s; midD = d; }
        }
    }
    int2 fineD = midD;
    float fineSad = midSad;
    float fineCost = midCost;
    [unroll] for (int dy = -1; dy <= 1; ++dy) {
        [unroll] for (int dx = -1; dx <= 1; ++dx) {
            if (dx == 0 && dy == 0) continue;
            const int2 d = midD + int2(dx, dy);
            if (!inFrame(p + d, W, H)) continue;
            const float s = patchSad5x5Cached(sp, spIn, p, d, W, H);
            const float c = s + regPenalty(d) * 0.35;
            if (c < fineCost) { fineCost = c; fineSad = s; fineD = d; }
        }
    }

    if (sad0 <= fineSad * 1.04) {
        const float zConf = (sad0 <= 0.03) ? saturate(1.0 - sad0 / max(contrast * 0.45, 0.025)) : 0.0;
        outFlow[id.xy] = float4(0.0, 0.0, zConf, 1.0);
        return;
    }

    // Parabolic sub-pixel refinement.
    float subX = 0.0, subY = 0.0;
    if (inFrame(p + fineD + int2(-1, 0), W, H) && inFrame(p + fineD + int2(1, 0), W, H)) {
        const float sL = patchSad5x5Cached(sp, spIn, p, fineD + int2(-1, 0), W, H);
        const float sR = patchSad5x5Cached(sp, spIn, p, fineD + int2( 1, 0), W, H);
        const float denom = sL - 2.0 * fineSad + sR;
        if (denom > 1e-4) subX = clamp(0.5 * (sL - sR) / denom, -0.5, 0.5);
    }
    if (inFrame(p + fineD + int2(0, -1), W, H) && inFrame(p + fineD + int2(0, 1), W, H)) {
        const float sU = patchSad5x5Cached(sp, spIn, p, fineD + int2(0, -1), W, H);
        const float sD = patchSad5x5Cached(sp, spIn, p, fineD + int2(0,  1), W, H);
        const float denom = sU - 2.0 * fineSad + sD;
        if (denom > 1e-4) subY = clamp(0.5 * (sU - sD) / denom, -0.5, 0.5);
    }

    const float2 fineFlow = float2(fineD) + float2(subX, subY);

    // Forward-Backward consistency check against 4x coarseBwd:
    // coarse texel c covers fine [4c .. 4c+3], centered at 4c + 1.5 -> c = (qf - 1.5) * 0.25.
    const float2 qf = float2(p) + fineFlow;
    const int2 qc = clamp(int2(round((qf - 1.5) * 0.25)), int2(0, 0), cLim);
    float minFbErr = 1e9;
    [unroll] for (int dy = -1; dy <= 1; ++dy) {
        [unroll] for (int dx = -1; dx <= 1; ++dx) {
            const float4 cb = auxFlowB.Load(int3(clamp(qc + int2(dx, dy), int2(0, 0), cLim), 0));
            if (cb.z > 0.1) {
                minFbErr = min(minFbErr, length(fineFlow + cb.xy * 4.0));
            }
        }
    }
    const float fbTolerance = max(2.8, 0.07 * length(fineFlow));
    const float fbTrust = 1.0 - smoothstep(fbTolerance, fbTolerance * 1.6, minFbErr);

    const float relErr = fineSad / max(contrast * 0.40, 0.020);
    const float gainOverZero = 1.0 - fineSad / max(sad0, 1e-4);
    float conf = saturate(1.0 - relErr) * smoothstep(0.18, 0.48, gainOverZero) * fbTrust;
    if (fineSad > 0.042 || minFbErr > fbTolerance * 1.5) conf = 0.0;

    const float2 scale = float2(workW, workH) / float2(outW, outH);
    outFlow[id.xy] = float4(fineFlow * scale, conf, 1.0);
}
