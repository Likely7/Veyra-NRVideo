// What stands still between two pictures of a pan, a subtitle or a player's bar, and whether the pictures lost between
// them can be made at all: PictureFill::judge() step by step, on the graphics card. Stands is read by
// PictureRhythmFill.hlsl; only its first 24 bytes are read back. The waiting for the others of a group is in main().
cbuffer Params : register(b0) { uint todo, a, b, mark; float2 way; int reach; uint more; };     // a, b: places in Luma
RWByteAddressBuffer Luma : register(u0);                            // 960x540 bytes a picture
RWByteAddressBuffer Room : register(u1);                            // floats: how far a moved is from b, b moved back from a, a from b
RWByteAddressBuffer Stands : register(u2);                          // frame: top, bottom, left, right; drawn, wrong; two planes of bits

static const int2 kSize = int2(960, 540);
static const uint kPoints = 960 * 540, kPart = 16;

groupshared int4 edge[64];
groupshared float sums[64];
groupshared float2 low[64], high[64];
static int4 frame;                                                  // black bars or the page around a player are outside of it

uint bits(uint plane, int2 p) { return Stands.Load(64 + 4 * (plane * kPoints + p.y * kSize.x + p.x)); }
void setBits(uint plane, int2 p, uint v) { Stands.Store(64 + 4 * (plane * kPoints + p.y * kSize.x + p.x), v); }
float room(uint plane, int2 p) { return asfloat(Room.Load(4 * (plane * kPoints + p.y * kSize.x + p.x))); }
void put(uint plane, int2 p, float v) { Room.Store(4 * (plane * kPoints + p.y * kSize.x + p.x), asuint(v)); }
float raw(uint slot, int2 p) { const uint at = slot * kPoints + p.y * kSize.x + p.x; return float(Luma.Load(at & ~3u) >> 8 * (at & 3) & 255); }
float luma(uint slot, int2 p) { return raw(slot, clamp(p, frame.zx, frame.wy - 1)); }   // the edge of what moves is repeated
bool outside(int2 p) { return any(p < frame.zx) || any(p >= frame.wy); }

void begin(uint t) { if (t == 0) { Stands.Store4(0, uint4(540, 0, 960, 0)); Stands.Store2(16, 0); } }
void edges1(uint3 group, uint t) {                                  // 2 x 540 groups
    int4 r = int4(540, 0, 960, 0);
    for (int x = int(group.x * 512 + t * 8), i = 0; i < 8; ++i) if (x + i < kSize.x) {
        const int2 p = int2(x + i, group.y);
        setBits(0, p, 0);
        if (abs(raw(a, p) - raw(b, p)) > 3) r = int4(p.y, p.y + 1, min(r.z, p.x), max(r.w, p.x + 1));
    }
    edge[t] = r;
}
void edges2(uint t) {
    if (t) return;
    int4 r = edge[0];
    for (uint k = 1; k < 64; ++k) r = int4(min(r.x, edge[k].x), max(r.y, edge[k].y), min(r.z, edge[k].z), max(r.w, edge[k].w));
    Stands.InterlockedMin(0, uint(r.x)); Stands.InterlockedMax(4, uint(r.y)); Stands.InterlockedMin(8, uint(r.z)); Stands.InterlockedMax(12, uint(r.w));
}
void around(uint t) {                                               // `more`: the next points may be half of either
    if (t) return;
    int4 r = frame; const int by = int(more);
    r.x += r.x ? by : 0; r.y -= r.y < kSize.y ? by : 0; r.z += r.z ? by : 0; r.w -= r.w < kSize.x ? by : 0;
    if (!(2 * (r.y - r.x) > kSize.y && 2 * (r.w - r.z) > kSize.x)) r = int4(0, kSize.y, 0, kSize.x);
    Stands.Store4(0, uint4(r));
}

float4 weights(float t) {                                           // Catmull-Rom
    const float q = t * t, c = q * t;
    return float4(-.5 * t + q - .5 * c, 1 - 2.5 * q + 1.5 * c, .5 * t + 2 * q - 1.5 * c, -.5 * q + .5 * c);
}
float moved(uint slot, int2 p, float2 by) {
    const float2 whole = floor(-by); const float4 wx = weights(-by.x - whole.x), wy = weights(-by.y - whole.y);
    float sum = 0;
    for (int y = 0; y < 4; ++y) for (int x = 0; x < 4; ++x) sum += wy[y] * wx[x] * luma(slot, clamp(p + int2(whole) + int2(x, y) - 1, 0, kSize - 1));
    return sum;
}
void differences(int2 p) {
    const float u = luma(a, p), v = luma(b, p);
    put(0, p, abs(moved(a, p, way) - v)); put(1, p, abs(moved(b, p, -way) - u)); put(2, p, abs(u - v));
}
float around(uint plane, int2 p, int n) {                           // mean of (2n+1) x (2n+1)
    float sum = 0;
    for (int y = -n; y <= n; ++y) for (int x = -n; x <= n; ++x) sum += room(plane, clamp(p + int2(x, y), 0, kSize - 1));
    return sum / float((2 * n + 1) * (2 * n + 1));
}
// What fits much better where it was than where all else went: bit `mark`. Four higher: only a little better.
void compare(int2 p) {
    const float e = min(around(0, p, 2), around(1, p, 2)), stay = around(2, p, 2);
    if (e > 6 && 1.4 * stay < e) setBits(0, p, bits(0, p) | (4 * stay < e ? 1u : 0u) << mark | 16u << mark);
}
// More of what is set, by `reach` points on both sides along one axis, or less of it.
void spread(int2 p, int2 along, uint source, bool less) {
    uint r = bits(source, p);
    for (int i = -reach; i <= reach; ++i) {
        const int2 q = p + i * along; if (any(q < 0) || any(q >= kSize)) continue;
        if (less) r &= bits(source, q); else r |= bits(source, q);
    }
    setBits(source ^ 1, p, r);
}
// Close to that a little better is enough. Bit 0 was between the first two pictures of four, 1 the last two, 2 the middle ones.
void join(int2 p) {
    uint near = 0; const uint own = bits(0, p);
    for (int i = -reach; i <= reach; ++i) if (p.y + i >= 0 && p.y + i < kSize.y) near |= bits(1, p + int2(0, i));
    const uint r = (own | (near & own >> 4)) & 7;
    setBits(0, p, outside(p) ? 0 : (r & 3) | (r >> 2) * 3);      // 1: in the picture before the lost ones, 2: in the one after them
}
// Of the parts with something in them: how many neither stand still nor go along.
void strange1(uint3 group, uint t) {                                // 60 x 33 groups
    const int2 first = (frame.zx + int(kPart) - 1) / int(kPart), last = frame.wy / int(kPart), m = int2(ceil(abs(way) / kPart));
    const int2 from = first + select(way > 0, m, 0), to = last - select(way > 0, 0, m), at = int2(group.xy);
    const bool inside = all(at >= from) && all(at < to);
    float sum = 0; float2 least = 255, most = 0;
    if (inside) for (uint i = 4 * t; i < 4 * t + 4; ++i) {
        const int2 p = at * int(kPart) + int2(i % kPart, i / kPart); const float2 v = float2(luma(a, p), luma(b, p));
        if (!bits(0, p)) sum += min(around(0, p, 1), around(2, p, 1));
        least = min(least, v); most = max(most, v);
    }
    sums[t] = sum; low[t] = least; high[t] = most;                   // nothing in it, if it is not inside
}
void strange2(uint t) {
    if (t) return;
    float sum = sums[0]; float2 least = low[0], most = high[0];
    for (uint k = 1; k < 64; ++k) { sum += sums[k]; least = min(least, low[k]); most = max(most, high[k]); }
    if (min(most.x - least.x, most.y - least.y) > 16) { Stands.InterlockedAdd(16, 1); if (sum > 5 * kPart * kPart) Stands.InterlockedAdd(20, 1); }
}

[numthreads(64, 1, 1)]
void main(uint3 group : SV_GroupID, uint t : SV_GroupIndex) {
    frame = int4(Stands.Load4(0));
    const int2 p = int2(group.x * 64 + t, group.y);                 // 15 x 540 groups
    [branch] if (todo != 1 && todo != 10) {                         // nobody waits here
        switch (todo) {
        case 0: begin(t); break;
        case 2: around(t); break;
        case 3: differences(p); break;
        case 4: compare(p); break;
        case 5: spread(p, int2(1, 0), 0, false); break;
        case 6: join(p); break;
        case 7: spread(p, int2(1, 0), 0, mark != 0); break;
        case 8: spread(p, int2(0, 1), 1, mark != 0); break;
        case 9: if (outside(p)) setBits(0, p, 3); break;
        }
        return;
    }
    if (todo == 1) edges1(group, t); else strange1(group, t);
    GroupMemoryBarrierWithGroupSync();
    if (todo == 1) edges2(t); else strange2(t);
}
