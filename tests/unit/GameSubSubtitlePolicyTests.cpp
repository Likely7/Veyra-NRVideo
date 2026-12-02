#include "../../src/ui/GameSubSubtitlePolicy.h"
#include "veyra/ui/GameSubLayout.h"

#include <cstdio>
#include <limits>

using namespace veyra::ui;

static bool gameSubLayout() {
    veyra::engine::PreviewView preview;
    auto band = [&](float w, float h, int size, bool top=false, float inset=0) {
        return gameSubBand(preview,w,h,1920,1080,inset,{size,top});
    };
    auto near = [](float a, float b) { return std::abs(a-b)<.01f; };
    const auto s=band(1920,1080,0), m=band(1920,1080,1), l=band(1920,1080,2);
    if (!(s.fontPx==24 && m.fontPx==30 && l.fontPx==38 && near(l.bottom,1026)
          && near(s.bottom,l.bottom) && near(band(3840,2160,1).fontPx,60))) return false;
    const auto top=band(1920,1080,2,true);
    if (!near(top.top,86.4f) || top.bottom>=l.top || band(1920,1080,1,false,400).bottom>680) return false;
    // A 16:9 picture in a 640x480 window begins at y=60 and ends at 420.
    if (!near(band(640,480,1).bottom,402) || !near(band(640,480,1,true).top,88.8f)
        || !near(band(640,480,1,false,90).bottom,390)) return false;
    // Zoom/pan pins the lower caption to the visible picture, not the source HUD.
    preview.zoom=2; preview.centerY=.75f;
    if (!near(band(1920,1080,1).bottom,1026) || !band(1920,1080,1).visible()) return false;
    // The top setting retains its existing HUD guard.
    preview.centerY=1;
    return !band(1920,1080,1,true).visible() && near(band(1920,1080,1).bottom,513);
}

int main() {
    auto caption = [](bool enabled, bool running, bool image, bool failed, bool opening,
                      bool playing, bool original, bool translated,
                      GameSubDisplayMode display = GameSubDisplayMode::TranslationFirst) {
        return supplementalCaption(enabled, gameSubPlaybackAllowed(running, image, failed, opening, playing),
                                   original, translated, display);
    };
    using Mode = SupplementalCaption;
    const bool passed = gameSubLayout() &&
        // Existing translation retains its rendering path even while transport is paused.
        caption(false, true, false, false, false, false, true, true) == Mode::LiveTranslation &&
        // The finished translation has priority, with the original immediately usable.
        caption(true, true, false, false, false, true, true, true) == Mode::GameSubTranslated &&
        caption(true, true, false, false, false, true, true, false) == Mode::GameSubOriginal &&
        caption(true, true, false, false, false, true, true, true, GameSubDisplayMode::OriginalOnly) == Mode::GameSubOriginal &&
        caption(true, true, false, false, false, true, true, true, GameSubDisplayMode::Bilingual) == Mode::GameSubBilingual &&
        caption(true, true, false, false, false, true, true, false, GameSubDisplayMode::OriginalOnly) == Mode::GameSubOriginal &&
        caption(true, true, false, false, false, true, true, false, GameSubDisplayMode::Bilingual) == Mode::GameSubOriginal &&
        caption(true, true, false, false, false, true, false, true, GameSubDisplayMode::OriginalOnly) == Mode::None &&
        caption(true, true, false, false, false, true, false, true, GameSubDisplayMode::Bilingual) == Mode::GameSubTranslated &&
        // Lost lock publishes no caption; the old provider must not fill it in.
        caption(true, true, false, false, false, true, false, false) == Mode::None &&
        // Old text, even if present, is rejected across these transport transitions.
        caption(true, true, false, false, false, false, true, true) == Mode::None && // pause
        caption(true, true, false, false, true, true, true, true) == Mode::None &&   // source switch
        caption(true, false, false, false, false, false, true, true) == Mode::None && // stop
        caption(true, true, false, true, false, true, true, true) == Mode::None &&    // source failure
        caption(true, true, true, false, false, true, true, true) == Mode::None &&     // still image
        // Saved and typed offsets stay bounded and preserve the sign and ms precision.
        clampGameSubOffsetMs(std::numeric_limits<int>::min()) == -5000 &&
        clampGameSubOffsetMs(std::numeric_limits<int>::max()) == 5000 &&
        clampGameSubOffsetMs(-5000) == -5000 && clampGameSubOffsetMs(5000) == 5000 &&
        clampGameSubOffsetMs(137) == 137 && clampGameSubOffsetMs(-137) == -137 && clampGameSubOffsetMs(0) == 0 &&
        validatedGameSubDisplayMode(-1) == GameSubDisplayMode::TranslationFirst &&
        validatedGameSubDisplayMode(3) == GameSubDisplayMode::TranslationFirst;
    if (passed) std::puts("GameSub host caption policy passed");
    return passed ? 0 : 1;
}
