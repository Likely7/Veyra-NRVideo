#include "Lanczos2AA.hlsli"

// NR input reduction defines this to 1. In SDR the plain Lanczos
// result overshoots by ~6% of an edge step, so a dark pixel beside a bright one
// goes negative; the NR runtime clamps its input at 0 but the residual is taken
// against this texture, which painted a bright rim inside dark silhouettes.
// With the define, SDR is clamped to the positive-lobe range like HDR already is.
// Display scaling and SR resolve leave it 0 and stay byte-identical.
#ifndef VEYRA_REDUCE_DERING_SDR
#define VEYRA_REDUCE_DERING_SDR 0
#endif

// Share a tile of linear samples from ReadLinear(), so the SR resolve
// decodes/restores a texel once per group.
// The separable pass needs no full-sized intermediate or extra dispatch.
// An extra column keeps adjacent rows from starting on the same LDS bank.
#ifdef VEYRA_RESOLVE_2X
groupshared float4 linearTile[22][23];
groupshared float4 horizontalTile[22][9];
#else
#ifdef VEYRA_REDUCE_3_TO_2
// Eight outputs at exactly 3:2 use at most 16 input samples per axis.
static const uint TileWidth = 16;
static const uint TileHeight = 16;
#else
static const uint TileWidth = 48;
static const uint TileHeight = 32;
#endif
static const uint2 TileCapacity = uint2(TileWidth, TileHeight);
groupshared float4 linearTile[TileHeight][TileWidth + 1];
groupshared float4 horizontalTile[TileHeight][9];
groupshared float horizontalWeights[8][TileWidth];
groupshared float verticalWeights[8][TileHeight];

struct FilterSpan {
    float center;
    float invScale;
    int first;
    int end;
};

FilterSpan Span(uint pixel, float scale)
{
    FilterSpan s;
    s.center = (pixel + 0.5)*scale - 0.5;
    const float radius = 2*max(1.0, scale);
    s.invScale = 2/radius;
    s.first = int(floor(s.center - radius)) + 1;
    s.end = int(ceil(s.center + radius));
    return s;
}

float Weight(FilterSpan span, int texel)
{
    return Lanczos2Weight((texel - span.center)*span.invScale).x;
}

struct FilterSum {
    float4 value;
    float weight;
    float3 lo;
    float3 hi;
    float peak;

    void add(float4 color, float w)
    {
        value += color*w;
        weight += w;
#if VEYRA_REDUCE_DERING_SDR
        if (w != 0.0) {
#else
        if (hdr > 0.5 && w != 0.0) {
#endif
            peak = max(peak, max(color.r, max(color.g, color.b)));
            if (w > 0.0) {
                lo = min(lo, color.rgb);
                hi = max(hi, color.rgb);
            }
        }
    }

    float4 finish()
    {
        float4 filtered = value/weight;
        // Clamp HDR across the full luminance range (not only >80 nits) so
        // Lanczos negative lobes never ring HDR shadows negative before NR.
        // With VEYRA_REDUCE_DERING_SDR (NR input reduction), clamp SDR too.
#if VEYRA_REDUCE_DERING_SDR
        filtered.rgb = clamp(filtered.rgb, lo, hi);
#else
        if (hdr > 0.5) filtered.rgb = clamp(filtered.rgb, lo, hi);
#endif
        return filtered;
    }
};

FilterSum EmptySum()
{
    FilterSum sum = (FilterSum)0;
    sum.lo = 1e30;
    sum.hi = -1e30;
    return sum;
}

// Very large reductions use the same full footprint when even one output
// pixel spans more than the shared tile. This is an exact, rare fallback.
float4 ReduceLarge(FilterSpan sx, FilterSpan sy, int2 last)
{
    FilterSum filtered = EmptySum();
    for (int y = sy.first; y < sy.end; ++y) {
        FilterSum row = EmptySum();
        for (int x = sx.first; x < sx.end; ++x) {
            row.add(ReadLinear(uint2(clamp(int2(x,y), int2(0,0), last))), Weight(sx,x));
        }
        filtered.add(row.finish(), Weight(sy,y));
    }
    return filtered.finish();
}
#endif

// 2:1 always samples at half-texel centers. Evaluate the eight known weights
// as four symmetric pairs, with no per-pixel span calculation or weight table.
float4 Filter2x(float4 a, float4 b, float4 c, float4 d, float4 e, float4 f, float4 g, float4 h)
{
    const float4 value = -0.00886333*(a+h) - 0.04194003*(b+g)
                          + 0.11650009*(c+f) + 0.43430327*(d+e);
#if !VEYRA_REDUCE_DERING_SDR
    if (hdr <= 0.5) return value;
#endif
    const float3 centerHi = max(max(c.rgb, d.rgb), max(e.rgb, f.rgb));
    const float3 centerLo = min(min(c.rgb, d.rgb), min(e.rgb, f.rgb));
    return float4(clamp(value.rgb, centerLo, centerHi), value.a);
}

#ifndef VEYRA_WRITE_REDUCED
#define VEYRA_WRITE_REDUCED(p, v) outputTex[p] = (v)
#endif

#ifndef VEYRA_REDUCE_3_TO_2
void Reduce2x(uint2 origin, uint lane, uint2 thread, bool write, int2 sourceLast)
{
    const int2 first = int2(origin)*2 - 3;
    // Eight output pixels at stride two plus both lobes have a 22-texel span.
    for (uint i = lane; i < 22*22; i += 64) {
        const uint2 p = uint2(i%22, i/22);
        linearTile[p.y][p.x] = ReadLinear(uint2(clamp(first + int2(p), int2(0,0), sourceLast)));
    }
    GroupMemoryBarrierWithGroupSync();

    const uint x = thread.x*2;
    for (uint y = thread.y; y < 22; y += 8) {
        horizontalTile[y][thread.x] = Filter2x(linearTile[y][x], linearTile[y][x+1],
            linearTile[y][x+2], linearTile[y][x+3], linearTile[y][x+4],
            linearTile[y][x+5], linearTile[y][x+6], linearTile[y][x+7]);
    }
    GroupMemoryBarrierWithGroupSync();

    if (write) {
        const uint y = thread.y*2;
        VEYRA_WRITE_REDUCED(origin+thread, Filter2x(horizontalTile[y][thread.x], horizontalTile[y+1][thread.x],
            horizontalTile[y+2][thread.x], horizontalTile[y+3][thread.x], horizontalTile[y+4][thread.x],
            horizontalTile[y+5][thread.x], horizontalTile[y+6][thread.x], horizontalTile[y+7][thread.x]));
    }
}
#endif

[numthreads(8,8,1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex, uint3 thread : SV_GroupThreadID)
{
    const uint2 extent = uint2(outW,outH);
    const uint2 origin = group.xy*uint2(tileW,tileH);
    const uint2 count = min(extent-origin, uint2(tileW,tileH));
    const uint2 pixel = origin + thread.xy;
    const bool write = all(thread.xy < count);
    const int2 sourceLast = int2(sourceW,sourceH) - 1;
#ifdef VEYRA_RESOLVE_2X
    Reduce2x(origin,lane,thread.xy,write,sourceLast);
#else
    const float2 factor = float2(sourceW,sourceH)/float2(extent);
    if (all(factor == 1.0)) {
        if (write) VEYRA_WRITE_REDUCED(pixel, ReadLinear(pixel));
        return;
    }
#ifndef VEYRA_REDUCE_3_TO_2
    if (all(uint2(sourceW,sourceH) == 2*extent)) {
        Reduce2x(origin,lane,thread.xy,write,sourceLast);
        return;
    }
#endif

    const int2 first = int2(Span(origin.x,factor.x).first, Span(origin.y,factor.y).first);
    const uint2 last = origin + count - 1;
    const uint2 size = uint2(int2(Span(last.x,factor.x).end, Span(last.y,factor.y).end) - first);
    const FilterSpan sx = Span(pixel.x,factor.x);
    const FilterSpan sy = Span(pixel.y,factor.y);
    if (any(size > TileCapacity)) {
        if (write) VEYRA_WRITE_REDUCED(pixel, ReduceLarge(sx,sy,sourceLast));
        return;
    }

    for (uint i = lane; i < size.x*size.y; i += 64) {
        const uint2 p = uint2(i%size.x, i/size.x);
        linearTile[p.y][p.x] = ReadLinear(uint2(clamp(first + int2(p), int2(0,0), sourceLast)));
    }
    for (uint x = thread.y; x < size.x && thread.x < count.x; x += 8)
        horizontalWeights[thread.x][x] = Weight(sx, first.x + int(x));
    for (uint y = thread.x; y < size.y && thread.y < count.y; y += 8)
        verticalWeights[thread.y][y] = Weight(sy, first.y + int(y));
    GroupMemoryBarrierWithGroupSync();

    if (thread.x < count.x) {
        for (uint y = thread.y; y < size.y; y += 8) {
            FilterSum row = EmptySum();
            for (int x = sx.first; x < sx.end; ++x) {
                const uint i = uint(x-first.x);
                row.add(linearTile[y][i], horizontalWeights[thread.x][i]);
            }
            horizontalTile[y][thread.x] = row.finish();
        }
    }
    GroupMemoryBarrierWithGroupSync();

    if (write) {
        FilterSum column = EmptySum();
        for (int y = sy.first; y < sy.end; ++y) {
            const uint i = uint(y-first.y);
            column.add(horizontalTile[i][thread.x], verticalWeights[thread.y][i]);
        }
        VEYRA_WRITE_REDUCED(pixel, column.finish());
    }
#endif
}
