// SPDX-License-Identifier: GPL-3.0-only
// The picture helpers of the area rules work on many points at once. Here against the plain way, point by point.
#include "../../src/pipeline/AreaFgMasks.h"
#include <cstdio>
#include <functional>
#include <random>
#include <string>

using namespace veyra::pipeline::areafg;

static int failures = 0;
static void check(bool ok, const std::string& label)
{
    if (!ok) { std::printf("FAIL %s\n", label.c_str()); ++failures; }
}

// Every point that has one for which `near` says yes.
static Mask spread(const Mask& in, int w, int h, int reach, const std::function<bool(int, int)>& close)
{
    Mask out(in.size(), 0);
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) for (int v = std::max(0, y - reach); v <= std::min(h - 1, y + reach); ++v) for (int u = std::max(0, x - reach); u <= std::min(w - 1, x + reach); ++u)
        if (in[size_t(v * w + u)] && close(v - y, u - x)) out[size_t(y * w + x)] = 1;
    return out;
}

static Mask thin(const Mask& in, int w, int h, bool square)
{
    Mask e(in.size(), 0);
    for (int y = 1; y < h - 1; ++y) for (int x = 1; x < w - 1; ++x) {
        bool all = true; for (int v = -1; v <= 1; ++v) for (int u = -1; u <= 1; ++u) if (square || !v || !u) all = all && in[size_t((y + v) * w + x + u)];
        e[size_t(y * w + x)] = all;
    }
    return spread(e, w, h, 1, [&](int v, int u) { return square || !v || !u; });
}

static Pieces fill(const Mask& in, int w, int h)
{
    Pieces r; r.id.assign(in.size(), 0); r.size.push_back(0); std::vector<int> stack;
    for (int i = 0; i < w * h; ++i) if (in[size_t(i)] && !r.id[size_t(i)]) {
        const int c = int(r.size.size()); int n = 0; stack.assign(1, i); r.id[size_t(i)] = c;
        while (!stack.empty()) {
            const int p = stack.back(), x = p % w; stack.pop_back(); ++n;
            auto go = [&](int q) { if (in[size_t(q)] && !r.id[size_t(q)]) { r.id[size_t(q)] = c; stack.push_back(q); } };
            if (x) go(p - 1); if (x < w - 1) go(p + 1); if (p >= w) go(p - w); if (p < w * (h - 1)) go(p + w);
        }
        r.size.push_back(n);
    }
    return r;
}

int main()
{
    std::mt19937 random(5);
    for (const auto [w, h] : { std::pair{ 80, 45 }, { 240, 135 }, { 64, 9 }, { 67, 13 }, { 131, 40 } }) for (const int share : { 1, 12, 45, 80, 100 }) {
        const std::string name = std::to_string(w) + "x" + std::to_string(h) + " " + std::to_string(share) + "%: ";
        Mask m(size_t(w * h)); for (auto& v : m) v = int(random() % 100) < share ? uint8_t(1 + random() % 255) : uint8_t(0);
        for (const int r : { 1, 2, 3, 6, 10, 20, 33 }) check(grow(m, w, h, r) == spread(m, w, h, r, [](int, int) { return true; }), name + "square " + std::to_string(r));
        for (const int r : { 0, 1, 2, 7 }) { auto plain = spread(m, w, h, r, [&](int v, int u) { return std::abs(v) + std::abs(u) <= r; }); check(growCross(m, w, h, r) == plain, name + "cross " + std::to_string(r)); }
        for (const bool square : { false, true }) check(open(m, w, h, square) == thin(m, w, h, square), name + "thin things");
        const auto a = pieces(m, w, h), b = fill(m, w, h); check(a.id == b.id && a.size == b.size, name + "pieces");

        Plane p(size_t(w * h)), o; for (auto& v : p) v = float(random() % 256) + float(random() % 4) / 4;
        for (const int r : { 1, 2 }) {
            box(p, o, w, h, r); float most = 0;
            for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) { double s = 0; for (int v = -r; v <= r; ++v) for (int u = -r; u <= r; ++u) s += p[size_t(std::clamp(y + v, 0, h - 1) * w + std::clamp(x + u, 0, w - 1))]; most = std::max(most, float(std::fabs(s / ((2 * r + 1) * (2 * r + 1)) - o[size_t(y * w + x)]))); }
            check(most < .01f, name + "mean " + std::to_string(most));
            Mask lines(p.size(), 0); for (int y = r; y < h - r; ++y) for (int x = r; x < w - r; ++x) { float low = 1e9f, high = -1e9f; for (int v = -r; v <= r; ++v) for (int u = -r; u <= r; ++u) { const float q = p[size_t((y + v) * w + x + u)]; low = std::min(low, q); high = std::max(high, q); } lines[size_t(y * w + x)] = high - low > 200; }
            check(uneven(p, w, h, r, 200) == lines, name + "lines");
        }
        for (const auto [dy, dx] : { std::pair{ .5f, 0.f }, { -3.25f, 7.75f }, { 0.f, -12.5f }, { 5.f, 100.f }, { -60.f, -200.f } }) {
            moved(p, o, w, h, dy, dx); const int y0 = int(std::floor(dy)), x0 = int(std::floor(dx)); const float fy = dy - float(y0), fx = dx - float(x0); bool same = true;
            auto at = [&](int y, int x) { return p[size_t(std::clamp(y, 0, h - 1) * w + std::clamp(x, 0, w - 1))]; };
            for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) same = same && o[size_t(y * w + x)] == (1 - fy) * ((1 - fx) * at(y + y0, x + x0) + fx * at(y + y0, x + x0 + 1)) + fy * ((1 - fx) * at(y + y0 + 1, x + x0) + fx * at(y + y0 + 1, x + x0 + 1));
            check(same, name + "moved by " + std::to_string(dy) + " " + std::to_string(dx));
        }
    }
    std::printf("%s\n", failures ? "FAILED" : "ALL PASSED");
    return failures ? 1 : 0;
}
