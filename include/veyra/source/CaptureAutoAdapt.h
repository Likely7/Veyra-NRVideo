#pragma once
// One-click adaptation (capture page): pick capture formats for the monitor Veyra is shown on.
// Pure logic over the card's enumerated formats; no device or UI access, so every card
// class can be unit-tested with a synthetic format list (tests/unit/CaptureAutoAdaptTests.cpp).
//
// Rules (user, 2026-11-29):
//  - never MJPEG while an uncompressed format can do the job; MJPEG only as a flagged last resort;
//  - prefer 60 fps capture: a 30 fps game is captured at 60 and de-duplicated to 30 (60->30 or
//    auto dedup), which is lower latency than a 30 fps capture mode;
//  - P010 / 10-bit formats are tied to HDR · PQ, every SDR plan to automatic colour, so a
//    per-device colour override from an earlier session cannot leave the picture grey or neon;
//  - "SDR High Spec" means RGB (4:4:4);
//  - a 4K monitor on a card that only does 4K30 gets both: 2K60 (low latency) and 4K30 (native).
// Card tiers this was written against: MS2131-class (1080p60, 2K30), 5G USB (ITE/Realtek:
// 4K30 / 2K60 NV12), 10G USB (4K60 NV12, 2K60 HDR/RGB), PCIe / 20G FPGA (4K60 in every format).
#include "veyra/source/CaptureFormatSelection.h"
#include <algorithm>
#include <cmath>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace veyra::source {

enum class CaptureAdaptChroma { Yuv420, Yuv422, Rgb, Compressed, Unknown };
struct CaptureAdaptPixel {
    CaptureAdaptChroma chroma=CaptureAdaptChroma::Unknown;
    bool tenBit=false;
    int preference=99;      // lower is better inside one chroma/bit-depth group
};
inline CaptureAdaptPixel captureAdaptPixel(std::wstring_view pixel) {
    std::wstring p(pixel);
    for (auto& c : p) if (c >= L'a' && c <= L'z') c -= L'a' - L'A';
    struct Row { const wchar_t* name; CaptureAdaptChroma chroma; bool tenBit; int preference; };
    static constexpr Row rows[] = {
        {L"NV12", CaptureAdaptChroma::Yuv420, false, 0}, {L"NV21", CaptureAdaptChroma::Yuv420, false, 1},
        {L"I420", CaptureAdaptChroma::Yuv420, false, 2}, {L"IYUV", CaptureAdaptChroma::Yuv420, false, 2},
        {L"YV12", CaptureAdaptChroma::Yuv420, false, 3},
        {L"YUY2", CaptureAdaptChroma::Yuv422, false, 0}, {L"UYVY", CaptureAdaptChroma::Yuv422, false, 1},
        {L"HDYC", CaptureAdaptChroma::Yuv422, false, 1}, {L"YVYU", CaptureAdaptChroma::Yuv422, false, 2},
        {L"RGB32", CaptureAdaptChroma::Rgb, false, 0}, {L"ARGB32", CaptureAdaptChroma::Rgb, false, 1},
        {L"RGB24", CaptureAdaptChroma::Rgb, false, 2},
        // HDR 10-bit priority: 4:2:2 (Y210/P210) strictly preferred over 4:2:0 (P010/P016).
        {L"Y210", CaptureAdaptChroma::Yuv422, true, 0}, {L"P210", CaptureAdaptChroma::Yuv422, true, 1},
        {L"P010", CaptureAdaptChroma::Yuv420, true, 2}, {L"P016", CaptureAdaptChroma::Yuv420, true, 3},
        {L"MJPEG", CaptureAdaptChroma::Compressed, false, 0}, {L"MJPG", CaptureAdaptChroma::Compressed, false, 0},
        {L"H264", CaptureAdaptChroma::Compressed, false, 5}, {L"HEVC", CaptureAdaptChroma::Compressed, false, 6},
        {L"H265", CaptureAdaptChroma::Compressed, false, 6},
    };
    for (const auto& r : rows) if (p == r.name) return {r.chroma, r.tenBit, r.preference};
    return {};
}

struct CaptureAdaptDisplay {
    unsigned width=0, height=0;   // physical pixels of the monitor Veyra is on
    double refreshHz=0;
    bool hdr=false;               // Windows HDR on for that monitor
    bool hdrKnown=false;
};

enum class CaptureAdaptGame { Unknown=0, Stable60=1, Stable30=2, Unstable30=3 };
// Content-rate value for EnhancementSettings::content (Transport 0, Auto 1, 60->30 compatible 5,
// 60->30 original 6) for a game type at the plan's capture rate. Only 50/60 Hz capture can be
// halved; a 30 fps capture or a 120 Hz high-refresh plan keeps every frame.
inline int captureAdaptContentRate(CaptureAdaptGame game, double captureFps) {
    const bool sixty = (captureFps > 47.0 && captureFps < 62.0);
    // 120 Hz capture: auto dedup keeps a 120 fps game whole and drops the repeats of a 60/30 one.
    if (!sixty) return captureFps >= 90.0 ? 1 : 0;
    switch (game) {
    case CaptureAdaptGame::Stable60: return 0;
    case CaptureAdaptGame::Stable30: return 6;
    case CaptureAdaptGame::Unstable30: return 5;
    case CaptureAdaptGame::Unknown: break;
    }
    return 1;
}

enum class CaptureAdaptTier { Unknown, Entry1080p60, Usb5G, Usb10G, Flagship };

struct CaptureAdaptPlan {
    std::string id;               // "low-latency", "hdr", "native", "rgb", "high-refresh", "light", "mjpeg"
    const CaptureFormat* format=nullptr;
    int colorSpace=0;             // CaptureColorOverride space: 0 auto, 1 HDR PQ
    int latency=0;                // 0 low, 1 medium (RGB / 30 fps / 4:2:2 10-bit), 2 high (MJPEG)
    bool recommended=false;
    bool available=true;          // false: shown greyed (HDR plan while Windows HDR is off)
    std::string unavailableReason;// "windows-hdr-off"
    CaptureAdaptPixel pixel{};
};

struct CaptureAdaptResult {
    CaptureAdaptTier tier=CaptureAdaptTier::Unknown;
    unsigned targetHeight=1080;   // the resolution class matched to the monitor
    unsigned maxHeight60=0, maxHeight30=0; // best uncompressed 60 / 30 fps heights
    bool tenBit60=false, rgb60=false;
    std::vector<CaptureAdaptPlan> plans;
};

namespace detail {
inline bool usable(const CaptureFormat& f) {
    return f.supported && !f.interlaced && !f.automatic && f.width > 0 && f.height > 0 && f.fps > 0;
}
inline bool nearRate(double fps, double rate) { return std::abs(fps - rate) <= rate * 0.02; }
inline bool sixty(double fps) { return nearRate(fps, 60.0) || nearRate(fps, 59.94); }
inline bool thirty(double fps) { return nearRate(fps, 30.0) || nearRate(fps, 29.97); }
inline bool highRefresh(double fps) { return fps >= 118.0 && fps <= 145.0; }
// Resolution classes are matched by height; 16:9 widths are preferred inside one class.
inline unsigned heightClass(unsigned height) {
    if (height >= 2160) return 2160;
    if (height >= 1440) return 1440;
    if (height >= 1080) return 1080;
    if (height >= 720) return 720;
    return height;
}
inline bool sixteenNine(const CaptureFormat& f) { return f.width * 9 == f.height * 16; }

struct Pick {
    const CaptureFormat* format=nullptr;
    CaptureAdaptPixel pixel{};
};
// Score: wider-than-needed classes are never chosen; inside a class prefer 16:9, the pixel
// preference, an exact integer rate (60.000 over 59.94) and finally the driver default.
template<class Pred>
inline Pick best(std::span<const CaptureFormat> formats, unsigned heightClassWanted, Pred&& pred) {
    Pick out;
    double bestScore = 1e18;
    for (const auto& f : formats) {
        if (!usable(f) || heightClass(f.height) != heightClassWanted) continue;
        const auto px = captureAdaptPixel(f.pixel);
        if (!pred(f, px)) continue;
        double score = (sixteenNine(f) ? 0 : 1000) + px.preference * 10.0 +
                       (std::abs(f.fps - std::round(f.fps)) < 0.01 ? 0 : 1) + (f.driverCurrent ? 0 : 0.5);
        if (score < bestScore) { bestScore = score; out = {&f, px}; }
    }
    return out;
}
// Highest class <= ceiling that has a match.
template<class Pred>
inline Pick bestDown(std::span<const CaptureFormat> formats, unsigned ceiling, Pred&& pred) {
    for (unsigned h : {2160u, 1440u, 1080u, 720u}) {
        if (h > ceiling) continue;
        if (auto p = best(formats, h, pred); p.format) return p;
    }
    return {};
}
inline bool uncompressed8(const CaptureAdaptPixel& p) {
    return !p.tenBit && (p.chroma == CaptureAdaptChroma::Yuv420 || p.chroma == CaptureAdaptChroma::Yuv422);
}
}

inline unsigned captureAdaptTargetHeight(const CaptureAdaptDisplay& display) {
    // Capturing above the monitor only costs GPU time; an unknown monitor is treated as 1080p.
    if (!display.height) return 1080;
    const unsigned h = std::min(display.width ? display.width * 9 / 16 : display.height, display.height);
    if (h >= 2000) return 2160;
    if (h >= 1350) return 1440;
    return 1080;
}

inline CaptureAdaptResult planCaptureAdapt(std::span<const CaptureFormat> formats, const CaptureAdaptDisplay& display) {
    using namespace detail;
    CaptureAdaptResult result;
    result.targetHeight = captureAdaptTargetHeight(display);
    const unsigned target = result.targetHeight;

    auto yuv420at = [](double rate) { return [rate](const CaptureFormat& f, const CaptureAdaptPixel& p) {
        return nearRate(f.fps, rate) || (rate == 60.0 && sixty(f.fps)) || (rate == 30.0 && thirty(f.fps)) ?
               (!p.tenBit && p.chroma == CaptureAdaptChroma::Yuv420) : false; }; };
    auto yuv8at = [](bool sixtyRate) { return [sixtyRate](const CaptureFormat& f, const CaptureAdaptPixel& p) {
        return (sixtyRate ? sixty(f.fps) : thirty(f.fps)) && uncompressed8(p); }; };
    auto tenBitAt = [](bool sixtyRate) { return [sixtyRate](const CaptureFormat& f, const CaptureAdaptPixel& p) {
        return (sixtyRate ? sixty(f.fps) : thirty(f.fps)) && p.tenBit &&
               (p.chroma == CaptureAdaptChroma::Yuv420 || p.chroma == CaptureAdaptChroma::Yuv422); }; };
    auto rgbAt = [](bool sixtyRate) { return [sixtyRate](const CaptureFormat& f, const CaptureAdaptPixel& p) {
        return (sixtyRate ? sixty(f.fps) : thirty(f.fps)) && p.chroma == CaptureAdaptChroma::Rgb; }; };
    auto anyUncompressed = [](bool sixtyRate) { return [sixtyRate](const CaptureFormat& f, const CaptureAdaptPixel& p) {
        return (sixtyRate ? sixty(f.fps) : thirty(f.fps)) && p.chroma != CaptureAdaptChroma::Compressed &&
               p.chroma != CaptureAdaptChroma::Unknown; }; };

    // Card capability (uncompressed only), used for the tier label and plan choices.
    for (unsigned h : {2160u, 1440u, 1080u, 720u}) {
        if (!result.maxHeight60 && best(formats, h, anyUncompressed(true)).format) result.maxHeight60 = h;
        if (!result.maxHeight30 && best(formats, h, anyUncompressed(false)).format) result.maxHeight30 = h;
    }
    const bool fourK60Rich = best(formats, 2160, tenBitAt(true)).format || best(formats, 2160, rgbAt(true)).format ||
        best(formats, 2160, [](const CaptureFormat& f, const CaptureAdaptPixel& p) {
            return sixty(f.fps) && !p.tenBit && p.chroma == CaptureAdaptChroma::Yuv422; }).format;
    result.tenBit60 = bestDown(formats, 2160, tenBitAt(true)).format != nullptr;
    result.rgb60 = bestDown(formats, 2160, rgbAt(true)).format != nullptr;
    if (result.maxHeight60 >= 2160) result.tier = fourK60Rich ? CaptureAdaptTier::Flagship : CaptureAdaptTier::Usb10G;
    else if (result.maxHeight60 >= 1440 && result.maxHeight30 >= 2160) result.tier = CaptureAdaptTier::Usb5G;
    else if (result.maxHeight60 >= 1080) result.tier = CaptureAdaptTier::Entry1080p60;

    auto add = [&](CaptureAdaptPlan plan) {
        if (!plan.format) return;
        for (const auto& p : result.plans) if (p.format == plan.format && p.colorSpace == plan.colorSpace) return;
        result.plans.push_back(std::move(plan));
    };

    // 1. Low latency (recommended): 8-bit 4:2:0 at 60, else 4:2:2 at 60, at the highest class
    //    up to the monitor; else any uncompressed 60 (RGB); else nothing here.
    Pick low = bestDown(formats, target, yuv420at(60.0));
    if (!low.format) low = bestDown(formats, target, yuv8at(true));
    if (!low.format) low = bestDown(formats, target, rgbAt(true));
    if (low.format)
        add({"low-latency", low.format, 0, low.pixel.chroma == CaptureAdaptChroma::Rgb ? 1 : 0, true, true, {}, low.pixel});

    // 2. HDR: 10-bit at 60 at the highest class up to the monitor (preferring Y210/P210 4:2:2
    //    over P010/P016 4:2:0), falling back to 4K 10-bit on <4K displays when only 4K offers
    //    HDR or higher 4:2:2 spec, else 10-bit 30. Always HDR · PQ.
    Pick hdr = bestDown(formats, target, tenBitAt(true));
    if (target < 2160) {
        Pick hdr4k = best(formats, 2160, tenBitAt(true));
        if (hdr4k.format && (!hdr.format || (hdr4k.pixel.chroma == CaptureAdaptChroma::Yuv422 && hdr.pixel.chroma != CaptureAdaptChroma::Yuv422)))
            hdr = hdr4k;
    }
    if (!hdr.format) hdr = bestDown(formats, std::max(target, 2160u), tenBitAt(false));
    if (hdr.format) {
        CaptureAdaptPlan plan{"hdr", hdr.format, 1, hdr.pixel.chroma == CaptureAdaptChroma::Yuv422 || thirty(hdr.format->fps) ? 1 : 0,
                              false, true, {}, hdr.pixel};
        if (display.hdrKnown && !display.hdr) { plan.available = false; plan.unavailableReason = "windows-hdr-off"; }
        add(std::move(plan));
    }

    // 2b. 4K supersampling option on 2K / 1080p monitors when the card supports uncompressed 4K:
    //     do not artificially cap users to their monitor's height when 4K capture is available.
    if (target < 2160 && (result.maxHeight60 >= 2160 || result.maxHeight30 >= 2160)) {
        Pick super4k = best(formats, 2160, yuv420at(60.0));
        if (!super4k.format) super4k = best(formats, 2160, yuv8at(true));
        if (!super4k.format) super4k = best(formats, 2160, rgbAt(true));
        if (!super4k.format) super4k = best(formats, 2160, yuv420at(30.0));
        if (!super4k.format) super4k = best(formats, 2160, yuv8at(false));
        if (super4k.format) {
            const int lat = thirty(super4k.format->fps) || super4k.pixel.chroma == CaptureAdaptChroma::Rgb ? 1 : 0;
            add({"supersample-4k", super4k.format, 0, lat, false, true, {}, super4k.pixel});
        }
    }

    // 3. Native resolution at 30 fps when 60 fps only exists below the monitor's class
    //    (5G card on a 4K monitor: 2K60 above, 4K30 here).
    if (!low.format || heightClass(low.format->height) < target) {
        Pick native = best(formats, target, yuv420at(30.0));
        if (!native.format) native = best(formats, target, yuv8at(false));
        if (native.format) add({"native", native.format, 0, 1, !low.format, true, {}, native.pixel});
    }

    // 4. SDR high spec: RGB 4:4:4 (RGB32/ARGB32 strictly preferred over RGB24) at 60 up to
    //    the monitor (or 4K if 4K offers RGB32 while the monitor class does not), else RGB 30.
    Pick rgb = bestDown(formats, target, rgbAt(true));
    if (target < 2160) {
        Pick rgb4k = best(formats, 2160, rgbAt(true));
        if (rgb4k.format && (!rgb.format || rgb4k.pixel.preference < rgb.pixel.preference))
            rgb = rgb4k;
    }
    if (!rgb.format) rgb = bestDown(formats, std::max(target, 2160u), rgbAt(false));
    if (rgb.format) add({"rgb", rgb.format, 0, 1, false, true, {}, rgb.pixel});

    // 5. High refresh: 120-144 fps uncompressed 8-bit on a >= 115 Hz monitor (120 fps console modes).
    if (display.refreshHz >= 115.0) {
        Pick hi = bestDown(formats, target, [](const CaptureFormat& f, const CaptureAdaptPixel& p) {
            return highRefresh(f.fps) && uncompressed8(p); });
        if (hi.format && heightClass(hi.format->height) >= 1080) add({"high-refresh", hi.format, 0, 0, false, true, {}, hi.pixel});
    }

    // 6. Lighter load: on a 4K monitor with a 4K60 plan, also offer 2K60 (about half the GPU work
    //    for every effect after capture).
    if (low.format && heightClass(low.format->height) >= 2160) {
        Pick light = best(formats, 1440, yuv420at(60.0));
        if (!light.format) light = best(formats, 1440, yuv8at(true));
        if (light.format) add({"light", light.format, 0, 0, false, true, {}, light.pixel});
    }

    // 7. MJPEG only when nothing uncompressed reaches 720p at 30 fps or more.
    const bool anyUncompressedPlan = std::any_of(result.plans.begin(), result.plans.end(), [](const CaptureAdaptPlan& p) {
        return p.pixel.chroma != CaptureAdaptChroma::Compressed; });
    if (!anyUncompressedPlan) {
        auto mjpeg = [](bool sixtyRate) { return [sixtyRate](const CaptureFormat& f, const CaptureAdaptPixel& p) {
            return (sixtyRate ? sixty(f.fps) : thirty(f.fps)) && p.chroma == CaptureAdaptChroma::Compressed; }; };
        Pick m = bestDown(formats, target, mjpeg(true));
        if (!m.format) m = bestDown(formats, target, mjpeg(false));
        if (m.format) add({"mjpeg", m.format, 0, 2, true, true, {}, m.pixel});
    }
    // Exactly one recommendation, first in the list.
    if (!result.plans.empty()) {
        auto rec = std::find_if(result.plans.begin(), result.plans.end(), [](const CaptureAdaptPlan& p) { return p.recommended && p.available; });
        if (rec == result.plans.end()) rec = std::find_if(result.plans.begin(), result.plans.end(), [](const CaptureAdaptPlan& p) { return p.available; });
        for (auto& p : result.plans) p.recommended = false;
        if (rec != result.plans.end()) { rec->recommended = true; std::rotate(result.plans.begin(), rec, rec + 1); }
    }
    return result;
}
}
