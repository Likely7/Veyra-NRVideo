// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "GameSubLayout.h"
#include <array>

namespace veyra::ui {
struct VideoOverlayLayout {
    std::array<float,4> video{}; // logical x/y/width/height in the video viewport
    GameSubBand caption{};      // logical pixels, including font size
};
inline VideoOverlayLayout makeVideoOverlayLayout(const engine::PreviewView& preview,
    float width,float height,float imageWidth,float imageHeight,float ratio,
    float controlsInset,GameSubAppearance appearance) {
    if (!(std::isfinite(ratio) && ratio>0 && width>0 && height>0 && imageWidth>0 && imageHeight>0)) return {};
    const float cw=width*ratio,ch=height*ratio;
    const auto [x0,y0]=preview.displayPoint(0,0,cw,ch,imageWidth,imageHeight);
    const auto [x1,y1]=preview.displayPoint(1,1,cw,ch,imageWidth,imageHeight);
    const float left=std::max(0.f,std::min(x0,x1)),top=std::max(0.f,std::min(y0,y1));
    const float right=std::min(cw,std::max(x0,x1)),bottom=std::min(ch,std::max(y0,y1));
    if (!(right>left && bottom>top)) return {};
    auto band=gameSubBand(preview,cw,ch,imageWidth,imageHeight,controlsInset*ratio,appearance);
    band.left/=ratio;band.top/=ratio;band.right/=ratio;band.bottom/=ratio;band.fontPx/=ratio;
    return {{left/ratio,top/ratio,(right-left)/ratio,(bottom-top)/ratio},band};
}
} // namespace veyra::ui
