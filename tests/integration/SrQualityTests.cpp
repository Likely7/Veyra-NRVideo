#include "veyra/pipeline/EnhanceGraph.h"
#include "LanczosReference.h"
#include "veyra/engine/GraphDescription.h"
#include "veyra/gfx/D3D12DeviceContext.h"
#include "veyra/gfx/CommandSlotRing.h"
#include "veyra/gfx/XessSrBackend.h"
#include "veyra/sink/ImageExportSink.h"
#include "veyra/source/MediaFileSource.h"
#include "veyra/RuntimePaths.h"
#include "veyra/Log.h"
#include <DirectXPackedVector.h>
#include <d3d12sdklayers.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <fstream>
#include <memory>
#include <array>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>
extern "C" {
#include <libavutil/frame.h>
#include <libavutil/pixfmt.h>
#include <libswscale/swscale.h>
}

// Matched deterministic frames, actual SDK evaluation and output pixels.
// Readbacks are restricted to this test; these are not playback timings.
static int referenceTest(const std::filesystem::path& directory,const std::wstring& path,int seconds,bool moving,bool zeroMotion,int inputHeight,int outputHeight,bool models=false,bool xessOnly=false){
    using namespace veyra;
    std::filesystem::create_directories(directory);Logger::instance().openFile((directory/L"engine.log").wstring());
    gfx::D3D12DeviceContext ctx;gfx::CommandSlotRing ring;Status status;
    if(!ctx.initialize({},status)||!ring.initialize(ctx.device(),ctx.directQueue(),ctx.fence(),ctx.fenceEvent(),4,status))return 2;
    struct Case{const char* name;unsigned quality;bool reference,enabled;unsigned model=0;};
    bool ok=true;
    const std::vector<Case> cases=models
        ?std::vector<Case>{{"dlss-K",0,false,true,0},{"dlss-M",0,false,true,1},{"dlss-L",0,false,true,2}}
        :xessOnly?std::vector<Case>{{"reference",4,true,false},{"bilinear",4,false,false},{"xess",engine::kVideoSrXess,false,true}}
        :std::vector<Case>{{"reference",4,true,false},{"bilinear",4,false,false},
            {"vsr1",1,false,true},{"vsr4",4,false,true},{"dlss",0,false,true},{"fsr",5,false,true}};
    for(const auto test:cases){
        source::MediaFileSource media;source::SourceOpenDesc open;open.path=path;open.preferHardwareDecode=false;
        if(!media.open(open)||!media.seek({seconds,1}))return 2;
        pipeline::FramePacket packet;const AVFrame* natural=nullptr;
        do{
            if(media.read(packet,&natural)!=source::SourceReadStatus::Frame||!natural||natural->width!=3840||natural->height!=2160)return 2;
        }while(packet.pts.toDouble()+1e-6<seconds);
        const double startPts=packet.pts.toDouble();
        engine::EnhancementSettings settings;settings.nr=false;settings.sr=!test.reference;settings.multiplier=1;
        settings.videoSrQuality=test.quality;settings.dlssSrModel=test.model;settings.srTarget=outputHeight==1440?pipeline::SrTarget::Qhd:pipeline::SrTarget::Uhd4K;
        settings.nrPolicy=pipeline::NrSizePolicy::Native;settings.srMotion=zeroMotion?engine::MotionSource::Zero:engine::MotionSource::OpticalFlow;
        engine::StageRequest request;request.height=test.reference?outputHeight:inputHeight;request.width=request.height*16/9;request.sr=settings.sr;
        pipeline::EnhanceGraphDesc desc;engine::describeStages(request,settings,desc);
        desc.enableSr=test.enabled;desc.rgbInput=true;desc.runtimeAbsPath=runtime::localRuntimeDirectory().wstring();
        pipeline::EnhanceGraph graph(ctx,ring);if(!graph.initialize(desc)||!graph.createViews())return 2;
        graph.recordGpuTimings();std::ofstream timings(directory/(std::string(test.name)+"-gpu.csv"));timings<<"frame,srMs\n";
        auto freeFrame=[](AVFrame* frame){av_frame_free(&frame);};
        std::unique_ptr<AVFrame,decltype(freeFrame)> owned(av_frame_alloc(),freeFrame);auto* frame=owned.get();
        if(!frame)return 2;frame->format=AV_PIX_FMT_RGBA;frame->width=request.width;frame->height=request.height;
        if(av_frame_get_buffer(frame,32)<0)return 2;
        auto* scaler=sws_getContext(natural->width,natural->height,AVPixelFormat(natural->format),frame->width,frame->height,AV_PIX_FMT_RGBA,SWS_LANCZOS,nullptr,nullptr,nullptr);
        if(!scaler)return 2;
        // swscale defaults to BT.601; explicitly retain the actual video's
        // matrix and range when making the controlled low-resolution input.
        const int matrix=(natural->colorspace==AVCOL_SPC_BT709||
            (natural->colorspace==AVCOL_SPC_UNSPECIFIED&&natural->height>=720))?SWS_CS_ITU709:
            natural->colorspace==AVCOL_SPC_BT2020_NCL?SWS_CS_BT2020:SWS_CS_ITU601;
        const int* coefficients=sws_getCoefficients(matrix);
        if(sws_setColorspaceDetails(scaler,coefficients,natural->color_range==AVCOL_RANGE_JPEG,
            coefficients,1,0,1<<16,1<<16)<0){sws_freeContext(scaler);return 2;}
        bool passed=true;uint64_t firstEvaluations=0;double lastPts=0;
        for(unsigned i=0;i<32&&passed;++i){
            if(i&&moving&&(media.read(packet,&natural)!=source::SourceReadStatus::Frame||!natural)){passed=false;break;}
            if(sws_scale(scaler,natural->data,natural->linesize,0,natural->height,frame->data,frame->linesize)!=frame->height){passed=false;break;}
            frame->color_range=AVCOL_RANGE_JPEG;frame->color_primaries=natural->color_primaries;frame->color_trc=natural->color_trc;frame->colorspace=AVCOL_SPC_RGB;
            pipeline::EnhanceGraph::FrameOutputs out;
            lastPts=moving?packet.pts.toDouble():seconds+i/30.0;
            passed=graph.process(frame,lastPts*1000,i==0,out,i+1)&&ring.waitIdle();
            for(const auto& t:graph.takeGpuTimings()){const auto& v=t.gpu[size_t(diagnostics::GpuStage::Sr)];if(v.milliseconds)timings<<t.identity.sourceFrameId<<','<<*v.milliseconds<<'\n';}
            if(i==0)firstEvaluations=graph.metrics().srEvaluateCount;
            if(passed&&(i==0||i==7||i==31)){
                sink::RgbaImage image;passed=sink::readRgba8(ctx,ring,graph.videoFrameResource(out.videoSlot),image)&&
                    sink::saveImage((directory/(std::string(test.name)+"-f"+std::to_string(i+1)+".png")).wstring(),image,false);
            }
        }
        sws_freeContext(scaler);
        const auto evaluations=graph.metrics().srEvaluateCount;
        passed=passed&&evaluations==(test.enabled?32u:0u);ok=passed&&ok;
        std::cout<<"SR_REFERENCE case="<<test.name<<" moving="<<moving<<" zeroMotion="<<zeroMotion<<" source="<<request.width<<'x'<<request.height
                 <<" target="<<desc.workWidth<<'x'<<desc.workHeight<<" sourceStartPts="<<startPts<<" sourceEndPts="<<packet.pts.toDouble()
                 <<" firstEvaluations="<<firstEvaluations<<" evaluations="<<evaluations<<" passed="<<passed<<std::endl;
        ring.drainQueue();graph.shutdown();media.close();
    }
    ring.shutdown();ctx.shutdown();return ok?0:1;
}


// ---- double RTX Video SR and supersampling (2026-10-28) ------------------------
// Base SR, a Lanczos-2 AA reduction of the first AI result, then a second SR with
// real SDK evaluations: sizes, the reduction against a CPU reference of the
// graph's own first result, and both HDR restores against the bases they must
// use. Supersampling: one pass shrunk into the output, against a CPU reference
// of the same graph's larger result. Readbacks are restricted to this test.
namespace stage {
using namespace veyra;
// Creating the file named in VEYRA_TEST_STOP ends a long run between two frames, without killing a process that holds the GPU.
bool stopRequested(){
    static const std::filesystem::path file=[]{wchar_t name[1024]{};const DWORD n=GetEnvironmentVariableW(L"VEYRA_TEST_STOP",name,1024);return std::filesystem::path(n&&n<1024?name:L"");}();
    return !file.empty()&&std::filesystem::exists(file);
}
// Copy a texture in a known state to the CPU and restore that state.
bool read(gfx::D3D12DeviceContext& ctx,gfx::CommandSlotRing& ring,ID3D12Resource* tex,D3D12_RESOURCE_STATES state,unsigned bytesPerPixel,sink::RgbaImage& img){
    if(!tex)return false;
    const auto d=tex->GetDesc();D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};UINT64 total=0;
    ctx.device()->GetCopyableFootprints(&d,0,1,0,&fp,nullptr,nullptr,&total);
    D3D12_HEAP_PROPERTIES heap{};heap.Type=D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC buffer{};buffer.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;buffer.Width=total;buffer.Height=1;
    buffer.DepthOrArraySize=1;buffer.MipLevels=1;buffer.SampleDesc.Count=1;buffer.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    Microsoft::WRL::ComPtr<ID3D12Resource> readback;
    if(FAILED(ctx.device()->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&buffer,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&readback))))return false;
    Status st=Status::Ok;const auto slot=ring.slotCount()-1;auto* list=ring.acquire(slot,st);if(!list)return false;
    D3D12_RESOURCE_BARRIER b{};b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition={tex,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,state,D3D12_RESOURCE_STATE_COPY_SOURCE};list->ResourceBarrier(1,&b);
    D3D12_TEXTURE_COPY_LOCATION src{},dst{};src.pResource=tex;src.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    dst.pResource=readback.Get();dst.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;dst.PlacedFootprint=fp;
    list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
    std::swap(b.Transition.StateBefore,b.Transition.StateAfter);list->ResourceBarrier(1,&b);
    if(!ring.submitAndSignal(slot)||!ring.waitIdle())return false;
    uint8_t* data=nullptr;D3D12_RANGE range{0,SIZE_T(total)};
    if(FAILED(readback->Map(0,&range,reinterpret_cast<void**>(&data))))return false;
    img.width=uint32_t(d.Width);img.height=d.Height;img.pixels.resize(size_t(img.width)*img.height*bytesPerPixel);
    for(UINT y=0;y<img.height;++y)std::memcpy(img.pixels.data()+size_t(y)*img.width*bytesPerPixel,data+fp.Offset+size_t(y)*fp.Footprint.RowPitch,size_t(img.width)*bytesPerPixel);
    D3D12_RANGE none{0,0};readback->Unmap(0,&none);return true;
}
double decode(uint8_t v){const double c=v/255.0;return c<=0.04045?c/12.92:std::pow((c+0.055)/1.055,2.4);}
double encode(double c){c=std::clamp(c,0.0,1.0);return 255.0*(c<=0.0031308?c*12.92:1.055*std::pow(c,1.0/2.4)-0.055);}
float half(const sink::RgbaImage& img,size_t i){uint16_t h;std::memcpy(&h,img.pixels.data()+i*2,2);return DirectX::PackedVector::XMConvertHalfToFloat(h);}
// Natural-ish detail at every frequency: zone plate, hard blocks, thin lines and noise.
sink::RgbaImage pattern(unsigned w,unsigned h){
    sink::RgbaImage img;img.width=w;img.height=h;img.pixels.resize(size_t(w)*h*4);uint32_t seed=12345;
    for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){
        const double u=double(x)/w,v=double(y)/h;seed=seed*1664525u+1013904223u;const double noise=((seed>>24)&255)/255.0-0.5;
        const double zone=0.5+0.5*std::sin((u*u+v*v)*w*0.35),block=((x/37+y/53)%2)?0.85:0.15;
        double r=0.15+0.55*u+0.2*zone*(v<0.5)+0.06*noise,g=0.2+0.5*v+0.25*block*(u>0.5)+0.06*noise,b=0.3+0.3*zone*(u<0.5)+0.3*block*(v>0.5)+0.06*noise;
        if((x+y)%61<2||(x>w/2&&(x+2*y)%47==0))r=g=b=0.95;
        auto* p=&img.pixels[(size_t(y)*w+x)*4];
        p[0]=uint8_t(std::clamp(r,0.0,1.0)*255+0.5);p[1]=uint8_t(std::clamp(g,0.0,1.0)*255+0.5);p[2]=uint8_t(std::clamp(b,0.0,1.0)*255+0.5);p[3]=255;
    }
    return img;
}
struct FreeFrame{void operator()(AVFrame* f)const{av_frame_free(&f);}};
using Frame=std::unique_ptr<AVFrame,FreeFrame>;
Frame sdrFrame(const sink::RgbaImage& img){
    Frame f(av_frame_alloc());if(!f)return {};
    f->format=AV_PIX_FMT_RGBA;f->width=int(img.width);f->height=int(img.height);
    if(av_frame_get_buffer(f.get(),32)<0)return {};
    for(unsigned y=0;y<img.height;++y)std::memcpy(f->data[0]+size_t(y)*f->linesize[0],img.pixels.data()+size_t(y)*img.width*4,size_t(img.width)*4);
    f->color_range=AVCOL_RANGE_JPEG;f->colorspace=AVCOL_SPC_RGB;f->color_trc=AVCOL_TRC_IEC61966_2_1;f->color_primaries=AVCOL_PRI_BT709;
    return f;
}
// The same picture as P010 PQ BT.2020: 0..200 nits with 1000-nit lines.
Frame hdrFrame(const sink::RgbaImage& img){
    Frame f(av_frame_alloc());if(!f)return {};
    f->format=AV_PIX_FMT_P010;f->width=int(img.width);f->height=int(img.height);
    f->color_range=AVCOL_RANGE_MPEG;f->colorspace=AVCOL_SPC_BT2020_NCL;f->color_primaries=AVCOL_PRI_BT2020;f->color_trc=AVCOL_TRC_SMPTE2084;
    if(av_frame_get_buffer(f.get(),32)<0)return {};
    const auto pq=[](double nits){const double y=std::pow(std::clamp(nits/10000.0,0.0,1.0),2610.0/16384.0);
        return std::pow((3424.0/4096.0+2413.0/128.0*y)/(1+2392.0/128.0*y),2523.0/32.0);};
    std::vector<double> yv(size_t(img.width)*img.height),cbv(yv.size()),crv(yv.size());
    for(size_t i=0;i<yv.size();++i){
        const auto* p=&img.pixels[i*4];const bool bright=p[0]==242&&p[1]==242&&p[2]==242;
        const double R=pq(bright?1000:decode(p[0])*200),G=pq(bright?1000:decode(p[1])*200),B=pq(bright?1000:decode(p[2])*200);
        const double Y=0.2627*R+0.6780*G+0.0593*B;yv[i]=Y;cbv[i]=(B-Y)/1.8814;crv[i]=(R-Y)/1.4746;
    }
    const auto q=[](double v){return uint16_t(std::clamp(std::lround(v),0l,1023l)<<6);};
    for(unsigned y=0;y<img.height;++y)for(unsigned x=0;x<img.width;++x)
        reinterpret_cast<uint16_t*>(f->data[0]+size_t(y)*f->linesize[0])[x]=q(64+876*yv[size_t(y)*img.width+x]);
    for(unsigned y=0;y<img.height/2;++y)for(unsigned x=0;x<img.width/2;++x){
        double cb=0,cr=0;for(unsigned k=0;k<4;++k){const size_t i=size_t(y*2+k/2)*img.width+x*2+k%2;cb+=cbv[i]/4;cr+=crv[i]/4;}
        auto* row=reinterpret_cast<uint16_t*>(f->data[1]+size_t(y)*f->linesize[1]);row[x*2]=q(512+896*cb);row[x*2+1]=q(512+896*cr);
    }
    return f;
}
struct Run{bool ok=false;sink::RgbaImage output,srInput,firstLinear;double srMs=-1,srP95Ms=-1;uint64_t evaluations=0;pipeline::Extent srIn{},srOut{},work{},first{};bool enabled=false;};
Run run(gfx::D3D12DeviceContext& ctx,gfx::CommandSlotRing& ring,const AVFrame* frame,bool hdr,const engine::EnhancementSettings& settings,
        bool readSrInput,bool still=false,bool uncompressed=false,unsigned frames=6,bool readFirst=false,uint32_t liveSharpness=0){
    engine::StageRequest request;request.width=unsigned(frame->width);request.height=unsigned(frame->height);request.sr=settings.sr;
    request.nvidiaAdapter=ctx.adapter().isNvidia;request.amdAdapter=ctx.adapter().vendorId==0x1002;
    request.stillImage=still;request.uncompressedSource=uncompressed;request.nr=settings.nr;
    request.amdAdapter=ctx.adapter().vendorId==0x1002;  // AMD VideoSR only runs when this is known
    pipeline::EnhanceGraphDesc desc;engine::describeStages(request,settings,desc);
    desc.rgbInput=!hdr;desc.hdrInput=hdr;desc.hdrOutput=hdr;desc.outputDitherStep=0;desc.runtimeAbsPath=runtime::localRuntimeDirectory().wstring();
    Run r;r.srIn={desc.srInputWidth,desc.srInputHeight};r.srOut={desc.srOutputWidth,desc.srOutputHeight};r.work={desc.workWidth,desc.workHeight};r.first={desc.firstSrWidth,desc.firstSrHeight};
    if(!desc.fixedExecutionPlanError.empty()){std::cout<<"plan error: "<<desc.fixedExecutionPlanError<<std::endl;return r;}
    pipeline::EnhanceGraph graph(ctx,ring);
    if(!graph.initialize(desc)||!graph.createViews()){graph.shutdown();return r;}
    graph.recordGpuTimings();std::vector<double> ms;pipeline::EnhanceGraph::FrameOutputs out;bool ok=true;
    for(unsigned i=0;i<frames&&ok;++i){
        if(stopRequested()){ok=false;break;}
        if(i==2&&liveSharpness){
            auto edited=settings;edited.fsrSrSharpness=liveSharpness;
            if(engine::requiresGraphRebuild(settings,edited)||!graph.applySettings(edited)){ok=false;break;}
        }
        out={};ok=graph.process(frame,i*33.333333,i==0,out,i+1)&&ring.waitIdle();
        for(const auto& t:graph.takeGpuTimings()){const auto& v=t.gpu[size_t(diagnostics::GpuStage::Sr)];if(v.milliseconds&&t.identity.sourceFrameId>2)ms.push_back(*v.milliseconds);}
    }
    if(ok){auto* tex=graph.videoFrameResource(out.videoSlot);
        ok=tex&&read(ctx,ring,tex,D3D12_RESOURCE_STATE_COMMON,tex->GetDesc().Format==DXGI_FORMAT_R16G16B16A16_FLOAT?8:4,r.output);}
    // The single-step and prescale SDR paths leave the encoded SR input in COMMON.
    if(ok&&readSrInput)ok=read(ctx,ring,graph.diagnosticVideoSrInput(),hdr?D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE:D3D12_RESOURCE_STATE_COMMON,4,r.srInput);
    if(ok&&readFirst)ok=read(ctx,ring,graph.diagnosticFirstSrLinear(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,8,r.firstLinear);
    r.evaluations=graph.metrics().srEvaluateCount;r.enabled=graph.srEnabled();
    if(!ms.empty()){
        std::sort(ms.begin(),ms.end());r.srMs=ms[ms.size()/2];
        r.srP95Ms=ms[(ms.size()*95+99)/100-1];
    }
    r.ok=ok;out={};ring.drainQueue();graph.shutdown();return r;
}
engine::EnhancementSettings vsr(unsigned quality,pipeline::SrTarget target){
    engine::EnhancementSettings s;s.nr=false;s.sr=quality!=0;s.multiplier=1;s.videoSrQuality=quality?quality:engine::kDefaultVideoSrQuality;
    s.srTarget=target;s.srMotion=engine::MotionSource::Zero;s.hdrOutputMode=engine::HdrOutputMode::ScRgb;
    return s;
}
// Base SR to `target`, its result reduced to `reduce`, then a second SR to `second`.
engine::EnhancementSettings twoPass(unsigned quality,pipeline::SrTarget target,pipeline::SrPrescale reduce,pipeline::SrTarget second,unsigned secondQuality){
    auto s=vsr(quality,target);s.dualSrEnabled=true;s.srPrescale=reduce;s.dualSrTarget=second;s.dualSrQuality=secondQuality;
    return s;
}
// Exact sinc reference in linear light. SR's 8-bit surface is decoded before
// filtering; first-pass textures and scRGB outputs are already linear.
std::vector<double> shrink(const sink::RgbaImage& img, unsigned w, unsigned h, bool fp16, bool hdr = false)
{
    struct Tap { int i; double weight; };
    using Color = std::array<double,3>;
    const auto axis = [](unsigned source, unsigned output) {
        std::vector<std::vector<Tap>> result(output);
        const double scale = double(source)/output;
        for (unsigned p = 0; p < output; ++p) {
            const double center = (p+0.5)*scale-0.5, stretch = std::max(1.0,scale);
            double sum = 0;
            for (int i = int(std::floor(center-2*stretch))+1; i < int(std::ceil(center+2*stretch)); ++i) {
                const double weight = lanczos2((i-center)/stretch);
                if (std::abs(weight) < 1e-14) continue;
                result[p].push_back({std::clamp(i,0,int(source)-1),weight});
                sum += weight;
            }
            for (auto& tap : result[p]) tap.weight /= sum;
        }
        return result;
    };
    const auto sample = [hdr](const std::vector<Tap>& taps, const auto& read) {
        Color sum{}, lo{1e30,1e30,1e30}, hi{-1e30,-1e30,-1e30};
        double peak = 0;
        for (const auto& [i,weight] : taps) {
            const auto value = read(i);
            for (unsigned c = 0; c < 3; ++c) {
                const double v = value[c];
                sum[c] += weight*v;
                if (hdr) {
                    peak = std::max(peak,v);
                    if (weight > 0) {
                        lo[c] = std::min(lo[c],v);
                        hi[c] = std::max(hi[c],v);
                    }
                }
            }
        }
        if (peak > 1)
            for (unsigned c = 0; c < 3; ++c) sum[c] = std::clamp(sum[c],lo[c],hi[c]);
        return sum;
    };
    const auto xs = axis(img.width,w), ys = axis(img.height,h);
    std::array<double,256> sRgb{};
    for (unsigned c = 0; c < sRgb.size(); ++c) sRgb[c] = decode(uint8_t(c));
    std::vector<std::array<float,3>> rows(size_t(w)*img.height);
    for (unsigned y = 0; y < img.height; ++y) {
        for (unsigned x = 0; x < w; ++x) {
            const auto px = sample(xs[x], [&](int i) {
                const size_t p = (size_t(y)*img.width+i)*4;
                if (fp16) return Color{half(img,p),half(img,p+1),half(img,p+2)};
                return Color{sRgb[img.pixels[p]],sRgb[img.pixels[p+1]],sRgb[img.pixels[p+2]]};
            });
            rows[size_t(y)*w+x] = {float(px[0]),float(px[1]),float(px[2])};
        }
    }
    std::vector<double> out(size_t(w)*h*3);
    for (unsigned y = 0; y < h; ++y) {
        for (unsigned x = 0; x < w; ++x) {
            const auto px = sample(ys[y], [&](int i) { return rows[size_t(i)*w+x]; });
            for (unsigned c = 0; c < 3; ++c) out[(size_t(y)*w+x)*3+c] = px[c];
        }
    }
    return out;
}
std::vector<double> linear(const sink::RgbaImage& img){
    std::vector<double> out(size_t(img.width)*img.height*3);
    for(size_t p=0;p<size_t(img.width)*img.height;++p)for(unsigned c=0;c<3;++c)out[p*3+c]=half(img,p*4+c);
    return out;
}
// HdrVideoSrRestore's bilinear base sample for output pixel (x,y) of a W x H output.
double bilinear(const std::vector<double>& img,unsigned w,unsigned h,unsigned W,unsigned H,unsigned x,unsigned y,unsigned c){
    const double px=(x+0.5)*double(w)/W-0.5,py=(y+0.5)*double(h)/H-0.5;const int qx=int(std::floor(px)),qy=int(std::floor(py));
    const double fx=px-qx,fy=py-qy;double v=0;
    for(int j=0;j<2;++j)for(int i=0;i<2;++i){const int sx=std::clamp(qx+i,0,int(w)-1),sy=std::clamp(qy+j,0,int(h)-1);
        v+=img[(size_t(sy)*w+sx)*3+c]*(i?fx:1-fx)*(j?fy:1-fy);}
    return v;
}
// SDR input/output transparency (the A/B baseline) and both HDR restores of
// double SR. HdrRestore returns its base plus a delta clamped to +-0.5*203/80,
// so every output lies within that bound of the base it sampled: the first
// restore must sample the source, the second the Lanczos-2 reduction of the first
// AI result. A full-size base would break the bound on the thin 1000-nit lines.
int restore(const std::filesystem::path& directory){
    std::filesystem::create_directories(directory);Logger::instance().openFile((directory/L"engine.log").wstring());
    gfx::D3D12DeviceContext ctx;gfx::CommandSlotRing ring;Status status;
    if(!ctx.initialize({},status)||!ring.initialize(ctx.device(),ctx.directQueue(),ctx.fence(),ctx.fenceEvent(),4,status))return 2;
    bool ok=true;
    const auto check=[&](bool pass,const std::string& label){std::cout<<(pass?"PASS ":"FAIL ")<<label<<std::endl;ok=ok&&pass;};
    using pipeline::SrTarget;using pipeline::SrPrescale;
    {
        const auto uhd=pattern(3840,2160);const auto frame=sdrFrame(uhd);if(!frame)return 2;
        const auto off=run(ctx,ring,frame.get(),false,vsr(0,SrTarget::Uhd4K),false);
        int worst=0;for(size_t i=0;off.ok&&i<uhd.pixels.size();++i)if(i%4!=3)worst=std::max(worst,std::abs(int(off.output.pixels[i])-int(uhd.pixels[i])));
        check(off.ok&&off.output.width==3840&&worst<=1,"SDR input/output conversion is transparent (max "+std::to_string(worst)+")");
    }
    const auto hdr=hdrFrame(pattern(2560,1440));if(!hdr)return 2;
    const auto source=run(ctx,ring,hdr.get(),true,vsr(0,SrTarget::Uhd4K),false);
    const auto two=run(ctx,ring,hdr.get(),true,twoPass(2,SrTarget::Uhd4K,SrPrescale::P1080,SrTarget::Uhd4K,2),false,false,false,3,true);
    check(source.ok&&source.output.width==2560&&two.ok&&two.evaluations==6&&two.firstLinear.width==3840&&two.output.width==3840,
          "HDR double SR: 2560x1440 -> base 3840x2160 -> 1920x1080 -> second 3840x2160");
    if(source.ok&&two.ok&&source.output.width==2560&&two.firstLinear.width==3840&&two.output.width==3840){
        const auto base=linear(source.output),reduced=shrink(two.firstLinear,1920,1080,true,true);
        const double bound=0.5*203.0/80.0+0.05;double first=0,second=0;size_t bad=0;
        for(unsigned y=0;y<2160;++y)for(unsigned x=0;x<3840;++x)for(unsigned c=0;c<3;++c){
            const size_t i=(size_t(y)*3840+x)*4+c;const double f=half(two.firstLinear,i),o=half(two.output,i);
            if(!std::isfinite(f)||!std::isfinite(o)){++bad;continue;}
            first=std::max(first,std::abs(f-bilinear(base,2560,1440,3840,2160,x,y,c)));
            second=std::max(second,std::abs(o-bilinear(reduced,1920,1080,3840,2160,x,y,c)));
        }
        check(!bad&&first<=bound,"HDR first restore uses the source base ("+std::to_string(first)+")");
        check(!bad&&second<=bound,"HDR second restore uses the reduced first result ("+std::to_string(second)+")");
    }
    ring.shutdown();ctx.shutdown();std::cout<<"DUAL_RESTORE passed="<<ok<<std::endl;return ok?0:1;
}
int dual(const std::filesystem::path& directory){
    std::filesystem::create_directories(directory);Logger::instance().openFile((directory/L"engine.log").wstring());
    gfx::D3D12DeviceContext ctx;gfx::CommandSlotRing ring;Status status;
    if(!ctx.initialize({},status)||!ring.initialize(ctx.device(),ctx.directQueue(),ctx.fence(),ctx.fenceEvent(),4,status))return 2;
    bool ok=true;const auto check=[&](bool pass,const std::string& name){std::cout<<(pass?"PASS ":"FAIL ")<<name<<std::endl;ok=ok&&pass;};
    const auto image=pattern(2560,1440);const auto sdr=sdrFrame(image),hdr=hdrFrame(image);
    if(!sdr||!hdr)return 2;
    auto s=vsr(1,pipeline::SrTarget::Uhd4K);s.dualSrEnabled=true;s.srPrescale=pipeline::SrPrescale::P1080;s.dualSrTarget=pipeline::SrTarget::Uhd4K;s.dualSrQuality=2;
    const auto two=run(ctx,ring,sdr.get(),false,s,true,false,false,3,true);
    check(two.ok&&two.evaluations==6&&two.firstLinear.width==3840&&two.srInput.width==1920&&two.work==pipeline::Extent{3840,2160},"two independent AI evaluations per frame, with first 4K output retained");
    if(two.ok){
        const auto expected=shrink(two.firstLinear,1920,1080,true);int worst=0;
        for(size_t p=0;p<size_t(1920)*1080;++p)for(unsigned c=0;c<3;++c)
            worst=std::max(worst,std::abs(int(two.srInput.pixels[p*4+c])-int(std::lround(encode(expected[p*3+c])))));
        check(worst<=2,"second input is the Lanczos-2 reduction of the FIRST AI result, max difference "+std::to_string(worst));
    }
    s.srTarget=pipeline::SrTarget::Uhd8K;
    const auto eightThenFour=run(ctx,ring,sdr.get(),false,s,false,false,false,2);
    check(eightThenFour.ok&&eightThenFour.evaluations==4&&eightThenFour.output.width==3840,"base 8K -> reduce 1080p -> second 4K actually runs twice");
    s.srTarget=pipeline::SrTarget::Uhd4K;
    const auto matched=sdrFrame(pattern(1920,1080));
    const auto shared=run(ctx,ring,matched.get(),false,s,false,false,false,2);
    check(shared.ok&&shared.evaluations==4&&shared.output.width==3840,"equal input/output create keys still execute two AI passes without duplicate ownership");
    const auto h=run(ctx,ring,hdr.get(),true,s,false,false,false,2,true);
    bool finite=h.ok;for(size_t i=0;finite&&i<h.output.pixels.size()/2;++i)finite=std::isfinite(half(h.output,i));
    check(finite&&h.evaluations==4&&h.firstLinear.width==3840,"HDR restores the first result before the second reduction and evaluation");
    s.dualSrEnabled=false;s.srTarget=pipeline::SrTarget::Uhd8K;s.srOutput=pipeline::SrOutput::Target;
    const auto normal=run(ctx,ring,sdr.get(),false,s,false,false,false,2);
    check(normal.ok&&normal.evaluations==2&&normal.output.width==7680,"dual OFF preserves normal 8K output and ignores the kept reduction");
    ring.shutdown();ctx.shutdown();std::cout<<"DUAL_SR_RESULT passed="<<ok<<std::endl;return ok?0:1;
}
// A final output smaller than the source, also with native NR first at the
// source size, and a non-integer reduction of the first AI result.
int boundaries(const std::filesystem::path& directory){
    std::filesystem::create_directories(directory);Logger::instance().openFile((directory/L"engine.log").wstring());
    gfx::D3D12DeviceContext ctx;gfx::CommandSlotRing ring;Status status;
    if(!ctx.initialize({},status)||!ring.initialize(ctx.device(),ctx.directQueue(),ctx.fence(),ctx.fenceEvent(),4,status))return 2;
    bool ok=true;
    const auto check=[&](bool pass,const std::string& label){std::cout<<(pass?"PASS ":"FAIL ")<<label<<std::endl;ok=ok&&pass;};
    using pipeline::SrTarget;using pipeline::SrPrescale;using pipeline::Extent;
    const auto uhd=sdrFrame(pattern(3840,2160)),qhd=sdrFrame(pattern(2560,1440));if(!uhd||!qhd)return 2;
    auto settings=twoPass(1,SrTarget::Uhd4K,SrPrescale::P720,SrTarget::Qhd,1);
    const auto down=run(ctx,ring,uhd.get(),false,settings,false,false,false,3);
    check(down.ok&&down.enabled&&down.srIn==Extent{1280,720}&&down.work==Extent{2560,1440}&&down.evaluations==6,
          "4K -> base 4K -> 720p -> second 2K: the final output may be smaller than the source");
    settings.nr=true;settings.lowLatency=true;settings.nrPolicy=pipeline::NrSizePolicy::Native;
    settings.nrTemporal=false;settings.nrMotion=engine::MotionSource::Zero;
    const auto nrFirst=run(ctx,ring,uhd.get(),false,settings,false,false,false,3);
    check(nrFirst.ok&&nrFirst.enabled&&nrFirst.work==Extent{2560,1440}&&nrFirst.evaluations==6,
          "native NR first at the 4K source still runs with a 2K double SR output");
    const auto manual=run(ctx,ring,qhd.get(),false,twoPass(1,SrTarget::Uhd4K,pipeline::srPrescaleForPercent(75),SrTarget::Uhd4K,1),true,false,false,3,true);
    check(manual.ok&&manual.srIn==Extent{2880,1620}&&manual.firstLinear.width==3840&&manual.work==Extent{3840,2160}&&manual.evaluations==6,
          "75 % of the 4K first result is 2880x1620");
    if(manual.ok&&manual.srInput.width==2880&&manual.firstLinear.width==3840){
        const auto expected=shrink(manual.firstLinear,2880,1620,true);int worst=0;size_t over=0;
        for(size_t p=0;p<size_t(2880)*1620;++p)for(unsigned c=0;c<3;++c){
            const int d=std::abs(int(manual.srInput.pixels[p*4+c])-int(std::lround(encode(expected[p*3+c]))));worst=std::max(worst,d);over+=d>1;}
        check(worst<=2&&over*1000<size_t(2880)*1620*3,"the non-integer reduction matches Lanczos-2 AA (max "+std::to_string(worst)+", >1: "+std::to_string(over)+")");
    }
    ring.shutdown();ctx.shutdown();std::cout<<"DUAL_BOUNDARIES passed="<<ok<<std::endl;return ok?0:1;
}
// Every RTX Video SR quality with each larger second target, a 720p reduction
// and a 21:9 source, through real SDK evaluations of both passes.
int capabilities(const std::filesystem::path& directory){
    std::filesystem::create_directories(directory);Logger::instance().openFile((directory/L"engine.log").wstring());
    gfx::D3D12DeviceContext ctx;gfx::CommandSlotRing ring;Status status;
    if(!ctx.initialize({},status)||!ring.initialize(ctx.device(),ctx.directQueue(),ctx.fence(),ctx.fenceEvent(),4,status))return 2;
    using pipeline::SrTarget;using pipeline::SrPrescale;using pipeline::Extent;
    const auto fhd=sdrFrame(pattern(1920,1080)),wide=sdrFrame(pattern(3840,1600));if(!fhd||!wide)return 2;
    bool ok=true;unsigned cases=0;
    for(unsigned quality=1;quality<=4;++quality){
        for(auto target:{SrTarget::Uhd5K,SrTarget::Uhd6K,SrTarget::Uhd7K,SrTarget::Uhd8K}){
            const auto result=run(ctx,ring,fhd.get(),false,twoPass(quality,SrTarget::Uhd4K,SrPrescale::P1080,target,quality),false,false,false,2);
            const bool passed=result.ok&&result.first==Extent{3840,2160}&&result.srIn==Extent{1920,1080}&&
                result.srOut==pipeline::srTargetExtent(target)&&result.work==pipeline::srTargetExtent(target)&&result.evaluations==4;
            std::cout<<"DUAL_CAPABILITY q="<<quality<<" second="<<uint32_t(target)<<" passed="<<passed<<std::endl;ok=ok&&passed;++cases;
        }
        for(bool isWide:{false,true}){
            const auto result=run(ctx,ring,isWide?wide.get():fhd.get(),false,
                twoPass(quality,SrTarget::Uhd4K,isWide?SrPrescale::P1080:SrPrescale::P720,SrTarget::Uhd4K,quality),false,false,false,2);
            const bool passed=result.ok&&result.evaluations==4&&result.srIn==(isWide?Extent{1920,800}:Extent{1280,720})&&
                result.work==(isWide?Extent{3840,1600}:Extent{3840,2160});
            std::cout<<"DUAL_CAPABILITY q="<<quality<<" wide="<<isWide<<" passed="<<passed<<std::endl;ok=ok&&passed;++cases;
        }
    }
    ring.shutdown();ctx.shutdown();std::cout<<"DUAL_CAPABILITIES cases="<<cases<<" passed="<<ok<<std::endl;return ok?0:1;
}
// Double SR with DLSS SR / FSR passes (user 2026-11-08). Settings for one pair;
// unlike vsr(), quality 0 here is DLSS SR.
engine::EnhancementSettings mixed(unsigned first,unsigned second,pipeline::SrTarget target,pipeline::SrPrescale reduce,pipeline::SrTarget secondTarget,bool flow){
    engine::EnhancementSettings s;s.nr=false;s.sr=true;s.multiplier=1;s.videoSrQuality=first;s.srTarget=target;
    s.dualSrEnabled=true;s.dualSrQuality=second;s.srPrescale=reduce;s.dualSrTarget=secondTarget;
    s.srMotion=flow?engine::MotionSource::OpticalFlow:engine::MotionSource::Zero;s.hdrOutputMode=engine::HdrOutputMode::ScRgb;
    return s;
}
// Mean linear value of an output (RGBA8 sRGB or FP16) and whether every texel is finite.
std::pair<double,bool> meanLinear(const sink::RgbaImage& img){
    const size_t texels=size_t(img.width)*img.height;if(!texels)return {0,false};
    const bool fp16=img.pixels.size()==texels*8;double sum=0;bool finite=true;
    for(size_t p=0;p<texels;++p)for(unsigned c=0;c<3;++c){
        const double v=fp16?half(img,p*4+c):decode(img.pixels[p*4+c]);
        if(!std::isfinite(v)){finite=false;continue;}sum+=v;
    }
    return {sum/(texels*3),finite};
}

// Moving detail with an integer translation at both input and output. Save the
// actual FSR pixels and compare motion-compensated temporal error against zero.
int xess(const std::filesystem::path& directory,uint32_t vendor){
    std::filesystem::create_directories(directory);
    Logger::instance().openFile((directory/L"engine.log").wstring());
    gfx::D3D12DeviceContext ctx;gfx::CommandSlotRing ring;Status status;
    gfx::DeviceContextDesc device;device.enableDebugLayer=true;device.requiredVendorId=vendor;
    if(!ctx.initialize(device,status)||!ring.initialize(ctx.device(),ctx.directQueue(),ctx.fence(),ctx.fenceEvent(),4,status))return 2;
    gfx::ComPtr<ID3D12InfoQueue> info;
    ctx.device()->QueryInterface(IID_PPV_ARGS(&info));
    if(info)info->ClearStoredMessages();
    const auto source=pattern(1280,720);
    const auto sdr=sdrFrame(source),hdr=hdrFrame(source);
    if(!sdr||!hdr)return 2;
    constexpr auto quality=engine::kVideoSrXess;
    using pipeline::SrTarget;using pipeline::SrPrescale;
    auto single=vsr(quality,SrTarget::Qhd);
    const auto dual=twoPass(quality,SrTarget::Qhd,SrPrescale::P1080,SrTarget::Uhd4K,quality);
    auto flow=single;flow.srMotion=engine::MotionSource::OpticalFlow;
    struct Case {const char* name;const AVFrame* frame;bool hdr,dual;engine::EnhancementSettings settings;};
    const Case cases[]={{"sdr",sdr.get(),false,false,single},{"sdr-flow",sdr.get(),false,false,flow},
                        {"p010",hdr.get(),true,false,single},{"dual",sdr.get(),false,true,dual}};
    bool ok=true;
    const auto expectedMean=meanLinear(source).first;
    for(const auto& test:cases){
        const auto result=run(ctx,ring,test.frame,test.hdr,test.settings,false,false,false,6,test.dual);
        const auto [mean,finite]=meanLinear(result.output);
        const bool passed=result.ok&&result.enabled&&finite&&result.evaluations==(test.dual?12u:6u)&&
            result.output.width==(test.dual?3840u:2560u)&&(test.hdr?mean>0:std::abs(mean-expectedMean)<0.05);
        if(passed&&!test.hdr)ok=sink::saveImage((directory/(std::string(test.name)+".png")).wstring(),result.output,false)&&ok;
        ok=ok&&passed;
        std::cout<<"XESS_SR case="<<test.name<<" vendor="<<ctx.adapter().vendorId<<" evaluations="<<result.evaluations
                 <<" srP50Ms="<<result.srMs<<" srP95Ms="<<result.srP95Ms<<" mean="<<mean<<" passed="<<passed<<std::endl;
    }
    unsigned errors=0;
    if(info)for(UINT64 i=0;i<info->GetNumStoredMessagesAllowedByRetrievalFilter();++i){
        SIZE_T size=0;info->GetMessage(i,nullptr,&size);std::vector<uint8_t> bytes(size);
        auto* message=reinterpret_cast<D3D12_MESSAGE*>(bytes.data());
        if(SUCCEEDED(info->GetMessage(i,message,&size))&&message->Severity<=D3D12_MESSAGE_SEVERITY_ERROR){
            std::cout<<"D3D12_ERROR "<<message->pDescription<<std::endl;++errors;
        }
    }
    std::cout<<"XESS_SR debugErrors="<<errors<<std::endl;
    return ok&&errors==0?0:1;
}

int fsrFlow(const std::filesystem::path& directory){
    std::filesystem::create_directories(directory);
    Logger::instance().openFile((directory/L"engine.log").wstring());
    gfx::D3D12DeviceContext ctx;gfx::CommandSlotRing ring;Status status;
    if(!ctx.initialize({},status)||!ring.initialize(ctx.device(),ctx.directQueue(),ctx.fence(),ctx.fenceEvent(),4,status))return 2;
    using pipeline::SrPrescale;using pipeline::SrTarget;using pipeline::Extent;
    using engine::OpticalFlowBackend;
    struct Case {
        const char* name;OpticalFlowBackend backend;
        Extent extent;bool half=false,dual=false,capture=false,zero=false;
    };
    constexpr auto nvidia=OpticalFlowBackend::Nvidia,amd=OpticalFlowBackend::AmdFidelityFx;
    const Case cases[]={
        {"nvof-zero",nvidia,{640,360},false,false,false,true},
        {"nvof-half",nvidia,{640,360}},
        {"amd-native",amd,{}},
        {"amd-half",amd,{},true},
        {"dual-amd-half",amd,{},true,true},
        {"capture-4k-cap",nvidia,{},false,false,true}
    };
    bool ok=true;
    for(const auto& test:cases){
        engine::EnhancementSettings settings;
        settings.sr=true;settings.videoSrQuality=engine::kVideoSrFsr;settings.multiplier=1;
        settings.srTarget=test.capture?SrTarget::Uhd5K:SrTarget::Qhd;
        settings.nr=test.capture;settings.nrPolicy=pipeline::NrSizePolicy::Realtime;
        settings.opticalFlowBackend=test.backend;settings.amdFlowHalfResolution=test.half;
        settings.srMotion=test.zero?engine::MotionSource::Zero:engine::MotionSource::OpticalFlow;
        settings.dualSrEnabled=test.dual;settings.dualSrQuality=engine::kVideoSrFsr;
        settings.dualSrTarget=SrTarget::Qhd;settings.srPrescale=SrPrescale::P720;
        engine::StageRequest request;
        request.width=test.capture?3840:1280;request.height=test.capture?2160:720;
        request.sr=true;request.nr=test.capture;request.uncompressedSource=test.capture;
        pipeline::EnhanceGraphDesc desc;engine::describeStages(request,settings,desc);
        desc.rgbInput=true;desc.outputDitherStep=0;
        desc.runtimeAbsPath=runtime::localRuntimeDirectory().wstring();
        if(test.extent.valid()){desc.flowWidth=test.extent.width;desc.flowHeight=test.extent.height;}
        // NR stays in the production 4K plan that puts NVOF at 1080p.
        const bool capOk=!test.capture||(desc.flowWidth==1920&&desc.flowHeight==1080);
        pipeline::EnhanceGraph graph(ctx,ring);
        bool passed=capOk&&graph.initialize(desc)&&graph.createViews()&&graph.fsrSrEnabled();
        const auto original=pattern(request.width,request.height);
        auto moved=original;
        const unsigned frames=test.capture?4:10,step=6;
        std::array<sink::RgbaImage,2> sampled;
        pipeline::EnhanceGraph::FrameOutputs out;
        for(unsigned i=0;i<frames&&passed;++i){
            const size_t rowBytes=size_t(original.width)*4,shift=i*step*4;
            for(unsigned y=0;y<original.height;++y){
                const auto* row=original.pixels.data()+size_t(y)*rowBytes;
                auto* dst=moved.pixels.data()+size_t(y)*rowBytes;
                std::memcpy(dst,row+rowBytes-shift,shift);
                std::memcpy(dst+shift,row,rowBytes-shift);
            }
            auto frame=sdrFrame(moved);out={};
            passed=frame&&graph.process(frame.get(),i*1000./60,i==0,out,i+1)&&ring.waitIdle();
            if(passed&&i+2>=frames){
                auto* output=graph.videoFrameResource(out.videoSlot);
                passed=read(ctx,ring,output,D3D12_RESOURCE_STATE_COMMON,4,sampled[i+2-frames]);
            }
        }
        uint64_t error=0,count=0;
        auto& a=sampled[0];auto& b=sampled[1];
        if(passed){
            const unsigned shift=step*b.width/request.width;
            for(unsigned y=b.height/4;y<3*b.height/4;++y)
                for(unsigned x=b.width/4;x<3*b.width/4;++x)
                    for(unsigned c=0;c<3;++c){
                        error+=std::abs(int(a.pixels[(size_t(y)*a.width+x)*4+c])-int(b.pixels[(size_t(y)*b.width+x+shift)*4+c]));
                        ++count;
                    }
            passed=sink::saveImage((directory/(std::string(test.name)+".png")).wstring(),b,false);
        }
        const auto evaluations=graph.metrics().srEvaluateCount;
        passed=passed&&evaluations==frames*(test.dual?2u:1u)&&graph.flowWidth()==desc.flowWidth/(test.half?2u:1u)
            &&graph.flowHeight()==desc.flowHeight/(test.half?2u:1u);
        std::cout<<"FSR_FLOW name="<<test.name<<" extent="<<graph.flowWidth()<<'x'<<graph.flowHeight()
                 <<" evaluations="<<evaluations<<" motionCompensatedMae="<<(count?double(error)/count:-1.)
                 <<" passed="<<passed<<std::endl;
        ok=ok&&passed;out={};ring.drainQueue();graph.shutdown();
    }
    return ok?0:1;
}
// Every backend pair with real SDK evaluations of both passes, zero and optical
// flow motion: sizes, two evaluations per frame, finite output with the source's
// mean brightness. Also cover an unchanged first extent and HDR backend pairs.
int any(const std::filesystem::path& directory,bool onlyHdr=false,bool onlySdr=false,int first=-1,int second=-1){
    std::filesystem::create_directories(directory);Logger::instance().openFile((directory/L"engine.log").wstring());
    gfx::D3D12DeviceContext ctx;gfx::CommandSlotRing ring;Status status;
    if(!ctx.initialize({},status)||!ring.initialize(ctx.device(),ctx.directQueue(),ctx.fence(),ctx.fenceEvent(),4,status))return 2;
    using pipeline::SrTarget;using pipeline::SrPrescale;using pipeline::Extent;
    const auto fhdImage=pattern(1920,1080),uhdImage=pattern(3840,2160);
    const auto fhd=sdrFrame(fhdImage),uhd=sdrFrame(uhdImage),hdr=hdrFrame(fhdImage);if(!fhd||!uhd||!hdr)return 2;
    const double sourceMean=meanLinear(fhdImage).first;
    bool ok=true;unsigned cases=0;
    // runtime/experimental is the NGX directory; Video Effects sits beside it.
    const auto vfx=std::filesystem::exists(runtime::localRuntimeDirectory().parent_path()/L"nvidia-vfg"/L"nvVFXVideoSuperRes.dll");
    struct Pair{unsigned first,second;};
    const auto selected=[&](Pair p){return first<0||(p.first==unsigned(first)&&p.second==unsigned(second));};
    if(!onlyHdr)for(const auto pair:{Pair{0,0},Pair{0,2},Pair{2,0},Pair{0,5},Pair{5,0},Pair{5,5},Pair{5,2},Pair{2,5},Pair{17,0},Pair{0,19}}){
        if(!selected(pair))continue;
        if(!vfx&&(engine::vfxVideoSr(pair.first)||engine::vfxVideoSr(pair.second))){
            std::cout<<"DUAL_ANY first="<<pair.first<<" second="<<pair.second<<" skipped=no-video-effects-runtime"<<std::endl;continue;}
        for(bool flow:{false,true}){
            const auto r=run(ctx,ring,fhd.get(),false,mixed(pair.first,pair.second,SrTarget::Uhd4K,SrPrescale::P1080,SrTarget::Uhd4K,flow),false,false,false,4,true);
            const auto [mean,finite]=meanLinear(r.output);
            const bool passed=r.ok&&r.enabled&&r.evaluations==8&&r.first==Extent{3840,2160}&&r.srIn==Extent{1920,1080}&&r.work==Extent{3840,2160}&&
                r.firstLinear.width==3840&&r.output.width==3840&&finite&&std::abs(mean-sourceMean)<0.03;
            std::cout<<"DUAL_ANY first="<<pair.first<<" second="<<pair.second<<" flow="<<flow<<" evaluations="<<r.evaluations
                     <<" mean="<<mean<<" source="<<sourceMean<<" srMs="<<r.srMs<<" passed="<<passed<<std::endl;
            ok=ok&&passed;++cases;
        }
    }
    if(!onlyHdr&&first<0){
        for(const unsigned quality:{0u,engine::kVideoSrFsr}){
            const auto result=run(ctx,ring,uhd.get(),false,
                mixed(quality,engine::kVideoSrFsr,SrTarget::Uhd4K,SrPrescale::P1080,SrTarget::Uhd4K,false),
                false,false,false,3,true);
            const bool sized=result.ok&&result.firstLinear.width==3840&&result.firstLinear.height==2160;
            double worst=0;
            for(size_t p=0;sized&&p<size_t(3840)*2160;++p)for(unsigned c=0;c<3;++c)
                worst=std::max(worst,std::abs(double(half(result.firstLinear,p*4+c))-decode(uhdImage.pixels[p*4+c])));
            const bool passed=sized&&result.evaluations==3&&result.srIn==Extent{1920,1080}&&
                result.work==Extent{3840,2160}&&worst<0.002;
            std::cout<<"DUAL_ANY passthrough first="<<quality<<" second=5 evaluations="<<result.evaluations
                     <<" worst="<<worst<<" passed="<<passed<<std::endl;ok=ok&&passed;++cases;
        }
    }
    if(!onlySdr)for(const auto pair:{Pair{0,0},Pair{2,0},Pair{0,2},Pair{5,5},Pair{2,5},Pair{5,2},Pair{0,5},Pair{5,0}}){
        if(!selected(pair))continue;
        const auto h=run(ctx,ring,hdr.get(),true,mixed(pair.first,pair.second,SrTarget::Uhd4K,SrPrescale::P1080,SrTarget::Uhd4K,false),false,false,false,3,true);
        const auto [mean,finite]=meanLinear(h.output);
        const bool passed=h.ok&&h.evaluations==6&&h.firstLinear.width==3840&&h.output.width==3840&&finite&&mean>0;
        std::cout<<"DUAL_ANY hdr first="<<pair.first<<" second="<<pair.second<<" evaluations="<<h.evaluations<<" mean="<<mean<<" passed="<<passed<<std::endl;
        ok=ok&&passed;++cases;
    }
    if(!onlySdr&&first<0){
        engine::StageRequest request;request.width=1920;request.height=1080;request.sr=true;
        auto settings=mixed(2,engine::kVideoSrFsr,SrTarget::Uhd4K,SrPrescale::P1080,SrTarget::Uhd4K,false);
        pipeline::EnhanceGraphDesc desc;engine::describeStages(request,settings,desc);
        desc.hdrInput=desc.hdrOutput=true;desc.runtimeAbsPath=runtime::localRuntimeDirectory().wstring();
        pipeline::EnhanceGraph graph(ctx,ring);
        const bool built=graph.initialize(desc);
        const bool passed=desc.dualSr&&built&&graph.fsrSrRequested()&&graph.fsrSrEnabled();
        std::cout<<"DUAL_ANY hdr-fsr second=5 requested="<<graph.fsrSrRequested()<<" enabled="<<graph.fsrSrEnabled()<<" passed="<<passed<<std::endl;
        ok=ok&&passed;++cases;ring.drainQueue();graph.shutdown();
    }
    ok=ok&&cases>0;
    ring.shutdown();ctx.shutdown();std::cout<<"DUAL_ANY cases="<<cases<<" passed="<<ok<<std::endl;return ok?0:1;
}
// Supersampling: one RTX Video SR pass at 8K shrunk to 4K equals the CPU area
// average of the same graph's 8K result (SDR in sRGB; HDR after the per-texel
// restore), the exact source size and a non-integer 2K shrink run, and double
// SR ignores a kept shrink.
int supersample(const std::filesystem::path& directory){
    std::filesystem::create_directories(directory);Logger::instance().openFile((directory/L"engine.log").wstring());
    gfx::D3D12DeviceContext ctx;gfx::CommandSlotRing ring;Status status;
    if(!ctx.initialize({},status)||!ring.initialize(ctx.device(),ctx.directQueue(),ctx.fence(),ctx.fenceEvent(),4,status))return 2;
    bool ok=true;
    const auto check=[&](bool pass,const std::string& label){std::cout<<(pass?"PASS ":"FAIL ")<<label<<std::endl;ok=ok&&pass;};
    using pipeline::SrTarget;using pipeline::SrOutput;using pipeline::Extent;
    const auto qhd=pattern(2560,1440);const auto qhdSdr=sdrFrame(qhd),qhdHdr=hdrFrame(qhd),hd=sdrFrame(pattern(1920,1080));
    if(!qhdSdr||!qhdHdr||!hd)return 2;
    const auto shrunk=[](unsigned quality,SrTarget target,SrOutput output){auto s=vsr(quality,target);s.srOutput=output;return s;};
    {
        const auto full=run(ctx,ring,qhdSdr.get(),false,vsr(2,SrTarget::Uhd8K),false);
        const auto fit=run(ctx,ring,qhdSdr.get(),false,shrunk(2,SrTarget::Uhd8K,SrOutput::Uhd4K),false);
        check(full.ok&&full.output.width==7680&&fit.ok&&fit.enabled&&fit.srOut==Extent{7680,4320}&&fit.work==Extent{3840,2160}&&
              fit.output.width==3840&&fit.output.height==2160&&fit.evaluations==6,"SDR: SR writes 7680x4320 once per frame, the chain runs at 3840x2160");
        if(full.ok&&fit.ok&&full.output.width==7680&&fit.output.width==3840){
            const auto reference=shrink(full.output,3840,2160,false);int worst=0;size_t over=0,count=0;
            for(size_t p=0;p<size_t(3840)*2160;++p)for(unsigned c=0;c<3;++c){
                const int d=std::abs(int(fit.output.pixels[p*4+c])-int(std::lround(encode(reference[p*3+c]))));worst=std::max(worst,d);over+=d>1;++count;}
            check(worst<=2&&over*200<count,"SDR shrink matches Lanczos-2 AA on the 8K result (max "+std::to_string(worst)+", >1: "+std::to_string(over)+")");
        }
        std::cout<<"SUPERSAMPLE_TIMING case=sdr-2k-8k-4k q=2 fullSrMs="<<full.srMs<<" shrinkSrMs="<<fit.srMs<<std::endl;
    }
    {
        const auto full=run(ctx,ring,qhdHdr.get(),true,vsr(2,SrTarget::Uhd8K),false);
        const auto fit=run(ctx,ring,qhdHdr.get(),true,shrunk(2,SrTarget::Uhd8K,SrOutput::Uhd4K),false);
        check(full.ok&&fit.ok&&fit.enabled&&fit.output.width==3840&&full.output.width==7680,"HDR: the 8K SR result is shrunk to 3840x2160");
        if(full.ok&&fit.ok&&full.output.width==7680&&fit.output.width==3840){
            const auto reference=shrink(full.output,3840,2160,true,true);size_t over=0,count=0,bad=0;double worst=0,peak=0;
            for(size_t p=0;p<size_t(3840)*2160;++p)for(unsigned c=0;c<3;++c){
                const double v=half(fit.output,p*4+c),r=reference[p*3+c];if(!std::isfinite(v)){++bad;continue;}
                const double d=std::abs(v-r);worst=std::max(worst,d);peak=std::max(peak,v);over+=d>0.003+0.003*std::abs(r);++count;}
            check(!bad&&over*1000<count,"HDR shrink matches Lanczos-2 AA on the 8K restore (worst "+std::to_string(worst)+", over "+std::to_string(over)+", peak "+std::to_string(peak)+")");
        }
    }
    {
        const auto back=run(ctx,ring,qhdSdr.get(),false,shrunk(4,SrTarget::Uhd8K,SrOutput::Source),false,false,false,2);
        check(back.ok&&back.srOut==Extent{7680,4320}&&back.output.width==2560&&back.output.height==1440&&back.evaluations==2,"2K -> 8K -> back to the exact 2560x1440 source");
        const auto twoK=run(ctx,ring,hd.get(),false,shrunk(4,SrTarget::Uhd4K,SrOutput::Qhd),false,false,false,2);
        check(twoK.ok&&twoK.srOut==Extent{3840,2160}&&twoK.output.width==2560&&twoK.output.height==1440,"1080p -> 4K -> a non-integer 2K shrink");
        auto dual=twoPass(2,SrTarget::Uhd8K,pipeline::SrPrescale::P1080,SrTarget::Uhd4K,2);dual.srOutput=SrOutput::Qhd;
        const auto both=run(ctx,ring,hd.get(),false,dual,false,false,false,2);
        check(both.ok&&both.evaluations==4&&both.output.width==3840,"double SR runs both passes and ignores a kept shrink");
    }
    ring.shutdown();ctx.shutdown();std::cout<<"SUPERSAMPLE_RESULT passed="<<ok<<std::endl;return ok?0:1;
}
// Smart SR on HDR10: a 1080p picture enlarged to 4K in PQ codes by each known scaler is
// found, and strokes keep their width through descale, RTX Video SR and the HDR restore.
// With raw RGBA32F scRGB 3840x2160 files it runs those pictures and stores the last result;
// each gets its own graph, as after a settings change, so later ones start from what smart
// SR found before. Pictures joined by '>' take turns in one graph, as dynamic resolution does.
double pqOf(double nits){const double y=std::pow(std::clamp(nits/10000.0,0.0,1.0),2610.0/16384.0);
    return std::pow((3424.0/4096.0+2413.0/128.0*y)/(1+2392.0/128.0*y),2523.0/32.0);}
// PQ codes (BT.2020 R'G'B', three per pixel) as P010. evenRows: chroma of the even lines, as the
// aligned 2x scaler sends it.
Frame pqFrame(const std::vector<double>& code,unsigned w,unsigned h,bool evenRows=false){
    Frame f(av_frame_alloc());if(!f)return {};
    f->format=AV_PIX_FMT_P010;f->width=int(w);f->height=int(h);
    f->color_range=AVCOL_RANGE_MPEG;f->colorspace=AVCOL_SPC_BT2020_NCL;f->color_primaries=AVCOL_PRI_BT2020;f->color_trc=AVCOL_TRC_SMPTE2084;
    if(av_frame_get_buffer(f.get(),32)<0)return {};
    const auto luma=[&](size_t i){return 0.2627*code[i*3]+0.6780*code[i*3+1]+0.0593*code[i*3+2];};
    const auto q=[](double v){return uint16_t(std::clamp(std::lround(v),0l,1023l)<<6);};
    for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x)
        reinterpret_cast<uint16_t*>(f->data[0]+size_t(y)*f->linesize[0])[x]=q(64+876*luma(size_t(y)*w+x));
    // The chroma samples YuvToLinearRgb.hlsl made this picture of, for a screenshot of a capture:
    // left-sited, and rows 2y-1 .. 2y+2 hold 1/4, 3/4, 3/4, 1/4 of row y.
    for(unsigned y=0;y<h/2;++y)for(unsigned x=0;x<w/2;++x){
        double cb=0,cr=0;for(int k=-1;k<3;++k){const size_t i=size_t(std::clamp(int(y*2)+k,0,int(h)-1))*w+x*2;const double l=luma(i),share=evenRows?double(k==0):k==0||k==1?.75:-.25;
            cb+=share*(code[i*3+2]-l)/1.8814;cr+=share*(code[i*3]-l)/1.4746;}
        auto* row=reinterpret_cast<uint16_t*>(f->data[1]+size_t(y)*f->linesize[1]);row[x*2]=q(512+896*cb);row[x*2+1]=q(512+896*cr);
    }
    return f;
}
// quality: the RTX Video SR value smart SR runs with (standard ultra unless given).
// rawsHdr: the files are HDR10 pictures (scRGB), else SDR ones (linear, 1.0 = white) as 8-bit RGB.
int smart(const std::filesystem::path& directory,const std::vector<std::filesystem::path>& raws,unsigned quality=4,uint32_t limit=pipeline::kDefaultSmartSrLimit,bool rawsHdr=true){
    std::filesystem::create_directories(directory);Logger::instance().openFile((directory/L"engine.log").wstring());
    gfx::D3D12DeviceContext ctx;gfx::CommandSlotRing ring;Status status;
    if(!ctx.initialize({},status)||!ring.initialize(ctx.device(),ctx.directQueue(),ctx.fence(),ctx.fenceEvent(),4,status))return 2;
    using pipeline::SmartSrScaler;
    constexpr unsigned W=3840,H=2160,w=1920,h=1080;
    struct Result{bool ok=false;pipeline::Extent extent{};SmartSrScaler scaler{};pipeline::SmartSrVerdict verdict{};sink::RgbaImage image;double srMs=-1,steadyMs=0,changeMs=0;unsigned changes=0;uint32_t above=0,aboveAfter=0;pipeline::Extent atSwitch{},first{};unsigned foundAt=0;};
    // limit, then laterLimit from frame 300 on, changed in the running graph. name: of the
    // source, a new one for every run unless given (EnhanceGraph's SmartSrMemory).
    unsigned runs=0;
    const auto process=[&](const std::vector<const AVFrame*>& frames,bool hdr,uint32_t limit,std::optional<uint32_t> laterLimit={},std::wstring name={}){
        Result r;if(stopRequested())return r;
        const unsigned W=unsigned(frames[0]->width),H=unsigned(frames[0]->height);++runs;auto settings=vsr(quality,pipeline::SrTarget::Uhd4K);settings.smartSr=true;settings.smartSrLimit=limit;
        engine::StageRequest request;request.width=W;request.height=H;request.sr=true;request.uncompressedSource=true;request.liveSource=true;
        pipeline::EnhanceGraphDesc desc;engine::describeStages(request,settings,desc);
        desc.hdrInput=desc.hdrOutput=hdr;desc.rgbInput=!hdr&&!rawsHdr;desc.outputDitherStep=0;desc.runtimeAbsPath=runtime::localRuntimeDirectory().wstring();
        desc.sourceName=name.empty()?std::format(L"run {}",runs):name;
        pipeline::EnhanceGraph graph(ctx,ring);
        if(!graph.initialize(desc)||!graph.createViews()){graph.shutdown();return r;}
        r.first=graph.smartSrExtent();
        graph.recordGpuTimings();std::vector<double> ms,whole;bool changed=false;pipeline::EnhanceGraph::FrameOutputs out;bool ok=true;
        // Several pictures: long enough to drop a height (kSmartSrOffStreak probes).
        // A probe every kSmartSrProbeInterval frames; each picture stays for one.
        for(unsigned i=0;i<(frames.size()>1||laterLimit?600u:raws.size()>1?300u:150u)&&ok;++i){
            if(stopRequested()){ok=false;break;}
            if(i==300&&laterLimit){
                r.above=graph.smartSrAboveLimit();settings.smartSrLimit=*laterLimit;
                ok=ring.drainQueue()&&graph.applySettings(settings);r.atSwitch=graph.smartSrExtent();if(!ok)break;
            }
            out={};const auto before=graph.smartSrExtent();const auto start=std::chrono::steady_clock::now();
            ok=graph.process(frames[i/pipeline::kSmartSrProbeInterval%frames.size()],i*16.666667,i==0,out,i+1)&&ring.waitIdle();
            // The whole frame, waited for: a change of the render height must not stall it.
            const double took=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
            const bool change=!(graph.smartSrExtent()==before);
            if(!r.foundAt&&graph.smartSrExtent().height)r.foundAt=i+1;
            if(i>120){if(change||changed){r.changeMs=std::max(r.changeMs,took);r.changes+=change;}else whole.push_back(took);}
            changed=change;
            for(const auto& t:graph.takeGpuTimings()){const auto& v=t.gpu[size_t(diagnostics::GpuStage::Sr)];if(v.milliseconds&&t.identity.sourceFrameId>120)ms.push_back(*v.milliseconds);}
        }
        if(ok){auto* tex=graph.videoFrameResource(out.videoSlot);
            ok=tex&&(tex->GetDesc().Format==DXGI_FORMAT_R16G16B16A16_FLOAT)==hdr&&read(ctx,ring,tex,D3D12_RESOURCE_STATE_COMMON,hdr?8:4,r.image);}
        r.extent=graph.smartSrExtent();r.verdict=graph.smartSrVerdict();r.scaler=graph.smartSrScaler();r.ok=ok;r.aboveAfter=graph.smartSrAboveLimit();if(!laterLimit)r.above=r.aboveAfter;
        if(!ms.empty()){std::sort(ms.begin(),ms.end());r.srMs=ms[ms.size()/2];}
        if(!whole.empty()){std::sort(whole.begin(),whole.end());r.steadyMs=whole[whole.size()/2];}
        out={};ring.drainQueue();graph.shutdown();return r;
    };
    bool rawOk=true;
    for(const auto& raw:raws){
        std::vector<Frame> frames;std::vector<const AVFrame*> turns;
        std::wstringstream joined(raw.wstring());
        for(std::wstring one;std::getline(joined,one,L'>');){
            std::ifstream in(std::filesystem::path(one),std::ios::binary);std::vector<float> px(size_t(W)*H*4);
            if(!in.read(reinterpret_cast<char*>(px.data()),std::streamsize(px.size()*sizeof(float))))return 2;
            if(rawsHdr){
                std::vector<double> code(size_t(W)*H*3);
                constexpr double m[9]={.627404,.329283,.043313,.069097,.919540,.011362,.016391,.088013,.895595};
                for(size_t i=0;i<size_t(W)*H;++i)for(unsigned c=0;c<3;++c)
                    code[i*3+c]=pqOf(80.0*std::max(0.0,m[c*3]*px[i*4]+m[c*3+1]*px[i*4+1]+m[c*3+2]*px[i*4+2]));
                frames.push_back(pqFrame(code,W,H));
            }else{
                sink::RgbaImage rgb;rgb.width=W;rgb.height=H;rgb.pixels.assign(size_t(W)*H*4,255);
                for(size_t i=0;i<size_t(W)*H;++i)for(unsigned c=0;c<3;++c)rgb.pixels[i*4+c]=uint8_t(std::lround(encode(px[i*4+c])));
                frames.push_back(sdrFrame(rgb));
            }
            if(!frames.back())return 2;
            turns.push_back(frames.back().get());
        }
        const auto r=process(turns,rawsHdr,limit);
        std::cout<<"SMART_HDR raw "<<(rawsHdr?"hdr10":"sdr")<<" extent="<<r.extent.width<<'x'<<r.extent.height<<" scaler="<<unsigned(r.scaler)<<" srMs="<<r.srMs<<" ok="<<r.ok
                 <<" fit="<<r.verdict.fit<<" knee="<<r.verdict.knee<<" notch="<<r.verdict.notch
                 <<" steadyMs="<<r.steadyMs<<" changes="<<r.changes<<" changeMs="<<r.changeMs<<" above="<<r.above<<std::endl;
        if(r.ok){std::ofstream o(directory/L"smart-output.f16",std::ios::binary);o.write(reinterpret_cast<const char*>(r.image.pixels.data()),std::streamsize(r.image.pixels.size()));}
        rawOk=rawOk&&r.ok;
    }
    if(!raws.empty()){ring.shutdown();ctx.shutdown();return rawOk?0:1;}
    // The picture the console sends: PQ codes for HDR10, sRGB codes for SDR.
    const auto sent=[&](const std::vector<double>& code,bool hdr,bool evenRows=false,unsigned W=3840,unsigned H=2160){
        if(hdr)return pqFrame(code,W,H,evenRows);
        sink::RgbaImage grey;grey.width=W;grey.height=H;grey.pixels.assign(size_t(W)*H*4,255);
        for(size_t i=0;i<size_t(W)*H;++i)for(unsigned c=0;c<3;++c)grey.pixels[i*4+c]=uint8_t(std::lround(std::clamp(code[i*3+c],0.0,1.0)*255));
        return sdrFrame(grey);
    };
    // 1080p render in those codes (SDR: 250 nits are white). Left: text-like strokes, dark on
    // 211 nits above and bright (203 nits) on black below; right: detail at every frequency for
    // the detection.
    const auto texture=pattern(w,h);
    bool ok=true;
    for(const bool hdr:{true,false})for(const auto scaler:{SmartSrScaler::Bilinear,SmartSrScaler::Aligned2x}){
        const auto codeOf=[&](double nits){return hdr?pqOf(nits):encode(nits/250)/255;};
        const double paper=codeOf(211),ink=codeOf(1.2),light=codeOf(203),night=codeOf(0.2);
        std::vector<double> render(size_t(w)*h);
        for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){
            double v;
            if(x<w/2){
                const bool top=y<h/2;
                const unsigned u=x%37,s=y%41;
                const bool stroke=(u>=8&&u<10)||(s>=12&&s<14)||((x+y)%53<2)||(u>=20&&u<23&&s>18&&s<36);
                v=top?(stroke?ink:paper):(stroke?light:night);
            }else v=codeOf(decode(texture.pixels[(size_t(y)*w+x)*4+1])*200);
            render[size_t(y)*w+x]=v;
        }
        const auto weight=[&](uint32_t j,uint32_t high,uint32_t low,int i){
            if(scaler==SmartSrScaler::Aligned2x)return pipeline::smartSrAlignedWeight(j,i);
            int i0,i1;double w0,w1;pipeline::smartSrBilinear(j,high,low,i0,w0,i1,w1);
            return (i==i0?w0:0.0)+(i==i1?w1:0.0);
        };
        std::vector<double> rows(size_t(W)*h),code(size_t(W)*H*3);
        for(unsigned y=0;y<h;++y)for(unsigned x=0;x<W;++x){
            double v=0;for(int i=int(x/2)-4;i<=int(x/2)+4;++i)if(const double k=weight(x,W,w,i))v+=k*render[size_t(y)*w+size_t(std::clamp(i,0,int(w)-1))];
            rows[size_t(y)*W+x]=v;
        }
        for(unsigned y=0;y<H;++y)for(unsigned x=0;x<W;++x){
            double v=0;for(int i=int(y/2)-4;i<=int(y/2)+4;++i)if(const double k=weight(y,H,h,i))v+=k*rows[size_t(std::clamp(i,0,int(h)-1))*W+x];
            for(unsigned c=0;c<3;++c)code[(size_t(y)*W+x)*3+c]=std::clamp(v,0.0,1.0);
        }
        const auto frame=sent(code,hdr);if(!frame)return 2;
        const auto r=process({frame.get()},hdr,limit);
        const bool found=r.ok&&r.extent==pipeline::Extent{w,h}&&r.scaler==scaler&&r.image.width==W&&r.image.height==H;
        // Stroke area: samples past half way (in those codes) from the background to the stroke,
        // against the strokes of the render itself (four output samples per render sample).
        double area[2][2]{};
        if(found)for(unsigned y=16;y<H-16;++y)for(unsigned x=16;x<W/2-16;++x){
            if(y>H/2-16&&y<H/2+16)continue;
            const bool top=y<H/2;const double middle=top?(paper+ink)/2:(light+night)/2;
            const size_t p=(size_t(y)*W+x)*4;
            const auto channel=[&](unsigned c){return hdr?double(half(r.image,p+c)):decode(r.image.pixels[p+c]);};
            const double out=codeOf((hdr?80.0:250.0)*std::max(0.0,0.212639*channel(0)+0.715169*channel(1)+0.072192*channel(2)));
            area[top?0:1][0]+=(render[size_t(y/2)*w+x/2]<middle)==top;area[top?0:1][1]+=(out<middle)==top;
        }
        const double dark=found?area[0][1]/area[0][0]:0,bright=found?area[1][1]/area[1][0]:0;
        const bool passed=found&&dark>0.92&&dark<1.08&&bright>0.92&&bright<1.08;
        std::cout<<"SMART_HDR strokes "<<(hdr?"hdr10":"sdr")<<" scaler="<<(scaler==SmartSrScaler::Aligned2x?"aligned2x":"bilinear")<<" extent="<<r.extent.width<<'x'<<r.extent.height
                 <<" darkStrokes="<<dark<<" brightStrokes="<<bright<<" srMs="<<r.srMs<<" passed="<<passed<<std::endl;
        ok=ok&&passed;
    }
    // Colour through the aligned 2x scaler: a 1080p signal whose chroma has half the columns, each
    // held twice, or (SDR) all of them. Red shapes on white and white ones on red must not get
    // more rims darker than the red (its luma with the colour of the white) than the same
    // picture through the bilinear scaler. Bright SDR colours leave the scaler's halos no room:
    // they are cut off at 0 and 255, and the luma beside them comes back darker. Those may get
    // 4.5 % more (2.0-3.4 % at quality 4, 19 and 23; 6.7-9.2 % with the colour out of place).
    enum class Chroma{Bilinear,Held,Full};double plain=1;
    for(const auto& [hdr,kind,bright]:{std::tuple{true,Chroma::Bilinear,false},std::tuple{true,Chroma::Held,false},
            std::tuple{false,Chroma::Bilinear,false},std::tuple{false,Chroma::Held,false},std::tuple{false,Chroma::Full,false},
            std::tuple{false,Chroma::Bilinear,true},std::tuple{false,Chroma::Held,true}}){
        const bool aligned=kind!=Chroma::Bilinear;
        const auto weight=[&](uint32_t j,int low,int i){
            if(aligned)return pipeline::smartSrAlignedWeight(j,i);
            int i0,i1;double w0,w1;pipeline::smartSrBilinear(j,uint32_t(low)*2,uint32_t(low),i0,w0,i1,w1);return (i==i0?w0:0.0)+(i==i1?w1:0.0);
        };
        const std::array<double,3> luma=hdr?std::array{.2627,.6780,.0593}:std::array{.2126,.7152,.0722};
        const std::array<double,3> paper=hdr?std::array{pqOf(211),pqOf(211),pqOf(211)}:bright?std::array{.94,.94,.94}:std::array{.80,.80,.80},red=hdr?std::array{pqOf(120),pqOf(25),pqOf(8)}:bright?std::array{.90,.07,.12}:std::array{.76,.20,.22};
        std::vector<double> y1(size_t(w)*h),code(size_t(W)*H*3);std::vector<std::array<double,3>> colour(size_t(w)*h),rows(size_t(W)*h);
        for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){
            const int u=int(x%64)-32,v=int(y%64)-32;const bool disc=u*u+v*v<24*24,hole=(u>=-9&&u<-2&&v>-11&&v<11)||(u-7)*(u-7)+v*v<30;
            const double detail=decode(texture.pixels[(size_t(y)*w+x)*4+1]);
            const auto c=x>=w/2?std::array{hdr?pqOf(detail*200):detail,hdr?pqOf(detail*200):detail,hdr?pqOf(detail*200):detail}:disc&&!hole?red:paper;
            const double l=luma[0]*c[0]+luma[1]*c[1]+luma[2]*c[2];y1[size_t(y)*w+x]=l;for(size_t k=0;k<3;++k)colour[size_t(y)*w+x][k]=c[k]-l;
        }
        // The bilinear scaler enlarges R'G'B', the aligned one luma.
        const auto sample=[&](unsigned x,unsigned y){const auto& c=colour[size_t(y)*w+x];const double l=y1[size_t(y)*w+x];return aligned?std::array{l,l,l}:std::array{l+c[0],l+c[1],l+c[2]};};
        for(unsigned y=0;y<h;++y)for(unsigned x=0;x<W;++x)for(int i=int(x/2)-4;i<=int(x/2)+4;++i)if(const double k=weight(x,int(w),i)){
            const auto v=sample(unsigned(std::clamp(i,0,int(w)-1)),y);for(size_t c=0;c<3;++c)rows[size_t(y)*W+x][c]+=k*v[c];
        }
        for(unsigned y=0;y<H;++y)for(unsigned x=0;x<W;++x){
            std::array<double,3> v{};for(int i=int(y/2)-4;i<=int(y/2)+4;++i)if(const double k=weight(y,int(h),i))for(size_t c=0;c<3;++c)v[c]+=k*rows[size_t(std::clamp(i,0,int(h)-1))*W+x][c];
            if(aligned)for(size_t c=0;c<3;++c)v[c]+=colour[size_t(y/2)*w+(kind==Chroma::Held?x/4*2:x/2)][c];
            for(size_t c=0;c<3;++c)code[(size_t(y)*W+x)*3+c]=std::clamp(v[c],0.0,1.0);
        }
        const auto frame=sent(code,hdr,aligned);if(!frame)return 2;
        const auto r=process({frame.get()},hdr,limit);
        const bool found=r.ok&&r.extent==pipeline::Extent{w,h}&&r.scaler==(aligned?SmartSrScaler::Aligned2x:SmartSrScaler::Bilinear);
        // Red channel of the red, from the middle of a disc, and the samples well below it.
        const auto channel=[&](unsigned x,unsigned y){const size_t p=(size_t(y)*W+x)*4;return hdr?double(half(r.image,p)):decode(r.image.pixels[p]);};
        size_t dark=0,shapes=0;
        if(found){const double middle=channel(W/4/128*128+64,H/2/128*128+64+30);
            for(unsigned y=128;y<H-128;++y)for(unsigned x=128;x<W/2-128;++x){dark+=channel(x,y)<middle*.8;shapes+=colour[size_t(y/2)*w+x/2][0]>.01;}}
        const double share=found&&shapes?double(dark)/double(shapes):1;if(!aligned)plain=share;
        const bool passed=found&&share<=plain+(bright?.045:0);
        std::cout<<"SMART_HDR colour "<<(hdr?"hdr10":bright?"sdr bright":"sdr")<<(aligned?kind==Chroma::Held?" aligned2x held":" aligned2x full":" bilinear")<<" extent="<<r.extent.width<<'x'<<r.extent.height<<" scaler="<<unsigned(r.scaler)<<" darkRims="<<share*100<<"% passed="<<passed<<std::endl;
        ok=ok&&passed;
    }
    // A drawn render of three codes a sample, enlarged bilinearly.
    const auto drawn=[&](const std::vector<std::array<double,3>>& render,unsigned width,unsigned height,unsigned W,unsigned H,bool hdr){
        std::vector<double> code(size_t(W)*H*3);
        for(unsigned y=0;y<H;++y){
            int y0,y1;double v0,v1;pipeline::smartSrBilinear(y,H,height,y0,v0,y1,v1);
            for(unsigned x=0;x<W;++x){
                int x0,x1;double u0,u1;pipeline::smartSrBilinear(x,W,width,x0,u0,x1,u1);
                const auto &a=render[size_t(y0)*width+x0],&b=render[size_t(y0)*width+x1],&c=render[size_t(y1)*width+x0],&d=render[size_t(y1)*width+x1];
                for(size_t k=0;k<3;++k)code[(size_t(y)*W+x)*3+k]=v0*(u0*a[k]+u1*b[k])+v1*(u0*c[k]+u1*d[k]);
            }
        }
        return sent(code,hdr,false,W,H);
    };
    // Frames ("mouths") 14 render samples wide on the left, detail for the detection on the right.
    const auto framesOn=[&](unsigned width,unsigned height,std::array<double,3> ink,std::array<double,3> page,bool hdr){
        const auto detail=pattern(width,height);std::vector<std::array<double,3>> render(size_t(width)*height);
        for(unsigned y=0;y<height;++y)for(unsigned x=0;x<width;++x){
            const int u=std::abs(int(x%32)*2-31),v=std::abs(int(y%32)*2-31);const double d=detail.pixels[(size_t(y)*width+x)*4+1];const double t=hdr?pqOf(decode(d)*200):d/255.0;
            render[size_t(y)*width+x]=x>=width/2?std::array{t,t,t}:std::max(u,v)<14&&std::max(u,v)>10?ink:page;
        }
        return render;
    };
    // Dark strokes of one saturated colour on another. The edge between them should not get much
    // darker than both. RTX Video SR itself leaves some such samples (colour has half the columns
    // and lines here): 0.7 and 0.3 % at quality 4, up to 2.0 % at 19 and 23. With the least of each
    // channel as the darker side they were 2.1 and 1.6 % at 4, 2.3 % at 19, the same at 23.
    for(const auto& [name,ink,page,hdr]:{std::tuple{"blue on yellow",std::array{.10,.15,.80},std::array{.95,.85,.10},false},std::tuple{"red on green",std::array{.75,.05,.05},std::array{.20,.85,.20},true}}){
        const auto codes=[&](const std::array<double,3>& c){auto v=c;if(hdr){
            const std::array l{decode(uint8_t(c[0]*255))*200,decode(uint8_t(c[1]*255))*200,decode(uint8_t(c[2]*255))*200};
            v={pqOf(.6274*l[0]+.3293*l[1]+.0433*l[2]),pqOf(.0691*l[0]+.9195*l[1]+.0114*l[2]),pqOf(.0164*l[0]+.0880*l[1]+.8956*l[2])};}return v;};
        const auto frame=drawn(framesOn(w,h,codes(ink),codes(page),hdr),w,h,W,H,hdr);if(!frame)return 2;
        const auto r=process({frame.get()},hdr,limit);const bool found=r.ok&&r.extent==pipeline::Extent{w,h};
        size_t black=0,rim=0;
        if(found)for(unsigned y=128;y<H-128;++y)for(unsigned x=128;x<W/2-128;++x){
            const int u=std::abs(int(x%64)*2-63),v=std::abs(int(y%64)*2-63);if(std::max(u,v)>36||std::max(u,v)<12)continue;
            double top=0;const size_t p=(size_t(y)*W+x)*4;for(unsigned c=0;c<3;++c)top=std::max(top,hdr?encode(std::max(0.0f,half(r.image,p+c))*80.0/200)/255:r.image.pixels[p+c]/255.0);
            ++rim;black+=top<.3;
        }
        const double share=rim?double(black)/double(rim):1;const bool passed=found&&share<(quality==4?.012:.021);
        std::cout<<"SMART_HDR rims "<<(hdr?"hdr10 ":"sdr ")<<name<<" extent="<<r.extent.width<<'x'<<r.extent.height<<" nearBlack="<<share*100<<"% passed="<<passed<<std::endl;
        ok=ok&&passed;
    }
    // A 1440-line source on a 4K output, no whole multiple: the strokes gain weight evenly on all
    // sides, so the middle of every frame stays where it was drawn. RTX Video SR alone moves it by
    // up to 0.03 at quality 4 and 0.12 at 19 and 23; with the weight on one side it was 0.27-0.41.
    for(const bool hdr:{true,false}){
        const double paper=hdr?pqOf(211):.94,ink=hdr?pqOf(1.2):.05;
        const auto frame=drawn(framesOn(1280,720,{ink,ink,ink},{paper,paper,paper},hdr),1280,720,2560,1440,hdr);if(!frame)return 2;
        const auto r=process({frame.get()},hdr,limit);const bool found=r.ok&&r.extent==pipeline::Extent{1280,720}&&r.image.width==W&&r.image.height==H;
        double sum=0,sx=0,sy=0;
        if(found){const double page=hdr?211.0/80:decode(240);
            for(unsigned y=96*3;y<96*19;++y)for(unsigned x=96;x<96*18;++x){const size_t p=(size_t(y)*W+x)*4+1;
                const double dark=std::max(0.0,1-(hdr?double(half(r.image,p)):decode(r.image.pixels[p]))/page);if(dark<.05)continue;
                sum+=dark;sx+=dark*(x%96-47.5);sy+=dark*(y%96-47.5);}}
        const double dx=sum?sx/sum:1,dy=sum?sy/sum:1;const bool passed=found&&std::abs(dx)<(quality==4?.05:.15)&&std::abs(dy)<(quality==4?.05:.15);
        std::cout<<"SMART_HDR even "<<(hdr?"hdr10":"sdr")<<" 720 in 1440 to 4K extent="<<r.extent.width<<'x'<<r.extent.height<<" strokes moved "<<dx<<" / "<<dy<<" output samples passed="<<passed<<std::endl;
        ok=ok&&passed;
    }
    // Other render heights, enlarged in the codes the console sends: PQ for HDR10, sRGB for SDR.
    const auto enlarged=[&](unsigned width,unsigned height,bool hdr,bool sharp=false){
        const auto render_=pattern(width,height);std::vector<double> rows(size_t(W)*height),code(size_t(W)*H*3);
        const auto value=[&](unsigned x,unsigned y){const auto v=render_.pixels[(size_t(y)*width+x)*4+1];return hdr?pqOf(decode(v)*200):v/255.0;};
        // Lanczos-2 or bilinear: the render samples one output sample reads.
        struct Reads{std::array<unsigned,4> at{};std::array<double,4> weight{};};
        const auto reads=[&](unsigned j,unsigned high,unsigned low){
            Reads r;
            if(sharp){int first;pipeline::smartSrLanczos(j,high,low,first,r.weight);for(int k=0;k<4;++k)r.at[size_t(k)]=unsigned(std::clamp(first+k,0,int(low)-1));}
            else{int i0,i1;pipeline::smartSrBilinear(j,high,low,i0,r.weight[0],i1,r.weight[1]);r.at[0]=unsigned(i0);r.at[1]=unsigned(i1);}
            return r;
        };
        for(unsigned x=0;x<W;++x){
            const auto r=reads(x,W,width);
            for(unsigned y=0;y<height;++y){double v=0;for(size_t k=0;k<4;++k)v+=r.weight[k]*value(r.at[k],y);rows[size_t(y)*W+x]=v;}
        }
        for(unsigned y=0;y<H;++y){
            const auto r=reads(y,H,height);
            for(unsigned x=0;x<W;++x){
                double v=0;for(size_t k=0;k<4;++k)v+=r.weight[k]*rows[size_t(r.at[k])*W+x];
                for(unsigned c=0;c<3;++c)code[(size_t(y)*W+x)*3+c]=std::clamp(v,0.0,1.0);
            }
        }
        return sent(code,hdr);
    };
    // 600, 1200 and 1700 lines are no candidates and take the nearest; 540 is the lowest one.
    struct Other{unsigned width,height;pipeline::Extent expected;};
    for(const Other other:{Other{1067,600,{1024,576}},Other{960,540,{960,540}},Other{2133,1200,{2048,1152}},Other{3022,1700,{3072,1728}}})for(const bool hdr:{true,false}){
        const auto frame=enlarged(other.width,other.height,hdr);if(!frame)return 2;
        const auto r=process({frame.get()},hdr,limit);const bool passed=r.ok&&r.extent==other.expected&&r.scaler==SmartSrScaler::Bilinear;
        std::cout<<"SMART_HDR other "<<(hdr?"hdr10":"sdr")<<" render="<<other.width<<'x'<<other.height<<" extent="<<r.extent.width<<'x'<<r.extent.height<<" passed="<<passed<<std::endl;
        ok=ok&&passed;
    }
    // Lanczos-2, as a 720p game on Switch 2; exactly 2x stays with the bilinear inverse.
    for(const Other other:{Other{1280,720,{1280,720}},Other{1600,900,{1600,900}},Other{1920,1080,{1920,1080}},Other{2560,1440,{2560,1440}}})for(const bool hdr:{true,false}){
        const auto frame=enlarged(other.width,other.height,hdr,true);if(!frame)return 2;
        const auto r=process({frame.get()},hdr,limit);
        bool passed=r.ok&&r.extent==other.expected&&r.scaler==(other.height==1080?SmartSrScaler::Bilinear:SmartSrScaler::Lanczos2);
        // The same render enlarged bilinearly, which has an exact inverse, looks the same after it.
        double apart=0;
        if(passed&&other.height==1440){
            const auto smooth=enlarged(other.width,other.height,hdr);if(!smooth)return 2;
            const auto s=process({smooth.get()},hdr,limit);passed=s.ok&&s.extent==r.extent&&s.image.pixels.size()==r.image.pixels.size();
            if(passed){for(size_t p=0;p<size_t(W)*H;++p){const double d=hdr?encode(half(s.image,p*4+1)*.4)-encode(half(r.image,p*4+1)*.4):double(s.image.pixels[p*4+1])-r.image.pixels[p*4+1];apart+=d*d;}apart=std::sqrt(apart/(double(W)*H));passed=apart<1.3;}
        }
        std::cout<<"SMART_HDR sharp "<<(hdr?"hdr10":"sdr")<<" render="<<other.width<<'x'<<other.height<<" extent="<<r.extent.width<<'x'<<r.extent.height
                 <<" scaler="<<unsigned(r.scaler)<<" knee="<<r.verdict.knee<<" notch="<<r.verdict.notch<<" srMs="<<r.srMs<<" fromBilinear="<<apart<<" passed="<<passed<<std::endl;
        ok=ok&&passed;
    }
    // Dynamic resolution: a new height for every probe, none of them twice in a row.
    for(const bool hdr:{true,false}){
        std::vector<Frame> frames;std::vector<const AVFrame*> turns;
        for(const auto& [width,height]:{std::pair{1600u,900u},std::pair{1920u,1080u},std::pair{1707u,960u},std::pair{2133u,1200u},std::pair{1813u,1020u}}){
            frames.push_back(enlarged(width,height,hdr));if(!frames.back())return 2;
            turns.push_back(frames.back().get());
        }
        const auto r=process(turns,hdr,limit);const bool passed=r.ok&&r.extent.height>=1008&&r.extent.height<=1260&&r.scaler==SmartSrScaler::Bilinear;
        std::cout<<"SMART_HDR moving "<<(hdr?"hdr10":"sdr")<<" render=900-1200 extent="<<r.extent.width<<'x'<<r.extent.height
                 <<" scaler="<<unsigned(r.scaler)<<" lastProbe="<<unsigned(r.verdict.scaler)<<" steadyMs="<<r.steadyMs<<" changes="<<r.changes<<" changeMs="<<r.changeMs<<" passed="<<passed<<std::endl;
        ok=ok&&passed;
    }
    // What was found is kept for the next graph of the same source, not for another one.
    if(const auto frame=enlarged(2560,1440,true)){
        const auto one=process({frame.get()},true,limit,{},L"one"),again=process({frame.get()},true,limit,{},L"one"),other=process({frame.get()},true,limit,{},L"other");
        const pipeline::Extent extent{2560,1440};
        const bool passed=one.extent==extent&&!one.first.height&&one.foundAt<=60&&again.first==extent&&other.extent==extent&&!other.first.height;
        std::cout<<"SMART_HDR kept found after "<<one.foundAt<<" frames, again after "<<again.foundAt<<", other source after "<<other.foundAt<<" passed="<<passed<<std::endl;
        ok=ok&&passed;
    }else return 2;
    // Pixel art drawn with whole blocks is not a smooth enlargement, of its mirrored width neither.
    for(const unsigned times:{3u,4u,6u})for(const bool hdr:{true,false}){
        const auto art=pattern(W/times,H/times);std::vector<double> code(size_t(W)*H*3);
        for(unsigned y=0;y<H;++y)for(unsigned x=0;x<W;++x){
            const double v=std::floor(art.pixels[(size_t(y/times)*(W/times)+x/times)*4+1]/16.0)*16/255;
            for(size_t c=0;c<3;++c)code[(size_t(y)*W+x)*3+c]=hdr?pqOf(decode(uint8_t(v*255))*200):v;
        }
        const auto frame=sent(code,hdr);if(!frame)return 2;
        const auto r=process({frame.get()},hdr,0);const bool passed=r.ok&&!r.extent.height;
        std::cout<<"SMART_HDR pixel art "<<(hdr?"hdr10":"sdr")<<" x"<<times<<" extent="<<r.extent.width<<'x'<<r.extent.height<<" passed="<<passed<<std::endl;
        ok=ok&&passed;
    }
    // A window with an odd size: nothing to undo, and no taps written past their arrays.
    {
        auto settings=vsr(quality,pipeline::SrTarget::Uhd4K);settings.smartSr=true;settings.smartSrLimit=limit;
        engine::StageRequest request;request.width=1283;request.height=757;request.sr=true;request.uncompressedSource=true;
        pipeline::EnhanceGraphDesc desc;engine::describeStages(request,settings,desc);desc.rgbInput=true;desc.outputDitherStep=0;desc.runtimeAbsPath=runtime::localRuntimeDirectory().wstring();
        pipeline::EnhanceGraph graph(ctx,ring);const bool passed=graph.initialize(desc)&&graph.createViews()&&!graph.smartSrExtent().height;
        ring.drainQueue();graph.shutdown();std::cout<<"SMART_HDR odd window 1283x757 passed="<<passed<<std::endl;ok=ok&&passed;
    }
    // The limit: 1700 lines stay as they are below it, and changing it acts in the running graph.
    if(const auto frame=enlarged(3022,1700,true)){
        const auto raised=process({frame.get()},true,1440,1760),lowered=process({frame.get()},true,0,1440);
        const bool passed=raised.ok&&lowered.ok&&raised.above==1728&&!raised.aboveAfter&&!raised.atSwitch.height&&raised.extent==pipeline::Extent{3072,1728}&&
            !lowered.above&&lowered.aboveAfter==1728&&!lowered.atSwitch.height&&!lowered.extent.height;
        std::cout<<"SMART_HDR limit 1440 above="<<raised.above<<" then 1760 extent="<<raised.extent.width<<'x'<<raised.extent.height
                 <<" | none then 1440 above="<<lowered.aboveAfter<<" extent="<<lowered.extent.width<<'x'<<lowered.extent.height<<" passed="<<passed<<std::endl;
        ok=ok&&passed;
    }else return 2;
    ring.shutdown();ctx.shutdown();std::cout<<"SMART_HDR_RESULT passed="<<ok<<std::endl;return ok?0:1;
}
// What the choice for video files does in a running graph, on drawn pictures: found by itself, left
// alone, stated, and back; two passes; a live source; a film and a file no height fits.
int smartFiles(const std::filesystem::path& directory){
    std::filesystem::create_directories(directory);Logger::instance().openFile((directory/L"engine.log").wstring());
    gfx::D3D12DeviceContext ctx;gfx::CommandSlotRing ring;Status status;
    if(!ctx.initialize({},status)||!ring.initialize(ctx.device(),ctx.directQueue(),ctx.fence(),ctx.fenceEvent(),4,status))return 2;
    using pipeline::Extent;using Origin=pipeline::SmartSrOrigin;using State=pipeline::SmartSrFileState;
    constexpr uint32_t Auto=pipeline::kSmartSrFileAuto,Off=pipeline::kSmartSrFileOff;
    bool ok=true;const auto check=[&](bool value,const std::string& name){std::cout<<(value?"PASS ":"FAIL ")<<name<<std::endl;ok=ok&&value;};
    // The pattern drawn at one size and enlarged bilinearly; noise in codes, as a codec leaves it.
    const auto drawn=[&](Extent from,Extent to,double noise){
        const auto p=pattern(from.width,from.height);if(from==to)return p;
        sink::RgbaImage img;img.width=to.width;img.height=to.height;img.pixels.assign(size_t(to.width)*to.height*4,255);uint32_t seed=7;
        for(uint32_t y=0;y<to.height;++y){
            int y0,y1;double v0,v1;pipeline::smartSrBilinear(y,to.height,from.height,y0,v0,y1,v1);
            for(uint32_t x=0;x<to.width;++x){
                int x0,x1;double u0,u1;pipeline::smartSrBilinear(x,to.width,from.width,x0,u0,x1,u1);
                const auto at=[&](int i,int j){return p.pixels.data()+(size_t(j)*from.width+size_t(i))*4;};
                seed=seed*1664525u+1013904223u;const double n=noise*(double(seed>>8)/double(1u<<24)*2-1);
                for(size_t c=0;c<3;++c)img.pixels[(size_t(y)*to.width+x)*4+c]=uint8_t(std::clamp(v0*(u0*at(x0,y0)[c]+u1*at(x1,y0)[c])+v1*(u0*at(x0,y1)[c]+u1*at(x1,y1)[c])+n,0.0,255.0)+.5);
            }
        }
        return img;
    };
    struct Seen{Extent extent{};Origin origin{};State state{};bool twice=false,settled=false;};
    struct Step{Seen first,last;sink::RgbaImage image;};  // behind the first frame of a choice and behind the last one
    unsigned runs=0;
    const auto play=[&](const char* name,const sink::RgbaImage& picture,bool live,std::initializer_list<uint32_t> choices){
        std::vector<Step> steps;const auto frame=sdrFrame(picture);if(!frame)return steps;
        auto settings=vsr(4,pipeline::SrTarget::Uhd4K);settings.smartSr=true;settings.smartSrFile=*choices.begin();
        engine::StageRequest request;request.width=picture.width;request.height=picture.height;request.sr=true;request.uncompressedSource=true;request.liveSource=live;
        pipeline::EnhanceGraphDesc desc;engine::describeStages(request,settings,desc);
        desc.rgbInput=true;desc.outputDitherStep=0;desc.runtimeAbsPath=runtime::localRuntimeDirectory().wstring();desc.sourceName=std::format(L"files {}",++runs);
        pipeline::EnhanceGraph graph(ctx,ring);pipeline::EnhanceGraph::FrameOutputs out;bool good=graph.initialize(desc)&&graph.createViews();unsigned i=0;
        const auto seen=[&]{return Seen{graph.smartSrExtent(),graph.smartSrOrigin(),graph.smartSrFileState(),graph.smartSrTwice(),graph.smartSrSettled()};};
        for(const uint32_t choice:choices){
            if(i){settings.smartSrFile=choice;good=good&&ring.drainQueue()&&graph.applySettings(settings);}
            Step step;
            for(unsigned n=0;n<130&&good;++n,++i){
                if(stopRequested()){good=false;break;}
                out={};good=graph.process(frame.get(),i*16.666667,i==0,out,i+1)&&ring.waitIdle();if(!n)step.first=seen();
            }
            step.last=seen();good=good&&read(ctx,ring,graph.videoFrameResource(out.videoSlot),D3D12_RESOURCE_STATE_COMMON,4,step.image);
            std::cout<<"SMART_FILES "<<name<<" choice="<<choice;
            for(const auto& s:{step.first,step.last})std::cout<<" | "<<s.extent.width<<'x'<<s.extent.height<<" origin="<<unsigned(s.origin)<<" state="<<unsigned(s.state)<<" twice="<<s.twice<<" settled="<<s.settled;
            std::cout<<" ok="<<good<<std::endl;
            if(!good){steps.clear();break;}
            steps.push_back(std::move(step));
        }
        out={};ring.drainQueue();graph.shutdown();return steps;
    };
    const auto none=[](const Seen& s,State state){return !s.extent.valid()&&s.origin==Origin::None&&s.state==state&&!s.twice;};
    const auto is=[](const Seen& s,Extent e,Origin origin,bool twice=false){return s.extent==e&&s.origin==origin&&s.twice==twice;};
    constexpr Extent uhd{3840,2160},hd{1920,1080};
    {
        const auto picture=drawn(hd,uhd,0);const auto s=play("clean",picture,false,{Auto,Off,720,Auto});
        check(s.size()==4&&is(s[0].last,hd,Origin::Exact),"a clean enlargement of 1080 lines is found");
        int worst=0;if(s.size()==4)for(size_t i=0;i<picture.pixels.size();++i)if(i%4!=3)worst=std::max(worst,std::abs(int(s[1].image.pixels[i])-int(picture.pixels[i])));
        check(s.size()==4&&none(s[1].first,State::Off)&&none(s[1].last,State::Off)&&worst<=2,"left alone: at once, for good, and the picture is the file's own (worst "+std::to_string(worst)+" of 255)");
        check(s.size()==4&&is(s[2].first,{1280,720},Origin::Manual)&&is(s[2].last,{1280,720},Origin::Manual),"a stated height applies at once and stays");
        check(s.size()==4&&is(s[3].last,hd,Origin::Exact),"back to automatic it is found again");
        const auto live=play("live",picture,true,{720});
        check(live.size()==1&&live[0].last.origin==Origin::Exact&&live[0].last.extent==hd&&live[0].last.state==State::None,"a live source ignores the stated height");
    }
    {
        // Up to noise 5 or so the enlargement still shows (knee x6.6 at 3, x1.8 at 8; it takes x3).
        const auto light=play("light noise",drawn({1280,720},uhd,3),false,{Auto});
        check(light.size()==1&&is(light[0].last,{1280,720},Origin::Exact),"with light noise 720 lines are still found");
        const auto s=play("noisy",drawn({1280,720},uhd,8),false,{Auto,Off,Auto});
        check(s.size()==3&&s[0].last.origin==Origin::Estimated&&s[0].last.extent.height>=720&&s[0].last.extent.height<=1080,"a noisy enlargement of 720 lines is estimated");
        check(s.size()==3&&none(s[1].first,State::Off)&&none(s[1].last,State::Off)&&s[2].first.extent==s[0].last.extent&&s[2].first.origin==Origin::Estimated,"left alone and back: the estimate is still known");
        const auto real=play("real",drawn(uhd,uhd,0),false,{Auto});
        check(real.size()==1&&none(real[0].last,State::Native),"a picture drawn in 4K stays as it is");
    }
    {
        const auto s=play("360 lines",drawn({640,360},hd,2),false,{360,Off,540});
        check(s.size()==3&&is(s[0].first,{640,360},Origin::Manual,true)&&is(s[0].last,{640,360},Origin::Manual,true),"360 lines go to 4K in two passes");
        check(s.size()==3&&none(s[1].last,State::Off)&&is(s[2].last,{960,540},Origin::Manual),"and 540 lines in one");
    }
    {
        const auto film=play("film",drawn({3840,1606},{3840,1606},0),false,{720,Auto});
        check(film.size()==2&&film[0].last.origin==Origin::Manual&&film[1].first.settled&&film[1].last.settled,"a film no height fits exactly does not wait for one after a stated height");
        const auto close=play("1088 lines",drawn({1920,1088},{1920,1088},0),false,{1080});
        check(close.size()==1&&none(close[0].last,State::Refused),"a height next to the file's own is refused");
    }
    ring.shutdown();ctx.shutdown();std::cout<<"SMART_FILES_RESULT passed="<<ok<<std::endl;return ok?0:1;
}
// Smart SR on video files (SmartSrFile.h): <dir> smart-file <list.txt> <modes> [save|savemotion|film]
// list: one file per line; modes, separated by commas: whole (plain 1:1 SR), off (left alone), auto,
// a height, or live; @1440 or @2880 behind one shows it in
// 2K or 5K instead of 4K, and a second @ names the SR quality (4). The first 30 frames go round until frame 164; one line per run. save: its last frame.
// savemotion: also the luma of the middle of fourteen frames in a row, for what flickers.
// film: every frame of the file once, with a line for each change of the height.
int smartFile(const std::filesystem::path& directory,const std::filesystem::path& listFile,const std::wstring& modes,bool save,bool film,bool motion){
    std::filesystem::create_directories(directory);Logger::instance().openFile((directory/L"engine.log").wstring());
    gfx::D3D12DeviceContext ctx;gfx::CommandSlotRing ring;Status status;
    if(!ctx.initialize({},status)||!ring.initialize(ctx.device(),ctx.directQueue(),ctx.fence(),ctx.fenceEvent(),4,status))return 2;
    std::ifstream list(listFile);bool ok=true;
    for(std::string line;!stopRequested()&&std::getline(list,line);){
        while(!line.empty()&&(line.back()=='\r'||line.back()==' '))line.pop_back();
        if(line.empty())continue;
        const std::filesystem::path path(std::u8string(line.begin(),line.end()));
        source::MediaFileSource media;source::SourceOpenDesc open;open.path=path.wstring();open.preferHardwareDecode=false;
        std::vector<Frame> frames;pipeline::ColorDescription color{};
        if(media.open(open)){
            pipeline::FramePacket packet;const AVFrame* natural=nullptr;
            while(frames.size()<30&&media.read(packet,&natural)==source::SourceReadStatus::Frame&&natural){frames.emplace_back(av_frame_clone(natural));color=packet.colorInfo;}
        }
        if(frames.empty()){std::cout<<"SMART_FILE "<<path.filename().string()<<" unreadable"<<std::endl;ok=false;continue;}
        const bool hdr=color.isHdrPath();const unsigned W=unsigned(frames[0]->width),H=unsigned(frames[0]->height);
        std::wstringstream each(modes);
        for(std::wstring asked;!stopRequested()&&std::getline(each,asked,L',');){
            std::wstringstream parts(asked);std::wstring mode,to,quality;
            std::getline(parts,mode,L'@');std::getline(parts,to,L'@');std::getline(parts,quality);
            auto settings=vsr(quality.empty()?4u:unsigned(std::stoul(quality)),to==L"1440"?pipeline::SrTarget::Qhd:to==L"2880"?pipeline::SrTarget::Uhd5K:pipeline::SrTarget::Uhd4K);settings.smartSr=true;
            settings.smartSrFile=mode==L"auto"||mode==L"live"?pipeline::kSmartSrFileAuto:mode==L"off"||mode==L"whole"?pipeline::kSmartSrFileOff:uint32_t(std::stoul(mode));
            engine::StageRequest request;request.width=W;request.height=H;request.sr=true;request.liveSource=mode==L"live";
            pipeline::EnhanceGraphDesc desc;engine::describeStages(request,settings,desc);
            if(mode==L"whole")desc.smartSrNativeCopy=false;
            desc.hdrInput=desc.hdrOutput=hdr;desc.outputDitherStep=0;desc.runtimeAbsPath=runtime::localRuntimeDirectory().wstring();
            desc.sourceName=path.wstring()+L"|"+asked;
            pipeline::EnhanceGraph graph(ctx,ring);pipeline::EnhanceGraph::FrameOutputs out;std::vector<double> ms;
            bool good=graph.initialize(desc)&&graph.createViews();graph.recordGpuTimings();unsigned found=0,changes=0;
            if(film){media.close();good=good&&media.open(open);}
            const auto next=[&](unsigned i)->const AVFrame*{
                if(!film)return i<165?frames[i%frames.size()].get():nullptr;
                pipeline::FramePacket packet;const AVFrame* natural=nullptr;
                return media.read(packet,&natural)==source::SourceReadStatus::Frame?natural:nullptr;
            };
            unsigned shown=0;
            std::ofstream moving;if(motion)moving.open(directory/(path.stem().string()+"_"+std::filesystem::path(asked).string()+".y8"),std::ios::binary);
            for(unsigned i=0;good;++i){
                if(stopRequested()){good=false;break;}
                const AVFrame* frame=next(i);if(!frame)break;
                shown=i+1;
                out={};const auto before=graph.smartSrExtent();
                good=graph.process(frame,i*1000.0/24,i==0,out,i+1,&color)&&ring.waitIdle();
                if(motion&&good&&i>120&&i<=134){
                    sink::RgbaImage image;good=read(ctx,ring,graph.videoFrameResource(out.videoSlot),D3D12_RESOURCE_STATE_COMMON,4,image);
                    std::vector<char> y;if(good)for(unsigned r=image.height/4;r<image.height/4*3;++r)for(unsigned c=image.width/4;c<image.width/4*3;++c){
                        const auto* p=image.pixels.data()+(size_t(r)*image.width+c)*4;y.push_back(char(uint8_t(.2126f*p[0]+.7152f*p[1]+.0722f*p[2]+.5f)));}
                    moving.write(y.data(),std::streamsize(y.size()));
                }
                if(!(graph.smartSrExtent()==before)){
                    ++changes;if(!found)found=i+1;
                    if(film)std::cout<<"SMART_FILM "<<path.stem().string()<<" frame="<<i+1<<" extent="<<graph.smartSrExtent().width<<'x'<<graph.smartSrExtent().height
                                     <<" origin="<<unsigned(graph.smartSrOrigin())<<std::endl;
                }
                for(const auto& t:graph.takeGpuTimings()){const auto& v=t.gpu[size_t(diagnostics::GpuStage::Sr)];if(v.milliseconds&&t.identity.sourceFrameId>100)ms.push_back(*v.milliseconds);}
            }
            const auto e=graph.smartSrExtent();const auto& d=graph.smartSrFileDetail();std::sort(ms.begin(),ms.end());
            std::string name=path.stem().string()+"_"+std::filesystem::path(asked).string();
            std::cout<<"SMART_FILE "<<name<<" extent="<<e.width<<'x'<<e.height<<" twice="<<graph.smartSrTwice()<<" origin="<<unsigned(graph.smartSrOrigin())<<" state="<<unsigned(graph.smartSrFileState())
                     <<" height="<<graph.smartSrFileHeight()<<" at="<<found<<" changes="<<changes<<" srMs="<<(ms.empty()?-1:ms[ms.size()/2])<<" srMax="<<(ms.empty()?-1:ms.back())
                     <<" fit="<<graph.smartSrVerdict().fit<<" knee="<<graph.smartSrVerdict().knee<<" notch="<<graph.smartSrVerdict().notch<<" edges="<<d.edges<<" share=";
            for(const double v:d.share)std::cout<<v<<',';
            std::cout<<" frames="<<shown<<" ok="<<good<<std::endl;
            if(good&&save){
                sink::RgbaImage image;auto* tex=graph.videoFrameResource(out.videoSlot);
                good=tex&&read(ctx,ring,tex,D3D12_RESOURCE_STATE_COMMON,hdr?8:4,image);
                std::error_code ec;std::filesystem::remove(directory/(name+".png"),ec);
                if(good&&hdr){std::ofstream o(directory/(name+".f16"),std::ios::binary);o.write(reinterpret_cast<const char*>(image.pixels.data()),std::streamsize(image.pixels.size()));}
                else good=good&&sink::saveImage((directory/(name+".png")).wstring(),image,false);
            }
            ok=ok&&good;out={};ring.drainQueue();graph.shutdown();
        }
        media.close();
    }
    ring.shutdown();ctx.shutdown();std::cout<<"SMART_FILE_RESULT passed="<<ok<<std::endl;return ok?0:1;
}
pipeline::SrPrescale reduceArg(std::wstring_view v){
    if(v==L"720")return pipeline::SrPrescale::P720;if(v==L"900")return pipeline::SrPrescale::P900;
    if(v==L"1080")return pipeline::SrPrescale::P1080;if(v==L"1440")return pipeline::SrPrescale::P1440;
    if(v.ends_with(L"%"))return pipeline::srPrescaleForPercent(unsigned(std::stoi(std::wstring(v.substr(0,v.size()-1)))));
    return pipeline::SrPrescale::Off;
}
pipeline::SrTarget targetArg(std::wstring_view v){
    if(v==L"2k")return pipeline::SrTarget::Qhd;if(v==L"5k")return pipeline::SrTarget::Uhd5K;if(v==L"6k")return pipeline::SrTarget::Uhd6K;
    if(v==L"7k")return pipeline::SrTarget::Uhd7K;if(v==L"8k")return pipeline::SrTarget::Uhd8K;return pipeline::SrTarget::Uhd4K;
}
pipeline::SrOutput shrinkArg(std::wstring_view v){
    if(v==L"source")return pipeline::SrOutput::Source;if(v==L"2k")return pipeline::SrOutput::Qhd;if(v==L"4k")return pipeline::SrOutput::Uhd4K;
    if(v==L"5k")return pipeline::SrOutput::Uhd5K;if(v==L"6k")return pipeline::SrOutput::Uhd6K;if(v==L"7k")return pipeline::SrOutput::Uhd7K;
    return pipeline::SrOutput::Target;
}
// One A/B picture: <dir> sr-image <input.png> <name> <quality 0..4> <target> <shrink off|source|2k..7k>
//   <reduce off|720|900|1080|1440|NN%> <second-target> <second-quality> [video|still|capture]
// Prefix the mode (e.g. amd-still) to select an AMD adapter on a dual-GPU machine.
// Quality 0 leaves SR off; a shrink supersamples one pass; reduce "off" keeps a single pass.
int image(const std::filesystem::path& directory,const std::wstring& input,const std::wstring& name,unsigned quality,std::wstring_view target,
          std::wstring_view shrinkTo,std::wstring_view reduce,std::wstring_view second,unsigned secondQuality,std::wstring_view mode){
    std::filesystem::create_directories(directory);Logger::instance().openFile((directory/(name+L".log")).wstring());
    sink::RgbaImage source;if(!sink::loadImage(input,source))return 2;
    gfx::D3D12DeviceContext ctx;gfx::CommandSlotRing ring;Status status;
    gfx::DeviceContextDesc device;
    if(mode.starts_with(L"amd-")){device.requiredVendorId=0x1002;mode.remove_prefix(4);}
    if(!ctx.initialize(device,status)||!ring.initialize(ctx.device(),ctx.directQueue(),ctx.fence(),ctx.fenceEvent(),4,status))return 2;
    const auto frame=sdrFrame(source);if(!frame)return 2;
    auto settings=quality&&reduce!=L"off"?twoPass(quality,targetArg(target),reduceArg(reduce),targetArg(second),secondQuality):vsr(quality,targetArg(target));
    settings.srOutput=shrinkArg(shrinkTo);
    const auto r=run(ctx,ring,frame.get(),false,settings,false,mode==L"still",mode==L"capture");
    std::error_code ec;std::filesystem::remove(directory/(name+L".png"),ec);  // saveImage never replaces a file
    const bool saved=r.ok&&sink::saveImage((directory/(name+L".png")).wstring(),r.output,false);
    char label[1024]{};WideCharToMultiByte(CP_UTF8,0,name.c_str(),-1,label,sizeof(label),nullptr,nullptr);
    std::cout<<"SR_IMAGE name="<<label<<" source="<<source.width<<'x'<<source.height<<" first="<<r.first.width<<'x'<<r.first.height
             <<" srInput="<<r.srIn.width<<'x'<<r.srIn.height<<" srOutput="<<r.srOut.width<<'x'<<r.srOut.height<<" output="<<r.output.width<<'x'<<r.output.height
             <<" srActive="<<r.enabled<<" evaluations="<<r.evaluations<<" srMs="<<r.srMs<<" passed="<<saved<<std::endl;
    ring.shutdown();ctx.shutdown();return saved?0:1;
}

int fsrRcas(const std::filesystem::path& directory,bool amd,const wchar_t* input){
    std::filesystem::create_directories(directory);
    Logger::instance().openFile((directory/L"engine.log").wstring());
    gfx::DeviceContextDesc device;device.enableDebugLayer=true;device.requiredVendorId=amd?0x1002:0;
    gfx::D3D12DeviceContext ctx;gfx::CommandSlotRing ring;Status status;
    if(!ctx.initialize(device,status)||!ring.initialize(ctx.device(),ctx.directQueue(),ctx.fence(),ctx.fenceEvent(),4,status))return 2;
    sink::RgbaImage source;
    if(input){if(!sink::loadImage(input,source))return 2;}
    else source=pattern(960,540);
    auto frame=sdrFrame(source);
    if(!frame)return 2;
    constexpr auto fsr=engine::kVideoSrFsr,nis=engine::kVideoSrNis;
    using pipeline::SrTarget;using pipeline::SrPrescale;
    struct Case{
        const char* name;
        engine::EnhancementSettings settings;
        bool sharpenFinal;
    };
    std::vector<Case> cases{
        {"fsr",vsr(fsr,SrTarget::Qhd),true},
        {"fsr-fsr",twoPass(fsr,SrTarget::Qhd,SrPrescale::P720,SrTarget::Qhd,fsr),true},
        {"fsr-nis",twoPass(fsr,SrTarget::Qhd,SrPrescale::P720,SrTarget::Qhd,nis),false},
        {"nis-fsr",twoPass(nis,SrTarget::Qhd,SrPrescale::P720,SrTarget::Qhd,fsr),true}
    };
    if(gfx::XessSrBackend::runtimeAvailable()){
        constexpr auto xess=engine::kVideoSrXess;
        cases.push_back({"xess-fsr",twoPass(xess,SrTarget::Qhd,SrPrescale::P720,SrTarget::Qhd,fsr),true});
        cases.push_back({"fsr-xess",twoPass(fsr,SrTarget::Qhd,SrPrescale::P720,SrTarget::Qhd,xess),false});
    }
    constexpr unsigned frames=12;
    bool ok=true;
    for(const auto& test:cases){
        const bool dual=test.settings.dualSrEnabled;
        const auto off=run(ctx,ring,frame.get(),false,test.settings,false,false,false,frames,dual);
        const auto on=run(ctx,ring,frame.get(),false,test.settings,false,false,false,frames,dual,60);
        const bool firstIdentical=!dual||(!off.firstLinear.pixels.empty()&&off.firstLinear.pixels==on.firstLinear.pixels);
        const bool outputsChanged=off.output.pixels!=on.output.pixels;
        const uint64_t evaluations=frames*(dual?2u:1u);
        const auto name=std::string(test.name);
        const bool passed=off.ok&&on.ok&&off.enabled&&on.enabled&&firstIdentical&&
            outputsChanged==test.sharpenFinal&&off.evaluations==evaluations&&on.evaluations==evaluations&&
            sink::saveImage((directory/(name+"-off.png")).wstring(),off.output,false)&&
            sink::saveImage((directory/(name+"-on.png")).wstring(),on.output,false);
        ok=ok&&passed;
        std::cout<<"FSR_RCAS case="<<name<<" firstIdentical="<<firstIdentical<<" outputsChanged="<<outputsChanged
                 <<" offP50Ms="<<off.srMs<<" offP95Ms="<<off.srP95Ms
                 <<" onP50Ms="<<on.srMs<<" onP95Ms="<<on.srP95Ms<<" passed="<<passed<<std::endl;
    }
    Microsoft::WRL::ComPtr<ID3D12InfoQueue> info;
    unsigned errors=0;
    if(SUCCEEDED(ctx.device()->QueryInterface(IID_PPV_ARGS(&info)))){
        for(UINT64 n=0;n<info->GetNumStoredMessagesAllowedByRetrievalFilter();++n){
            SIZE_T size=0;info->GetMessage(n,nullptr,&size);
            std::vector<uint8_t> bytes(size);
            auto* message=reinterpret_cast<D3D12_MESSAGE*>(bytes.data());
            if(SUCCEEDED(info->GetMessage(n,message,&size))&&message->Severity<=D3D12_MESSAGE_SEVERITY_ERROR)++errors;
        }
    }
    std::cout<<"FSR_RCAS debugErrors="<<errors<<std::endl;
    ring.shutdown();ctx.shutdown();return ok&&errors==0?0:1;
}
}

int wmain(int argc,wchar_t** argv){
    using namespace veyra;
    if(argc<2)return 2;
    const HRESULT com=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    if(FAILED(com))return 2;
    if((argc==3||argc==4)&&(std::wstring_view(argv[2])==L"fsr-rcas"||std::wstring_view(argv[2])==L"fsr-rcas-amd")){
        const int result=stage::fsrRcas(argv[1],std::wstring_view(argv[2])==L"fsr-rcas-amd",argc==4?argv[3]:nullptr);
        CoUninitialize();return result;
    }
    if(argc==3&&std::wstring_view(argv[2])==L"dual"){const int result=stage::dual(argv[1]);CoUninitialize();return result;}
    if(argc==3&&std::wstring_view(argv[2])==L"dual-restore"){const int result=stage::restore(argv[1]);CoUninitialize();return result;}
    if(argc==3&&std::wstring_view(argv[2])==L"dual-boundaries"){const int result=stage::boundaries(argv[1]);CoUninitialize();return result;}
    if(argc==3&&std::wstring_view(argv[2])==L"dual-capabilities"){const int result=stage::capabilities(argv[1]);CoUninitialize();return result;}
    if(argc==3&&std::wstring_view(argv[2])==L"dual-any"){const int result=stage::any(argv[1]);CoUninitialize();return result;}
    if(argc==3&&std::wstring_view(argv[2])==L"fsr-flow"){const int result=stage::fsrFlow(argv[1]);CoUninitialize();return result;}
    if(argc==3&&(std::wstring_view(argv[2])==L"xess"||std::wstring_view(argv[2])==L"xess-amd"||std::wstring_view(argv[2])==L"xess-intel")){
        const auto mode=std::wstring_view(argv[2]);
        const int result=stage::xess(argv[1],mode==L"xess-amd"?0x1002:mode==L"xess-intel"?0x8086:0);
        CoUninitialize();return result;
    }
    if((argc==3||argc==5)&&(std::wstring_view(argv[2])==L"dual-any-hdr"||std::wstring_view(argv[2])==L"dual-any-sdr")){
        const bool hdr=std::wstring_view(argv[2])==L"dual-any-hdr";
        const int result=stage::any(argv[1],hdr,!hdr,argc==5?std::stoi(argv[3]):-1,argc==5?std::stoi(argv[4]):-1);
        CoUninitialize();return result;
    }
    // smart-hdr [raw|-] [quality] [limit]: "-" keeps the synthetic strokes; "a|b" runs a, then b;
    // limit: EnhancementSettings::smartSrLimit. smart-sdr raw ...: the raws are SDR pictures.
    if((argc>=3&&argc<=6&&std::wstring_view(argv[2])==L"smart-hdr")||(argc>=4&&argc<=6&&std::wstring_view(argv[2])==L"smart-sdr")){
        std::vector<std::filesystem::path> raws;
        if(argc>=4&&std::wstring_view(argv[3])!=L"-"){
            std::wstringstream list(argv[3]);
            for(std::wstring raw;std::getline(list,raw,L'|');)raws.emplace_back(raw);
        }
        const int result=stage::smart(argv[1],raws,argc>=5?unsigned(std::stoul(argv[4])):4u,
            argc==6?uint32_t(std::stoul(argv[5])):pipeline::kDefaultSmartSrLimit,std::wstring_view(argv[2])==L"smart-hdr");CoUninitialize();return result;
    }
    if(argc==3&&std::wstring_view(argv[2])==L"smart-files"){const int result=stage::smartFiles(argv[1]);CoUninitialize();return result;}
    if((argc==5||argc==6)&&std::wstring_view(argv[2])==L"smart-file"){
        const int result=stage::smartFile(argv[1],argv[3],argv[4],argc==6&&std::wstring_view(argv[5]).starts_with(L"save"),argc==6&&std::wstring_view(argv[5])==L"film",argc==6&&std::wstring_view(argv[5]).ends_with(L"motion"));CoUninitialize();return result;
    }
    if(argc==3&&std::wstring_view(argv[2])==L"supersample"){const int result=stage::supersample(argv[1]);CoUninitialize();return result;}
    if(argc>=11&&std::wstring_view(argv[2])==L"sr-image"){
        const int result=stage::image(argv[1],argv[3],argv[4],unsigned(std::stoi(argv[5])),argv[6],argv[7],argv[8],argv[9],unsigned(std::stoi(argv[10])),argc>11?argv[11]:L"video");
        CoUninitialize();return result;
    }
    if(argc>5&&(std::wstring_view(argv[2])==L"reference"||std::wstring_view(argv[2])==L"models"||std::wstring_view(argv[2])==L"xess-reference")){
        const std::wstring_view mode=argv[5];
        if(mode.starts_with(L"legacy-"))return 2; // withdrawn experiment; no production toggle remains
        const int result=referenceTest(argv[1],argv[3],std::stoi(argv[4]),mode.ends_with(L"moving"),mode.starts_with(L"zero-"),
            mode.find(L"p720")!=std::wstring_view::npos?720:1080,mode.find(L"qhd")!=std::wstring_view::npos?1440:2160,
            std::wstring_view(argv[2])==L"models",std::wstring_view(argv[2])==L"xess-reference");
        CoUninitialize();return result;
    }
    const bool baseline=argc>2&&std::wstring_view(argv[2])==L"baseline";
    source::MediaFileSource media;const AVFrame* natural=nullptr;
    if(argc>3){
        source::SourceOpenDesc open;open.path=argv[3];open.preferHardwareDecode=false;
        if(!media.open(open)||!media.seek({12,1}))return 2;
        pipeline::FramePacket packet;
        if(media.read(packet,&natural)!=source::SourceReadStatus::Frame||!natural)return 2;
    }
    const std::filesystem::path directory=argv[1];std::filesystem::create_directories(directory);
    Logger::instance().openFile((directory/L"engine.log").wstring());
    gfx::D3D12DeviceContext ctx;gfx::CommandSlotRing ring;Status status;
    gfx::DeviceContextDesc device;
    if(!ctx.initialize(device,status)||!ring.initialize(ctx.device(),ctx.directQueue(),ctx.fence(),ctx.fenceEvent(),4,status))return 2;
    bool ok=true;
    for(unsigned quality:{0u,4u,5u})for(bool still:{false,true})for(bool exportJob:{false,true}){
        engine::EnhancementSettings settings;settings.nr=false;settings.sr=true;settings.multiplier=1;
        settings.videoSrQuality=quality;settings.srTarget=pipeline::SrTarget::Qhd;
        engine::StageRequest request;request.width=2560;request.height=1440;request.sr=true;request.stillImage=still;request.exportJob=exportJob;
        pipeline::EnhanceGraphDesc desc;engine::describeStages(request,settings,desc);
        const bool expected=!baseline&&quality==4&&!still;
        const bool passed=desc.enableSr==expected;ok=passed&&ok;
        std::cout<<"SR_POLICY quality="<<quality<<" stillImage="<<still<<" exportJob="<<exportJob<<" nativeActive="<<desc.enableSr<<" passed="<<passed<<std::endl;
    }
    auto render=[&](unsigned quality,bool native,bool color,bool enabled,sink::RgbaImage& image){
        engine::EnhancementSettings settings;settings.nr=false;settings.sr=enabled;settings.multiplier=1;
        settings.videoSrQuality=quality;settings.srTarget=natural?pipeline::SrTarget::Uhd4K:pipeline::SrTarget::Qhd;
        settings.color.enabled=color;settings.color.exposure=color?1.0f:0.0f;
        settings.srMotion=quality==engine::kVideoSrFsr?engine::MotionSource::OpticalFlow:engine::MotionSource::Zero;
        engine::StageRequest request;request.sr=enabled;
        request.width=natural?(native?unsigned(natural->width):unsigned(natural->width)/2):(native?2560:1280);
        request.height=natural?(native?unsigned(natural->height):unsigned(natural->height)/2):(native?1440:720);
        pipeline::EnhanceGraphDesc desc;engine::describeStages(request,settings,desc);
        desc.rgbInput=true;desc.runtimeAbsPath=runtime::localRuntimeDirectory().wstring();
        pipeline::EnhanceGraph graph(ctx,ring);
        if(!graph.initialize(desc)||!graph.createViews())return false;
        AVFrame* frame=av_frame_alloc();frame->format=AV_PIX_FMT_RGBA;frame->width=request.width;frame->height=request.height;
        if(av_frame_get_buffer(frame,32)<0){av_frame_free(&frame);return false;}
        if(natural){
            auto* scaler=sws_getContext(natural->width,natural->height,AVPixelFormat(natural->format),frame->width,frame->height,AV_PIX_FMT_RGBA,SWS_LANCZOS,nullptr,nullptr,nullptr);
            if(!scaler){av_frame_free(&frame);return false;}
            const int rows=sws_scale(scaler,natural->data,natural->linesize,0,natural->height,frame->data,frame->linesize);sws_freeContext(scaler);
            if(rows!=frame->height){av_frame_free(&frame);return false;}
            frame->color_range=AVCOL_RANGE_JPEG;frame->color_primaries=natural->color_primaries;frame->color_trc=natural->color_trc;frame->colorspace=AVCOL_SPC_RGB;
        }else for(unsigned y=0;y<request.height;++y)for(unsigned x=0;x<request.width;++x){
            auto* p=frame->data[0]+size_t(y)*frame->linesize[0]+x*4;
            const auto texture=((x/3+y/3)%2)*18;
            p[0]=uint8_t(25+(x*105/request.width)+texture);p[1]=uint8_t(25+(y*105/request.height)+texture);
            p[2]=uint8_t(45+((x/32+y/32)%3)*20+texture);p[3]=255;
        }
        pipeline::EnhanceGraph::FrameOutputs out;bool passed=true;uint64_t first=0;
        for(unsigned i=0;i<3&&passed;++i){
            out={};passed=graph.process(frame,i*33.333333,i==0,out,i+1)&&ring.waitIdle();
            if(i==0)first=graph.metrics().srEvaluateCount;
        }
        if(passed)passed=sink::readRgba8(ctx,ring,graph.videoFrameResource(out.videoSlot),image);
        const bool expectedActive=enabled&&(!native||(!baseline&&quality>=1&&quality<=4));
        const uint64_t expectedEvaluations=expectedActive?(quality==engine::kVideoSrFsr&&baseline?2:3):0;
        passed=passed&&graph.srEnabled()==expectedActive&&graph.metrics().srEvaluateCount==expectedEvaluations;
        if(enabled&&quality==engine::kVideoSrFsr)passed=passed&&first==(baseline?0u:1u);
        const auto name=std::to_string(quality)+(native?"-native":"-upscale")+(color?"-color":"")+(enabled?"-on":"-off");
        if(passed)passed=sink::saveImage((directory/(name+".png")).wstring(),image,false);
        std::cout<<"SR_CASE name="<<name<<" active="<<graph.srEnabled()<<" firstEvaluations="<<first<<" evaluations="<<graph.metrics().srEvaluateCount<<" width="<<image.width<<" height="<<image.height<<" passed="<<passed<<std::endl;
        out={};ring.drainQueue();graph.shutdown();av_frame_free(&frame);return passed;
    };
    auto difference=[](const sink::RgbaImage& a,const sink::RgbaImage& b){
        uint64_t changed=0,error=0;
        if(!a.width||!a.height||a.width!=b.width||a.height!=b.height||a.pixels.size()!=b.pixels.size())return std::pair<uint64_t,double>{0,-1};
        for(size_t i=0;i<a.pixels.size();++i)if(i%4!=3){const auto d=std::abs(int(a.pixels[i])-int(b.pixels[i]));changed+=d!=0;error+=d;}
        return std::pair<uint64_t,double>{changed,double(error)/(a.width*a.height*3)};
    };
    auto mean=[](const sink::RgbaImage& a){if(!a.width||!a.height)return -1.0;double v=0;for(size_t i=0;i<a.pixels.size();++i)if(i%4!=3)v+=a.pixels[i];return v/(a.width*a.height*3);};
    sink::RgbaImage nativeOff,nativeOn;
    ok=render(4,true,false,false,nativeOff)&&ok;ok=render(4,true,false,true,nativeOn)&&ok;
    auto [changed,mae]=difference(nativeOff,nativeOn);
    const bool nativePass=baseline?changed==0:changed>1000;
    std::cout<<"SR_NATIVE_CHANGED channels="<<changed<<" mae8="<<mae<<" passed="<<nativePass<<std::endl;ok=ok&&nativePass;
    sink::RgbaImage low,high,colored;
    ok=render(1,false,false,true,low)&&ok;ok=render(4,false,false,true,high)&&ok;ok=render(4,false,true,true,colored)&&ok;
    const bool colorPass=mean(colored)>mean(high)+10;
    auto [qualityChanged,qualityMae]=difference(low,high);
    std::cout<<"SR_PRECOLOR baseMean="<<mean(high)<<" coloredMean="<<mean(colored)<<" passed="<<colorPass<<std::endl;
    std::cout<<"SR_QUALITY_CHANGED channels="<<qualityChanged<<" mae8="<<qualityMae<<" passed="<<(qualityChanged>100)<<std::endl;
    ok=ok&&colorPass&&qualityChanged>100;
    sink::RgbaImage dlss,fsr;
    ok=render(0,false,false,true,dlss)&&ok;ok=render(5,false,false,true,fsr)&&ok;
    media.close();ring.shutdown();ctx.shutdown();CoUninitialize();std::cout<<"SR_RESULT baseline="<<baseline<<" natural="<<(natural!=nullptr)<<" passed="<<ok<<std::endl;return ok?0:1;
}
