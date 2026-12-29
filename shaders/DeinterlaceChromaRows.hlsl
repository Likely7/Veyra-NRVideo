// Interlaced 4:2:0: where the colour lines of a picture really sit, and bringing them to where they belong.
//
// The colour lines of a field belong a quarter (upper field) and three quarters (lower field) of the way
// from one of its lines to the next. Some broadcasters just drop every second colour line instead: then both
// fields have theirs right on a line, up to one and a half picture lines too high. Coloured lettering
// looks torn, whatever the deinterlacer does. No file says which it is; the picture itself has to show it.
//
// One source, one variant per pass (ROWS_PASS).
#define PASS_MEASURE 0
#define PASS_DECIDE 1
#define PASS_PLACE 2

cbuffer Constants : register(b0) {
    uint width;        // of the luma picture
    uint height;
    uint keptLines;    // 0: the even lines are this field, 1: the odd ones
    uint sampleShift;  // P010 keeps its 10 bits at the top of 16
    uint sampleMax;
    uint3 reserved;
};
// Samples of the verdict: 1 if every second line was dropped, then what speaks for that and against it,
// seven for the upper and seven for the lower fields.
static const uint kDropped = 0, kSums = 7;

#if ROWS_PASS == PASS_MEASURE
// Where a small block has coloured detail, colour mostly follows brightness, so brightness taken at the right
// rows explains the colour best. Dropped lines have to do so clearly better than the usual rows, and also better
// than the usual rows with all of the colour one or two picture lines too low, as old analogue material has it:
// there both fields are off alike, and moving their lines by different amounts would do harm.
// Adds up, over the picture, how much better the one explains than the other.
// One field at a time: motion plays no part.
Texture2DArray<uint2> lumaPicture : register(t0);
Texture2DArray<uint2> chromaPicture : register(t1);
RWTexture2D<uint> sums : register(u0); // of either kind of field: for dropped lines against each of the three others, the reverse, blocks
groupshared float2 colours[64];
groupshared float4 lights[64]; // brightness with dropped lines, at the usual rows, one and two picture lines above those

float light(int x, int row) // of a line of this field, as wide as a colour sample
{
    const int line_ = 2 * clamp(row, 0, int(height / 2) - 1) + int(keptLines);
    float sum = 0;
    [unroll] for (int i = -1; i <= 1; ++i)
        sum += float(lumaPicture.Load(int4(clamp(x + i, 0, int(width) - 1), line_, 0, 0)).x >> sampleShift) * (i ? 1 : 2);
    return sum * (255.0 / 4 / float(sampleMax));
}
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID, uint index : SV_GroupIndex)
{
    const uint2 field = uint2(width / 2, height / 4);
    const int2 p = int2(min(id.xy, field - 1));
    colours[index] = float2(chromaPicture.Load(int4(p.x, 2 * p.y + int(keptLines), 0, 0)) >> sampleShift) * (255.0 / float(sampleMax));
    const float above = light(2 * p.x, 2 * p.y - 1), here = light(2 * p.x, 2 * p.y), below = light(2 * p.x, 2 * p.y + 1);
    // Between two lines brightness gets softer, and softer explains better by itself. So the first one is softened as much.
    const float3 at = (keptLines ? 0.75 : 0.25) - float3(0, 0.5, 1);
    lights[index] = float4(0.8125 * here + 0.09375 * (above + below), lerp(here.xxx, select(at > 0, below.xxx, above.xxx), abs(at)));
    GroupMemoryBarrierWithGroupSync();
    if (index != 0 || any(id.xy + 8 > field)) return;
    float2 colour = 0;
    float4 bright = 0;
    [loop] for (int i = 0; i < 64; ++i) { colour += colours[i] / 64; bright += lights[i] / 64; }
    const uint kind = keptLines ? kSums : 0;
    float2 spread = 0, steps = 0;
    float4 brightSpread = 0, first = 0, second = 0; // first, second: of the two colours
    [loop] for (int k = 0; k < 64; ++k) {
        const float2 c = colours[k] - colour;
        const float4 l = lights[k] - bright;
        spread += c * c;
        brightSpread += l * l;
        first += c.x * l;
        second += c.y * l;
        if (k >= 8) steps += (colours[k] - colours[k - 8]) * (colours[k] - colours[k - 8]);
    }
    [unroll] for (int n = 0; n < 2; ++n) {
        const float4 both = n ? second : first;
        // the unexplained part of the colour
        const float4 rest = saturate(1 - both * both / ((brightSpread + 50) * max(spread[n], 1)));
        if (steps[n] > 3000 && min(min(rest.x, rest.y), min(rest.z, rest.w)) < 0.15) {
            const float3 better = log((rest.yzw + 0.02) / (rest.x + 0.02)) * 1024;
            [unroll] for (uint m = 0; m < 3; ++m) {
                InterlockedAdd(sums[uint2(kind + m, 0)], uint(max(better[m], 0) + 0.5));
                InterlockedAdd(sums[uint2(kind + 3 + m, 0)], uint(max(-better[m], 0) + 0.5));
            }
            InterlockedAdd(sums[uint2(kind + 6, 0)], 1);
        }
    }
}

#elif ROWS_PASS == PASS_DECIDE
// Keeps the sums of about the last two hundred fields, so after a change of the source it takes a while to follow.
// All of the colour half a line or one and a half lines too low puts the lines of one kind of field exactly where
// dropped ones are. The other kind speaks strongly against it then, so neither may speak strongly against dropped ones.
RWTexture2D<uint> sums : register(u0);
RWTexture2D<float> verdict : register(u1);

[numthreads(1, 1, 1)]
void main()
{
    float3 favour[2], against[2];
    float2 blocks;
    [unroll] for (uint kind = 0; kind < 2; ++kind) {
        float kept[kSums];
        [unroll] for (uint i = 0; i < kSums; ++i) {
            const uint2 at = uint2(kind * kSums + i, 0);
            kept[i] = verdict[at + uint2(1, 0)] * 0.995 + sums[at];
            verdict[at + uint2(1, 0)] = kept[i];
            sums[at] = 0;
        }
        favour[kind] = float3(kept[0], kept[1], kept[2]);
        against[kind] = float3(kept[3], kept[4], kept[5]);
        blocks[kind] = kept[6];
    }
    if (blocks.x + blocks.y < 256 || min(blocks.x, blocks.y) < 32) return;
    const float3 allFavour = favour[0] + favour[1], allAgainst = against[0] + against[1];
    if (all(allFavour > 1.25 * allAgainst) && all(favour[0] > 0.25 * against[0]) && all(favour[1] > 0.25 * against[1]))
        verdict[uint2(kDropped, 0)] = 1;
    else if (any(allFavour < allAgainst) || any(favour[0] < 0.1 * against[0]) || any(favour[1] < 0.1 * against[1]))
        verdict[uint2(kDropped, 0)] = 0;
}

#else // PASS_PLACE
// The finished colour lines, brought to the rows where everything after this expects them.
Texture2D<uint2> laid : register(t0);
Texture2D<float> verdict : register(t1);
RWTexture2D<uint2> outputPlane : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= width / 2 || id.y >= height / 2) return;
    if (verdict.Load(int3(kDropped, 0, 0)) < 0.5) {
        outputPlane[id.xy] = laid.Load(int3(id.xy, 0));
        return;
    }
    // In picture lines: line n belongs at 2n + 0.5 and sits at 2n (upper field) or 2n - 1 (lower field).
    // The curve through the two lines above that place and the two below it.
    static const float upper[4] = {-0.01042, 0.51042, 0.51042, -0.01042}; // from 3.5 and 0.5 lines above, 0.5 and 3.5 below
    static const float lower[4] = {-0.28125, 0.78125, 0.78125, -0.28125}; // from 2.5 and 1.5 lines above, 1.5 and 2.5 below
    float2 value = 0, least = 1e9, most = -1e9;
    [unroll] for (int i = 0; i < 4; ++i) {
        const float2 one = float2(laid.Load(int3(id.x, clamp(int(id.y) - 1 + i, 0, int(height / 2) - 1), 0)) >> sampleShift);
        value += one * (id.y & 1 ? lower[i] : upper[i]);
        least = min(least, one);
        most = max(most, one);
    }
    outputPlane[id.xy] = uint2(round(clamp(value, least, most))) << sampleShift;
}
#endif
