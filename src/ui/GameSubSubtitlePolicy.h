#pragma once

#include <algorithm>

namespace veyra::ui {

enum class GameSubDisplayMode { TranslationFirst = 0, OriginalOnly = 1, Bilingual = 2 };
enum class SupplementalCaption { LiveTranslation, None, GameSubOriginal, GameSubTranslated, GameSubBilingual };

constexpr int gameSubOffsetLimitMs = 5000;

constexpr int clampGameSubOffsetMs(int offsetMs) {
    return std::clamp(offsetMs, -gameSubOffsetLimitMs, gameSubOffsetLimitMs);
}

constexpr GameSubDisplayMode validatedGameSubDisplayMode(int value) {
    if (value == static_cast<int>(GameSubDisplayMode::OriginalOnly)) return GameSubDisplayMode::OriginalOnly;
    if (value == static_cast<int>(GameSubDisplayMode::Bilingual)) return GameSubDisplayMode::Bilingual;
    return GameSubDisplayMode::TranslationFirst;
}

constexpr bool gameSubPlaybackAllowed(bool running, bool image, bool failed, bool opening, bool playing) {
    return running && !image && !failed && !opening && playing;
}

// In-swapchain D3D12 overlay with software offscreen rasterization uses no
// external HWND and no separate GPU device, so fullscreen Auto -> Realtime
// stays at full speed without starving DWM. Capping to High is only needed
// when an external overlay HWND or a separate QRhi GPU device is active.
constexpr bool gameSubProtectGpuPriority(bool automatic, bool enabled, bool playingVideo,
                                         bool radio, bool npc, bool lyrics, bool police,
                                         bool externalOrSeparateGpuOverlay = true) {
    return automatic && enabled && playingVideo && externalOrSeparateGpuOverlay &&
           (radio || npc || lyrics || police);
}

constexpr SupplementalCaption supplementalCaption(bool gameSub, bool playing, bool original, bool translated,
                                                  GameSubDisplayMode display = GameSubDisplayMode::TranslationFirst) {
    if (!gameSub) return SupplementalCaption::LiveTranslation;
    if (!playing) return SupplementalCaption::None;
    if (display != GameSubDisplayMode::OriginalOnly && translated) {
        if (display == GameSubDisplayMode::Bilingual && original) return SupplementalCaption::GameSubBilingual;
        return SupplementalCaption::GameSubTranslated;
    }
    return original ? SupplementalCaption::GameSubOriginal : SupplementalCaption::None;
}

} // namespace veyra::ui
