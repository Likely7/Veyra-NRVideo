// SPDX-License-Identifier: GPL-3.0-only
#include "veyra/engine/GpuOverlay.h"
#include <chrono>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace veyra::engine;

namespace {

int checks = 0;

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
    ++checks;
}

void setPixel(std::vector<uint8_t>& buf, size_t stride, int x, int y,
              uint8_t c0, uint8_t c1, uint8_t c2, uint8_t a) {
    uint8_t* p = buf.data() + size_t(y) * stride + size_t(x) * 4u;
    p[0] = c0;
    p[1] = c1;
    p[2] = c2;
    p[3] = a;
}

bool pixelEquals(const GpuOverlayImage& img, uint32_t x, uint32_t y,
                 uint8_t c0, uint8_t c1, uint8_t c2, uint8_t a) {
    const size_t off = (size_t(y) * img.rectW + x) * 4u;
    return img.pixels[off] == c0 && img.pixels[off + 1] == c1 &&
           img.pixels[off + 2] == c2 && img.pixels[off + 3] == a;
}

void testInvalidAndEmpty() {
    std::vector<uint8_t> buf(16 * 12 * 4, 0);
    check(!GpuOverlayMailbox::cropPremultiplied(nullptr, 16, 12, 64, OverlayPixelFormat::Rgba8Premultiplied),
          "null pointer returns nullptr");
    check(!GpuOverlayMailbox::cropPremultiplied(buf.data(), 0, 12, 64, OverlayPixelFormat::Rgba8Premultiplied),
          "zero width returns nullptr");
    check(!GpuOverlayMailbox::cropPremultiplied(buf.data(), 16, 0, 64, OverlayPixelFormat::Rgba8Premultiplied),
          "zero height returns nullptr");
    check(!GpuOverlayMailbox::cropPremultiplied(buf.data(), -4, 12, 64, OverlayPixelFormat::Rgba8Premultiplied),
          "negative width returns nullptr");
    check(!GpuOverlayMailbox::cropPremultiplied(buf.data(), 16, 12, 60, OverlayPixelFormat::Rgba8Premultiplied),
          "stride smaller than width*4 returns nullptr");
    check(!GpuOverlayMailbox::cropPremultiplied(buf.data(), 16, 12, 64, OverlayPixelFormat::Rgba8Premultiplied),
          "fully zero buffer returns nullptr");

    // Non-zero RGB with alpha == 0 must still be treated as fully transparent.
    for (int y = 0; y < 12; ++y) {
        for (int x = 0; x < 16; ++x) {
            setPixel(buf, 64, x, y, 255, 128, 64, 0);
        }
    }
    check(!GpuOverlayMailbox::cropPremultiplied(buf.data(), 16, 12, 64, OverlayPixelFormat::Rgba8Premultiplied),
          "non-zero RGB with zero alpha returns nullptr");
}

void testSingleCornerPixels() {
    for (const auto [w, h] : std::vector<std::pair<int, int>>{{16, 12}, {17, 13}, {1, 1}}) {
        const size_t stride = size_t(w) * 4u;
        const std::vector<std::pair<int, int>> corners{
            {0, 0}, {w - 1, 0}, {0, h - 1}, {w - 1, h - 1}
        };
        for (const auto [cx, cy] : corners) {
            std::vector<uint8_t> buf(stride * size_t(h), 0);
            setPixel(buf, stride, cx, cy, 11, 22, 33, 44);
            auto img = GpuOverlayMailbox::cropPremultiplied(
                buf.data(), w, h, stride, OverlayPixelFormat::Rgba8Premultiplied);
            check(img && img->valid(), "corner pixel produces valid image");
            check(img->canvasWidth == uint32_t(w) && img->canvasHeight == uint32_t(h), "corner canvas dims");
            check(img->rectX == uint32_t(cx) && img->rectY == uint32_t(cy), "corner rect origin");
            check(img->rectW == 1u && img->rectH == 1u, "corner rect is 1x1");
            check(pixelEquals(*img, 0, 0, 11, 22, 33, 44), "corner pixel payload preserved");
        }
    }
}

void testHdrWhiteLevel() {
    const uint8_t pixel[]{255, 255, 255, 255};
    const auto standard = GpuOverlayMailbox::cropPremultiplied(
        pixel, 1, 1, 4, OverlayPixelFormat::Rgba8Premultiplied);
    check(standard && standard->hdrWhiteNits == 203.0f, "upstream default HDR white stays 203 nits");
    for (const float nits : {100.0f, 150.0f, 203.0f, 250.0f, 300.0f, 350.0f, 400.0f, 450.0f, 500.0f}) {
        const auto image = GpuOverlayMailbox::cropPremultiplied(
            pixel, 1, 1, 4, OverlayPixelFormat::Rgba8Premultiplied, false, nits);
        check(image && image->hdrWhiteNits == nits, "GameSub preview retains selected HDR white");
        check(standard->pixels == image->pixels, "HDR brightness metadata does not change SDR pixels");
    }
    for (const float nits : {99.0f, 501.0f}) {
        const auto image = GpuOverlayMailbox::cropPremultiplied(
            pixel, 1, 1, 4, OverlayPixelFormat::Rgba8Premultiplied, false, nits);
        check(image && image->hdrWhiteNits == 203.0f, "invalid HDR white uses the default");
    }
}

void testMultiRowTightCropAndFormats() {
    const int w = 31;
    const int h = 19;
    const size_t stride = size_t(w) * 4u;
    std::vector<uint8_t> buf(stride * size_t(h), 0);

    // Staggered non-transparent pixels across multiple rows to exercise both
    // left-margin and right-margin scan expansion across odd/even boundaries.
    setPixel(buf, stride, 10, 3, 10, 20, 30, 1);
    setPixel(buf, stride, 24, 5, 40, 50, 60, 128);
    setPixel(buf, stride, 5, 9, 70, 80, 90, 255);
    setPixel(buf, stride, 29, 9, 100, 110, 120, 200);
    setPixel(buf, stride, 15, 14, 130, 140, 150, 64);

    for (const auto fmt : {OverlayPixelFormat::Rgba8Premultiplied, OverlayPixelFormat::Bgra8Premultiplied}) {
        auto img = GpuOverlayMailbox::cropPremultiplied(buf.data(), w, h, stride, fmt);
        check(img && img->valid(), "multi-row crop valid");
        check(img->format == fmt, "pixel format propagated");
        check(img->rectX == 5u && img->rectY == 3u, "tight top-left");
        check(img->rectW == 25u && img->rectH == 12u, "tight width/height (cols 5..29, rows 3..14)");
        check(pixelEquals(*img, 10 - 5, 3 - 3, 10, 20, 30, 1), "row 3 pixel");
        check(pixelEquals(*img, 24 - 5, 5 - 3, 40, 50, 60, 128), "row 5 pixel");
        check(pixelEquals(*img, 5 - 5, 9 - 3, 70, 80, 90, 255), "row 9 left pixel");
        check(pixelEquals(*img, 29 - 5, 9 - 3, 100, 110, 120, 200), "row 9 right pixel");
        check(pixelEquals(*img, 15 - 5, 14 - 3, 130, 140, 150, 64), "row 14 pixel");
        check(pixelEquals(*img, 0, 0, 0, 0, 0, 0), "empty corner inside bounding box stays zero");
    }
}

void testFlipYAndPaddedStride() {
    const int w = 23;
    const int h = 15;
    const size_t stride = size_t(w) * 4u + 37u; // unaligned padded stride
    std::vector<uint8_t> buf(stride * size_t(h), 0);

    // Fill padding bytes with 0xFF to ensure the scanner never reads past width*4.
    for (int y = 0; y < h; ++y) {
        std::memset(buf.data() + size_t(y) * stride + size_t(w) * 4u, 0xFF, stride - size_t(w) * 4u);
    }

    // Bottom-up source rows: row 2 (near bottom of canvas -> logical y = 12) and
    // row 11 (near top of canvas -> logical y = 3).
    setPixel(buf, stride, 4, 2, 1, 2, 3, 255);
    setPixel(buf, stride, 22, 11, 9, 8, 7, 180);

    auto img = GpuOverlayMailbox::cropPremultiplied(
        buf.data(), w, h, stride, OverlayPixelFormat::Bgra8Premultiplied, true);
    check(img && img->valid(), "flipY + padded stride valid");
    check(img->rectX == 4u && img->rectW == 19u, "padded stride ignored and exact X bounds found");
    check(img->rectY == 3u && img->rectH == 10u, "flipY mapped rows 11..2 to logical 3..12");
    check(pixelEquals(*img, 22 - 4, 0, 9, 8, 7, 180), "flipY top pixel mapped to rect row 0");
    check(pixelEquals(*img, 0, 9, 1, 2, 3, 255), "flipY bottom pixel mapped to rect bottom row");
}

void test4kScanSpeed() {
    const int w = 3840;
    const int h = 2160;
    const size_t stride = size_t(w) * 4u;
    std::vector<uint8_t> buf(stride * size_t(h), 0);

    // Paint a typical bottom subtitle band: 1200x120 centered near bottom.
    for (int y = 1900; y < 2020; ++y) {
        for (int x = 1320; x < 2520; ++x) {
            setPixel(buf, stride, x, y, 220, 220, 220, 230);
        }
    }

    const auto start = std::chrono::steady_clock::now();
    auto img = GpuOverlayMailbox::cropPremultiplied(
        buf.data(), w, h, stride, OverlayPixelFormat::Rgba8Premultiplied);
    const auto elapsedMs = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - start).count();

    check(img && img->valid(), "4K subtitle band crop valid");
    check(img->rectX == 1320u && img->rectY == 1900u &&
          img->rectW == 1200u && img->rectH == 120u, "4K subtitle band exact bounds");
    check(elapsedMs < 250.0, "4K tight crop finishes well within interactive budget");
    std::cout << "4K cropPremultiplied elapsedMs=" << elapsedMs << "\n";
}

void testMailboxLifecycle() {
    OverlayStack stack;
    check(stack.subtitles.serial() == 0 && !stack.subtitles.snapshot(), "initial subtitle mailbox empty");
    check(stack.gameSubHud.serial() == 0 && !stack.gameSubHud.snapshot(), "initial hud mailbox empty");

    const uint64_t packed = GpuOverlayMailbox::pack(3840, 2160);
    check(uint32_t(packed >> 32) == 3840u && uint32_t(packed & 0xFFFFFFFFull) == 2160u, "extent pack");
    stack.subtitles.extent.store(packed, std::memory_order_relaxed);
    check(stack.subtitles.extent.load(std::memory_order_relaxed) == packed, "extent atomic roundtrip");
    check(stack.gameSubHud.extent.load(std::memory_order_relaxed) == 0u, "layer extents independent");

    const uint64_t s1 = GpuOverlayMailbox::nextSerial();
    const uint64_t s2 = GpuOverlayMailbox::nextSerial();
    const uint64_t s3 = GpuOverlayMailbox::nextSerial();
    check(s1 > 0 && s2 > s1 && s3 > s2, "nextSerial strictly monotonic non-zero");

    std::vector<uint8_t> buf(8 * 8 * 4, 0);
    setPixel(buf, 32, 2, 3, 255, 255, 255, 255);
    auto img1 = GpuOverlayMailbox::cropPremultiplied(buf.data(), 8, 8, 32, OverlayPixelFormat::Rgba8Premultiplied);
    check(img1 && img1->serial > s3, "cropPremultiplied assigns monotonic serial");

    stack.subtitles.publish(img1);
    check(stack.subtitles.serial() == img1->serial, "publish updates serial");
    check(stack.subtitles.snapshot() == img1, "snapshot returns published image");
    check(stack.gameSubHud.serial() == 0, "other layer untouched");

    // Publishing an invalid image clears serial to 0.
    auto invalid = std::make_shared<GpuOverlayImage>();
    invalid->serial = GpuOverlayMailbox::nextSerial();
    invalid->canvasWidth = 8;
    invalid->canvasHeight = 8;
    invalid->rectW = 4;
    invalid->rectH = 4;
    // pixels left empty -> invalid()
    check(!invalid->valid(), "mismatched pixel vector is invalid");
    stack.subtitles.publish(invalid);
    check(stack.subtitles.serial() == 0, "invalid publish clears serial to 0");

    // Publishing nullptr clears mailbox.
    stack.subtitles.publish(img1);
    check(stack.subtitles.serial() == img1->serial, "republish restores serial");
    stack.subtitles.publish(nullptr);
    check(stack.subtitles.serial() == 0 && !stack.subtitles.snapshot(), "null publish clears mailbox");
}

} // namespace

int main() {
    try {
        testInvalidAndEmpty();
        testSingleCornerPixels();
        testHdrWhiteLevel();
        testMultiRowTightCropAndFormats();
        testFlipYAndPaddedStride();
        test4kScanSpeed();
        testMailboxLifecycle();
        std::cout << "Passed " << checks << " GPU overlay contract checks\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << " (after " << checks << " checks)\n";
        return 1;
    }
}
