// SPDX-License-Identifier: GPL-3.0-only
#pragma once

// Post-VFG D3D12 Danmaku & Live Chat scheduler + sprite-cached compact overlay renderer.
// Renders into a tight-cropped compact logical canvas (<= 1280x720) published to
// OverlayStack::danmakuChat (Layer 2) so GPU compositing runs after VFG with full HDR10/scRGB
// support and zero 4K per-frame CPU DIB upload stalls.

#include "veyra/engine/GpuOverlay.h"
#include "veyra/media/OnlineStream.h"

#include <QHash>
#include <QImage>
#include <QList>
#include <QString>
#include <QVector>

#include <cstdint>
#include <deque>
#include <memory>
#include <vector>

namespace veyra::ui {

struct DanmakuConfig {
    bool enabled = true;
    double opacity = 0.85;         // 0.20 .. 1.00
    double areaFraction = 0.50;    // 0.25 | 0.50 | 1.00
    double speedMultiplier = 1.0;  // 0.70 .. 1.50
};

struct ActiveDanmaku {
    media::DanmakuItem item;
    int lane = 0;
    double x = 0.0;
    double y = 0.0;
    double width = 0.0;
    double height = 0.0;
    double speedPxPerSec = 0.0;
    int64_t startMs = 0;
    int64_t endMs = 0;
    double alpha = 1.0;
};

// Pure lane scheduler for scrolling/top/bottom danmaku + live chat stack.
// Guarantees non-overlapping horizontal placement within the configured screen area.
class DanmakuScheduler {
public:
    void clear();
    void setConfig(const DanmakuConfig& config);
    const DanmakuConfig& config() const noexcept { return config_; }

    // Loads sorted VOD danmaku items.
    void setVodItems(QVector<media::DanmakuItem> items);
    // Pushes a live danmaku or Twitch/Bilibili chat message at `nowMs`.
    void pushLiveItem(const media::DanmakuItem& item, int64_t nowMs);
    // Resets active lanes when the user seeks on a VOD timeline.
    void resetForSeek(int64_t positionMs);

    bool hasContent() const noexcept {
        return !vodItems_.isEmpty() || !activeScroll_.empty() || !activeTop_.empty() ||
               !activeBottom_.empty() || !liveChat_.empty();
    }

    // Advances simulation to `timeMs` (media timeline for VOD, steady clock for live)
    // on a logical canvas of size (canvasW x canvasH). `measureWidth` computes each
    // comment's rendered pixel width (deterministic fallback available for unit tests).
    struct MeasureFn {
        int (*fn)(const media::DanmakuItem&, void*) = nullptr;
        void* ctx = nullptr;
    };
    void step(int64_t timeMs, int canvasW, int canvasH, MeasureFn measure = {});

    const std::vector<ActiveDanmaku>& scrollItems() const noexcept { return activeScroll_; }
    const std::vector<ActiveDanmaku>& topItems() const noexcept { return activeTop_; }
    const std::vector<ActiveDanmaku>& bottomItems() const noexcept { return activeBottom_; }
    const std::deque<ActiveDanmaku>& liveChatItems() const noexcept { return liveChat_; }
    bool activeEmpty() const noexcept {
        return activeScroll_.empty() && activeTop_.empty() && activeBottom_.empty() && liveChat_.empty();
    }

private:
    int laneCount(int canvasH) const noexcept;
    int laneHeight() const noexcept { return 32; }
    bool placeItem(const media::DanmakuItem& item, int64_t startMs, int canvasW, int canvasH, MeasureFn measure);

    DanmakuConfig config_;
    QVector<media::DanmakuItem> vodItems_;
    qsizetype vodCursor_ = 0;
    int64_t lastTimeMs_ = -1;
    std::vector<ActiveDanmaku> activeScroll_;
    std::vector<ActiveDanmaku> activeTop_;
    std::vector<ActiveDanmaku> activeBottom_;
    std::deque<ActiveDanmaku> liveChat_;
};

// Pre-rasterizes individual danmaku/chat sprites into an LRU QImage cache and composites
// only their tight bounding box onto a compact <=1280x720 logical RGBA8 overlay image.
class DanmakuOverlayRenderer {
public:
    void clearCache();
    int measureSpriteWidth(const media::DanmakuItem& item);

    // Produces a tight-cropped premultiplied RGBA8 GpuOverlayImage for the active items,
    // or nullptr if no items are visible.
    std::shared_ptr<const engine::GpuOverlayImage> render(
        int displayWidth, int displayHeight,
        const DanmakuScheduler& scheduler,
        double opacity);

private:
    const QImage& spriteFor(const media::DanmakuItem& item);
    QImage rasterizeSprite(const media::DanmakuItem& item) const;

    static constexpr int kMaxCacheEntries = 256;
    QHash<QString, QImage> spriteCache_;
    std::deque<QString> cacheOrder_;
};

} // namespace veyra::ui
