#include <windows.h>
#include <vector>
#include <iostream>
static std::vector<unsigned long> pixels;
static int imageWidth=0,imageHeight=0,updates=0;
static BOOL captureLayer(HWND,HDC,POINT*,SIZE* size,HDC source,POINT*,COLORREF,BLENDFUNCTION*,DWORD){
    DIBSECTION bitmap{};
    GetObjectW(GetCurrentObject(source,OBJ_BITMAP),sizeof(bitmap),&bitmap);
    imageWidth=size->cx;imageHeight=size->cy;++updates;
    auto* data=static_cast<unsigned long*>(bitmap.dsBm.bmBits);
    pixels.assign(data,data+size_t(imageWidth)*imageHeight);
    return TRUE;
}
#define UpdateLayeredWindow captureLayer
#include "../../apps/veyra/ui/SubtitleOverlay.cpp"
#undef UpdateLayeredWindow

int wmain(int argc,wchar_t** argv){
    using namespace veyra::ui;
    Gdiplus::GdiplusStartupInput input;ULONG_PTR token=0;
    if(Gdiplus::GdiplusStartup(&token,&input,nullptr)!=Gdiplus::Ok)return 1;
    HWND parent=CreateWindowExW(0,L"STATIC",L"overlay test",WS_OVERLAPPEDWINDOW,0,0,800,600,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    // Test executables do not carry the app's Windows 8+ manifest, which is
    // required for layered child windows. Use the same renderer in a popup.
    HWND registered=createSubtitleOverlay(parent);if(registered)DestroyWindow(registered);
    HWND overlay=CreateWindowExW(WS_EX_LAYERED,L"VeyraSubtitleOverlay",L"",WS_POPUP,0,0,640,480,parent,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!overlay)return 2;
    int failures=0;
    auto check=[&](bool ok,const char* name){std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';failures+=!ok;};
    SubtitleView view;view.outline=false;view.targetLines=0;
    SubtitleLine red,green;red.text=L"First subtitle";green.text=L"Second subtitle";
    red.style.size=green.style.size=28;red.style.primary=0xFFFF0000;green.style.primary=0xFF00FF00;
    for(int alignment:{2,5,8}){
        red.style.alignment=green.style.alignment=alignment;
        updateSubtitleOverlay(overlay,{red,green},view);
        int r0=480,r1=-1,g0=480,g1=-1;
        for(int y=0;y<imageHeight;++y)for(int x=0;x<imageWidth;++x){auto c=pixels[size_t(y)*imageWidth+x];int r=(c>>16)&255,g=(c>>8)&255;
            if(r>30&&r>2*g){r0=std::min(r0,y);r1=std::max(r1,y);}
            if(g>30&&g>2*r){g0=std::min(g0,y);g1=std::max(g1,y);}}
        check(r1>=r0&&g1>=g0&&(r1<g0||g1<r0),"top/middle/bottom cues do not overlap");
        std::cout<<"alignment="<<alignment<<" extent="<<imageWidth<<'x'<<imageHeight<<" red="<<r0<<','<<r1<<" green="<<g0<<','<<g1<<'\n';
        if(alignment==5)check(std::abs((std::min(r0,g0)+std::max(r1,g1))/2-240)<12,"middle group is centered");
    }
    // Compare real glyph raster heights, not just the setting used by the renderer.
    SubtitleLine stable;stable.text=L"HHHH";stable.style.size=28;stable.style.shadow=0;
    view.targetLines=1;
    auto inkBands=[&](){std::vector<int> heights;int run=0;for(int y=0;y<imageHeight;++y){bool ink=false;for(int x=0;x<imageWidth;++x)ink|=(pixels[size_t(y)*imageWidth+x]>>24)>30;if(ink)++run;else if(run){heights.push_back(run);run=0;}}if(run)heights.push_back(run);return heights;};
    updateSubtitleOverlay(overlay,{stable},view);const auto one=inkBands();
    stable.text=L"HHHH\nHHHH";updateSubtitleOverlay(overlay,{stable},view);const auto two=inkBands();
    check(one.size()==1&&two.size()==2&&std::abs(one[0]-two[0])<=1&&std::abs(one[0]-two[1])<=1,"two-line cue preserves one-line glyph size even with target one");
    stable.text=L"HHHH, HHHH\nHHHH, HHHH\nHHHH, HHHH";
    updateSubtitleOverlay(overlay,{stable},view);
    check(inkBands().size()==3,"three authored lines with commas survive the real glyph renderer");
    stable.text=L"HHHH\nHHHH";
    view.fitToLines=true;updateSubtitleOverlay(overlay,{stable},view);const auto fitted=inkBands();
    check(fitted.size()==2&&fitted[0]<two[0],"explicit fit-to-lines still shrinks text");
    view.fitToLines=false;
    stable.text.assign(280, L'H');
    stable.maximumLines=1;
    updateSubtitleOverlay(overlay,{stable},view);
    const auto capped=inkBands();
    check(capped.size()==1&&std::abs(capped[0]-one[0])<=1, "live long caption is clipped to one line at the same glyph size");
    stable.maximumLines=2;
    updateSubtitleOverlay(overlay,{stable},view);
    check(inkBands().size()==2, "live line limit changes the measured raster");
    SubtitleLine live;
    live.text=L"HHHH";
    live.scaleOverride=2.0;
    live.shadowOffset=0.0;
    live.style.primary=0xff32dafa;
    live.maximumLines=1;
    updateSubtitleOverlay(overlay,{live},view);
    const auto large=inkBands();
    check(large.size()==1 && large.front()>one.front(), "live font-size override changes native glyph size");
    check(std::ranges::find(pixels,0xff32daFAul)!=pixels.end(), "custom live colour reaches native glyphs");
    const auto withoutShadow=pixels;
    const int beforeShadow=updates;
    live.shadowOffset=6.0;
    updateSubtitleOverlay(overlay,{live},view);
    check(updates==beforeShadow+1 && std::ranges::any_of(pixels,[](auto px){
        return (px & 0xffffffu)==0 && (px >> 24)>80;
    }), "live shadow changes the overlay with unchanged subtitle text");
    live.shadowOffset=0.0;
    updateSubtitleOverlay(overlay,{live},view);
    check(pixels==withoutShadow,"zero shadow returns to the same native raster");
    {
        // The 16:9 picture occupies y=60..419 in our 640x480 overlay.
        SubtitleView gs; gs.gameSub=GameSubAppearance{2,GameSubPosition::BelowOfficial}; gs.liveX=.5; gs.liveY=1;
        gs.videoWidth=1920; gs.videoHeight=1080;
        SubtitleLine main,source;
        main.liveCaption=source.liveCaption=true; source.secondary=true;
        main.text=L"First caption line\nSecond caption line"; source.text=L"Bilingual source";
        const auto within=[&](int first,int end) {
            bool painted=false;
            for(int y=0;y<imageHeight;++y)for(int x=0;x<imageWidth;++x)
                if(pixels[size_t(y)*imageWidth+x]>>24) {
                    if(y<first||y>=end)return false;
                    painted=true;
                }
            return painted;
        };
        updateSubtitleOverlay(overlay,{main,source},gs);
        check(within(373,402),"lower bilingual GameSub stays below the native subtitle band");
        gs.gameSub->position=GameSubPosition::AboveOfficial;
        updateSubtitleOverlay(overlay,{main,source},gs);
        check(within(228,330),"middle position stays above the native subtitle band");
        const auto sourceAndBodyColors=[&]() {
            int labelY=-1,bodyY=-1;
            for(int y=0;y<imageHeight;++y)for(int x=0;x<imageWidth;++x){
                const auto c=pixels[size_t(y)*imageWidth+x];
                if((c>>24)<128)continue;
                const int r=(c>>16)&255,g=(c>>8)&255,b=c&255;
                if(r>g+25&&b>g+12)labelY=y;
                if(r>175&&std::abs(r-g)<5&&std::abs(g-b)<5)bodyY=y;
            }
            return std::pair(labelY,bodyY);
        };
        check(sourceAndBodyColors().first<0,"GameSub without a radio source stays unlabelled");
        main.gameSubSource=GameSubSource::Radio;
        updateSubtitleOverlay(overlay,{main,source},gs);
        const auto [labelY,bodyY]=sourceAndBodyColors();
        check(labelY>=0&&bodyY>labelY+2,"radio label is pink on the first line; wrapped body and second language stay white");
        const auto radioPixels=pixels;
        main.gameSubSourceLabelOverride=L"\u96fb\u53f0:\u00a0";
        updateSubtitleOverlay(overlay,{main,source},gs);
        const auto [tradY,tradBodyY]=sourceAndBodyColors();
        check(tradY>=0&&tradBodyY>tradY+2&&pixels!=radioPixels,"localized radio label override repaints pink prefix");
        main.gameSubSourceLabelOverride.clear();
        main.gameSubSource=GameSubSource::Podcast;
        updateSubtitleOverlay(overlay,{main,source},gs);
        const auto [podcastY,podcastBodyY]=sourceAndBodyColors();
        check(podcastY>=0&&podcastBodyY>podcastY+2&&pixels!=radioPixels,"podcast label has its own pink text");
        const auto onlyGameSub=pixels;
        gs.outline=false; gs.background=true; gs.fontOverride=L"Courier New"; gs.scale=2; gs.bottomMargin=150;
        updateSubtitleOverlay(overlay,{main,source},gs);
        check(pixels==onlyGameSub,"ordinary text styling does not change the GameSub raster");
        gs.gameSub->position=GameSubPosition::Top; gs.liveY=0;
        updateSubtitleOverlay(overlay,{main,source},gs);
        check(within(88,190),"upper bilingual GameSub stays inside the letterboxed picture");
    }
    RECT rect{0,0,640,480};
    const auto original=signatureOf({red},view,rect);
    auto changes=[&](auto change){auto copy=red;change(copy.style);check(signatureOf({copy},view,rect)!=original,"style mutation invalidates cache");};
    changes([](auto& s){s.bold=true;});changes([](auto& s){s.italic=true;});
    changes([](auto& s){s.marginL=10;});changes([](auto& s){s.marginR=10;});changes([](auto& s){s.marginV=10;});
    changes([](auto& s){s.back=0xFF112233;});changes([](auto& s){s.background=true;});
    changes([](auto& s){s.outlineWidth=3;});changes([](auto& s){s.shadow=3;});changes([](auto& s){s.size+=.001;});
    updateSubtitleOverlay(overlay,{red},view);auto before=pixels;int count=updates;
    updateSubtitleOverlay(overlay,{red},view);check(updates==count,"unchanged cues reuse cache");
    red.style.bold=true;updateSubtitleOverlay(overlay,{red},view);
    check(updates==count+1&&pixels!=before,"bold change repaints actual raster");
    if(argc>1){
        const auto track=veyra::engine::loadSubtitleFile(argv[1]);
        check(track.cues.size()==2&&track.cues[0].bitmap,"real decoded SUP feeds the production overlay");
        if(track.cues.size()==2&&track.cues[0].bitmap){
            SubtitleLine image;image.bitmap=track.cues[0].bitmap;
            view.videoWidth=1280;view.videoHeight=720;view.scale=1;
            updateSubtitleOverlay(overlay,{image},view);
            auto pixel=[&](int x,int y){return pixels[size_t(y)*imageWidth+x];};
            check((pixel(56,366)>>24)==255&&(pixel(456,116)>>24)==255,"authored lower and upper rectangles map into letterboxed video");
            check((pixel(72,366)>>24)==128&&((pixel(72,366)>>16)&255)<=128,"partial alpha survives the real GDI raster");
            check(pixel(320,240)==0,"transparent bitmap gap remains transparent");
            before=pixels;view.scale=3;view.fontOverride=L"Arial";
            updateSubtitleOverlay(overlay,{image},view);
            check(pixels==before,"text size and font do not distort bitmap subtitles");
            image.bitmap=track.cues[1].bitmap;updateSubtitleOverlay(overlay,{image},view);
            check(pixel(56,366)!=before[size_t(366)*imageWidth+56],"new palette repaints immutable bitmap snapshot");
            updateSubtitleOverlay(overlay,{},view);
            check(!IsWindowVisible(overlay),"clear display hides the native subtitle layer");
            image.bitmap=track.cues[0].bitmap;updateSubtitleOverlay(overlay,{image},view);
            check(IsWindowVisible(overlay)&&pixels==before,"backward seek restores original bitmap pixels");
            SetWindowPos(overlay,nullptr,0,0,960,540,SWP_NOZORDER|SWP_NOACTIVATE);
            updateSubtitleOverlay(overlay,{image},view);
            check(imageWidth==960&&imageHeight==540&&(pixel(84,459)>>24)==255&&(pixel(684,84)>>24)==255,"resize/fullscreen aspect maps both authored rectangles");
        }
    }
    SetWindowPos(overlay,nullptr,0,0,640,480,SWP_NOACTIVATE|SWP_NOZORDER);
    view=SubtitleView{};
    red.liveCaption=green.liveCaption=true;
    red.style.alignment=green.style.alignment=2;
    red.style.primary=0xffff0000;green.style.primary=0xff00ff00;
    const auto captionBounds=[&](bool wantRed){
        RECT result{imageWidth,imageHeight,0,0};
        for(int y=0;y<imageHeight;++y)for(int x=0;x<imageWidth;++x){
            const auto pixel=pixels[size_t(y)*imageWidth+x];
            int r=(pixel>>16)&255,g=(pixel>>8)&255;
            if(wantRed?(r>40&&r>2*g):(g>40&&g>2*r)){
                result.left=std::min<LONG>(result.left,x);result.right=std::max<LONG>(result.right,x);
                result.top=std::min<LONG>(result.top,y);result.bottom=std::max<LONG>(result.bottom,y);
            }
        }
        return result;
    };
    for(double position:{0.,1.}){
        view.liveX=view.liveY=position;
        updateSubtitleOverlay(overlay,{red,green},view);
        auto first=captionBounds(true),second=captionBounds(false);
        check(first.bottom>first.top&&second.bottom>second.top&&first.bottom<second.top,"custom bilingual captions stay visible in order");
        check(position==0?(first.left<40&&first.top<40):(second.right>600&&second.bottom>440),"both custom coordinates reach the selected screen corner");
    }
    DestroyWindow(overlay);DestroyWindow(parent);Gdiplus::GdiplusShutdown(token);
    return failures?1:0;
}
