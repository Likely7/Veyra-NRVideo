#include "../../src/ui/GameSubSubtitlePolicy.h"
#include "../../src/ui/GameSubDatabase.h"
#include "veyra/ui/GameSubLayout.h"

#include <cstdio>
#include <chrono>
#include <fstream>
#include <limits>

using namespace veyra::ui;

static bool gameSubDatabases() {
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() /
        (L"veyra-gamesub-\u5b57\u5e55-" + std::to_wstring(
            std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directory(root);
    const bool passed = [&] {
        constexpr std::wstring_view chs = L"Radio_library_CHS.sqlite";
        constexpr std::wstring_view cht = L"Radio_library_CHT.sqlite";
        constexpr std::wstring_view old = L"library.sqlite";
        struct Case { unsigned files; std::wstring_view simplified, traditional; };
        // Every installed-file combination, including the legacy library's
        // precedence over a mismatched script and two libraries coexisting.
        const Case cases[] = {
            {0, {}, {}}, {1, chs, chs}, {2, cht, cht}, {3, chs, cht},
            {4, old, old}, {5, chs, old}, {6, old, cht}, {7, chs, cht},
        };
        for (const auto& c : cases) {
            const auto dir = root / std::to_string(c.files);
            fs::create_directory(dir);
            if (c.files & 1) std::ofstream(dir / chs) << "simplified library";
            if (c.files & 2) std::ofstream(dir / cht) << "traditional library";
            if (c.files & 4) std::ofstream(dir / old) << "legacy library";
            if (findGameSubDatabase(dir, false).filename() != c.simplified ||
                findGameSubDatabase(dir, true).filename() != c.traditional) return false;
        }
        const auto onlyLegacy = root / "4";
        // A directory bearing a database name is not a usable index.
        fs::create_directory(onlyLegacy / chs);
        fs::create_directory(onlyLegacy / cht);
        if (findGameSubDatabase(onlyLegacy, false).filename() != old ||
            findGameSubDatabase(onlyLegacy, true).filename() != old) return false;
        const auto missing = root / "not-installed";
        if (!(findGameSubDatabase(missing, false).empty() &&
              findGameSubDatabase(missing, true).empty() && !fs::exists(missing))) return false;
        // Bundled app\GameSub fallback + persistent <portableRoot>\GameSub user override.
        const auto portableRoot = root / "portable";
        const auto appDir = portableRoot / "app";
        fs::create_directories(appDir / "GameSub" / "runtime");
        std::ofstream(appDir / "GameSub" / "runtime" / "python.exe") << "py";
        std::ofstream(appDir / "GameSub" / "engine.json") << "{}";
        std::ofstream(appDir / "GameSub" / chs) << "bundled chs";
        std::ofstream(appDir / "GameSub" / cht) << "bundled cht";
        const auto bundledOnly = resolveGameSubPaths(appDir, portableRoot, false);
        if (bundledOnly.runtimeRoot != appDir / "GameSub" ||
            bundledOnly.database != appDir / "GameSub" / chs) return false;
        const auto bundledTrad = resolveGameSubPaths(appDir, portableRoot, true);
        if (bundledTrad.database != appDir / "GameSub" / cht) return false;
        // Dropping a newer DB into <portableRoot>\GameSub overrides bundled DB while reusing bundled runtime.
        fs::create_directories(portableRoot / "GameSub");
        std::ofstream(portableRoot / "GameSub" / chs) << "user override chs";
        const auto overridden = resolveGameSubPaths(appDir, portableRoot, false);
        if (overridden.runtimeRoot != appDir / "GameSub" ||
            overridden.database != portableRoot / "GameSub" / chs) return false;
        // A persistent multi-resource manifest must win even when a bundled
        // legacy database exists; runtime fallback stays package-local.
        std::ofstream(portableRoot / "GameSub" / "resources.json") << "{}";
        const auto multi = resolveGameSubPaths(appDir, portableRoot, false);
        if (multi.resources != portableRoot / "GameSub" / "resources.json" ||
            multi.userRoot != portableRoot / "GameSub" ||
            multi.runtimeRoot != appDir / "GameSub") return false;
        fs::remove(portableRoot / "GameSub" / "resources.json");
        std::ofstream(appDir / "GameSub" / "resources.json") << "{}";
        const auto bundledMulti = resolveGameSubPaths(appDir, portableRoot, true);
        if (bundledMulti.resources != appDir / "GameSub" / "resources.json" ||
            bundledMulti.userRoot != appDir / "GameSub") return false;
        return true;
    }();
    std::error_code error;
    fs::remove_all(root, error);
    if (passed) std::puts("GameSub database filenames and language fallback passed");
    return passed;
}

static bool gameSubLayout() {
    using P = GameSubPosition;
    veyra::engine::PreviewView preview;
    auto band = [&](float w, float h, int size, P pos=P::BelowOfficial, float inset=0) {
        return gameSubBand(preview,w,h,1920,1080,inset,{size,pos});
    };
    auto near = [](float a, float b) { return std::abs(a-b)<.01f; };
    const auto s=band(1920,1080,0), m=band(1920,1080,1), l=band(1920,1080,2);
    if (!(s.fontPx==24 && m.fontPx==27 && l.fontPx==32 && near(l.bottom,1026)
          && near(s.bottom,l.bottom) && near(band(3840,2160,1).fontPx,54))) return false;
    const auto top=band(1920,1080,2,P::Top), above=band(1920,1080,2,P::AboveOfficial);
    if (!near(top.top,86.4f) || top.bottom>=above.top || !near(above.bottom,807.84f)
        || !near(l.top,941.76f) || band(1920,1080,1,P::BelowOfficial,400).visible()) return false;
    // A 16:9 picture in a 640x480 window begins at y=60 and ends at 420.
    if (!near(band(640,480,1).bottom,402) || !near(band(640,480,1,P::Top).top,88.8f)
        || !near(band(640,480,1,P::AboveOfficial).bottom,329.28f)
        || !near(band(640,480,1,P::BelowOfficial,90).bottom,390)) return false;
    // Reproject the native subtitle band when zoom and pan move it on-screen.
    preview.zoom=2; preview.centerY=.75f;
    if (!near(band(1920,1080,1).top,790.56f) ||
        !near(band(1920,1080,1,P::AboveOfficial).bottom,548.64f)) return false;
    preview.centerY=1;
    return !band(1920,1080,1,P::Top).visible() && near(band(1920,1080,1).bottom,513);
}

static bool gameSubPriorityProtection() {
    // Any enabled display channel caps Auto fullscreen Realtime to High when an
    // external overlay HWND or separate QRhi GPU device is active.
    for (unsigned channel = 1; channel < 16; ++channel) {
        const auto protectedFor = [&](bool automatic, bool enabled, bool playing, bool separateGpu) {
            return gameSubProtectGpuPriority(automatic, enabled, playing,
                                             channel & 1, channel & 2, channel & 4, channel & 8,
                                             separateGpu);
        };
        if (!protectedFor(true, true, true, true) || protectedFor(false, true, true, true) ||
            protectedFor(true, false, true, true) || protectedFor(true, true, false, true)) return false;
        // Default parameter preserves legacy external/separate-GPU protection.
        if (!gameSubProtectGpuPriority(true, true, true,
                                       channel & 1, channel & 2, channel & 4, channel & 8)) return false;
        // In-swapchain D3D12 overlay with software offscreen rasterization never caps Auto Realtime.
        if (protectedFor(true, true, true, false)) return false;
    }
    // Matching may stay on when all display channels are switched off.
    return !gameSubProtectGpuPriority(true, true, true, false, false, false, false, true) &&
           !gameSubProtectGpuPriority(true, true, true, false, false, false, false, false);
}

static bool gameSubCreditStallPolicy() {
    // 1. UI-thread stall (>250 ms gap between ticks) must be discounted so a paused GUI
    //    (window drag / modal dialog) does not falsely expire a healthy worker's credit (#708).
    long long lastTick = 1000;
    long long lastCredit = 1000;
    advanceGameSubCreditTick(1020, lastTick, lastCredit, true);
    if (lastCredit != 1000 || gameSubCreditTimedOut(1020, lastCredit, true)) return false;
    // Simulate a 4-second UI-thread modal stall: 3980 ms of GUI gap is discounted.
    advanceGameSubCreditTick(5020, lastTick, lastCredit, true);
    if (lastTick != 5020 || lastCredit != 4980 || gameSubCreditTimedOut(5020, lastCredit, true)) return false;
    // Normal 20 ms ticks after recovery accumulate real worker wait time and time out at 3000 ms.
    for (long long t = 5040; t <= 7960; t += 20) {
        advanceGameSubCreditTick(t, lastTick, lastCredit, true);
        if (gameSubCreditTimedOut(t, lastCredit, true)) return false;
    }
    advanceGameSubCreditTick(7980, lastTick, lastCredit, true);
    if (!gameSubCreditTimedOut(7980, lastCredit, true)) return false;
    // Without in-flight bytes, credit timeout never triggers.
    if (gameSubCreditTimedOut(100000, lastCredit, false)) return false;

    // 2. Bounded auto-restart: allows up to 3 restarts per 60 s window, then fails cleanly,
    //    and resets budget after 60 s of healthy operation.
    int restarts = 0;
    long long windowStart = 0;
    if (!allowGameSubAutoRestart(restarts, windowStart, 10000) || restarts != 1) return false;
    if (!allowGameSubAutoRestart(restarts, windowStart, 20000) || restarts != 2) return false;
    if (!allowGameSubAutoRestart(restarts, windowStart, 30000) || restarts != 3) return false;
    if (allowGameSubAutoRestart(restarts, windowStart, 40000)) return false;
    // After 60 s window expires, budget resets cleanly.
    if (!allowGameSubAutoRestart(restarts, windowStart, 70000) || restarts != 1) return false;
    return true;
}

int main() {
    auto caption = [](bool enabled, bool running, bool image, bool failed, bool opening,
                      bool playing, bool original, bool translated,
                      GameSubDisplayMode display = GameSubDisplayMode::TranslationFirst) {
        return supplementalCaption(enabled, gameSubPlaybackAllowed(running, image, failed, opening, playing),
                                   original, translated, display);
    };
    using Mode = SupplementalCaption;
    const bool passed = gameSubPriorityProtection() && gameSubCreditStallPolicy() && gameSubDatabases() && gameSubLayout() &&
        gameSubSourceLabel(GameSubSource::Unknown).empty() &&
        gameSubSourceLabel(GameSubSource::Radio) == L"\u7535\u53f0:\u00a0" &&
        gameSubSourceLabel(GameSubSource::Podcast) == L"\u64ad\u5ba2:\u00a0" &&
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
