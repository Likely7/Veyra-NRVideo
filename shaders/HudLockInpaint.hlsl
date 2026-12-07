// SPDX-License-Identifier: GPL-3.0-or-later
// Live HUD Lock, step 3 (pipeline/HudLock.h): pre-FG inpainting of locked HUD pixels
// so optical flow and frame generation interpolate clean moving background underneath.
// Unmasked pixels (>95% of 4K) early-out on line 1 without writing inputTex.
Texture2D<float4> frameTex : register(t0);   // real frame [parity]
Texture2D<float> maskTex : register(t1);     // 2-level lockMask [parity] (1.0 core, 0.5 skirt)
RWTexture2D<float4> outTex : register(u0);   // fgInput [parity] (already copied from real or shared upstream)
cbuffer Constants : register(b0) {
    uint width, height, reach, pad0;
    uint pad1, pad2, pad3, pad4;
};

static const int kMaxReach = 104;

bool inFrame(int2 p) { return p.x >= 0 && p.y >= 0 && p.x < int(width) && p.y < int(height); }

[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (id.x >= width || id.y >= height) return;
    const int2 p = int2(id.xy);
    if (maskTex[p].x <= 0.25) return;

    static const int2 dirs[8] = {
        int2(1, 0), int2(-1, 0), int2(0, 1), int2(0, -1),
        int2(1, 1), int2(1, -1), int2(-1, 1), int2(-1, -1)
    };
    float weight = 0.0;
    float3 sum = float3(0.0, 0.0, 0.0);
    const int farthest = min(int(reach), kMaxReach);
    [loop] for (int n = 0; n < 8; ++n) {
        const float unit = (dirs[n].x != 0 && dirs[n].y != 0) ? 1.41421356 : 1.0;
        [loop] for (int k = 1; k <= farthest; ++k) {
            const int2 q = p + dirs[n] * k;
            if (!inFrame(q)) break;
            if (maskTex[q].x > 0.25) continue;
            const float w = 1.0 / (float(k) * unit);
            sum += frameTex[q].rgb * w;
            weight += w;
            break;
        }
    }
    // Large solid HUD buttons (e.g. 60-80 px R2/L2 at 4K) can exceed primary reach; extend sparsely only for those interiors.
    if (!(weight > 0.0)) {
        const int farLimit = min(kMaxReach, farthest * 3);
        [loop] for (int k = farthest + 2; k <= farLimit && !(weight > 0.0); k += 2) {
            [unroll] for (int n = 0; n < 8; ++n) {
                const int2 q = p + dirs[n] * k;
                if (inFrame(q) && maskTex[q].x <= 0.25) {
                    sum += frameTex[q].rgb;
                    weight += 1.0;
                }
            }
        }
        if (!(weight > 0.0)) return;
    }
    outTex[p] = float4(sum / weight, frameTex[p].a);
}
