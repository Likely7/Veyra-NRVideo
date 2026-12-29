#include "veyra/media/D3D12Bwdif.h"
#include "veyra/media/D3D12ChromaRows.h"
#include "veyra/media/D3D12MotionDeinterlace.h"
#include "veyra/Log.h"
#include "veyra/pipeline/GpuPassUtils.h"
#include "../gfx/FenceEventWait.h"
#include <array>
#include <deque>
#include <format>
#include <utility>
extern "C" {
#include <libavutil/error.h>
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
#include <libavutil/hwcontext_d3d12va.h>
}

namespace veyra::media {
namespace {
using Microsoft::WRL::ComPtr;
struct FrameFree{void operator()(AVFrame* frame)const{av_frame_free(&frame);}};
using FramePtr=std::unique_ptr<AVFrame,FrameFree>;
FramePtr cloned(const AVFrame* frame){return FramePtr(frame?av_frame_clone(frame):nullptr);}
const AVD3D12VAFrame* surfaceOf(const AVFrame* frame){return reinterpret_cast<const AVD3D12VAFrame*>(frame->data[0]);}

// The decoder hands over D3D11 surfaces through a ring of eight shared textures
// (FFmpegVideoDecoder::kInteropSlotCount) and does not wait for this queue. A job
// must be finished before a picture it reads is this many pictures old.
constexpr uint64_t kOldestInput=6;
constexpr unsigned kJobs=4;
constexpr unsigned kPlanes=2,kInputs=3,kFields=2;
constexpr unsigned kSrvs=kInputs+1;   // and where the colour lines sit
constexpr unsigned kSrvsPerJob=kPlanes*kSrvs,kUavsPerJob=kPlanes*kFields;
constexpr unsigned kDescriptorsPerJob=kSrvsPerJob+kUavsPerJob;
}
struct D3D12Bwdif::Impl {
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12Fence> fence;
    HANDLE fenceEvent=nullptr;
    uint64_t fenceValue=0;
    pipeline::ComputePass pass;
    pipeline::DescriptorStager stager;
    AVBufferRef* outputPool=nullptr;
    int width=0,height=0;
    DXGI_FORMAT format=DXGI_FORMAT_UNKNOWN;
    struct Job {
        ComPtr<ID3D12CommandAllocator> allocator;
        ComPtr<ID3D12GraphicsCommandList> list;
        uint64_t done=0,oldestInput=0;
        std::array<FramePtr,kInputs> inputs;
        void release(){for(auto& input:inputs)input.reset();}
    };
    std::array<Job,kJobs> jobs;
    unsigned nextJob=0;
    uint64_t arrivals=0;
    FramePtr previous,current,next;
    uint64_t previousId=0,currentId=0,nextId=0;   // the arrival each of them is
    std::unique_ptr<D3D12MotionDeinterlace> motion;
    std::shared_ptr<D3D12ChromaRows> chromaRows;
    bool startOfStream=true,ended=false;
    std::deque<FramePtr> outputs;

    ~Impl(){
        // The queue may still read the inputs and write pictures already handed out.
        if(fence)waitFor(fenceValue);
        outputs.clear();
        for(auto& job:jobs)job.release();
        av_buffer_unref(&outputPool);
        if(fenceEvent)CloseHandle(fenceEvent);
    }
    bool waitFor(uint64_t value){
        if(fence->GetCompletedValue()>=value)return true;
        return SUCCEEDED(fence->SetEventOnCompletion(value,fenceEvent))&&
            gfx::detail::waitForFenceEvent(device.Get(),fence.Get(),fenceEvent,value,5000)==WAIT_OBJECT_0;
    }
    // The inputs hold surfaces of the decoder's fixed pool. Give them back as soon
    // as the GPU is done: a mostly progressive stream may not start another job.
    bool releaseInputs(){
        for(auto& job:jobs){
            if(!job.inputs[0])continue;
            if(fence->GetCompletedValue()<job.done&&job.oldestInput+kOldestInput>arrivals)continue;
            if(!waitFor(job.done))return false;
            job.release();
        }
        return true;
    }
    bool createPool(const AVFrame* picture){
        const auto* inputContext=reinterpret_cast<const AVHWFramesContext*>(picture->hw_frames_ctx->data);
        outputPool=av_hwframe_ctx_alloc(inputContext->device_ref);
        if(!outputPool)return false;
        auto* frames=reinterpret_cast<AVHWFramesContext*>(outputPool->data);
        frames->format=AV_PIX_FMT_D3D12;
        frames->sw_format=format==DXGI_FORMAT_P010?AV_PIX_FMT_P010:AV_PIX_FMT_NV12;
        frames->width=width;frames->height=height;
        static_cast<AVD3D12VAFramesContext*>(frames->hwctx)->resource_flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        return av_hwframe_ctx_init(outputPool)>=0;
    }
    FramePtr newOutput(){
        FramePtr output(av_frame_alloc());
        if(!output||av_hwframe_get_buffer(outputPool,output.get(),0)<0||
                av_frame_copy_props(output.get(),current.get())<0)return {};
        output->flags&=~AV_FRAME_FLAG_INTERLACED;
        return output;
    }
    DXGI_FORMAT planeFormat(unsigned plane)const{
        if(format==DXGI_FORMAT_P010)return plane?DXGI_FORMAT_R16G16_UINT:DXGI_FORMAT_R16_UINT;
        return plane?DXGI_FORMAT_R8G8_UINT:DXGI_FORMAT_R8_UINT;
    }
    D3D12_GPU_DESCRIPTOR_HANDLE gpuHandle(unsigned slot)const{
        return {pass.heap->GetGPUDescriptorHandleForHeapStart().ptr+UINT64(slot)*pass.increment};
    }
    // Both fields of `current`. A field without a neighbour in time (the first one
    // of the stream, the last one) is interpolated from its own lines only.
    int filterCurrent(bool endOfStream){
        auto& job=jobs[nextJob];
        if(!waitFor(job.done))return AVERROR_EXTERNAL;
        const std::array<const AVFrame*,kInputs> pictures{previous.get(),current.get(),next.get()};
        for(unsigned n=0;n<kInputs;++n){
            job.inputs[n]=cloned(pictures[n]);
            if(!job.inputs[n])return AVERROR(ENOMEM);
        }
        job.oldestInput=arrivals>2?arrivals-2:0;
        std::array<FramePtr,kFields> fields{newOutput(),newOutput()};
        const auto spatialOnly=[&](unsigned field){return field==0?startOfStream&&!endOfStream:endOfStream;};
        const auto follows=[&](unsigned field){return motion&&!spatialOnly(field);};
        if(!fields[0]||!fields[1])return AVERROR(ENOMEM);
        if(FAILED(job.allocator->Reset())||FAILED(job.list->Reset(job.allocator.Get(),pass.pso.Get())))return AVERROR_EXTERNAL;

        const unsigned base=nextJob*kDescriptorsPerJob;
        for(unsigned plane=0;plane<kPlanes;++plane){
            for(unsigned n=0;n<kInputs;++n){
                const auto* surface=surfaceOf(pictures[n]);
                D3D12_SHADER_RESOURCE_VIEW_DESC view{};
                view.Format=planeFormat(plane);
                view.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
                view.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                view.Texture2DArray.MipLevels=1;
                view.Texture2DArray.FirstArraySlice=UINT(surface->subresource_index);
                view.Texture2DArray.ArraySize=1;
                view.Texture2DArray.PlaneSlice=plane;
                stager.stageSrv(surface->texture,&view,pass.heap.Get(),base+plane*kSrvs+n);
            }
            stager.stageSrv(chromaRows->verdict(),nullptr,pass.heap.Get(),base+plane*kSrvs+kInputs);
            for(unsigned field=0;field<kFields;++field){
                D3D12_UNORDERED_ACCESS_VIEW_DESC view{};
                view.Format=planeFormat(plane);
                view.ViewDimension=D3D12_UAV_DIMENSION_TEXTURE2D;
                // Colour takes one more step, to the usual rows.
                auto* target=plane?chromaRows->laid():surfaceOf(fields[field].get())->texture;
                if(follows(field))target=plane?motion->baseChroma():motion->baseLuma();
                device->CreateUnorderedAccessView(target,nullptr,&view,
                    {pass.heap->GetCPUDescriptorHandleForHeapStart().ptr+SIZE_T(base+kSrvsPerJob+field*kPlanes+plane)*pass.increment});
            }
        }
        // The inputs stay in COMMON: reading them in a shader promotes them implicitly.
        std::array<D3D12_RESOURCE_BARRIER,kFields> barriers{};
        for(unsigned field=0;field<kFields;++field){
            barriers[field].Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barriers[field].Transition={surfaceOf(fields[field].get())->texture,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_UNORDERED_ACCESS};
        }
        job.list->ResourceBarrier(kFields,barriers.data());
        const bool topFirst=(current->flags&AV_FRAME_FLAG_TOP_FIELD_FIRST)!=0;
        for(unsigned field=0;field<kFields;++field){
            const unsigned keptLines=(field==0)==topFirst?0u:1u;
            const auto* shown=surfaceOf(current.get());
            const unsigned slice=unsigned(shown->subresource_index);
            chromaRows->measure(job.list.Get(),{shown->texture,slice,0},{shown->texture,slice,1},keptLines);
            chromaRows->beginLaid(job.list.Get());
            if(follows(field))motion->beginBase(job.list.Get());
            for(unsigned plane=0;plane<kPlanes;++plane){
                struct {uint32_t width,height,keptLines,secondField,spatialOnly,sampleShift,sampleMax,chroma;} constants{};
                constants.width=uint32_t(plane?width/2:width);
                constants.height=uint32_t(plane?height/2:height);
                constants.keptLines=keptLines;
                constants.secondField=field;
                constants.spatialOnly=spatialOnly(field);
                constants.sampleShift=format==DXGI_FORMAT_P010?6u:0u;
                constants.sampleMax=format==DXGI_FORMAT_P010?1023u:255u;
                constants.chroma=plane;
                pass.bind(job.list.Get(),reinterpret_cast<const float*>(&constants),
                    gpuHandle(base+plane*kSrvs).ptr,gpuHandle(base+kSrvsPerJob+field*kPlanes+plane).ptr);
                job.list->Dispatch((constants.width+7)/8,(constants.height+7)/8,1);
            }
            if(follows(field)){
                const auto picture=[](const AVFrame* frame,uint64_t id){
                    const auto* surface=surfaceOf(frame);
                    return D3D12MotionDeinterlace::Picture{surface->texture,surface->texture,unsigned(surface->subresource_index),1,id};
                };
                motion->record(job.list.Get(),{picture(previous.get(),previousId),picture(current.get(),currentId),picture(next.get(),nextId),
                    keptLines,field!=0},{surfaceOf(fields[field].get())->texture,chromaRows->laid()},chromaRows->verdict());
            }
            chromaRows->place(job.list.Get(),{surfaceOf(fields[field].get())->texture,0,1});
        }
        for(auto& barrier:barriers)std::swap(barrier.Transition.StateBefore,barrier.Transition.StateAfter);
        job.list->ResourceBarrier(kFields,barriers.data());
        if(FAILED(job.list->Close()))return AVERROR_EXTERNAL;

        for(const auto* picture:pictures){
            const auto& ready=surfaceOf(picture)->sync_ctx;
            if(ready.fence&&FAILED(queue->Wait(ready.fence,ready.fence_value)))return AVERROR_EXTERNAL;
        }
        ID3D12CommandList* lists[]{job.list.Get()};
        queue->ExecuteCommandLists(1,lists);
        // Our own fence comes last: the destructor waits for it before the queue goes.
        bool signalled=true;
        for(auto& field:fields){
            auto& ready=reinterpret_cast<AVD3D12VAFrame*>(field->data[0])->sync_ctx;
            signalled=SUCCEEDED(queue->Signal(ready.fence,++ready.fence_value))&&signalled;
        }
        job.done=++fenceValue;
        if(FAILED(queue->Signal(fence.Get(),job.done))||!signalled)return AVERROR_EXTERNAL;
        for(auto& field:fields)outputs.push_back(std::move(field));
        nextJob=(nextJob+1)%kJobs;
        startOfStream=false;
        return 0;
    }
    // FFmpeg also passes an interlaced picture through when a progressive neighbour
    // has repeat_pict. Here every interlaced picture gives two, as the caller counts.
    int emitCurrent(bool endOfStream){
        if(current->flags&AV_FRAME_FLAG_INTERLACED)return filterCurrent(endOfStream);
        outputs.push_back(cloned(current.get()));
        return outputs.back()?0:AVERROR(ENOMEM);
    }
    bool matches(const AVFrame* picture)const{
        const auto* surface=picture->format==AV_PIX_FMT_D3D12?surfaceOf(picture):nullptr;
        if(!surface||!surface->texture||picture->width!=width||picture->height!=height)return false;
        const auto desc=surface->texture->GetDesc();
        return desc.Format==format&&desc.Width>=UINT64(width)&&desc.Height>=UINT(height);
    }
};
D3D12Bwdif::D3D12Bwdif()=default;
D3D12Bwdif::~D3D12Bwdif()=default;
bool D3D12Bwdif::open(const AVFrame* picture,bool followMotion,std::shared_ptr<D3D12ChromaRows>* chromaRows){
    impl_.reset();
    if(!picture||picture->format!=AV_PIX_FMT_D3D12||!picture->hw_frames_ctx||!surfaceOf(picture)||!surfaceOf(picture)->texture)return false;
    auto impl=std::make_unique<Impl>();
    auto& i=*impl;
    i.width=picture->width;i.height=picture->height;i.format=surfaceOf(picture)->texture->GetDesc().Format;
    // Same minimum as the software filter: four lines in the smaller plane.
    if((i.format!=DXGI_FORMAT_NV12&&i.format!=DXGI_FORMAT_P010)||i.width<6||i.height<8||(i.width&1)||(i.height&1)||!i.matches(picture))return false;
    D3D12_COMMAND_QUEUE_DESC queueDesc{};
    queueDesc.Type=D3D12_COMMAND_LIST_TYPE_COMPUTE;
    std::vector<uint8_t> shader;
    D3D12_FEATURE_DATA_FORMAT_SUPPORT support{i.format};
    if(FAILED(surfaceOf(picture)->texture->GetDevice(IID_PPV_ARGS(&i.device)))||
            FAILED(i.device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT,&support,sizeof(support)))){
        log::error("deinterlace","D3D12 BWDIF has no device");
        return false;
    }
    // Not every device writes NV12/P010 from a shader. Find out now, while the
    // caller can still choose another method.
    if(!(support.Support1&D3D12_FORMAT_SUPPORT1_TYPED_UNORDERED_ACCESS_VIEW)){
        log::error("deinterlace",std::format("no shader-writable output format={}",int(i.format)));
        return false;
    }
    if(FAILED(i.device->CreateCommandQueue(&queueDesc,IID_PPV_ARGS(&i.queue)))||
            FAILED(i.device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&i.fence)))||
            !(i.fenceEvent=CreateEventW(nullptr,FALSE,FALSE,nullptr))||
            !pipeline::loadShaderBytes("DeinterlaceBwdif.dxil",shader)||
            !i.pass.create(i.device.Get(),shader,kJobs*kDescriptorsPerJob,kSrvs,1)||
            !i.stager.initialize(i.device.Get(),kSrvsPerJob)||!i.createPool(picture)){
        log::error("deinterlace","D3D12 BWDIF setup failed");
        return false;
    }
    for(auto& job:i.jobs){
        if(FAILED(i.device->CreateCommandAllocator(queueDesc.Type,IID_PPV_ARGS(&job.allocator)))||
                FAILED(i.device->CreateCommandList(0,queueDesc.Type,job.allocator.Get(),nullptr,IID_PPV_ARGS(&job.list)))||
                FAILED(job.list->Close())){
            log::error("deinterlace","D3D12 BWDIF command lists failed");
            return false;
        }
    }
    FramePtr probe(av_frame_alloc());
    if(!probe||av_hwframe_get_buffer(i.outputPool,probe.get(),0)<0){
        log::error("deinterlace",std::format("output texture failed format={}",int(i.format)));
        return false;
    }
    if(chromaRows)i.chromaRows=*chromaRows;
    if(!i.chromaRows||!i.chromaRows->opened(i.device.Get(),unsigned(i.width),unsigned(i.height),i.format==DXGI_FORMAT_P010,kJobs*kFields)){
        i.chromaRows=std::make_shared<D3D12ChromaRows>();
        if(!i.chromaRows->open(i.device.Get(),unsigned(i.width),unsigned(i.height),i.format==DXGI_FORMAT_P010,kJobs*kFields))return false;
        if(chromaRows)*chromaRows=i.chromaRows;
    }
    if(followMotion){
        i.motion=std::make_unique<D3D12MotionDeinterlace>();
        if(!i.motion->open(i.device.Get(),unsigned(i.width),unsigned(i.height),i.format==DXGI_FORMAT_P010,kJobs*kFields))return false;
    }
    impl_=std::move(impl);
    return true;
}
int D3D12Bwdif::push(const AVFrame* picture){
    if(!impl_)return AVERROR(EINVAL);
    auto& i=*impl_;
    if(i.ended)return AVERROR_EOF;
    if(!picture){
        i.ended=true;
        if(!i.next)return 0;
        // The last picture is its own neighbour.
        i.previous=std::move(i.current);
        i.current=std::move(i.next);
        i.previousId=i.currentId;i.currentId=i.nextId;
        i.next=cloned(i.current.get());
        return i.next?i.emitCurrent(true):AVERROR(ENOMEM);
    }
    if(!i.matches(picture))return AVERROR_INVALIDDATA;
    ++i.arrivals;
    if(!i.releaseInputs())return AVERROR_EXTERNAL;
    auto arrived=cloned(picture);
    if(!arrived)return AVERROR(ENOMEM);
    if(!i.next){
        // The first picture is its own neighbour, and waits for the second one.
        i.current=cloned(picture);
        i.next=std::move(arrived);
        i.currentId=i.nextId=i.arrivals;
        return i.current?0:AVERROR(ENOMEM);
    }
    i.previous=std::move(i.current);
    i.current=std::move(i.next);
    i.next=std::move(arrived);
    i.previousId=i.currentId;i.currentId=i.nextId;i.nextId=i.arrivals;
    return i.emitCurrent(false);
}
int D3D12Bwdif::receive(AVFrame* output){
    if(!impl_)return AVERROR(EINVAL);
    auto& i=*impl_;
    if(i.outputs.empty())return i.ended?AVERROR_EOF:AVERROR(EAGAIN);
    av_frame_move_ref(output,i.outputs.front().get());
    i.outputs.pop_front();
    return 0;
}
}
