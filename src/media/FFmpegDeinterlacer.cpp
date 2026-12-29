#include "veyra/media/FFmpegDeinterlacer.h"
#include "veyra/media/D3D12Bwdif.h"
#include "veyra/media/FFmpegVideoDecoder.h"
#include "veyra/Log.h"
#include <windows.h>
#include <filesystem>
#include <format>
#include <algorithm>
#include <deque>
extern "C" {
#include <libavutil/frame.h>
#include <libavutil/error.h>
}
#if defined(VEYRA_ENABLE_DEINTERLACE)
#define VEYRA_HAS_AVFILTER_HEADERS 1
#include <d3d12video.h>
#include <wrl/client.h>
extern "C" {
#include <libavfilter/avfilter.h>
#include <libavfilter/buffersrc.h>
#include <libavfilter/buffersink.h>
#include <libavutil/hwcontext.h>
#include <libavutil/hwcontext_d3d12va.h>
}
#endif

namespace veyra::media {
#ifdef VEYRA_HAS_AVFILTER_HEADERS
namespace {
struct FilterApi {
#define FILTER_API(name) decltype(&::name) name=nullptr
    FILTER_API(avfilter_graph_alloc);FILTER_API(avfilter_graph_free);
    FILTER_API(avfilter_get_by_name);FILTER_API(avfilter_graph_create_filter);
    FILTER_API(avfilter_graph_alloc_filter);FILTER_API(avfilter_init_str);
    FILTER_API(avfilter_link);FILTER_API(avfilter_graph_config);
    FILTER_API(av_buffersrc_add_frame_flags);FILTER_API(av_buffersink_get_frame);
    FILTER_API(av_buffersink_get_time_base);FILTER_API(av_buffersrc_parameters_alloc);
    FILTER_API(av_buffersrc_parameters_set);
#undef FILTER_API
    bool ready=false;
    FilterApi(){
        wchar_t executable[32768]{};
        if(!GetModuleFileNameW(nullptr,executable,32768))return;
        const auto path=std::filesystem::path(executable).parent_path()/L"avfilter-12.dll";
        auto module=LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
        if(!module){log::warn("deinterlace",std::format("optional avfilter module unavailable Win32={}",GetLastError()));return;}
#define FILTER_API(name) name=reinterpret_cast<decltype(name)>(GetProcAddress(module,#name));if(!name)return
        FILTER_API(avfilter_graph_alloc);FILTER_API(avfilter_graph_free);
        FILTER_API(avfilter_get_by_name);FILTER_API(avfilter_graph_create_filter);
        FILTER_API(avfilter_graph_alloc_filter);FILTER_API(avfilter_init_str);
        FILTER_API(avfilter_link);FILTER_API(avfilter_graph_config);
        FILTER_API(av_buffersrc_add_frame_flags);FILTER_API(av_buffersink_get_frame);
        FILTER_API(av_buffersink_get_time_base);FILTER_API(av_buffersrc_parameters_alloc);
        FILTER_API(av_buffersrc_parameters_set);
#undef FILTER_API
        ready=true; // Module intentionally retained while filters can exist.
    }
};
FilterApi& api(){static FilterApi value;return value;}

bool resolveDxgiColorSpace(const AVFrame& frame, DXGI_FORMAT format, DXGI_COLOR_SPACE_TYPE& out)
{
    const bool is10Bit = (format == DXGI_FORMAT_P010);
    const bool fullRange = (frame.color_range == AVCOL_RANGE_JPEG);
    switch (frame.colorspace) {
    case AVCOL_SPC_SMPTE170M:
    case AVCOL_SPC_BT470BG:
        out = fullRange
            ? DXGI_COLOR_SPACE_YCBCR_FULL_G22_LEFT_P601
            : DXGI_COLOR_SPACE_YCBCR_STUDIO_G22_LEFT_P601;
        return true;
    case AVCOL_SPC_BT709:
    case AVCOL_SPC_UNSPECIFIED:
        out = fullRange
            ? DXGI_COLOR_SPACE_YCBCR_FULL_G22_LEFT_P709
            : DXGI_COLOR_SPACE_YCBCR_STUDIO_G22_LEFT_P709;
        return true;
    case AVCOL_SPC_BT2020_NCL:
    case AVCOL_SPC_BT2020_CL:
        if (is10Bit && frame.color_trc == AVCOL_TRC_SMPTE2084) {
            out = DXGI_COLOR_SPACE_YCBCR_STUDIO_G2084_LEFT_P2020;
            return true;
        }
        if (is10Bit && frame.color_trc == AVCOL_TRC_ARIB_STD_B67) {
            out = fullRange
                ? DXGI_COLOR_SPACE_YCBCR_FULL_GHLG_TOPLEFT_P2020
                : DXGI_COLOR_SPACE_YCBCR_STUDIO_GHLG_TOPLEFT_P2020;
            return true;
        }
        out = fullRange
            ? DXGI_COLOR_SPACE_YCBCR_FULL_G22_LEFT_P2020
            : DXGI_COLOR_SPACE_YCBCR_STUDIO_G22_LEFT_P2020;
        return true;
    default:
        return false;
    }
}

bool supportsEdgeExtension(const AVFrame& frame, const HardwareSurfaceView& surface, int fpsNum, int fpsDen, std::optional<bool> topFieldFirst)
{
    if (!surface.texture || !surface.edgeExtendedHeight || frame.width <= 0 || frame.height <= 0 ||
        surface.edgeExtendedHeight <= UINT(frame.height) ||
        surface.edgeExtendedHeight > surface.textureHeight) {
        return false;
    }
    const DXGI_FORMAT dxgiFormat = surface.texture->GetDesc().Format;
    if (dxgiFormat != DXGI_FORMAT_NV12 && dxgiFormat != DXGI_FORMAT_P010) {
        return false;
    }
    DXGI_COLOR_SPACE_TYPE colorSpace = DXGI_COLOR_SPACE_YCBCR_STUDIO_G22_LEFT_P709;
    if (!resolveDxgiColorSpace(frame, dxgiFormat, colorSpace)) {
        return false;
    }
    Microsoft::WRL::ComPtr<ID3D12VideoDevice> device;
    if (FAILED(surface.texture->GetDevice(IID_PPV_ARGS(&device)))) return false;

    // Match the FFmpeg filter's D3D12 video processor feature query at field rate.
    // Require its preferred method at both sizes so the extension preserves it.
    D3D12_FEATURE_DATA_VIDEO_PROCESS_SUPPORT support{};
    const D3D12_VIDEO_FORMAT format{dxgiFormat, colorSpace};
    support.InputSample = {UINT(frame.width), UINT(frame.height), format};
    support.InputFieldType = topFieldFirst.value_or((frame.flags & AV_FRAME_FLAG_TOP_FIELD_FIRST) != 0)
        ? D3D12_VIDEO_FIELD_TYPE_INTERLACED_TOP_FIELD_FIRST : D3D12_VIDEO_FIELD_TYPE_INTERLACED_BOTTOM_FIELD_FIRST;
    support.InputFrameRate = {UINT(std::max(1, fpsNum)), UINT(std::max(1, fpsDen))};
    support.OutputFormat = format;
    support.OutputFrameRate = {support.InputFrameRate.Numerator * 2, support.InputFrameRate.Denominator};
    for (const UINT height : {UINT(frame.height), surface.edgeExtendedHeight}) {
        support.InputSample.Height = height;
        support.SupportFlags = D3D12_VIDEO_PROCESS_SUPPORT_FLAG_NONE;
        support.DeinterlaceSupport = D3D12_VIDEO_PROCESS_DEINTERLACE_FLAG_NONE;
        if (FAILED(device->CheckFeatureSupport(D3D12_FEATURE_VIDEO_PROCESS_SUPPORT, &support, sizeof(support))) ||
            !(support.SupportFlags & D3D12_VIDEO_PROCESS_SUPPORT_FLAG_SUPPORTED) ||
            !(support.DeinterlaceSupport & D3D12_VIDEO_PROCESS_DEINTERLACE_FLAG_CUSTOM)) {
            return false;
        }
    }
    return true;
}
}
#endif
struct FFmpegDeinterlacer::Impl {
    std::string path;
    int num=0,den=0;
#ifdef VEYRA_HAS_AVFILTER_HEADERS
    AVFilterGraph* graph=nullptr;AVFilterContext* source=nullptr;AVFilterContext* sink=nullptr;
    AVFrame* output=nullptr;AVBufferRef* bridgeFrames=nullptr;
    struct Clock {int64_t pts,duration;unsigned field=0,fields=1;};
    std::deque<Clock> clocks;
    AVRational inputTimeBase{},inputRate{};
    int64_t previousPicturePts=AV_NOPTS_VALUE;
    int64_t observedPictureTicks=0;
    int visibleHeight=0, extendedHeight=0;
    AVFrame* lastInput=nullptr;
    bool discardWarmup=false, draining=false;
    std::unique_ptr<D3D12Bwdif> gpuBwdif;   // replaces the filter graph
    std::shared_ptr<D3D12ChromaRows> chromaRows;   // outlives it: a seek does not change the stream
    AVFrame* input(const AVFrame* frame,const HardwareSurfaceView* surface,std::optional<bool> topFieldFirst){
        if(!frame)return nullptr;
        auto* copy=av_frame_clone(frame);
        if(copy&&copy->pts==AV_NOPTS_VALUE)copy->pts=copy->best_effort_timestamp!=AV_NOPTS_VALUE?copy->best_effort_timestamp:copy->pkt_dts;
        if(copy&&topFieldFirst)copy->flags=*topFieldFirst?copy->flags|AV_FRAME_FLAG_TOP_FIELD_FIRST:copy->flags&~AV_FRAME_FLAG_TOP_FIELD_FIRST;
        if(!copy||frame->format!=AV_PIX_FMT_D3D11)return copy;
        if(!surface||!surface->texture||!surface->waitFence){av_frame_free(&copy);return nullptr;}
        if (extendedHeight) copy->height=extendedHeight;
        if(!bridgeFrames){
            auto* device=av_hwdevice_ctx_alloc(AV_HWDEVICE_TYPE_D3D12VA);
            if(!device){av_frame_free(&copy);return nullptr;}
            auto* context=reinterpret_cast<AVHWDeviceContext*>(device->data);
            auto* hardware=reinterpret_cast<AVD3D12VADeviceContext*>(context->hwctx);
            if(FAILED(surface->texture->GetDevice(IID_PPV_ARGS(&hardware->device)))||av_hwdevice_ctx_init(device)<0){
                av_buffer_unref(&device);av_frame_free(&copy);return nullptr;
            }
            bridgeFrames=av_hwframe_ctx_alloc(device);av_buffer_unref(&device);
            if(!bridgeFrames){av_frame_free(&copy);return nullptr;}
            auto* frames=reinterpret_cast<AVHWFramesContext*>(bridgeFrames->data);
            frames->format=AV_PIX_FMT_D3D12;
            frames->sw_format=surface->texture->GetDesc().Format==DXGI_FORMAT_P010?AV_PIX_FMT_P010:AV_PIX_FMT_NV12;
            frames->width=surface->textureWidth;frames->height=surface->textureHeight;
            if(av_hwframe_ctx_init(bridgeFrames)<0){av_buffer_unref(&bridgeFrames);av_frame_free(&copy);return nullptr;}
        }
        auto* descriptor=static_cast<AVD3D12VAFrame*>(av_mallocz(sizeof(AVD3D12VAFrame)));
        if(!descriptor){av_frame_free(&copy);return nullptr;}
        descriptor->texture=surface->texture;descriptor->texture->AddRef();
        descriptor->subresource_index=int(surface->subresourceIndex);
        descriptor->sync_ctx.fence=surface->waitFence;surface->waitFence->AddRef();
        descriptor->sync_ctx.fence_value=surface->waitValue;
        auto* reference=av_buffer_create(reinterpret_cast<uint8_t*>(descriptor),sizeof(*descriptor),
            [](void*,uint8_t* data){auto* d=reinterpret_cast<AVD3D12VAFrame*>(data);d->texture->Release();d->sync_ctx.fence->Release();av_free(d);},nullptr,0);
        if(!reference){descriptor->texture->Release();descriptor->sync_ctx.fence->Release();av_free(descriptor);av_frame_free(&copy);return nullptr;}
        // Keep the original D3D11 pool reference in buf[0]. This extra buffer
        // owns only the imported descriptor, texture and interop fence.
        int slot=0;while(slot<AV_NUM_DATA_POINTERS&&copy->buf[slot])++slot;
        if(slot==AV_NUM_DATA_POINTERS){av_buffer_unref(&reference);av_frame_free(&copy);return nullptr;}
        copy->buf[slot]=reference;copy->data[0]=reference->data;copy->data[1]=nullptr;copy->format=AV_PIX_FMT_D3D12;
        av_buffer_unref(&copy->hw_frames_ctx);copy->hw_frames_ctx=av_buffer_ref(bridgeFrames);
        return copy;
    }
#endif
};
bool FFmpegDeinterlacer::available(){
#ifdef VEYRA_HAS_AVFILTER_HEADERS
    auto& filters=api();return filters.ready&&filters.avfilter_get_by_name("deinterlace_d3d12")&&filters.avfilter_get_by_name("bwdif");
#else
    return false;
#endif
}
FFmpegDeinterlacer::FFmpegDeinterlacer():impl_(std::make_unique<Impl>()){}
FFmpegDeinterlacer::~FFmpegDeinterlacer(){close();}
bool FFmpegDeinterlacer::open(const AVFrame* frame,const HardwareSurfaceView* surface,int num,int den,int fpsNum,int fpsDen,std::optional<bool> topFieldFirst,GpuDeinterlace gpu){
    close();
#ifdef VEYRA_HAS_AVFILTER_HEADERS
    auto& a=api();auto& i=*impl_;
    if(!a.ready||!frame||num<=0||den<=0)return false;
    const auto opened=[&]{
        i.inputTimeBase={num,den};i.inputRate={fpsNum,fpsDen};
        const bool flagged=(frame->flags&AV_FRAME_FLAG_TOP_FIELD_FIRST)!=0;
        log::info("deinterlace",std::format("method={} fieldRate=true inputFps={}/{} outputTimeBase={}/{} topFieldFirst={} gpuPixelReadbacks=0",
            i.path,fpsNum,fpsDen,i.num,i.den,flagged==topFieldFirst.value_or(flagged)?(flagged?"flag":"no"):flagged?"forced-no":"forced"));
        return true;
    };
    if(gpu!=GpuDeinterlace::Driver&&(frame->format==AV_PIX_FMT_D3D11||frame->format==AV_PIX_FMT_D3D12)){
        auto* first=i.input(frame,surface,topFieldFirst);
        i.output=av_frame_alloc();
        i.gpuBwdif=std::make_unique<D3D12Bwdif>();
        bool motion=gpu==GpuDeinterlace::Motion;
        bool ready=first&&i.output&&i.gpuBwdif->open(first,motion,&i.chromaRows);
        if(!ready&&motion&&first&&i.output){
            log::warn("deinterlace","motion-following deinterlacing is not available for this video; using GPU BWDIF");
            motion=false;
            ready=i.gpuBwdif->open(first,false,&i.chromaRows);
        }
        av_frame_free(&first);
        if(ready){
            av_reduce(&i.num,&i.den,num,int64_t(den)*2,INT_MAX);   // one picture per field
            i.path=motion?"d3d12-motion":"d3d12-bwdif";
            return opened();
        }
        log::warn("deinterlace","GPU BWDIF is not available for this video; using the driver's method");
        close();
    }
    if (frame->format==AV_PIX_FMT_D3D11 && surface && supportsEdgeExtension(*frame,*surface,fpsNum,fpsDen,topFieldFirst)) {
        i.visibleHeight=frame->height;
        i.extendedHeight=int(surface->edgeExtendedHeight);
        // The NVIDIA NV12 custom processor returns A0,A0,A1,B0,B1,...
        // Keep the input clocks intact and remove its one-field warmup.
        i.discardWarmup=true;
    }
    auto* input=i.input(frame,surface,topFieldFirst);if(!input)return false;
    i.graph=a.avfilter_graph_alloc();
    if(!i.graph){av_frame_free(&input);return false;}
    const auto sar=input->sample_aspect_ratio.num>0&&input->sample_aspect_ratio.den>0?input->sample_aspect_ratio:AVRational{1,1};
    i.source=a.avfilter_graph_alloc_filter(i.graph,a.avfilter_get_by_name("buffer"),"in");
    int result=i.source?0:AVERROR(ENOMEM);
    if(result>=0){
        auto* parameters=a.av_buffersrc_parameters_alloc();
        if(!parameters)result=AVERROR(ENOMEM);
        else{
            parameters->format=input->format;parameters->width=input->width;parameters->height=input->height;
            parameters->time_base={num,den};parameters->sample_aspect_ratio=sar;parameters->frame_rate={std::max(1,fpsNum),std::max(1,fpsDen)};
            if(input->hw_frames_ctx)parameters->hw_frames_ctx=av_buffer_ref(input->hw_frames_ctx);
            parameters->color_space=input->colorspace;parameters->color_range=input->color_range;
            result=a.av_buffersrc_parameters_set(i.source,parameters);av_buffer_unref(&parameters->hw_frames_ctx);av_free(parameters);
        }
    }
    if(result>=0)result=a.avfilter_init_str(i.source,nullptr);
    const bool hardware=input->format==AV_PIX_FMT_D3D12;
    const char* name=hardware?"deinterlace_d3d12":"bwdif";
    const char* options=hardware?"method=default:mode=field:deint=interlaced":"mode=send_field:parity=auto:deint=interlaced";
    AVFilterContext* filter=nullptr;
    if(result>=0)result=a.avfilter_graph_create_filter(&filter,a.avfilter_get_by_name(name),"deinterlace",options,nullptr,i.graph);
    if(result>=0)result=a.avfilter_graph_create_filter(&i.sink,a.avfilter_get_by_name("buffersink"),"out",nullptr,nullptr,i.graph);
    if(result>=0)result=a.avfilter_link(i.source,0,filter,0);
    if(result>=0)result=a.avfilter_link(filter,0,i.sink,0);
    if(result>=0)result=a.avfilter_graph_config(i.graph,nullptr);
    av_frame_free(&input);
    if(result<0){log::error("deinterlace",std::format("filter configuration failed method={} code={}",name,result));close();return false;}
    i.output=av_frame_alloc();if(!i.output){close();return false;}
    const auto tb=a.av_buffersink_get_time_base(i.sink);i.num=tb.num;i.den=tb.den;i.path=hardware?"d3d12-video-processor":"bwdif-software";
    if (i.extendedHeight) {
        log::info("deinterlace",std::format("replicating bottom edge for NVIDIA NV12 video processing: {} to {} rows",
            i.visibleHeight,i.extendedHeight));
    }
    return opened();
#else
    return false;
#endif
}
int FFmpegDeinterlacer::push(const AVFrame* frame,const HardwareSurfaceView* surface,std::optional<bool> topFieldFirst){
#ifdef VEYRA_HAS_AVFILTER_HEADERS
    auto& i=*impl_;if(!i.source&&!i.gpuBwdif)return AVERROR(EINVAL);
    if (frame && i.extendedHeight && (!surface || surface->edgeExtendedHeight!=uint32_t(i.extendedHeight))) {
        return AVERROR_INVALIDDATA;
    }
    auto* input=i.input(frame,surface,topFieldFirst);if(frame&&!input)return AVERROR(ENOMEM);
    if(input&&i.clocks.size()>=32){av_frame_free(&input);return AVERROR(ENOBUFS);}
    Impl::Clock clock{};
    if(input){
        clock.pts=input->pts;clock.duration=input->duration;clock.fields=(input->flags&AV_FRAME_FLAG_INTERLACED)?2:1;
        if(clock.duration<=0&&i.inputRate.num>0&&i.inputRate.den>0)
            clock.duration=av_rescale_q(1,av_inv_q(i.inputRate),i.inputTimeBase);
    }
    if(!input && i.lastInput){
        // Push the final surface once more to release the delayed second
        // field. The extra input has no clock and never reaches the player.
        const int flush=api().av_buffersrc_add_frame_flags(i.source,i.lastInput,AV_BUFFERSRC_FLAG_KEEP_REF);
        av_frame_free(&i.lastInput);
        if(flush<0)return flush;
        i.draining=true;
    }
    const int result=i.gpuBwdif?i.gpuBwdif->push(input):api().av_buffersrc_add_frame_flags(i.source,input,AV_BUFFERSRC_FLAG_KEEP_REF);
    if(result<0)i.chromaRows.reset();   // its commands may not have run, so the next open must not go on with it
    if(result>=0&&input){
        i.clocks.push_back(clock);
        if(i.extendedHeight){
            av_frame_free(&i.lastInput);
            i.lastInput=input;
            input=nullptr;
        }
    }
    av_frame_free(&input);return result;
#else
    return AVERROR(ENOSYS);
#endif
}
int FFmpegDeinterlacer::receive(const AVFrame** frame){
    *frame=nullptr;
#ifdef VEYRA_HAS_AVFILTER_HEADERS
    auto& i=*impl_;if(!i.output)return AVERROR(EINVAL);
    av_frame_unref(i.output);
    if(i.draining&&i.clocks.empty())return AVERROR_EOF;
    int result=i.gpuBwdif?i.gpuBwdif->receive(i.output):api().av_buffersink_get_frame(i.sink,i.output);
    if(result>=0&&i.discardWarmup){
        i.discardWarmup=false;
        av_frame_unref(i.output);
        result=api().av_buffersink_get_frame(i.sink,i.output);
    }
    if(result>=0){
        if(i.clocks.empty())return AVERROR_INVALIDDATA;
        // Preserve the original display extent for both filtered and pass-through pictures.
        if (i.visibleHeight) i.output->height=i.visibleHeight;
        auto& clock=i.clocks.front();const AVRational outputBase{i.num,i.den};
        if(clock.field==0&&clock.pts!=AV_NOPTS_VALUE){
            // A container can label each interlaced picture with one field's
            // duration. Adjacent decoded picture PTS determine the real spacing.
            const int64_t next=i.clocks.size()>1?i.clocks[1].pts:AV_NOPTS_VALUE;
            const auto delta=[&](int64_t a,int64_t b)->int64_t{
                if(a==AV_NOPTS_VALUE||b==AV_NOPTS_VALUE||b<=a)return 0;
                const long double ticks=static_cast<long double>(b)-a;
                const double seconds=double(ticks)*av_q2d(i.inputTimeBase);
                return seconds>=1.0/240.0&&seconds<=0.25?int64_t(ticks):0;
            };
            const auto following=delta(clock.pts,next);
            const auto preceding=delta(i.previousPicturePts,clock.pts);
            i.previousPicturePts=clock.pts;
            if(const auto spacing=following?following:preceding;spacing>0&&clock.fields==2){
                clock.duration=spacing;
                if(!i.observedPictureTicks)i.observedPictureTicks=spacing;
            }
        }
        if(clock.pts!=AV_NOPTS_VALUE){
            i.output->pts=av_rescale_q(clock.pts,i.inputTimeBase,outputBase);
            const int64_t duration=clock.duration>0?av_rescale_q(clock.duration,i.inputTimeBase,outputBase)/clock.fields:0;
            if(clock.field&&duration>0)i.output->pts+=duration*clock.field;
            i.output->duration=duration;
        }
        if(++clock.field==clock.fields)i.clocks.pop_front();
        *frame=i.output;
    }
    if(result==AVERROR_EOF&&!i.clocks.empty())return AVERROR_INVALIDDATA;
    return result;
#else
    return AVERROR(ENOSYS);
#endif
}
int FFmpegDeinterlacer::timeBaseNum()const{return impl_->num;}
int FFmpegDeinterlacer::timeBaseDen()const{return impl_->den;}
double FFmpegDeinterlacer::observedPictureRate()const{
#ifdef VEYRA_HAS_AVFILTER_HEADERS
    const auto& i=*impl_;
    if(i.observedPictureTicks>0)return 1.0/(double(i.observedPictureTicks)*av_q2d(i.inputTimeBase));
#endif
    return 0;
}
bool FFmpegDeinterlacer::active()const{
#ifdef VEYRA_HAS_AVFILTER_HEADERS
    return impl_->output!=nullptr;
#else
    return false;
#endif
}
bool FFmpegDeinterlacer::usesExtendedEdge() const {
#ifdef VEYRA_HAS_AVFILTER_HEADERS
    return impl_->extendedHeight != 0;
#else
    return false;
#endif
}
const std::string& FFmpegDeinterlacer::path()const{return impl_->path;}
void FFmpegDeinterlacer::close(bool streamEnds){
#ifdef VEYRA_HAS_AVFILTER_HEADERS
    auto& i=*impl_;av_frame_free(&i.output);i.gpuBwdif.reset();
    if(streamEnds)i.chromaRows.reset();
    av_frame_free(&i.lastInput);i.discardWarmup=i.draining=false;
    if(i.graph)api().avfilter_graph_free(&i.graph);
    av_buffer_unref(&i.bridgeFrames);i.source=i.sink=nullptr;
    i.clocks.clear();i.inputTimeBase={};i.inputRate={};
    i.previousPicturePts=AV_NOPTS_VALUE;i.observedPictureTicks=0;
    i.visibleHeight=i.extendedHeight=0;
#endif
    impl_->path.clear();impl_->num=impl_->den=0;
}
}
