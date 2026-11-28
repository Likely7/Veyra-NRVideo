// Veyra-AMD flow pyramid, level 0: peak of the phase correlation surface of every window.
// Writes the window motion (dy, dx) in full-resolution px (x8), current -> previous.
Texture2D<float2> crossSpec : register(t0);
RWTexture2D<float2> field : register(u0);

cbuffer Constants : register(b0)
{
    uint winX;
    uint pad0, pad1, pad2, pad3, pad4, pad5, pad6;
};

groupshared float bestV[256];
groupshared uint bestI[256];

[numthreads(256, 1, 1)]
void main(uint3 gid : SV_GroupID, uint3 tid : SV_GroupThreadID)
{
    const uint w = gid.x, t = tid.x, c0 = w * 128;
    float bv = -1e30; uint bi = 0;
    for (uint i = t; i < 16384; i += 256)
    {
        const float v = crossSpec[uint2(c0 + (i & 127), i >> 7)].x;
        if (v > bv) { bv = v; bi = i; }
    }
    bestV[t] = bv; bestI[t] = bi;
    GroupMemoryBarrierWithGroupSync();
    for (uint s = 128; s > 0; s >>= 1)
    {
        if (t < s)
        {
            const float o = bestV[t + s]; const uint oi = bestI[t + s];
            if (o > bestV[t] || (o == bestV[t] && oi < bestI[t])) { bestV[t] = o; bestI[t] = oi; }
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if (t == 0)
    {
        int dy = int(bestI[0] >> 7), dx = int(bestI[0] & 127);
        if (dy > 64) dy -= 128;
        if (dx > 64) dx -= 128;
        field[uint2(w % winX, w / winX)] = float2(dy * 8, dx * 8);
    }
}
