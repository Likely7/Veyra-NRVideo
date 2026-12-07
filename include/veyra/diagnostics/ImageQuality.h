// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Settings -> Compare with original -> Picture quality: the arithmetic behind
// the side-by-side picture numbers (ImageQualityCompare.h runs it on a worker
// thread). Header only, no Qt, so the unit test and the page share one copy.
// tools/measurement_harness/image_compare.py repeats every rule with NumPy and
// tests/unit/ImageQualityTests.cpp checks both against the same values.
//
// Conventions, as tools/measurement_harness/metrics.py:
// - Pictures are 8-bit RGB as captured from the screen (gamma coded, not linear).
// - Luma is BT.709 on the coded values, 0..255 ("levels").
// - SSIM is the usual Wang et al. 2004 form: 11x11 Gaussian window, sigma 1.5,
//   C1 = (0.01*255)^2, C2 = (0.03*255)^2, mean over the valid region.
//
// Everything here is a proxy. SSIM and PSNR say how alike two pictures are,
// not which one looks better; sharpness rises with over-sharpening too and the
// noise estimate counts fine texture as noise.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace veyra::diagnostics::image_quality {

// Interleaved RGB8, row-major, no row padding.
struct Image {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgb;
    bool empty() const { return width <= 0 || height <= 0 || rgb.size() != std::size_t(width) * std::size_t(height) * 3; }
};

// One channel, float storage (a 2560x1440 plane is 14 MiB), double accumulation.
struct Plane {
    int width = 0;
    int height = 0;
    std::vector<float> v;
    float at(int x, int y) const { return v[std::size_t(y) * std::size_t(width) + std::size_t(x)]; }
};

inline constexpr double kLumaR = 0.2126, kLumaG = 0.7152, kLumaB = 0.0722;
inline constexpr double kSsimC1 = 6.5025;   // (0.01 * 255)^2
inline constexpr double kSsimC2 = 58.5225;  // (0.03 * 255)^2
inline constexpr int kSsimWindow = 11;
inline constexpr double kSsimSigma = 1.5;
// Luma difference shown as full heat in the difference picture, in levels.
inline constexpr double kHeatFullScale = 32.0;
// A pixel counts as changed when its luma moved by more than this many levels.
inline constexpr double kChangedLevels = 3.0;

inline Plane luma(const Image& image) {
    Plane out{image.width, image.height, {}};
    if (image.empty()) return out;
    out.v.resize(std::size_t(image.width) * std::size_t(image.height));
    const auto* p = image.rgb.data();
    for (std::size_t i = 0; i < out.v.size(); ++i, p += 3)
        out.v[i] = float(kLumaR * p[0] + kLumaG * p[1] + kLumaB * p[2]);
    return out;
}

// Area (box) resampling: every output pixel is the coverage-weighted mean of the
// source pixels under it. Exact for integer downscales; used to bring the larger
// capture to the smaller one's size so the pair can be compared pixel for pixel.
namespace detail {
struct Tap { int index; double weight; };
inline std::vector<std::vector<Tap>> areaTaps(int from, int to) {
    std::vector<std::vector<Tap>> taps(std::size_t(std::max(0, to)));
    if (from <= 0 || to <= 0) return taps;
    const double scale = double(from) / double(to);
    for (int o = 0; o < to; ++o) {
        const double start = o * scale, end = (o + 1) * scale;
        int first = int(std::floor(start));
        const int last = std::min(from - 1, int(std::ceil(end)) - 1);
        double total = 0;
        for (int s = std::max(0, first); s <= last; ++s) {
            const double w = std::min(end, double(s + 1)) - std::max(start, double(s));
            if (w <= 1e-12) continue;
            taps[std::size_t(o)].push_back({s, w});
            total += w;
        }
        for (auto& tap : taps[std::size_t(o)]) tap.weight /= total;
    }
    return taps;
}
inline std::uint8_t clampByte(double value) {
    return std::uint8_t(std::clamp(std::lround(value), 0L, 255L));
}
}  // namespace detail

inline Image resizeArea(const Image& src, int width, int height) {
    if (src.empty() || width <= 0 || height <= 0) return {};
    if (width == src.width && height == src.height) return src;
    const auto xs = detail::areaTaps(src.width, width);
    const auto ys = detail::areaTaps(src.height, height);
    // Horizontal pass into doubles, then vertical.
    std::vector<double> rows(std::size_t(width) * std::size_t(src.height) * 3);
    for (int y = 0; y < src.height; ++y) {
        const auto* line = src.rgb.data() + std::size_t(y) * std::size_t(src.width) * 3;
        auto* out = rows.data() + std::size_t(y) * std::size_t(width) * 3;
        for (int x = 0; x < width; ++x) {
            double r = 0, g = 0, b = 0;
            for (const auto& tap : xs[std::size_t(x)]) {
                const auto* p = line + std::size_t(tap.index) * 3;
                r += tap.weight * p[0];
                g += tap.weight * p[1];
                b += tap.weight * p[2];
            }
            out[std::size_t(x) * 3] = r;
            out[std::size_t(x) * 3 + 1] = g;
            out[std::size_t(x) * 3 + 2] = b;
        }
    }
    Image out{width, height, std::vector<std::uint8_t>(std::size_t(width) * std::size_t(height) * 3)};
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            double c[3] = {0, 0, 0};
            for (const auto& tap : ys[std::size_t(y)]) {
                const auto* p = rows.data() + (std::size_t(tap.index) * std::size_t(width) + std::size_t(x)) * 3;
                c[0] += tap.weight * p[0];
                c[1] += tap.weight * p[1];
                c[2] += tap.weight * p[2];
            }
            auto* o = out.rgb.data() + (std::size_t(y) * std::size_t(width) + std::size_t(x)) * 3;
            // The bias settles exact .5 ties the same way whatever the summation
            // order (image_compare.py adds it too).
            o[0] = detail::clampByte(c[0] + 1e-6);
            o[1] = detail::clampByte(c[1] + 1e-6);
            o[2] = detail::clampByte(c[2] + 1e-6);
        }
    }
    return out;
}

// Plane 2x box downsample (odd edge dropped), for the coarse alignment search.
inline Plane halve(const Plane& p) {
    Plane out{p.width / 2, p.height / 2, {}};
    out.v.resize(std::size_t(std::max(0, out.width)) * std::size_t(std::max(0, out.height)));
    for (int y = 0; y < out.height; ++y)
        for (int x = 0; x < out.width; ++x)
            out.v[std::size_t(y) * std::size_t(out.width) + std::size_t(x)] =
                0.25f * (p.at(2 * x, 2 * y) + p.at(2 * x + 1, 2 * y) + p.at(2 * x, 2 * y + 1) + p.at(2 * x + 1, 2 * y + 1));
    return out;
}

// Offset of `candidate` against `reference`: candidate(x + dx, y + dy) shows
// what reference(x, y) shows.
struct Shift {
    int dx = 0;
    int dy = 0;
    double score = 0;  // zero-mean normalised cross-correlation over the overlap, -1..1
};

// NCC of the overlap for one offset. `step` samples every step-th row and column.
inline double correlation(const Plane& reference, const Plane& candidate, int dx, int dy, int step = 1) {
    const int x0 = std::max(0, -dx), y0 = std::max(0, -dy);
    const int x1 = std::min(reference.width, candidate.width - dx), y1 = std::min(reference.height, candidate.height - dy);
    if (x1 - x0 < 8 || y1 - y0 < 8) return -1;
    double sa = 0, sb = 0, saa = 0, sbb = 0, sab = 0, n = 0;
    for (int y = y0; y < y1; y += step) {
        for (int x = x0; x < x1; x += step) {
            const double a = reference.at(x, y), b = candidate.at(x + dx, y + dy);
            sa += a; sb += b; saa += a * a; sbb += b * b; sab += a * b; n += 1;
        }
    }
    const double va = saa - sa * sa / n, vb = sbb - sb * sb / n, cov = sab - sa * sb / n;
    if (va <= 1e-9 && vb <= 1e-9) return 1;  // both flat: nothing to align, offset 0 is as good as any
    if (va <= 1e-9 || vb <= 1e-9) return 0;
    return cov / std::sqrt(va * vb);
}

// Best offset within +-maxShift. Coarse search on a 4x smaller copy, then a
// full-resolution search around the coarse answer. Ties keep the smallest offset.
inline Shift findShift(const Plane& reference, const Plane& candidate, int maxShift) {
    const auto search = [](const Plane& a, const Plane& b, int cx, int cy, int radius, int step) {
        Shift best{cx, cy, -2};
        for (int dy = cy - radius; dy <= cy + radius; ++dy) {
            for (int dx = cx - radius; dx <= cx + radius; ++dx) {
                const double s = correlation(a, b, dx, dy, step);
                const bool closer = std::abs(dx) + std::abs(dy) < std::abs(best.dx) + std::abs(best.dy);
                if (s > best.score + 1e-9 || (std::abs(s - best.score) <= 1e-9 && closer)) best = {dx, dy, s};
            }
        }
        return best;
    };
    maxShift = std::max(0, maxShift);
    if (reference.width >= 256 && reference.height >= 256 && maxShift >= 4) {
        const auto ra = halve(halve(reference)), ca = halve(halve(candidate));
        const auto coarse = search(ra, ca, 0, 0, (maxShift + 3) / 4, 1);
        const int step = reference.width * reference.height > 1'000'000 ? 2 : 1;
        auto fine = search(reference, candidate, coarse.dx * 4, coarse.dy * 4, 4, step);
        if (step != 1) fine.score = correlation(reference, candidate, fine.dx, fine.dy, 1);
        return fine;
    }
    return search(reference, candidate, 0, 0, maxShift, 1);
}

// The overlap of a pair at `shift`, as two same-size pictures.
inline void cropOverlap(const Image& reference, const Image& candidate, Shift shift, Image& outReference, Image& outCandidate) {
    const int x0 = std::max(0, -shift.dx), y0 = std::max(0, -shift.dy);
    const int x1 = std::min(reference.width, candidate.width - shift.dx), y1 = std::min(reference.height, candidate.height - shift.dy);
    const int w = std::max(0, x1 - x0), h = std::max(0, y1 - y0);
    const auto crop = [w, h](const Image& src, int left, int top) {
        Image out{w, h, std::vector<std::uint8_t>(std::size_t(w) * std::size_t(h) * 3)};
        for (int y = 0; y < h; ++y)
            std::copy_n(src.rgb.data() + (std::size_t(top + y) * std::size_t(src.width) + std::size_t(left)) * 3, std::size_t(w) * 3,
                        out.rgb.data() + std::size_t(y) * std::size_t(w) * 3);
        return out;
    };
    outReference = crop(reference, x0, y0);
    outCandidate = crop(candidate, x0 + shift.dx, y0 + shift.dy);
}

inline std::array<double, kSsimWindow> gaussianWindow() {
    std::array<double, kSsimWindow> w{};
    double total = 0;
    for (int i = 0; i < kSsimWindow; ++i) {
        const double d = i - kSsimWindow / 2;
        w[std::size_t(i)] = std::exp(-(d * d) / (2 * kSsimSigma * kSsimSigma));
        total += w[std::size_t(i)];
    }
    for (auto& v : w) v /= total;
    return w;
}

// Mean Gaussian SSIM of two same-size luma planes; nullopt below 11x11.
inline std::optional<double> ssim(const Plane& a, const Plane& b) {
    if (a.width != b.width || a.height != b.height || a.width < kSsimWindow || a.height < kSsimWindow) return std::nullopt;
    const auto w = gaussianWindow();
    const int W = a.width, H = a.height, ow = W - kSsimWindow + 1, oh = H - kSsimWindow + 1;
    // Horizontal pass of the five moments for every row, then vertical per output row.
    std::vector<double> h(std::size_t(ow) * std::size_t(H) * 5);
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < ow; ++x) {
            double m[5] = {0, 0, 0, 0, 0};
            for (int k = 0; k < kSsimWindow; ++k) {
                const double pa = a.at(x + k, y), pb = b.at(x + k, y), wk = w[std::size_t(k)];
                m[0] += wk * pa; m[1] += wk * pb; m[2] += wk * pa * pa; m[3] += wk * pb * pb; m[4] += wk * pa * pb;
            }
            std::copy_n(m, 5, h.data() + (std::size_t(y) * std::size_t(ow) + std::size_t(x)) * 5);
        }
    }
    double total = 0;
    for (int y = 0; y < oh; ++y) {
        for (int x = 0; x < ow; ++x) {
            double m[5] = {0, 0, 0, 0, 0};
            for (int k = 0; k < kSsimWindow; ++k) {
                const auto* p = h.data() + (std::size_t(y + k) * std::size_t(ow) + std::size_t(x)) * 5;
                const double wk = w[std::size_t(k)];
                for (int i = 0; i < 5; ++i) m[i] += wk * p[i];
            }
            const double va = m[2] - m[0] * m[0], vb = m[3] - m[1] * m[1], cov = m[4] - m[0] * m[1];
            total += ((2 * m[0] * m[1] + kSsimC1) * (2 * cov + kSsimC2)) / ((m[0] * m[0] + m[1] * m[1] + kSsimC1) * (va + vb + kSsimC2));
        }
    }
    return total / (double(ow) * double(oh));
}

// 255^2 based. nullopt for identical input (infinite PSNR).
inline std::optional<double> psnr(double mse) {
    if (!(mse > 0)) return std::nullopt;
    return 10.0 * std::log10(255.0 * 255.0 / mse);
}

struct Similarity {
    double mseY = 0, mseRgb = 0, maeY = 0;
    std::optional<double> psnrY, psnrRgb, ssimY;
    double changedPercent = 0;  // share of pixels whose luma moved by more than kChangedLevels
    double maxLumaDiff = 0;
};

inline Similarity similarity(const Image& a, const Image& b) {
    Similarity s;
    if (a.empty() || a.width != b.width || a.height != b.height) return s;
    double seY = 0, seRgb = 0, aeY = 0;
    std::size_t changed = 0;
    const std::size_t pixels = std::size_t(a.width) * std::size_t(a.height);
    // Luma differences in double straight from RGB, so the kChangedLevels
    // threshold sees the same values as image_compare.py.
    for (std::size_t i = 0; i < pixels; ++i) {
        const auto* p = a.rgb.data() + i * 3;
        const auto* q = b.rgb.data() + i * 3;
        const double d = (kLumaR * p[0] + kLumaG * p[1] + kLumaB * p[2]) - (kLumaR * q[0] + kLumaG * q[1] + kLumaB * q[2]);
        seY += d * d;
        aeY += std::abs(d);
        s.maxLumaDiff = std::max(s.maxLumaDiff, std::abs(d));
        if (std::abs(d) > kChangedLevels + 1e-9) ++changed;  // the epsilon settles exact ties as image_compare.py
    }
    for (std::size_t i = 0; i < a.rgb.size(); ++i) {
        const double d = double(a.rgb[i]) - double(b.rgb[i]);
        seRgb += d * d;
    }
    const double n = double(pixels);
    s.mseY = seY / n;
    s.mseRgb = seRgb / double(a.rgb.size());
    s.maeY = aeY / n;
    s.psnrY = psnr(s.mseY);
    s.psnrRgb = psnr(s.mseRgb);
    s.ssimY = ssim(luma(a), luma(b));
    s.changedPercent = 100.0 * double(changed) / n;
    return s;
}

// No-reference numbers for one picture.
struct Stats {
    double meanLuma = 0;        // levels
    double contrast = 0;        // luma standard deviation, levels
    double sharpness = 0;       // variance of the 4-neighbour Laplacian of luma
    double edges = 0;           // mean Sobel gradient magnitude, levels per pixel
    double noise = 0;           // Immerkaer 1996 sigma estimate, levels
    double clippedWhite = 0;    // % of pixels with a channel at 254 or 255
    double crushedBlack = 0;    // % of pixels with every channel at 0 or 1
    double colourfulness = 0;   // Hasler & Suesstrunk 2003 M
};

inline Stats stats(const Image& image) {
    Stats s;
    if (image.empty()) return s;
    const auto y = luma(image);
    const int W = image.width, H = image.height;
    const double n = double(W) * double(H);
    double sum = 0, sum2 = 0;
    for (const float v : y.v) { sum += v; sum2 += double(v) * v; }
    s.meanLuma = sum / n;
    s.contrast = std::sqrt(std::max(0.0, sum2 / n - s.meanLuma * s.meanLuma));

    std::size_t white = 0, black = 0;
    double rgS = 0, rgS2 = 0, ybS = 0, ybS2 = 0;
    for (std::size_t i = 0; i < image.rgb.size(); i += 3) {
        const int r = image.rgb[i], g = image.rgb[i + 1], b = image.rgb[i + 2];
        if (r >= 254 || g >= 254 || b >= 254) ++white;
        if (r <= 1 && g <= 1 && b <= 1) ++black;
        const double rg = r - g, yb = 0.5 * (r + g) - b;
        rgS += rg; rgS2 += rg * rg; ybS += yb; ybS2 += yb * yb;
    }
    s.clippedWhite = 100.0 * double(white) / n;
    s.crushedBlack = 100.0 * double(black) / n;
    const double mrg = rgS / n, myb = ybS / n;
    const double vrg = std::max(0.0, rgS2 / n - mrg * mrg), vyb = std::max(0.0, ybS2 / n - myb * myb);
    s.colourfulness = std::sqrt(vrg + vyb) + 0.3 * std::sqrt(mrg * mrg + myb * myb);

    if (W >= 3 && H >= 3) {
        double lap = 0, lap2 = 0, edge = 0, noiseAbs = 0;
        for (int yy = 1; yy < H - 1; ++yy) {
            for (int xx = 1; xx < W - 1; ++xx) {
                const double c = y.at(xx, yy);
                const double l = y.at(xx - 1, yy), r = y.at(xx + 1, yy), u = y.at(xx, yy - 1), d = y.at(xx, yy + 1);
                const double ul = y.at(xx - 1, yy - 1), ur = y.at(xx + 1, yy - 1), dl = y.at(xx - 1, yy + 1), dr = y.at(xx + 1, yy + 1);
                const double laplacian = l + r + u + d - 4 * c;
                lap += laplacian; lap2 += laplacian * laplacian;
                const double gx = (ur + 2 * r + dr) - (ul + 2 * l + dl);
                const double gy = (dl + 2 * d + dr) - (ul + 2 * u + ur);
                edge += std::sqrt(gx * gx + gy * gy) / 8.0;
                noiseAbs += std::abs(ul - 2 * u + ur - 2 * l + 4 * c - 2 * r + dl - 2 * d + dr);
            }
        }
        const double m = double(W - 2) * double(H - 2);
        s.sharpness = std::max(0.0, lap2 / m - (lap / m) * (lap / m));
        s.edges = edge / m;
        s.noise = std::sqrt(3.14159265358979323846 / 2.0) * noiseAbs / (6.0 * m);
    }
    return s;
}

// Index of the frame most like the others (least summed luma MSE), so a frame
// caught mid-change is never the one compared. `worstPsnr` gets the lowest PSNR
// from that frame to any other (nullopt when every frame is identical).
inline std::size_t medoid(const std::vector<Plane>& frames, std::optional<double>* worstPsnr = nullptr) {
    if (worstPsnr) *worstPsnr = std::nullopt;
    if (frames.size() <= 1) return 0;
    const auto mse = [](const Plane& a, const Plane& b) {
        if (a.width != b.width || a.height != b.height || a.v.empty()) return 65025.0;
        double se = 0;
        for (std::size_t i = 0; i < a.v.size(); ++i) { const double d = double(a.v[i]) - b.v[i]; se += d * d; }
        return se / double(a.v.size());
    };
    const std::size_t n = frames.size();
    std::vector<double> table(n * n, 0.0);
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t j = i + 1; j < n; ++j) table[i * n + j] = table[j * n + i] = mse(frames[i], frames[j]);
    std::size_t best = 0;
    double bestSum = -1;
    for (std::size_t i = 0; i < n; ++i) {
        double sum = 0;
        for (std::size_t j = 0; j < n; ++j) sum += table[i * n + j];
        if (bestSum < 0 || sum < bestSum - 1e-12) { best = i; bestSum = sum; }
    }
    if (worstPsnr) {
        double worst = 0;
        for (std::size_t j = 0; j < n; ++j) worst = std::max(worst, table[best * n + j]);
        *worstPsnr = psnr(worst);
    }
    return best;
}

// (max - min) / |median|: how much a number moved across the frames of one side.
inline double relativeSpread(std::vector<double> values) {
    if (values.size() < 2) return 0;
    std::sort(values.begin(), values.end());
    const double median = values.size() % 2 ? values[values.size() / 2] : 0.5 * (values[values.size() / 2 - 1] + values[values.size() / 2]);
    return (values.back() - values.front()) / std::max(std::abs(median), 1e-9);
}

enum class Better { Lower, Higher, Neutral };

struct MetricInfo {
    const char* key;
    const char* label;
    const char* unit;
    Better better;
    double floor;  // smallest change that counts, in the unit
    double Stats::*field;
};

// The table rows, in page order.
inline const std::array<MetricInfo, 8>& metricInfo() {
    static const std::array<MetricInfo, 8> rows{{
        {"sharpness", "Sharpness (Laplacian variance)", "", Better::Higher, 1.0, &Stats::sharpness},
        {"edges", "Edge strength (mean gradient)", "lv/px", Better::Higher, 0.02, &Stats::edges},
        {"noise", "Noise estimate", "lv", Better::Lower, 0.05, &Stats::noise},
        {"mean_luma", "Mean brightness", "lv", Better::Neutral, 0.5, &Stats::meanLuma},
        {"contrast", "Contrast (luma std. dev.)", "lv", Better::Neutral, 0.5, &Stats::contrast},
        {"colourfulness", "Colourfulness", "", Better::Neutral, 0.5, &Stats::colourfulness},
        {"clipped_white", "Clipped highlights", "%", Better::Lower, 0.05, &Stats::clippedWhite},
        {"crushed_black", "Crushed blacks", "%", Better::Lower, 0.05, &Stats::crushedBlack},
    }};
    return rows;
}

// Smallest relative change that counts, whatever the frame-to-frame spread.
inline constexpr double kRelativeNoiseFloor = 0.02;

// -1: this build better, 1: worse, 0: same or no better side (the sign the
// performance table uses). A change counts when it beats the unit floor, 2% of
// the original, and the frame-to-frame spread of both sides together.
inline int verdict(const MetricInfo& info, double original, double fork, double spreadOriginal = 0, double spreadFork = 0) {
    if (info.better == Better::Neutral) return 0;
    const double delta = fork - original;
    const double relative = std::max(kRelativeNoiseFloor, spreadOriginal + spreadFork);
    const double noise = std::max(info.floor, std::abs(original) * relative);
    if (std::abs(delta) < noise) return 0;
    return (info.better == Better::Lower) == (delta < 0) ? -1 : 1;
}

// |luma difference| as heat over a dimmed copy of `a`: unchanged pixels stay
// a dark grey picture, kHeatFullScale levels or more is white-hot.
inline Image heatmap(const Image& a, const Image& b) {
    Image out{a.width, a.height, {}};
    if (a.empty() || a.width != b.width || a.height != b.height) return {};
    out.rgb.resize(a.rgb.size());
    static constexpr double stops[5][3] = {{20, 0, 60}, {120, 20, 140}, {220, 50, 70}, {250, 160, 20}, {255, 255, 210}};
    const auto ya = luma(a), yb = luma(b);
    for (std::size_t i = 0; i < ya.v.size(); ++i) {
        const double d = std::abs(double(ya.v[i]) - double(yb.v[i]));
        const double base = 0.22 * ya.v[i];
        double c[3] = {base, base, base};
        if (d >= 1.0) {
            const double t = std::min(1.0, d / kHeatFullScale) * 4.0;
            const int k = std::min(3, int(t));
            const double f = t - k;
            const double alpha = std::min(1.0, 0.45 + d / kHeatFullScale);
            for (int ch = 0; ch < 3; ++ch) {
                const double heat = stops[k][ch] + (stops[k + 1][ch] - stops[k][ch]) * f;
                c[ch] = base + (heat - base) * alpha;
            }
        }
        for (int ch = 0; ch < 3; ++ch) out.rgb[i * 3 + std::size_t(ch)] = detail::clampByte(c[ch]);
    }
    return out;
}

// The whole pair step: bring both to the smaller size, align, crop to the
// overlap, then measure. `original` is the reference.
struct PairResult {
    int originalWidth = 0, originalHeight = 0, forkWidth = 0, forkHeight = 0;
    int width = 0, height = 0;  // compared size, after resizing and cropping
    bool resized = false;
    bool aspectDiffers = false;
    Shift shift;
    bool aligned = false;  // NCC at the chosen offset >= kMinAlignment
    Similarity similarity;
    Stats original, fork;
    Image alignedOriginal, alignedFork, difference;
};

inline constexpr double kMinAlignment = 0.5;
inline constexpr int kMaxShift = 24;

inline PairResult comparePair(const Image& original, const Image& fork, bool keepPictures = true) {
    PairResult r;
    r.originalWidth = original.width; r.originalHeight = original.height;
    r.forkWidth = fork.width; r.forkHeight = fork.height;
    if (original.empty() || fork.empty()) return r;
    const int w = std::min(original.width, fork.width), h = std::min(original.height, fork.height);
    r.resized = original.width != fork.width || original.height != fork.height;
    r.aspectDiffers = std::abs(double(original.width) / original.height - double(fork.width) / fork.height) > 0.01;
    const auto a = resizeArea(original, w, h);
    const auto b = resizeArea(fork, w, h);
    r.shift = findShift(luma(a), luma(b), kMaxShift);
    r.aligned = r.shift.score >= kMinAlignment;
    Image ca, cb;
    cropOverlap(a, b, r.shift, ca, cb);
    r.width = ca.width; r.height = ca.height;
    r.similarity = similarity(ca, cb);
    r.original = stats(ca);
    r.fork = stats(cb);
    if (keepPictures) {
        r.difference = heatmap(ca, cb);
        r.alignedOriginal = std::move(ca);
        r.alignedFork = std::move(cb);
    }
    return r;
}

}  // namespace veyra::diagnostics::image_quality
