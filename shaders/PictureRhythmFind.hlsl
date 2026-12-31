// What PictureRhythm.cpp wants to know about a decoded picture and the one before it, found on the graphics card: how
// much changed (PictureChange in RhythmTimes.h) and how far everything slid (PictureSlide.h, step by step the same).
// Only the 36 bytes in Found are read back. A step that waits for the others of its group is cut into parts there: main()
// does the waiting, for all steps alike.
cbuffer Params : register(b0) { uint todo, now, before, turn; uint2 size; float gain; uint found; };    // now, before: places in Luma; turn: the place of `now` in Room
Texture2DArray<float> Picture : register(t0);
RWByteAddressBuffer Luma : register(u0);                            // 960x540 bytes a picture
RWByteAddressBuffer Room : register(u1);                            // floats
RWByteAddressBuffer Found : register(u2);                           // most, sum, drawn, changed; kind, y, x; tiles drawn, tiles that stay

static const uint2 kSize = uint2(960, 540), kGray = uint2(480, 270);
static const uint kW = 256, kH = 128, kUsed = 240, kColumns = 129, kTile = 24;
// Room: cosine and sine of 128 parts of half a circle, two fades (from PictureRhythm.cpp); the waves and the lines of two pictures; what is only used in between.
static const uint kCos = 0, kSin = 128, kFadeX = 256, kFadeY = 496, kWaves = 640, kLines = kWaves + 2 * 33024, kAcross = kLines + 2 * 129600, kField = kAcross + 129600, kPeaks = kField + 33024, kSums = kPeaks + 32768, kShift = kSums + 1360;

groupshared float2 wave[kW];
groupshared float part[64][5];
groupshared uint place[64];

float room(uint at) { return asfloat(Room.Load(4 * at)); }
float2 room2(uint at) { return asfloat(Room.Load2(4 * at)); }
void put(uint at, float v) { Room.Store(4 * at, asuint(v)); }
void put2(uint at, float2 v) { Room.Store2(4 * at, asuint(v)); }
uint lumaAt(uint slot, uint2 p) { return slot * kSize.x * kSize.y + p.y * kSize.x + p.x; }

// ---- the brightness at 960x540, exact area averages ----
uint average(uint2 p) {
    const float2 scale = float2(size) / float2(kSize), a = p * scale, b = min((p + 1) * scale, float2(size));
    float sum = 0, weight = 0;
    for (int y = int(a.y); y < int(ceil(b.y - 1e-4)); ++y)
        for (int x = int(a.x); x < int(ceil(b.x - 1e-4)); ++x) {
            const float w = (min(b.x, x + 1) - max(a.x, x)) * (min(b.y, y + 1) - max(a.y, y));
            sum += w * Picture.Load(int4(x, y, 0, 0)); weight += w;
        }
    return uint(saturate(gain * sum / max(weight, 1e-6)) * 255 + .5);
}
void shrink(uint3 group, uint t) {                                  // 4 x 540 groups
    const uint2 p = uint2(4 * (group.x * 64 + t), group.y);
    if (p.x < kSize.x) Luma.Store(lumaAt(now, p), average(p) | average(p + uint2(1, 0)) << 8 | average(p + uint2(2, 0)) << 16 | average(p + uint2(3, 0)) << 24);
    if (!any(group) && t < 9) Found.Store(found + 4 * t, 0);
}

// ---- how much changed, of every 16x16 points ----
void change(uint n) {                                               // 31 groups, one of them a point
    if (n >= 60 * 33) return;
    uint2 least = 255, most = 0; uint by = 0;
    for (uint i = 0; i < 64; ++i) {
        const uint2 p = uint2(n % 60, n / 60) * 16 + uint2(i % 4 * 4, i / 4);
        uint2 four = uint2(Luma.Load(lumaAt(before, p)), Luma.Load(lumaAt(now, p)));
        for (uint k = 0; k < 4; ++k, four >>= 8) { const uint2 v = four & 255; by += max(v.x, v.y) - min(v.x, v.y); least = min(least, v); most = max(most, v); }
    }
    Found.InterlockedMax(found, by); Found.InterlockedAdd(found + 4, by);
    if (min(most.x - least.x, most.y - least.y) > 16) { Found.InterlockedAdd(found + 8, 1); if (by > 256) Found.InterlockedAdd(found + 12, 1); }
}

// ---- what a picture needs to be compared with the next one ----
float gray(uint2 p) {                                               // 480x270, black 0 and white 255
    const uint at = lumaAt(now, 2 * p), by = 8 * (at & 2), a = Luma.Load(at & ~3u) >> by, b = Luma.Load((at & ~3u) + kSize.x) >> by;
    return clamp((.25 * float((a & 255) + (a >> 8 & 255) + (b & 255) + (b >> 8 & 255)) - 16) * (255 / 219.), 0, 255);
}
float grayAt(int x, int y) { return gray(uint2(clamp(x, 0, int(kGray.x) - 1), y)); }
float acrossAt(int x, int y) { return room(kAcross + clamp(y, 0, int(kGray.y) - 1) * kGray.x + x); }
void across(uint n) {                                               // 34 groups, one of them 60 points of a line: the sum of 9
    if (n >= 8 * 270) return;
    const int y = n / 8, from = 60 * (n % 8); float sum = 0;
    for (int i = -4; i <= 4; ++i) sum += grayAt(from + i, y);
    for (int x = from; x < from + 60; ++x) { put(kAcross + y * kGray.x + x, sum); sum += grayAt(x + 5, y) - grayAt(x - 4, y); }
}
void lines(uint n) {                                                // 38 groups, one of them 54 points of a column: without the mean of 9x9
    if (n >= 5 * 480) return;
    const int x = n % 480, from = 54 * (n / 480); float sum = 0;
    for (int i = -4; i <= 4; ++i) sum += acrossAt(x, from + i);
    for (int y = from; y < from + 54; ++y) { put(kLines + turn * 129600 + y * kGray.x + x, gray(uint2(x, y)) - sum / 81); sum += acrossAt(x, y + 5) - acrossAt(x, y - 4); }
}
float quarter(uint x, uint y) {                                     // 240x128, the middle
    const uint2 p = uint2(2 * x, 2 * (y + 3));
    return .25 * (gray(p) + gray(p + uint2(1, 0)) + gray(p + uint2(0, 1)) + gray(p + 1));
}
float ofGroup(uint k) { float sum = 0; for (uint i = 0; i < 64; ++i) sum += part[i][k]; return sum; }
void mean1(uint3 group, uint t) {                                   // 128 groups, one a row
    float sum = 0;
    for (uint x = 4 * t; x < min(4 * t + 4, kUsed); ++x) sum += quarter(x, group.x);
    part[t][0] = sum;
}
void mean2(uint3 group, uint t) { if (t == 0) put(kSums + group.x, ofGroup(0)); }

// One of the rounds of a Fourier transform of `wave`, whose n values are in there in turned order. Backwards without 1/n.
void transform(uint t, uint n, uint span, bool back) {
    for (uint j = t; j < n / 2; j += 64) {
        const uint k = j % span, i = 2 * (j - k) + k, angle = k * (128 / span);
        const float c = room(kCos + angle), s = back ? room(kSin + angle) : -room(kSin + angle);
        const float2 a = wave[i], b = wave[i + span], by = float2(b.x * c - b.y * s, b.x * s + b.y * c);
        wave[i] = a + by; wave[i + span] = a - by;
    }
}
uint turned(uint i, uint n) { return reversebits(i) >> (n == kW ? 24 : 25); }

void rowsIn1(uint t) {                                              // 128 groups
    float all = 0;
    for (uint r = 2 * t; r < 2 * t + 2; ++r) all += room(kSums + r);
    part[t][0] = all;
}
void rowsIn2(uint t) { if (t == 0) part[0][1] = ofGroup(0) / (kUsed * kH); }
void rowsIn3(uint3 group, uint t) {
    const uint y = group.x;
    for (uint i = t; i < kW; i += 64) {
        const bool inside = i >= 8 && i < 8 + kUsed;
        wave[turned(i, kW)] = float2(inside ? (quarter(i - 8, y) - part[0][1]) * room(kFadeX + i - 8) * room(kFadeY + y) : 0, 0);
    }
}
void rowsIn4(uint3 group, uint t) { for (uint i = t; i < kColumns; i += 64) put2(kField + 2 * (i * kH + group.x), wave[i]); }
void columnsIn1(uint3 group, uint t) { for (uint i = t; i < kH; i += 64) wave[turned(i, kH)] = room2(kField + 2 * (group.x * kH + i)); }        // 129 groups
void columnsIn2(uint3 group, uint t) { for (uint i = t; i < kH; i += 64) put2(kWaves + turn * 33024 + 2 * (group.x * kH + i), wave[i]); }

// ---- by how far everything slid ----
void columnsBack1(uint3 group, uint t) {                            // 129 groups
    for (uint i = t; i < kH; i += 64) {
        const float2 a = room2(kWaves + (turn ^ 1) * 33024 + 2 * (group.x * kH + i)), b = room2(kWaves + turn * 33024 + 2 * (group.x * kH + i));
        const float2 f = float2(b.x * a.x + b.y * a.y, b.y * a.x - b.x * a.y);
        wave[turned(i, kH)] = f / (sqrt(dot(f, f)) + 50);
    }
}
void columnsBack2(uint3 group, uint t) { for (uint i = t; i < kH; i += 64) put2(kField + 2 * (group.x * kH + i), wave[i]); }
void rowsBack1(uint3 group, uint t) {                               // 128 groups; the highest of each row
    for (uint i = t; i < kW; i += 64) {
        const float2 f = room2(kField + 2 * ((i < kColumns ? i : kW - i) * kH + group.x));
        wave[turned(i, kW)] = i < kColumns ? f : float2(f.x, -f.y);
    }
}
void rowsBack2(uint3 group, uint t) {
    float most = -1e9; uint at = 0;
    for (uint i = t; i < kW; i += 64) {
        const float v = wave[i].x / (kW * kH);
        put(kPeaks + group.x * kW + i, v);
        if (v > most) { most = v; at = i; }
    }
    part[t][0] = most; place[t] = at;
}
void rowsBack3(uint3 group, uint t) {
    if (t) return;
    uint best = 0;
    for (uint k = 1; k < 64; ++k) if (part[k][0] > part[best][0]) best = k;
    put(kSums + 2 * group.x, part[best][0]); put(kSums + 2 * group.x + 1, float(place[best]));
}
float peakAt(int y, int x) { return room(kPeaks + uint(y + kH) % kH * kW + uint(x + kW) % kW); }
void peak(uint t) {
    if (t) return;
    uint y = 0;
    for (uint k = 1; k < kH; ++k) if (room(kSums + 2 * k) > room(kSums + 2 * y)) y = k;
    put2(kShift + 2, float2(y, room(kSums + 2 * y + 1)));
}
void beside1(uint3 group, uint t) {                                 // 128 groups: the highest of a row away from it
    const int2 at = int2(room2(kShift + 2)); const uint y = group.x; float most = 0;
    for (uint x = t; x < kW; x += 64) {
        const int dy = int(y - at.x + kH + kH / 2) % int(kH) - int(kH / 2), dx = int(x - at.y + kW + kW / 2) % int(kW) - int(kW / 2);
        if (abs(dx) > 4 || abs(dy) > 4) most = max(most, room(kPeaks + y * kW + x));
    }
    part[t][0] = most;
}
void beside2(uint3 group, uint t) {
    if (t) return;
    float most = 0; for (uint i = 0; i < 64; ++i) most = max(most, part[i][0]);
    put(kSums + group.x, most);
}
float between(float s, float t, float top) { const float c = s + t - 2 * top; return c < 0 ? .5 * (s - t) / c : 0; }
void tell(float kind, float2 by) { put(kShift + 4, kind); put2(kShift, by); Found.Store3(found + 16, uint3(uint(kind), asuint(by))); }
void start(uint t) {                                                // one peak, clearly above everything that is not beside it?
    if (t) return;
    const int2 at = int2(room2(kShift + 2)); float next = 0;
    for (uint y = 0; y < kH; ++y) next = max(next, room(kSums + y));
    const float top = peakAt(at.x, at.y), up = peakAt(at.x - 1, at.y), down = peakAt(at.x + 1, at.y), left = peakAt(at.x, at.y - 1), right = peakAt(at.x, at.y + 1), sum = top + max(up, down) + max(left, right);
    const float2 by = 2 * float2((at.x > int(kH / 2) ? at.x - int(kH) : at.x) + between(up, down, top), (at.y > int(kW / 2) ? at.y - int(kW) : at.y) + between(left, right, top));
    if (sum < .25 || sum < 4 * next) tell(0, 0); else tell(length(by) < .2 ? 1 : 2, by);       // 1: nothing moved, if the tiles stay
}
void tiles1(uint3 group, uint t) {                                  // 20 x 11 groups
    float3 sum = 0; uint i;
    for (i = 9 * t; i < 9 * t + 9; ++i) {
        const uint at = (group.y * kTile + i / kTile) * kGray.x + group.x * kTile + i % kTile;
        const float a = room(kLines + (turn ^ 1) * 129600 + at), b = room(kLines + turn * 129600 + at);
        sum += float3(a * a, b * b, a * b);
    }
    part[t][0] = sum.x; part[t][1] = sum.y; part[t][2] = sum.z;
}
void tiles2(uint t) {
    if (t) return;
    const float a = ofGroup(0), b = ofGroup(1), both = ofGroup(2);
    if (max(a, b) > 4 * kTile * kTile) { Found.InterlockedAdd(found + 28, 1); if (both > .6 * sqrt(a * b)) Found.InterlockedAdd(found + 32, 1); }
}
static float2 way;
float from(int y, int x) {                                          // the lines of the one before, moved
    const int2 whole = int2(floor(-way)); const float2 f = -way - whole; const uint at = kLines + (turn ^ 1) * 129600;
    const int y0 = clamp(y + whole.x, 0, 269) * 480, y1 = clamp(y + whole.x + 1, 0, 269) * 480, x0 = clamp(x + whole.y, 0, 479), x1 = clamp(x + whole.y + 1, 0, 479);
    return (1 - f.x) * ((1 - f.y) * room(at + y0 + x0) + f.y * room(at + y0 + x1)) + f.x * ((1 - f.y) * room(at + y1 + x0) + f.y * room(at + y1 + x1));
}
void fit1(uint3 group, uint t) {                                    // 238 groups, one a row: finer, what does not fit counts little
    const int y = 16 + int(group.x); float s[5] = { 0, 0, 0, 0, 0 }; uint k;
    way = room2(kShift);
    if (room(kShift + 4) == 2) for (int x = 16 + 7 * int(t); x < 23 + 7 * int(t); ++x) {
        const float gy = .5 * (from(y + 1, x) - from(y - 1, x)), gx = .5 * (from(y, x + 1) - from(y, x - 1)), e = from(y, x) - room(kLines + turn * 129600 + y * 480 + x);
        const float weight = 1 / (1 + e * e / 36), w = weight * weight;
        s[0] += w * gy * gy; s[1] += w * gy * gx; s[2] += w * gx * gx; s[3] += w * gy * e; s[4] += w * gx * e;
    }
    for (k = 0; k < 5; ++k) part[t][k] = s[k];
}
void fit2(uint3 group, uint t) { if (t == 0) for (uint k = 0; k < 5; ++k) put(kSums + 5 * group.x + k, ofGroup(k)); }
void solve(uint t) {
    if (t || room(kShift + 4) != 2) return;
    float s[5] = { 1, 0, 1, 0, 0 };
    for (uint y = 0; y < 238; ++y) for (uint k = 0; k < 5; ++k) s[k] += room(kSums + 5 * y + k);
    const float det = s[0] * s[2] - s[1] * s[1];
    if (det > 0) tell(2, room2(kShift) + clamp(float2(s[2] * s[3] - s[1] * s[4], s[0] * s[4] - s[1] * s[3]) / det, -1, 1));
}

[numthreads(64, 1, 1)]
void main(uint3 group : SV_GroupID, uint t : SV_GroupIndex) {
    [branch] if (todo <= 3 || todo == 9 || todo == 11 || todo == 14) {         // nobody waits here
        switch (todo) {
        case 0: shrink(group, t); break;
        case 1: change(group.x * 64 + t); break;
        case 2: across(group.x * 64 + t); break;
        case 3: lines(group.x * 64 + t); break;
        case 9: peak(t); break;
        case 11: start(t); break;
        case 14: solve(t); break;
        }
        return;
    }
    switch (todo) {
    case 4: mean1(group, t); break;
    case 5: rowsIn1(t); break;
    case 6: columnsIn1(group, t); break;
    case 7: columnsBack1(group, t); break;
    case 8: rowsBack1(group, t); break;
    case 10: beside1(group, t); break;
    case 12: tiles1(group, t); break;
    case 13: fit1(group, t); break;
    }
    GroupMemoryBarrierWithGroupSync();
    switch (todo) {
    case 4: mean2(group, t); break;
    case 5: rowsIn2(t); break;
    case 10: beside2(group, t); break;
    case 12: tiles2(t); break;
    case 13: fit2(group, t); break;
    }
    GroupMemoryBarrierWithGroupSync();
    if (todo == 5) rowsIn3(group, t);
    const uint n = todo == 5 || todo == 8 ? kW : todo == 6 || todo == 7 ? kH : 1;
    for (uint span = 1; span < n; span *= 2) {
        GroupMemoryBarrierWithGroupSync();
        transform(t, n, span, todo >= 7);
    }
    GroupMemoryBarrierWithGroupSync();
    switch (todo) {
    case 5: rowsIn4(group, t); break;
    case 6: columnsIn2(group, t); break;
    case 7: columnsBack2(group, t); break;
    case 8: rowsBack2(group, t); break;
    }
    GroupMemoryBarrierWithGroupSync();
    if (todo == 8) rowsBack3(group, t);
}
