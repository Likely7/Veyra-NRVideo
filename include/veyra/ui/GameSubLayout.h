// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "veyra/engine/PreviewView.h"
#include <string_view>

namespace veyra::ui {

enum class GameSubPosition { BelowOfficial = 0, Top = 1, AboveOfficial = 2 };
enum class GameSubSource { Unknown, Radio, Podcast, Police, Npc };

constexpr std::wstring_view gameSubSourceLabel(GameSubSource source) {
    switch(source) {
    case GameSubSource::Radio: return L"\u7535\u53f0:\u00a0";
    case GameSubSource::Podcast: return L"\u64ad\u5ba2:\u00a0";
    default: return {};
    }
}

struct GameSubAppearance {
    int size = 1;  // 0 = small, 1 = medium, 2 = large
    GameSubPosition position = GameSubPosition::BelowOfficial;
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
    constexpr float sizes[] = {24.f,27.f,32.f};
    const float fontPx = sizes[std::clamp(style.size,0,2)] * std::min(h/1080.f,w/1920.f);
    const float left=x+.10f*w, right=x+.90f*w, first=y+.08f*h;
    const float limit=std::min(y+h,ch-controlsPx);
    // PS5 subtitle preview: glyphs at 82–84% of picture height. Reserve
    // 76–86% for native lines, including bigger or wrapped captions.
    constexpr float reservedStart=.76f, reservedEnd=.86f, gap=.012f;
    float nativeTop=y+reservedStart*h,nativeBottom=y+reservedEnd*h;
    if(!(preview.quarterTurns()&1)) {
        const float a=preview.displayPoint(.5f,reservedStart,cw,ch,iw,ih).second;
        const float b=preview.displayPoint(.5f,reservedEnd,cw,ch,iw,ih).second;
        if(std::max(a,b)>y&&std::min(a,b)<y+h) {
            nativeTop=std::min(a,b);
            nativeBottom=std::max(a,b);
        }
    }
    if(style.position==GameSubPosition::Top)
        return {left,first,right,std::min({limit,first+.28f*h,nativeTop-gap*h}),fontPx};
    if(style.position==GameSubPosition::AboveOfficial) {
        const float bottom=std::min(limit,nativeTop-gap*h);
        return {left,std::max(first,bottom-.28f*h),right,bottom,fontPx};
    }
    const float bottom=std::min(limit,y+.95f*h);
    return {left,std::max({first,bottom-.28f*h,nativeBottom+gap*h}),right,bottom,fontPx};
}

} // namespace veyra::ui
