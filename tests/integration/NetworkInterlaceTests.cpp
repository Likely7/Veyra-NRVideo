#include "veyra/source/MediaFileSource.h"
#include "veyra/gfx/D3D12DeviceContext.h"
#include "veyra/gfx/CommandSlotRing.h"
#include <cstring>
#include <libavutil/hwcontext_d3d12va.h>
#include "veyra/Log.h"
#include "veyra/engine/EngineController.h"
#include "veyra/media/FFmpegDeinterlacer.h"
#include <chrono>
#include <thread>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string_view>
#include <cmath>
#include <array>
#include <numbers>
#include <d3d12sdklayers.h>
extern "C" {
#include <libavutil/hwcontext.h>
#include <libavutil/log.h>
}
using namespace veyra;
// Test-only plane readback on the DIRECT queue. The upstream FFmpeg COPY
// helper uses a mismatched barrier layout; product playback never uses either.
bool readGpuPlane(gfx::D3D12DeviceContext& device,gfx::CommandSlotRing& ring,const AVFrame* frame,
                  unsigned plane,std::vector<uint8_t>& pixels){
    const auto* native=reinterpret_cast<const AVD3D12VAFrame*>(frame->data[0]);
    if(!native||!native->texture)return false;
    const auto desc=native->texture->GetDesc();
    if((desc.Format!=DXGI_FORMAT_NV12&&desc.Format!=DXGI_FORMAT_P010)||plane>1||frame->width<=0||frame->height<=0||
       (plane==1&&(frame->width%2||frame->height%2)))return false;
    const unsigned subresource=native->subresource_index+plane*desc.MipLevels*desc.DepthOrArraySize;
    const unsigned widthBytes=frame->width*(desc.Format==DXGI_FORMAT_P010?2:1);
    const unsigned height=plane?frame->height/2:frame->height;
    if(native->sync_ctx.fence&&FAILED(device.directQueue()->Wait(native->sync_ctx.fence,native->sync_ctx.fence_value)))return false;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};UINT64 bytes=0;
    device.device()->GetCopyableFootprints(&desc,subresource,1,0,&footprint,nullptr,nullptr,&bytes);
    if(footprint.Footprint.RowPitch<widthBytes||footprint.Footprint.Height<height)return false;
    D3D12_HEAP_PROPERTIES heap{};heap.Type=D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC buffer{};buffer.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;buffer.Width=bytes;buffer.Height=1;
    buffer.DepthOrArraySize=buffer.MipLevels=1;buffer.SampleDesc.Count=1;buffer.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    gfx::ComPtr<ID3D12Resource> download;
    if(FAILED(device.device()->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&buffer,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&download))))return false;
    uint32_t slot=0;Status status;auto* list=ring.acquireNext(slot,status);if(!list)return false;
    D3D12_RESOURCE_BARRIER barrier{};barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition={native->texture,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_SOURCE};
    list->ResourceBarrier(1,&barrier);
    D3D12_TEXTURE_COPY_LOCATION source{},target{};source.pResource=native->texture;source.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;source.SubresourceIndex=subresource;
    target.pResource=download.Get();target.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;target.PlacedFootprint=footprint;
    list->CopyTextureRegion(&target,0,0,0,&source,nullptr);std::swap(barrier.Transition.StateBefore,barrier.Transition.StateAfter);list->ResourceBarrier(1,&barrier);
    if(!ring.submitAndSignal(slot)||!ring.waitIdle())return false;
    pixels.resize(size_t(widthBytes)*height);
    void* data=nullptr;D3D12_RANGE read{0,SIZE_T(bytes)};if(FAILED(download->Map(0,&read,&data)))return false;
    for(unsigned y=0;y<height;++y)
        std::memcpy(pixels.data()+size_t(y)*widthBytes,static_cast<const uint8_t*>(data)+footprint.Offset+size_t(y)*footprint.Footprint.RowPitch,widthBytes);
    D3D12_RANGE written{};download->Unmap(0,&written);return true;
}
bool readLuma(gfx::D3D12DeviceContext& device,gfx::CommandSlotRing& ring,const AVFrame* frame,AVFrame* output){
    std::vector<uint8_t> pixels;
    if(!readGpuPlane(device,ring,frame,0,pixels))return false;
    output->format=AV_PIX_FMT_GRAY8;output->width=frame->width;output->height=frame->height;
    if(av_frame_get_buffer(output,32)<0)return false;
    const size_t step=pixels.size()/(size_t(frame->width)*frame->height); // 2 for P010, whose second byte holds the high bits
    for(int y=0;y<frame->height;++y)for(int x=0;x<frame->width;++x)
        output->data[0][ptrdiff_t(y)*output->linesize[0]+x]=pixels[(size_t(y)*frame->width+x)*step+step-1];
    return true;
}
struct EdgeColor {
    std::array<int,3> low{255,255,255};
    std::array<int,3> high{};
    unsigned samples=0;
};
// Independently decoded bottom color of the synthetic 1920x1080 H.264 fixture.
constexpr std::array edgeFixture{91,86,193};
bool inspectEdgeColor(gfx::D3D12DeviceContext& device,gfx::CommandSlotRing& ring,const AVFrame* decoded,EdgeColor& stats){
    if(decoded->width!=1920||decoded->height!=1080)return false;
    const auto release=[](AVFrame* f){av_frame_free(&f);};
    std::unique_ptr<AVFrame,decltype(release)> mapped(nullptr,release);
    std::array<std::vector<uint8_t>,2> storage;
    std::array<const uint8_t*,3> data{};
    std::array<int,3> stride{};
    int format=decoded->format;
    if(format==AV_PIX_FMT_D3D12){
        format=AV_PIX_FMT_NV12;
        for(unsigned plane=0;plane<2;++plane){
            if(!readGpuPlane(device,ring,decoded,plane,storage[plane])||
               storage[plane].size()!=size_t(decoded->width)*decoded->height/(plane+1))return false; // NV12 only
            data[plane]=storage[plane].data();stride[plane]=decoded->width;
        }
    }else{
        if(format==AV_PIX_FMT_D3D11){
            mapped.reset(av_frame_alloc());
            if(!mapped||av_hwframe_transfer_data(mapped.get(),decoded,0)<0)return false;
            decoded=mapped.get();format=decoded->format;
        }
        for(unsigned plane=0;plane<3;++plane){
            data[plane]=decoded->data[plane];stride[plane]=decoded->linesize[plane];
        }
    }
    const bool interleaved=format==AV_PIX_FMT_NV12;
    if(!interleaved&&format!=AV_PIX_FMT_YUV420P)return false;
    for(unsigned component=0;component<3;++component){
        const unsigned plane=component&&interleaved?1:component;
        if(!data[plane])return false;
        const int width=component?decoded->width/2:decoded->width;
        const int height=component?decoded->height/2:decoded->height;
        for(int y=height-4;y<height;++y){
            const auto* row=data[plane]+ptrdiff_t(y)*stride[plane];
            for(int x=0;x<width;++x){
                const int index=component&&interleaved?x*2+int(component)-1:x;
                const int value=row[index];
                stats.low[component]=std::min(stats.low[component],value);
                stats.high[component]=std::max(stats.high[component],value);
            }
        }
    }
    ++stats.samples;
    return true;
}
unsigned gpuValidationErrors(ID3D12Device* device){
    Microsoft::WRL::ComPtr<ID3D12InfoQueue> queue;
    if(!device||FAILED(device->QueryInterface(IID_PPV_ARGS(&queue))))return 0;
    unsigned errors=0;
    for(UINT64 n=0;n<queue->GetNumStoredMessages();++n){
        SIZE_T size=0;queue->GetMessage(n,nullptr,&size);std::vector<uint8_t> bytes(size);
        auto* message=reinterpret_cast<D3D12_MESSAGE*>(bytes.data());
        if(SUCCEEDED(queue->GetMessage(n,message,&size))&&message->Severity<=D3D12_MESSAGE_SEVERITY_ERROR){
            ++errors;std::cout<<"GPU_VALIDATION "<<message->pDescription<<std::endl;
        }
    }
    return errors;
}
bool openGpu(gfx::D3D12DeviceContext& device,gfx::CommandSlotRing& readback,AVBufferRef*& hardware){
    Status status=Status::Ok;gfx::DeviceContextDesc options;options.enableDebugLayer=true;
    if(!device.initialize(options,status)||
       !readback.initialize(device.device(),device.directQueue(),device.fence(),device.fenceEvent(),4,status))return false;
    hardware=av_hwdevice_ctx_alloc(AV_HWDEVICE_TYPE_D3D12VA);
    if(!hardware)return false;
    auto* native=static_cast<AVD3D12VADeviceContext*>(reinterpret_cast<AVHWDeviceContext*>(hardware->data)->hwctx);
    native->device=device.device();native->device->AddRef();
    return av_hwdevice_ctx_init(hardware)>=0;
}
// #722: the GPU pass is a port of FFmpeg's bwdif, so every sample of every field
// must equal the software filter's. Still, moving and noisy parts reach all of its
// branches. Results are read back only at the end, so that the passes overlap.
int gpuBwdifMatchesSoftware(){
    gfx::D3D12DeviceContext device;gfx::CommandSlotRing readback;AVBufferRef* hardware=nullptr;
    if(!openGpu(device,readback,hardware))return 3;
    const auto release=[](AVFrame* f){av_frame_free(&f);};
    using Frame=std::unique_ptr<AVFrame,decltype(release)>;
    // 1080 lines have 540 chroma lines; 56 and 28 leave the same remainders of 8.
    constexpr int width=96,height=56;
    // Interlaced and progressive pictures: all but one interlaced, a single picture,
    // a progressive start, and single interlaced pictures far apart.
    const std::string_view streams[]{"IIIIIIPIIIII","I","PPIII","PPIPPPIPPPIPPPIPPPP"};
    bool passed=true;
    for(const bool tenBit:{false,true})for(const bool topFirst:{true,false})for(const auto stream:streams){
        const int pictures=int(stream.size());
        AVBufferRef* pool=av_hwframe_ctx_alloc(hardware);
        auto* poolContext=pool?reinterpret_cast<AVHWFramesContext*>(pool->data):nullptr;
        if(!poolContext)return 3;
        poolContext->format=AV_PIX_FMT_D3D12;poolContext->sw_format=tenBit?AV_PIX_FMT_P010:AV_PIX_FMT_NV12;
        poolContext->width=width;poolContext->height=height;
        bool ok=av_hwframe_ctx_init(pool)>=0;
        const int bytes=tenBit?2:1,top=tenBit?1023:255;
        media::FFmpegDeinterlacer software,gpu;
        unsigned outputs=0,different=0,worst=0,noise=12345;int held=0;
        std::vector<std::pair<Frame,Frame>> results;
        const auto collect=[&]{
            for(;;){
                const AVFrame *expected=nullptr,*actual=nullptr;
                const int a=software.receive(&expected),b=gpu.receive(&actual);
                if(a<0||b<0){ok=ok&&a==b;return;}
                results.emplace_back(Frame(av_frame_clone(expected),release),Frame(av_frame_clone(actual),release));
            }
        };
        const auto compare=[&]{
            for(const auto& [expected,actual]:results){
                ok=ok&&expected->pts==actual->pts&&expected->duration==actual->duration&&
                    actual->width==width&&actual->height==height&&!(actual->flags&AV_FRAME_FLAG_INTERLACED);
                std::vector<uint8_t> planes[2];
                if(!ok||!readGpuPlane(device,readback,actual.get(),0,planes[0])||!readGpuPlane(device,readback,actual.get(),1,planes[1])){ok=false;return;}
                const auto sample=[&](const uint8_t* p){return bytes==2?unsigned(p[0]|p[1]<<8):unsigned(*p);};
                for(int component=0;component<3;++component){
                    const int w=component?width/2:width,h=component?height/2:height;
                    for(int y=0;y<h;++y)for(int x=0;x<w;++x){
                        const unsigned want=sample(expected->data[component]+ptrdiff_t(y)*expected->linesize[component]+x*bytes);
                        const int column=component?2*x+component-1:x;
                        const unsigned got=sample(planes[component?1:0].data()+(size_t(y)*width+column)*bytes)>>(tenBit?6:0);
                        if(want!=got){++different;worst=std::max(worst,want>got?want-got:got-want);}
                    }
                }
                ++outputs;
            }
            results.clear();
        };
        std::vector<std::pair<Frame,Frame>> inputs;   // the same picture for either filter
        for(int n=0;ok&&n<pictures;++n){
            Frame planar(av_frame_alloc(),release),packed(av_frame_alloc(),release),uploaded(av_frame_alloc(),release);
            planar->format=tenBit?AV_PIX_FMT_YUV420P10:AV_PIX_FMT_YUV420P;packed->format=poolContext->sw_format;
            planar->width=packed->width=width;planar->height=packed->height=height;
            ok=av_frame_get_buffer(planar.get(),32)>=0&&av_frame_get_buffer(packed.get(),32)>=0;
            for(int component=0;ok&&component<3;++component){
                const int w=component?width/2:width,h=component?height/2:height;
                for(int y=0;y<h;++y)for(int x=0;x<w;++x){
                    const int field=2*n+((y&1)==(topFirst?1:0));
                    noise=noise*1103515245u+12345u;
                    int value=(x*7+y*13)%(top+1);                                               // still
                    if(x>=w/4)value=((x+field*3+component*5)/6+(y/5))%2?top*9/10:top/12;        // moving edges
                    if(x>=w/2)value=int(top/2+top/3*std::sin((x+field)*.35+y*.6));              // moving slope
                    if(x>=w*3/4)value=int((noise>>16)%unsigned(top+1));                         // noise
                    auto* a=planar->data[component]+ptrdiff_t(y)*planar->linesize[component]+x*bytes;
                    auto* b=component?packed->data[1]+ptrdiff_t(y)*packed->linesize[1]+(2*x+component-1)*bytes
                                     :packed->data[0]+ptrdiff_t(y)*packed->linesize[0]+x*bytes;
                    if(bytes==2){
                        a[0]=uint8_t(value);a[1]=uint8_t(value>>8);
                        b[0]=uint8_t(value<<6);b[1]=uint8_t(value>>2);
                    }else *a=*b=uint8_t(value);
                }
            }
            ok=ok&&av_hwframe_get_buffer(pool,uploaded.get(),0)>=0&&av_hwframe_transfer_data(uploaded.get(),packed.get(),0)>=0;
            for(auto* frame:{planar.get(),uploaded.get()}){
                frame->pts=3600*n;frame->duration=3600;
                frame->flags=stream[n]=='P'?0:AV_FRAME_FLAG_INTERLACED|(topFirst?AV_FRAME_FLAG_TOP_FIELD_FIRST:0);
            }
            inputs.emplace_back(std::move(planar),std::move(uploaded));
        }
        // FFmpeg's upload has validation messages of its own; count only the filter's.
        Microsoft::WRL::ComPtr<ID3D12InfoQueue> messages;
        if(SUCCEEDED(device.device()->QueryInterface(IID_PPV_ARGS(&messages))))messages->ClearStoredMessages();
        ok=ok&&software.open(inputs[0].first.get(),nullptr,1,90000,25,1)&&
            gpu.open(inputs[0].second.get(),nullptr,1,90000,25,1,{},media::GpuDeinterlace::Bwdif)&&gpu.path()=="d3d12-bwdif";
        for(int n=0;ok&&n<pictures;++n){
            if(n==pictures-1){compare();std::this_thread::sleep_for(std::chrono::milliseconds(20));}
            ok=ok&&software.push(inputs[n].first.get())>=0&&gpu.push(inputs[n].second.get())>=0;
            if(ok)collect();
        }
        // With all earlier passes finished, only the neighbours in time may still hold
        // a picture: the hardware decoder has a fixed number of them.
        for(const auto& input:inputs)held+=av_buffer_get_ref_count(input.second->buf[0])>1;
        ok=ok&&held<=4;
        ok=ok&&software.push(nullptr)>=0&&gpu.push(nullptr)>=0;
        if(ok){collect();compare();}
        std::cout<<"GPU BWDIF "<<(tenBit?"P010":"NV12")<<(topFirst?" top":" bottom")<<" first "<<stream<<": outputs="<<outputs<<" held="<<held
                 <<" differentSamples="<<different<<" largestDifference="<<worst<<" ok="<<ok<<'\n';
        passed=passed&&ok&&!different&&outputs==unsigned(pictures+std::ranges::count(stream,'I'))&&!gpuValidationErrors(device.device());
        inputs.clear();
        av_buffer_unref(&pool);
    }
    av_buffer_unref(&hardware);
    return passed?0:1;
}
// The second stage that follows the motion. The complete pictures are known here, so
// the filled lines can be compared with them, against BWDIF as the measure.
int gpuMotionFollows(){
    gfx::D3D12DeviceContext device;gfx::CommandSlotRing readback;AVBufferRef* hardware=nullptr;
    if(!openGpu(device,readback,hardware))return 3;
    const auto release=[](AVFrame* f){av_frame_free(&f);};
    using Frame=std::unique_ptr<AVFrame,decltype(release)>;
    constexpr int height=136,pictures=14,settled=8;   // fields until the evidence counts
    constexpr int captionTop=80,captionEnd=112,stillEnd=64;
    // hold: fields that show the same moment (1: a camera with 50 a second, 2: film, 4 and
    // 6: drawings shown for two and three pictures, 0: two and three in turn, as a film with
    // 24 pictures a second in 60 fields). dx, dy: motion per field. luma, chroma:
    // least gain over BWDIF in dB; caption: the same for a caption that scrolls over the film,
    // by captionX, captionY per field. The numbers in brackets are what the case gives if the part it checks fails.
    // Where the colour moves otherwise than the brightness it must be left to BWDIF, so that its gain is 0.
    // colourOnly: the brightness shows nothing of the motion (-2.7). bars: slanted edges, whose motion along
    // themselves nothing shows (-0.1). colourHold, colourX, colourY: the colour has a rhythm and a motion of its own
    // (still -19, still beside a fast brightness -9, on film -2.9, on film as fast as the brightness -13 to -14.5, the other
    // way -2.6, sinking -5.2, sinking by a line over film -5.1). Fine red rings stand out even where they are laid wrongly
    // (still -36), and over film only some parts of them show that they move (-6.0). If they are film at the speed of the
    // brightness, they are found again along the motion all the same (-5.7).
    // fade: everything turns grey within that many fields, so that no two fields of a film are alike.
    // sparse: a bright letter now and then on a dark ground, which looks like a cut where it scrolls in (else 4.5).
    // railing: bars that repeat, so that a motion half a period off finds them again as well, between our
    // lines (-10 to -18 if that counts as proof). slant: samples per line; slanted ones stand out less then.
    // The wide one has a half period between two samples. Where it enters, little of it is seen: at the rim (0.2 if
    // that goes wrong) or from behind the black side bars of a 4:3 programme (-3.4). side: their width. At the
    // border of the last one the motion is found wrong, but right beside it (else 4.3).
    // red: a strong colour in thin lines, as in a station's logo. From line to line it alternates almost
    // like a comb and must not be given up for that (red rings: 2.6 dB if it is, on film 1.3). Nor may it be taken for
    // a colour with a motion of its own because a line falls between our own ones (film tilting 0.5, wide step 4.2).
    // Half a sample: what A and B lose between two samples comes back from our own lines (else 0.6),
    // along the slant if there is one (else 3.3; along the opposite one, which fits as well, 1.1). Uneven step: the
    // rims differ although they are in the right place (else 4.2). Weave: only the other picture's lines show which
    // are real (else 0).
    // Letters: their level edges differ from line to line, which must not be taken for a motion either (film tilting 1.1,
    // slowly 1.9, moving fast 2.6; moving 2.0). If they move with every field over film and are as bright as it, only some of
    // them show it (two per field -0.2; one per field is not recognised either way: -2.2, no case here).
    // uneven: every second colour line of each field was dropped, as some stations do. The other field's lines then lie
    // a quarter of the way between our own ones, and slanted edges look moved (up and sideways 0, slants 0, rings 3.7,
    // tilting 0.5), but a colour that does move must show still (colour alone -1.0).
    // A colour that sinks by half a line per field over film looks exactly the same and is not told apart (-5.3, no case here).
    // apart: the strokes move with every field, the brightness and the colour behind them only with
    // the film, so BWDIF is right (-1.2 and -2.1).
    // No colour may end up more than kColourLoss worse than BWDIF, whatever the case (the slanted bars a little more:
    // their brightness is taken for film here and there, and the colour on film as fast). Where something is gained, the
    // limit lies just below the gain, so that a check that gives up too much shows as well.
    constexpr double kColourLoss=-.02;
    enum class Red { None,Rings,Slants,Weave,Strokes,Letters };
    struct Case { const char* name;int hold;double dx,dy;double luma,chroma;int cut=pictures;std::string_view stream="IIIIIIIIIIIIII";double caption=0;bool still=false;int width=256;double captionX=0,captionY=0;bool colourOnly=false,bars=false;Red red=Red::None;double fine=1.35;bool apart=false,sparse=false;double railing=0,slant=0,side=0;int colourHold=0;double colourX=0,colourY=0,fade=0;bool uneven=false; };
    const Case cases[]{{"50 moments",1,3,0,5.6,3.3},{"25 moments",2,3,0,5.9,3.8},{"up and sideways",1,1,2,8,0},{"slanted bars sinking",1,1,1,1,-.08,pictures,"IIIIIIIIIIIIII",0,false,260,0,0,false,true},
                       {.name="red rings",.hold=1,.dx=2,.dy=0,.luma=4.5,.chroma=4.8,.red=Red::Rings},{.name="red rings on film",.hold=2,.dx=3,.dy=0,.luma=5.9,.chroma=1.45,.red=Red::Rings},
                       {.name="red rings, film tilting",.hold=2,.dx=0,.dy=1,.luma=6.2,.chroma=1.2,.red=Red::Rings},{.name="red rings, wide step",.hold=1,.dx=4,.dy=0,.luma=6.7,.chroma=4.9,.red=Red::Rings},
                       {.name="red rings, half a sample",.hold=1,.dx=1,.dy=0,.luma=4.2,.chroma=1.6,.red=Red::Rings,.fine=1},{.name="red rings, uneven step",.hold=1,.dx=2.5,.dy=0,.luma=5,.chroma=4.45,.red=Red::Rings,.fine=1.45},
                       {.name="red slants, half a sample",.hold=1,.dx=1,.dy=0,.luma=4.2,.chroma=4,.red=Red::Slants},
                       {.name="red weave on film",.hold=2,.dx=3,.dy=0,.luma=5.9,.chroma=5.8,.red=Red::Weave},{.name="red strokes over film",.hold=2,.dx=4,.dy=0,.luma=6.2,.chroma=kColourLoss,.red=Red::Strokes,.apart=true},
                       {"held for two",4,3,0,4.7,2.6},{"held for three",6,3,0,4.8,2.7},{"scene cut",1,3,0,4.3,2.7,8},
                       {"progressive between",2,3,0,5.9,3.8,pictures,"IIIIIPPIIIIIII"},{"caption over film",2,3,0,2.7,1.9,pictures,"IIIIIIIIIIIIII",11.7,false,256,4},
                       {"credits, one line",2,3,0,2.2,1.5,pictures,"IIIIIIIIIIIIII",.8,false,256,0,-1},{"credits, two lines",2,3,0,1.4,1.2,pictures,"IIIIIIIIIIIIII",9,false,256,0,-2},
                       {.name="letters far apart",.hold=1,.dx=-6,.dy=0,.luma=6.3,.chroma=kColourLoss,.sparse=true},
                       {.name="railing",.hold=1,.dx=4,.dy=0,.luma=6.4,.chroma=1.7,.railing=12},
                       {.name="slanted railing",.hold=1,.dx=5,.dy=0,.luma=1.4,.chroma=1.5,.railing=16,.slant=1.5},
                       {.name="wide slanted railing",.hold=1,.dx=8.5,.dy=0,.luma=.9,.chroma=1.5,.railing=29,.slant=3},
                       {.name="railing behind side bars",.hold=1,.dx=8.5,.dy=0,.luma=.75,.chroma=1.1,.railing=29,.slant=3,.side=44},
                       {.name="border of a railing",.hold=1,.dx=-10,.dy=0,.luma=5.1,.chroma=1.9,.railing=46,.slant=2.5},
                       {"colour alone",1,3,0,5.8,kColourLoss,pictures,"IIIIIIIIIIIIII",0,false,256,0,0,true},
                       {.name="colour still",.hold=1,.dx=3,.dy=0,.luma=5.6,.chroma=kColourLoss,.colourHold=1},
                       {.name="colour on film",.hold=1,.dx=3,.dy=0,.luma=5.6,.chroma=kColourLoss,.colourHold=2,.colourX=4},
                       {.name="colour on film as fast",.hold=1,.dx=6,.dy=0,.luma=7.6,.chroma=-.05,.colourHold=2,.colourX=6},{.name="colour on film, both fast",.hold=1,.dx=8,.dy=0,.luma=7.2,.chroma=kColourLoss,.colourHold=2,.colourX=8},
                       {.name="colour the other way",.hold=1,.dx=3,.dy=0,.luma=5.6,.chroma=kColourLoss,.colourHold=1,.colourX=-3},
                       {.name="colour sinking",.hold=1,.dx=3,.dy=0,.luma=5.6,.chroma=kColourLoss,.colourHold=1,.colourY=1},
                       {.name="colour sinking over film",.hold=2,.dx=3,.dy=0,.luma=5.9,.chroma=kColourLoss,.colourHold=1,.colourY=2},
                       {.name="red rings still",.hold=1,.dx=3,.dy=0,.luma=5.6,.chroma=kColourLoss,.red=Red::Rings,.fine=1,.colourHold=1},
                       {.name="red rings still, finer",.hold=1,.dx=3,.dy=0,.luma=5.6,.chroma=kColourLoss,.red=Red::Rings,.colourHold=1},
                       {.name="red rings on film alone",.hold=1,.dx=3,.dy=0,.luma=5.6,.chroma=kColourLoss,.red=Red::Rings,.fine=.8,.colourHold=2,.colourX=3},
                       {.name="colour still, slow",.hold=1,.dx=1,.dy=0,.luma=4.2,.chroma=kColourLoss,.colourHold=1},{.name="colour still, fast",.hold=1,.dx=7,.dy=0,.luma=7.4,.chroma=kColourLoss,.colourHold=1},
                       {.name="red rings over film",.hold=2,.dx=3,.dy=0,.luma=5.9,.chroma=kColourLoss,.red=Red::Rings,.fine=.6,.colourHold=1,.colourX=2},
                       {.name="film fading out",.hold=2,.dx=3,.dy=0,.luma=5,.chroma=3.6,.red=Red::Rings,.fine=1,.fade=25},
                       {.name="letters on film",.hold=2,.dx=3,.dy=0,.luma=5.9,.chroma=3.3,.red=Red::Letters},
                       {.name="letters, film tilting slowly",.hold=2,.dx=0,.dy=.5,.luma=4.4,.chroma=4.5,.red=Red::Letters},
                       {.name="letters, film tilting",.hold=2,.dx=0,.dy=1,.luma=6.2,.chroma=5.4,.red=Red::Letters},
                       {.name="letters, film tilting up",.hold=2,.dx=0,.dy=-1,.luma=6.1,.chroma=5.2,.red=Red::Letters},
                       {.name="letters, film rising sideways",.hold=2,.dx=1,.dy=1,.luma=5.9,.chroma=5.4,.red=Red::Letters},
                       {.name="letters, film moving fast",.hold=2,.dx=8,.dy=0,.luma=6,.chroma=4.2,.red=Red::Letters},
                       {.name="letters moving",.hold=1,.dx=5,.dy=0,.luma=7.2,.chroma=2.9,.red=Red::Letters},{.name="letters moving fast",.hold=1,.dx=8,.dy=0,.luma=7.2,.chroma=4.6,.red=Red::Letters},
                       {.name="letters rolling",.hold=1,.dx=2,.dy=-4,.luma=6.2,.chroma=6.4,.red=Red::Letters},
                       {.name="letters moving over film",.hold=2,.dx=3,.dy=0,.luma=5.9,.chroma=kColourLoss,.red=Red::Letters,.colourHold=1,.colourX=2},
                       {.name="film, 24 pictures",.hold=0,.dx=2,.dy=0,.luma=5.3,.chroma=3.4},{.name="letters on film, 24 pictures",.hold=0,.dx=2,.dy=0,.luma=5.3,.chroma=4.1,.red=Red::Letters},
                       {.name="uneven lines, up and sideways",.hold=1,.dx=1,.dy=2,.luma=8,.chroma=1.2,.uneven=true},{.name="uneven lines, red rings",.hold=1,.dx=2,.dy=0,.luma=4.5,.chroma=5.1,.red=Red::Rings,.uneven=true},
                       {.name="uneven lines, red slants on film",.hold=2,.dx=2,.dy=0,.luma=5.4,.chroma=4.2,.red=Red::Slants,.slant=1,.uneven=true},{.name="uneven lines, red strokes over film",.hold=2,.dx=4,.dy=0,.luma=6.2,.chroma=kColourLoss,.red=Red::Strokes,.apart=true,.uneven=true},
                       {.name="uneven lines, red rings, film tilting",.hold=2,.dx=0,.dy=1,.luma=6.2,.chroma=1.3,.red=Red::Rings,.uneven=true},
                       {.name="uneven lines, colour alone",.hold=1,.dx=3,.dy=0,.luma=5.8,.chroma=kColourLoss,.colourOnly=true,.uneven=true},
                       {"still part",1,3,0,5.6,3.3,pictures,"IIIIIIIIIIIIII",0,true,720}};
    bool passed=true;
    for(const bool tenBit:{false,true})for(const bool topFirst:{true,false})for(const auto& test:cases){
        const int bytes=tenBit?2:1,top=tenBit?1023:255,width=test.width;
        const auto inCaption=[&](int component,int y,int border){
            const int row=component?2*y:y;
            return (test.captionX||test.captionY)&&row>=captionTop+border&&row<captionEnd-border;
        };
        // One sample of the complete picture at a moment (two moments per picture).
        const auto drawn=[&](int moment,int component,int x,int y){
            const double at=component?2*x:x;
            if(inCaption(component,y,0)){
                const double letters=std::sin((at-test.captionX*moment)*.45)*std::sin((y-test.captionY*moment)*.9);
                return component?top/2:int(std::lround(top*(.5+.4*std::clamp(3*letters,-1.0,1.0))));
            }
            if(at<test.side||at>=width-test.side)return component?top/2:top/16;
            const bool frozen=test.colourOnly&&!component;
            const bool own=component&&test.colourHold;
            const double dx=own?test.colourX:test.dx,dy=own?test.colourY:test.dy;
            const int hold=own?test.colourHold:test.hold;
            const double shown=frozen||(test.still&&at<stillEnd)?0:hold?moment-moment%hold:2.5*(moment/5*2+(moment%5>1));
            const double scene=moment/2<test.cut?0:2.1,row=y-(component&&test.uneven?.5*(y&1):0)-dy*shown/(component?2:1);
            if(test.bars&&!component)return int(std::lround(top*(.5+.35*std::clamp(4*std::sin((at-test.dx*shown)*.09+row*.4),-1.0,1.0))));
            if(test.railing&&!component&&std::fmod(at-test.dx*shown+960,192)<96)
                return int(std::lround(top*(.5+.35*std::clamp(2*std::sin((at-test.dx*shown+test.slant*row)*2*std::numbers::pi/test.railing),-1.0,1.0))));
            if(test.sparse){
                const double along=at-test.dx*moment;
                const bool ink=std::fmod(along,200)<12&&std::sin(y*.8+3*std::sin(along*.5))>-.5;
                return component?top/2:int(std::lround(top*(ink?.92:.05)));
            }
            if(test.red!=Red::None&&component){
                const double along=at-dx*(test.apart?moment:shown)+960;
                double line=.24*std::sin(std::hypot(std::fmod(along,96)-48,2*row-68)*test.fine);
                if(test.red==Red::Weave)line=.23*std::clamp(3*std::sin(along*.5),-1.0,1.0)+(y&1?.062:-.062);
                if(test.red==Red::Slants)line=.2*std::sin((along-(test.slant?test.slant:2)*row)*.7854);
                if(test.red==Red::Letters){         // coloured letters with level edges
                    const double a=std::fmod(along,24),b=std::fmod(row+476,14);
                    line=b<10&&(a<4||(a<16&&(b<2||(b>=4&&b<5)||b>=8)))?.22:-.2;
                }
                if(test.red==Red::Strokes)line=std::fmod(along+1.2*row,24)<8?.22:-.2+.08*std::sin((at-test.dx*shown)*.06+row*.09);
                return int(std::lround(top*(component==1?.45-.2*line:.7+line)));
            }
            const double u=at-dx*shown,grid=std::sin(u*.37+scene)*std::sin(row*1.3+std::sin(u*.05)*4+scene*3);
            const double wave=std::sin(u*.061+row*.043+scene)+.6*std::sin(u*.153-row*.211+scene*2);
            return int(std::lround(top*(.5+.13*wave+(component?.05:.16)*grid+(frozen?.015*(moment/2%2):0))));
        };
        // The same while the picture fades to grey.
        const auto truth=[&](int moment,int component,int x,int y){
            const int value=drawn(moment,component,x,y);
            if(!test.fade)return value;
            const double grey=(top+1)/2.0;
            return int(std::lround(grey+(value-grey)*(1-std::clamp((moment-4)/test.fade,0.0,1.0))));
        };
        AVBufferRef* pool=av_hwframe_ctx_alloc(hardware);
        auto* poolContext=pool?reinterpret_cast<AVHWFramesContext*>(pool->data):nullptr;
        if(!poolContext)return 3;
        poolContext->format=AV_PIX_FMT_D3D12;poolContext->sw_format=tenBit?AV_PIX_FMT_P010:AV_PIX_FMT_NV12;
        poolContext->width=width;poolContext->height=height;
        bool ok=av_hwframe_ctx_init(pool)>=0;
        std::vector<Frame> inputs;
        for(int n=0;ok&&n<pictures;++n){
            Frame packed(av_frame_alloc(),release),uploaded(av_frame_alloc(),release);
            packed->format=poolContext->sw_format;packed->width=width;packed->height=height;
            ok=av_frame_get_buffer(packed.get(),32)>=0;
            for(int component=0;ok&&component<3;++component)for(int y=0;y<(component?height/2:height);++y)for(int x=0;x<(component?width/2:width);++x){
                const int second=test.stream[n]=='I'&&(y&1)==(topFirst?1:0);
                const int value=truth(2*n+second,component,x,y);
                auto* to=component?packed->data[1]+ptrdiff_t(y)*packed->linesize[1]+(2*x+component-1)*bytes
                                  :packed->data[0]+ptrdiff_t(y)*packed->linesize[0]+x*bytes;
                if(bytes==2){to[0]=uint8_t(value<<6);to[1]=uint8_t(value>>2);}else *to=uint8_t(value);
            }
            ok=ok&&av_hwframe_get_buffer(pool,uploaded.get(),0)>=0&&av_hwframe_transfer_data(uploaded.get(),packed.get(),0)>=0;
            uploaded->pts=3600*n;uploaded->duration=3600;
            uploaded->flags=test.stream[n]=='P'?0:AV_FRAME_FLAG_INTERLACED|(topFirst?AV_FRAME_FLAG_TOP_FIELD_FIRST:0);
            inputs.push_back(std::move(uploaded));
        }
        Microsoft::WRL::ComPtr<ID3D12InfoQueue> messages;
        if(SUCCEEDED(device.device()->QueryInterface(IID_PPV_ARGS(&messages))))messages->ClearStoredMessages();
        media::FFmpegDeinterlacer plain,motion;
        ok=ok&&plain.open(inputs[0].get(),nullptr,1,90000,25,1,{},media::GpuDeinterlace::Bwdif)&&
            motion.open(inputs[0].get(),nullptr,1,90000,25,1,{},media::GpuDeinterlace::Motion)&&motion.path()=="d3d12-motion";
        std::vector<std::array<Frame,2>> results;
        const auto collect=[&]{
            for(;;){
                const AVFrame *a=nullptr,*b=nullptr;
                const int first=plain.receive(&a),second=motion.receive(&b);
                if(first<0||second<0){ok=ok&&first==second;return;}
                results.push_back({Frame(av_frame_clone(a),release),Frame(av_frame_clone(b),release)});
            }
        };
        int held=0;
        for(int n=0;ok&&n<pictures;++n){
            // With all earlier passes finished, only the neighbours in time may still be held.
            if(n==pictures-1)for(const auto& pair:results)for(const auto& result:pair){
                const auto& sync=reinterpret_cast<const AVD3D12VAFrame*>(result->data[0])->sync_ctx;
                if(sync.fence)ok=ok&&SUCCEEDED(sync.fence->SetEventOnCompletion(sync.fence_value,nullptr));
            }
            ok=ok&&plain.push(inputs[n].get())>=0&&motion.push(inputs[n].get())>=0;
            if(ok)collect();
        }
        for(const auto& input:inputs){              // a progressive picture is its own result
            int others=av_buffer_get_ref_count(input->buf[0])-1;
            for(const auto& pair:results)for(const auto& result:pair)others-=result->buf[0]->data==input->buf[0]->data;
            held+=others>0;
        }
        ok=ok&&held<=4&&plain.push(nullptr)>=0&&motion.push(nullptr)>=0;
        if(ok)collect();
        unsigned changedLines=0,edgeDifferent=0;
        unsigned stillDifferent=0;
        double error[2][3]{},samples[3]{},worstField=0,worstColour=0; // [BWDIF, motion][luma, chroma, caption], after settling
        for(size_t n=0;ok&&n<results.size();++n){
            const auto& pair=results[n];
            const int moment=int(pair[0]->pts/3600),picture=moment/2;   // the output clock is twice as fine
            const bool interlaced=test.stream[picture]=='I';
            ok=pair[0]->pts==pair[1]->pts&&pair[0]->duration==pair[1]->duration;
            double field[2]{},colour[2]{},colourSamples=0;
            for(int plane=0;ok&&plane<2;++plane){
                std::vector<uint8_t> pixels[2];
                ok=readGpuPlane(device,readback,pair[0].get(),plane,pixels[0])&&readGpuPlane(device,readback,pair[1].get(),plane,pixels[1]);
                const int step=plane?2:1,w=width/step,h=height/step;
                for(int y=0;ok&&y<h;++y)for(int x=0;x<w;++x)for(int part=0;part<step;++part){
                    const bool kept=!interlaced||(y&1)==((moment&1)==0?(topFirst?0:1):(topFirst?1:0));
                    const int want=truth(moment,plane?1+part:0,x,y);int got[2];
                    for(int k=0;k<2;++k){
                        const auto* at=pixels[k].data()+(size_t(y)*width+size_t(x)*step+part)*bytes;
                        got[k]=bytes==2?(at[0]|at[1]<<8)>>6:*at;
                    }
                    if(kept){changedLines+=got[1]!=want;continue;}
                    if(n==0||n+1==results.size()){edgeDifferent+=got[0]!=got[1];continue;}
                    if(x<16/step||x>=w-16/step)continue;    // what enters the picture has no past
                    if(test.still&&x*step<stillEnd+16){     // nothing moves: nothing may be invented
                        if(x*step<stillEnd-16)stillDifferent+=got[1]!=want;
                        continue;
                    }
                    if(inCaption(plane,y,0)&&(plane||!inCaption(plane,y,8)))continue;
                    const int since=moment-(picture<test.cut?0:2*test.cut),kind=inCaption(plane,y,8)?2:plane;
                    if(since>=settled)++samples[kind];
                    colourSamples+=plane;
                    for(int k=0;k<2;++k){
                        const double d=double(got[k]-want)*255/top;
                        (plane?colour:field)[k]+=d*d;
                        if(since>=settled)error[k][kind]+=d*d;
                    }
                }
            }
            if(field[0]>0)worstField=std::max(worstField,field[1]/field[0]);
            if(moment>=settled&&colourSamples)worstColour=std::max(worstColour,std::max(colour[1],colourSamples/12)/std::max(colour[0],colourSamples/12));
        }
        // Both may be nearly free of errors, where nothing moves. What lies below the rounding to 8 bits does not count.
        const auto gain=[&](int plane){
            const double rounding=std::max(samples[plane]/12,1.0);
            return 10*std::log10(std::max(error[0][plane],rounding)/std::max(error[1][plane],rounding));
        };
        const auto wanted=size_t(pictures+std::ranges::count(test.stream,'I'));
        ok=ok&&results.size()==wanted&&!changedLines&&!edgeDifferent&&!stillDifferent&&gain(0)>test.luma&&gain(1)>test.chroma&&(!(test.captionX||test.captionY)||gain(2)>test.caption)&&worstField<1.05&&worstColour<1.1&&!gpuValidationErrors(device.device());
        std::cout<<"GPU MOTION "<<(tenBit?"P010":"NV12")<<(topFirst?" top":" bottom")<<" first, "<<test.name<<": outputs="<<results.size()<<" held="<<held
                 <<" changedLines="<<changedLines<<" edgeDifferent="<<edgeDifferent<<" gainLuma="<<gain(0)<<" gainChroma="<<gain(1)<<" gainCaption="<<gain(2)<<" stillDifferent="<<stillDifferent<<" worstField="<<worstField<<" worstColour="<<worstColour<<" ok="<<ok<<'\n';
        passed=passed&&ok;
        results.clear();inputs.clear();
        av_buffer_unref(&pool);
    }
    av_buffer_unref(&hardware);
    return passed?0:1;
}
int enginePlayback(const wchar_t* path,const wchar_t* directory,const wchar_t* effects){
    CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    const std::filesystem::path out=directory;std::filesystem::create_directories(out);
    Logger::instance().openFile((out/L"player.log").wstring());Logger::instance().setConsoleEnabled(false);
    HWND window=CreateWindowExW(0,L"STATIC",L"Network and deinterlace playback regression",WS_POPUP,0,0,960,540,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!window)return 2;ShowWindow(window,SW_SHOWNOACTIVATE);
    engine::EngineController player;player.setVolume(0,true);
    engine::PlayerOptions options;options.nr=std::wstring_view(effects)==L"nr-xess";options.fg=options.nr;options.fgMultiplier=2;
    options.settings.nrRuntime=engine::NrRuntime::NvidiaOriginal;options.settings.nrPolicy=pipeline::NrSizePolicy::Realtime;
    options.settings.frameGenerationBackend=engine::FrameGenerationBackend::XeSS;
    options.deinterlaceFollowMotion=std::wstring_view(effects)==L"motion";
    options.deinterlaceGpuBwdif=options.deinterlaceFollowMotion||std::wstring_view(effects)==L"bwdif";
    player.open(window,path,options);
    auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(35);
    uint64_t frames=0,generated=0;bool audio=false,failed=false,nr=false,fg=false,playing=false,gpuBwdif=false;
    while(std::chrono::steady_clock::now()<deadline){
        MSG msg;while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}
        const auto s=player.snapshot();failed|=s.failed;audio|=s.audioAvailable;nr|=s.nrActive;fg|=s.fgActive;
        gpuBwdif|=s.sourceNotice.find(options.deinterlaceFollowMotion?L"GPU 运动跟随":L"GPU BWDIF")!=std::wstring::npos;
        frames=std::max(frames,s.metrics.flow.counters.realPresented);generated=std::max({generated,s.metrics.flow.counters.generatedPresented,s.metrics.flow.counters.xessSdkGenerated});
        playing|=s.transport==engine::TransportState::Playing;
        if(failed||s.transport==engine::TransportState::Ended||frames>=100)break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    const auto stopAt=std::chrono::steady_clock::now();player.stop();
    const auto stopMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-stopAt).count();
    DestroyWindow(window);
    std::cout<<"ENGINE frames="<<frames<<" generated="<<generated<<" audio="<<audio<<" nr="<<nr<<" fg="<<fg<<" gpuBwdif="<<gpuBwdif<<" failed="<<failed<<" playing="<<playing<<" stopMs="<<stopMs<<std::endl;
    return !failed&&playing&&frames>10&&stopMs<2500&&(!options.nr||(nr&&fg&&generated>0))&&gpuBwdif==options.deinterlaceGpuBwdif?0:1;
}
int wmain(int argc,wchar_t** argv){
    if(argc==2&&std::wstring_view(argv[1])==L"--gpu-bwdif")return gpuBwdifMatchesSoftware();
    if(argc==2&&std::wstring_view(argv[1])==L"--gpu-motion")return gpuMotionFollows();
    if(argc==2&&std::wstring_view(argv[1])==L"--field-duration"){
        media::FFmpegDeinterlacer filter;
        AVFrame* input=av_frame_alloc();
        if(!input)return 2;
        input->width=72;input->height=48;input->format=AV_PIX_FMT_YUV420P;
        input->flags=AV_FRAME_FLAG_INTERLACED|AV_FRAME_FLAG_TOP_FIELD_FIRST;
        input->duration=1800; // 20 ms metadata for each of two 40 ms decoded picture intervals.
        bool ok=av_frame_get_buffer(input,32)>=0;
        for(unsigned plane=0;ok&&plane<3;++plane)
            memset(input->data[plane],plane==0?96:128,size_t(input->linesize[plane])*(plane==0?48:24));
        ok=ok&&filter.open(input,nullptr,1,90000,50,1);
        int n=0;int64_t firstPts=0;const AVFrame* output=nullptr;
        const auto receive=[&]{
            while(filter.receive(&output)>=0){
                if(!n)firstPts=output->pts;
                const auto offset=(output->pts-firstPts)*double(filter.timeBaseNum())/filter.timeBaseDen();
                ok=ok&&std::abs(offset-n*.02)<.0001;
                ++n;
            }
        };
        for(int i=0;ok&&i<8;++i){input->pts=3600*i;ok=filter.push(input)>=0;receive();}
        if(ok){ok=filter.push(nullptr)>=0;receive();}
        av_frame_free(&input);
        std::cout<<"Field cadence fixture outputs="<<n<<" picture_fps="<<filter.observedPictureRate()<<'\n';
        return ok&&n==16&&std::abs(filter.observedPictureRate()-25)<.0001?0:1;
    }
    if(argc==2&&std::wstring_view(argv[1])==L"--field-order"){
        // #362: pictures whose flag names the wrong first field. Each field is one
        // grey level, later fields brighter, so the output brightness climbs field
        // by field only in the order the fields were shot.
        const auto run=[](bool topShotFirst,std::optional<bool> order,std::vector<double>& means){
            media::FFmpegDeinterlacer filter;
            AVFrame* input=av_frame_alloc();
            if(!input)return false;
            input->width=72;input->height=48;input->format=AV_PIX_FMT_YUV420P;input->duration=3600;
            bool ok=av_frame_get_buffer(input,32)>=0;
            const AVFrame* output=nullptr;
            const auto receive=[&]{
                while(filter.receive(&output)>=0){
                    double sum=0;
                    for(int y=0;y<output->height;++y)for(int x=0;x<output->width;++x)sum+=output->data[0][ptrdiff_t(y)*output->linesize[0]+x];
                    means.push_back(sum/(output->width*output->height));
                }
            };
            for(int i=0;ok&&i<8;++i){
                ok=av_frame_make_writable(input)>=0;
                input->flags=AV_FRAME_FLAG_INTERLACED|(topShotFirst?0:AV_FRAME_FLAG_TOP_FIELD_FIRST);input->pts=3600*i;
                for(int y=0;ok&&y<48;++y)memset(input->data[0]+ptrdiff_t(y)*input->linesize[0],40+10*(2*i+((y&1)==(topShotFirst?1:0))),72);
                for(unsigned plane=1;ok&&plane<3;++plane)memset(input->data[plane],128,size_t(input->linesize[plane])*24);
                if(ok&&!i)ok=filter.open(input,nullptr,1,90000,25,1,order);
                if(ok){ok=filter.push(input,nullptr,order)>=0;receive();}
            }
            if(ok){ok=filter.push(nullptr)>=0;receive();}
            av_frame_free(&input);
            return ok;
        };
        const auto climbs=[](const std::vector<double>& means){
            for(size_t n=1;n<means.size();++n)if(means[n]<=means[n-1])return false;
            return means.size()==16;
        };
        bool ok=true;
        for(const bool topFirst:{true,false}){
            std::vector<double> forced,flagged;
            ok=run(topFirst,topFirst,forced)&&run(topFirst,{},flagged)&&ok;
            std::cout<<"Field order fixture "<<(topFirst?"top":"bottom")<<" first, forced:";for(double m:forced)std::cout<<' '<<int(m+.5);
            std::cout<<"\n  flag only:";for(double m:flagged)std::cout<<' '<<int(m+.5);std::cout<<'\n';
            // The control proves the fixture sees the order: by the flag alone the
            // same pictures go the other way round and the brightness steps back.
            ok=ok&&climbs(forced)&&flagged.size()==16&&!climbs(flagged);
        }
        return ok?0:1;
    }
    if(argc<3)return 2;
    if(std::wstring_view(argv[2])==L"engine")return argc>=4?enginePlayback(argv[1],argv[3],argc>=5?argv[4]:L"off"):2;
    std::atomic<bool> cancel=false;
    source::SourceOpenDesc desc;desc.path=argv[1];desc.cancelled=&cancel;
    if(std::wstring_view(argv[2])==L"cancel"){
        desc.preferHardwareDecode=false;
        std::jthread stop([&]{std::this_thread::sleep_for(std::chrono::milliseconds(200));cancel=true;});
        source::MediaFileSource input;const auto start=std::chrono::steady_clock::now();const bool opened=input.open(desc);
        const auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        std::cout<<"CANCEL opened="<<opened<<" milliseconds="<<ms<<std::endl;return !opened&&ms<2500?0:1;
    }
    if(argc<7)return 2;
    desc.deinterlaceGpuBwdif=std::wstring_view(argv[2])==L"hardware-bwdif";
    desc.preferHardwareDecode=desc.deinterlaceGpuBwdif||std::wstring_view(argv[2])==L"hardware";
    desc.requireHardwareDecode=desc.preferHardwareDecode;
    desc.deinterlace=std::wstring_view(argv[3])==L"on";
    const int expected=_wtoi(argv[4]);const double fps=_wtof(argv[5]);
    const bool edgeColor=argc==8&&std::wstring_view(argv[7])==L"--edge-color";
    if(edgeColor)av_log_set_level(AV_LOG_VERBOSE);
    const std::filesystem::path out=argv[6];std::filesystem::create_directories(out);
    std::ofstream fields;
    if(argc==8&&std::wstring_view(argv[7])==L"--field-signatures"){
        fields.open(out/L"fields.csv");
        if(!fields)return 2;
        fields<<"pass,frame,pts100ns,topFirst,even,odd\n";
    }
    Logger::instance().openFile((out/L"source.log").wstring());Logger::instance().setConsoleEnabled(false);
    gfx::D3D12DeviceContext device;Status status=Status::Ok;
    if(desc.preferHardwareDecode){
        gfx::DeviceContextDesc options;options.enableDebugLayer=true;
        if(!device.initialize(options,status))return 3;
        desc.d3d12Device=device.device();desc.d3d12Queue=device.directQueue();desc.d3d12AdapterLuid=device.adapter().luid;
    }
    gfx::CommandSlotRing readback;
    if(desc.preferHardwareDecode&&!readback.initialize(device.device(),device.directQueue(),device.fence(),device.fenceEvent(),4,status))return 3;
    source::MediaFileSource input;
    if(!input.open(desc)){std::wcerr<<L"OPEN FAILED "<<input.errorMessage()<<std::endl;return 1;}
    int failures=0;auto check=[&](bool ok,const char* name){failures+=!ok;std::cout<<(ok?"PASS ":"FAIL ")<<name<<std::endl;};
    {
        media::PacketBitrate meter;
        meter.reset(300000);
        meter.add(299999, 12);
        meter.add(300000, 400);
        meter.add(1300000, 700);
        meter.add(1299999, 200);
        check(!meter.bits(-1) && meter.bits(0)==4800 && meter.bits(1)==5600, "packet counts respect start time and presentation reordering");
        meter.add(16300000, 800);
        check(!meter.bits(0) && meter.bits(16)==6400, "rolling bitrate never aliases stale seconds");
        meter.reset(300000, 1700000);
        meter.add(2200000, 650);
        meter.add(2300000, 120);
        check(!meter.bits(1) && meter.bits(2)==960 && !meter.bits(16), "seek starts on a fresh complete second");
    }
    for(int pass=0;pass<2;++pass){
        if(pass){
            if(media::networkMediaInput(desc.path))break;
            check(input.seek({0,1}),"seek after EOF resets decoder and filter");
        }
        unsigned count=0,pixelSamples=0,networkClockChanges=0;double last=-1e30,first=-1,comb=0;bool chronological=true,progressive=true;
        EdgeColor edge;
        const AVFrame* decoded=nullptr;pipeline::FramePacket packet;source::SourceReadStatus result;
        while((result=input.read(packet,&decoded))==source::SourceReadStatus::Frame){
            check(decoded!=nullptr,"decoded field exists");if(!decoded)break;
            const double seconds=packet.pts.toDouble();
            if(count==0)first=seconds;
            const bool clockReset=(packet.flags&uint32_t(pipeline::FrameFlagBits::Discontinuity))!=0;
            chronological=chronological&&!packet.pts.isUnknown()&&(seconds>last||(media::networkMediaInput(desc.path)&&clockReset));
            if(count&&fps>0){
                const bool regular=std::abs((seconds-last)-1/fps)<0.0001;
                // RTSP's RTP/RTCP clock may legitimately rebase once sender
                // reports arrive. Preserve its PTS and demand reset on reversal.
                if(media::networkMediaInput(desc.path))networkClockChanges+=!regular;
                else check(regular,"field PTS has requested real cadence");
            }
            if(pass&&count==0)check(packet.flags&uint32_t(pipeline::FrameFlagBits::Seek),"first post-seek field carries seek reset");
            last=seconds;progressive=progressive&&!(decoded->flags&AV_FRAME_FLAG_INTERLACED);
            if(edgeColor){
                check(inspectEdgeColor(device,readback,decoded,edge),"visible bottom color planes can be read");
                ++count;
                if(expected<0&&count>=120)break;
                if(expected>=0&&count>unsigned(expected)){check(false,"output remains bounded");break;}
                continue;
            }
            AVFrame* downloaded=nullptr;const AVFrame* pixels=decoded;
            if(decoded->format==AV_PIX_FMT_D3D12||decoded->format==AV_PIX_FMT_D3D11){
                downloaded=av_frame_alloc();
                const bool read=downloaded&&(decoded->format==AV_PIX_FMT_D3D12
                    ?readLuma(device,readback,decoded,downloaded):av_hwframe_transfer_data(downloaded,decoded,0)>=0);
                check(read,"diagnostic GPU readback succeeds");pixels=read?downloaded:nullptr;
            }
            if(pixels&&pixels->data[0]){
                ++pixelSamples;
                double energy=0;
                for(int y=1;y<decoded->height-1;++y)for(int x=0;x<decoded->width;++x){
                    const int a=pixels->data[0][ptrdiff_t(y-1)*pixels->linesize[0]+x];
                    const int b=pixels->data[0][ptrdiff_t(y)*pixels->linesize[0]+x];
                    const int c=pixels->data[0][ptrdiff_t(y+1)*pixels->linesize[0]+x];
                    energy+=std::abs(a-2*b+c);
                }
                comb+=energy/double(decoded->width*(decoded->height-2));
                // Compare the native lines of each output against an unfiltered
                // run. Field counts and increasing PTS alone miss a one-field lag.
                if(fields.is_open()){
                    uint64_t hash[2]={14695981039346656037ull,14695981039346656037ull};
                    for(int y=0;y<decoded->height;++y){
                        const auto* row=pixels->data[0]+ptrdiff_t(y)*pixels->linesize[0];
                        for(int x=0;x<decoded->width;x+=11)hash[y&1]=(hash[y&1]^row[x])*1099511628211ull;
                    }
                    fields<<pass<<','<<count<<','<<packet.pts.to100ns()<<','<<bool(decoded->flags&AV_FRAME_FLAG_TOP_FIELD_FIRST)
                          <<','<<hash[0]<<','<<hash[1]<<'\n';
                }
                if(pass==0&&count<4){
                    std::ofstream image(out/(L"field-"+std::to_wstring(count)+L".pgm"),std::ios::binary);
                    image<<"P5\n"<<decoded->width<<" "<<decoded->height<<"\n255\n";
                    for(int y=0;y<decoded->height;++y)image.write(reinterpret_cast<const char*>(pixels->data[0]+ptrdiff_t(y)*pixels->linesize[0]),decoded->width);
                }
            }
            av_frame_free(&downloaded);++count;
            if(expected<0&&count>=120)break;
            if(expected>=0&&count>unsigned(expected)){check(false,"output remains bounded");break;}
        }
        if(expected<0)check(count==120&&result==source::SourceReadStatus::Frame,"all 120 requested samples decoded without early termination");
        else{check(result==source::SourceReadStatus::Eos,"all tail fields drain to EOF");check(int(count)==expected,"exact field/frame count including EOF");}
        check(count>0&&chronological,"PTS strictly increases across every field");
        if(desc.deinterlace)check(count>0&&progressive,"interlaced fields are delivered as progressive frames");
        if(fps>0)check(std::abs(input.info().averageFps-fps)<0.01,"source metadata reports actual progressive rate");
        if(edgeColor){
            bool correct=edge.samples==count&&count>0;
            for(unsigned c=0;c<3;++c)
                correct=correct&&edge.low[c]>=edgeFixture[c]-3&&edge.high[c]<=edgeFixture[c]+3;
            std::cout<<"EDGE pass="<<pass<<" samples="<<edge.samples
                     <<" Y="<<edge.low[0]<<":"<<edge.high[0]<<" U="<<edge.low[1]<<":"<<edge.high[1]
                     <<" V="<<edge.low[2]<<":"<<edge.high[2]<<" path="<<input.info().deinterlacePath
                     <<" valid="<<correct<<std::endl;
            check(correct,"bottom luma and chroma match the constant-color fixture");
        }
        std::cout<<"RESULT pass="<<pass<<" count="<<count<<" first="<<first<<" last="<<last<<" comb="<<(pixelSamples?comb/pixelSamples:-1)<<" networkClockChanges="<<networkClockChanges<<" pixelSamples="<<pixelSamples<<" deinterlace="<<input.info().deinterlacePath<<" hardware="<<input.info().hardwareDecodeActive<<" failures="<<failures<<std::endl;
        if(desc.deinterlaceGpuBwdif&&desc.deinterlace)check(input.info().deinterlacePath=="d3d12-bwdif","deinterlaced by the GPU BWDIF pass");
        if(result==source::SourceReadStatus::Error)std::wcerr<<input.errorMessage()<<std::endl;
    }
    input.close();
    failures+=int(gpuValidationErrors(device.device()));
    return failures?1:0;
}
