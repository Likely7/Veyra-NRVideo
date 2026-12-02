// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "veyra/engine/PreviewView.h"

namespace veyra::ui {

struct GameSubAppearance {
    int size = 1;  // 0 = small, 1 = medium, 2 = large
    bool top = false;
    bool operator==(const GameSubAppearance&) const = default;
};

struct GameSubBand {
    float left{}, top{}, right{}, bottom{}, fontPx{};
    bool visible() const { return right > left && bottom > top && fontPx >= 1.f; }
};

// Physical pixels of the displayed picture, independent of desktop DPI.
inline GameSubBand gameSubBand(const engine::PreviewView& preview, float cw, float ch,
                               float iw, float ih, float controlsPx, GameSubAppearance style) {
    if (!(cw > 0 && ch > 0 && iw > 0 && ih > 0)) return {};
    const auto [x0,y0] = preview.displayPoint(0, 0, cw, ch, iw, ih);
    const auto [x1,y1] = preview.displayPoint(1, 1, cw, ch, iw, ih);
    const float x = std::max(0.f, std::min(x0,x1)), y = std::max(0.f, std::min(y0,y1));
    const float w = std::min(cw, std::max(x0,x1)) - x, h = std::min(ch, std::max(y0,y1)) - y;
    if (!(w > 0 && h > 0)) return {};
    constexpr float sizes[] = {24.f,30.f,38.f};
    const float fontPx = sizes[std::clamp(style.size,0,2)] * std::min(h/1080.f,w/1920.f);
    if (!style.top) {
        // Fit against the visible picture, with 5% below the caption and room
        // for Veyra's playback controls when they cover that part of the picture.
        const float bottom = std::min(y + .95f*h, ch-controlsPx);
        return {x + .10f*w, std::max(y + .08f*h,bottom-.28f*h), x + .90f*w, bottom, fontPx};
    }
    constexpr float hudStart = .70f;
    const auto [xs,ys] = preview.displayPoint(1, hudStart, cw, ch, iw, ih);
    const float first = std::max(y + .08f*h, std::min(y0,ys));
    const float last = std::min({y + hudStart*h, std::max(y0,ys), ch-controlsPx});
    return {
        std::max(x + .10f*w, std::min(x0,xs)),
        first,
        std::min(x + .90f*w, std::max(x0,xs)),
        std::min(last,first+.28f*h),
        fontPx
    };
}

} // namespace veyra::ui
