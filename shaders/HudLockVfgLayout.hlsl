// SPDX-License-Identifier: GPL-3.0-only
// Recompute from A and B. Each group sees the same camera-motion witnesses but
// searches only its own corner for a closed, screen-aligned instrument panel.
#include "HudLockWeight.hlsli"
#include "HudPanel.hlsli"
Texture2D<float4> currentTex : register(t0);
Texture2D<float4> previousTex : register(t1);
RWTexture2D<uint> corners : register(u0);
cbuffer Constants : register(b0) {
    uint width, height, reset, outputMode;
    uint allowDynamic, columns, rows, header;
};

float level(float3 c) {
    if (outputMode == 1) c = sqrt(max(0.0, c) / 2.5);
    return dot(c, float3(0.2126, 0.7152, 0.0722));
}

// A border has two opposed gradients at the same place, with the same
// polarity in both frames. Single scenery edges cannot vote for a side.
float ridge(Texture2D<float4> tex, int2 p, int2 offset) {
    float c = level(tex[p].rgb);
    float a = c - level(tex[p - offset].rgb);
    float b = c - level(tex[p + offset].rgb);
    return max(min(a, b), 0.0) - max(min(-a, -b), 0.0);
}
float vote(float a, float b) {
    return a * b > 0.0 ? saturate((min(abs(a),abs(b)) - 0.012) * 20.0) : 0.0;
}

groupshared uint moving[4], changed;
groupshared uint peaks[2];
groupshared uint second[2];
groupshared uint sides[4], exposed[4], covered[4];
groupshared uint arrival[2], opposite[2];
groupshared uint3 previous;
static const uint kLanes = 128;
static const uint kSamples = 32;

// A few frames around a change of direction may contain very little camera
// motion even though the map is still rotating. Only revalidate a previously
// proven frame there. Never learn a new box or keep old pixels in a still shot.
void saveLayout(uint corner, uint life, uint2 lo, uint2 hi) {
    corners[uint2(corner,0)] = life;
    corners[uint2(corner,1)] = lo.x | (lo.y << 16);
    corners[uint2(corner,2)] = hi.x | (hi.y << 16);
    corners[uint2(corner,3)] = 0;
    corners[uint2(corner,4)] = 0;
    corners[uint2(corner,5)] = 0;
}

// A compact ink outline can be translated rigidly. Reject clipped, multiple
// or changing silhouettes rather than imposing a single motion on scenery.
groupshared int left[2], top[2], right[2], bottomY[2];
groupshared uint ink[2];

void initInk(uint lane) {
    if (lane < 2u) {
        left[lane] = top[lane] = 65535;
        right[lane] = bottomY[lane] = 0;
        ink[lane] = 0;
    }
}

void collect(uint i, int2 p, float value) {
    if (value >= 0.095) return;
    InterlockedMin(left[i],p.x);
    InterlockedMax(right[i],p.x);
    InterlockedMin(top[i],p.y);
    InterlockedMax(bottomY[i],p.y);
    InterlockedAdd(ink[i],1);
}

int2 inkSize(uint i) { return int2(right[i]-left[i],bottomY[i]-top[i])+1; }
int2 center2(uint i) { return int2(right[i]+left[i],bottomY[i]+top[i]); }
uint packCenter(uint i) { return uint(center2(i).x) | (uint(center2(i).y) << 16); }

bool similar(int span) {
    int2 a = inkSize(0), b = inkSize(1);
    return all(min(a,b) >= span*0.043) && all(abs(a-b) <= max(2,span/80)) &&
           min(ink[0],ink[1]) >= max(4,span/12) && min(ink[0],ink[1])*3 >= max(ink[0],ink[1]);
}

// A crossing symbol belongs to the rim, including the part outside the box.
// Store its extent for both the VFG source-tap guard and final composition.
void trackRim(uint lane, uint c, int2 lo, int2 hi, uint transition) {
    int span = min(hi.x-lo.x,hi.y-lo.y);
    int radius = max(2,int(round(0.052*span)));
    int axis = lane/128;
    int lengthPx = hi[1-axis] - lo[1-axis];
    int border = (lane & 64u) ? hi[axis] : lo[axis];
    initInk(lane);
    GroupMemoryBarrierWithGroupSync();
    [loop] for (int i = int(lane % 64u)-radius; i <= lengthPx+radius; i += 64) {
        [loop] for (int k = -radius; k <= radius; k += max(1,radius/6)) {
            int along = lo[1-axis]+i;
            int2 p = axis ? int2(along,border+k) : int2(border+k,along);
            if (any(p<0) || any(p>=int2(width,height))) continue;
            collect(0,p,level(previousTex[p].rgb));
            collect(1,p,level(currentTex[p].rgb));
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (lane == 0 && (transition || similar(span))) {
        int2 size = transition ? inkSize(transition == kLeave ? 0 : 1) : max(inkSize(0),inkSize(1));
        if (min(size.x,size.y) >= span*0.05 && max(size.x,size.y) <= span*0.115 && abs(size.x-size.y) <= max(2,span/60)) {
            corners[uint2(c,3)] = transition == kEnter ? packCenter(1) : packCenter(0);
            corners[uint2(c,4)] = transition == kLeave ? packCenter(0) : packCenter(1);
            corners[uint2(c,5)] = transition | uint(max(size.x,size.y));
        }
    }
}

// Estimate B<-A motion within the panel, independently of the world's flow.
// One group per control point. Never include the screen-fixed rim or scenery
// outside the rectangle in the search. A weak match gets very little weight.
groupshared uint bestMatch;
groupshared float samples[64];
groupshared uint contrastMin, contrastMax;

float matchError(int2 center, int2 shift, int spacing, int2 lo, int2 hi) {
    float err = 0.0;
    [loop] for (int i = 0; i < 64; ++i) {
        int2 p = center + (int2(i % 8,i / 8) - 4) * spacing + spacing / 2;
        float old = level(previousTex[clamp(p-shift,lo,hi)].rgb);
        err += min(abs(samples[i]-old),0.35);
    }
    // Select zero for uniform regions and prefer nearby solutions for repeats.
    return err / 64.0 + length(float2(shift)) * (0.0001 / spacing);
}

void trackPanel(uint3 group, uint lane) {
    uint c = group.x;
    uint hiBits = corners[uint2(c,2)];
    if (hiBits == 0u || (corners[uint2(c,5)] & kTransitionMask)) return;
    uint loBits = corners[uint2(c,1)];
    int2 lo = int2(loBits & 65535u,loBits >> 16);
    int2 hi = int2(hiBits & 65535u,hiBits >> 16);
    int span = min(hi.x-lo.x,hi.y-lo.y);
    int2 center = int2(round(lo+(hi-lo)*(float2(group.yz)+0.5)/float2(columns,rows)));
    int spacing = max(1,int(round(span/76.0)));
    int step = clamp(int(round(span/84.0)),1,12);
    int inset = min(span/4,max(2,int(round(height/360.0))));
    lo += inset;
    hi -= inset;
    if (lane == 0u) { bestMatch = 0xffffffff; contrastMin = 65535; contrastMax = 0; }
    GroupMemoryBarrierWithGroupSync();
    if (lane < 64) {
        int2 p = center + (int2(lane % 8,lane / 8) - 4) * spacing + spacing/2;
        float value = level(currentTex[clamp(p,lo,hi)].rgb);
        samples[lane] = value;
        uint code = uint(saturate(value)*65535);
        InterlockedMin(contrastMin,code);
        InterlockedMax(contrastMax,code);
    }
    GroupMemoryBarrierWithGroupSync();
    uint2 dest = uint2(c,header+group.y+group.z*columns);
    if (contrastMax - contrastMin < 1100) {
        if (lane == 0u) corners[dest] = 0;
        return;
    }
    if (contrastMin < 8700 && contrastMax > 16000) {
        int r = clamp(int(round(span*0.12)),5,64);
        initInk(lane);
        GroupMemoryBarrierWithGroupSync();
        [loop] for (int y = int(lane/16)-r; y<=r; y+=16) {
            [loop] for (int x = int(lane%16)-r; x<=r; x+=16) {
                int2 p = center + int2(x,y);
                if (any(p < lo) || any(p > hi)) continue;
                collect(0,p,level(previousTex[p].rgb));
                collect(1,p,level(currentTex[p].rgb));
            }
        }
        GroupMemoryBarrierWithGroupSync();
        int2 a = center2(0), b = center2(1);
        int2 size = max(inkSize(0),inkSize(1));
        int2 extent = max(abs(a-2*center),abs(b-2*center)) + size;
        if (similar(span) && all(size <= span*0.15) && all(extent < 2*r-1)) {
            if (lane == 0u) {
                float2 unit = span/168.0;
                uint2 loc = uint2(clamp(round(((a+b)*0.25-center)/unit)+16,0,31));
                uint reach = min(31u,uint(ceil(max(size.x,size.y)*0.5/unit.x)));
                int2 d = b-a;
                corners[dest] = 0x80000000u | (reach<<26) | (loc.y<<21) | (loc.x<<16) |
                                ((uint(d.y+128)&255u)<<8) | (uint(d.x+128)&255u);
            }
            return;
        }
    }
    int2 offset = int2(lane%16,lane/16)-8;
    float err = matchError(center,offset*step,spacing,lo,hi);
    InterlockedMin(bestMatch,(uint(round(err*1000000)) << 8) | lane);
    GroupMemoryBarrierWithGroupSync();
    uint winner = bestMatch & 255u;
    int2 coarse = (int2(winner%16,winner/16)-8)*step;
    GroupMemoryBarrierWithGroupSync();
    if (lane == 0u) bestMatch = 0xffffffff;
    GroupMemoryBarrierWithGroupSync();
    if (all(abs(offset)<=step)) {
        err = matchError(center,coarse+offset,spacing,lo,hi);
        InterlockedMin(bestMatch,(uint(round(err*1000000)) << 8) | lane);
    }
    GroupMemoryBarrierWithGroupSync();
    if (lane == 0u) {
        uint id = bestMatch & 255u;
        int2 d = coarse + int2(id % 16,id / 16) - 8;
        float e = (bestMatch >> 8) * 0.000001;
        float strength = (contrastMax-contrastMin)/65535.0;
        float trust = saturate(strength*2.0) / (1.0+e*60.0);
        corners[dest] = (uint(d.x+128)&255u) | ((uint(d.y+128)&255u)<<8) |
                        (uint(round(32767.0 * trust)) << 16);
    }
}

[numthreads(256,1,1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    if (columns) {
        trackPanel(group,lane);
        return;
    }
    const uint corner = group.x;
    if (reset != 0u) {
        if (lane == 0u) saveLayout(corner,0,0,0);
        return;
    }
    if (lane == 0u) changed = 0;
    if (lane == 0u) previous = uint3(corners[uint2(corner,0)],
                                      corners[uint2(corner,1)],corners[uint2(corner,2)]);
    if (lane < 4u) { moving[lane] = sides[lane] = exposed[lane] = covered[lane] = 0; }
    if (lane < 2u) { peaks[lane] = second[lane] = arrival[lane] = opposite[lane] = 0; }
    GroupMemoryBarrierWithGroupSync();

    // Distributed evidence disarms all regions when the camera stops.
    // Local character animation alone must not activate the shop walls.
    uint2 extent = uint2(width,height);
    uint2 grid = uint2(lane % 16u, lane / 16u);
    uint2 p = ((grid * 2u + 1u) * extent) / 32u;
    // The overlay itself and a character moving in the middle of an idle
    // shot are not evidence of camera motion. Sample the remaining cross.
    bool center = grid.x >= 6u && grid.x < 10u && grid.y >= 5u && grid.y < 11u;
    if (!center && !inHudLockCorner(p,width,height) &&
        abs(level(previousTex[p].rgb) - level(currentTex[p].rgb)) > 0.025)
        InterlockedAdd(moving[grid.x / 8u + 2u * (grid.y / 8u)], 1u);
    const bool bottom = (corner & 2u) != 0;
    const uint2 span = extent * (bottom ? uint2(28,34) : uint2(32,30)) / 100u;
    const uint2 origin = uint2((corner & 1u) ? width - span.x : 0, bottom ? height - span.y : 0);
    uint2 local = origin + ((grid * 2u + 1u) * span) / 32u;
    if (abs(level(previousTex[local].rgb)-level(currentTex[local].rgb)) > 0.06)
        InterlockedAdd(changed,1u);
    GroupMemoryBarrierWithGroupSync();
    uint active = 0, total = 0;
    [unroll] for (uint i = 0; i < 4; ++i) {
        total += moving[i];
        if (moving[i] >= 2u) ++active;
    }
    bool camera = total >= 6u && active >= 3u;
    uint life = camera ? 12u : (max(1u,previous.x) - 1u);
    bool toggleOnly = life == 0u || (!camera && previous.z == 0u);
    if (toggleOnly && (!header || changed < 12u)) {
        if (lane == 0u) saveLayout(corner,life,0,0);
        return;
    }

    const uint axis = lane / kLanes;
    const uint radius = max(1u,(height+215u)/432u);
    const int2 offset = axis == 0u ? int2(radius,0) : int2(0,radius);

    // Each lane owns a narrow strip, so parallel lines on opposite sides
    // cannot suppress one another. Sort by support first, coordinate second.
    const uint start = (lane % kLanes) * span[axis] / kLanes;
    const uint end = (camera || toggleOnly) ? (lane % kLanes + 1u) * span[axis] / kLanes : 0u;
    uint best = 0, singleBest = 0;
    [loop] for (uint k = max(start, radius); k < end && k + radius < span[axis]; ++k) {
        float score = 0, single = 0;
        [loop] for (uint s = 0; s < kSamples; ++s) {
            uint other = ((s * 2 + 1) * span[1-axis]) / (2*kSamples);
            uint2 q = origin + (axis == 0 ? uint2(k,other) : uint2(other,k));
            float a = ridge(previousTex,int2(q),offset);
            float b = ridge(currentTex,int2(q),offset);
            score += vote(a,b);
            single += saturate((max(abs(a),abs(b))-0.012)*20.0);
        }
        singleBest = max(singleBest,(uint(round(single * 256.0)) << 16u) | (origin[axis]+k));
        best = max(best,(uint(round(score * 256.0)) << 16u) | (origin[axis]+k));
    }
    InterlockedMax(peaks[axis],best);
    InterlockedMax(arrival[axis],singleBest);
    GroupMemoryBarrierWithGroupSync();
    if (abs(int(singleBest & 65535u)-int(arrival[axis] & 65535u)) > int(span[axis]/5u))
        InterlockedMax(opposite[axis],singleBest);
    int distancePx = abs(int(best & 65535u) - int(peaks[axis] & 65535u));
    if (distancePx > int(span[axis] / 5u)) InterlockedMax(second[axis],best);
    GroupMemoryBarrierWithGroupSync();
    uint2 first = uint2(peaks[0],peaks[1]) & 65535u;
    uint2 next = uint2(second[0],second[1]) & 65535u;
    uint2 lo = min(first,next), hi = max(first,next);
    bool known = !camera && previous.z != 0u;
    if (known) {
        lo = uint2(previous.y & 65535u, previous.y >> 16);
        hi = uint2(previous.z & 65535u, previous.z >> 16);
    }
    // Confirm joint support on all four sides before using local motion.
    uint side = lane / 64u;
    uint fraction = (2u * (lane % 64u) + 1u);
    uint2 samplePos = lo + ((hi - lo) * fraction) / 128u;
    samplePos[axis] = (side & 1u) ? hi[axis] : lo[axis];
    if (known || (min(second[0],second[1]) >> 16u) >= 4u*256u) {
        float a = ridge(previousTex,int2(samplePos),offset);
        float b = ridge(currentTex,int2(samplePos),offset);
        if (vote(a,b)>0.22) InterlockedAdd(sides[side],1u);
    }
    GroupMemoryBarrierWithGroupSync();
    bool closed = !toggleOnly && min(min(sides[0],sides[1]),min(sides[2],sides[3])) >= 23u;
    uint transition = 0u;
    if (!closed && header) {
        // At a hard toggle, one endpoint alone owns a whole panel. Require a
        // closed rim in that frame AND evidence that all four sides vanished
        // from the other. A missing line or a partial contour is not a toggle.
        bool reuseBounds = previous.z != 0u;
        if (reuseBounds) {
            lo = uint2(previous.y & 65535u, previous.y >> 16);
            hi = uint2(previous.z & 65535u, previous.z >> 16);
        } else {
            first = uint2(arrival[0],arrival[1]) & 65535u;
            next = uint2(opposite[0],opposite[1]) & 65535u;
            lo = min(first,next);
            hi = max(first,next);
        }
        samplePos = lo + ((hi - lo) * fraction) / 128u;
        samplePos[axis] = (side & 1u) ? hi[axis] : lo[axis];
        float a = abs(ridge(previousTex,int2(samplePos),offset));
        float b = abs(ridge(currentTex,int2(samplePos),offset));
        if (a > 0.023) InterlockedAdd(covered[side],1u);
        if (b > 0.023) InterlockedAdd(exposed[side],1u);
        GroupMemoryBarrierWithGroupSync();
        bool entering = (min(opposite[0],opposite[1]) >> 16u) >= 5u*256u;
        bool leaving = reuseBounds || entering;
        [unroll] for (uint i=0; i<4; ++i) {
            leaving = leaving && covered[i]>=30u && exposed[i]<17u;
            entering = entering && exposed[i]>=30u && covered[i]<17u;
        }
        if (leaving || entering) transition = leaving ? kLeave : kEnter;
    }
    bool valid = closed || transition != 0u;
    if (lane == 0u) {
        saveLayout(corner,life,valid ? lo : 0,valid ? hi : 0);
        corners[uint2(corner,5)] = transition;
    }
    if (valid && header) trackRim(lane,corner,lo,hi,transition);
}
