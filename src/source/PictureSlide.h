// SPDX-License-Identifier: GPL-3.0-only
// By how much does the whole picture slide from one picture to the next, like in a pan? One shift for all of it, by
// phase correlation of the brightness, then finer by least squares. On the processor, a few milliseconds.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <utility>
#include <vector>

namespace veyra::source {

struct SlideWaves { std::vector<float> re, im; };                   // rows x columns

// A Fourier transform along the rows' axis of n (a power of two) x m, all columns at once. Backwards without 1/n.
inline void transform(SlideWaves& f, int n, int m, bool back)
{
    for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i >= j) continue;
        std::swap_ranges(f.re.begin() + i * m, f.re.begin() + (i + 1) * m, f.re.begin() + j * m);
        std::swap_ranges(f.im.begin() + i * m, f.im.begin() + (i + 1) * m, f.im.begin() + j * m);
    }
    for (int half = 1; half < n; half *= 2) for (int k = 0; k < half; ++k) {
        const double angle = (back ? 1 : -1) * std::numbers::pi * k / half;
        const float c = float(std::cos(angle)), s = float(std::sin(angle));
        for (int i = k; i < n; i += 2 * half) {
            float *ar = f.re.data() + i * m, *ai = f.im.data() + i * m, *br = ar + half * m, *bi = ai + half * m;
            for (int x = 0; x < m; ++x) {
                const float tr = br[x] * c - bi[x] * s, ti = br[x] * s + bi[x] * c;
                br[x] = ar[x] - tr; bi[x] = ai[x] - ti;
                ar[x] += tr; ai[x] += ti;
            }
        }
    }
}

inline std::vector<float> turned(const std::vector<float>& in, int h, int w)
{
    std::vector<float> out(in.size());
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) out[size_t(x * h + y)] = in[size_t(y * w + x)];
    return out;
}

// What one picture of 480x270 points, 0..255, needs to be compared with the next one.
struct SlidePicture {
    static constexpr int kWidth = 480, kHeight = 270;
    static constexpr int kW = 256, kH = 128, kHalfW = kW / 2 + 1, kUsed = 240;
    static constexpr int kTile = 24, kAcross = kWidth / kTile, kDown = kHeight / kTile;
    using Tiles = std::array<float, size_t(kAcross * kDown)>;

    SlideWaves waves;                                               // kH x kHalfW
    std::vector<float> lines;                                       // the picture without its slow changes
    Tiles energy{};                                                 // the squares of them per tile

    SlidePicture() = default;
    explicit SlidePicture(const std::vector<float>& gray) : lines(gray.size())
    {
        // The middle 480x256 points at half the size, faded out to the edges.
        waves.re.assign(size_t(kW * kH), 0.f); waves.im.assign(size_t(kW * kH), 0.f);
        double sum = 0;
        for (int y = 0; y < kH; ++y) for (int x = 0; x < kUsed; ++x) {
            const float* p = gray.data() + 2 * (y + 3) * kWidth + 2 * x;
            const float v = .25f * (p[0] + p[1] + p[kWidth] + p[kWidth + 1]);
            waves.re[size_t((x + 8) * kH + y)] = v; sum += v;
        }
        const float mean = float(sum / (kUsed * kH));
        const auto fade = [](int n) {
            std::vector<float> f; for (int i = 0; i < n; ++i) f.push_back(float(.5 - .5 * std::cos(2 * std::numbers::pi * i / (n - 1)))); return f;
        };
        static const auto across = fade(kUsed), down = fade(kH);
        for (int x = 0; x < kUsed; ++x) for (int y = 0; y < kH; ++y) {
            float& v = waves.re[size_t((x + 8) * kH + y)]; v = (v - mean) * across[size_t(x)] * down[size_t(y)];
        }
        transform(waves, kW, kH, false);
        waves.re.resize(size_t(kHalfW * kH)); waves.im.resize(size_t(kHalfW * kH));
        waves = { turned(waves.re, kHalfW, kH), turned(waves.im, kHalfW, kH) };
        transform(waves, kH, kHalfW, false);
        blur(gray, lines);
        for (size_t i = 0; i < gray.size(); ++i) lines[i] = gray[i] - lines[i];
        energy = products(lines, lines);
    }

    static Tiles products(const std::vector<float>& a, const std::vector<float>& b)
    {
        Tiles r{};
        for (int y = 0; y < kDown * kTile; ++y) for (int t = 0; t < kAcross; ++t) {
            const float *p = a.data() + y * kWidth + t * kTile, *q = b.data() + y * kWidth + t * kTile;
            float sum = 0; for (int x = 0; x < kTile; ++x) sum += p[x] * q[x];
            r[size_t(y / kTile * kAcross + t)] += sum;
        }
        return r;
    }

private:
    static void blur(const std::vector<float>& in, std::vector<float>& out)     // mean of 9x9, edges repeated
    {
        constexpr int w = kWidth, h = kHeight, r = 4;
        std::vector<float> across(in.size()), sum(size_t(w), 0.f);
        for (int y = 0; y < h; ++y) {
            const float* a = in.data() + y * w; float* m = across.data() + y * w; float s = a[0] * float(r);
            for (int x = 0; x <= r; ++x) s += a[x];
            for (int x = 0; x < w; ++x) { m[x] = s; s += a[std::min(x + r + 1, w - 1)] - a[std::max(x - r, 0)]; }
        }
        for (int i = -r; i <= r; ++i) for (int x = 0; x < w; ++x) sum[size_t(x)] += across[size_t(std::max(i, 0) * w + x)];
        for (int y = 0; y < h; ++y) {
            const float *add = across.data() + std::min(y + r + 1, h - 1) * w, *drop = across.data() + std::max(y - r, 0) * w;
            for (int x = 0; x < w; ++x) { out[size_t(y * w + x)] = sum[size_t(x)] / 81; sum[size_t(x)] += add[x] - drop[x]; }
        }
    }
};

struct Slide {
    bool known = false;                                             // one shift explains the two pictures
    float y = 0, x = 0;                                             // in points of 480x270
    float size() const { return std::hypot(y, x); }
};

inline Slide slide(const SlidePicture& a, const SlidePicture& b)
{
    constexpr int W = SlidePicture::kW, H = SlidePicture::kH, C = SlidePicture::kHalfW, w = SlidePicture::kWidth, h = SlidePicture::kHeight;
    Slide r;
    if (a.lines.empty() || b.lines.empty()) return r;
    SlideWaves f{ std::vector<float>(size_t(H * C)), std::vector<float>(size_t(H * C)) };
    for (size_t i = 0; i < f.re.size(); ++i) {
        const float re = b.waves.re[i] * a.waves.re[i] + b.waves.im[i] * a.waves.im[i];
        const float im = b.waves.im[i] * a.waves.re[i] - b.waves.re[i] * a.waves.im[i];
        const float k = 1 / (std::sqrt(re * re + im * im) + 50);
        f.re[i] = re * k; f.im[i] = im * k;
    }
    transform(f, H, C, true);
    f = { turned(f.re, H, C), turned(f.im, H, C) };
    f.re.resize(size_t(W * H)); f.im.resize(size_t(W * H));
    for (int x = C; x < W; ++x) for (int y = 0; y < H; ++y) {
        f.re[size_t(x * H + y)] = f.re[size_t((W - x) * H + y)]; f.im[size_t(x * H + y)] = -f.im[size_t((W - x) * H + y)];
    }
    transform(f, W, H, true);

    // One peak, clearly above everything that is not beside it.
    const auto at = [&](int y, int x) { return f.re[size_t(((x + W) % W) * H + (y + H) % H)] / float(W * H); };
    const int best = int(std::max_element(f.re.begin(), f.re.end()) - f.re.begin()), x0 = best / H, y0 = best % H;
    const float peak = at(y0, x0), up = at(y0 - 1, x0), down = at(y0 + 1, x0), left = at(y0, x0 - 1), right = at(y0, x0 + 1);
    float next = 0;
    for (int x = 0; x < W; ++x) for (int y = 0; y < H; ++y) {
        const int dx = (x - x0 + W + W / 2) % W - W / 2, dy = (y - y0 + H + H / 2) % H - H / 2;
        if (std::abs(dx) > 4 || std::abs(dy) > 4) next = std::max(next, at(y, x));
    }
    const float sum = peak + std::max(up, down) + std::max(left, right);
    if (sum < .25f || sum < 4 * next) return r;
    const auto between = [&](float s, float t) { const float c = s + t - 2 * peak; return c < 0 ? .5f * (s - t) / c : 0.f; };
    r.known = true;
    r.y = 2 * (float(y0 > H / 2 ? y0 - H : y0) + between(up, down));
    r.x = 2 * (float(x0 > W / 2 ? x0 - W : x0) + between(left, right));

    if (r.size() < .2f) {                                           // a repeated picture, or a cut under titles that stay
        const auto same = SlidePicture::products(a.lines, b.lines); int drawn = 0, stay = 0;
        for (size_t t = 0; t < same.size(); ++t) {
            if (std::max(a.energy[t], b.energy[t]) <= 4 * SlidePicture::kTile * SlidePicture::kTile) continue;
            ++drawn; stay += same[t] > .6f * std::sqrt(a.energy[t] * b.energy[t]);
        }
        r.known = 2 * stay >= drawn;
        return r;
    }
    std::vector<float> from(a.lines.size());
    for (int round = 0; round < 3; ++round) {                       // finer; what does not fit counts little
        const int down0 = int(std::floor(-r.y)), over0 = int(std::floor(-r.x));
        const float fy = -r.y - float(down0), fx = -r.x - float(over0);
        for (int y = 0; y < h; ++y) {
            const float *p = a.lines.data() + std::clamp(y + down0, 0, h - 1) * w, *q = a.lines.data() + std::clamp(y + down0 + 1, 0, h - 1) * w;
            for (int x = 0; x < w; ++x) {
                const int i = std::clamp(x + over0, 0, w - 1), j = std::clamp(x + over0 + 1, 0, w - 1);
                from[size_t(y * w + x)] = (1 - fy) * ((1 - fx) * p[i] + fx * p[j]) + fy * ((1 - fx) * q[i] + fx * q[j]);
            }
        }
        double yy = 1, yx = 0, xx = 1, yd = 0, xd = 0;
        for (int y = 16; y < h - 16; ++y) {
            const float *m = from.data() + y * w, *n = b.lines.data() + y * w; float s[5]{};
            for (int x = 16; x < w - 16; ++x) {
                const float gy = .5f * (m[x + w] - m[x - w]), gx = .5f * (m[x + 1] - m[x - 1]), e = m[x] - n[x];
                const float weight = 1 / (1 + e * e / 36), k = weight * weight;
                s[0] += k * gy * gy; s[1] += k * gy * gx; s[2] += k * gx * gx; s[3] += k * gy * e; s[4] += k * gx * e;
            }
            yy += s[0]; yx += s[1]; xx += s[2]; yd += s[3]; xd += s[4];
        }
        const double det = yy * xx - yx * yx;
        if (det <= 0) break;
        r.y += float(std::clamp((xx * yd - yx * xd) / det, -1., 1.)); r.x += float(std::clamp((yy * xd - yx * yd) / det, -1., 1.));
    }
    return r;
}

} // namespace veyra::source
