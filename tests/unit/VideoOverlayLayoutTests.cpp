// SPDX-License-Identifier: GPL-3.0-only
#include "veyra/ui/VideoOverlayLayout.h"
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace veyra;
static int checks = 0;
void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
    ++checks;
}
bool near(float a, float b) { return std::abs(a-b)<.02f; }
int main() {
    engine::PreviewView preview;
    ui::GameSubAppearance style;
    auto layout = [&](float w,float h,float dpr=1,float inset=0) {
        return ui::makeVideoOverlayLayout(preview,w,h,1920,1080,dpr,inset,style);
    };
    auto full=layout(1920,1080);
    check(near(full.video[0],0)&&near(full.video[1],0)&&near(full.video[2],1920)&&near(full.video[3],1080),"full picture");
    check(near(full.caption.top,941.76f)&&near(full.caption.bottom,1026),"below native caption reserve");
    check(near(full.caption.fontPx,27),"medium font");
    auto letterbox=layout(960,640);
    check(near(letterbox.video[1],50)&&near(letterbox.video[3],540),"letterbox excluded");
    check(letterbox.caption.top>=50+540*.872f-.02f&&letterbox.caption.bottom<=590,"letterbox caption inside picture");
    auto dpi=layout(960,640,1.5f);
    for(int i=0;i<4;++i) check(near(dpi.video[i],letterbox.video[i]),"DPI logical picture invariant");
    check(near(dpi.caption.top,letterbox.caption.top)&&near(dpi.caption.fontPx,letterbox.caption.fontPx),"DPI logical text invariant");
    auto controls=layout(1920,1080,1.5f,100);
    check(near(controls.caption.bottom,980),"controls inset remains logical pixels");
    check(!layout(1920,1080,1,200).caption.visible(),"no room hides subtitle rather than overlapping native band");
    style.position=ui::GameSubPosition::Top;
    auto top=layout(1920,1080);
    check(near(top.caption.top,86.4f)&&top.caption.bottom<1080*.76f,"top slot");
    style.position=ui::GameSubPosition::AboveOfficial;
    auto above=layout(1920,1080);
    check(near(above.caption.bottom,807.84f),"above native slot");
    preview.zoom=2;
    auto zoom=layout(960,540);
    check(near(zoom.video[2],960)&&near(zoom.video[3],540),"zoom clips to viewport");
    preview.centerX=4;
    check(layout(960,540).video[2]==0,"offscreen picture hidden");
    preview={};preview.rotationDegrees=90;
    auto rotated=layout(1920,1080);
    check(near(rotated.video[2],607.5f)&&near(rotated.video[0],656.25f)&&near(rotated.video[3],1080),"rotated portrait bounds");
    preview={};preview.mode=engine::PreviewView::kAdaptiveWideMode;
    auto wide=layout(2560,1080);
    check(near(wide.video[2],2560)&&near(wide.video[3],1080),"adaptive wide bounds");
    preview={};preview.mode=1;
    auto native=layout(1280,720,2);
    check(near(native.video[0],160)&&near(native.video[1],90)&&near(native.video[2],960)&&near(native.video[3],540),"native pixel geometry respects DPR");
    check(layout(0,720).video[2]==0&&layout(1280,720,0).video[2]==0,"invalid viewport hidden");
    check(layout(1280,720,NAN).video[2]==0,"nonfinite DPR hidden");
    std::cout<<"Passed "<<checks<<" video overlay geometry checks\n";
}
