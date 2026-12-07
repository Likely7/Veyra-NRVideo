#include "SubtitleOverlay.h"

#include "Theme.h"
#include "veyra/Log.h"

#ifdef VEYRA_HAS_LIBASS
#include "AssSubtitleRenderer.h"
#include <array>
#else
namespace veyra::ui {
class AssSubtitleRenderer {};
} // namespace veyra::ui
#endif

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cwctype>
#include <format>
#include <memory>
#include <string>
#include <vector>

namespace veyra::ui {
namespace {
constexpr Gdiplus::ARGB kSourcePink = 0xfff38dbdu;

LRESULT CALLBACK proc(HWND h,UINT msg,WPARAM wp,LPARAM lp){
    if(msg==WM_NCHITTEST)return HTTRANSPARENT;
    if(msg==WM_PAINT){PAINTSTRUCT ps{};BeginPaint(h,&ps);EndPaint(h,&ps);return 0;}
    return DefWindowProcW(h,msg,wp,lp);
}

int toFontStyle(bool bold,bool italic){
    int style=Gdiplus::FontStyleRegular;
    if(bold)style|=Gdiplus::FontStyleBold;
    if(italic)style|=Gdiplus::FontStyleItalic;
    return style;
}
// numpad layout: column 1/2/3 = left/centre/right, row 1/2/3 = bottom/middle/top
Gdiplus::StringAlignment horizontalOf(int alignment){const int column=(alignment-1)%3;return column==0?Gdiplus::StringAlignmentNear:column==2?Gdiplus::StringAlignmentFar:Gdiplus::StringAlignmentCenter;}
Gdiplus::StringAlignment verticalOf(int alignment){const int row=(alignment-1)/3;return row==0?Gdiplus::StringAlignmentFar:row==2?Gdiplus::StringAlignmentNear:Gdiplus::StringAlignmentCenter;}

std::wstring signatureOf(const std::vector<SubtitleLine>& lines,const SubtitleView& view,const RECT& rect){
    std::wstring signature;
    signature.reserve(lines.size()*64);
    for(const auto& line:lines){
        signature+=std::format(L"{}:{}|{:08X}|{:08X}|{}:{}|{}|{}|{}|{}|",line.text.size(),line.text,line.style.primary,line.style.outline,line.style.font.size(),line.style.font,
            line.style.size,line.style.alignment,line.alignOverride,line.secondary?1:0);
        signature+=std::format(L"{}:{}:{}:{}:{}:{}:{}|",reinterpret_cast<uintptr_t>(line.bitmap.get()),
            reinterpret_cast<uintptr_t>(line.ass.get()),line.posX,line.posY,line.maximumLines,
            line.scaleOverride.value_or(-1),line.shadowOffset.value_or(-1));
        signature+=line.liveCaption?L"L":L"T";
        if(line.gameSubSource!=GameSubSource::Unknown) signature+=std::format(L"S{}",static_cast<int>(line.gameSubSource));
        if(!line.gameSubSourceLabelOverride.empty()) signature+=std::format(L"P{}:{}",line.gameSubSourceLabelOverride.size(),line.gameSubSourceLabelOverride);
        const auto& s=line.style;
        signature+=std::format(L"{}|{}|{}|{}|{}|{}|{}|{}|{}|{}|",s.back,s.outlineWidth,s.shadow,s.marginL,s.marginR,s.marginV,s.bold,s.italic,s.background,s.font.size());
    }
    signature+=std::format(L"#{}|{}:{}|{}|{}|{}|{}",view.scale,view.fontOverride.size(),view.fontOverride,view.outline?1:0,view.background?1:0,view.bottomMargin,view.blockGap);
    signature+=std::format(L"/{}x{}/{}/{}",rect.right,rect.bottom,view.targetLines,view.fitToLines);
    signature+=std::format(L"/{}/{}/{}/{}/{}",view.preview.zoom,view.preview.centerX,view.preview.centerY,view.videoWidth,view.videoHeight);
    signature+=std::format(L"/live/{}/{}",view.liveX,view.liveY);
    return signature;
}

int dipForDpi(UINT dpi, int v) {
    return MulDiv(v, int(dpi ? dpi : 96u), 96);
}
int dipForDpi(UINT dpi, double v) {
    return dipForDpi(dpi, int(v));
}

struct Line {
    std::unique_ptr<Gdiplus::GraphicsPath> path;
    std::unique_ptr<Gdiplus::Region> labelRegion;
    Gdiplus::RectF bounds{};
    engine::SubtitleStyle style;
    double shadowOffset=0;
    float heightScale=1.0f;
    bool gameSub=false;
    bool liveGroup=false;
    bool positioned=false;
    float positionX=0,positionY=0;
};
} // namespace

SubtitleRasterizer::SubtitleRasterizer() = default;

SubtitleRasterizer::~SubtitleRasterizer() {
    clearCache();
}

void SubtitleRasterizer::resetSignature() {
    lastSignature_.clear();
    lastBitmaps_.clear();
    hadContent_ = false;
    // Keep lastDirtyTop_/lastDirtyBottom_ intact: the cached DIB still contains
    // pixels in those rows until the next non-empty render clears them.
}

void SubtitleRasterizer::clearCache() {
    resetSignature();
    assRenderers_[0].reset();
    assRenderers_[1].reset();
    assGeneration_ = 0;
    if (cachedBitmap_) {
        DeleteObject(cachedBitmap_);
        cachedBitmap_ = nullptr;
    }
    cachedBits_ = nullptr;
    cachedW_ = 0;
    cachedH_ = 0;
    lastDirtyTop_ = 0;
    lastDirtyBottom_ = 0;
}

bool SubtitleRasterizer::renderToDib(int width, int height, UINT dpi,
                                     const std::vector<SubtitleLine>& lines, const SubtitleView& view,
                                     bool& unchanged) {
    unchanged = false;
    if (lines.empty() || width < 1 || height < 1) return false;
    const UINT effectiveDpi = dpi ? dpi : 96u;
    const RECT rect{0, 0, width, height};
    auto signature = signatureOf(lines, view, rect) + std::format(L"/dpi{}", effectiveDpi);
    GameSubBand gameBand;
    if (view.gameSub) {
        gameBand = gameSubBand(view.preview, float(width), float(height), float(view.videoWidth), float(view.videoHeight),
                               float(dipForDpi(effectiveDpi, view.controlsInset)), *view.gameSub);
        signature += std::format(L"/gamesub/{}/{}/{}/{}/{}", gameBand.left, gameBand.top, gameBand.right, gameBand.bottom, gameBand.fontPx);
    }
#ifdef VEYRA_HAS_LIBASS
    // libass decides whether its frame changed (animation, karaoke, new
    // events); the rest of the signature covers geometry and other lines.
    struct AssPlacement { AssSubtitleRenderer* renderer = nullptr; int x = 0, y = 0; };
    std::vector<AssPlacement> assPlaced;
    for (const auto& line : lines) {
        if (!line.ass) continue;
        auto& renderer = assRenderers_[line.secondary ? 1 : 0];
        if (!renderer) renderer = std::make_unique<AssSubtitleRenderer>();
        if (!renderer->prepare(line.ass)) continue;
        const double vw = view.videoWidth > 0 ? view.videoWidth : width;
        const double vh = view.videoHeight > 0 ? view.videoHeight : height;
        const double fit = std::min(width / vw, height / vh) * view.preview.zoom;
        const int frameW = int(std::lround(vw * fit)), frameH = int(std::lround(vh * fit));
        const int ox = int(std::lround(width * .5 - view.preview.centerX * vw * fit));
        const int oy = int(std::lround(height * .5 - view.preview.centerY * vh * fit));
        const int change = renderer->render(int64_t(std::llround(line.assTimeMs)), frameW, frameH, int(vw), int(vh), view.scale);
        if (change > 0) ++assGeneration_;
        signature += std::format(L"/ass{}:{}:{}x{}@{},{}#{}", line.secondary ? 1 : 0, change >= 0, frameW, frameH, ox, oy, assGeneration_);
        if (change >= 0) assPlaced.push_back({renderer.get(), ox, oy});
    }
#endif
    if (hadContent_ && lastSignature_ == signature) {
        unchanged = true;
        return true;
    }
    // The DIB is reused while the overlay size is unchanged; zoom/drag only
    // re-renders into it (a 4K DIB is ~33 MB, re-allocating or full-zeroing it
    // per subtitle tick stalls the GUI thread).
    const bool resized = !cachedBitmap_ || cachedW_ != width || cachedH_ != height;
    if (resized) {
        if (cachedBitmap_) {
            DeleteObject(cachedBitmap_);
            cachedBitmap_ = nullptr;
            cachedBits_ = nullptr;
        }
        HDC screen = GetDC(nullptr);
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = width;
        info.bmiHeader.biHeight = -height;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        cachedBitmap_ = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &cachedBits_, nullptr, 0);
        ReleaseDC(nullptr, screen);
        if (!cachedBitmap_ || !cachedBits_) {
            if (cachedBitmap_) DeleteObject(cachedBitmap_);
            cachedBitmap_ = nullptr;
            cachedBits_ = nullptr;
            cachedW_ = 0;
            cachedH_ = 0;
            lastDirtyTop_ = 0;
            lastDirtyBottom_ = 0;
            return false;
        }
        cachedW_ = width;
        cachedH_ = height;
        std::memset(cachedBits_, 0, size_t(width) * size_t(height) * 4u);
        lastDirtyTop_ = 0;
        lastDirtyBottom_ = 0;
    } else if (lastDirtyBottom_ > lastDirtyTop_) {
        // Clear only the horizontal band touched by the previous non-empty draw.
        const int clearTop = std::clamp(lastDirtyTop_, 0, height);
        const int clearBottom = std::clamp(lastDirtyBottom_, clearTop, height);
        if (clearBottom > clearTop) {
            auto* dst = static_cast<uint8_t*>(cachedBits_) + size_t(clearTop) * size_t(width) * 4u;
            std::memset(dst, 0, size_t(clearBottom - clearTop) * size_t(width) * 4u);
        }
    }
    void* bits = cachedBits_;
    int dirtyTop = height;
    int dirtyBottom = 0;
    const auto expandDirty = [&](int y0, int y1) {
        const int clampedTop = std::clamp(y0, 0, height);
        const int clampedBottom = std::clamp(y1, clampedTop, height);
        if (clampedBottom > clampedTop) {
            dirtyTop = std::min(dirtyTop, clampedTop);
            dirtyBottom = std::max(dirtyBottom, clampedBottom);
        }
    };
    {
        using namespace Gdiplus;
        Bitmap canvas(width, height, width * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(bits));
        Graphics graphics(&canvas);
        graphics.SetSmoothingMode(SmoothingModeAntiAlias);
        graphics.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        const float padding = float(dipForDpi(effectiveDpi, 6));
        const float layoutWidth = std::max(1.0f, float(width) - 2 * padding);
        // The translation block follows the visible video rectangle, including letterboxing and zoom.
        RectF liveArea(padding, padding, layoutWidth, std::max(1.f, float(height) - 2 * padding - float(dipForDpi(effectiveDpi, view.bottomMargin))));
        RectF gameClip;
        if (view.gameSub) {
            // Account for the outline, shadow and antialiasing outside glyph bounds.
            const float inkPad = std::ceil(gameBand.fontPx * .10f) + 1.f;
            gameClip = RectF(gameBand.left, gameBand.top, gameBand.right - gameBand.left, gameBand.bottom - gameBand.top);
            liveArea = RectF(gameClip.X + inkPad, gameClip.Y + inkPad, gameClip.Width - 2 * inkPad, gameClip.Height - 2 * inkPad);
        } else if (view.liveX >= 0 && view.videoWidth > 0 && view.videoHeight > 0) {
            const double fit = std::min(width / view.videoWidth, height / view.videoHeight) * view.preview.zoom;
            const double w = view.videoWidth * fit, hVideo = view.videoHeight * fit;
            const double left = width * .5 - view.preview.centerX * w, top = height * .5 - view.preview.centerY * hVideo;
            const float x = std::max(0.f, float(left)) + padding, y = std::max(0.f, float(top)) + padding;
            const float right = std::min(float(width), float(left + w)) - padding;
            const float bottom = std::min(float(height) - float(dipForDpi(effectiveDpi, view.bottomMargin)), float(top + hVideo)) - padding;
            if (right > x && bottom > y) liveArea = RectF(x, y, right - x, bottom - y);
        }
        FontFamily fallbackFamily(L"Microsoft YaHei UI");   // per call: never survives GdiplusShutdown
        std::vector<Line> laid;
        laid.reserve(lines.size());
        for (const auto& line : lines) {
            if (line.ass) continue;   // drawn by libass below (or skipped in builds without it)
            if (line.bitmap) {
                const auto& frame = *line.bitmap;
                const double vw = view.videoWidth > 0 ? view.videoWidth : frame.width;
                const double vh = view.videoHeight > 0 ? view.videoHeight : frame.height;
                if (frame.width <= 0 || frame.height <= 0 || vw <= 0 || vh <= 0) continue;
                const double fit = std::min(width / vw, height / vh) * view.preview.zoom;
                const double sx = vw * fit / frame.width, sy = vh * fit / frame.height;
                const double ox = width * .5 - view.preview.centerX * vw * fit, oy = height * .5 - view.preview.centerY * vh * fit;
                graphics.SetInterpolationMode(InterpolationModeHighQualityBilinear);
                for (const auto& image : frame.images) {
                    auto pixels = image.pixels(); if (pixels.empty()) continue;
                    Bitmap source(image.width, image.height, image.width * 4, PixelFormat32bppPARGB, reinterpret_cast<BYTE*>(pixels.data()));
                    const float dstY = float(oy + image.y * sy);
                    const float dstH = float(image.height * sy);
                    graphics.DrawImage(&source, RectF(float(ox + image.x * sx), dstY, float(image.width * sx), dstH), 0, 0, float(image.width), float(image.height), UnitPixel);
                    expandDirty(int(std::floor(dstY)) - 2, int(std::ceil(dstY + dstH)) + 2);
                }
                continue;
            }
            if (line.text.empty()) continue;
            Line entry;
            entry.gameSub = line.liveCaption && view.gameSub.has_value();
            if (entry.gameSub && (!gameBand.visible() || liveArea.Width < 1 || liveArea.Height < 1)) continue;
            entry.path = std::make_unique<Gdiplus::GraphicsPath>();
            entry.liveGroup = line.liveCaption && view.liveX >= 0 && view.liveY >= 0;
            entry.style = line.style;
            entry.shadowOffset = line.shadowOffset.value_or(line.style.shadow > 0 ? line.style.shadow : (view.outline ? 1.8 : 0.0));
            if (line.alignOverride >= 1 && line.alignOverride <= 9) entry.style.alignment = line.alignOverride;
            if (entry.style.alignment < 1 || entry.style.alignment > 9) entry.style.alignment = 2;
            const double logicalSize = std::max(8.0, (line.style.size > 0 ? line.style.size : 24.0) * line.scaleOverride.value_or(view.scale));
            const std::wstring family = !entry.gameSub && !view.fontOverride.empty() ? view.fontOverride : (line.style.font.empty() ? L"Microsoft YaHei UI" : line.style.font);
            FontFamily requested(family.c_str());
            FontFamily* use = requested.IsAvailable() ? &requested : &fallbackFamily;
            if (!requested.IsAvailable()) entry.style.font = L"Microsoft YaHei UI";
            StringFormat format;
            format.SetAlignment(entry.gameSub ? StringAlignmentCenter : entry.liveGroup ? StringAlignmentNear : horizontalOf(entry.style.alignment));
            format.SetLineAlignment(StringAlignmentNear);
            format.SetFormatFlags(StringFormatFlagsNoClip | StringFormatFlagsMeasureTrailingSpaces);
            auto text = line.text;
            const auto defaultSourceLabel = entry.gameSub && !line.secondary ? gameSubSourceLabel(line.gameSubSource) : std::wstring_view{};
            const std::wstring_view sourceLabel = (entry.gameSub && !line.secondary && !line.gameSubSourceLabelOverride.empty())
                ? std::wstring_view(line.gameSubSourceLabelOverride) : defaultSourceLabel;
            if (!sourceLabel.empty()) text.insert(0, sourceLabel);
            const bool positioned = line.posX >= 0 && line.posY >= 0;
            const float availableWidth = entry.liveGroup ? liveArea.Width : positioned ? layoutWidth : std::max(1.0f, layoutWidth - float(dipForDpi(effectiveDpi, std::max(0.0, line.style.marginL) + std::max(0.0, line.style.marginR))));
            // Scale regular subtitle size proportionally with viewport height (720p logical baseline)
            // so fullscreen 1080p/1440p/4K playback keeps readable subtitles without shrinking.
            const double refHeight = std::max(1.0, double(dipForDpi(effectiveDpi, 720)));
            const float heightScale = (!entry.liveGroup && !line.liveCaption) ? float(std::clamp(double(height) / refHeight, 0.72, 3.0)) : 1.0f;
            entry.heightScale = heightScale;
            float fontPixels = entry.gameSub ? (gameBand.fontPx * (line.secondary ? .82f : 1.f)) : (float(dipForDpi(effectiveDpi, logicalSize)) * heightScale);
            // Measure the complete cue without a height cap. A two-screen
            // rectangle can silently omit the end of a long cue before fitting.
            auto measure = [&](float size) {
                Font font(use, size, toFontStyle(line.style.bold, line.style.italic), UnitPixel);
                RectF bounds;
                graphics.MeasureString(text.c_str(), int(text.size()), &font, RectF(0, 0, availableWidth, 1e7f), &format, &bounds);
                return bounds;
            };
            if (!entry.gameSub && !line.maximumLines && !positioned && view.fitToLines && view.targetLines > 0) {
                const float minimum = float(dipForDpi(effectiveDpi, 12));
                for (int attempt = 0; attempt < 24 && fontPixels > minimum; ++attempt) {
                    Font font(use, fontPixels, toFontStyle(line.style.bold, line.style.italic), UnitPixel);
                    if (measure(fontPixels).Height <= font.GetHeight(&graphics) * view.targetLines + 1) break;
                    fontPixels = std::max(minimum, fontPixels * .9f);
                }
            }
            if (line.maximumLines > 0) {
                // GDI+ measures with the actual font and width so a Japanese
                // sentence and an English sentence respect the same line cap.
                Font font(use, fontPixels, toFontStyle(line.style.bold, line.style.italic), UnitPixel);
                auto lineCount = [&](const std::wstring& value) {
                    RectF bounds;
                    INT count = 0, fitted = 0;
                    graphics.MeasureString(value.c_str(), INT(value.size()), &font,
                        RectF(0, 0, availableWidth, 1e7f), &format, &bounds, &fitted, &count);
                    return count;
                };
                if (lineCount(text) > line.maximumLines) {
                    size_t low = 0, high = text.size();
                    while (low < high) {
                        const size_t middle = low + (high - low + 1) / 2;
                        const std::wstring candidate = text.substr(0, middle) + L"\u2026";
                        if (lineCount(candidate) <= line.maximumLines) low = middle;
                        else high = middle - 1;
                    }
                    if (low && text[low - 1] >= 0xd800 && text[low - 1] <= 0xdbff) --low;
                    text.resize(low);
                    while (!text.empty() && std::iswspace(text.back())) text.pop_back();
                    text += L"\u2026";
                }
            }
            const auto measured = measure(fontPixels);
            const RectF textArea(0, 0, availableWidth, std::max(measured.Height + fontPixels * 2, 1.0f));
            const int fontStyle = toFontStyle(line.style.bold, line.style.italic);
            entry.path->AddString(text.c_str(), int(text.size()), use, fontStyle, fontPixels, textArea, &format);
            if (!sourceLabel.empty()) {
                // Measure the prefix within the whole wrapped cue, so it stays
                // inline with the body and follows the same centering and font.
                const Font font(use, fontPixels, fontStyle, UnitPixel);
                const CharacterRange range(0, int(sourceLabel.size()));
                auto region = std::make_unique<Region>();
                if (format.SetMeasurableCharacterRanges(1, &range) == Ok &&
                    graphics.MeasureCharacterRanges(text.c_str(), int(text.size()), &font, textArea, &format, 1, region.get()) == Ok &&
                    !region->IsEmpty(&graphics) && !region->IsInfinite(&graphics)) entry.labelRegion = std::move(region);
            }
            entry.path->GetBounds(&entry.bounds);
            if (line.posX >= 0 && line.posY >= 0) {
                entry.positioned = true;
                entry.positionX = float(line.posX) * float(width);
                entry.positionY = float(line.posY) * float(height);
            }
            laid.push_back(std::move(entry));
        }
        // The caller passes secondary lines first, primary last: the loop below
        // lays them out bottom-up, so the primary cue ends up on the bottom.
        float cursor = std::max(padding + 1, float(height) - padding - float(dipForDpi(effectiveDpi, view.bottomMargin)));
        float totalHeight = 0; size_t stacked = 0;
        for (const auto& entry : laid) if (!entry.positioned && !entry.liveGroup) { totalHeight += entry.bounds.Height; ++stacked; }
        const float gap = stacked > 1 ? std::min(float(dipForDpi(effectiveDpi, view.blockGap)), std::max(0.0f, (cursor - padding) / float(stacked * 2))) : 0;
        const float space = std::max(1.0f, cursor - padding - gap * float(stacked ? stacked - 1 : 0));
        const float scale = totalHeight > space ? space / totalHeight : 1;
        if (scale < 1) for (auto& entry : laid) if (!entry.positioned && !entry.liveGroup) { Matrix shrink; shrink.Scale(scale, scale); entry.path->Transform(&shrink); entry.path->GetBounds(&entry.bounds); }
        float middleHeight = 0; size_t middleCount = 0;
        for (const auto& entry : laid) if (!entry.positioned && !entry.liveGroup && verticalOf(entry.style.alignment) == StringAlignmentCenter) { middleHeight += entry.bounds.Height; ++middleCount; }
        if (middleCount > 1) middleHeight += gap * float(middleCount - 1);
        float topCursor = padding, middleCursor = std::max(padding, (float(height) - middleHeight) / 2);
        float liveHeight = 0;
        size_t liveCount = 0;
        for (const auto& entry : laid) if (entry.liveGroup) { liveHeight += entry.bounds.Height; ++liveCount; }
        const float liveSpace = liveArea.Height;
        const float desiredLiveGap = view.gameSub ? gameBand.fontPx * .20f : float(dipForDpi(effectiveDpi, view.blockGap));
        const float liveGap = liveCount > 1 ? std::min(desiredLiveGap, liveSpace / (2 * liveCount)) : 0;
        const float gapHeight = liveCount ? liveGap * float(liveCount - 1) : 0;
        if (liveCount && liveHeight > liveSpace - gapHeight) {
            const float fit = (liveSpace - gapHeight) / liveHeight;
            for (auto& entry : laid) if (entry.liveGroup) {
                Matrix shrink; shrink.Scale(fit, fit); entry.path->Transform(&shrink);
                if (entry.labelRegion) entry.labelRegion->Transform(&shrink);
                entry.path->GetBounds(&entry.bounds);
            }
            liveHeight = liveSpace - gapHeight;
        }
        // Layout iterates in reverse. Start at the bottom of the selected block, keeping original, translation and draft in order.
        float liveCursor = liveArea.Y + float(view.liveY) * std::max(0.f, liveSpace - liveHeight - gapHeight) + liveHeight + gapHeight;
        for (size_t index = laid.size(); index-- > 0;) {
            auto& entry = laid[index];
            const int alignment = (entry.style.alignment >= 1 && entry.style.alignment <= 9) ? entry.style.alignment : 2;
            const float blockWidth = entry.bounds.Width, blockHeight = entry.bounds.Height;
            float x = padding, y = cursor - blockHeight;
            if (entry.liveGroup) {
                x = liveArea.X + float(view.liveX) * std::max(0.f, liveArea.Width - blockWidth);
                y = liveCursor - blockHeight;
                liveCursor = y - liveGap;
            } else if (entry.positioned) {
                const auto horizontal = horizontalOf(alignment), vertical = verticalOf(alignment);
                x = entry.positionX - (horizontal == StringAlignmentNear ? 0.0f : horizontal == StringAlignmentFar ? blockWidth : blockWidth / 2);
                y = entry.positionY - (vertical == StringAlignmentNear ? 0.0f : vertical == StringAlignmentFar ? blockHeight : blockHeight / 2);
                y = std::clamp(y, 0.0f, std::max(0.0f, float(height) - blockHeight));
                x = std::clamp(x, 0.0f, std::max(0.0f, float(width) - blockWidth));
            } else {
                const auto vertical = verticalOf(alignment);
                const float marginV = float(dipForDpi(effectiveDpi, std::max(0.0, entry.style.marginV)));
                if (vertical == StringAlignmentNear) { y = std::max(topCursor, padding + marginV); topCursor = y + blockHeight + gap; }
                else if (vertical == StringAlignmentCenter) { y = middleCursor; middleCursor = y + blockHeight + gap; }
                else { y = std::min(cursor, float(height) - padding - float(dipForDpi(effectiveDpi, view.bottomMargin)) - marginV) - blockHeight; cursor = y - gap; }
                const float marginL = float(dipForDpi(effectiveDpi, entry.style.marginL));
                const float marginR = float(dipForDpi(effectiveDpi, entry.style.marginR));
                const float left = padding + marginL, right = float(width) - padding - marginR;
                const auto horizontal = horizontalOf(alignment);
                x = horizontal == StringAlignmentNear ? left : horizontal == StringAlignmentFar ? right - blockWidth : left + (right - left - blockWidth) / 2;
            }
            Matrix translation;
            translation.Translate(x - entry.bounds.X, y - entry.bounds.Y);
            entry.path->Transform(&translation);
            if (entry.labelRegion) entry.labelRegion->Transform(&translation);
            entry.bounds.X = x; entry.bounds.Y = y;
        }
        for (const auto& entry : laid) {
            const auto& style = entry.style;
            GraphicsState saved{};
            if (entry.gameSub) { saved = graphics.Save(); graphics.SetClip(gameClip, CombineModeIntersect); }
            const Color primary(Color::MakeARGB(byte((style.primary >> 24) & 0xFF), byte((style.primary >> 16) & 0xFF), byte((style.primary >> 8) & 0xFF), byte(style.primary & 0xFF)));
            float bgInflate = 0.0f;
            if (!entry.gameSub && (view.background || style.background)) {
                bgInflate = float(dipForDpi(effectiveDpi, 2));
                RectF box(entry.bounds.X - bgInflate, entry.bounds.Y - bgInflate, entry.bounds.Width + 2 * bgInflate, entry.bounds.Height + 2 * bgInflate);
                SolidBrush back(Color::MakeARGB(byte((style.back >> 24) & 0xFF), byte((style.back >> 16) & 0xFF), byte((style.back >> 8) & 0xFF), byte(style.back & 0xFF)));
                graphics.FillRectangle(&back, box);
            }
            const float shadow = entry.gameSub ? std::max(.7f, gameBand.fontPx * .045f) : float(dipForDpi(effectiveDpi, entry.shadowOffset)) * entry.heightScale;
            if (shadow > 0.5f) {
                GraphicsPath shadowPath;
                shadowPath.AddPath(entry.path.get(), FALSE);
                Matrix offset;
                offset.Translate(shadow, shadow);
                shadowPath.Transform(&offset);
                SolidBrush shadowBrush(Color(150, 0, 0, 0));
                graphics.FillPath(&shadowBrush, &shadowPath);
            }
            float outlineWidth = 0.0f;
            if (entry.gameSub || view.outline) {
                outlineWidth = entry.gameSub ? std::max(1.f, gameBand.fontPx * .09f) : float(dipForDpi(effectiveDpi, style.outlineWidth > 0 ? style.outlineWidth : 2.4)) * entry.heightScale;
                Pen outline(Color::MakeARGB(byte((style.outline >> 24) & 0xFF), byte((style.outline >> 16) & 0xFF), byte((style.outline >> 8) & 0xFF), byte(style.outline & 0xFF)),
                            outlineWidth);
                outline.SetLineJoin(LineJoinRound);
                graphics.DrawPath(&outline, entry.path.get());
            }
            SolidBrush fill(primary);
            if (entry.labelRegion) {
                const auto savedFill = graphics.Save();
                graphics.SetClip(entry.labelRegion.get(), CombineModeExclude);
                graphics.FillPath(&fill, entry.path.get());
                graphics.Restore(savedFill);
                graphics.SetClip(entry.labelRegion.get(), CombineModeIntersect);
                SolidBrush sourceFill{Color(kSourcePink)};
                graphics.FillPath(&sourceFill, entry.path.get());
            } else graphics.FillPath(&fill, entry.path.get());
            if (entry.gameSub) graphics.Restore(saved);

            const float padTop = std::max(bgInflate, outlineWidth) + 4.0f;
            const float padBottom = std::max({bgInflate, outlineWidth, shadow}) + 4.0f;
            expandDirty(int(std::floor(entry.bounds.Y - padTop)),
                        int(std::ceil(entry.bounds.Y + entry.bounds.Height + padBottom)));
        }
        graphics.Flush(FlushIntentionSync);
        lastSignature_ = std::move(signature);
        hadContent_ = true;
        // Retain the identities used by the cache until its signature changes.
        lastBitmaps_.clear();
        for (const auto& line : lines) if (line.bitmap) lastBitmaps_.push_back(line.bitmap);
    }
#ifdef VEYRA_HAS_LIBASS
    // After GDI+ released the DIB: other subtitle lines are composed already.
    if (!assPlaced.empty()) {
        for (const auto& placed : assPlaced) placed.renderer->composite(static_cast<uint32_t*>(bits), width, height, placed.x, placed.y);
        expandDirty(0, height);
    }
#endif
    if (dirtyTop < dirtyBottom) {
        lastDirtyTop_ = dirtyTop;
        lastDirtyBottom_ = dirtyBottom;
    } else {
        lastDirtyTop_ = 0;
        lastDirtyBottom_ = 0;
    }
    return true;
}

void SubtitleRasterizer::rasterize(int width, int height, UINT dpi,
                                   const std::vector<SubtitleLine>& lines, const SubtitleView& view,
                                   std::shared_ptr<const engine::GpuOverlayImage>& outImage,
                                   bool& unchanged) {
    if (lines.empty() || width < 1 || height < 1) {
        if (hadContent_) {
            resetSignature();
            outImage.reset();
            unchanged = false;
        } else {
            unchanged = true;
        }
        return;
    }
    if (!renderToDib(width, height, dpi, lines, view, unchanged)) {
        unchanged = true;
        return;
    }
    if (unchanged) return;
    outImage = engine::GpuOverlayMailbox::cropPremultiplied(
        cachedBits_, width, height, size_t(width) * 4u,
        engine::OverlayPixelFormat::Bgra8Premultiplied, false);
    // Tighten dirty rows to the exact non-transparent pixel band (also tightens libass frames).
    if (outImage) {
        lastDirtyTop_ = int(outImage->rectY);
        lastDirtyBottom_ = int(outImage->rectY + outImage->rectH);
    } else {
        lastDirtyTop_ = 0;
        lastDirtyBottom_ = 0;
    }
}

HWND createSubtitleOverlay(HWND parent){
    WNDCLASSW wc{};wc.lpfnWndProc=proc;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"VeyraSubtitleOverlay";RegisterClassW(&wc);
    return CreateWindowExW(WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_NOACTIVATE,wc.lpszClassName,L"",WS_CHILD,0,0,1,1,parent,nullptr,wc.hInstance,nullptr);
}

void updateSubtitleOverlay(HWND h,const std::vector<SubtitleLine>& lines,const SubtitleView& view){
    RECT rect{};GetClientRect(h,&rect);
    static thread_local SubtitleRasterizer legacyRasterizer;
    static thread_local HWND lastWindow=nullptr;
    if(h!=lastWindow){legacyRasterizer.clearCache();lastWindow=h;}
    if(lines.empty()||rect.right<1||rect.bottom<1){legacyRasterizer.resetSignature();ShowWindow(h,SW_HIDE);SetWindowTextW(h,L"");return;}
    const int width=rect.right,height=rect.bottom;
    const UINT dpi=layoutDpi(h);
    bool unchanged=false;
    if(!legacyRasterizer.renderToDib(width,height,dpi,lines,view,unchanged))return;
    if(unchanged){ShowWindow(h,SW_SHOWNOACTIVATE);return;}
    HDC screen=GetDC(nullptr),memory=CreateCompatibleDC(screen);
    auto previousObject=SelectObject(memory,legacyRasterizer.cachedBitmap_);
    SIZE dimensions{width,height};POINT origin{};BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
    if(UpdateLayeredWindow(h,screen,nullptr,&dimensions,memory,&origin,0,&blend,ULW_ALPHA)){
        SetWindowTextW(h,L"subtitle");
        ShowWindow(h,SW_SHOWNOACTIVATE);
        if(!GetPropW(h,L"subtitle.logged")){
            log::info("subtitle",std::format("layered update succeeded extent={}x{} lines={}",width,height,lines.size()));
            SetPropW(h,L"subtitle.logged",HANDLE(1));
        }
    }else{
        legacyRasterizer.resetSignature();
        if(!GetPropW(h,L"subtitle.error")){
            log::error("subtitle",std::format("UpdateLayeredWindow failed error={}",GetLastError()));
            SetPropW(h,L"subtitle.error",HANDLE(1));
        }
    }
    SelectObject(memory,previousObject);DeleteDC(memory);ReleaseDC(nullptr,screen);
}
} // namespace veyra::ui
