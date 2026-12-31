// SPDX-License-Identifier: GPL-3.0-only
// A picture that a recording lost in the middle of a pan: the nearer one of the two around it, moved by its share of the
// way. Subtitles, a logo or a player's bar stay where they are, and what they hid comes from the other picture. Nothing
// is mixed. Where too much moves in its own way there is no such picture. For pictures on the graphics card
// PictureRhythmStill.hlsl and PictureRhythmFill.hlsl do the same there.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

namespace veyra::source {

struct Shift {                                                      // how far everything goes, down and to the right
    float y = 0, x = 0;
    float size() const { return std::hypot(y, x); }
    Shift operator*(float k) const { return { y * k, x * k }; }
};

// Points between points, Catmull-Rom: of the four around it, `t` after the second one.
inline std::array<float, 4> weights(float t)
{
    const float a = t * t, b = a * t;
    return { -.5f * t + a - .5f * b, 1 - 2.5f * a + 1.5f * b, .5f * t + 2 * a - 1.5f * b, -.5f * a + .5f * b };
}

class PictureFill {
public:
    static constexpr int kWidth = 960, kHeight = 540, kPart = 16;   // of the brightness everything is judged by
    static constexpr uint8_t kBefore = 1, kAfter = 2;
    using Luma = std::vector<uint8_t>;

    // Of the parts with something in them: how many at most may move in their own way.
    static constexpr float kStrange = .15f;
    // How far all must go to tell apart what stands.
    static constexpr float kGoes = 1.2f;
    // Points inside of black bars that may be half of either.
    static int border(int width, int height) { return width < 2 * kWidth || height < 2 * kHeight ? 2 : 1; }
    // Whether another step went about as far as each of the lost ones.
    static bool alike(const Shift& way, const Shift& middle, int lost)
    {
        const Shift one = middle * (1.f / float(lost + 1)); return Shift{ way.y - one.y, way.x - one.x }.size() <= .35f * one.size();
    }

    // What stands still, for every point: in the picture before the lost ones (kBefore), in the one after them (kAfter).
    std::vector<uint8_t> stands;

    // Four pictures in a row, the lost ones between the second and the third, and the way of all from each to the next.
    // The first and the last one may be missing. `width` and `height` of the pictures. False: it would not look right.
    bool judge(const std::array<const Luma*, 4>& luma, const std::array<Shift, 3>& ways, int lost, int width, int height)
    {
        std::array<Plane, 4> gray; for (size_t i = 0; i < 4; ++i) if (luma[i] && luma[i]->size() == kSize) gray[i].assign(luma[i]->begin(), luma[i]->end());
        if (gray[1].empty() || gray[2].empty()) return false;
        const Frame frame = around(gray[1], gray[2], border(width, height));
        for (auto& g : gray) if (!g.empty()) widen(g, frame);
        Plane moved;
        const auto middle = still(gray[1], gray[2], ways[1], &moved);
        // What stands in only one of the two, a subtitle that has just come, shows between it and the one beyond.
        const auto with = [&](size_t a, size_t b, const Shift& way) {
            auto r = middle;
            if (!gray[a].empty() && !gray[b].empty() && alike(way, ways[1], lost)) {
                const auto more = still(gray[a], gray[b], way); for (size_t i = 0; i < kSize; ++i) r[i] |= more[i];
            }
            paint(r, frame, 0);
            spread(r, 4, true); spread(r, 4, false); spread(r, 3, true);    // without small gaps, and a little more
            return r;
        };
        stands = with(0, 1, ways[0]);
        const auto after = with(2, 3, ways[2]);
        for (size_t i = 0; i < kSize; ++i) stands[i] = uint8_t(stands[i] | after[i] << 1);
        paint(stands, frame, kBefore | kAfter);
        return strange(gray[1], gray[2], moved, ways[1], frame) <= kStrange;
    }

    // One component of a picture in main memory. `share` of the way from before to after.
    struct Part { const uint8_t* before; ptrdiff_t beforePitch; const uint8_t* after; ptrdiff_t afterPitch; uint8_t* out; ptrdiff_t outPitch; int step, width, height, depth, shift; };
    template <typename Sample> void move(const Part& p, const Shift& way, float share) const
    {
        const bool second = share > .5f;                            // the nearer one is the one after them
        const Source nearer(second ? p.after : p.before, second ? p.afterPitch : p.beforePitch, p, second ? way * (share - 1) : way * share, second ? kAfter : kBefore);
        const Source farther(second ? p.before : p.after, second ? p.beforePitch : p.afterPitch, p, second ? way * share : way * (share - 1), second ? kBefore : kAfter);
        std::vector<int> column; for (int x = 0; x < p.width; ++x) column.push_back(x * kWidth / p.width);
        std::vector<float> a(size_t(p.width)), b(size_t(p.width)), room;
        const float most = float((1 << p.depth) - 1);
        for (int y = 0; y < p.height; ++y) {
            nearer.template row<Sample>(y, a, room); bool ready = false;
            const uint8_t* here = &stands[size_t(y * kHeight / p.height * kWidth)];
            const uint8_t *from = line(nearer, p, y), *other = line(farther, p, y);
            const auto* plain = reinterpret_cast<const Sample*>(nearer.data + y * nearer.pitch);
            auto* out = reinterpret_cast<Sample*>(p.out + y * p.outPitch);
            for (int x = 0; x < p.width; ++x) {
                const auto use = [&](const uint8_t* l, const Source& s) { const int at = x + s.across; return l && at >= 0 && at < p.width && !(l[column[size_t(at)]] & s.bit); };
                Sample& to = out[x * p.step];
                float v;
                if (here[column[size_t(x)]] & nearer.bit) { to = plain[x * p.step]; continue; }
                if (use(from, nearer)) v = a[size_t(x)];
                else if (use(other, farther)) { if (!ready) { farther.template row<Sample>(y, b, room); ready = true; } v = b[size_t(x)]; }
                else { to = plain[x * p.step]; continue; }
                to = Sample(unsigned(std::clamp(v / float(1 << p.shift) + .5f, 0.f, most)) << p.shift);
            }
        }
    }

private:
    using Plane = std::vector<float>;
    static constexpr size_t kSize = size_t(kWidth * kHeight);

    // Black bars, or the page around a player's window: the lines from an edge on that are the same in both pictures, and
    // `more`: the next may be half of either, and a point of the picture, its colour too, must lie between. What moves is inside.
    struct Frame { int top = 0, bottom = kHeight, left = 0, right = kWidth; };
    static Frame around(const Plane& a, const Plane& b, int more)
    {
        std::vector<char> row(static_cast<size_t>(kHeight), 1), column(static_cast<size_t>(kWidth), 1);
        for (int y = 0; y < kHeight; ++y) for (int x = 0; x < kWidth; ++x) if (const size_t i = size_t(y * kWidth + x); std::abs(a[i] - b[i]) > 3) row[size_t(y)] = column[size_t(x)] = 0;
        const auto count = [more](const auto& from, const auto& to) { const int n = int(std::find(from, to, 0) - from); return n ? n + more : 0; };
        const Frame r{ count(row.begin(), row.end()), kHeight - count(row.rbegin(), row.rend()), count(column.begin(), column.end()), kWidth - count(column.rbegin(), column.rend()) };
        return 2 * (r.bottom - r.top) > kHeight && 2 * (r.right - r.left) > kWidth ? r : Frame{};
    }
    static void paint(std::vector<uint8_t>& m, const Frame& f, uint8_t with)    // all around it
    {
        for (int y = 0; y < kHeight; ++y) for (int x = 0; x < kWidth; ++x) if (y < f.top || y >= f.bottom || x < f.left || x >= f.right) m[size_t(y * kWidth + x)] = with;
    }
    // The edge of what moves, repeated instead of what is around it.
    static void widen(Plane& p, const Frame& f)
    {
        for (int y = f.top; y < f.bottom; ++y) { float* line = p.data() + y * kWidth; std::fill(line, line + f.left, line[f.left]); std::fill(line + f.right, line + kWidth, line[f.right - 1]); }
        for (int y = 0; y < kHeight; ++y) if (y < f.top || y >= f.bottom) std::copy_n(p.begin() + (y < f.top ? f.top : f.bottom - 1) * kWidth, kWidth, p.begin() + y * kWidth);
    }

    // One of the two pictures, moved by `by`.
    struct Source {
        const uint8_t* data; ptrdiff_t pitch; int step, width, height, down, across, y0, x0; uint8_t bit; std::array<float, 4> wy, wx;
        Source(const uint8_t* d, ptrdiff_t n, const Part& p, const Shift& by, uint8_t b) : data(d), pitch(n), step(p.step), width(p.width), height(p.height),
            down(int(std::lround(-by.y))), across(int(std::lround(-by.x))), y0(int(std::floor(-by.y))), x0(int(std::floor(-by.x))), bit(b), wy(weights(-by.y - float(y0))), wx(weights(-by.x - float(x0))) {}
        template <typename Sample> void row(int y, std::vector<float>& out, std::vector<float>& room) const
        {
            const int pad = std::abs(x0) + 3;
            room.assign(size_t(width + 2 * pad), 0.f); float* mid = room.data() + pad;
            for (int k = 0; k < 4; ++k) {
                const auto* in = reinterpret_cast<const Sample*>(data + std::clamp(y + y0 + k - 1, 0, height - 1) * pitch); const float w = wy[size_t(k)];
                if (step == 1) for (int x = 0; x < width; ++x) mid[x] += w * float(in[x]);
                else for (int x = 0; x < width; ++x) mid[x] += w * float(in[x * step]);
            }
            for (int i = 1; i <= pad; ++i) { mid[-i] = mid[0]; mid[width - 1 + i] = mid[width - 1]; }
            const float *q = mid + x0, w0 = wx[0], w1 = wx[1], w2 = wx[2], w3 = wx[3];
            for (int x = 0; x < width; ++x) out[size_t(x)] = w0 * q[x - 1] + w1 * q[x] + w2 * q[x + 1] + w3 * q[x + 2];
        }
    };
    // What stands along the row a picture's row `y` comes from; null outside of it.
    const uint8_t* line(const Source& s, const Part& p, int y) const { const int at = y + s.down; return at < 0 || at >= p.height ? nullptr : &stands[size_t(at * kHeight / p.height * kWidth)]; }

    static Plane moved(const Plane& in, const Shift& by)
    {
        const Part p{ nullptr, 0, nullptr, 0, nullptr, 0, 1, kWidth, kHeight, 0, 0 };
        const Source s(reinterpret_cast<const uint8_t*>(in.data()), kWidth * ptrdiff_t(sizeof(float)), p, by, 0);
        Plane r(kSize); std::vector<float> row(static_cast<size_t>(kWidth)), room;
        for (int y = 0; y < kHeight; ++y) { s.row<float>(y, row, room); std::copy(row.begin(), row.end(), r.begin() + y * kWidth); }
        return r;
    }
    static Plane apart(const Plane& a, const Plane& b)
    {
        Plane r(kSize); const float *p = a.data(), *q = b.data(); float* o = r.data();
        for (size_t i = 0; i < kSize; ++i) o[i] = std::abs(p[i] - q[i]);
        return r;
    }
    static Plane mean(const Plane& in, int n)                        // of (2n+1) x (2n+1), edges repeated
    {
        Plane across(kSize), r(kSize); std::vector<float> sum(static_cast<size_t>(kWidth), 0.f); const float k = 1 / float((2 * n + 1) * (2 * n + 1));
        for (int y = 0; y < kHeight; ++y) {
            const float* a = in.data() + y * kWidth; float* m = across.data() + y * kWidth; float s = a[0] * float(n);
            for (int x = 0; x <= n; ++x) s += a[x];
            for (int x = 0; x < kWidth; ++x) { m[x] = s; s += a[std::min(x + n + 1, kWidth - 1)] - a[std::max(x - n, 0)]; }
        }
        for (int i = -n; i <= n; ++i) for (int x = 0; x < kWidth; ++x) sum[size_t(x)] += across[size_t(std::max(i, 0) * kWidth + x)];
        for (int y = 0; y < kHeight; ++y) {
            const float *add = across.data() + std::min(y + n + 1, kHeight - 1) * kWidth, *drop = across.data() + std::max(y - n, 0) * kWidth; float *o = r.data() + y * kWidth, *s = sum.data();
            for (int x = 0; x < kWidth; ++x) { o[x] = s[x] * k; s[x] += add[x] - drop[x]; }
        }
        return r;
    }
    // More of what is set, by n points on every side, or less of it.
    static void spread(std::vector<uint8_t>& m, int n, bool more)
    {
        const auto join = [more](uint8_t* to, const uint8_t* from, int count) { if (more) for (int i = 0; i < count; ++i) to[i] |= from[i]; else for (int i = 0; i < count; ++i) to[i] &= from[i]; };
        std::vector<uint8_t> in = m;
        for (int y = 0; y < kHeight; ++y) for (int d = 1; d <= n; ++d) {
            uint8_t* to = &m[size_t(y * kWidth)]; const uint8_t* from = &in[size_t(y * kWidth)];
            join(to + d, from, kWidth - d); join(to, from + d, kWidth - d);
        }
        in = m;
        for (int y = 0; y < kHeight; ++y) for (int d = 1; d <= n; ++d) {
            if (y >= d) join(&m[size_t(y * kWidth)], &in[size_t((y - d) * kWidth)], kWidth);
            if (y + d < kHeight) join(&m[size_t(y * kWidth)], &in[size_t((y + d) * kWidth)], kWidth);
        }
    }
    // What fits much better where it was than where all else went; close to it a little better is enough.
    static std::vector<uint8_t> still(const Plane& a, const Plane& b, const Shift& way, Plane* along = nullptr)
    {
        std::vector<uint8_t> r(kSize, uint8_t(0)), weak(kSize);
        auto there = apart(moved(a, way), b);
        if (way.size() >= kGoes) {
            const auto gone = mean(there, 2), back = mean(apart(moved(b, way * -1), a), 2), stay = mean(apart(a, b), 2);
            for (size_t i = 0; i < kSize; ++i) { const float e = std::min(gone[i], back[i]); r[i] = e > 6 && 4 * stay[i] < e; weak[i] = e > 6 && 1.4f * stay[i] < e; }
            auto close = r; spread(close, 10, true);
            for (size_t i = 0; i < kSize; ++i) r[i] |= close[i] & weak[i];
        }
        if (along) *along = std::move(there);
        return r;
    }
    // Of the parts with something in them: how many neither stand still nor go along.
    float strange(const Plane& a, const Plane& b, const Plane& along, const Shift& way, const Frame& frame) const
    {
        auto off = mean(along, 1); const auto stay = mean(apart(a, b), 1);
        for (size_t i = 0; i < kSize; ++i) off[i] = stands[i] ? 0 : std::min(off[i], stay[i]);
        const auto inside = [](float by, int from, int to) {
            const int m = int(std::ceil(std::abs(by) / kPart)), first = (from + kPart - 1) / kPart, last = to / kPart;
            return by > 0 ? std::pair{ first + m, last } : std::pair{ first, last - m };
        };
        const auto [top, bottom] = inside(way.y, frame.top, frame.bottom); const auto [left, right] = inside(way.x, frame.left, frame.right);
        int drawn = 0, wrong = 0;
        for (int y = top; y < bottom; ++y) for (int x = left; x < right; ++x) {
            float sum = 0, low[2]{ 255, 255 }, high[2]{ 0, 0 };
            for (int v = 0; v < kPart; ++v) for (int u = 0; u < kPart; ++u) {
                const size_t i = size_t((y * kPart + v) * kWidth + x * kPart + u); sum += off[i];
                low[0] = std::min(low[0], a[i]); high[0] = std::max(high[0], a[i]); low[1] = std::min(low[1], b[i]); high[1] = std::max(high[1], b[i]);
            }
            if (std::min(high[0] - low[0], high[1] - low[1]) > 16) { ++drawn; wrong += sum > 5.f * kPart * kPart; }
        }
        return drawn ? float(wrong) / float(drawn) : 1.f;
    }
};

} // namespace veyra::source
