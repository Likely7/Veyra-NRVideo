// SPDX-License-Identifier: GPL-3.0-only
// Small pictures and masks for the rules of area frame generation (AreaFgRules.h). They run for every
// picture of the film, so they work on many points at once.
#pragma once

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <emmintrin.h>
#include <vector>

namespace veyra::pipeline::areafg {

using Mask = std::vector<uint8_t>;
using Plane = std::vector<float>;

// A mask with one bit per point; room for `extra` more bits per row and rows.
struct Bits {
    int w = 0, h = 0, words = 0; std::vector<uint64_t> d;
    Bits(int width, int height, int extra = 0) : w(width), h(height), words((width + extra + 63) / 64 + 1), d(size_t(words) * size_t(height + extra), 0) {}
    uint64_t* row(int y) { return d.data() + size_t(y) * size_t(words); }
    const uint64_t* row(int y) const { return d.data() + size_t(y) * size_t(words); }
    void read(const Mask& in)
    {
        const __m128i zero = _mm_setzero_si128();
        for (int y = 0; y < h; ++y) {
            const uint8_t* a = in.data() + y * w; uint64_t* o = row(y); int x = 0;
            for (; x + 16 <= w; x += 16) o[x / 64] |= uint64_t(uint16_t(~_mm_movemask_epi8(_mm_cmpeq_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(a + x)), zero)))) << (x % 64);
            for (; x < w; ++x) o[x / 64] |= uint64_t(a[x] != 0) << (x % 64);
        }
    }
    Mask write() const
    {
        Mask out(size_t(w) * size_t(h));
        for (int y = 0; y < h; ++y) {
            const uint64_t* a = row(y); uint8_t* o = out.data() + y * w; int x = 0;
            for (; x + 8 <= w; x += 8) {                         // eight bits to eight bytes
                const uint64_t b = (a[x / 64] >> (x % 64) & 0xff) * 0x0101010101010101ull & 0x8040201008040201ull;
                const uint64_t bytes = (b + 0x7f7f7f7f7f7f7f7full | b) >> 7 & 0x0101010101010101ull; std::memcpy(o + x, &bytes, 8);
            }
            for (; x < w; ++x) o[x] = a[x / 64] >> (x % 64) & 1;
        }
        return out;
    }
    void trim() { for (int y = 0; y < h; ++y) { uint64_t* a = row(y); if (w % 64) a[w / 64] &= (uint64_t(1) << w % 64) - 1; for (int i = (w + 63) / 64; i < words; ++i) a[i] = 0; } }
};

inline void growBits(Bits& b, int r)                                // square of 2r+1; b has room for 2r
{
    const int full = 2 * r + 1, rows = b.h + 2 * r;
    for (int y = 0; y < b.h; ++y) {
        uint64_t* a = b.row(y);
        for (int have = 1; have < full;) {                           // every point covers itself and what follows
            const int s = std::min(have, full - have), q = s / 64, n = s % 64;
            for (int i = b.words - 1; i >= q; --i) a[i] |= a[i - q] << n | (n && i > q ? a[i - q - 1] >> (64 - n) : 0);
            have += s;
        }
        const int q = r / 64, n = r % 64;
        for (int i = 0; i < b.words; ++i) a[i] = i + q < b.words ? a[i + q] >> n | (n && i + q + 1 < b.words ? a[i + q + 1] << (64 - n) : 0) : 0;
    }
    for (int have = 1; have < full;) {
        const int s = std::min(have, full - have);
        for (int y = rows - 1; y >= s; --y) { uint64_t* a = b.row(y); const uint64_t* c = b.row(y - s); for (int i = 0; i < b.words; ++i) a[i] |= c[i]; }
        have += s;
    }
    if (r) std::memmove(b.row(0), b.row(r), size_t(b.h) * size_t(b.words) * 8);
    b.trim();
}

inline Mask grow(const Mask& in, int w, int h, int r) { Bits b(w, h, 2 * r); b.read(in); growBits(b, r); return b.write(); }

inline void growCrossBits(Bits& b, int steps)                       // up, down, left, right, `steps` times
{
    std::vector<uint64_t> above(size_t(b.words)), old(size_t(b.words));
    for (int s = 0; s < steps; ++s) {
        std::fill(above.begin(), above.end(), 0);
        for (int y = 0; y < b.h; ++y) {
            uint64_t* a = b.row(y); const uint64_t* below = y + 1 < b.h ? b.row(y + 1) : nullptr; std::memcpy(old.data(), a, old.size() * 8);
            for (int i = 0; i < b.words; ++i) {
                const uint64_t v = old[size_t(i)];
                a[i] = v | v << 1 | (i ? old[size_t(i - 1)] >> 63 : 0) | v >> 1 | (i + 1 < b.words ? old[size_t(i + 1)] << 63 : 0) | above[size_t(i)] | (below ? below[i] : 0);
            }
            above.swap(old);
        }
        b.trim();
    }
}

inline Mask growCross(const Mask& in, int w, int h, int steps) { Bits b(w, h); b.read(in); growCrossBits(b, steps); return b.write(); }

inline Bits openBits(const Bits& in, bool square)                   // thin things vanish
{
    Bits e(in.w, in.h, 2);
    auto across = [&](int y, int i) { const uint64_t* a = in.row(y); return a[i] & (a[i] << 1 | (i ? a[i - 1] >> 63 : 0)) & (a[i] >> 1 | (i + 1 < in.words ? a[i + 1] << 63 : 0)); };
    for (int y = 1; y < in.h - 1; ++y) for (int i = 0; i < std::min(in.words, e.words); ++i)
        e.row(y)[i] = across(y, i) & (square ? across(y - 1, i) & across(y + 1, i) : in.row(y - 1)[i] & in.row(y + 1)[i]);
    if (square) growBits(e, 1); else growCrossBits(e, 1);
    return e;
}

inline Mask open(const Mask& in, int w, int h, bool square) { Bits b(w, h); b.read(in); return openBits(b, square).write(); }

struct Pieces { std::vector<int> id, size; };                       // connected pieces, 0 = nothing
inline Pieces pieces(const Mask& in, int w, int h)
{
    struct Run { int y, a, b, up; };                                // points a..b-1 of a row
    Bits bits(w, h); bits.read(in); std::vector<Run> runs; std::vector<int> begin(size_t(h) + 1, 0);
    for (int y = 0; y < h; ++y) {
        begin[size_t(y)] = int(runs.size()); const uint64_t* row = bits.row(y);
        // The next point from x on that is set (or not); the row ends with empty bits.
        auto next = [&](int x, bool set) {
            for (int i = x / 64; i < bits.words; ++i) {
                uint64_t v = set ? row[i] : ~row[i]; if (i == x / 64) v &= ~uint64_t(0) << (x % 64);
                if (v) return std::min(w, i * 64 + std::countr_zero(v));
            }
            return w;
        };
        for (int x = next(0, true); x < w;) { const int e = next(x, false); runs.push_back({ y, x, e, int(runs.size()) }); x = e < w ? next(e, true) : w; }
    }
    begin[size_t(h)] = int(runs.size());
    auto root = [&](int i) { while (runs[size_t(i)].up != i) i = runs[size_t(i)].up = runs[size_t(runs[size_t(i)].up)].up; return i; };
    for (int y = 1; y < h; ++y) for (int i = begin[size_t(y - 1)], j = begin[size_t(y)]; i < begin[size_t(y)] && j < begin[size_t(y + 1)];) {
        const Run p = runs[size_t(i)], q = runs[size_t(j)];
        if (p.a < q.b && q.a < p.b) { const int a = root(i), b = root(j); if (a != b) runs[size_t(std::max(a, b))].up = std::min(a, b); }
        if (p.b < q.b) ++i; else ++j;
    }
    // Numbered by their first point. A root is the first run of its piece.
    Pieces r; r.id.assign(in.size(), 0); r.size.push_back(0); std::vector<int> number(runs.size(), 0);
    for (int i = 0; i < int(runs.size()); ++i) {
        const int o = root(i); if (o == i) { number[size_t(i)] = int(r.size.size()); r.size.push_back(0); }
        const Run& q = runs[size_t(i)]; const int c = number[size_t(o)]; r.size[size_t(c)] += q.b - q.a; std::fill(r.id.begin() + q.y * w + q.a, r.id.begin() + q.y * w + q.b, c);
    }
    return r;
}

inline Mask reach(const Mask& seed, const Mask& where, int w, int h)       // everything connected to a seed
{
    Mask m(seed.size()); for (size_t i = 0; i < m.size(); ++i) m[i] = seed[i] | where[i];
    const auto p = pieces(m, w, h); Mask hit(p.size.size());
    for (size_t i = 0; i < m.size(); ++i) if (seed[i]) hit[size_t(p.id[i])] = 1;
    hit[0] = 0; for (size_t i = 0; i < m.size(); ++i) m[i] = hit[size_t(p.id[i])];
    return m;
}

inline void box(const Plane& in, Plane& out, int w, int h, int r)          // mean of (2r+1)^2, edges repeated
{
    static thread_local Plane mid, sum; mid.resize(in.size()); out.resize(in.size()); sum.assign(size_t(w), 0);
    const float k = 1.0f / float((2 * r + 1) * (2 * r + 1)); int y = 0;
    for (; y + 4 <= h; y += 4) {                                    // four rows side by side
        const float* a = in.data() + y * w; float* m = mid.data() + y * w;
        auto column = [&](int x) { return _mm_setr_ps(a[x], a[w + x], a[2 * w + x], a[3 * w + x]); };
        __m128 s = _mm_mul_ps(column(0), _mm_set1_ps(float(r)));
        for (int x = 0; x <= r; ++x) s = _mm_add_ps(s, column(std::min(x, w - 1)));
        for (int x = 0; x < w; ++x) {
            alignas(16) float v[4]; _mm_store_ps(v, s); m[x] = v[0]; m[w + x] = v[1]; m[2 * w + x] = v[2]; m[3 * w + x] = v[3];
            s = _mm_add_ps(s, _mm_sub_ps(column(std::min(x + r + 1, w - 1)), column(std::max(x - r, 0))));
        }
    }
    for (; y < h; ++y) {
        const float* a = in.data() + y * w; float* m = mid.data() + y * w; float s = a[0] * float(r);
        for (int x = 0; x <= r; ++x) s += a[std::min(x, w - 1)];
        for (int x = 0; x < w; ++x) { m[x] = s; s += a[std::min(x + r + 1, w - 1)] - a[std::max(x - r, 0)]; }
    }
    for (int i = -r; i <= r; ++i) { const float* a = mid.data() + std::clamp(i, 0, h - 1) * w; for (int x = 0; x < w; ++x) sum[size_t(x)] += a[x]; }
    const __m128 zero = _mm_setzero_ps(), share = _mm_set1_ps(k);
    for (y = 0; y < h; ++y) {
        float *o = out.data() + y * w, *s = sum.data(); const float *add = mid.data() + std::min(y + r + 1, h - 1) * w, *sub = mid.data() + std::max(y - r, 0) * w; int x = 0;
        for (; x + 4 <= w; x += 4) { const __m128 v = _mm_loadu_ps(s + x); _mm_storeu_ps(o + x, _mm_mul_ps(_mm_max_ps(v, zero), share)); _mm_storeu_ps(s + x, _mm_add_ps(v, _mm_sub_ps(_mm_loadu_ps(add + x), _mm_loadu_ps(sub + x)))); }
        for (; x < w; ++x) { o[x] = std::max(s[x], 0.f) * k; s[x] += add[x] - sub[x]; }
    }
}

inline void difference(const Plane& a, const Plane& b, Plane& out)
{
    out.resize(a.size()); size_t i = 0; const __m128 sign = _mm_set1_ps(-0.f);
    for (; i + 4 <= a.size(); i += 4) _mm_storeu_ps(&out[i], _mm_andnot_ps(sign, _mm_sub_ps(_mm_loadu_ps(&a[i]), _mm_loadu_ps(&b[i]))));
    for (; i < a.size(); ++i) out[i] = std::fabs(a[i] - b[i]);
}

inline void widen(Plane& low, Plane& high, const Plane& p)          // the lowest and the highest of all planes given
{
    size_t i = 0;
    for (; i + 4 <= p.size(); i += 4) { const __m128 v = _mm_loadu_ps(&p[i]); _mm_storeu_ps(&low[i], _mm_min_ps(_mm_loadu_ps(&low[i]), v)); _mm_storeu_ps(&high[i], _mm_max_ps(_mm_loadu_ps(&high[i]), v)); }
    for (; i < p.size(); ++i) { low[i] = std::min(low[i], p[i]); high[i] = std::max(high[i], p[i]); }
}

// Where the (2r+1)^2 points around differ by more than `limit`. Nothing within r of the edge.
inline Mask uneven(const Plane& p, int w, int h, int r, float limit)
{
    Plane low(p.size()), high(p.size()); Mask out(p.size(), 0);
    for (int y = 0; y < h; ++y) {
        const float* a = p.data() + y * w; float *l = low.data() + y * w, *g = high.data() + y * w; int x = r;
        for (; x + 4 <= w - r; x += 4) { __m128 u = _mm_loadu_ps(a + x - r), v = u; for (int q = 1 - r; q <= r; ++q) { const __m128 b = _mm_loadu_ps(a + x + q); u = _mm_min_ps(u, b); v = _mm_max_ps(v, b); } _mm_storeu_ps(l + x, u); _mm_storeu_ps(g + x, v); }
        for (; x < w - r; ++x) { l[x] = *std::min_element(a + x - r, a + x + r + 1); g[x] = *std::max_element(a + x - r, a + x + r + 1); }
    }
    for (int y = r; y < h - r; ++y) {
        const float *l = low.data() + (y - r) * w, *g = high.data() + (y - r) * w; uint8_t* o = out.data() + y * w; int x = r;
        for (; x + 4 <= w - r; x += 4) {
            __m128 u = _mm_loadu_ps(l + x), v = _mm_loadu_ps(g + x);
            for (int q = 1; q <= 2 * r; ++q) { u = _mm_min_ps(u, _mm_loadu_ps(l + q * w + x)); v = _mm_max_ps(v, _mm_loadu_ps(g + q * w + x)); }
            const int over = _mm_movemask_ps(_mm_cmpgt_ps(_mm_sub_ps(v, u), _mm_set1_ps(limit)));
            for (int i = 0; i < 4; ++i) o[x + i] = over >> i & 1;
        }
        for (; x < w - r; ++x) { float u = l[x], v = g[x]; for (int q = 1; q <= 2 * r; ++q) { u = std::min(u, l[q * w + x]); v = std::max(v, g[q * w + x]); } o[x] = v - u > limit; }
    }
    return out;
}

// a looked up at p + (dy, dx)
inline void moved(const Plane& in, Plane& out, int w, int h, float dy, float dx)
{
    out.resize(in.size()); const int y0 = int(std::floor(dy)), x0 = int(std::floor(dx)); const float fy = dy - float(y0), fx = dx - float(x0);
    const __m128 gy = _mm_set1_ps(1 - fy), hy = _mm_set1_ps(fy), gx = _mm_set1_ps(1 - fx), hx = _mm_set1_ps(fx);
    for (int y = 0; y < h; ++y) {
        const float *a = in.data() + std::clamp(y + y0, 0, h - 1) * w, *b = in.data() + std::clamp(y + y0 + 1, 0, h - 1) * w; float* o = out.data() + y * w;
        auto one = [&](int x) { const int p = std::clamp(x + x0, 0, w - 1), q = std::clamp(x + x0 + 1, 0, w - 1); o[x] = (1 - fy) * ((1 - fx) * a[p] + fx * a[q]) + fy * ((1 - fx) * b[p] + fx * b[q]); };
        const int first = std::clamp(-x0, 0, w), last = std::clamp(w - 1 - x0, first, w); int x = 0;       // between them nothing lies outside
        for (; x < first; ++x) one(x);
        for (; x + 4 <= last; x += 4) {
            const float *p = a + x + x0, *q = b + x + x0;
            const __m128 u = _mm_add_ps(_mm_mul_ps(gx, _mm_loadu_ps(p)), _mm_mul_ps(hx, _mm_loadu_ps(p + 1))), v = _mm_add_ps(_mm_mul_ps(gx, _mm_loadu_ps(q)), _mm_mul_ps(hx, _mm_loadu_ps(q + 1)));
            _mm_storeu_ps(o + x, _mm_add_ps(_mm_mul_ps(gy, u), _mm_mul_ps(hy, v)));
        }
        for (; x < w; ++x) one(x);
    }
}

} // namespace veyra::pipeline::areafg
