// SmartSrKnots: finds the render width of a bilinear enlargement at any height, for the
// heights that are no candidate of SmartSrProbeReduce (pipeline/SmartSr.h smartSrFindKnots).
// Between two render samples a bilinear enlargement is straight, so the second differences
// along a row sit where the render samples lie, at (i + 0.5) * sourceWidth / width - 0.5.
// Stage 0: squared second differences of the coded luma per column, over the probed rows.
// Stage 1: their cosine sum at every width up to half the source; element 0 is the total.
// The sum at source width - w is the one at w with the opposite sign, so these cover all.
// A bilinear enlargement from that width comes out close to minus the total.
// Stage 0 also leaves the squared steps to the next column, behind the widths
// (smartSrPixelArt).
#include "SmartSrCoding.hlsli"

Texture2D<float4> sourceTex : register(t0);    // linear SR stage input
RWStructuredBuffer<float4> knots : register(u0); // columns, widths, then steps; 4 per element

cbuffer SmartSrKnotsConstants : register(b0)
{
    uint sourceWidth;
    uint rows;
    uint rowBase;
    uint rowSpan;
    uint domain;        // SmartSrCoding.hlsli: 0 sRGB (SDR), 1 PQ (HDR10)
    uint stage;
};

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    const uint columns = (sourceWidth + 3) / 4;
    const uint4 four = id.x * 4 + uint4(0, 1, 2, 3);
    if (stage == 0u) {
        if (id.x >= columns) {
            return;
        }
        const int last = int(sourceWidth) - 1;
        float4 sum = 0.0, steps = 0.0;
        for (uint r = 0; r < rows; ++r) {
            const uint y = rowBase + (r * rowSpan) / rows;  // pipeline/SmartSr.h smartSrProbeRow
            float v[6];
            [unroll]
            for (int t = 0; t < 6; ++t) {
                v[t] = SmartSrLuma(sourceTex[uint2(clamp(int(four.x) + t - 1, 0, last), y)], domain);
            }
            const float4 d = float4(v[0] + v[2], v[1] + v[3], v[2] + v[4], v[3] + v[5]) - 2.0 * float4(v[1], v[2], v[3], v[4]);
            sum += d * d;
            const float4 e = float4(v[2], v[3], v[4], v[5]) - float4(v[1], v[2], v[3], v[4]);
            steps += e * e;
        }
        knots[columns + sourceWidth / 8 + 1 + id.x] = steps;
        knots[id.x] = select(and(four > 0u, four < uint(last)), sum, 0.0);  // no neighbour past the edges
        return;
    }
    if (four.x > sourceWidth / 2) {
        return;
    }
    float4 acc = 0.0;
    for (uint i = 0; i < columns; ++i) {
        const float4 s = knots[i];
        const uint4 odd = 2 * (i * 4 + uint4(0, 1, 2, 3)) + 1;
        [unroll]
        for (uint k = 0; k < 4; ++k) {
            // cos(2 pi (column + 0.5) width / sourceWidth), reduced in integers first.
            acc[k] += dot(s, cos(float4((odd * four[k]) % (2 * sourceWidth)) * (3.14159265 / float(sourceWidth))));
        }
    }
    knots[columns + id.x] = acc;
}
