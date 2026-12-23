// SPDX-License-Identifier: GPL-3.0-only
#include "veyra/ui/DanmakuOverlay.h"

#include <QColor>
#include <QFont>
#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace veyra::ui {
namespace {

constexpr int kDefaultCanvasW = 1280;
constexpr int kDefaultCanvasH = 720;
constexpr int kScrollGapPx = 28;
constexpr int64_t kFixedDurationMs = 4000;
constexpr int64_t kLiveChatDurationMs = 12000;
constexpr size_t kMaxLiveChatLines = 8;

int estimateItemWidth(const media::DanmakuItem& item) {
    const int px = std::clamp(item.fontSize, 18, 36);
    int units = 0;
    for (const QChar ch : item.text) {
        units += (ch.unicode() > 0x7F) ? px : (px * 6 / 10);
    }
    if (!item.sender.isEmpty()) {
        for (const QChar ch : item.sender) {
            units += (ch.unicode() > 0x7F) ? px : (px * 6 / 10);
        }
        units += px;
    }
    return std::max(40, units + 20);
}

QString spriteCacheKey(const media::DanmakuItem& item) {
    return QStringLiteral("%1|%2|%3|%4|%5")
        .arg(item.isLiveChat ? 1 : 0)
        .arg(item.fontSize)
        .arg(item.colorRgb, 6, 16, QLatin1Char('0'))
        .arg(item.sender, item.text);
}

void computeLogicalCanvas(int displayW, int displayH, int& outW, int& outH) {
    if (displayW <= 0 || displayH <= 0) {
        outW = kDefaultCanvasW;
        outH = kDefaultCanvasH;
        return;
    }
    const double aspect = std::clamp(double(displayW) / double(displayH), 0.5, 3.5);
    if (aspect >= 1.0) {
        outW = std::min(displayW, kDefaultCanvasW);
        outH = std::max(180, int(std::lround(double(outW) / aspect)));
        if (outH > kDefaultCanvasH) {
            outH = kDefaultCanvasH;
            outW = std::max(320, int(std::lround(double(outH) * aspect)));
        }
    } else {
        outH = std::min(displayH, kDefaultCanvasH);
        outW = std::max(240, int(std::lround(double(outH) * aspect)));
    }
}

} // namespace

void DanmakuScheduler::clear() {
    vodItems_.clear();
    vodCursor_ = 0;
    lastTimeMs_ = -1;
    activeScroll_.clear();
    activeTop_.clear();
    activeBottom_.clear();
    liveChat_.clear();
}

void DanmakuScheduler::setConfig(const DanmakuConfig& config) {
    config_.enabled = config.enabled;
    config_.opacity = std::clamp(config.opacity, 0.20, 1.00);
    config_.areaFraction = std::clamp(config.areaFraction, 0.25, 1.00);
    config_.speedMultiplier = std::clamp(config.speedMultiplier, 0.70, 1.50);
}

void DanmakuScheduler::setVodItems(QVector<media::DanmakuItem> items) {
    std::sort(items.begin(), items.end(), [](const media::DanmakuItem& a, const media::DanmakuItem& b) {
        return a.progressMs < b.progressMs;
    });
    vodItems_ = std::move(items);
    vodCursor_ = 0;
    lastTimeMs_ = -1;
    activeScroll_.clear();
    activeTop_.clear();
    activeBottom_.clear();
}

void DanmakuScheduler::resetForSeek(int64_t positionMs) {
    activeScroll_.clear();
    activeTop_.clear();
    activeBottom_.clear();
    lastTimeMs_ = positionMs;
    auto it = std::lower_bound(vodItems_.begin(), vodItems_.end(), positionMs,
                               [](const media::DanmakuItem& item, int64_t ms) { return item.progressMs < ms; });
    vodCursor_ = qsizetype(std::distance(vodItems_.begin(), it));
}

void DanmakuScheduler::pushLiveItem(const media::DanmakuItem& item, int64_t nowMs) {
    if (item.text.trimmed().isEmpty()) return;
    if (item.isLiveChat && !item.sender.isEmpty()) {
        ActiveDanmaku chat;
        chat.item = item;
        chat.startMs = nowMs;
        chat.endMs = nowMs + kLiveChatDurationMs;
        chat.alpha = 1.0;
        liveChat_.push_back(std::move(chat));
        while (liveChat_.size() > kMaxLiveChatLines) liveChat_.pop_front();
        return;
    }
    // Also support live scrolling danmaku (Bilibili live without sender chat stack).
    placeItem(item, nowMs, kDefaultCanvasW, kDefaultCanvasH, {});
}

int DanmakuScheduler::laneCount(int canvasH) const noexcept {
    const int usableH = std::max(laneHeight(), int(std::floor(double(canvasH - 20) * config_.areaFraction)));
    return std::max(1, usableH / laneHeight());
}

bool DanmakuScheduler::placeItem(const media::DanmakuItem& item, int64_t startMs,
                                 int canvasW, int canvasH, MeasureFn measure) {
    const int maxLanes = laneCount(canvasH);
    const double itemW = double(measure.fn ? measure.fn(item, measure.ctx) : estimateItemWidth(item));
    const double itemH = double(laneHeight());

    if (item.mode == 5 || item.mode == 4) {
        auto& pool = (item.mode == 5) ? activeTop_ : activeBottom_;
        std::vector<bool> occupied(size_t(maxLanes), false);
        for (const auto& a : pool) {
            if (a.lane >= 0 && a.lane < maxLanes && a.endMs > startMs) occupied[size_t(a.lane)] = true;
        }
        int chosen = -1;
        for (int l = 0; l < maxLanes; ++l) {
            if (!occupied[size_t(l)]) { chosen = l; break; }
        }
        if (chosen < 0) return false;
        ActiveDanmaku d;
        d.item = item;
        d.lane = chosen;
        d.width = itemW;
        d.height = itemH;
        d.x = std::max(8.0, (double(canvasW) - itemW) * 0.5);
        d.y = (item.mode == 5)
            ? (10.0 + double(chosen) * itemH)
            : std::max(10.0, double(canvasH) - 18.0 - double(chosen + 1) * itemH);
        d.startMs = startMs;
        d.endMs = startMs + kFixedDurationMs;
        pool.push_back(std::move(d));
        return true;
    }

    // Scrolling danmaku (mode 1..3): base travel duration ~7.5s scaled by speedMultiplier,
    // proportional slightly to width so long comments remain readable without overlapping.
    const double travelSec = std::clamp(7.5 / config_.speedMultiplier, 3.5, 14.0);
    const double speed = (double(canvasW) + itemW) / travelSec;
    const int64_t durationMs = int64_t(std::llround(travelSec * 1000.0));

    int chosenLane = -1;
    for (int lane = 0; lane < maxLanes; ++lane) {
        bool clash = false;
        for (const auto& existing : activeScroll_) {
            if (existing.lane != lane) continue;
            const double elapsedSec = double(startMs - existing.startMs) / 1000.0;
            const double existingRight = double(canvasW) - existing.speedPxPerSec * elapsedSec + existing.width;
            // Condition 1: existing comment must have fully entered the screen plus gap.
            if (existingRight > double(canvasW) - double(kScrollGapPx)) {
                clash = true;
                break;
            }
            // Condition 2: faster new comment must not catch up to slower existing comment before exit.
            const double remainSec = double(existing.endMs - startMs) / 1000.0;
            if (remainSec > 0.0) {
                const double newFrontAtExit = double(canvasW) - speed * remainSec;
                if (newFrontAtExit < double(kScrollGapPx)) {
                    clash = true;
                    break;
                }
            }
        }
        if (!clash) {
            chosenLane = lane;
            break;
        }
    }
    if (chosenLane < 0) return false;

    ActiveDanmaku d;
    d.item = item;
    d.lane = chosenLane;
    d.width = itemW;
    d.height = itemH;
    d.x = double(canvasW);
    d.y = 10.0 + double(chosenLane) * itemH;
    d.speedPxPerSec = speed;
    d.startMs = startMs;
    d.endMs = startMs + durationMs;
    activeScroll_.push_back(std::move(d));
    return true;
}

void DanmakuScheduler::step(int64_t timeMs, int canvasW, int canvasH, MeasureFn measure) {
    if (!config_.enabled || canvasW <= 0 || canvasH <= 0) {
        activeScroll_.clear();
        activeTop_.clear();
        activeBottom_.clear();
        return;
    }

    // Detect seek jumps (>2.5s backwards or >3.5s forwards) on VOD timelines.
    if (!vodItems_.isEmpty() && lastTimeMs_ >= 0 &&
        (timeMs < lastTimeMs_ - 500 || timeMs > lastTimeMs_ + 3500)) {
        resetForSeek(timeMs);
    }
    lastTimeMs_ = timeMs;

    // Expire completed comments before admitting new ones.
    auto prune = [timeMs](std::vector<ActiveDanmaku>& vec) {
        vec.erase(std::remove_if(vec.begin(), vec.end(), [timeMs](const ActiveDanmaku& a) {
            return timeMs >= a.endMs || timeMs < a.startMs - 500;
        }), vec.end());
    };
    prune(activeScroll_);
    prune(activeTop_);
    prune(activeBottom_);
    while (!liveChat_.empty() && timeMs >= liveChat_.front().endMs) {
        liveChat_.pop_front();
    }

    // Admit VOD comments whose timestamp has been reached (skip stale >2s behind).
    int admittedThisStep = 0;
    while (vodCursor_ < vodItems_.size() && vodItems_[vodCursor_].progressMs <= timeMs) {
        const auto& item = vodItems_[vodCursor_++];
        if (timeMs - item.progressMs > 1500) continue;
        if (admittedThisStep >= 16) continue; // Density burst guard
        if (placeItem(item, item.progressMs, canvasW, canvasH, measure)) {
            ++admittedThisStep;
        }
    }

    // Update horizontal coordinates of active scrolling comments.
    for (auto& d : activeScroll_) {
        const double elapsedSec = double(std::max<int64_t>(0, timeMs - d.startMs)) / 1000.0;
        d.x = double(canvasW) - d.speedPxPerSec * elapsedSec;
    }

    // Update live chat positions (stacked cleanly in bottom-left corner).
    const int chatLineH = 30;
    int idx = 0;
    const int totalChat = int(liveChat_.size());
    for (auto& c : liveChat_) {
        c.width = double(measure.fn ? measure.fn(c.item, measure.ctx) : estimateItemWidth(c.item));
        c.height = double(chatLineH);
        c.x = 18.0;
        c.y = std::max(10.0, double(canvasH) - 24.0 - double(totalChat - idx) * double(chatLineH));
        const int64_t remainMs = c.endMs - timeMs;
        c.alpha = remainMs < 1200 ? std::clamp(double(remainMs) / 1200.0, 0.0, 1.0) : 1.0;
        ++idx;
    }
}

// ---------------------------------------------------------------------------
// DanmakuOverlayRenderer
// ---------------------------------------------------------------------------
void DanmakuOverlayRenderer::clearCache() {
    spriteCache_.clear();
    cacheOrder_.clear();
}

int DanmakuOverlayRenderer::measureSpriteWidth(const media::DanmakuItem& item) {
    return spriteFor(item).width();
}

QImage DanmakuOverlayRenderer::rasterizeSprite(const media::DanmakuItem& item) const {
    QFont font(QStringLiteral("Microsoft YaHei UI"));
    font.setPixelSize(std::clamp(item.fontSize, 18, 34));
    font.setBold(true);
    const QFontMetrics fm(font);

    const QString fullText = (item.isLiveChat && !item.sender.isEmpty())
        ? (item.sender + QStringLiteral(": ") + item.text)
        : item.text;
    const QRect bounds = fm.boundingRect(fullText);
    const int padX = item.isLiveChat ? 12 : 6;
    const int padY = item.isLiveChat ? 5 : 4;
    const int w = std::clamp(bounds.width() + padX * 2 + 4, 24, 960);
    const int h = std::clamp(fm.height() + padY * 2 + 2, 24, 56);

    QImage img(w, h, QImage::Format_RGBA8888_Premultiplied);
    img.fill(Qt::transparent);

    QPainter painter(&img);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);

    if (item.isLiveChat && !item.sender.isEmpty()) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(12, 14, 18, 175));
        painter.drawRoundedRect(QRectF(0.5, 0.5, w - 1.0, h - 1.0), 8.0, 8.0);
    }

    const int baseline = padY + fm.ascent();
    const QColor textColor(int((item.colorRgb >> 16) & 0xFFu),
                           int((item.colorRgb >> 8) & 0xFFu),
                           int(item.colorRgb & 0xFFu), 255);

    if (item.isLiveChat && !item.sender.isEmpty()) {
        painter.setFont(font);
        const QString prefix = item.sender + QStringLiteral(": ");
        const int prefixW = fm.horizontalAdvance(prefix);
        painter.setPen(QColor(0, 0, 0, 210));
        painter.drawText(padX + 1, baseline + 1, fullText);
        painter.setPen(textColor);
        painter.drawText(padX, baseline, prefix);
        painter.setPen(QColor(242, 244, 248, 255));
        painter.drawText(padX + prefixW, baseline, item.text);
    } else {
        QPainterPath path;
        path.addText(double(padX), double(baseline), font, fullText);
        QPen outlinePen(QColor(0, 0, 0, 220), 3.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        painter.strokePath(path, outlinePen);
        painter.fillPath(path, textColor);
    }
    return img;
}

const QImage& DanmakuOverlayRenderer::spriteFor(const media::DanmakuItem& item) {
    const QString key = spriteCacheKey(item);
    auto it = spriteCache_.find(key);
    if (it != spriteCache_.end()) return it.value();

    while (spriteCache_.size() >= kMaxCacheEntries && !cacheOrder_.empty()) {
        spriteCache_.remove(cacheOrder_.front());
        cacheOrder_.pop_front();
    }
    auto inserted = spriteCache_.insert(key, rasterizeSprite(item));
    cacheOrder_.push_back(key);
    return inserted.value();
}

std::shared_ptr<const engine::GpuOverlayImage> DanmakuOverlayRenderer::render(
    int displayWidth, int displayHeight,
    const DanmakuScheduler& scheduler,
    double opacity) {
    if (scheduler.activeEmpty()) return nullptr;

    int canvasW = 0, canvasH = 0;
    computeLogicalCanvas(displayWidth, displayHeight, canvasW, canvasH);

    struct DrawOp {
        const QImage* sprite = nullptr;
        int x = 0;
        int y = 0;
        double alpha = 1.0;
    };
    std::vector<DrawOp> ops;
    ops.reserve(scheduler.scrollItems().size() + scheduler.topItems().size() +
                scheduler.bottomItems().size() + scheduler.liveChatItems().size());

    int minX = canvasW, minY = canvasH, maxX = 0, maxY = 0;
    auto collect = [&](const ActiveDanmaku& a) {
        const QImage& sp = spriteFor(a.item);
        const int x = int(std::lround(a.x));
        const int y = int(std::lround(a.y));
        const int x0 = std::max(0, x);
        const int y0 = std::max(0, y);
        const int x1 = std::min(canvasW, x + sp.width());
        const int y1 = std::min(canvasH, y + sp.height());
        if (x1 <= x0 || y1 <= y0) return;
        minX = std::min(minX, x0);
        minY = std::min(minY, y0);
        maxX = std::max(maxX, x1);
        maxY = std::max(maxY, y1);
        ops.push_back({&sp, x, y, std::clamp(opacity * a.alpha, 0.05, 1.0)});
    };

    for (const auto& a : scheduler.scrollItems()) collect(a);
    for (const auto& a : scheduler.topItems()) collect(a);
    for (const auto& a : scheduler.bottomItems()) collect(a);
    for (const auto& a : scheduler.liveChatItems()) collect(a);

    if (ops.empty() || minX >= maxX || minY >= maxY) return nullptr;

    const int rectW = maxX - minX;
    const int rectH = maxY - minY;
    QImage surface(rectW, rectH, QImage::Format_RGBA8888_Premultiplied);
    surface.fill(Qt::transparent);

    QPainter painter(&surface);
    painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
    for (const auto& op : ops) {
        painter.setOpacity(op.alpha);
        painter.drawImage(op.x - minX, op.y - minY, *op.sprite);
    }
    painter.end();

    auto out = std::make_shared<engine::GpuOverlayImage>();
    out->serial = engine::GpuOverlayMailbox::nextSerial();
    out->canvasWidth = uint32_t(canvasW);
    out->canvasHeight = uint32_t(canvasH);
    out->rectX = uint32_t(minX);
    out->rectY = uint32_t(minY);
    out->rectW = uint32_t(rectW);
    out->rectH = uint32_t(rectH);
    out->format = engine::OverlayPixelFormat::Rgba8Premultiplied;

    const size_t rowBytes = size_t(rectW) * 4u;
    out->pixels.resize(rowBytes * size_t(rectH));
    for (int r = 0; r < rectH; ++r) {
        std::memcpy(out->pixels.data() + size_t(r) * rowBytes, surface.constScanLine(r), rowBytes);
    }
    return out;
}

} // namespace veyra::ui
