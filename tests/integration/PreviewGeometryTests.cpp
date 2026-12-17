#include "veyra/engine/VideoPresenter.h"
#include "veyra/pipeline/EnhanceGraph.h"
#include "veyra/gfx/D3D12DeviceContext.h"
#include "veyra/gfx/CommandSlotRing.h"
#include "veyra/sink/ImageExportSink.h"
#include <filesystem>
#include <iostream>
extern "C" {
#include <libavutil/frame.h>
#include <libavutil/pixfmt.h>
}
using namespace veyra;
int wmain(int argc,wchar_t** argv){
    // --fine: the same geometry through the high-quality resampling every app source now uses.
    if(argc<2||argc>3||(argc==3&&wcscmp(argv[2],L"--fine")!=0))return 2;CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    const auto dir=std::filesystem::path(argv[1]);std::filesystem::create_directories(dir);
    HWND window=CreateWindowExW(0,L"STATIC",L"Preview geometry test",WS_POPUP,0,0,320,240,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!window)return 1;
    gfx::D3D12DeviceContext ctx;gfx::CommandSlotRing ring;Status st;gfx::DeviceContextDesc device;
    if(!ctx.initialize(device,st)||!ring.initialize(ctx.device(),ctx.directQueue(),ctx.fence(),ctx.fenceEvent(),4,st))return 1;
    pipeline::EnhanceGraph graph(ctx,ring);engine::VideoPresenter presenter;
    pipeline::EnhanceGraphDesc desc;desc.sourceWidth=desc.workWidth=64;desc.sourceHeight=desc.workHeight=32;desc.rgbInput=desc.stillImage=desc.noFeatures=true;desc.enableNr=desc.enableFg=false;
    desc.highQualityPresentation=argc==3;
    bool ok=graph.initialize(desc)&&presenter.open(ctx,window,graph)&&graph.createViews();
    AVFrame* f=av_frame_alloc();f->format=AV_PIX_FMT_RGBA;f->width=64;f->height=32;f->color_trc=AVCOL_TRC_IEC61966_2_1;
    ok=ok&&av_frame_get_buffer(f,32)>=0;
    if(ok)for(int y=0;y<32;++y)for(int x=0;x<64;++x){auto* p=f->data[0]+y*f->linesize[0]+x*4;bool right=x>=32,bottom=y>=16;p[0]=!right||bottom?255:0;p[1]=right?255:0;p[2]=bottom?255:0;p[3]=255;}
    pipeline::EnhanceGraph::FrameOutputs out;ok=ok&&graph.process(f,0,true,out,1);
    struct Sample {int x,y,r,g,b;};
    auto test=[&](const char* name,engine::PreviewView view,int comparison,std::initializer_list<Sample> samples){
        const bool referencesValid=out.batch.count&&out.batch.frames[out.batch.count-1].lease&&out.batch.frames[out.batch.count-1].lease->referencesValid;
        sink::RgbaImage image;bool pass=presenter.present(ctx,ring,graph,out.videoSlot,false,referencesValid,comparison,false,.5f,{},view)&&presenter.readPresentedFrameForTest(ctx,ring,image);
        pass=pass&&image.width==320&&image.height==240;
        if(pass)for(auto s:samples){auto* p=image.pixels.data()+(s.y*image.width+s.x)*4;pass=pass&&std::abs(int(p[0])-s.r)<=2&&std::abs(int(p[1])-s.g)<=2&&std::abs(int(p[2])-s.b)<=2;}
        if(pass)pass=sink::saveImage((dir/(std::string(name)+".png")).wstring(),image);
        std::cout<<"PREVIEW_GEOMETRY "<<name<<" pass="<<pass<<std::endl;return pass;
    };
    if(ok)ok=test("fit",{},0,{{160,10,0,0,0},{40,80,255,0,0},{280,80,0,255,0},{40,160,255,0,255},{280,160,255,255,255}});
    if(ok)ok=test("zoom",{2,.5f,.5f},0,{{40,10,255,0,0},{280,10,0,255,0},{40,230,255,0,255}});
    if(ok)ok=test("pan",{2,.25f,.5f},0,{{280,60,255,0,0},{280,200,255,0,255}});
    if(ok)ok=test("reference",{2,.5f,.5f},1,{{40,10,255,0,0},{280,10,0,255,0}});
    if(ok)ok=test("reset",{},0,{{160,10,0,0,0},{280,80,0,255,0}});
    if(ok){
        engine::PreviewView rotated;rotated.rotationDegrees=90;
        ok=test("rotate90",rotated,0,{{40,120,0,0,0},{130,60,255,0,255},{190,60,255,0,0},{130,180,255,255,255},{190,180,0,255,0}});
        if(ok)ok=test("rotate90-reference",rotated,1,{{130,60,255,0,255},{190,60,255,0,0},{190,180,0,255,0}});
        rotated.rotationDegrees=270;
        if(ok)ok=test("rotate270",rotated,0,{{130,60,0,255,0},{190,60,255,255,255},{130,180,255,0,0},{190,180,255,0,255}});
        rotated.rotationDegrees=180;
        if(ok)ok=test("rotate180",rotated,0,{{40,80,255,255,255},{280,80,255,0,255},{40,160,0,255,0},{280,160,255,0,0}});
        rotated.rotationDegrees=90;rotated.mode=3;
        if(ok)ok=test("rotate90-stretch",rotated,0,{{40,80,255,0,255},{280,80,255,0,0},{40,160,255,255,255},{280,160,0,255,0}});
        rotated.mode=1;
        if(ok)ok=test("rotate90-native",rotated,0,{{152,104,255,0,255},{168,104,255,0,0},{152,136,255,255,255},{168,136,0,255,0}});
    }
    if(ok)ok=test("dar-4-3",{1,.5f,.5f,0,4.0/3},0,{{40,10,255,0,0},{280,10,0,255,0},{40,230,255,0,255}});
    if(ok){
        engine::PreviewView manual;
        manual.rotateClockwise();
        ok=test("manual90",manual,0,{{40,120,0,0,0},{130,60,255,0,255},{190,60,255,0,0},{130,180,255,255,255},{190,180,0,255,0}});
        manual.rotateClockwise();
        if(ok)ok=test("manual180",manual,0,{{40,80,255,255,255},{280,80,255,0,255},{40,160,0,255,0},{280,160,255,0,0}});
        manual.rotateClockwise();
        if(ok)ok=test("manual270",manual,0,{{130,60,0,255,0},{190,60,255,255,255},{130,180,255,0,0},{190,180,255,0,255}});
        manual.rotateClockwise();
        if(ok)ok=test("manual360",manual,0,{{160,10,0,0,0},{40,80,255,0,0},{280,80,0,255,0},{40,160,255,0,255}});
        manual.rotationDegrees=90;manual.displayAspect=.5;manual.rotateClockwise();
        if(ok)ok=test("manual90-plus-metadata90",manual,0,{{40,80,255,255,255},{280,80,255,0,255},{40,160,0,255,0},{280,160,255,0,0}});
    }
    if(ok)ok=test("stretch",{1,.5f,.5f,3},0,{{40,10,255,0,0},{280,10,0,255,0},{280,230,255,255,255}});
    if(ok)ok=test("forced-16-9",{1,.5f,.5f,4},0,{{160,10,0,0,0},{40,40,255,0,0},{280,200,255,255,255}});
    if(ok)ok=test("native",{1,.5f,.5f,1},0,{{40,80,0,0,0},{145,111,255,0,0},{175,129,255,255,255}});
    if(ok){
        SetPropW(window,L"Veyra.ResizeDeferUntil",reinterpret_cast<HANDLE>(uintptr_t(GetTickCount64()+60000)));
        SetWindowPos(window,nullptr,0,0,400,400,SWP_NOMOVE|SWP_NOZORDER);
        ok=test("retained-square-client",{},0,{{160,40,0,0,0},{40,80,255,0,0},{280,80,0,255,0},{40,160,255,0,255},{160,200,0,0,0}});
        if(ok)ok=test("retained-zoom",{2,.5f,.5f},0,{{40,10,255,0,0},{280,10,0,255,0},{40,230,255,0,255}});
        SetWindowPos(window,nullptr,0,0,320,240,SWP_NOMOVE|SWP_NOZORDER);
        RemovePropW(window,L"Veyra.ResizeDeferUntil");
    }
    if(ok){
        for(int y=0;y<32;++y)for(int x=0;x<64;++x){auto* p=f->data[0]+y*f->linesize[0]+x*4;p[0]=0;p[1]=0;p[2]=255;p[3]=255;}
        pipeline::EnhanceGraph::FrameOutputs current;ok=graph.process(f,33.333,false,current,2,nullptr,nullptr,false);
        if(ok){out=std::move(current);ok=test("invalid-reference",{},1,{{40,80,0,0,255},{280,160,0,0,255}});}
    }
    if(ok){
        // P1 (deep-perf 2026-11-30): a blit prepared ahead flips the same pixels as a
        // direct present; another view at present time, or a resize in between,
        // re-blits instead of flipping the prepared buffer.
        auto read=[&](sink::RgbaImage& image){return presenter.readPresentedFrameForTest(ctx,ring,image);};
        auto report=[&](const char* name,bool pass){std::cout<<"PREVIEW_GEOMETRY "<<name<<" pass="<<pass<<std::endl;return pass;};
        const engine::PreviewView zoom{2,.5f,.5f};
        sink::RgbaImage direct,flipped,other,plain;
        ok=presenter.present(ctx,ring,graph,out.videoSlot,false,false,0,false,.5f,{},zoom)&&read(direct);
        const auto flips=presenter.preblitFlips(),discards=presenter.preblitDiscards();
        ok=ok&&presenter.prepareAhead(ctx,ring,graph,out.videoSlot,false,false,0,false,.5f,{},zoom,-1)&&
            presenter.present(ctx,ring,graph,out.videoSlot,false,false,0,false,.5f,{},zoom)&&read(flipped);
        ok=report("preblit-flip-identical",ok&&presenter.preblitFlips()==flips+1&&direct.width==flipped.width&&
            direct.height==flipped.height&&direct.pixels==flipped.pixels);
        if(ok){
            ok=presenter.prepareAhead(ctx,ring,graph,out.videoSlot,false,false,0,false,.5f,{},zoom,-1)&&
               presenter.present(ctx,ring,graph,out.videoSlot,false,false,0,false,.5f,{},{})&&read(other)&&
               presenter.present(ctx,ring,graph,out.videoSlot,false,false,0,false,.5f,{},{})&&read(plain);
            ok=report("preblit-other-view-reblits",ok&&presenter.preblitDiscards()==discards+1&&presenter.preblitFlips()==flips+1&&
                other.pixels==plain.pixels&&other.pixels!=direct.pixels);
        }
        if(ok){
            ok=presenter.prepareAhead(ctx,ring,graph,out.videoSlot,false,false,0,false,.5f,{},zoom,-1);
            SetWindowPos(window,nullptr,0,0,400,300,SWP_NOMOVE|SWP_NOZORDER);
            ok=ok&&presenter.present(ctx,ring,graph,out.videoSlot,false,false,0,false,.5f,{},zoom);
            ok=report("preblit-resize-reblits",ok&&presenter.preblitDiscards()==discards+2&&presenter.preblitFlips()==flips+1);
            SetWindowPos(window,nullptr,0,0,320,240,SWP_NOMOVE|SWP_NOZORDER);
        }
    }
    ring.drainQueue();out={};presenter.close();graph.shutdown();
    if(ok){
        desc.stillImage=false;
        desc.previewDisplayReduced=true;
        desc.nrWidth=desc.workWidth=desc.srInputWidth=desc.srOutputWidth=32;
        desc.nrHeight=desc.workHeight=desc.srInputHeight=desc.srOutputHeight=16;
        ok=graph.initialize(desc)&&graph.createViews()&&graph.process(f,0,true,out,3)&&
            graph.sourceWidth()==64&&graph.sourceHeight()==32&&graph.workWidth()==32&&graph.workHeight()==16;
        std::cout<<"PREVIEW_GEOMETRY display-reduction-without-sr pass="<<ok<<std::endl;
        ring.drainQueue();out={};graph.shutdown();
    }
    // A borderless fullscreen transition can cancel a native move loop without
    // delivering WM_EXITSIZEMOVE to the original HWND. Prove the backbuffer and
    // the one-pixel source detail both recover, not just the client rectangle.
    if (ok) {
        MONITORINFO mi{sizeof(mi)};
        ok = !!GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &mi);
        const auto r = mi.rcMonitor;
        const int w = r.right - r.left, h = r.bottom - r.top;
        SetWindowPos(window, nullptr, r.left, r.top, w / 2, h / 2, SWP_NOZORDER | SWP_NOACTIVATE);
        av_frame_unref(f);
        f->format = AV_PIX_FMT_RGBA; f->width = w; f->height = h; f->color_trc = AVCOL_TRC_IEC61966_2_1;
        desc = {};
        desc.sourceWidth = desc.workWidth = w; desc.sourceHeight = desc.workHeight = h;
        desc.rgbInput = desc.noFeatures = true; desc.highQualityPresentation = argc == 3;
        desc.enableNr = desc.enableFg = false;
        ok = ok && av_frame_get_buffer(f, 32) >= 0 && graph.initialize(desc) &&
             presenter.open(ctx, window, graph) && graph.createViews();
        if (ok) {
            for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
                auto* p = f->data[0] + y * f->linesize[0] + x * 4;
                p[0] = p[1] = p[2] = x % 2 ? 255 : 0;
                p[3] = 255;
            }
            ok = graph.process(f, 0, true, out, 4);
        }
        sink::RgbaImage image;
        auto present = [&] {
            return presenter.present(ctx, ring, graph, out.videoSlot, false, false, 0, false, .5f, {}, {}) &&
                   presenter.readPresentedFrameForTest(ctx, ring, image);
        };
        ok = ok && present() && image.width == w / 2 && image.height == h / 2;
        SetPropW(window, L"Veyra.InteractiveMove", reinterpret_cast<HANDLE>(1));
        SetWindowPos(window, nullptr, r.left, r.top, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
        Sleep(180);
        ok = ok && present() && image.width == w && image.height == h;
        RemovePropW(window, L"Veyra.InteractiveMove");
        int contrast = 255;
        if (ok) for (int x = 16; x + 16 < w; x += 2) {
            auto* p = image.pixels.data() + ((h / 2) * w + x) * 4;
            contrast = std::min(contrast, int(p[4]) - int(p[0]));
        }
        ok = ok && contrast > 220;
        std::cout << "PREVIEW_GEOMETRY fullscreen target=" << w << "x" << h << " buffer="
                  << image.width << "x" << image.height << " stripeContrast=" << (ok ? contrast : -1)
                  << " pass=" << ok << std::endl;
        ring.drainQueue(); out = {}; presenter.close(); graph.shutdown();
    }
    av_frame_free(&f);ring.shutdown();ctx.shutdown();DestroyWindow(window);CoUninitialize();return ok?0:1;
}
