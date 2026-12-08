// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DosukaSOL and the PushFPS contributors. Part of PushFPS, a modified version of Veyra.
// PushFPS Crosshair Hold, the fill (pipeline/PushOverlay.h, fillAt: the same statements). The frame that frame
// generation gets is a copy of the real frame; here its masked pixels are filled in from the nearest pixels
// outside the mask in eight directions, each weighted by one over its distance. A masked pixel with nothing
// unmasked within reach, and every pixel outside the mask, stays the copy.
Texture2D<float4> frameTex : register(t0);   // the real frame
Texture2D<float4> maskTex : register(t1);    // the mask (the zone's size)
RWTexture2D<float4> outTex : register(u0);   // the frame frame generation gets: only masked pixels are written
cbuffer Constants : register(b0) {
    uint zoneX, zoneY, zoneSize, reach;
    uint zoneHeight, restoreUnmasked, pad1, pad2; // PushFPS Subtitle Hold: rectangle zone + prev-pass restore flag
};
static const int kMaxReach = 40;
bool inZone(int2 p) { return p.x >= 0 && p.y >= 0 && p.x < int(zoneSize) && p.y < int(zoneHeight); }

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (id.x >= zoneSize || id.y >= zoneHeight) return;
    const int2 p = int2(id.xy);
    const int2 zone = int2(zoneX, zoneY);
    if (!(maskTex[p].x > 0.25)) {
        if (restoreUnmasked != 0) outTex[p + zone] = frameTex[p + zone];
        return;
    }
    static const int2 dirs[8] = {int2(1, 0), int2(-1, 0), int2(0, 1), int2(0, -1), int2(1, 1), int2(1, -1), int2(-1, 1), int2(-1, -1)};
    float3 cols[8];
    float lumas[8];
    float weights[8];
    int count = 0;
    const int farthest = min(int(reach), kMaxReach);
    [loop] for (int n = 0; n < 8; ++n) {
        const float unit = (dirs[n].x != 0 && dirs[n].y != 0) ? 1.41421356 : 1.0;
        [loop] for (int k = 1; k <= farthest; ++k) {
            const int2 q = p + dirs[n] * k;
            if (!inZone(q)) break;
            if (maskTex[q].x > 0.25) continue;
            // Step 1 px past the mask rim when unmasked to avoid dark outline anti-alias fringes.
            int2 pick = q;
            const int2 q2 = q + dirs[n];
            if (k < farthest && inZone(q2) && maskTex[q2].x <= 0.25) pick = q2;
            const float3 c = frameTex[pick + zone].rgb;
            cols[count] = c;
            lumas[count] = dot(c, float3(0.2126, 0.7152, 0.0722));
            weights[count] = 1.0 / (float(k) * unit);
            ++count;
            break;
        }
    }
    float weight = 0;
    float3 sum = float3(0, 0, 0);
    if (count > 0) {
        // Compute median sample luminance and drop isolated pitch-black outline outlier rays
        // (luma < 0.15) ONLY when a bright background majority (medLuma >= 0.45, >= 5 inliers)
        // surrounds the glyph — eliminates black spider-leg streaks on white struts/shirts without
        // ever discarding nearby dark shadow samples over midtone tarmac/roadway.
        float medLuma = lumas[0];
        bool useBlackOutlineFilter = false;
        if (count >= 6) {
            float sorted[8];
            [loop] for (int i = 0; i < count; ++i) sorted[i] = lumas[i];
            [loop] for (int i = 1; i < count; ++i) {
                const float v = sorted[i];
                int j = i - 1;
                [loop] while (j >= 0 && sorted[j] > v) { sorted[j + 1] = sorted[j]; --j; }
                sorted[j + 1] = v;
            }
            medLuma = 0.5 * (sorted[(count - 1) / 2] + sorted[count / 2]);
            if (medLuma >= 0.45) {
                int inliers = 0;
                [loop] for (int i = 0; i < count; ++i) {
                    if (abs(lumas[i] - medLuma) <= 0.18) ++inliers;
                }
                useBlackOutlineFilter = (inliers >= 5);
            }
        }
        [loop] for (int i = 0; i < count; ++i) {
            if (useBlackOutlineFilter && lumas[i] < 0.15) continue;
            sum += cols[i] * weights[i];
            weight += weights[i];
        }
        if (!(weight > 0)) {
            [loop] for (int i = 0; i < count; ++i) {
                sum += cols[i] * weights[i];
                weight += weights[i];
            }
        }
    }
    // Dense, outlined glyphs can cover every near sample. Search farther only for these interiors.
    if (!(weight > 0)) {
        [loop] for (int k=farthest+1;k<=min(kMaxReach,3*farthest) && !(weight>0);++k) {
            [unroll] for(int n=0;n<8;++n) {
                int2 q=p+dirs[n]*k;
                if(inZone(q)&&maskTex[q].x<=0.25){sum+=frameTex[q+zone].rgb;weight+=1;}
            }
        }
        if (!(weight>0)) return;
    }
    outTex[p + zone] = float4(sum / weight, frameTex[p + zone].a);
}
