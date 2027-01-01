// Motion-following deinterlacing on top of BWDIF, one field per run.
//
// Broadcasts mix two kinds of motion: programmes filmed at 25/30 pictures per
// second, each cut into two fields, and captions or sport that move with every
// field. For each small area this looks for the moment the neighbouring fields
// belong to: the same picture (its lines are put back unchanged) or another one
// (its lines are fetched along the motion). Where neither fits, BWDIF stays.
//
// One source, one variant per pass (MOTION_PASS). "Field" coordinates count the
// lines of one field, so a picture of 1080 lines has 540. Sample values are 0..255.
//
//   P A C B N   the fields two before, one before, this one, one after, two after.
//               A and B hold the lines that C is missing.

#define PASS_SPLIT 0
#define PASS_CHANGE 1
#define PASS_SCENE 2
#define PASS_SEARCH 3
#define PASS_REFINE 4
#define PASS_SPREAD 5
#define PASS_MOMENTS 6
#define PASS_DECIDE 7
#define PASS_AGREE 8
#define PASS_CHROMA_CHECK 9
#define PASS_BLEND_LUMA 10
#define PASS_BLEND_CHROMA 11

cbuffer Constants : register(b0) {
    uint width;        // of the luma picture
    uint height;
    uint keptLines;    // 0: the even lines are this field, 1: the odd ones
    uint secondField;  // the field shown second
    uint sampleShift;  // P010 keeps its 10 bits at the top of 16
    uint sampleMax;
    uint hasPast;      // the previous field left its evidence behind
    uint reserved;
};
SamplerState pointClamp : register(s0);

static const uint2 kFieldSize = uint2(width, height / 2);
static const uint2 kTile = uint2(8, 4);        // field pixels per decision
static const uint2 kChangeCell = uint2(32, 8); // field pixels per scene change cell
static const uint kNoBefore = 1, kNoAfter = 2, kCutBefore = 4, kCutAfter = 8;
// The moments a field may belong to: halfway between A and B, that of A, that of B.
static const uint kHalfway = 0, kLikeA = 1, kLikeB = 2, kMoments = 3;
static const uint kLean = 3; // slice of the measures: how A and B lean (see leaning)
static const uint kSeen = 3; // slice of the evidence: whether there is any

int2 clampField(int2 p) { return clamp(p, int2(0, 0), int2(kFieldSize) - 1); }

#if MOTION_PASS == PASS_SPLIT
// Takes one field out of a picture: every sample with the one halfway to its right
// neighbour, and a copy at half width for the search.
Texture2DArray<uint2> picture : register(t0);
RWTexture2D<float2> fieldOut : register(u0);
RWTexture2D<float> halfOut : register(u1);

float sampleAt(int x, int row)
{
    return float(picture.Load(int4(clamp(x, 0, int(width) - 1), row, 0, 0)).x >> sampleShift) / float(sampleMax);
}
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x * 2 >= width || id.y * 2 >= height) return;
    const int x = int(id.x) * 2, row = int(id.y * 2 + keptLines);
    float s[7];
    [unroll] for (int i = 0; i < 7; ++i) s[i] = sampleAt(x - 2 + i, row);
    [unroll] for (int n = 0; n < 2; ++n) {
        const float between = (20 * (s[n + 2] + s[n + 3]) - 5 * (s[n + 1] + s[n + 4]) + s[n] + s[n + 5]) / 32;
        fieldOut[uint2(x + n, id.y)] = float2(s[n + 2], saturate(between));
    }
    halfOut[id.xy] = (s[2] + s[3]) * 0.5;
}

#elif MOTION_PASS == PASS_CHANGE
// How much each area changes from one field to the next one of the same lines: sample
// by sample, and in its average, which a pan over fine detail leaves nearly alone.
Texture2D<float> earlier : register(t0);
Texture2D<float> later : register(t1);
RWTexture2D<float2> changeOut : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    const uint2 size = kFieldSize / uint2(2, 1);
    if (any(id.xy * uint2(16, 8) >= size)) return;
    float2 sum = 0;
    [loop] for (uint y = 0; y < 4; ++y) [loop] for (uint x = 0; x < 8; ++x) {
        const float2 uv = (float2(id.xy * uint2(16, 8) + uint2(x, y) * 2) + 1) / float2(size);
        const float4 d = earlier.GatherRed(pointClamp, uv) - later.GatherRed(pointClamp, uv);
        sum += float2(dot(abs(d), 1), dot(d, 1));
    }
    changeOut[id.xy] = abs(sum) * (255.0 / 128.0);
}

#elif MOTION_PASS == PASS_SCENE
// Another picture from one field to the next, area by area: both changes that span the
// cut are large, the ones before and after it are not. It may be a new scene, or the
// next drawing of an animation that shows each one for several fields.
Texture2D<float2> change[4] : register(t0); // around the fields m-2, m-1, m and m+1
RWTexture2D<uint> flagsOut : register(u0);

float2 wide(uint index, int2 cell, int2 cells)
{
    static const float weight[5] = {0.5, 1, 1, 1, 0.5};
    float2 sum = 0;
    [loop] for (int y = -2; y <= 2; ++y) [loop] for (int x = -2; x <= 2; ++x)
        sum += weight[y + 2] * weight[x + 2] * change[NonUniformResourceIndex(index)].Load(int3(clamp(cell + int2(x, y), 0, cells - 1), 0));
    return sum / 16;
}
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    const int2 cells = int2((kFieldSize + kChangeCell - 1) / kChangeCell);
    if (any(int2(id.xy) >= cells)) return;
    const int2 cell = int2(id.xy);
    const float2 d2 = wide(0, cell, cells), d1 = wide(1, cell, cells), d0 = wide(2, cell, cells), e1 = wide(3, cell, cells);
    const float2 least = float2(10, 6);
    uint flags = 0;
    if (any(and(d1 > least, d1 > 2.5 * d0))) flags |= kNoBefore;
    if (any(and(e1 > least, e1 > 2.5 * d0))) flags |= kNoAfter;
    if (any(and(min(d1, d0) > least, min(d1, d0) > 2.5 * max(d2, e1)))) flags |= kCutBefore;
    if (any(and(min(d0, e1) > least, min(d0, e1) > 2.5 * d1))) flags |= kCutAfter;
    flagsOut[id.xy] = flags;
}

#elif MOTION_PASS == PASS_SEARCH
// Whole search at half width, one motion per 8x2 field pixels. The motion has to
// carry A through C to B, and also P and N onto C.
Texture2D<float> P : register(t0);
Texture2D<float> A : register(t1);
Texture2D<float> C : register(t2);
Texture2D<float> B : register(t3);
Texture2D<float> N : register(t4);
Texture2D<uint> flags : register(t5);
RWTexture2D<int2> vectorOut : register(u0);

static const int kTilesX = 16, kTilesY = 8, kThreadsX = kTilesX + 2, kThreadsY = kTilesY + 2;
static const int kRangeX = 16, kRangeY = 3;
groupshared float4 cellCost[kThreadsY * kThreadsX];

struct Cell { float4 left, right; };
Cell fetch(Texture2D<float> field, float2 corner, float2 texel)
{
    Cell cell;
    cell.left = field.GatherRed(pointClamp, (corner + float2(1, 1)) * texel);
    cell.right = field.GatherRed(pointClamp, (corner + float2(3, 1)) * texel);
    return cell;
}
float distance8(Cell a, Cell b) { return dot(abs(a.left - b.left) + abs(a.right - b.right), 1); }

[numthreads(kThreadsX, kThreadsY, 1)]
void main(uint3 group : SV_GroupID, uint3 local : SV_GroupThreadID, uint index : SV_GroupIndex)
{
    const uint2 size = kFieldSize / uint2(2, 1);
    const float2 texel = 1.0 / float2(size);
    const int2 cells = int2((size + uint2(3, 1)) / uint2(4, 2));
    const int2 cell = int2(group.xy) * int2(kTilesX, kTilesY) + int2(local.xy) - 1;
    const float2 corner = float2(cell * int2(4, 2));
    const Cell own = fetch(C, corner, texel);
    const uint flag = flags.Load(int3(clamp(cell / 4, 0, int2((kFieldSize + kChangeCell - 1) / kChangeCell) - 1), 0));
    const bool useP = !(flag & kNoBefore) || (flag & kNoAfter), useN = !(flag & kNoAfter) || (flag & kNoBefore);
    const float shareP = useP ? (useN ? 0.5 : 1) : 0, shareN = 1 - shareP;
    const bool inside = all(local.xy >= 1) && local.x <= uint(kTilesX) && local.y <= uint(kTilesY);

    float best = 1e9;
    int2 vec = 0;
    [loop] for (int dy = -kRangeY; dy <= kRangeY; ++dy) {
        [loop] for (int first = -kRangeX; first <= kRangeX; first += 4) {
            float4 cost;
            [unroll] for (int i = 0; i < 4; ++i) {
                const float2 shift = float2(first + i, dy);
                const Cell a = fetch(A, corner - shift, texel), b = fetch(B, corner + shift, texel);
                cost[i] = distance8(a, b) + shareP * distance8(fetch(P, corner - 2 * shift, texel), own)
                    + shareN * distance8(fetch(N, corner + 2 * shift, texel), own);
            }
            GroupMemoryBarrierWithGroupSync();
            cellCost[index] = cost;
            GroupMemoryBarrierWithGroupSync();
            if (inside) {
                float4 sum = 0;
                [unroll] for (int y = -1; y <= 1; ++y) [unroll] for (int x = -1; x <= 1; ++x)
                    sum += cellCost[int(index) + y * kThreadsX + x];
                sum *= 255.0 / 72.0;
                [unroll] for (int i = 0; i < 4; ++i) {
                    const int dx = first + i;
                    const float total = sum[i] + 0.03 * (2 * abs(dx) + abs(dy));
                    if (dx <= kRangeX && total < best) { best = total; vec = int2(dx, dy); }
                }
            }
        }
    }
    if (inside && all(cell < cells)) vectorOut[cell] = vec;
}

#elif MOTION_PASS == PASS_REFINE || MOTION_PASS == PASS_SPREAD
// The motion of every pixel, sideways in half pixels. First around the result of
// the search, then once more with what the surroundings found and with no motion.
Texture2D<float2> P : register(t0);
Texture2D<float2> A : register(t1);
Texture2D<float2> C : register(t2);
Texture2D<float2> B : register(t3);
Texture2D<float2> N : register(t4);
Texture2D<uint> flags : register(t5);
Texture2D<int2> vectorIn : register(t6);
RWTexture2D<int2> vectorOut : register(u0);
#if MOTION_PASS == PASS_REFINE
RWTexture2D<float> costOut : register(u1);
static const int kTries = 7;
#else
Texture2D<float> costIn : register(t7);
RWTexture2D<float2> knownOut : register(u1); // how sure the motion is, and whether nothing moves
static const int kTries = 5;
#endif

static const int kInsideX = 32, kInsideY = 16, kThreadsX = kInsideX + 8, kThreadsY = kInsideY + 4;
groupshared float4 costs[kThreadsX * kThreadsY];
groupshared float4 rows[kThreadsX * kThreadsY];

float at(Texture2D<float2> field, int2 pixel, int2 shift) // shift: half pixels sideways, whole lines
{
    const int x = clamp(2 * pixel.x - shift.x, 0, 2 * int(width) - 1);
    const float2 s = field.Load(int3(x >> 1, clamp(pixel.y - shift.y, 0, int(kFieldSize.y) - 1), 0));
    return (x & 1) ? s.y : s.x;
}
int2 candidate(int2 pixel, int number)
{
#if MOTION_PASS == PASS_REFINE
    static const int step[7] = {0, -1, 1, -2, 2, -3, 3};
    return vectorIn.Load(int3(pixel / int2(8, 2), 0)) * int2(4, 1) + int2(step[number], 0);
#else
    static const int2 from[4] = {int2(-12, 0), int2(12, 0), int2(0, -4), int2(0, 4)};
    return number == 4 ? int2(0, 0) : vectorIn.Load(int3(clampField(pixel + from[number]), 0));
#endif
}
[numthreads(kThreadsX, kThreadsY, 1)]
void main(uint3 group : SV_GroupID, uint3 local : SV_GroupThreadID, uint index : SV_GroupIndex)
{
    const int2 place = int2(group.xy) * int2(kInsideX, kInsideY) + int2(local.xy) - int2(4, 2);
    const int2 pixel = clampField(place);
    const uint flag = flags.Load(int3(pixel / int2(kChangeCell), 0));
    const bool useP = !(flag & kNoBefore) || (flag & kNoAfter), useN = !(flag & kNoAfter) || (flag & kNoBefore);
    const float shareP = 0.4 * (useP ? (useN ? 0.5 : 1) : 0), shareN = 0.4 - shareP;
    const float own = C.Load(int3(pixel, 0)).x;
    const bool insideX = local.x >= 4 && local.x < uint(4 + kInsideX), inside = insideX && local.y >= 2 && local.y < uint(2 + kInsideY);

#if MOTION_PASS == PASS_REFINE
    float best = 1e9;
    int2 vec = 0;
#else
    float best = costIn.Load(int3(pixel, 0));
    int2 vec = vectorIn.Load(int3(pixel, 0));
#endif
    [loop] for (int first = 0; first < kTries; first += 4) {
        float4 cost = 0;
        int2 tries[4];
        [unroll] for (int i = 0; i < 4; ++i) {
            const int2 v = candidate(pixel, min(first + i, kTries - 1));
            tries[i] = v;
            cost[i] = 255 * (abs(at(A, pixel, v) - at(B, pixel, -v)) + shareP * abs(at(P, pixel, 2 * v) - own) + shareN * abs(at(N, pixel, -2 * v) - own));
        }
        costs[index] = cost;
        GroupMemoryBarrierWithGroupSync();
        if (insideX) {
            float4 sum = 0;
            [unroll] for (int x = -4; x <= 4; ++x) sum += costs[int(index) + x];
            rows[index] = sum;
        }
        GroupMemoryBarrierWithGroupSync();
        if (inside) {
            float4 sum = 0;
            [unroll] for (int y = -2; y <= 2; ++y) sum += rows[int(index) + y * kThreadsX];
            sum /= 45;
            [unroll] for (int i = 0; i < 4; ++i) {
                const float total = sum[i] + 0.015 * (abs(tries[i].x) * 0.5 + abs(tries[i].y));
                if (first + i < kTries && total < best) { best = total; vec = tries[i]; }
            }
        }
        GroupMemoryBarrierWithGroupSync();
    }
#if MOTION_PASS == PASS_REFINE
    if (inside && all(place < int2(kFieldSize))) { vectorOut[place] = vec; costOut[place] = best; }
#else
    const float a = A.Load(int3(pixel, 0)).x, b = B.Load(int3(pixel, 0)).x;
    costs[index].x = max(abs(a - b), max(abs(P.Load(int3(pixel, 0)).x - own), abs(N.Load(int3(pixel, 0)).x - own)));
    GroupMemoryBarrierWithGroupSync();
    if (inside && all(place < int2(kFieldSize))) {
        float moved = 0;
        [unroll] for (int y = -1; y <= 1; ++y) [unroll] for (int x = -1; x <= 1; ++x) moved = max(moved, costs[int(index) + y * kThreadsX + x].x);
        vectorOut[place] = vec;
        knownOut[place] = float2(saturate((10 - best) / 7), moved * 255 <= 2.01 ? 1 : 0);
    }
#endif
}

#elif MOTION_PASS == PASS_MOMENTS || MOTION_PASS == PASS_BLEND_LUMA
Texture2D<float2> A : register(t0);
Texture2D<float2> C : register(t1);
Texture2D<float2> B : register(t2);
Texture2D<int2> vectors : register(t3);
Texture2D<float2> known : register(t4);

float at(Texture2D<float2> field, int2 pixel, int2 shift)
{
    const int x = clamp(2 * pixel.x - shift.x, 0, 2 * int(width) - 1);
    const float2 s = field.Load(int3(x >> 1, clamp(pixel.y - shift.y, 0, int(kFieldSize.y) - 1), 0));
    return 255 * ((x & 1) ? s.y : s.x);
}
// The missing line at this pixel, if this field was taken at the given moment. Second value: trust.
float2 lineAt(int2 pixel, uint moment)
{
    if (moment == kLikeA) return float2(at(A, pixel, 0), 1);
    if (moment == kLikeB) return float2(at(B, pixel, 0), 1);
    const int2 v = vectors.Load(int3(pixel, 0));
    const float a = at(A, pixel, v), b = at(B, pixel, -v);
    return float2((a + b) * 0.5, known.Load(int3(pixel, 0)).x * saturate((24 - abs(a - b)) / 12));
}

#if MOTION_PASS == PASS_MOMENTS
// Lines laid into the wrong picture stick out like the teeth of a comb. Measures that
// for every moment, per tile: teeth, roughness and comb lines. The last slice tells whether
// A and B lean towards our line above or the one below (see leaning), and how far they differ.
// The first slice also has the trust in the motion, the second one whether another motion
// explains a pattern as well (see betterElsewhere and betterBeside).
RWTexture2DArray<float4> statsOut : register(u0);
static const int kInsideX = 32, kInsideY = 16, kThreadsY = kInsideY + 4;
groupshared float3 laid[kInsideX * kThreadsY]; // the missing line for each moment
groupshared float4 measures[kInsideX * kThreadsY];
groupshared float inDoubt[16]; // roughness of the tiles whose lines stand out and are proven by the motion alone, else 0

float ownAt(int2 pixel) { return 255 * C.Load(int3(clampField(pixel), 0)).x; }
// Whether a motion that differs from the one found by this much (half pixels, lines) explains a tile as well:
// A and B agree along it as far as both are in the picture, and where it lays smoother lines, much of the roughness is gone. That happens by chance,
// too, so our own lines around the tile must be the same again twice as far away, but not at the distance itself.
bool betterElsewhere(int2 corner, int2 further, float roughness)
{
    const int above = keptLines ? -1 : 0;
    float apart = 0, rough = 0;
    [loop] for (int y = 0; y < 4; ++y) {
        [loop] for (int x = 0; x < 8; ++x) {
            const int2 p = clampField(corner + int2(x, y)), v = vectors.Load(int3(p, 0));
            float a = at(A, p, v + further), b = at(B, p, -v - further);
            const int before = 2 * p.x - v.x - further.x, after = 2 * p.x + v.x + further.x;
            if (before < 0 || before >= 2 * int(width)) a = b; // what enters or leaves at the rim is in one of them only
            else if (after < 0 || after >= 2 * int(width)) b = a;
            const float beside = ownAt(p + int2(0, above)) + ownAt(p + int2(0, above + 1));
            apart += abs(a - b);
            rough += min(abs(a + b - beside), abs(at(A, p, v) + at(B, p, -v) - beside));
        }
        if (apart > 32 * 8 || rough > 0.5 * roughness) return false; // mostly after the first line
    }
    float whole = 0, halfOfIt = 0;
    [loop] for (int j = -1; j < 5; ++j) [loop] for (int i = -4; i < 12; i += 2) { // 48 samples
        const int2 p = clampField(corner + int2(i, j));
        const float own = ownAt(p);
        whole += abs(own - ownAt(p + int2(further.x, 2 * further.y)));
        halfOfIt += abs(own - ownAt(p + int2(further.x / 2, further.y)));
    }
    return whole < 0.35 * halfOfIt && halfOfIt > 48 * 4;
}
// Whether the motion found beside the tile lays much smoother lines in it than its own. At the border of a pattern too
// little of it is seen to repeat, and what comes out from behind something there is in A or in B only. A flat ground
// beside it says nothing: at the end of a word it would fit as well.
bool betterBeside(int2 corner, int away, float roughness)
{
    const int2 middle = clampField(corner + int2(4, 2)), v = vectors.Load(int3(clampField(middle + int2(away, 0)), 0));
    if (all(abs(v - vectors.Load(int3(middle, 0))) <= int2(2, 0))) return false;
    const int above = keptLines ? -1 : 0;
    float3 rough = 0; // of the lines from A, from B and from both
    float here = 0, there = 0;
    [loop] for (int y = 0; y < 4; ++y) {
        [loop] for (int x = 0; x < 8; ++x) {
            const int2 p = clampField(corner + int2(x, y));
            const float a = at(A, p, v), b = at(B, p, -v), beside = ownAt(p + int2(0, above)) + ownAt(p + int2(0, above + 1));
            rough += abs(float3(2 * a, 2 * b, a + b) - beside);
            here += abs(ownAt(p + int2(0, above)) - ownAt(p + int2(0, above + 1)));
            there += abs(ownAt(p + int2(away, above)) - ownAt(p + int2(away, above + 1)));
        }
        if (min(rough.x, min(rough.y, rough.z)) > 0.5 * roughness) return false;
    }
    return there > max(0.5 * here, 32 * 4);
}

[numthreads(kInsideX, kThreadsY, 1)]
void main(uint3 group : SV_GroupID, uint3 local : SV_GroupThreadID, uint index : SV_GroupIndex)
{
    const int2 place = int2(group.xy) * int2(kInsideX, kInsideY) + int2(local.xy) - int2(0, 2);
    const int2 pixel = clampField(place);
    const float2 halfway = lineAt(pixel, kHalfway);
    laid[index] = float3(halfway.x, lineAt(pixel, kLikeA).x, lineAt(pixel, kLikeB).x);

    // Our own lines around the missing ones: own[i] lies above missing line i-2, own[i+1] below it.
    float own[6];
    const int above = keptLines ? -1 : 0;
    [unroll] for (int i = 0; i < 6; ++i) own[i] = 255 * C.Load(int3(clampField(place + int2(0, i - 2 + above)), 0)).x;
    GroupMemoryBarrierWithGroupSync();

    const bool inside = local.y >= 2 && local.y < uint(2 + kInsideY);
    const uint2 inTile = uint2(local.x & 7, (local.y - 2) & 3);
    const uint slot = local.x / 8 + (local.y - 2) / 4 * 4;
    [loop] for (uint moment = 0; moment <= kLean; ++moment) {
        if (inside && moment == kLean) {
            const float a = laid[index][kLikeA], b = laid[index][kLikeB], up = own[2], down = own[3];
            measures[index] = float4(abs(a - up) - abs(a - down), abs(b - down) - abs(b - up), abs(up - down), abs(a - b));
        } else if (inside) {
            float laidLine[5], out_[5], kept[4];
            [unroll] for (int i = 0; i < 5; ++i) {
                laidLine[i] = laid[int(index) + (i - 2) * kInsideX][moment];
                out_[i] = 2 * laidLine[i] - own[i] - own[i + 1];
            }
            [unroll] for (int k = 0; k < 4; ++k) kept[k] = laidLine[k] + laidLine[k + 1] - 2 * own[k + 1];
            float teeth = 0;
            [unroll] for (int c = 1; c < 4; ++c) {
                const float low = min(out_[c - 1], min(out_[c], out_[c + 1])), high = max(out_[c - 1], max(out_[c], out_[c + 1]));
                teeth = max(teeth, max(low, 0) + max(-high, 0));
            }
            // Five picture lines in turn above and below their neighbours, centred on this
            // missing line and on our own line below it.
            const float up1 = min(min(out_[1], out_[2]), min(out_[3], min(kept[1], kept[2])));
            const float down1 = max(max(out_[1], out_[2]), max(out_[3], max(kept[1], kept[2])));
            const float up2 = min(min(kept[1], kept[2]), min(kept[3], min(out_[2], out_[3])));
            const float down2 = max(max(kept[1], kept[2]), max(kept[3], max(out_[2], out_[3])));
            const float comb = 0.5 * (max(0, max(up1, -down1)) + max(0, max(up2, -down2)));
            float more = moment == kHalfway ? halfway.y : 0;
            if (moment == kLikeA && inDoubt[slot] > 0) {
                // Every pixel of the tile tries one or two distances along the lines, both ways: 3 to 24 pixels
                // in halves. The first twelve also try one across them, 1 to 6 lines, and the next six the motion
                // of a tile beside this one, up to three away.
                const int n = int(inTile.x + 8 * inTile.y);
                const int2 corner = place - int2(inTile);
                const int along = n < 20 ? 6 + n : 26 + 2 * (n - 20);
                const int2 other = n < 12 ? int2(0, n < 6 ? n + 1 : 5 - n) : int2(along - 1, 0);
                more = betterElsewhere(corner, int2(along, 0), inDoubt[slot]) || betterElsewhere(corner, int2(-along, 0), inDoubt[slot]) ||
                    ((n < 12 || n >= 20) && betterElsewhere(corner, other, inDoubt[slot])) || (n >= 20 && betterElsewhere(corner, -other, inDoubt[slot])) ||
                    (n >= 12 && n < 18 && betterBeside(corner, 8 * (n < 15 ? n - 11 : 14 - n), inDoubt[slot]));
            }
            measures[index] = float4(teeth, abs(out_[2]), comb, more);
        }
        GroupMemoryBarrierWithGroupSync();
        if (inside && !(local.x & 7) && !((local.y - 2) & 3)) {
            float4 sum = 0;
            [loop] for (int y = 0; y < 4; ++y) [loop] for (int x = 0; x < 8; ++x) sum += measures[int(index) + y * kInsideX + x];
            const uint2 tile = uint2(place) / kTile;
            if (all(tile < (kFieldSize + kTile - 1) / kTile)) statsOut[uint3(tile, moment)] = sum / 32;
            if (moment == kHalfway) inDoubt[slot] = (sum.x > 32 * 12 || sum.z > 32 * 0.7) && sum.w > 32 * 0.8 ? sum.y : 0;
        }
        GroupMemoryBarrierWithGroupSync();
    }
}

#else // PASS_BLEND_LUMA
Texture2D<float2> choice : register(t5);
Texture2D<uint> fallback : register(t6);
RWTexture2D<uint> outputPlane : register(u0);

// The missing line as the four nearest tiles have it, and how far to trust it. Where they
// chose different moments and see different lines, an edge would break at their border.
float2 agreedLine(int2 pixel)
{
    const float2 tiles = float2((kFieldSize + kTile - 1) / kTile);
    const float2 where = clamp((float2(pixel) + 0.5) / float2(kTile) - 0.5, 0, tiles - 1);
    const int2 low = int2(where), high = min(low + 1, int2(tiles) - 1);
    const float2 f = where - low;
    const float2 c[4] = {choice.Load(int3(low, 0)), choice.Load(int3(high.x, low.y, 0)), choice.Load(int3(low.x, high.y, 0)), choice.Load(int3(high, 0))};
    const float share[4] = {(1 - f.x) * (1 - f.y), f.x * (1 - f.y), (1 - f.x) * f.y, f.x * f.y};
    const float safe = c[0].y * share[0] + c[1].y * share[1] + c[2].y * share[2] + c[3].y * share[3];
    if (safe <= 0) return 0;
    if (c[0].x == c[1].x && c[0].x == c[2].x && c[0].x == c[3].x) {
        const float2 same = lineAt(pixel, uint(c[0].x + 0.5));
        return float2(same.x, same.y * safe);
    }
    float sum = 0, trust = 0, least = 1e9, most = -1e9;
    [loop] for (int i = 0; i < 4; ++i) {
        const float2 one = lineAt(pixel, uint(c[i].x + 0.5));
        const float weight = share[i] * one.y;
        sum += weight * one.x;
        trust += weight;
        if (one.y > 0.1) { least = min(least, one.x); most = max(most, one.x); }
    }
    if (trust <= 0) return 0;
    return float2(sum / trust, trust * safe * saturate((18 - (most - least)) / 12));
}
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= width || id.y >= height) return;
    const uint base = fallback.Load(int3(id.xy, 0));
    outputPlane[id.xy] = base;
    const int2 pixel = int2(id.x, id.y >> 1);
    if ((id.y & 1) == keptLines || pixel.y < 5 || pixel.y >= int(kFieldSize.y) - 5) return;
    if (known.Load(int3(pixel, 0)).y > 0.5) return;
    const float2 laid = agreedLine(pixel);
    const float value = lerp(float(base >> sampleShift), laid.x * float(sampleMax) / 255, laid.y);
    outputPlane[id.xy] = uint(clamp(round(value), 0, float(sampleMax))) << sampleShift;
}
#endif

#elif MOTION_PASS == PASS_DECIDE || MOTION_PASS == PASS_AGREE
// The moment each tile would pick by itself. A programme keeps its rhythm, so the evidence of the
// fields before counts; it is kept by rhythm (same picture, other picture), not by side.
Texture2DArray<float4> stats : register(t0);

float4 statAt(int2 tile, int2 tiles, uint moment) { return stats.Load(int4(clamp(tile, 0, tiles - 1), moment, 0)); }
float tileCost(int2 tile, int2 tiles, uint moment) // teeth and roughness, mostly along the lines
{
    float2 sum = 0;
    [unroll] for (int y = -1; y <= 1; ++y) [unroll] for (int x = -1; x <= 1; ++x)
        sum += statAt(tile + int2(x, y), tiles, moment).xy * (y ? 0.375 : 1);
    return (sum.x + 0.3 * sum.y) / 5.25;
}

// What rises or sinks passes our lines on its way from A to B: then A is like our line on one
// side and B like the one on the other. x: A, y: B, from -1 to 1; equal signs mean such a motion.
// A field of our own moment lies evenly between our lines, whatever moves; a single level edge
// does not show that, so a wide area is asked as well as the tile's own surroundings.
float2 leaning(int2 tile, int2 tiles, int2 reach)
{
    float4 sum = 0;
    [loop] for (int y = -reach.y; y <= reach.y; ++y) [loop] for (int x = -reach.x; x <= reach.x; ++x)
        sum += float4(statAt(tile + int2(x, y), tiles, kLean).xyz, 1) * ((reach.x + 1 - abs(x)) * (reach.y + 1 - abs(y)));
    return sum.xy / (sum.z + 0.3 * sum.w);
}
static const int2 kNear = int2(1, 1), kWide = int2(6, 4);
float leans(float amount) { return saturate(5 * amount - 1); }
float passing(int2 tile, int2 tiles) // whether this field lies between A and B in such a motion
{
    const float2 n = leaning(tile, tiles, kNear), w = leaning(tile, tiles, kWide);
    return leans(max(min(min(n.x, n.y), min(w.x, w.y)), min(min(-n.x, -n.y), min(-w.x, -w.y))));
}

static const float kNone = -1, kOnly = 100; // instead of a lead: no moment fits; no other one is possible

#if MOTION_PASS == PASS_DECIDE
Texture2DArray<float> past : register(t1); // one cost per rhythm, and whether there is any evidence
Texture2D<uint> flags : register(t2);
RWTexture2D<float2> verdictOut : register(u0); // moment, and its lead over the next best; kNone, kOnly
RWTexture2DArray<float> pastOut : register(u1);

// 1: the picture this field is part of, 2: the other one
uint rhythm(uint moment) { return secondField || moment == kHalfway ? moment : 3 - moment; }

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    const int2 tiles = int2((kFieldSize + kTile - 1) / kTile), tile = int2(id.xy);
    if (any(tile >= tiles)) return;
    const int2 cells = int2((kFieldSize + kChangeCell - 1) / kChangeCell), cell = tile * int2(kTile) / int2(kChangeCell);
    uint cut = 0;
    [loop] for (int cy = -1; cy <= 1; ++cy) [loop] for (int cx = -1; cx <= 1; ++cx)
        cut |= flags.Load(int3(clamp(cell + int2(cx, cy), 0, cells - 1), 0)) & (kCutBefore | kCutAfter);
    // Bright letters that scroll into an area change it as much as a cut does. But they are found again in A
    // and B along their motion, and the lines laid by it fit better than those of either picture.
    if (cut) {
        float proven = 1;
        [unroll] for (int ty = -1; ty <= 1; ++ty) [unroll] for (int tx = -1; tx <= 1; ++tx)
            proven = min(proven, statAt(tile + int2(tx, ty), tiles, kHalfway).w);
        if (proven > 0.9 && tileCost(tile, tiles, kHalfway) <= min(tileCost(tile, tiles, kLikeA), tileCost(tile, tiles, kLikeB))) cut = 0;
    }
    const bool seen = hasPast && past.Load(int4(tile, kSeen, 0)) > 0.5;
    if (cut) {
        // Only the field on this side of the cut can help, and only if it shows the same
        // moment. The fields before tell whether this programme has such pairs.
        const float pairs = min(past.Load(int4(tile, 1, 0)), past.Load(int4(tile, 2, 0)));
        const float2 side = min(abs(leaning(tile, tiles, kNear)), abs(leaning(tile, tiles, kWide)));
        const bool usable = seen && cut != (kCutBefore | kCutAfter) && pairs <= 1.1 * past.Load(int4(tile, 0, 0)) + 0.5
            && leans(cut == kCutBefore ? side.y : side.x) < 0.5;
        // It may be a new scene after all, so what was known counts for less from here on.
        [loop] for (uint key = 0; key < kMoments; ++key) pastOut[uint3(tile, key)] = usable ? 0.5 * past.Load(int4(tile, key, 0)) : 0;
        pastOut[uint3(tile, kSeen)] = usable ? 1 : 0;
        verdictOut[tile] = usable ? float2(cut == kCutBefore ? kLikeB : kLikeA, kOnly) : float2(0, kNone);
        return;
    }

    const float pass = passing(tile, tiles);
    float best = 1e9, second = 1e9;
    uint chosen = 0;
    [loop] for (uint moment = 0; moment < kMoments; ++moment) {
        const float now = tileCost(tile, tiles, moment);
        float area = 0;
        [loop] for (int ay = -2; ay <= 2; ++ay) [loop] for (int ax = -4; ax <= 4; ++ax) {
            const float2 s = statAt(tile + int2(ax, ay), tiles, moment).xy;
            area += s.x + 0.3 * s.y;
        }
        area /= 45;
        const uint key = rhythm(moment);
        const float before = seen ? past.Load(int4(tile, key, 0)) : 0;
        pastOut[uint3(tile, key)] = seen ? lerp(area, before, 0.7) : area;
        // The middle stays in the running where the motion is unsure: then neither is used.
        float cost = now + 0.7 * before;
        if (moment != kHalfway) cost += 50 * pass;
        if (cost < best) { second = best; best = cost; chosen = moment; }
        else second = min(second, cost);
    }
    pastOut[uint3(tile, kSeen)] = 1;
    // The lead counts for less where even the best one fits badly.
    verdictOut[tile] = float2(chosen, min((second - best) / (1 + 0.1 * best), 0.9 * kOnly));
}

#else // PASS_AGREE
// Along a nearly level edge the lines of either picture fit, and a tile by itself may
// take the wrong one. What the surroundings agree on is used unless this tile's own
// lines speak clearly against it, as at the border of a caption.
Texture2D<float2> verdict : register(t1);
RWTexture2D<float2> choiceOut : register(u0); // moment, and how safe it is to use

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    const int2 tiles = int2((kFieldSize + kTile - 1) / kTile), tile = int2(id.xy);
    if (any(tile >= tiles)) return;
    const float2 own = verdict.Load(int3(tile, 0));
    if (own.y == kNone) { choiceOut[tile] = 0; return; }
    float votes[kMoments] = {0, 0, 0};
    [loop] for (int y = -2; y <= 2; ++y) [loop] for (int x = -4; x <= 4; ++x) {
        const float2 v = verdict.Load(int3(clamp(tile + int2(x, y), 0, tiles - 1), 0));
        const float weight = clamp(v.y, 0, 1);
        [unroll] for (uint m = 0; m < kMoments; ++m) votes[m] += v.x == float(m) ? weight : 0;
    }
    uint chosen = uint(own.x + 0.5), agreed = chosen;
    [unroll] for (uint n = 0; n < kMoments; ++n) if (votes[n] > votes[agreed]) agreed = n;
    const float pass = own.y == kOnly ? 0 : passing(tile, tiles);
    if (own.y != kOnly && agreed != chosen && (agreed == kHalfway || pass < 0.5)
        && tileCost(tile, tiles, agreed) <= 1.5 * tileCost(tile, tiles, chosen) + 2) chosen = agreed;

    // Where A and B differ, one of them is joined only if the surroundings or this tile speak
    // clearly for it and nothing rises or sinks here.
    float sure = 1;
    if (chosen != kHalfway) {
        const float support = votes[chosen] - votes[3 - chosen] + (own.x == float(chosen) ? min(own.y, 3) : 0);
        sure = 1 - saturate((statAt(tile, tiles, kLean).w - 1) / 2) * max(saturate((4 - support) / 2), pass);
    }

    const float4 here = statAt(tile, tiles, chosen);
    float4 close = 0;
    [unroll] for (int cy = -1; cy <= 1; ++cy) [unroll] for (int cx = -1; cx <= 1; ++cx)
        close += statAt(tile + int2(cx, cy), tiles, chosen) * (cy ? 1 : 2) * (cx ? 1 : 2) / 16;
    const float teeth = max(here.x, close.x), comb = max(here.z, close.z);
    // Thin strokes stick out as teeth do. If all five fields show them along the motion, they are real. But a pattern
    // that repeats is found again half a period off as well. Then the laid lines stand out far more than our own
    // lines differ from one to the next, which real strokes do not.
    float real = chosen == kHalfway ? saturate((min(here.w, close.w) - 0.85) * 10) : 0;
    if (real > 0) [unroll] for (int ry = -1; ry <= 1; ++ry) [unroll] for (int rx = -1; rx <= 1; ++rx) {
        const int2 one = tile + int2(rx, ry);
        real = min(real, saturate((1 - statAt(one, tiles, kHalfway).z / (statAt(one, tiles, kLean).z + 1)) / 0.4));
    }
    // Slanted ones stand out less, but show by repeating. At the rim of a pattern only the tiles further in tell.
    // Where one enters at the left or right rim of the picture, none may do so yet, so nothing counts as real there.
    if (tile.x < 4 || tile.x >= int(width) / 8 - 4) real = 0;
    if (real > 0) [loop] for (int wy = -2; wy <= 2; ++wy) [loop] for (int wx = -3; wx <= 3; ++wx)
        if (statAt(tile + int2(wx, wy), tiles, kLikeA).w > 0) real = 0;
    choiceOut[tile] = float2(chosen, sure * max(real, saturate((36 - teeth) / 24) * saturate((2.5 - comb) / 1.8)));
}
#endif

#else // PASS_CHROMA_CHECK, PASS_BLEND_CHROMA
// Colour follows the decision made in luma, but only where it does not contradict: two colours of the
// same brightness show no comb lines in luma, and colour may move otherwise than the brightness does.
// There BWDIF stays, for the colour alone.
Texture2DArray<uint2> previousPicture : register(t0);
Texture2DArray<uint2> currentPicture : register(t1);
Texture2DArray<uint2> nextPicture : register(t2);
Texture2D<int2> vectors : register(t3);
Texture2D<float2> known : register(t4);
Texture2D<float2> choice : register(t5);

static const int2 kChromaField = int2(width / 2, height / 4);
float2 scaled(uint2 raw) { return float2(raw >> sampleShift) * (255.0 / float(sampleMax)); }
float2 fromField(bool after, int x, int row) // one line of A or B
{
    const int4 where = int4(clamp(x, 0, kChromaField.x - 1), 2 * clamp(row, 0, kChromaField.y - 1) + (keptLines ? 0 : 1), 0, 0);
    if (after) return scaled(secondField ? nextPicture.Load(where) : currentPicture.Load(where));
    return scaled(secondField ? currentPicture.Load(where) : previousPicture.Load(where));
}
float2 between(bool after, int2 p, float share) { return lerp(fromField(after, p.x, p.y), fromField(after, p.x + 1, p.y), share); }
float2 moved(bool after, int2 pixel, float2 shift)
{
    const float2 at = pixel - shift;
    const int2 p = int2(floor(at));
    const float2 f = at - p;
    if (f.y == 0) return between(after, p, f.x);
    // Otherwise half a line: from four lines, as sharp as BWDIF's own filter.
    return (5077 * (between(after, p, f.x) + between(after, p + int2(0, 1), f.x)) -
        981 * (between(after, p - int2(0, 1), f.x) + between(after, p + int2(0, 2), f.x))) / 8192;
}
// Our own line above the missing one of that number.
float2 ownLine(int2 p)
{
    p = clamp(p - int2(0, int(keptLines)), 0, kChromaField - 1);
    return scaled(currentPicture.Load(int4(p.x, 2 * p.y + int(keptLines), 0, 0)));
}
// The missing colour line, if this field was taken at the given moment; z: trust.
float3 chromaLineAt(int2 pixel, uint moment)
{
    if (moment == kLikeA) return float3(fromField(false, pixel.x, pixel.y), 1);
    if (moment == kLikeB) return float3(fromField(true, pixel.x, pixel.y), 1);
    const int2 luma = clampField(pixel * 2);
    const float2 v = float2(vectors.Load(int3(luma, 0))) * float2(0.25, 0.5);
    const float2 a = moved(false, pixel, v), b = moved(true, pixel, -v);
    float2 laid = (a + b) * 0.5;
    // Between two samples A and B lose their finest detail, which our own lines still have: sharp and soft
    // lines would alternate. The lines above and below give it back; 0.35, -0.215 and 0.04 are about what
    // the mean of two neighbours loses.
    const float share = frac(v.x);
    if (share > 0) {
        const float part = 2 * share * (1 - share);
        float2 above[7], below[7], detail[3];
        float differ[3], off[3]; // along a slant of -1, 0 and 1 samples per line
        [unroll] for (int i = 0; i < 7; ++i) {
            above[i] = ownLine(pixel + int2(i - 3, 0));
            below[i] = ownLine(pixel + int2(i - 3, 1));
        }
        [unroll] for (int s = 0; s < 3; ++s) {
            detail[s] = 0;
            differ[s] = 0;
            [unroll] for (int i = 1; i < 6; ++i) {
                const float2 u = above[i + 1 - s], d = below[i - 1 + s];
                detail[s] += (i == 3 ? 0.35 : i == 2 || i == 4 ? -0.215 : 0.04) * (u + d);
                differ[s] += abs(u.x - d.x) + abs(u.y - d.y);
            }
            const float2 gap = abs(0.5 * (above[4 - s] + below[2 + s]) - part * detail[s] - laid);
            off[s] = gap.x + gap.y;
        }
        // A slant only where the two lines agree far better along it. Detail that repeats can agree along a
        // wrong one as well, but then without its finest part it is not what A and B show.
        const int slant = off[0] < off[2] ? 0 : 2;
        laid += part * (3 * differ[slant] + 16 < differ[1] && off[slant] < off[1] + 4 ? detail[slant] : detail[1]);
    }
    // A thin line of a strong colour differs a lot at its rims even in the right place. It may differ
    // by as much as it stands out from our own lines.
    const float2 stands = abs(laid - 0.5 * (ownLine(pixel) + ownLine(pixel + int2(0, 1))));
    const float2 agree = saturate((max(16, stands) - abs(a - b)) / 8);
    return float3(laid, known.Load(int3(luma, 0)).x * min(agree.x, agree.y));
}
// As the four nearest tiles have it, like agreedLine for luma.
float3 chromaLine(int2 pixel)
{
    const float2 tiles = float2((kFieldSize + kTile - 1) / kTile);
    const float2 where = clamp((float2(pixel) * 2 + 1) / float2(kTile) - 0.5, 0, tiles - 1);
    const int2 low = int2(where), high = min(low + 1, int2(tiles) - 1);
    const float2 f = where - low;
    const float2 c[4] = {choice.Load(int3(low, 0)), choice.Load(int3(high.x, low.y, 0)), choice.Load(int3(low.x, high.y, 0)), choice.Load(int3(high, 0))};
    const float share[4] = {(1 - f.x) * (1 - f.y), f.x * (1 - f.y), (1 - f.x) * f.y, f.x * f.y};
    const float safe = c[0].y * share[0] + c[1].y * share[1] + c[2].y * share[2] + c[3].y * share[3];
    if (safe <= 0) return 0;
    if (c[0].x == c[1].x && c[0].x == c[2].x && c[0].x == c[3].x) return chromaLineAt(pixel, uint(c[0].x + 0.5)) * float3(1, 1, safe);
    float3 sum = 0;
    float2 least = 1e9, most = -1e9;
    [loop] for (int i = 0; i < 4; ++i) {
        const float3 one = chromaLineAt(pixel, uint(c[i].x + 0.5));
        const float weight = share[i] * one.z;
        sum += float3(one.xy * weight, weight);
        if (one.z > 0.1) { least = min(least, one.xy); most = max(most, one.xy); }
    }
    if (sum.z <= 0) return 0;
    const float2 apart = most - least;
    return float3(sum.xy / sum.z, sum.z * safe * saturate((18 - max(apart.x, apart.y)) / 12));
}

#if MOTION_PASS == PASS_CHROMA_CHECK
// Thin lines of a strong colour look like comb lines as well. Two things show that lines are real
// nevertheless: all five fields have them, or the other picture's lines would comb far more.
// Lines that comb nowhere may be wrong as well, if the colour moves on its own (see contradicts).
RWTexture2D<float> safeOut : register(u0);
static const int kInsideX = 32, kInsideY = 16, kThreadsY = kInsideY + 4;
groupshared float4 laidLines[kInsideX * kThreadsY]; // xy: as chosen, zw: from the other picture, or from A if none was chosen
groupshared uint linesOfB[kInsideX * kThreadsY]; // two halves, as there is little room
groupshared uint4 movements[kInsideX * kInsideY]; // eight halves: the shifts, the misses, how far A and B differ, and how much B's lines comb
groupshared float4 tileSums[16]; // of the measures below
groupshared float4 tileShifts[16];
groupshared float4 tileMisses[16];
groupshared float tileCombB[16]; // how much B's lines comb as they are, -1 where a picture was chosen and beyond the border
groupshared float2 tileVotes[16]; // how much the chosen lines comb, and how much of it more than the other picture's
groupshared float4 measures[kInsideX * kThreadsY]; // comb, how far the lines stand out, how far the fields differ, comb of the other picture
uint pack(float2 v) { return f32tof16(v.x) | f32tof16(v.y) << 16; }
float2 unpack(uint v) { return float2(f16tof32(v), f16tof32(v >> 16)); }

// One of our own lines two fields away, moved along.
float2 ownMoved(bool after, int2 pixel, float2 shift)
{
    const float2 at = clamp(pixel - shift, 0, kChromaField - 1);
    const int2 p = int2(floor(at)), q = min(p + 1, kChromaField - 1);
    const float2 f = at - p;
    const int2 from[4] = {p, int2(q.x, p.y), int2(p.x, q.y), q};
    float2 v[4];
    [unroll] for (int i = 0; i < 4; ++i) {
        const int4 where = int4(from[i].x, 2 * from[i].y + int(keptLines), 0, 0);
        v[i] = scaled(after ? nextPicture.Load(where) : previousPicture.Load(where));
    }
    return lerp(lerp(v[0], v[1], f.x), lerp(v[2], v[3], f.x), f.y);
}
float2 ownBeside(int2 pixel, int away)
{
    return scaled(currentPicture.Load(int4(clamp(pixel.x + away, 0, kChromaField.x - 1), 2 * pixel.y + int(keptLines), 0, 0)));
}
float4 softened(int at) { return 0.25 * (laidLines[at - kInsideX] + 2 * laidLines[at] + laidLines[at + kInsideX]); }
// How far three lines one below the other lie on the same side of our own ones around them.
float2 combing(float2 l0, float2 l1, float2 l2, float2 own[4])
{
    const float2 o0 = 2 * l0 - own[0] - own[1], o1 = 2 * l1 - own[1] - own[2], o2 = 2 * l2 - own[2] - own[3];
    const float2 k0 = l0 + l1 - 2 * own[1], k1 = l1 + l2 - 2 * own[2];
    return max(0, max(min(min(o0, o1), min(o2, min(k0, k1))), -max(max(o0, o1), max(o2, max(k0, k1)))));
}
// Whether the colour speaks against the lines chosen for the brightness.
//   shifts  sums over the group of how far lines lie sideways of our own ones, times the slope of the colour: the laid
//           ones (x) and the other picture's (y; if none was chosen, those of a film that moves as far as the
//           brightness). z: what an uneven spacing of the lines makes of it, w: x without its sign.
//           With B's lines all signs are turned round, so that tiles with A, with B and with neither add up.
//   misses  sums over the tile of how far the colour, moved along, misses the field before (x) and the one after (y);
//           z: the smaller one's mean over the samples for which a line is laid at all, or enough to count if those
//           are few; w: how far A and B differ without any motion.
//   detail  how far the laid lines stand out from our own, over the tile.
float contradicts(bool film, float4 shifts, float4 misses, float detail)
{
    // Lines that belong between our own ones do not lie sideways of them, whether the picture moves or not. Shapes that
    // differ from line to line, such as letters, lie this way at one edge and that way at another, but not always
    // equally often, so that this alone proves nothing. Slanted edges lie sideways as well if the lines are spaced
    // unevenly: some stations drop every second colour line of each field, and what is left lies a quarter of the way
    // between our own lines instead of midway. Just that much is therefore no sign of a motion.
    const float spacing = shifts.z != 0 ? saturate((0.6 - abs(shifts.x / shifts.z - 1)) / 0.2) : 0;
    const float sideways = saturate(shifts.w / 128 - 1) * (1 - spacing);
    const float oneWay = abs(shifts.x) / (shifts.w + 1);
    if (film) {
        // A colour that moves with every field lies between both pictures: the other one is as far away on the other side.
        // Of a film the chosen picture lies here and only the other one elsewhere. The spacing adds the same to both.
        const float4 both = float4(shifts.xy, shifts.xy - shifts.z), square = both * both;
        const float2 apart = -both.xz * both.yw / (max(square.xz, square.yw) + 1);
        const float opposite = max(apart.x, apart.y);
        return sideways * saturate((oneWay - 0.5) / 0.15) * saturate((opposite - 0.7) / 0.2);
    }
    // The colour is not found again along the motion. One side may miss, where a drawing or a scene has just changed.
    // Fine lines laid wrongly stand out as well, but where they are still, A and B differ far less without the motion.
    // At the rim of something that moves many samples miss but are not laid; those that are must miss as well.
    const float lost = saturate((min(misses.x, misses.y) / (min(detail, 1.3 * misses.w) + 128) - 1) / 0.4) * saturate(misses.z / 2 - 1);
    // Or it is found again, but it is a film: then our lines are part of A or of B, and the laid ones, fetched from
    // both along the motion, lie beside them by just that motion.
    const float far = abs(shifts.x) / (abs(shifts.y) + 1);
    const float beside = saturate((far - 0.6) / 0.2) * saturate((1.7 - far) / 0.3);
    return max(lost, sideways * saturate((oneWay - 0.6) / 0.15) * beside);
}

[numthreads(kInsideX, kThreadsY, 1)]
void main(uint3 group : SV_GroupID, uint3 local : SV_GroupThreadID, uint index : SV_GroupIndex)
{
    const int2 place = int2(group.xy) * int2(kInsideX, kInsideY) + int2(local.xy) - int2(0, 2);
    const int2 pixel = clamp(place, 0, kChromaField - 1);
    const uint moment = uint(choice.Load(int3(pixel / int2(kTile) * 2, 0)).x + 0.5);
    linesOfB[index] = pack(fromField(true, pixel.x, pixel.y));
    float2 own[4]; // own[i] lies above missing line i-1
    [unroll] for (int i = 0; i < 4; ++i) {
        const int2 p = clamp(place + int2(0, i - 1 - int(keptLines)), 0, kChromaField - 1);
        own[i] = scaled(currentPicture.Load(int4(p.x, 2 * p.y + int(keptLines), 0, 0)));
    }
    const float3 laid = chromaLine(pixel); // where none is laid, our own ones in its place speak neither for nor against
    laidLines[index] = float4(laid.z > 0 ? laid.xy : 0.5 * (own[1] + own[2]), fromField(moment == kLikeA, pixel.x, pixel.y));
    GroupMemoryBarrierWithGroupSync();
    const bool inside = local.y >= 2 && local.y < uint(2 + kInsideY);
    if (inside) {
        const float4 l0 = laidLines[index - kInsideX], l1 = laidLines[index], l2 = laidLines[index + kInsideX];
        const float2 comb = combing(l0.xy, l1.xy, l2.xy, own), combOther = combing(l0.zw, l1.zw, l2.zw, own);
        const float2 b = unpack(linesOfB[index]), combB = combing(unpack(linesOfB[index - kInsideX]), b, unpack(linesOfB[index + kInsideX]), own);
        const float2 out1 = 0.5 * abs(2 * l1.xy - own[1] - own[2]);
        const float2 v = moment == kHalfway ? float2(vectors.Load(int3(clampField(pixel * 2), 0))) * float2(0.25, 0.5) : 0, c = own[1 + int(keptLines)];
        const float2 ab = abs(moved(false, pixel, v) - moved(true, pixel, -v)), pc = abs(ownMoved(false, pixel, 2 * v) - c), nc = abs(ownMoved(true, pixel, -2 * v) - c);
        const float2 apart = max(ab, max(pc, nc));
        // Our lines and the laid ones lie one line apart. Both are softened alike, so that mostly a motion makes them differ.
        const float2 ownSoft = (own[0] + 7 * (own[1] + own[2]) + own[3]) / 16;
        const float4 soft = softened(index) - ownSoft.xyxy;
        const float2 steep = 0.25 * (own[2] + own[3] - own[0] - own[1]); // from one of our own lines to the next
        float3 shifts = 0;
        if (local.x > 0 && local.x < uint(kInsideX - 1)) {
            const float4 slopes = softened(index + 1) - softened(index - 1);
            // Each with its own slope, as the edges of the other picture lie elsewhere.
            const float2 other = moment == kHalfway ? 0.5 * v.x * slopes.xy + v.y * steep : soft.zw;
            const float2 uneven = keptLines ? 0.25 * steep : -0.25 * steep;
            shifts = float3(dot(soft.xy, slopes.xy), dot(other, moment == kHalfway ? slopes.xy : slopes.zw), dot(uneven, slopes.xy)) / 8;
            if (moment == kLikeB) shifts = -shifts;
        }
        float2 misses = 0;
        if (moment == kHalfway) {
            // Two fields away the finest detail is lost between two samples, which is no sign of a wrong motion.
            // Between A and B that does not count, as both lose it alike.
            const float share = frac(2 * v.x);
            float2 loss = 0;
            if (share > 0) loss = 2.4 * share * (1 - share) * abs(c - 0.5 * (ownBeside(pixel, -1) + ownBeside(pixel, 1)));
            const float2 before = max(ab, pc) - loss, after = max(ab, nc) - loss;
            misses = max(0, float2(max(before.x, before.y), max(after.x, after.y)));
            if (laid.z <= 0) misses = -0.01 - misses; // negative where none is laid
        }
        const float2 stays = abs(l1.zw - b);
        movements[index - 2 * kInsideX] = uint4(pack(shifts.xy), pack(float2(shifts.z, abs(shifts.x))), pack(misses), pack(float2(max(stays.x, stays.y), max(combB.x, combB.y))));
        measures[index] = float4(max(comb.x, comb.y), max(out1.x, out1.y), max(apart.x, apart.y), max(combOther.x, combOther.y));
    }
    GroupMemoryBarrierWithGroupSync();
    const bool corner = inside && !(local.x & 7) && !((local.y - 2) & 3);
    const uint slot = local.x / 8 + (local.y - 2) / 4 * 4;
    if (corner) {
        float4 sum = 0, shifts = 0;
        float sumB = 0;
        float3 misses = 0, laidMisses = 0; // the third: how far A and B differ, how many are laid
        float2 votes = 0;
        [loop] for (int y = 0; y < 4; ++y) [loop] for (int x = 0; x < 8; ++x) {
            const float4 one = measures[int(index) + y * kInsideX + x];
            const uint4 movement = movements[int(index) + (y - 2) * kInsideX + x];
            sum += one;
            sumB += unpack(movement.w).y;
            if (all(place + int2(x, y) < kChromaField)) {
                votes += float2(one.x, max(0, one.x - one.w));
                shifts += float4(unpack(movement.x), unpack(movement.y));
                const float2 miss = unpack(movement.z);
                misses += float3(abs(miss), unpack(movement.w).x);
                if (miss.x >= 0) laidMisses += float3(miss, 1);
            }
        }
        tileSums[slot] = sum;
        // The first and last lines are never laid, and beyond the border they are not what they seem.
        tileShifts[slot] = place.y >= 4 && place.y < kChromaField.y - 4 ? shifts : 0;
        tileMisses[slot] = float4(misses.xy, min(laidMisses.x, laidMisses.y) / max(laidMisses.z, 1) + 4 * saturate((24 - laidMisses.z) / 8), misses.z);
        tileCombB[slot] = moment == kHalfway && all(place < kChromaField) ? sumB : -1;
        tileVotes[slot] = votes;
    }
    GroupMemoryBarrierWithGroupSync();
    if (corner) {
        const float4 sum = tileSums[slot];
        const int2 tile = place / int2(kTile);
        const float first = choice.Load(int3(tile * 2, 0)).x;
        // All five fields have the lines, moving along or standing still, if the lines stand out by more than
        // the fields differ (fully from twice as much). Only where all of the tile is one moment. Equal shapes
        // that differ in nothing but colour can deceive this, if they move from one to the next.
        const bool same = choice.Load(int3(tile * 2 + int2(1, 0), 0)).x == first && choice.Load(int3(tile * 2 + int2(0, 1), 0)).x == first && choice.Load(int3(tile * 2 + 1, 0)).x == first;
        // Where the fields hardly differ at all, a line laid from them can hardly be wrong either.
        const float shown = same ? saturate(max(sum.y / max(sum.z, 32) - 1, 2 - sum.z / (32 * 5))) : 0;
        // The other picture's lines comb at least twice as much (fully from three times). But over a film
        // something may move that only the colour shows; then neither picture is right, and the chosen one
        // combs in other places than the other: right up to half of it in the whole group, wrong from three quarters.
        float2 votes = 0;
        float4 around = 0;
        float3 combs = 0;
        [loop] for (int i = 0; i < 16; ++i) {
            votes += tileVotes[i];
            if (tileCombB[i] >= 0) combs += float3(tileSums[i].x, tileSums[i].w, tileCombB[i]);
            around += tileShifts[i];
        }
        const float fits = first == kHalfway ? 0 :
            min(saturate(sum.w / max(sum.x, 8) - 2), saturate(3 - 4 * votes.y / max(votes.x, 1)));
        // The colour can be a film although the brightness is not, if both fields were mixed when it was reduced to half
        // its lines. Then A or B as it is lies evenly between our own lines, and the laid ones comb: at least twice as much
        // in the tile (fully from three times) and half as much again in the whole group (fully from twice as much).
        const float asPicture = first == kHalfway ? saturate(sum.x / max(min(sum.w, tileCombB[slot]), 8) - 2) * saturate(2 * combs.x / max(min(combs.y, combs.z), 8) - 3) : 0;
        const float agrees = (1 - asPicture) * (1 - contradicts(first != kHalfway, around, tileMisses[slot], sum.y));
        const float safe = agrees * max(max(shown, fits), saturate((1.5 - sum.x / 32) / 1.05));
        // 0 only if the colour speaks against the lines: then nothing of the neighbours' reaches in, see below.
        if (all(tile < (kChromaField + int2(kTile) - 1) / int2(kTile))) safeOut[tile] = agrees > 0 ? max(safe, 1 / 255.0) : 0;
    }
}

#else // PASS_BLEND_CHROMA
Texture2D<uint2> fallback : register(t6);
Texture2D<float> chromaSafe : register(t7);
RWTexture2D<uint2> outputPlane : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= width / 2 || id.y >= height / 2) return;
    const uint2 base = fallback.Load(int3(id.xy, 0));
    outputPlane[id.xy] = base;
    const int2 pixel = int2(id.x, id.y >> 1);
    if ((id.y & 1) == keptLines || pixel.y < 4 || pixel.y >= kChromaField.y - 4) return;
    if (known.Load(int3(clampField(pixel * 2), 0)).y > 0.5) return;
    const int2 tiles = (kChromaField + int2(kTile) - 1) / int2(kTile);
    // Only from tiles whose lines are laid: nothing was checked in the others.
    const float2 where = clamp((float2(pixel) + 0.5) / float2(kTile) - 0.5, float2(0, 1), float2(tiles.x - 1, (kChromaField.y - 5) / kTile.y));
    if (chromaSafe.Load(int3(pixel / int2(kTile), 0)) <= 0) return; // given up as a whole, whatever its neighbours are
    const int2 low = int2(where), high = min(low + 1, tiles - 1);
    const float2 f = where - low;
    const float safe = lerp(lerp(chromaSafe.Load(int3(low, 0)), chromaSafe.Load(int3(high.x, low.y, 0)), f.x),
        lerp(chromaSafe.Load(int3(low.x, high.y, 0)), chromaSafe.Load(int3(high, 0)), f.x), f.y);
    const float3 laid = chromaLine(pixel);
    const float2 value = lerp(float2(base >> sampleShift), laid.xy * float(sampleMax) / 255, laid.z * safe);
    outputPlane[id.xy] = uint2(clamp(round(value), 0, float(sampleMax))) << sampleShift;
}
#endif
#endif
