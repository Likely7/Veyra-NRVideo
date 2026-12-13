// SPDX-License-Identifier: GPL-3.0-or-later
// A small screen-space mask for changing HUD contents inside stable rails.
// The full-resolution stillness pass supplies the temporal evidence. A rail
// must be a thin, continuous line with a stable inset on the inside.
#include "HudLockWeight.hlsli"

Texture2D<float4> currentTex : register(t0);
Texture2D<float4> stateTex : register(t1);
Texture2D<float4> previousTex : register(t2);
RWTexture2D<float> maskTex : register(u0);
cbuffer Constants : register(b0) {
    uint width, height, reset, outputMode;
    uint cellSize, maskWidth, maskHeight, pad;
};

float hudLuma(float3 rgb) {
    if (outputMode == 1) rgb = sqrt(max(rgb, 0) / 2.5);
    return dot(rgb, float3(0.2126, 0.7152, 0.0722));
}
float lumaAt(int2 p) { return hudLuma(currentTex[p].rgb); }
float previousLumaAt(int2 p) { return hudLuma(previousTex[p].rgb); }

struct Rail {
    int distance;
    float luminance;
    float inset;
    bool isStep;
};

static const float kStaticMin = 0.84;

Rail findRail(int2 p, int2 outward, int2 along, int radius, int probe, float edge) {
    Rail result = {0, 0, 0, false};
    const int2 limit = int2(width, height);
    const int2 extent = abs(outward) * (probe + 1) + abs(along) * int(cellSize);
    [loop] for (int i = int(cellSize / 2) + 1; i <= radius; ++i) {
        const int2 q = p + outward * i;
        if (any(q - extent < 0) || any(q + extent >= limit)) break;
        const float2 center = stateTex[q].xy;
        if (center.x < kStaticMin || center.y < edge * 0.70) continue;

        const float luminance = lumaAt(q);
        const float outerLuma = lumaAt(q + outward * probe);
        const float innerLuma = lumaAt(q - outward * probe);
        const float sideA = luminance - outerLuma;
        const float sideB = luminance - innerLuma;
        const bool thinRail = (sideA * sideB > 0.0) && (min(abs(sideA), abs(sideB)) >= edge * 0.75);

        const int2 inset = q - outward * (probe + 1);
        if (stateTex[inset].x < kStaticMin) continue;
        const float insetLuma = lumaAt(inset);
        // Recognize semi-transparent / filled HUD panel step borders and beveled edges too.
        const bool stepEdge = !thinRail &&
            abs(outerLuma - insetLuma) >= edge * 0.85 &&
            abs(luminance - outerLuma) >= edge * 0.65 &&
            abs(luminance - insetLuma) <= edge * 0.65;
        if (!thinRail && !stepEdge) continue;

        const int2 span = along * int(cellSize);
        const float2 left = stateTex[q - span].xy;
        const float2 right = stateTex[q + span].xy;
        if (min(left.x, right.x) < kStaticMin || min(left.y, right.y) < edge * 0.65 ||
            max(abs(lumaAt(q - span) - luminance), abs(lumaAt(q + span) - luminance)) > edge * 1.10)
            continue;

        if (thinRail) {
            result.distance = i;
            result.luminance = luminance;
            result.inset = insetLuma;
            result.isStep = false;
            return result;
        }
        if (result.distance == 0) {
            result.distance = i;
            result.luminance = luminance;
            result.inset = insetLuma;
            result.isStep = true;
        }
    }
    return result;
}

// A line-shaped scene element may have the same rails. Replace only cells
// where a foreground change exposes or covers a stable inset colour.
bool changesOverInset(int2 p, float insetA, float insetB, float edge) {
    const float a = previousLumaAt(p);
    const float b = lumaAt(p);
    const float distA = min(abs(a - insetA), abs(a - insetB));
    const float distB = min(abs(b - insetA), abs(b - insetB));
    return abs(a - b) >= edge * 0.65 && min(distA, distB) <= edge * 0.50;
}

bool shouldProtect(int2 p, int2 normal, int2 along, int radius, int probe, float edge) {
    const Rail a = findRail(p, -normal, along, radius, probe, edge);
    if (a.distance == 0) return false;
    const Rail b = findRail(p, normal, along, radius, probe, edge);
    if (b.distance == 0 || a.distance + b.distance < probe * 4 + 2) return false;
    if (abs(a.luminance - b.luminance) > edge * 1.25 ||
        abs(a.inset - b.inset) > edge * 1.00) return false;
    if (!a.isStep && !b.isStep &&
        min(abs(a.luminance - a.inset), abs(b.luminance - b.inset)) < edge * 0.75) return false;

    const int offsets[3] = {-int(cellSize / 2), 0, int((cellSize - 1) / 2)};
    // Corners keep one-pixel strokes at cell boundaries from slipping through.
    [unroll] for (int v = 0; v < 3; ++v) {
        [unroll] for (int u = 0; u < 3; ++u) {
            if (changesOverInset(p + normal * offsets[v] + along * offsets[u], a.inset, b.inset, edge))
                return true;
        }
    }
    return false;
}

// Protect compact high-contrast dynamic HUD widgets (ammo counters, timers, health numbers)
// enclosed on at least 3 of 4 cardinal sides by static HUD text/icons/borders.
bool hasLiveAnchorEdge(int2 q, float edge) {
    const float previous = previousLumaAt(q);
    const float current = lumaAt(q);
    if (abs(previous - current) >= edge * 0.25) return false;

    // Held contrast can outlive an edge after the scenery has scrolled away.
    // Both original frames need an edge at this screen position.
    const int2 neighbors[4] = {int2(-1, 0), int2(1, 0), int2(0, -1), int2(0, 1)};
    float previousContrast = 0.0, currentContrast = 0.0;
    [unroll] for (int i = 0; i < 4; ++i) {
        const int2 neighbor = q + neighbors[i];
        previousContrast = max(previousContrast, abs(previousLumaAt(neighbor) - previous));
        currentContrast = max(currentContrast, abs(lumaAt(neighbor) - current));
    }
    return min(previousContrast, currentContrast) >= edge * 0.75;
}

bool hasStaticAnchor(int2 p, int2 dir, int2 perp, int radius, float edge) {
    const int2 limit = int2(width, height);
    [loop] for (int i = int(cellSize / 2) + 1; i <= radius; ++i) {
        const int2 q = p + dir * i;
        if (any(q < 1) || any(q >= limit - 1)) break;
        const float2 s = stateTex[q].xy;
        if (s.x >= kStaticMin && s.y >= edge * 0.75) {
            if ((stateTex[q - perp].x >= kStaticMin || stateTex[q + perp].x >= kStaticMin) &&
                hasLiveAnchorEdge(q, edge))
                return true;
        }
    }
    return false;
}

bool shouldProtectAnchored(int2 p, int radius, float edge) {
    // A static rail/border cell is not a dynamic changing HUD widget.
    if (stateTex[p].x >= kStaticMin) return false;
    const int offsets[3] = {-int(cellSize / 2), 0, int((cellSize - 1) / 2)};
    const int2 maxPt = int2(width - 1, height - 1);
    float maxDiff = 0.0;
    float minC = 1e9, maxC = -1e9, minP = 1e9, maxP = -1e9;
    [unroll] for (int v = 0; v < 3; ++v) {
        [unroll] for (int u = 0; u < 3; ++u) {
            const int2 q = clamp(p + int2(offsets[u], offsets[v]), int2(0, 0), maxPt);
            const float lp = previousLumaAt(q);
            const float lc = lumaAt(q);
            maxDiff = max(maxDiff, abs(lc - lp));
            minC = min(minC, lc); maxC = max(maxC, lc);
            minP = min(minP, lp); maxP = max(maxP, lp);
        }
    }
    if (maxDiff < edge * 1.15 || max(maxC - minC, maxP - minP) < edge * 1.40) return false;

    uint hits = 0u;
    hits += hasStaticAnchor(p, int2(1, 0), int2(0, 1), radius, edge) ? 1u : 0u;
    hits += hasStaticAnchor(p, int2(-1, 0), int2(0, 1), radius, edge) ? 1u : 0u;
    hits += hasStaticAnchor(p, int2(0, 1), int2(1, 0), radius, edge) ? 1u : 0u;
    hits += hasStaticAnchor(p, int2(0, -1), int2(1, 0), radius, edge) ? 1u : 0u;
    return hits >= 3u;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (id.x >= maskWidth || id.y >= maskHeight) return;
    if (reset != 0) {
        maskTex[id.xy] = 0;
        return;
    }
    const int2 center = min(int2(id.xy * cellSize + cellSize / 2), int2(width, height) - 1);
    if (!inDynamicHudPerimeter(uint2(center), width, height)) {
        maskTex[id.xy] = 0;
        return;
    }
    const int radius = int(cellSize) * 6;
    const int probe = max(1, int(cellSize) / 2);
    const float edge = outputMode == 0 ? 0.12 : 0.08;
    // Record the rail orientation so the next pass bridges gaps along it (1.0=H, 0.5=V, 0.75=anchored box).
    maskTex[id.xy] = shouldProtect(center, int2(0, 1), int2(1, 0), radius, probe, edge) ? 1.0 :
                     shouldProtect(center, int2(1, 0), int2(0, 1), radius, probe, edge) ? 0.5 :
                     shouldProtectAnchored(center, radius, edge) ? 0.75 : 0.0;
}
