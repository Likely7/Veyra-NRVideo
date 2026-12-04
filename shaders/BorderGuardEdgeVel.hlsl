// SPDX-License-Identifier: GPL-3.0-or-later
// BorderGuardEdgeVel: estimates extrapolated entry velocity along the 4 edges from
// a 64px inner strip adjacent to each border band (mode 0), then fills empty rows/cols
// from up to 32 neighboring rows/cols (mode 1). Stored xy = mean uCur (B->A), z = count.
Texture2D<float4> inputTex : register(t0);
RWTexture2D<float4> outputTex : register(u0);

cbuffer Constants : register(b0) {
    uint workW;
    uint workH;
    uint bandW;
    uint bandH;
    uint maxDim;
    uint passMode;
    uint flowW;
    uint flowH;
};

uint mapCoord(uint coord, uint dstDim, uint srcDim) {
    return min(uint((float(coord) + 0.5) * float(dstDim) / float(srcDim)), dstDim - 1u);
}

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    const uint idx = id.x;
    const uint edge = id.y;
    if (edge >= 4u) return;
    const uint limit = (edge < 2u) ? workH : workW;
    if (idx >= maxDim) return;
    if (idx >= limit) {
        outputTex[uint2(idx, edge)] = float4(0.0, 0.0, 0.0, 0.0);
        return;
    }

    if (passMode == 0u) {
        float2 sum = float2(0.0, 0.0);
        float count = 0.0;
        if (edge == 0u) {
            // Left inner strip: [bandW, min(workW, bandW + 64))
            const uint x0 = min(bandW, workW);
            const uint x1 = min(workW, bandW + 64u);
            const uint fy = mapCoord(idx, flowH, workH);
            if (x0 < x1) {
                const uint fx0 = mapCoord(x0, flowW, workW);
                const uint fx1 = mapCoord(x1 - 1u, flowW, workW);
                for (uint fx = fx0; fx <= fx1; ++fx) {
                    const float4 v = inputTex.Load(int3(fx, fy, 0));
                    if (v.z >= 0.5 && all(isfinite(v.xy))) { sum += v.xy; count += 1.0; }
                }
            }
        } else if (edge == 1u) {
            // Right inner strip: [max(0, workW - bandW - 64), workW - bandW)
            const uint x1 = (workW > bandW) ? (workW - bandW) : 0u;
            const uint x0 = (x1 > 64u) ? (x1 - 64u) : 0u;
            const uint fy = mapCoord(idx, flowH, workH);
            if (x0 < x1) {
                const uint fx0 = mapCoord(x0, flowW, workW);
                const uint fx1 = mapCoord(x1 - 1u, flowW, workW);
                for (uint fx = fx0; fx <= fx1; ++fx) {
                    const float4 v = inputTex.Load(int3(fx, fy, 0));
                    if (v.z >= 0.5 && all(isfinite(v.xy))) { sum += v.xy; count += 1.0; }
                }
            }
        } else if (edge == 2u) {
            // Top inner strip: [bandH, min(workH, bandH + 64))
            const uint y0 = min(bandH, workH);
            const uint y1 = min(workH, bandH + 64u);
            const uint fx = mapCoord(idx, flowW, workW);
            if (y0 < y1) {
                const uint fy0 = mapCoord(y0, flowH, workH);
                const uint fy1 = mapCoord(y1 - 1u, flowH, workH);
                for (uint fy = fy0; fy <= fy1; ++fy) {
                    const float4 v = inputTex.Load(int3(fx, fy, 0));
                    if (v.z >= 0.5 && all(isfinite(v.xy))) { sum += v.xy; count += 1.0; }
                }
            }
        } else {
            // Bottom inner strip: [max(0, workH - bandH - 64), workH - bandH)
            const uint y1 = (workH > bandH) ? (workH - bandH) : 0u;
            const uint y0 = (y1 > 64u) ? (y1 - 64u) : 0u;
            const uint fx = mapCoord(idx, flowW, workW);
            if (y0 < y1) {
                const uint fy0 = mapCoord(y0, flowH, workH);
                const uint fy1 = mapCoord(y1 - 1u, flowH, workH);
                for (uint fy = fy0; fy <= fy1; ++fy) {
                    const float4 v = inputTex.Load(int3(fx, fy, 0));
                    if (v.z >= 0.5 && all(isfinite(v.xy))) { sum += v.xy; count += 1.0; }
                }
            }
        }
        outputTex[uint2(idx, edge)] = (count > 0.5) ? float4(sum / count, count, 0.0) : float4(0.0, 0.0, 0.0, 0.0);
        return;
    }

    // Mode 1: tangentially smooth edge velocity across +/-24 neighbors with tight outlier
    // rejection and consensus gate, eliminating row-to-row horizontal zebra shredding on
    // parallax foregrounds (fences/palms/towers) while preserving uniform rigid pans.
    const float4 selfVal = inputTex.Load(int3(idx, edge, 0));
    float2 coarseSum = float2(0.0, 0.0);
    float coarseW = 0.0;
    for (int d = -24; d <= 24; d += 2) {
        const int ni = int(idx) + d;
        if (ni < 0 || ni >= int(limit)) continue;
        const float4 v = inputTex.Load(int3(ni, edge, 0));
        if (v.z > 0.5 && all(isfinite(v.xy))) {
            const float w = 1.0 - abs(float(d)) / 28.0;
            coarseSum += v.xy * w;
            coarseW += w;
        }
    }
    if (coarseW > 0.5) {
        const float2 meanVel = coarseSum / coarseW;
        const float tol = max(6.0, 0.16 * length(meanVel));
        float2 trimSum = float2(0.0, 0.0);
        float trimW = 0.0;
        float totalW = 0.0;
        for (int d = -32; d <= 32; d += 2) {
            const int ni = int(idx) + d;
            if (ni < 0 || ni >= int(limit)) continue;
            const float4 v = inputTex.Load(int3(ni, edge, 0));
            if (v.z > 0.5 && all(isfinite(v.xy))) {
                const float w = 1.0 - abs(float(d)) / 36.0;
                totalW += w;
                if (length(v.xy - meanVel) <= tol) {
                    trimSum += v.xy * w;
                    trimW += w;
                }
            }
        }
        if (trimW > 0.5 && trimW >= 0.55 * totalW) {
            outputTex[uint2(idx, edge)] = float4(trimSum / trimW, max(selfVal.z, 1.0), 0.0);
            return;
        }
        // High parallax variance along this edge segment: do not emit a corrupted blended speed.
        outputTex[uint2(idx, edge)] = float4(0.0, 0.0, 0.0, 0.0);
        return;
    }
    if (selfVal.z > 0.5) {
        outputTex[uint2(idx, edge)] = selfVal;
        return;
    }
    for (int d = 1; d <= 32; ++d) {
        float2 accum = float2(0.0, 0.0);
        float found = 0.0;
        const int prevIdx = int(idx) - d;
        if (prevIdx >= 0) {
            const float4 v = inputTex.Load(int3(prevIdx, edge, 0));
            if (v.z > 0.5) { accum += v.xy; found += 1.0; }
        }
        const int nextIdx = int(idx) + d;
        if (nextIdx < int(limit)) {
            const float4 v = inputTex.Load(int3(nextIdx, edge, 0));
            if (v.z > 0.5) { accum += v.xy; found += 1.0; }
        }
        if (found > 0.5) {
            outputTex[uint2(idx, edge)] = float4(accum / found, 1.0, 0.0);
            return;
        }
    }
    outputTex[uint2(idx, edge)] = float4(0.0, 0.0, 0.0, 0.0);
}
