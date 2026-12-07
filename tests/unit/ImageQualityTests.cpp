// SPDX-License-Identifier: GPL-3.0-only
// Settings -> Compare with original -> Picture quality: the metric arithmetic
// on synthetic pictures. Closed-form cases first, then values that
// tools/measurement_harness/image_compare.py reports for the same generated
// pictures (the generator below is repeated there in test_harness.py).
#include "veyra/diagnostics/ImageQuality.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <random>

namespace {
namespace iq = veyra::diagnostics::image_quality;

int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) {
        ++failures;
        std::printf("FAIL %s\n", what);
    }
}
bool near(double a, double b, double tolerance) { return std::abs(a - b) <= tolerance; }
bool nearRelative(double a, double b, double relative = 1e-5) { return std::abs(a - b) <= relative * std::max(1.0, std::abs(b)); }

struct Lcg {
    std::uint32_t s;
    std::uint32_t next() {
        s = s * 1103515245u + 12345u;
        return (s >> 16) & 0x7fffu;
    }
};

iq::Image pattern(int w, int h, std::uint32_t seed) {
    Lcg g{seed};
    iq::Image out{w, h, std::vector<std::uint8_t>(std::size_t(w) * std::size_t(h) * 3)};
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const int n = int(g.next() % 32);
            auto* p = out.rgb.data() + (std::size_t(y) * std::size_t(w) + std::size_t(x)) * 3;
            p[0] = std::uint8_t((x * 9 + y * 4 + n) % 256);
            p[1] = std::uint8_t(((x * x) / 7 + y * 2 + n / 2) % 256);
            p[2] = std::uint8_t((x * y + 3 * n) % 256);
        }
    }
    return out;
}

iq::Image perturb(iq::Image image, std::uint32_t seed, int amplitude) {
    Lcg g{seed};
    for (auto& v : image.rgb) v = std::uint8_t(std::clamp(int(v) + int(g.next() % std::uint32_t(2 * amplitude + 1)) - amplitude, 0, 255));
    return image;
}

iq::Image flat(int w, int h, std::uint8_t r, std::uint8_t g, std::uint8_t b) {
    iq::Image out{w, h, {}};
    for (int i = 0; i < w * h; ++i) out.rgb.insert(out.rgb.end(), {r, g, b});
    return out;
}

iq::Image crop(const iq::Image& src, int left, int top, int w, int h) {
    iq::Image out{w, h, {}};
    for (int y = 0; y < h; ++y) {
        const auto* line = src.rgb.data() + (std::size_t(top + y) * std::size_t(src.width) + std::size_t(left)) * 3;
        out.rgb.insert(out.rgb.end(), line, line + std::size_t(w) * 3);
    }
    return out;
}

iq::Image upscaleNearest(const iq::Image& src, int factor) {
    iq::Image out{src.width * factor, src.height * factor, {}};
    for (int y = 0; y < out.height; ++y)
        for (int x = 0; x < out.width; ++x) {
            const auto* p = src.rgb.data() + (std::size_t(y / factor) * std::size_t(src.width) + std::size_t(x / factor)) * 3;
            out.rgb.insert(out.rgb.end(), p, p + 3);
        }
    return out;
}
}  // namespace

int main() {
    // Identical pictures: no error, SSIM exactly 1, no PSNR (infinite).
    {
        const auto a = pattern(64, 48, 7);
        const auto s = iq::similarity(a, a);
        check(s.mseY == 0 && s.mseRgb == 0 && !s.psnrY && !s.psnrRgb, "identical: zero error, no PSNR");
        check(s.ssimY && near(*s.ssimY, 1.0, 1e-12), "identical: SSIM 1");
        check(s.changedPercent == 0, "identical: nothing changed");
    }
    // A uniform +10 on every channel: luma moves by exactly 10 levels.
    {
        const auto a = flat(32, 32, 100, 100, 100), b = flat(32, 32, 110, 110, 110);
        const auto s = iq::similarity(a, b);
        check(near(s.mseY, 100.0, 1e-3) && near(s.mseRgb, 100.0, 1e-9), "offset 10: MSE 100");
        check(s.psnrY && near(*s.psnrY, 10.0 * std::log10(65025.0 / 100.0), 1e-4), "offset 10: PSNR 28.13 dB");
        check(near(s.changedPercent, 100.0, 1e-9), "offset 10: every pixel changed");
        // Flat pictures have no structure term: SSIM is the luminance term only.
        const double l = (2 * 100.0 * 110.0 + iq::kSsimC1) / (100.0 * 100.0 + 110.0 * 110.0 + iq::kSsimC1);
        check(s.ssimY && near(*s.ssimY, l, 1e-5), "offset 10: SSIM is the luminance term");
    }
    // Too small for an 11x11 window.
    check(!iq::similarity(flat(10, 10, 1, 2, 3), flat(10, 10, 1, 2, 3)).ssimY, "no SSIM below 11x11");

    // Cross-check with image_compare.py on the same generated pair.
    {
        const auto a = pattern(64, 48, 7);
        const auto b = perturb(a, 11, 6);
        const auto s = iq::similarity(a, b);
        check(nearRelative(s.mseY, 7.709930584479166), "pair: luma MSE as image_compare.py");
        check(nearRelative(s.mseRgb, 13.99045138888889), "pair: RGB MSE");
        check(nearRelative(s.maeY, 2.366538020833333), "pair: luma MAE");
        check(s.psnrY && nearRelative(*s.psnrY, 39.26029892922449), "pair: luma PSNR");
        check(s.psnrRgb && nearRelative(*s.psnrRgb, 36.67248634042905), "pair: RGB PSNR");
        check(s.ssimY && nearRelative(*s.ssimY, 0.9858394471280744), "pair: Gaussian SSIM");
        check(nearRelative(s.changedPercent, 34.83072916666667), "pair: changed pixels");
        const auto st = iq::stats(a);
        check(nearRelative(st.meanLuma, 116.89994674479165), "stats: mean luma");
        check(nearRelative(st.contrast, 49.30752333882192), "stats: contrast");
        check(nearRelative(st.sharpness, 6448.405840751625), "stats: Laplacian variance");
        check(nearRelative(st.edges, 14.151425695327035), "stats: edge strength");
        check(nearRelative(st.noise, 11.377683911894529), "stats: Immerkaer noise");
        check(nearRelative(st.clippedWhite, 1.6927083333333333), "stats: clipped highlights");
        check(st.crushedBlack == 0, "stats: no crushed blacks");
        check(nearRelative(st.colourfulness, 139.64544511935418), "stats: colourfulness");
        const auto r = iq::resizeArea(a, 40, 30);
        long long sum = 0;
        for (auto v : r.rgb) sum += v;
        check(r.width == 40 && r.height == 30 && sum == 437709, "area resize as image_compare.py");
        check(r.rgb[0] == 20 && r.rgb[1] == 8 && r.rgb[2] == 45, "area resize: first pixel");
        check(r.rgb[r.rgb.size() - 3] == 95 && r.rgb[r.rgb.size() - 2] == 150 && r.rgb[r.rgb.size() - 1] == 154, "area resize: last pixel");
    }

    // No-reference closed forms.
    {
        const auto grey = iq::stats(flat(40, 30, 128, 128, 128));
        check(grey.sharpness == 0 && grey.edges == 0 && grey.noise == 0, "flat: no detail, no noise");
        check(near(grey.colourfulness, 0, 1e-12) && near(grey.contrast, 0, 1e-6), "grey: no colour, no contrast");
        // 1-pixel checkerboard 0/255: every interior Laplacian is +-1020.
        iq::Image board{32, 32, {}};
        for (int y = 0; y < 32; ++y)
            for (int x = 0; x < 32; ++x) {
                const auto v = std::uint8_t((x + y) % 2 ? 255 : 0);
                board.rgb.insert(board.rgb.end(), {v, v, v});
            }
        const auto b = iq::stats(board);
        check(near(b.sharpness, 1020.0 * 1020.0, 1.0), "checkerboard: Laplacian variance 1020^2");
        check(near(b.clippedWhite, 50.0, 1e-9) && near(b.crushedBlack, 50.0, 1e-9), "checkerboard: half clipped, half crushed");
        // Vertical edges only: a ramp of 3 levels per pixel has a gradient of 3.
        iq::Image ramp{40, 20, {}};
        for (int y = 0; y < 20; ++y)
            for (int x = 0; x < 40; ++x) {
                const auto v = std::uint8_t(x * 3);
                ramp.rgb.insert(ramp.rgb.end(), {v, v, v});
            }
        check(near(iq::stats(ramp).edges, 3.0, 1e-4), "ramp: 3 levels per pixel");
        check(near(iq::stats(ramp).noise, 0.0, 1e-4), "ramp: the noise mask ignores planes");
        // Gaussian noise of sigma 5 on mid grey: the estimate lands near 5.
        std::mt19937 rng(42);
        std::normal_distribution<double> noise(0.0, 5.0);
        iq::Image noisy{256, 256, {}};
        for (int i = 0; i < 256 * 256; ++i) {
            const auto v = std::uint8_t(std::clamp(std::lround(128 + noise(rng)), 0L, 255L));
            noisy.rgb.insert(noisy.rgb.end(), {v, v, v});
        }
        const double sigma = iq::stats(noisy).noise;
        check(sigma > 4.6 && sigma < 5.4, "noise sigma 5 estimated within 0.4");
    }

    // Resizing: a 2x nearest upscale comes back exactly; any size is reachable.
    {
        const auto a = pattern(30, 20, 5);
        const auto back = iq::resizeArea(upscaleNearest(a, 2), 30, 20);
        check(back.rgb == a.rgb, "2x upscale then area downscale is exact");
        const auto odd = iq::resizeArea(a, 17, 13);
        check(odd.width == 17 && odd.height == 13 && odd.rgb.size() == std::size_t(17 * 13 * 3), "non-integer resize size");
        const auto same = iq::resizeArea(flat(7, 5, 9, 99, 199), 3, 2);
        check(same.rgb[0] == 9 && same.rgb[1] == 99 && same.rgb[2] == 199, "flat stays flat after resizing");
    }

    // Alignment: brute force on small pictures, coarse to fine on big ones.
    {
        const auto big = pattern(400, 340, 3);
        const auto ref = crop(big, 0, 0, 320, 300);
        const auto moved = crop(big, 9, 5, 320, 300);
        const auto shift = iq::findShift(iq::luma(ref), iq::luma(moved), iq::kMaxShift);
        check(shift.dx == -9 && shift.dy == -5 && near(shift.score, 1.0, 1e-9), "coarse-to-fine offset (-9, -5)");
        const auto little = pattern(120, 90, 3);
        const auto s2 = iq::findShift(iq::luma(crop(little, 4, 0, 100, 80)), iq::luma(crop(little, 1, 6, 100, 80)), 8);
        check(s2.dx == 3 && s2.dy == -6, "small offset (3, -6)");
        check(iq::findShift(iq::luma(ref), iq::luma(ref), iq::kMaxShift).dx == 0, "same picture: no offset");
        const auto flatShift = iq::findShift(iq::luma(flat(64, 64, 50, 50, 50)), iq::luma(flat(64, 64, 50, 50, 50)), 4);
        check(flatShift.dx == 0 && flatShift.dy == 0, "flat pair: offset 0");

        // The whole pair step: a moved, half-size copy matches after resize and crop.
        const auto half = iq::resizeArea(moved, 160, 150);
        const auto pair = iq::comparePair(iq::resizeArea(ref, 160, 150), half);
        check(pair.aligned && !pair.resized && pair.shift.dx != 0, "pair: aligned without resizing");
        const auto twoSizes = iq::comparePair(ref, iq::resizeArea(ref, 160, 150));
        check(twoSizes.resized && twoSizes.width == 160 && twoSizes.height == 150 && twoSizes.shift.dx == 0 && twoSizes.shift.dy == 0,
              "pair: the larger capture is brought to the smaller size");
        check(twoSizes.similarity.ssimY && *twoSizes.similarity.ssimY > 0.999, "pair: a resized copy is near identical");
        check(twoSizes.alignedOriginal.width == 160 && twoSizes.difference.width == 160, "pair: aligned pictures kept");
        const auto unrelated = iq::comparePair(pattern(80, 60, 1), flat(80, 60, 0, 0, 0));
        check(!unrelated.aligned, "pair: unrelated pictures are flagged");
        check(iq::comparePair(ref, ref, false).alignedOriginal.empty(), "pair: pictures dropped when not wanted");
    }

    // Stable frame pick and spread.
    {
        const auto a = iq::luma(pattern(40, 30, 1));
        const auto b = iq::luma(pattern(40, 30, 2));
        std::optional<double> worst;
        check(iq::medoid({a, b, a, a}, &worst) == 0 && worst && *worst < 30, "medoid skips the odd frame");
        check(iq::medoid({a, a}, &worst) == 0 && !worst, "identical frames: no PSNR");
        check(near(iq::relativeSpread({10, 11, 9}), 0.2, 1e-12) && iq::relativeSpread({5}) == 0, "relative spread");
    }

    // Verdicts: the sign the performance table uses, with floors.
    {
        const auto& rows = iq::metricInfo();
        const auto& sharp = rows[0];
        const auto& noise = rows[2];
        const auto& luma = rows[3];
        check(iq::verdict(sharp, 100, 110) == -1 && iq::verdict(sharp, 100, 90) == 1, "sharper is better");
        check(iq::verdict(sharp, 100, 101.5) == 0, "within 2% is the same");
        check(iq::verdict(sharp, 100, 110, 0.06, 0.06) == 0, "frame spread widens the noise band");
        check(iq::verdict(noise, 3.0, 2.0) == -1 && iq::verdict(noise, 0.01, 0.04) == 0, "less noise is better; unit floor");
        check(iq::verdict(luma, 100, 150) == 0, "brightness has no better side");
    }

    // Heatmap: unchanged pixels stay a dim picture, a big change is hot.
    {
        const auto a = flat(16, 16, 200, 200, 200);
        const auto same = iq::heatmap(a, a);
        check(same.rgb[0] == 44 && same.rgb[1] == 44 && same.rgb[2] == 44, "heatmap: unchanged is 22% grey");
        const auto hot = iq::heatmap(a, flat(16, 16, 100, 100, 100));
        check(hot.rgb[0] == 255 && hot.rgb[1] == 255 && hot.rgb[2] == 210, "heatmap: 100 levels is white-hot");
        check(iq::heatmap(a, flat(8, 8, 0, 0, 0)).empty(), "heatmap needs the same size");
    }

    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("image quality tests passed\n");
    return 0;
}
