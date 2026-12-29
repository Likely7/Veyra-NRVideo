// SPDX-License-Identifier: GPL-3.0-only
// Does the picture slide as a whole, like in a pan? Found without the network, which knows areas and is lost where
// lightning, particles or a repeated picture disturb the movement: one shift for the whole picture by phase
// correlation, then how many parts of the picture follow it.
#pragma once

#include <array>
#include <span>

#include "AreaFgMasks.h"

namespace veyra::pipeline::areafg {

constexpr int kSlideW = 480, kSlideH = 270, kSlideTile = 24, kSlideTw = kSlideW / kSlideTile, kSlideTh = kSlideH / kSlideTile, kSlideTiles = kSlideTw * kSlideTh;

struct Waves { std::vector<float> re, im; };                        // rows x columns

// Along the first axis of n (a power of two) x m, all columns at once. Backwards without the factor 1/n.
inline void turn(Waves& f, int n, int m, bool back)
{
    for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit;
        if (i < j) { std::swap_ranges(f.re.begin() + i * m, f.re.begin() + (i + 1) * m, f.re.begin() + j * m); std::swap_ranges(f.im.begin() + i * m, f.im.begin() + (i + 1) * m, f.im.begin() + j * m); }
    }
    for (int half = 1; half < n; half *= 2) for (int k = 0; k < half; ++k) {
        const double angle = (back ? 1 : -1) * 3.14159265358979323846 * k / half; const __m128 c = _mm_set1_ps(float(std::cos(angle))), s = _mm_set1_ps(float(std::sin(angle)));
        const float cc = float(std::cos(angle)), ss = float(std::sin(angle));
        for (int i = k; i < n; i += 2 * half) {
            float *ar = f.re.data() + i * m, *ai = f.im.data() + i * m, *br = ar + half * m, *bi = ai + half * m; int x = 0;
            for (; x + 4 <= m; x += 4) {
                const __m128 r = _mm_loadu_ps(br + x), q = _mm_loadu_ps(bi + x), u = _mm_loadu_ps(ar + x), v = _mm_loadu_ps(ai + x);
                const __m128 tr = _mm_sub_ps(_mm_mul_ps(r, c), _mm_mul_ps(q, s)), ti = _mm_add_ps(_mm_mul_ps(r, s), _mm_mul_ps(q, c));
                _mm_storeu_ps(br + x, _mm_sub_ps(u, tr)); _mm_storeu_ps(bi + x, _mm_sub_ps(v, ti)); _mm_storeu_ps(ar + x, _mm_add_ps(u, tr)); _mm_storeu_ps(ai + x, _mm_add_ps(v, ti));
            }
            for (; x < m; ++x) { const float tr = br[x] * cc - bi[x] * ss, ti = br[x] * ss + bi[x] * cc; br[x] = ar[x] - tr; bi[x] = ai[x] - ti; ar[x] += tr; ai[x] += ti; }
        }
    }
}

inline void flip(const std::vector<float>& in, std::vector<float>& out, int h, int w) { out.resize(in.size()); for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) out[size_t(x * h + y)] = in[size_t(y * w + x)]; }

// What one picture needs to be compared with the next one.
struct SlidePicture {
    static constexpr int kW = 256, kH = 128, kHalfW = kW / 2 + 1;
    Waves waves;                                                    // kH x kHalfW
    Plane lines; std::array<float, size_t(kSlideTiles)> energy{};   // without the slow changes; the squares per tile

    explicit SlidePicture(const Plane& gray = {})
    {
        if (gray.size() != size_t(kSlideW * kSlideH)) return;
        // 240 x 128 points of half the size, faded out to the edges.
        static const auto fade = [] { std::array<std::vector<float>, 2> f; for (int a = 0; a < 2; ++a) { const int n = a ? 240 : kH; for (int i = 0; i < n; ++i) f[size_t(a)].push_back(float(.5 - .5 * std::cos(2 * 3.14159265358979323846 * i / (n - 1)))); } return f; }();
        waves.re.assign(size_t(kW * kH), 0.f); waves.im.assign(size_t(kW * kH), 0.f); double sum = 0;      // kW x kH: across first
        for (int y = 0; y < kH; ++y) for (int x = 0; x < 240; ++x) { const float* p = gray.data() + (2 * (y + 3)) * kSlideW + 2 * x; const float v = .25f * (p[0] + p[1] + p[kSlideW] + p[kSlideW + 1]); waves.re[size_t((x + 8) * kH + y)] = v; sum += v; }
        const float mean = float(sum / (240 * kH));
        for (int x = 0; x < 240; ++x) for (int y = 0; y < kH; ++y) { float& v = waves.re[size_t((x + 8) * kH + y)]; v = (v - mean) * fade[0][size_t(y)] * fade[1][size_t(x)]; }
        turn(waves, kW, kH, false);
        waves.re.resize(size_t(kHalfW * kH)); waves.im.resize(size_t(kHalfW * kH)); Waves w; flip(waves.re, w.re, kHalfW, kH); flip(waves.im, w.im, kHalfW, kH); waves = std::move(w);
        turn(waves, kH, kHalfW, false);
        box(gray, lines, kSlideW, kSlideH, 4); for (size_t i = 0; i < gray.size(); ++i) lines[i] = gray[i] - lines[i];
        energy = tiles(lines, lines);
    }
    static std::array<float, size_t(kSlideTiles)> tiles(const Plane& a, const Plane& b)
    {
        std::array<float, size_t(kSlideTiles)> r{};
        for (int y = 0; y < kSlideTh * kSlideTile; ++y) for (int t = 0; t < kSlideTw; ++t) {
            const float *p = a.data() + y * kSlideW + t * kSlideTile, *q = b.data() + y * kSlideW + t * kSlideTile; __m128 s = _mm_setzero_ps();
            for (int x = 0; x < kSlideTile; x += 4) s = _mm_add_ps(s, _mm_mul_ps(_mm_loadu_ps(p + x), _mm_loadu_ps(q + x)));
            alignas(16) float v[4]; _mm_store_ps(v, s); r[size_t(y / kSlideTile * kSlideTw + t)] += v[0] + v[1] + v[2] + v[3];
        }
        return r;
    }
};

// From one picture to the next.
struct SlideStep {
    bool known = false; float y = 0, x = 0;                         // one shift explains them, in points of 480x270
    std::array<bool, size_t(kSlideTiles)> drawn{}, follows{}, stands{};     // there is something to see; it goes with the shift; it stands still instead
    float size() const { return std::hypot(y, x); }
    bool still() const { return known && size() < .2f; }
};

inline SlideStep slideStep(const SlidePicture& a, const SlidePicture& b)
{
    constexpr int W = SlidePicture::kW, H = SlidePicture::kH, C = SlidePicture::kHalfW;
    SlideStep r; if (a.lines.empty() || b.lines.empty()) return r;
    Waves w{ std::vector<float>(size_t(H * C)), std::vector<float>(size_t(H * C)) };
    for (size_t i = 0; i < w.re.size(); ++i) {
        const float re = b.waves.re[i] * a.waves.re[i] + b.waves.im[i] * a.waves.im[i], im = b.waves.im[i] * a.waves.re[i] - b.waves.re[i] * a.waves.im[i];
        const float k = 1 / (std::sqrt(re * re + im * im) + 50); w.re[i] = re * k; w.im[i] = im * k;
    }
    turn(w, H, C, true); Waves f; flip(w.re, f.re, H, C); flip(w.im, f.im, H, C);
    f.re.resize(size_t(W * H)); f.im.resize(size_t(W * H));
    for (int x = C; x < W; ++x) for (int y = 0; y < H; ++y) { f.re[size_t(x * H + y)] = f.re[size_t((W - x) * H + y)]; f.im[size_t(x * H + y)] = -f.im[size_t((W - x) * H + y)]; }
    turn(f, W, H, true);
    auto at = [&](int y, int x) { return f.re[size_t(((x + W) % W) * H + (y + H) % H)] / float(W * H); };
    const int best = int(std::max_element(f.re.begin(), f.re.end()) - f.re.begin()), x0 = best / H, y0 = best % H;
    const float p = at(y0, x0), u = at(y0 - 1, x0), d = at(y0 + 1, x0), l = at(y0, x0 - 1), q = at(y0, x0 + 1); float next = 0;
    for (int x = 0; x < W; ++x) for (int y = 0; y < H; ++y) if (const int dx = (x - x0 + W + W / 2) % W - W / 2, dy = (y - y0 + H + H / 2) % H - H / 2; std::abs(dx) > 4 || std::abs(dy) > 4) next = std::max(next, at(y, x));
    const float peak = p + std::max(u, d) + std::max(l, q);
    if (peak < .25f || peak < 4 * next) return r;
    auto top = [&](float s, float t) { const float c = s + t - 2 * p; return c < 0 ? .5f * (s - t) / c : 0.f; };
    r.known = true; r.y = 2 * (float(y0 > H / 2 ? y0 - H : y0) + top(u, d)); r.x = 2 * (float(x0 > W / 2 ? x0 - W : x0) + top(l, q));
    static thread_local Plane from;
    if (r.size() > .1f) for (int round = 0; round < 3; ++round) {   // finer; what does not fit counts little
        moved(a.lines, from, kSlideW, kSlideH, -r.y, -r.x); double yy = 1, yx = 0, xx = 1, yd = 0, xd = 0;
        for (int y = 16; y < kSlideH - 16; ++y) {
            const float *m = from.data() + y * kSlideW, *n = b.lines.data() + y * kSlideW; float s[5]{};
            for (int x = 16; x < kSlideW - 16; ++x) {
                const float gy = .5f * (m[x + kSlideW] - m[x - kSlideW]), gx = .5f * (m[x + 1] - m[x - 1]), e = m[x] - n[x], h = 1 / (1 + e * e / 36), k = h * h;
                s[0] += k * gy * gy; s[1] += k * gy * gx; s[2] += k * gx * gx; s[3] += k * gy * e; s[4] += k * gx * e;
            }
            yy += s[0]; yx += s[1]; xx += s[2]; yd += s[3]; xd += s[4];
        }
        const double det = yy * xx - yx * yx; if (det <= 0) break;
        r.y += float(std::clamp((xx * yd - yx * xd) / det, -1., 1.)); r.x += float(std::clamp((yy * xd - yx * yd) / det, -1., 1.));
    }
    if (r.still()) {                                                // a repeated picture, or a cut under titles that stay
        const auto same = SlidePicture::tiles(a.lines, b.lines); int n = 0, s = 0;
        for (size_t t = 0; t < size_t(kSlideTiles); ++t) if (const float e = std::sqrt(a.energy[t] * b.energy[t]); std::max(a.energy[t], b.energy[t]) > 4 * kSlideTile * kSlideTile) { ++n; s += same[t] > .6f * e; }
        r.known = 2 * s >= n;
    }
    if (!r.known || r.size() <= .1f) return r;
    moved(a.lines, from, kSlideW, kSlideH, -r.y, -r.x);
    const auto ours = SlidePicture::tiles(from, from), both = SlidePicture::tiles(from, b.lines), stay = SlidePicture::tiles(a.lines, b.lines);
    for (size_t t = 0; t < size_t(kSlideTiles); ++t) {
        if (!(r.drawn[t] = std::min(a.energy[t], b.energy[t]) > 4 * kSlideTile * kSlideTile)) continue;
        const float with = both[t] / std::sqrt(ours[t] * b.energy[t] + 1), without = stay[t] / std::sqrt(a.energy[t] * b.energy[t] + 1);
        r.follows[t] = with > .5f && with > without + .01f; r.stands[t] = without > .6f && without > with + .05f;
    }
    return r;
}

// `steps`: connected ones around `now`. True when the whole picture slides at one steady pace in them and nothing
// large stays behind: a small picture beside sliding credits, or somebody the camera goes along with. A repeated picture
// or one or two lost ones in between are allowed. `before`: it did so in the step before `now`.
inline bool slidesAsAWhole(std::span<const SlideStep> steps, size_t now, bool before)
{
    std::vector<float> ys, xs;
    for (const auto& s : steps) { if (!s.known) return false; if (!s.still()) { ys.push_back(s.y); xs.push_back(s.x); } }
    if (now >= steps.size() || ys.size() < 4) return false;
    auto middle = [](std::vector<float>& v) { std::sort(v.begin(), v.end()); return .5f * (v[(v.size() - 1) / 2] + v[v.size() / 2]); };
    const float y = middle(ys), x = middle(xs), size = std::hypot(y, x), room = std::max(.2f, .35f * size);
    if (size < .3f) return false;
    size_t one = 0, still = 0, gaps = 0; bool last = false;
    for (const auto& s : steps) {
        const bool zero = s.still(), single = !zero && std::hypot(s.y - y, s.x - x) <= room;
        const auto lost = [&](float n) { return std::hypot(s.y - n * y, s.x - n * x) <= .75f * n * room; };
        const bool two = !zero && !single && !lost(2);
        if ((zero && last) || (two && !lost(3))) return false;
        one += single; still += zero; gaps += two; last = zero;
    }
    if (one < 4 || 4 * still > steps.size() || 4 * gaps > steps.size()) return false;
    Mask seen(size_t(kSlideTiles), 0), with(size_t(kSlideTiles), 0), behind(size_t(kSlideTiles), 0), stands(size_t(kSlideTiles), 0); int drawn = 0, follow = 0;
    for (size_t t = 0; t < size_t(kSlideTiles); ++t) {
        int n = 0, f = 0, s = 0; for (const auto& step : steps) { n += step.drawn[t]; f += step.follows[t]; s += step.stands[t]; }
        seen[t] = n > 0; with[t] = n && 10 * f >= 3 * n; stands[t] = n && 10 * s >= 3 * n;
    }
    // The edge of a black bar above or below stands still and says nothing about the picture between them.
    for (const bool below : { false, true }) {
        auto row = [&](int i) { return size_t((below ? kSlideTh - 1 - i : i) * kSlideTw); }; int r = 0;
        while (r < kSlideTh && std::none_of(&seen[row(r)], &seen[row(r)] + kSlideTw, [](uint8_t v) { return v != 0; })) ++r;
        for (int end = r + 2; r < end && r < kSlideTh / 3 && std::count(&stands[row(r)], &stands[row(r)] + kSlideTw, 1) >= kSlideTw / 2; ++r)     // two rows where it lies between them
            for (int c = 0; c < kSlideTw; ++c) seen[row(r) + size_t(c)] = with[row(r) + size_t(c)] = stands[row(r) + size_t(c)] = 0;
    }
    for (size_t t = 0; t < size_t(kSlideTiles); ++t) { drawn += seen[t]; follow += with[t]; behind[t] = seen[t] && !with[t]; }
    auto largest = [&](const Mask& m) {                             // connected, corners too
        const auto p = pieces(m, kSlideTw, kSlideTh); std::vector<int> group(p.size.size()); for (size_t i = 0; i < group.size(); ++i) group[i] = int(i);
        auto root = [&](int i) { while (group[size_t(i)] != i) i = group[size_t(i)]; return i; };
        for (int r = 0; r + 1 < kSlideTh; ++r) for (int c = 0; c < kSlideTw; ++c) for (const int n : { c - 1, c + 1 }) if (n >= 0 && n < kSlideTw) if (const int i = p.id[size_t(r * kSlideTw + c)], j = p.id[size_t((r + 1) * kSlideTw + n)]; i && j) group[size_t(root(i))] = root(j);
        std::vector<int> size2(group.size(), 0); int most = 0; for (size_t i = 1; i < group.size(); ++i) most = std::max(most, size2[size_t(root(int(i)))] += p.size[i]);
        return most;
    };
    if (drawn < 20) return false;
    const auto share = [&](int n) { return float(n) / float(drawn); };
    return share(follow) >= (before ? .65f : .75f) && share(largest(behind)) <= (before ? .24f : .18f) && share(largest(stands)) <= (before ? .13f : .1f);
}

} // namespace veyra::pipeline::areafg
