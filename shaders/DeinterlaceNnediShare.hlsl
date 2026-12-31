// How much of the network's guess (DeinterlaceNnedi.hlsli) each missing sample of the
// brightness takes, 0: none, the plain BWDIF value stays. The network continues slanted
// edges and curves, which BWDIF breaks into steps. It invents edges in fine patterns that
// turn over with every line, and in weaves; those stay with BWDIF.
Texture2DArray<uint> previousPicture : register(t0);
Texture2DArray<uint> currentPicture : register(t1);
Texture2DArray<uint> nextPicture : register(t2);
RWTexture2D<unorm float> nnediShare : register(u0);   // both: one row per line of the field
RWTexture2D<float> fieldLines : register(u1);
cbuffer Constants : register(b0) {   // those of DeinterlaceBwdif.hlsl
    uint width;
    uint height;
    uint keptLines;
    uint secondField;
    uint spatialOnly;
    uint sampleShift;
    uint sampleMax;
    uint reserved;
};

static const int kGroup = 64;
static const int kSide = 8;        // columns on either side that a pattern is judged by
static const int kNear = 3;        // and those for the neighbouring fields
static const int kColumns = kGroup + 2 * kSide;

struct Column {
    float4 turns;   // steps between lines: that turn over twice, their size; that turn over once, their size
    float3 slant;   // products of the steps along and across the lines
    float2 motion;  // level detail: difference between the neighbouring fields, size
};
groupshared Column columns[kColumns];

int valueOf(Texture2DArray<uint> picture, int x, int y)
{
    return int(picture.Load(int4(x, y, 0, 0)) >> sampleShift);
}
float sampleOf(Texture2DArray<uint> picture, int x, int y)
{
    return float(valueOf(picture, x, y)) * 255 / sampleMax;
}
// The fields before and after this one, at one of the missing lines.
float2 neighbours(int x, int y)
{
    return secondField ? float2(sampleOf(currentPicture, x, y), sampleOf(nextPicture, x, y))
                       : float2(sampleOf(previousPicture, x, y), sampleOf(currentPicture, x, y));
}

Column measure(int x, int y)
{
    x = clamp(x, 0, int(width) - 1);
    const int right = min(x + 1, int(width) - 1);
    float here[6], beside[6];
    [unroll] for (int n = 0; n < 6; ++n) {
        here[n] = sampleOf(currentPicture, x, y - 5 + 2 * n);
        beside[n] = n > 0 && n < 5 ? sampleOf(currentPicture, right, y - 5 + 2 * n) : 0;
    }
    float change[5];
    [unroll] for (int s = 0; s < 5; ++s) change[s] = here[s + 1] - here[s];

    Column column = (Column)0;
    [unroll] for (int a = 0; a < 5; ++a) {
        column.turns.y = max(column.turns.y, abs(change[a]));
        column.turns.w += abs(change[a]);
    }
    [unroll] for (int b = 0; b < 4; ++b) if (change[b] * change[b + 1] < 0) column.turns.z += min(abs(change[b]), abs(change[b + 1]));
    [unroll] for (int c = 0; c < 3; ++c) if (change[c] * change[c + 1] < 0 && change[c + 1] * change[c + 2] < 0)
        column.turns.x = max(column.turns.x, min(min(abs(change[c]), abs(change[c + 1])), abs(change[c + 2])));
    [unroll] for (int d = 1; d < 4; ++d) {
        const float along = (beside[d] - here[d] + beside[d + 1] - here[d + 1]) / 2;
        const float across = (here[d + 1] - here[d] + beside[d + 1] - beside[d]) / 2;
        column.slant += float3(along * across, along * along, across * across);
    }
    float2 lines[5];
    [unroll] for (int l = 0; l < 5; ++l) lines[l] = neighbours(x, y - 4 + 2 * l);
    [unroll] for (int m = 1; m < 4; ++m) {
        const float2 detail = lines[m] - (lines[m - 1] + lines[m + 1]) / 2;
        column.motion += float2(abs(detail.x - detail.y), abs(detail.x) + abs(detail.y));
    }
    return column;
}

[numthreads(kGroup, 1, 1)]
void main(uint3 group : SV_GroupID, uint3 id : SV_DispatchThreadID, uint lane : SV_GroupIndex)
{
    const int y = int(id.y * 2 + 1 - keptLines), first = int(group.x) * kGroup - kSide;
    // The outermost lines have too few neighbours; BWDIF does with less there as well.
    const bool inside = y >= 5 && y + 5 < int(height);
    if (inside) {
        columns[lane] = measure(first + int(lane), y);
        if (lane < uint(2 * kSide)) columns[lane + kGroup] = measure(first + int(lane) + kGroup, y);
    }
    GroupMemoryBarrierWithGroupSync();
    if (id.x >= width) return;
    fieldLines[id.xy] = sampleOf(currentPicture, int(id.x), int(id.y * 2 + keptLines));
    if (!inside) {
        nnediShare[id.xy] = 0;
        return;
    }

    float4 turns = 0;
    float3 slant = 0;
    float2 motion = 0;
    [unroll] for (int n = -kSide; n <= kSide; ++n) {
        const Column column = columns[int(lane) + kSide + n];
        turns += column.turns;
        slant += column.slant;
        if (abs(n) <= kNear) motion += column.motion;
    }
    const float samples = 2 * kSide + 1;
    // One slant throughout, or next to nothing that turns over: an edge. A weave has neither.
    const float oneSlant = slant.x * slant.x / (slant.y * slant.z + 4 * samples * samples);
    const float once = turns.z / (turns.w + 8 * samples), twice = turns.x / (turns.y + 4 * samples);
    float share = max(saturate((oneSlant - .02) / .13), saturate((.1 - once) / .07)) * saturate((.15 - twice) / .1);
    // Where BWDIF takes detail from the neighbouring fields, it is right as long as they agree.
    // The same comparison as there, in whole numbers: equal differences are common.
    const int x = int(id.x), current = valueOf(currentPicture, x, y);
    const int other = secondField ? valueOf(nextPicture, x, y) : valueOf(previousPicture, x, y);
    if (abs(valueOf(currentPicture, x, y - 1) - valueOf(currentPicture, x, y + 1)) > abs(current - other))
        share *= saturate((motion.x / (motion.y + 3 * (2 * kNear + 1)) - .55) / .35);
    nnediShare[id.xy] = share;
}
