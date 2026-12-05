// Frame-generation motion refinement (XeSS, motion source "optical flow").
// Optical flow returns one current->previous vector per grid cell, so a cell that straddles
// a moving character and the background moves both with one vector. Per flow pixel, pick
// the vector of the 3x3 neighbouring cells whose 3x3 luma patch matches the previous
// frame best: motion boundaries follow the picture instead of the grid. Unlike
// NvofDensify nothing is zeroed; the best cost is kept for FlowFill to find pixels that
// have no correspondence at all (background uncovered by a moving object).
// With NVOF's backward output (previous->current) the chosen vector is also checked for
// forward-backward agreement: the previous-frame point it lands on must flow back to this
// pixel. Uncovered background has no vector that does - its true vector lands on the object
// that covered it, the object's vector on background that moved on - even where a wrong
// vector matches the smooth background beside it photometrically. The choice itself stays
// photometric: on rotating limbs and repetitive texture the check is too noisy to rank by.
// FidelityFX optical flow has no backward output; FlowClaim makes the same check for it.
Texture2D<int2> rawFlow : register(t0);          // grid extent: NVOF S10.5 or FidelityFX integer pixels
Texture2D<float4> previousColor : register(t1);  // flow extent
Texture2D<float4> currentColor : register(t2);   // flow extent
Texture2D<int2> reverseFlow : register(t3);      // grid extent, S10.5, previous->current (NVOF)
Texture2D<uint> sceneChanges : register(t4);     // FidelityFX scene-change history at (1,0)
RWTexture2D<float4> refined : register(u0);      // xy vector, z best cost, w forward-backward disagreement

cbuffer FlowRefineConstants : register(b0)
{
    uint gridW;
    uint gridH;
    uint flowW;
    uint flowH;
    uint gridSize;
    float tieBias;   // added to every neighbour cell's cost: the own cell wins ties
    uint flags;      // 1 reverseFlow holds NVOF's backward output (else w = 0); 2 FidelityFX
                     // vectors; 4 FidelityFX still warming up; 8 no zero/median candidates (H1 A/B)
    uint unused0;
};

float luma(float3 c) { return dot(c, float3(.2126, .7152, .0722)); }

void sort2(inout float a, inout float b) { const float lo = min(a, b); b = max(a, b); a = lo; }
// Median of nine values (Paeth's 19-exchange network).
float median9(float v[9])
{
    sort2(v[1], v[2]); sort2(v[4], v[5]); sort2(v[7], v[8]);
    sort2(v[0], v[1]); sort2(v[3], v[4]); sort2(v[6], v[7]);
    sort2(v[1], v[2]); sort2(v[4], v[5]); sort2(v[7], v[8]);
    sort2(v[0], v[3]); sort2(v[5], v[8]); sort2(v[4], v[7]);
    sort2(v[3], v[6]); sort2(v[1], v[4]); sort2(v[2], v[5]);
    sort2(v[4], v[7]); sort2(v[4], v[2]); sort2(v[6], v[4]);
    sort2(v[4], v[2]);
    return v[4];
}

groupshared float sCurLuma[18][18];
groupshared int2 sRaw[6][6];

[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID, uint3 gtid : SV_GroupThreadID, uint3 gid : SV_GroupID, uint lane : SV_GroupIndex)
{
    const bool fidelity = (flags & 2u) != 0;
    // The frames NvofDensify zeroes for FidelityFX (warm-up and its four-frame cut history)
    // carry no motion here either. Uniform across the entire dispatch.
    if ((flags & 4u) != 0 || (fidelity && (sceneChanges[uint2(1, 0)] & 15u) != 0)) {
        if (id.x < flowW && id.y < flowH) refined[int2(id.xy)] = 0;
        return;
    }

    const int2 limit = int2(flowW - 1, flowH - 1);
    const int2 cellLimit = int2(gridW - 1, gridH - 1);
    const int2 groupOrigin = int2(gid.xy) * 16 - 1;
    // Cooperatively load the 18x18 currentColor luma tile into LDS (9 -> 1.27 loads/px).
    for (uint i = lane; i < 324u; i += 256u) {
        const uint ly = i / 18u;
        const uint lx = i - ly * 18u;
        const int2 sp = clamp(groupOrigin + int2(int(lx), int(ly)), int2(0, 0), limit);
        sCurLuma[ly][lx] = luma(currentColor[sp].rgb);
    }
    const bool cacheRaw = gridSize >= 4u;
    const int2 groupBaseCell = (int2(gid.xy) * 16) / int(gridSize) - 1;
    if (cacheRaw && lane < 36u) {
        const uint cy = lane / 6u;
        const uint cx = lane - cy * 6u;
        sRaw[cy][cx] = rawFlow[clamp(groupBaseCell + int2(int(cx), int(cy)), int2(0, 0), cellLimit)];
    }
    GroupMemoryBarrierWithGroupSync();

    if (id.x >= flowW || id.y >= flowH) return;
    const int2 p = int2(id.xy);
    const float scale = fidelity ? 1.0 : 1.0 / 32.0;

    float current[9];
    const uint lx0 = gtid.x;
    const uint ly0 = gtid.y;
    [unroll] for (uint dy = 0; dy < 3; ++dy)
        [unroll] for (uint dx = 0; dx < 3; ++dx)
            current[dy * 3 + dx] = sCurLuma[ly0 + dy][lx0 + dx];

    const int2 cell = p / int(gridSize);
    int2 rawCand[9];
    if (cacheRaw) {
        const int2 lc = cell - groupBaseCell;
        [unroll] for (int k = 0; k < 9; ++k) {
            const int2 off = int2(k % 3 - 1, k / 3 - 1);
            rawCand[k] = sRaw[lc.y + off.y][lc.x + off.x];
        }
    } else {
        [unroll] for (int k = 0; k < 9; ++k) {
            const int2 off = int2(k % 3 - 1, k / 3 - 1);
            rawCand[k] = rawFlow[clamp(cell + off, int2(0, 0), cellLimit)];
        }
    }

    // Evaluate own cell (k=4, no tieBias) first, then deduplicate neighbor candidates
    // using purely static constant indices (zero dynamic-indexed array / zero lmem spill;
    // bit-exact: duplicate vectors cannot strictly beat an earlier identical candidate,
    // and uniform 3x3 cells skip all 8 neighbor evaluations -> 90 -> ~11 loads/px).
    float2 best = float2(rawCand[4]) * scale;
    float bestCost = 0;
    {
        const int2 q = p + int2(round(best));
        [unroll] for (int j = 0; j < 9; ++j)
            bestCost += abs(current[j] - luma(previousColor[clamp(q + int2(j % 3 - 1, j / 3 - 1), int2(0, 0), limit)].rgb));
        bestCost /= 9.0;
    }

    [unroll] for (int k = 0; k < 9; ++k) {
        if (k == 4) continue;
        const int2 rv = rawCand[k];
        bool dup = all(rv == rawCand[4]);
        [unroll] for (int s = 0; s < k; ++s) {
            if (s != 4) dup = dup || all(rv == rawCand[s]);
        }
        if (dup) continue;
        const float2 v = float2(rv) * scale;
        const int2 q = p + int2(round(v));
        float cost = 0;
        [unroll] for (int j = 0; j < 9; ++j)
            cost += abs(current[j] - luma(previousColor[clamp(q + int2(j % 3 - 1, j / 3 - 1), int2(0, 0), limit)].rgb));
        cost = cost / 9.0 + tieBias;
        if (cost < bestCost) { bestCost = cost; best = v; }
    }
    // H1 (2.2.3 plan): the cells' vector median as one more candidate - the local
    // consensus, which a lone outlier cell (dark night scenes, repetitive texture) cannot
    // beat when the patch match is ambiguous. It pays the neighbour tie bias, so the own
    // cell still wins a tie. A zero-motion candidate was tried and dropped: inside a flat
    // moving object it matched as well as the true vector and shifted FSR's generated
    // object by ~5 px (RepairFgTests nr-hud, contentValid 11 -> 3). flags & 8 disables it.
    if ((flags & 8u) == 0) {
        float vx[9], vy[9];
        [unroll] for (int m = 0; m < 9; ++m) { vx[m] = float(rawCand[m].x); vy[m] = float(rawCand[m].y); }
        const float2 median = float2(median9(vx), median9(vy));
        const float2 v = median * scale;
        if (any(abs(v - best) >= 0.5)) {
            const int2 q = p + int2(round(v));
            float cost = 0;
            [unroll] for (int j = 0; j < 9; ++j)
                cost += abs(current[j] - luma(previousColor[clamp(q + int2(j % 3 - 1, j / 3 - 1), int2(0, 0), limit)].rgb));
            cost = cost / 9.0 + tieBias;
            if (cost < bestCost) { bestCost = cost; best = v; }
        }
    }
    float disagreement = 0;
    if ((flags & 1u) != 0) {
        const int2 back = clamp(int2(floor((float2(p) + .5 + best) / float(gridSize))), int2(0, 0), cellLimit);
        disagreement = length(best + float2(reverseFlow[back]) / 32.0);
    }
    refined[p] = float4(best, bestCost, disagreement);
}
