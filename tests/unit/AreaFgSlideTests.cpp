// SPDX-License-Identifier: GPL-3.0-only
// Pans of a drawn ground, and what only looks like one: is every picture of them new everywhere?
#include "../../src/pipeline/AreaFgSlide.h"
#include <complex>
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

// A drawing larger than the picture: patches of even brightness and lines.
struct Ground {
    static constexpr int kW = 1400, kH = 1000; Plane d = Plane(size_t(kW * kH), 90.f);
    explicit Ground(unsigned seed)
    {
        std::mt19937 random(seed);
        for (int i = 0; i < 1500; ++i) {
            const int x = int(random() % kW), y = int(random() % kH), w = i % 3 ? 4 + int(random() % 60) : 2, h = i % 3 == 1 ? 2 : 4 + int(random() % 60); const float v = float(20 + random() % 200);
            for (int q = y; q < std::min(kH, y + h); ++q) for (int p = x; p < std::min(kW, x + w); ++p) d[size_t(q * kW + p)] = v;
        }
        Plane soft; box(d, soft, kW, kH, 1); d = std::move(soft);
    }
    Plane seen(float y, float x) const                              // with its corner at (y, x)
    {
        Plane p(size_t(kSlideW * kSlideH)); const int y0 = int(std::floor(y)), x0 = int(std::floor(x)); const float fy = y - float(y0), fx = x - float(x0);
        for (int q = 0; q < kSlideH; ++q) for (int r = 0; r < kSlideW; ++r) { const float* a = &d[size_t((q + y0) * kW + r + x0)]; p[size_t(q * kSlideW + r)] = (1 - fy) * ((1 - fx) * a[0] + fx * a[1]) + fy * ((1 - fx) * a[kW] + fx * a[kW + 1]); }
        return p;
    }
};

static void put(Plane& to, const Plane& from, int y0, int x0, int h, int w) { for (int y = y0; y < y0 + h; ++y) for (int x = x0; x < x0 + w; ++x) to[size_t(y * kSlideW + x)] = from[size_t(y * kSlideW + x)]; }

static std::vector<SlideStep> film(int n, const std::function<Plane(int)>& picture)
{
    std::vector<SlideStep> steps; SlidePicture last(picture(0));
    for (int i = 1; i < n; ++i) { SlidePicture now(picture(i)); steps.push_back(slideStep(last, now)); last = std::move(now); }
    return steps;
}

// In how many of its steps the film slides as a whole, looking four steps back and four ahead.
static int whole(const std::vector<SlideStep>& s)
{
    int n = 0; bool before = false;
    for (int k = 0; k < int(s.size()); ++k) {
        int a = k, b = k; while (a > std::max(0, k - 4) && s[size_t(a - 1)].known) --a; while (b < k + 4 && b + 1 < int(s.size()) && s[size_t(b)].known && s[size_t(b + 1)].known) ++b;
        before = slidesAsAWhole(std::span(s).subspan(size_t(a), size_t(b - a + 1)), size_t(k - a), before); n += before;
    }
    return n;
}

int main()
{
    {   // the transform against its definition, there and back
        std::mt19937 random(3); const int n = 32, m = 7; Waves f{ std::vector<float>(size_t(n * m)), std::vector<float>(size_t(n * m)) };
        for (auto& v : f.re) v = float(random() % 100); for (auto& v : f.im) v = float(random() % 100);
        Waves g = f; turn(g, n, m, false); float off = 0;
        for (int k = 0; k < n; ++k) for (int c = 0; c < m; ++c) {
            std::complex<double> sum; for (int i = 0; i < n; ++i) sum += std::complex<double>(f.re[size_t(i * m + c)], f.im[size_t(i * m + c)]) * std::polar(1., -2 * 3.14159265358979 * i * k / n);
            off = std::max(off, float(std::abs(sum - std::complex<double>(g.re[size_t(k * m + c)], g.im[size_t(k * m + c)]))));
        }
        check(off < .05f, "transform"); turn(g, n, m, true); off = 0; for (size_t i = 0; i < f.re.size(); ++i) off = std::max({ off, std::fabs(g.re[i] / n - f.re[i]), std::fabs(g.im[i] / n - f.im[i]) });
        check(off < .01f, "transform back");
    }
    const Ground ground(7), other(8), third(9);
    for (const auto& [y, x] : { std::pair{ 2.f, 0.f }, { -3.25f, 0.f }, { 0.f, .5f }, { 0.f, -14.5f }, { 6.f, 9.f }, { 40.f, 0.f } }) {
        const auto s = film(12, [&](int i) { return ground.seen(450 - y * float(i), 450 - x * float(i)); }); const std::string name = std::to_string(y) + ", " + std::to_string(x);
        float off = 0; for (const auto& t : s) off = std::max(off, t.known ? std::hypot(t.y - y, t.x - x) : 99.f);
        check(off < .12f, "shift of " + name + " off by " + std::to_string(off)); check(whole(s) == 11, "pan by " + name + ": " + std::to_string(whole(s)) + " of 11");
    }
    auto pan = [&](float at) { return ground.seen(500 - 2 * at, 400); };
    // Light that flashes over the drawing, other lines of it in every second picture; they go with the camera.
    auto flash = [&](int i) {
        Plane p = pan(float(i)); if (i % 4 > 1) for (auto& v : p) v = std::min(255.f, v * 1.3f + 25);
        std::mt19937 random{ unsigned(i / 2) }; for (int l = 0; l < 4; ++l) { float x = float(random() % kSlideW); for (int v = 0; v < kSlideH + 40; ++v) { x += float(random() % 5) - 2; const int y = v - 40 + 2 * i; for (int q = 0; q < 2 && y >= 0 && y < kSlideH; ++q) p[size_t(y * kSlideW + std::clamp(int(x) + q, 0, kSlideW - 1))] = 255; } }
        return p;
    };
    {
        const auto s = film(20, flash); int known = 0, drawn = 0, follows = 0; for (const auto& t : s) { known += t.known; for (size_t i = 0; i < t.drawn.size(); ++i) { drawn += t.drawn[i]; follows += t.follows[i]; } }
        check(whole(s) == 19, "lightning over a pan: " + std::to_string(whole(s)) + " of 19, shift known " + std::to_string(known) + ", " + std::to_string(100 * follows / std::max(drawn, 1)) + "% follow");
    }
    check(whole(film(20, [&](int i) { return pan(float(i > 8 ? i - 1 : i)); })) == 19, "one picture repeated");
    check(whole(film(20, [&](int i) { return pan(float(i > 8 ? i + 1 : i)); })) == 19, "one picture lost");
    check(whole(film(20, [&](int i) { return pan(float(i > 8 ? i + 2 : i)); })) == 19, "two pictures lost at once");
    check(whole(film(20, [&](int i) { return pan(float(i + (i > 8 ? 2 : 0) + (i > 10 ? 1 : 0))); })) == 19, "two lost, one more soon after");
    check(!whole(film(12, [&](int i) { return pan(float(i % 2 ? i / 2 * 9 + 2 : i / 2 * 9)); })), "steps of no common size");
    check(whole(film(20, [&](int i) { return pan(float(i > 6 && i < 11 ? i - 1 : i)); })) == 19, "one repeated, a later one lost");
    {
        const auto s = film(24, [&](int i) { return i < 12 ? pan(float(i)) : other.seen(500, 400 + 3 * float(i)); });
        check(!s[11].known && whole(s) == 22, "a cut between two pans: " + std::to_string(whole(s)));
    }
    {   // both with the same titles over them, which stand still
        const auto s = film(24, [&](int i) { Plane p = i < 12 ? pan(float(i)) : other.seen(500 - 2 * float(i), 400); put(p, third.seen(100, 100), 90, 130, 90, 220); return p; });
        check(!s[11].known, "a cut under titles that stay");
    }
    for (const int bar : { 12, 20, 24, 26, 34, 46, 48, 50 }) check(whole(film(20, [&](int i) { Plane p = pan(float(i)); for (int y = 0; y < kSlideH; ++y) if (y < bar || y >= kSlideH - bar) std::fill_n(p.begin() + y * kSlideW, kSlideW, 16.f); return p; })) == 19, "a pan between bars of " + std::to_string(bar));
    {
        const auto s = film(24, [&](int i) { return pan(float(std::min(i, 12))); }); const int n = whole(s);
        check(n >= 8 && n <= 13, "a pan that ends: " + std::to_string(n));
    }
    // What is no pan.
    check(!whole(film(20, [&](int) { return pan(0); })), "a picture that stands still");
    check(!whole(film(20, [&](int i) { return pan(float(i / 2)); })), "drawn anew in every second picture only");
    check(!whole(film(20, [&](int i) { return pan(i % 2 ? 3.f : 0.f); })), "a shaking picture");
    check(!whole(film(20, [&](int i) { return i % 2 ? pan(0) : other.seen(500, 400); })), "nothing in common");
    check(!whole(film(20, [&](int) { return Plane(size_t(kSlideW * kSlideH), 16.f); })), "an empty picture");
    for (const int hold : { 1, 2, 3, 50 }) {
        check(!whole(film(20, [&](int i) { Plane p = pan(float(i)); put(p, third.seen(100 + 31 * float(i / hold), 100), 70, 30, 120, 190); return p; })), "a small picture beside, every " + std::to_string(hold));
        check(!whole(film(20, [&](int i) { Plane p = pan(float(i)); put(p, third.seen(100 + float(i / hold), 100 + 2 * float(i / hold)), 60, 170, 210, 130); return p; })), "somebody the camera goes along with, every " + std::to_string(hold));
    }
    check(whole(film(20, [&](int i) { Plane p = pan(float(i)); put(p, third.seen(100, 100), 240, 180, 16, 120); return p; })) == 19, "a line of text over a pan");
    if (!failures) std::printf("area fg slide: all passed\n");
    return failures ? 1 : 0;
}
