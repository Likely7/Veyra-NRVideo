#pragma once

// Layered subtitle overlay. One cue can carry several lines and a full style
// (font/size/colour/outline/shadow/background/alignment) coming from ASS/SSA or
// from the viewer's global preferences. Primary and secondary (dual language)
// lines are stacked bottom-up by the caller.
#include <windows.h>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "veyra/engine/GpuOverlay.h"
#include "veyra/engine/Subtitles.h"
#include "veyra/engine/PreviewView.h"
#include "veyra/ui/GameSubLayout.h"

namespace veyra::ui {
class AssSubtitleRenderer;
struct SubtitleLine {
    std::wstring text;                 // '\n' separated
    engine::SubtitleStyle style;
    int alignOverride=0;               // {\anN}, 0 = style alignment
    double posX=-1,posY=-1;            // {\pos(x,y)} normalised to 0..1 (or -1)
    bool secondary=false;
    std::shared_ptr<const engine::SubtitleBitmapFrame> bitmap;
    // ASS/SSA track drawn by libass (builds that link it): the whole script is
    // rendered at assTimeMs inside the video area; `text` is only diagnostics.
    std::shared_ptr<const engine::SubtitleAssData> ass;
    double assTimeMs=0;
    bool liveCaption=false;
    GameSubSource gameSubSource = GameSubSource::Unknown;
    std::wstring gameSubSourceLabelOverride;
    int maximumLines=0;                // Live captions may ellipsize to this many lines.
    std::optional<double> scaleOverride;
    std::optional<double> shadowOffset; // logical pixels. 0 explicitly disables the shadow.
};
struct SubtitleView {
    double liveX=-1,liveY=-1;          // Normalized position of the entire live-caption block.
    double scale=1.0;                  // viewer size multiplier
    std::wstring fontOverride;         // empty = keep the style font
    bool outline=true;
    bool background=false;
    int bottomMargin=0;                // extra logical pixels above the bar
    int blockGap=6;                    // gap between the two languages
    int targetLines=2;                 // used only by the explicit fit-to-lines option
    bool fitToLines=false;             // otherwise preserve authored/user font size
    engine::PreviewView preview;
    double videoWidth=0,videoHeight=0;
    std::optional<GameSubAppearance> gameSub; // Only applies to liveCaption lines, never to authored subtitles.
    int controlsInset=0;                      // Logical pixels covered by Veyra's playback controls.
};
class SubtitleRasterizer {
public:
    SubtitleRasterizer();
    ~SubtitleRasterizer();
    SubtitleRasterizer(const SubtitleRasterizer&) = delete;
    SubtitleRasterizer& operator=(const SubtitleRasterizer&) = delete;

    // Rasterizes lines into a tight-cropped premultiplied BGRA8 GpuOverlayImage.
    // Sets unchanged=true and leaves outImage untouched if signature is unchanged.
    // Sets outImage=nullptr (unchanged=false) when lines become empty.
    void rasterize(int width, int height, UINT dpi,
                   const std::vector<SubtitleLine>& lines, const SubtitleView& view,
                   std::shared_ptr<const engine::GpuOverlayImage>& outImage,
                   bool& unchanged);
    void clearCache();

private:
    friend void updateSubtitleOverlay(HWND,const std::vector<SubtitleLine>&,const SubtitleView&);
    bool renderToDib(int width, int height, UINT dpi,
                     const std::vector<SubtitleLine>& lines, const SubtitleView& view,
                     bool& unchanged);
    void resetSignature();

    std::wstring lastSignature_;
    std::vector<std::shared_ptr<const engine::SubtitleBitmapFrame>> lastBitmaps_;
    std::array<std::unique_ptr<AssSubtitleRenderer>, 2> assRenderers_;
    uint64_t assGeneration_ = 0;
    HBITMAP cachedBitmap_ = nullptr;
    void* cachedBits_ = nullptr;
    int cachedW_ = 0;
    int cachedH_ = 0;
    int lastDirtyTop_ = 0;
    int lastDirtyBottom_ = 0; // exclusive [lastDirtyTop_, lastDirtyBottom_)
    bool hadContent_ = false;
};

HWND createSubtitleOverlay(HWND parent);
void updateSubtitleOverlay(HWND,const std::vector<SubtitleLine>&,const SubtitleView&);
} // namespace veyra::ui
