#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>

namespace veyra::engine {

inline constexpr int kDefaultOverlayHdrWhiteNits = 203;
inline constexpr int kMinOverlayHdrWhiteNits = 100;
inline constexpr int kMaxOverlayHdrWhiteNits = 500;

enum class OverlayPixelFormat : uint8_t {
    Rgba8Premultiplied = 0, // DXGI_FORMAT_R8G8B8A8_UNORM (Qt QImage / QRhi)
    Bgra8Premultiplied = 1, // DXGI_FORMAT_B8G8R8A8_UNORM (GDI+ / libass DIB)
};

struct GpuOverlayImage {
    uint64_t serial = 0;         // monotonic non-zero id (0 = empty)
    uint32_t canvasWidth = 0;    // logical/physical canvas width this rect belongs to
    uint32_t canvasHeight = 0;
    uint32_t rectX = 0;          // tight non-transparent bounding box inside canvas
    uint32_t rectY = 0;
    uint32_t rectW = 0;
    uint32_t rectH = 0;
    OverlayPixelFormat format = OverlayPixelFormat::Rgba8Premultiplied;
    float hdrWhiteNits = kDefaultOverlayHdrWhiteNits;
    std::vector<uint8_t> pixels; // tightly packed rectW * rectH * 4 bytes

    bool valid() const noexcept {
        return serial != 0 && canvasWidth > 0 && canvasHeight > 0 &&
               rectW > 0 && rectH > 0 &&
               rectX + rectW <= canvasWidth && rectY + rectH <= canvasHeight &&
               pixels.size() == size_t(rectW) * size_t(rectH) * 4u;
    }
};

class GpuOverlayMailbox {
public:
    std::atomic<uint64_t> extent{0}; // engine/consumer writes desired (w<<32)|h; UI reads
    std::atomic<bool> failed{false};

    std::shared_ptr<const GpuOverlayImage> snapshot() const {
        std::lock_guard lock(mutex_);
        return image_;
    }
    uint64_t serial() const noexcept {
        return serial_.load(std::memory_order_acquire);
    }
    void publish(std::shared_ptr<const GpuOverlayImage> next) {
        const uint64_t nextSerial = (next && next->valid()) ? next->serial : 0;
        {
            std::lock_guard lock(mutex_);
            image_.swap(next);
            serial_.store(nextSerial, std::memory_order_release);
        } // release previous pixel buffer after unlocking
    }
    static uint64_t pack(uint32_t width, uint32_t height) noexcept {
        return (uint64_t(width) << 32) | uint64_t(height);
    }
    static uint64_t nextSerial() noexcept {
        static std::atomic<uint64_t> counter{1};
        return counter.fetch_add(1, std::memory_order_relaxed);
    }
    // Fast 64-bit alpha-byte scan (works identically for little-endian premultiplied RGBA8 & BGRA8
    // since alpha is always byte 3 / 0xFF000000u). Returns nullptr if fully transparent.
    static std::shared_ptr<const GpuOverlayImage> cropPremultiplied(
        const void* data, int width, int height, size_t strideBytes,
        OverlayPixelFormat format, bool flipY = false, float hdrWhiteNits = kDefaultOverlayHdrWhiteNits)
    {
        if (!data || width <= 0 || height <= 0) return nullptr;
        const uint32_t w = uint32_t(width);
        const uint32_t h = uint32_t(height);
        const size_t minRowBytes = size_t(w) * 4u;
        if (strideBytes < minRowBytes) return nullptr;

        const auto* base = static_cast<const uint8_t*>(data);
        const auto rowPtr = [=](uint32_t y) noexcept -> const uint8_t* {
            const uint32_t srcY = flipY ? (h - 1u - y) : y;
            return base + size_t(srcY) * strideBytes;
        };

        constexpr uint64_t kAlphaMask64 = 0xFF000000FF000000ull;
        const auto loadU64 = [](const uint8_t* p) noexcept -> uint64_t {
            uint64_t v = 0;
            std::memcpy(&v, p, sizeof(v));
            return v;
        };
        const auto rowHasAlpha = [&](const uint8_t* row) noexcept -> bool {
            uint32_t x = 0;
            while (x + 8u <= w) {
                const uint8_t* p = row + size_t(x) * 4u;
                const uint64_t combined =
                    loadU64(p) | loadU64(p + 8) | loadU64(p + 16) | loadU64(p + 24);
                if ((combined & kAlphaMask64) != 0) return true;
                x += 8u;
            }
            while (x + 2u <= w) {
                if ((loadU64(row + size_t(x) * 4u) & kAlphaMask64) != 0) return true;
                x += 2u;
            }
            if (x < w && row[size_t(x) * 4u + 3u] != 0) return true;
            return false;
        };

        uint32_t minY = 0;
        while (minY < h && !rowHasAlpha(rowPtr(minY))) ++minY;
        if (minY == h) return nullptr;

        uint32_t maxY = h - 1u;
        while (maxY > minY && !rowHasAlpha(rowPtr(maxY))) --maxY;

        uint32_t minX = w;
        uint32_t rightBound = 0; // exclusive maxX + 1
        for (uint32_t y = minY; y <= maxY; ++y) {
            const uint8_t* row = rowPtr(y);
            // Left margin scan: only inspect columns strictly left of current minX.
            uint32_t x = 0;
            while (x + 2u <= minX) {
                const uint64_t q = loadU64(row + size_t(x) * 4u);
                if ((q & kAlphaMask64) != 0) {
                    const uint32_t found = (row[size_t(x) * 4u + 3u] != 0) ? x : (x + 1u);
                    minX = found;
                    if (found + 1u > rightBound) rightBound = found + 1u;
                    break;
                }
                x += 2u;
            }
            if (x < minX && row[size_t(x) * 4u + 3u] != 0) {
                minX = x;
                if (x + 1u > rightBound) rightBound = x + 1u;
            }

            // Right margin scan: only inspect columns at or right of current rightBound.
            uint32_t rx = w;
            if (rx > rightBound && (rx & 1u) != 0u) {
                if (row[size_t(rx - 1u) * 4u + 3u] != 0) {
                    rightBound = rx;
                    continue;
                }
                --rx;
            }
            while (rx >= rightBound + 2u) {
                const uint32_t pairStart = rx - 2u;
                const uint64_t q = loadU64(row + size_t(pairStart) * 4u);
                if ((q & kAlphaMask64) != 0) {
                    rightBound = (row[size_t(pairStart + 1u) * 4u + 3u] != 0) ? rx : (pairStart + 1u);
                    rx = rightBound;
                    break;
                }
                rx = pairStart;
            }
            if (rx > rightBound && row[size_t(rx - 1u) * 4u + 3u] != 0) {
                rightBound = rx;
            }
        }

        if (minX >= rightBound) return nullptr;

        auto image = std::make_shared<GpuOverlayImage>();
        image->serial = nextSerial();
        image->canvasWidth = w;
        image->canvasHeight = h;
        image->rectX = minX;
        image->rectY = minY;
        image->rectW = rightBound - minX;
        image->rectH = maxY - minY + 1u;
        image->format = format;
        if (hdrWhiteNits >= kMinOverlayHdrWhiteNits && hdrWhiteNits <= kMaxOverlayHdrWhiteNits)
            image->hdrWhiteNits = hdrWhiteNits;

        const size_t copyRowBytes = size_t(image->rectW) * 4u;
        image->pixels.resize(copyRowBytes * size_t(image->rectH));
        for (uint32_t r = 0; r < image->rectH; ++r) {
            std::memcpy(image->pixels.data() + size_t(r) * copyRowBytes,
                        rowPtr(image->rectY + r) + size_t(image->rectX) * 4u,
                        copyRowBytes);
        }
        return image;
    }

private:
    mutable std::mutex mutex_;
    std::shared_ptr<const GpuOverlayImage> image_;
    std::atomic<uint64_t> serial_{0};
};

// Layer 0 = classic subtitles (SRT/ASS/PGS/LiveASR), Layer 1 = GameSub HUD (Radio/NPC/Lyrics/Police).
struct OverlayStack {
    GpuOverlayMailbox subtitles;
    GpuOverlayMailbox gameSubHud;
};

} // namespace veyra::engine
