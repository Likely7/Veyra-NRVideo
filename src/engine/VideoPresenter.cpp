#include "veyra/engine/VideoPresenter.h"
#include "veyra/engine/DoviCurveAdapter.h" // custom: Dolby Vision level 1 -> curve
#include "veyra/diagnostics/PresentCallTrace.h"
#include "veyra/engine/PresentationGeometry.h"
#include "veyra/pipeline/EnhanceGraph.h"
#include "veyra/gfx/D3D12DeviceContext.h"
#include "veyra/gfx/CommandSlotRing.h"
#include "veyra/sink/ImageExportSink.h"
#include <cstdlib> // std::getenv (custom: Dolby Vision follow switch)
#include <array>
#include <memory>
namespace veyra::engine {
bool VideoPresenter::beginSourceInput(uint64_t stallUs){
    if(!reflexInputFrame_&&reflex_.active())reflexInputFrame_=reflex_.begin(stallUs);
    auto* xess=sink_.xess();if(!xess)return true;
    // Waiting/filtered inputs keep the same preparation ID. Do not sleep again
    // until one accepted source has been submitted to the enhancement graph.
    if(!xessInputId_)xessInputId_=xess->beginInput();
    return xessInputId_!=0;
}
bool VideoPresenter::beginSourceProcessing(){
    auto* xess=sink_.xess();return !xess||(beginSourceInput()&&xess->beginProcessing(xessInputId_));
}
void VideoPresenter::sourceProcessed(pipeline::FrameIdentity identity){
    if(!xessInputId_)return;
    xessWork_[xessWorkPosition_]={identity,xessInputId_};
    xessWorkPosition_=(xessWorkPosition_+1)%xessWork_.size();xessInputId_=0;
}
bool VideoPresenter::ensureDoviTable(ID3D12Device* device){
    if(doviTable_&&doviTableMapped_)return true;
    D3D12_HEAP_PROPERTIES heap{};heap.Type=D3D12_HEAP_TYPE_UPLOAD;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width=UINT64(kDoviTableSlotBytes)*kDoviTableSlots;
    desc.Height=1;desc.DepthOrArraySize=1;desc.MipLevels=1;
    desc.SampleDesc.Count=1;desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    const HRESULT hr=device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,
        D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&doviTable_));
    if(FAILED(hr)){veyra::log::error("dovi-expand",std::format("expansion table buffer hr=0x{:X}",unsigned(hr)));return false;}
    doviTable_->SetName(L"Veyra DV expansion table");
    void* mapped=nullptr;
    if(FAILED(doviTable_->Map(0,nullptr,&mapped))||!mapped){doviTable_.Reset();return false;}
    doviTableMapped_=static_cast<float*>(mapped);
    std::memset(doviTableMapped_,0,size_t(kDoviTableSlotBytes)*kDoviTableSlots);
    doviTableSlot_=doviTableBound_=0;
    return true;
}

namespace {
bool xessLowLatencySleep(){
    wchar_t lowLatency[4]{};
    return !(GetEnvironmentVariableW(L"VEYRA_TEST_XESS_LOW_LATENCY",lowLatency,4)&&lowLatency[0]==L'0');
}

// Issue #391 plane/object flow uses the same normalized view mapping as ordinary XeSS.
// At one quarter of the work extent (ceil division) the shader writes motion in low-res pixels.
constexpr uint32_t kAmdPlaneXeSSMotionDivisor=4;
bool amdXessDepthObjDisabled(){
    wchar_t v[8]{};
    return GetEnvironmentVariableW(L"VEYRA_AMD_XESS_DEPTH_OBJ",v,8)>0&&v[0]==L'0';
}
bool createXeSSGuideTextures(gfx::D3D12DeviceContext& ctx,pipeline::EnhanceGraph& graph,
                             VideoPresenter::PreparedOpening& opening,bool quarterResGuide){
    const uint32_t div=quarterResGuide?kAmdPlaneXeSSMotionDivisor:1u;
    const auto width=std::max(1u,(graph.workWidth()+div-1u)/div);
    const auto height=std::max(1u,(graph.workHeight()+div-1u)/div);
    pipeline::DescriptorStager objectViews;
    if(quarterResGuide){
        std::vector<uint8_t> cs;
        if(!objectViews.initialize(ctx.device(),1)||!pipeline::loadShaderBytes("AmdXessDepth.dxil",cs)||
           !opening.amdObjectDepth.create(ctx.device(),cs,6,2,1,8))return false;
    }else{
        opening.amdObjectDepth={};
        opening.amdObjectDepthTextures={};
    }
    D3D12_SHADER_RESOURCE_VIEW_DESC maskSrv{};
    maskSrv.Format=DXGI_FORMAT_R8_UNORM;
    maskSrv.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
    maskSrv.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    maskSrv.Texture2D.MipLevels=1;
    D3D12_SHADER_RESOURCE_VIEW_DESC confSrv=maskSrv;
    confSrv.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;
    for(unsigned i=0;i<2;++i){
        auto& motion=opening.motionTextures[i];
        motion=pipeline::makeTexture(ctx.device(),width,height,DXGI_FORMAT_R16G16_FLOAT,true);
        if(!motion)return false;
        motion->SetName(L"Veyra XeSS display motion");
        if(quarterResGuide)objectViews.stageSrv(graph.presentMotion(i),nullptr,opening.motion.heap.Get(),i*2);
        else pipeline::makeSrv(ctx.device(),graph.presentMotion(i),DXGI_FORMAT_R16G16_FLOAT,pipeline::cpuHandleOf(opening.motion,i*2));
        pipeline::makeUav(ctx.device(),motion.Get(),DXGI_FORMAT_R16G16_FLOAT,pipeline::cpuHandleOf(opening.motion,i*2+1));
        if(quarterResGuide){
            auto& depth=opening.amdObjectDepthTextures[i];
            depth=pipeline::makeTexture(ctx.device(),width,height,DXGI_FORMAT_R32_FLOAT,true);
            if(!depth)return false;
            depth->SetName(L"Veyra XeSS AMD plane depth");
            // Explicit SRV descriptions keep null descriptors valid in plain-blur (DEPTH_OBJ=0) mode.
            objectViews.stageSrv(graph.amdObjectMask(i),&maskSrv,opening.amdObjectDepth.heap.Get(),i*3);
            objectViews.stageSrv(graph.amdObjectConfidence(i),&confSrv,opening.amdObjectDepth.heap.Get(),i*3+1);
            pipeline::makeUav(ctx.device(),depth.Get(),DXGI_FORMAT_R32_FLOAT,
                pipeline::cpuHandleOf(opening.amdObjectDepth,i*3+2));
        }
    }
    return true;
}

bool createPresentationPasses(gfx::D3D12DeviceContext& ctx,pipeline::EnhanceGraph& graph,
                             VideoPresenter::PreparedOpening& opening,bool xess){
    std::vector<uint8_t> vs,ps;
    // The output pool contains both parities of every generated subframe.
    // Comparison references follow it, including VFG through 8X.
    if(!pipeline::loadShaderBytes("PresentBlit_vs.dxil",vs)||!pipeline::loadShaderBytes("PresentBlit_ps.dxil",ps)||
       !opening.blit.create(ctx.device(),vs,ps,pipeline::kPresentableSlots+8,graph.outputFormat(),20,true))return false;
    if(!xess)return true;
    std::vector<uint8_t> cs;
    auto& motion=opening.motion;
    if(!pipeline::loadShaderBytes("PresentMotion.dxil",cs)||!motion.create(ctx.device(),cs,4,1,1,16))return false;
    if(graph.amdPlaneMotionActive()){
        if(createXeSSGuideTextures(ctx,graph,opening,true)){
            const auto low=opening.motionTextures[0]->GetDesc();
            const bool objDepth=graph.amdObjectMask(0)!=nullptr&&!amdXessDepthObjDisabled();
            veyra::log::info("amd-object-flow",std::format("XeSS motion={}x{} with {}",
                low.Width,low.Height,objDepth?"object depth (0.1/0.9)":"flat depth (0.9)"));
            return true;
        }
        veyra::log::warn("amd-object-flow","XeSS quarter-res guide unavailable; using full-res XeSS motion mapping and flat depth");
    }
    return createXeSSGuideTextures(ctx,graph,opening,false);
}
}

bool VideoPresenter::ensureAdaptivePasses(gfx::D3D12DeviceContext& ctx,pipeline::EnhanceGraph& graph){
    if(adaptivePassesAttempted_)return bool(adaptiveBlit_);
    adaptivePassesAttempted_=true;
    std::vector<uint8_t> vs,ps,cs;
    if(!pipeline::loadShaderBytes("PresentBlit_vs.dxil",vs)||
       !pipeline::loadShaderBytes("PresentAdaptive_ps.dxil",ps)||
       !pass_.createPipelineState(ctx.device(),vs,ps,graph.outputFormat(),adaptiveBlit_)){
        log::warn("present","adaptive ultrawide shader unavailable");
        return false;
    }
    if(!sink_.xess())return true;
    auto& motion=adaptiveMotionPass_;
    if(!pipeline::loadShaderBytes("PresentAdaptiveMotion.dxil",cs)||!motion.create(ctx.device(),cs,4,1,1,20)){
        adaptiveBlit_.Reset();
        log::warn("present","adaptive ultrawide XeSS motion shader unavailable");
        return false;
    }
    for(unsigned i=0;i<2;++i){
        pipeline::makeSrv(ctx.device(),graph.presentMotion(i),DXGI_FORMAT_R16G16_FLOAT,pipeline::cpuHandleOf(motion,i*2));
        pipeline::makeUav(ctx.device(),presentMotion_[i].Get(),DXGI_FORMAT_R16G16_FLOAT,pipeline::cpuHandleOf(motion,i*2+1));
    }
    return true;
}

bool VideoPresenter::prepareOpening(gfx::D3D12DeviceContext& ctx,pipeline::EnhanceGraph& graph,PreparedOpening& opening){
    if(graph.xessEnabled()){
        opening.xess=std::make_unique<gfx::XessPresenter>();
        if(!opening.xess->prepare(ctx.device(),graph.fgMultiplier(),xessLowLatencySleep(),true,ctx.adapter().vendorId))return false;
    }
    return createPresentationPasses(ctx,graph,opening,graph.xessEnabled());
}

bool VideoPresenter::open(gfx::D3D12DeviceContext& ctx,HWND window,pipeline::EnhanceGraph& graph,bool captureCompatible,
                          bool mediaClockPaced,std::unique_ptr<PreparedOpening> prepared,HWND temporarySurface) {
    if(captureCompatible&&!GetEnvironmentVariableW(L"VEYRA_TEST_LEGACY_CAPTURE_SWAPCHAIN",nullptr,0)){
        veyra::log::info("present","legacy capture-compatible swapchain requested by saved settings; using flip-discard");
        captureCompatible=false;
    }
    const bool reuse=sink_.swapChain()&&!sink_.xess()&&!graph.xessEnabled()&&window_==window&&
        presentationDevice_==ctx.device()&&presentationFormat_==graph.outputFormat()&&
        captureCompatible_==captureCompatible&&presentationQueue_&&temporarySurface_==temporarySurface;
    if(reuse){if(!prepareGraphChange())return false;}
    else close();
    RECT rc{};
    if(!IsWindow(window)||!GetClientRect(window,&rc)){
        veyra::log::warn("present","presentation creation cancelled: target window is no longer available");
        return false;
    }
    // A graph change on the same chain (reuse) keeps the display state and the
    // VRR presentation; a new chain starts them at the end (startDisplayState).
    viewWidth_=viewHeight_=0;bufferMonitor_=nullptr;monitorWidth_=monitorHeight_=0;
    if(!reuse)refreshMonitor_=nullptr;
    hdrPeakInfo_={};
    latestDovi_={}; // A new chain never inherits the previous source's RPU.
    smoothedStartNits_=0.0f;
    avgEmaSeeded_=false; peakEmaSeeded_=false;
    ++generation_;
    Status st=Status::Ok;
    // Keep one presentation queue for the native chain's lifetime. A later
    // FG/compute switch can reuse it instead of replacing the HWND's chain.
    if(!reuse&&!graph.xessEnabled()){
        D3D12_COMMAND_QUEUE_DESC desc{};desc.Type=D3D12_COMMAND_LIST_TYPE_DIRECT;
        wchar_t requestedPriority[16]{};
        // Normal priority unless a test asks for high (as in 2.2.2; the 2.2.3 overhaul
        // had made high the default without a measurement - reverted, U6).
        if(GetEnvironmentVariableW(L"VEYRA_TEST_PRESENT_QUEUE_PRIORITY",requestedPriority,16)&&std::wstring_view(requestedPriority)==L"high"){
            D3D12_FEATURE_DATA_COMMAND_QUEUE_PRIORITY support{desc.Type,D3D12_COMMAND_QUEUE_PRIORITY_HIGH,FALSE};
            const HRESULT queried=ctx.device()->CheckFeatureSupport(D3D12_FEATURE_COMMAND_QUEUE_PRIORITY,&support,sizeof(support));
            if(SUCCEEDED(queried)&&support.PriorityForTypeIsSupported)desc.Priority=D3D12_COMMAND_QUEUE_PRIORITY_HIGH;
            veyra::log::info("present-priority",std::format("requested=HIGH supported={} queryHr=0x{:X} selected={}",
                support.PriorityForTypeIsSupported,unsigned(queried),desc.Priority));
        }
        HRESULT hr=ctx.device()->CreateCommandQueue(&desc,IID_PPV_ARGS(&presentationQueue_));
        if(SUCCEEDED(hr))veyra::log::info("present-priority",std::format("actualType={} actualPriority={}",
            unsigned(presentationQueue_->GetDesc().Type),presentationQueue_->GetDesc().Priority));
        if(SUCCEEDED(hr))hr=ctx.device()->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&presentationFence_));
        if(FAILED(hr)){veyra::log::error("present",std::format("application frame-generation presentation queue/fence hr=0x{:X}",unsigned(hr)));close();return false;}
        presentationEvent_=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        if(!presentationEvent_||!presentationRing_.initialize(ctx.device(),presentationQueue_.Get(),presentationFence_.Get(),presentationEvent_,3,st)){close();return false;}
        veyra::log::info("present","native presentation uses persistent independent queue/fence, 3 command slots; shared textures use producer/consumer GPU fences");
    }
    auto* queue=presentationQueue_?presentationQueue_.Get():ctx.directQueue();
    gpuTimer_.initialize(ctx.device(),queue);window_=window;temporarySurface_=temporarySurface;
    presentationDevice_=ctx.device();presentationFormat_=graph.outputFormat();captureCompatible_=captureCompatible;
    gfx::PresentSink::Desc d;d.targetWindow=temporarySurface?temporarySurface:window;
    d.width=std::max(1L,rc.right);d.height=std::max(1L,rc.bottom);d.vsync=false;d.tearing=false;
    d.waitable=!GetEnvironmentVariableW(L"VEYRA_TEST_LEGACY_SWAPCHAIN",nullptr,0);
    d.hdr=graph.hdrOutput();d.hdr10=graph.hdr10Output();d.xess=graph.xessEnabled();d.captureCompatible=captureCompatible;d.fgMultiplier=graph.fgMultiplier();
    // Candidate X2 (2026-09-22) tried XeLL pass-through for media-clock-paced
    // sources; the audited provider then rejects generation with -15
    // (LATENCY_REDUCTION_UNSUPPORTED) and Intel's guide states frame
    // generation is disabled unless XeLL is enabled. Keep low latency on.
    // VEYRA_TEST_XESS_LOW_LATENCY=0 remains a diagnostic-only toggle.
    (void)mediaClockPaced;
    d.adapterVendorId=ctx.adapter().vendorId;
    d.xessLowLatencySleep=xessLowLatencySleep();lastXessFrame_={};lastXessIdentity_={};xessWasEnabled_=false;
    if(d.xess){
        bufferMonitor_=MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST);
        MONITORINFO monitor{sizeof(monitor)};
        if(GetMonitorInfoW(bufferMonitor_,&monitor)){
            monitorWidth_=monitor.rcMonitor.right-monitor.rcMonitor.left;monitorHeight_=monitor.rcMonitor.bottom-monitor.rcMonitor.top;
            d.width=std::max(d.width,monitorWidth_);d.height=std::max(d.height,monitorHeight_);
        }
        veyra::log::info("present",std::format("XeSS retained buffers {}x{} client={}x{}; window scaling avoids provider rebuild",d.width,d.height,rc.right,rc.bottom));
    }
    if(!reuse&&!sink_.initialize(ctx.device(),queue,d,st,prepared?std::move(prepared->xess):nullptr))return false;
    if(reuse)veyra::log::info("present-reuse",std::format("retained native swapchain generation={} format={} fg={} output={}x{}; rebinding drained graph descriptors",generation_,unsigned(graph.outputFormat()),graph.fgEnabled(),graph.workWidth(),graph.workHeight()));
    pass_={};frameStats_.resetPass();overlayCompositor_.reset();rtvs_.Reset();compositeTarget_.Reset();exclusionUiTarget_.Reset();exclusionHudlessTarget_.Reset();
    exclusionUiEnabled_=graph.xessEnabled()&&graph.exclusionUi(0)!=nullptr;
    PreparedOpening direct;
    if(!prepared&&!createPresentationPasses(ctx,graph,direct,sink_.xess()!=nullptr))return false;
    auto& opening=prepared?*prepared:direct;
    pass_=std::move(opening.blit);
    // Allocate the expansion table with the chain so the b1 root CBV is always
    // valid when the blit binds it.
    if(!ensureDoviTable(ctx.device()))return false;
    if(doviTableMapped_)std::memset(doviTableMapped_,0,size_t(kDoviTableSlotBytes)*kDoviTableSlots);
    doviTableSlot_=doviTableBound_=0;doviExpansionLive_=false;
    doviPlan_={};doviPreviousPlan_={};doviPlanTemporal_=false;

    adaptiveBlit_.Reset();adaptiveMotionPass_={};adaptivePassesAttempted_=false;
    if(sink_.xess()){
        presentMotionPass_=std::move(opening.motion);
        presentMotion_=std::move(opening.motionTextures);
        amdObjectDepthPass_=std::move(opening.amdObjectDepth);
        amdObjectDepth_=std::move(opening.amdObjectDepthTextures);
        amdObjectDepthEnabled_=graph.amdObjectMask(0)!=nullptr&&!amdXessDepthObjDisabled();
        amdObjectDepthView_=-1;
    }
    // Field 2026-10-09: HDR application FG flashes on an RTX5090 while the
    // pixel-copy diagnostic does not. This is a compatibility candidate, not
    // proof of a driver defect. Compose separately and copy the actual final
    // image to DXGI; never retain the diagnostic's CPU readback or add sleeps.
    copyEligible_=ctx.adapter().isNvidia&&graph.hdr10Output()&&graph.fgEnabled()&&bool(presentationQueue_);
    // Opening a source never opts the user in or allocates the copy surface.
    // configurePresentation applies the saved global choice on the GPU owner.
    copyBeforePresent_=false;
    D3D12_DESCRIPTOR_HEAP_DESC hd{};hd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;hd.NumDescriptors=7;
    if(FAILED(ctx.device()->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&rtvs_))))return false;
    inc_=ctx.device()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);if(!refresh(ctx.device()))return false;
    veyra::log::info("present-copy",std::format("enabled={} format={} extent={}x{} (GPU-only final composition; no pixel readback)",copyBeforePresent_,unsigned(graph.outputFormat()),sink_.bufferWidth(),sink_.bufferHeight()));
    for(unsigned i=0;i<pipeline::kPresentableSlots;++i)if(auto* picture=graph.outputResource(i))pipeline::makeSrv(ctx.device(),picture,graph.outputFormat(),{pass_.heap->GetCPUDescriptorHandleForHeapStart().ptr+size_t(i)*pass_.increment});
    for(unsigned i=0;i<4;++i){
        auto* ref=i<2?graph.sourceReference(i):graph.baseReference(i-2);
        boundComparisonRefs_[i]=ref;
        pipeline::makeSrv(ctx.device(),ref,DXGI_FORMAT_R16G16B16A16_FLOAT,{pass_.heap->GetCPUDescriptorHandleForHeapStart().ptr+size_t(i+pipeline::kPresentableSlots)*pass_.increment});
    }
    if(exclusionUiEnabled_)for(unsigned i=0;i<2;++i)
        pipeline::makeSrv(ctx.device(),graph.exclusionUi(i),graph.outputFormat(),
            {pass_.heap->GetCPUDescriptorHandleForHeapStart().ptr+size_t(pipeline::kPresentableSlots+4+i)*pass_.increment});
    if(exclusionUiEnabled_)for(unsigned i=0;i<2;++i)
        pipeline::makeSrv(ctx.device(),graph.fgInput(i),graph.outputFormat(),
            {pass_.heap->GetCPUDescriptorHandleForHeapStart().ptr+size_t(pipeline::kPresentableSlots+6+i)*pass_.increment});
    if(!reuse)startDisplayState();
    return true;
}
bool VideoPresenter::prepareGraphChange(){
    if(sink_.xess()){close();return true;}
    if(presentationRing_.initialized()&&!presentationRing_.drainQueue())return false;
    hasPresented_=false;retainedFrame_.reset();prepared_.valid=false;gpuTimer_.close();
    // Retain metadataSent_: a new graph disabling metadata must clear the
    // hint that is still attached to the retained DXGI chain.
    metadataDirty_=true;metadataAttempt_={};sourceMetadata_={};
    reflex_.close();reflexFrame_=reflexInputFrame_=0;    return true;
}
bool VideoPresenter::refresh(ID3D12Device* device){
    prepared_.valid=false;
    overlayCompositor_.reset();
    // ResizeBuffers keeps the swapchain object and may retain its metadata.
    // Request a resend without forgetting an active hint that must be cleared
    // if the user disables metadata immediately after a resize.
    Microsoft::WRL::ComPtr<ID3D12Resource> bb;
    DXGI_SWAP_CHAIN_DESC1 chainDesc{};
    const unsigned buffers=SUCCEEDED(sink_.swapChain()->GetDesc1(&chainDesc))?std::min(4u,unsigned(chainDesc.BufferCount)):3u;
    for(unsigned i=0;i<buffers;++i){
        bb.Reset();const HRESULT hr=sink_.swapChain()->GetBuffer(i,IID_PPV_ARGS(&bb));
        if(FAILED(hr)){veyra::log::error("present-copy",std::format("GetBuffer index={} hr=0x{:X}",i,unsigned(hr)));return false;}
        device->CreateRenderTargetView(bb.Get(),nullptr,{rtvs_->GetCPUDescriptorHandleForHeapStart().ptr+size_t(i)*inc_});
    }
    if(copyBeforePresent_){
        auto desc=bb->GetDesc();
        if(!compositeTarget_||compositeTarget_->GetDesc().Width!=desc.Width||compositeTarget_->GetDesc().Height!=desc.Height||compositeTarget_->GetDesc().Format!=desc.Format){
            D3D12_HEAP_PROPERTIES heap{};heap.Type=D3D12_HEAP_TYPE_DEFAULT;
            desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
            D3D12_CLEAR_VALUE clear{};clear.Format=desc.Format;clear.Color[3]=1;
            Microsoft::WRL::ComPtr<ID3D12Resource> target;
            const HRESULT hr=device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COMMON,&clear,IID_PPV_ARGS(&target));
            if(FAILED(hr)){
                veyra::log::warn("present-copy",std::format("composition allocation {}x{} format={} hr=0x{:X}; using direct presentation",desc.Width,desc.Height,unsigned(desc.Format),unsigned(hr)));
                compositeTarget_.Reset();copyBeforePresent_=false;
            }else{
                target->SetName(L"Veyra HDR final composition");compositeTarget_=std::move(target);
                const auto allocation=device->GetResourceAllocationInfo(0,1,&desc);
                veyra::log::info("present-copy",std::format("composition allocation {}x{} format={} bytes={} surfaces=1",desc.Width,desc.Height,unsigned(desc.Format),allocation.SizeInBytes));
            }
        }
        if(compositeTarget_)device->CreateRenderTargetView(compositeTarget_.Get(),nullptr,{rtvs_->GetCPUDescriptorHandleForHeapStart().ptr+size_t(4)*inc_});
    }
    xessFrameStatsFailed_=false;
    return !exclusionUiEnabled_||ensureXessUiSurfaces(device,bb->GetDesc());
}
bool VideoPresenter::ensureXessUiSurfaces(ID3D12Device* device,D3D12_RESOURCE_DESC desc){
    unsigned index=5;
    for(auto* surface:{std::addressof(exclusionUiTarget_),std::addressof(exclusionHudlessTarget_)}){
        const bool matches=*surface&&(*surface)->GetDesc().Width==desc.Width&&
            (*surface)->GetDesc().Height==desc.Height&&(*surface)->GetDesc().Format==desc.Format;
        if(!matches){
            if(*surface&&!sink_.waitForQueueIdle())return false;
            D3D12_HEAP_PROPERTIES heap{};heap.Type=D3D12_HEAP_TYPE_DEFAULT;
            desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
            D3D12_CLEAR_VALUE clear{};clear.Format=desc.Format;
            const auto hr=device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,
                D3D12_RESOURCE_STATE_COMMON,&clear,IID_PPV_ARGS(surface->ReleaseAndGetAddressOf()));
            if(FAILED(hr)){
                veyra::log::error("present-ui",std::format("XeSS composition allocation hr=0x{:X}",unsigned(hr)));
                return false;
            }
            device->CreateRenderTargetView(surface->Get(),nullptr,
                {rtvs_->GetCPUDescriptorHandleForHeapStart().ptr+size_t(index)*inc_});
        }
        ++index;
    }
    return true;
}
bool VideoPresenter::videoWindowOccluded()
{
    const auto now=std::chrono::steady_clock::now();
    if(now-regionCheckedAt_<std::chrono::milliseconds(250))return windowOccluded_;
    regionCheckedAt_=now;
    windowOccluded_=false;
    if(!window_)return false;
    if(auto region=CreateRectRgn(0,0,0,0)){
        const auto type=GetWindowRgn(window_,region);
        RECT bounds{},client{};
        windowOccluded_=type==COMPLEXREGION||type==NULLREGION||
            (type==SIMPLEREGION&&GetClientRect(window_,&client)&&
             GetRgnBox(region,&bounds)==SIMPLEREGION&&!EqualRect(&client,&bounds));
        DeleteObject(region);
    }
    return windowOccluded_;
}

bool VideoPresenter::windowInMotion()const{
    const HWND root=GetAncestor(window_,GA_ROOT);
    diagnostics::PresentCallTrace::mark("Win32.GetAncestor");
    const HWND marked=root&&root!=window_?root:nullptr;
    const auto moving=GetPropW(window_,L"Veyra.InteractiveMove");
    diagnostics::PresentCallTrace::mark("Win32.GetPropW InteractiveMove");
    if(moving)return true;
    const auto dpi=GetPropW(window_,L"Veyra.DpiTransition");
    diagnostics::PresentCallTrace::mark("Win32.GetPropW DpiTransition");
    if(dpi)return true;
    if(!marked)return false;
    const auto parentMoving=GetPropW(marked,L"Veyra.InteractiveMove");
    diagnostics::PresentCallTrace::mark("Win32.GetPropW root InteractiveMove");
    return parentMoving!=nullptr;
}
bool VideoPresenter::preparedBlitComplete() const{
    return prepared_.valid&&pipeline::fenceComplete(presentationFence_.Get(),prepared_.blitFence);
}
bool VideoPresenter::orderGraphAfterPreblit(ID3D12CommandQueue* nextGraphQueue){
    if(!lastPreblitFence_||!presentationFence_||nextGraphQueue==presentationQueue_.Get())return true;
    if(!nextGraphQueue)return false;
    const auto completed=presentationFence_->GetCompletedValue();
    if(completed==UINT64_MAX)return false;
    if(completed>=lastPreblitFence_||
       (orderedPreblitQueue_==nextGraphQueue&&orderedPreblitFence_==lastPreblitFence_))return true;
    const HRESULT hr=nextGraphQueue->Wait(presentationFence_.Get(),lastPreblitFence_);
    if(FAILED(hr)){
        log::error("present",std::format("preblit order wait fence={} hr=0x{:X}",lastPreblitFence_,unsigned(hr)));
        return false;
    }
    orderedPreblitQueue_=nextGraphQueue;
    orderedPreblitFence_=lastPreblitFence_;
    static const bool traceOrder=GetEnvironmentVariableW(L"VEYRA_TEST_DISPLAY_LOCK_TRACE",nullptr,0)!=0;
    if(traceOrder)log::info("present-blit-order",std::format("fence={}",lastPreblitFence_));
    return true;
}

bool VideoPresenter::preparedStillCurrent(){
    // Nothing that decides what this back buffer must contain may have moved since
    // the blit: client size, buffers, the buffer DXGI hands out next, the chain
    // generation, the monitor, or an interactive move/DPI change.
    RECT rc{};GetClientRect(window_,&rc);
    diagnostics::PresentCallTrace::mark("Prepared.GetClientRect");
    if(unsigned(rc.right)!=prepared_.width||unsigned(rc.bottom)!=prepared_.height)return false;
    if(sink_.width()!=prepared_.sinkWidth||sink_.height()!=prepared_.sinkHeight)return false;
    if(generation_!=prepared_.generation)return false;
    diagnostics::PresentCallTrace::mark("Prepared.compare dimensions");
    if(windowInMotion())return false;
    const auto monitor=MonitorFromWindow(window_,MONITOR_DEFAULTTONEAREST);
    diagnostics::PresentCallTrace::mark("Prepared.MonitorFromWindow");
    if(monitor!=prepared_.monitor)return false;
    uint32_t index=0;
    if(!sink_.currentBackBuffer(&index)||index!=prepared_.backBuffer)return false;
    const auto reason=presentationDevice_?presentationDevice_->GetDeviceRemovedReason():S_OK;
    diagnostics::PresentCallTrace::mark("Prepared.GetDeviceRemovedReason");
    return SUCCEEDED(reason);
}
bool VideoPresenter::present(gfx::D3D12DeviceContext& ctx,gfx::CommandSlotRing& sharedRing,pipeline::EnhanceGraph& graph,unsigned slot,bool generated,bool referencesValid,int comparison,bool baseReference,float split,pipeline::FrameIdentity identity,PreviewView view,int64_t sourcePts100ns,bool retainUnchanged,std::optional<int64_t> displaySlotOffset100ns) {
    diagnostics::PresentCallTrace::mark("VideoPresenter.present entry");
    if(prepared_.valid){
        const uint64_t curSubSerial=overlays_?overlays_->subtitles.serial():0;
        const uint64_t curHudSerial=overlays_?overlays_->gameSubHud.serial():0;
        const uint64_t curDmSerial=overlays_?overlays_->danmakuChat.serial():0;
        const float rawNits=overlays_?overlays_->hdrOverlayNits.load(std::memory_order_relaxed):203.0f;
        const float curOverlayNits=(std::isfinite(rawNits)&&rawNits>=100.0f&&rawNits<=500.0f)?rawNits:203.0f;
        const bool same=!retainUnchanged&&!(capture_&&capture_->blocksPrepareAhead())&&prepared_.slot==slot&&prepared_.generated==generated&&prepared_.referencesValid==referencesValid&&
            prepared_.comparison==comparison&&prepared_.baseReference==baseReference&&prepared_.split==split&&
            prepared_.identity==identity&&prepared_.view==view&&prepared_.pts==sourcePts100ns&&
            prepared_.retained.frameStatsCorner==frameStatsCorner_&&
            prepared_.retained.subtitleSerial==curSubSerial&&
            prepared_.retained.gameSubSerial==curHudSerial&&
            ((prepared_.retained.danmakuSerial==0)==(curDmSerial==0))&&
            prepared_.retained.hdrOverlayNits==curOverlayNits;
        diagnostics::PresentCallTrace::mark("Prepared.match frame");
        if(same&&preparedStillCurrent()){
            // P1: the blit is already on the GPU; only the flip is left.
            const auto p=prepared_;prepared_.valid=false;++preblitFlips_;
            reflexFrame_=0;   // the prepared frame keeps the id it was blitted with
            const auto flipStart=std::chrono::steady_clock::now();
            diagnostics::PresentCallTrace::mark("Prepared.dispatch flip");
            return finishPresent(ctx,presentationRing_,flipStart,presentationRing_.cpuWaitMilliseconds(),false,flipStart,flipStart,
                                 p.reflexFrame,p.generated,p.identity,false,p.retained,p.backBuffer,true,displaySlotOffset100ns.has_value(),p.observeContent);
        }
        prepared_.valid=false;++preblitDiscards_;
    }
    return presentImpl(ctx,sharedRing,graph,slot,generated,referencesValid,comparison,baseReference,split,identity,view,sourcePts100ns,retainUnchanged,false,displaySlotOffset100ns);
}
bool VideoPresenter::prepareAhead(gfx::D3D12DeviceContext& ctx,gfx::CommandSlotRing& sharedRing,pipeline::EnhanceGraph& graph,unsigned slot,bool generated,bool referencesValid,int comparison,bool baseReference,float split,pipeline::FrameIdentity identity,PreviewView view,int64_t sourcePts100ns){
    static const bool disabled=GetEnvironmentVariableW(L"VEYRA_TEST_NO_PREBLIT",nullptr,0)!=0;
    if(disabled)return false;
    if(prepared_.valid){
        const uint64_t curSubSerial=overlays_?overlays_->subtitles.serial():0;
        const uint64_t curHudSerial=overlays_?overlays_->gameSubHud.serial():0;
        const uint64_t curDmSerial=overlays_?overlays_->danmakuChat.serial():0;
        const float rawNits=overlays_?overlays_->hdrOverlayNits.load(std::memory_order_relaxed):203.0f;
        const float curOverlayNits=(std::isfinite(rawNits)&&rawNits>=100.0f&&rawNits<=500.0f)?rawNits:203.0f;
        if(prepared_.slot==slot&&prepared_.generated==generated&&prepared_.identity==identity&&prepared_.view==view&&
           prepared_.comparison==comparison&&prepared_.referencesValid==referencesValid&&prepared_.pts==sourcePts100ns&&
           prepared_.retained.frameStatsCorner==frameStatsCorner_&&
           prepared_.retained.subtitleSerial==curSubSerial&&
           prepared_.retained.gameSubSerial==curHudSerial&&
           ((prepared_.retained.danmakuSerial==0)==(curDmSerial==0))&&
           prepared_.retained.hdrOverlayNits==curOverlayNits)return true;
        prepared_.valid=false;++preblitDiscards_;
    }
    if(!presentationQueue_||sink_.xess()||comparison||(capture_&&capture_->blocksPrepareAhead())||
       latestDovi_.valid||!hasPresented_)return false;
    return presentImpl(ctx,sharedRing,graph,slot,generated,referencesValid,comparison,baseReference,split,identity,view,sourcePts100ns,false,true);
}
bool VideoPresenter::presentImpl(gfx::D3D12DeviceContext& ctx,gfx::CommandSlotRing& sharedRing,pipeline::EnhanceGraph& graph,unsigned slot,bool generated,bool referencesValid,int comparison,bool baseReference,float split,pipeline::FrameIdentity identity,PreviewView view,int64_t sourcePts100ns,bool retainUnchanged,bool prepareOnly,std::optional<int64_t> displaySlotOffset100ns) {
    diagnostics::PresentCallTrace::mark("VideoPresenter.inline entry");
    const PreviewView requestedView=view;
    const auto reflexFrame=reflexFrame_;reflexFrame_=0;
    auto& ring=presentationQueue_?presentationRing_:sharedRing;
    auto* fence=presentationFence_?presentationFence_.Get():ctx.fence();
    if(!prepareOnly)xessFailed_=false;
    RECT rc{};GetClientRect(window_,&rc);
    diagnostics::PresentCallTrace::mark("Inline.GetClientRect");
    if(rc.right<1||rc.bottom<1)return !prepareOnly;
    // A prepared blit needs DXGI capacity for its back buffer now (explicit VSync
    // pacing); without it the flip-model buffer may still be queued.
    if(prepareOnly&&!sink_.presentationReady())return false;
    const auto presentStart=std::chrono::steady_clock::now();
    const auto slotWaitStart=ring.cpuWaitMilliseconds();
    const auto now=std::chrono::steady_clock::now();
    bool resized=false;
    // The UI's native-event filter marks the top-level window; the
    // video surface is its child, so the root's props count as well.
    const HWND root=GetAncestor(window_,GA_ROOT);
    const HWND marked=root&&root!=window_?root:nullptr;
    const auto deferUntil=std::max(uint64_t(uintptr_t(GetPropW(window_,L"Veyra.ResizeDeferUntil"))),
        marked?uint64_t(uintptr_t(GetPropW(marked,L"Veyra.ResizeDeferUntil"))):0ull);
    if(viewWidth_!=unsigned(rc.right)||viewHeight_!=unsigned(rc.bottom)){
        if(temporarySurface_)SetWindowPos(temporarySurface_,nullptr,0,0,rc.right,rc.bottom,
                                         SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
        // 进出全屏 or a resized window during VRR presentation: VRR may start
        // or stop for it, so ask once 3 s after the size settles.
        if(viewWidth_&&vrrSync_)vrrConfirmAt_=now+std::chrono::seconds(3);
        viewWidth_=rc.right;viewHeight_=rc.bottom;xessWasEnabled_=false;
    }
    unsigned targetWidth=rc.right,targetHeight=rc.bottom;
    if(sink_.xess()){
        const auto monitor=MonitorFromWindow(window_,MONITOR_DEFAULTTONEAREST);
        if(monitor!=bufferMonitor_){
            bufferMonitor_=monitor;MONITORINFO info{sizeof(info)};
            if(GetMonitorInfoW(monitor,&info)){monitorWidth_=info.rcMonitor.right-info.rcMonitor.left;monitorHeight_=info.rcMonitor.bottom-info.rcMonitor.top;}
        }
        // Never shrink the provider's working set on ordinary window changes.
        // Grow only when the client or a new display needs more output pixels.
        targetWidth=std::max({targetWidth,sink_.width(),monitorWidth_});
        targetHeight=std::max({targetHeight,sink_.height(),monitorHeight_});
    }
    if(overlays_){
        const auto packed=GpuOverlayMailbox::pack(targetWidth,targetHeight);
        overlays_->subtitles.extent.store(packed,std::memory_order_relaxed);
        overlays_->gameSubHud.extent.store(packed,std::memory_order_relaxed);
        overlays_->danmakuChat.extent.store(packed,std::memory_order_relaxed);
    }
    const auto frameOverlays=GpuOverlayCompositor::capture(overlays_);
    // The UI keeps pumping messages during the native move loop. Retain and
    // stretch current buffers there instead of repeatedly draining the GPU
    // and rebuilding provider resources at monitor/DPI boundaries.
    bool moving = GetPropW(window_, L"Veyra.InteractiveMove") ||
                  (marked && GetPropW(marked, L"Veyra.InteractiveMove"));
    // A cancelled caption drag can leave the old HWND's move marker set
    // across a borderless fullscreen transition. Do not stretch a small
    // swapchain indefinitely once Windows confirms the move loop has ended.
    // No extra Win32 queries in the steady-state presentation path.
    if (moving && (targetWidth != sink_.width() || targetHeight != sink_.height())) {
        MONITORINFO mi{sizeof(mi)};
        GUITHREADINFO ui{sizeof(ui)};
        POINT origin{};
        const DWORD thread = GetWindowThreadProcessId(root ? root : window_, nullptr);
        if (thread && GetGUIThreadInfo(thread, &ui) && !(ui.flags & GUI_INMOVESIZE) &&
            GetMonitorInfoW(MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST), &mi) &&
            ClientToScreen(window_, &origin) &&
            origin.x == mi.rcMonitor.left && origin.y == mi.rcMonitor.top &&
            origin.x + rc.right == mi.rcMonitor.right && origin.y + rc.bottom == mi.rcMonitor.bottom)
            moving = false;
    }
    const bool windowChanging = moving || GetPropW(window_, L"Veyra.DpiTransition");
    if(prepareOnly&&(windowChanging||targetWidth!=sink_.width()||targetHeight!=sink_.height()))return false;
    view=filmPixelAlignedView(window_,rc.right,rc.bottom,graph.workWidth(),graph.workHeight(),view);
    float widthRatio=view.adaptiveWidthRatio(float(rc.right),float(rc.bottom),float(graph.workWidth()),float(graph.workHeight()));
    if(widthRatio!=1.0f&&!ensureAdaptivePasses(ctx,graph)){view.mode=0;widthRatio=1.0f;}
    auto* blitState=widthRatio!=1.0f?adaptiveBlit_.Get():pass_.pso.Get();
    auto hdrBaseline=graph.hdrCurve();
    const auto& metadataBaseline=graph.hdrMetadata();
    const bool needsDisplayPeak=hdrBaseline.enabled||(metadataBaseline.enabled&&
        (metadataBaseline.masteringPeakNits||metadataBaseline.maxCllNits||metadataBaseline.maxFallNits));
    if(graph.hdrOutput()&&needsDisplayPeak&&hdrBaseline.displayPeakNits==0){
        const auto monitor=MonitorFromWindow(window_,MONITOR_DEFAULTTONEAREST);
        gfx::PresentSink::DisplayPeakInfo peak{};
        if(displayStates_)if(const auto known=displayStates_->state(monitor))
            peak={known->color.peakNits,known->color.fullFrameNits,known->color.minNits,
                  known->color.peakValid,known->color.peakPlausible};
        hdrBaseline.displayPeakNits=resolveHdrDisplayPeakNits(0,peak.peakNits,peak.plausible);
        if(hdrBaseline.displayPeakNits!=resolveHdrDisplayPeakNits(0,hdrPeakInfo_.peakNits,hdrPeakInfo_.plausible))
            retainedFrame_.reset();
        hdrPeakInfo_=peak;
    }
    {
        // Custom: one-shot record of what the display reports and whether it was
        // trusted, so the curve's effective target is never a guess.
        static unsigned peakLogged = 0;
        if (peakLogged < 2 && graph.hdrOutput()) {
            ++peakLogged;
            veyra::log::info("hdr-peak", std::format(
                "report valid={} plausible={} peak={} black={:.3f} needsPeak={} curveDisplayPeakNits={}",
                hdrPeakInfo_.valid ? 1 : 0, hdrPeakInfo_.plausible ? 1 : 0,
                hdrPeakInfo_.peakNits, hdrPeakInfo_.minNits,
                needsDisplayPeak ? 1 : 0, hdrBaseline.displayPeakNits));
        }
    }
    HdrCurveSettings hdrCurve;HdrMetadataSettings hdrMetadata;
    resolveHdrTuning(hdrBaseline,graph.hdrMetadata(),hdrCurve,hdrMetadata);
    // Custom: follow Dolby Vision level 1. Only the highlight start (and the
    // peak cap under the user's ceiling) moves; shadow lift, mid-gray and
    // roll-off strength stay exactly what the user set, so the picture is never
    // silently re-shaded. hdrCurve itself stays the static curve for the
    // display metadata and the coverage probe, and nothing is applied at all
    // unless the switch is on: the delivered image is unchanged otherwise.
    // VEYRA_DOVI_FOLLOW stays as a test override while the switch is checked.
    static const bool envFollowDovi=std::getenv("VEYRA_DOVI_FOLLOW")!=nullptr;
    const bool followDovi=latestDovi_.valid&&(graph.doviFollow()||envFollowDovi);
    // Average brightness, smoothed over ~0.5 s so the knee does not breathe with
    // every frame. A large jump (scene change) resets the window instead of
    // dragging the old value along.
    double smoothedAvgPq=-1.0;
    if(followDovi&&latestDovi_.valid){
        const double avgPq=latestDovi_.avgPq;
        if(avgPq>0.0){
            const bool reset=!avgEmaSeeded_||(avgEma_>0.0&&(avgPq>avgEma_*3.0||avgPq<avgEma_/3.0));
            if(reset){avgEma_=avgPq;avgEmaSeeded_=true;}
            else avgEma_+=(avgPq-avgEma_)*0.2;
            smoothedAvgPq=avgEma_;
        }
    }
    // Custom: smooth the peak the same way. The knee is peak * 0.85, so an
    // unsmoothed peak turns every bright frame into a step in the curve - which is
    // what "the follow flickers" meant in practice. Same window and same
    // scene-change reset as the average, so a cut does not drag the old value in.
    double smoothedPeakPq=-1.0;
    if(followDovi&&latestDovi_.valid){
        const double peakPq=latestDovi_.maxPq;
        // A frame claiming more than 4000 nits is not a real master - the HDR10+ test
        // clip carries frames at maxscl = 1.0, i.e. 10000 nits. Following such a frame
        // pins the knee at its ceiling for one frame and drops it the next, which is
        // exactly the flicker being chased. Ignore it and hold the last sane value.
        constexpr double kMaxSanePeakNits=4000.0;
        const bool sane=peakPq>0.0&&engine::pqToNits(peakPq)<=kMaxSanePeakNits;
        if(sane){
            const bool reset=!peakEmaSeeded_||(peakEma_>0.0&&(peakPq>peakEma_*3.0||peakPq<peakEma_/3.0));
            if(reset){peakEma_=peakPq;peakEmaSeeded_=true;}
            else peakEma_+=(peakPq-peakEma_)*0.2;
            smoothedPeakPq=peakEma_;
        }else if(peakEmaSeeded_){
            smoothedPeakPq=peakEma_;   // hold: an implausible frame must not move the curve
        }
    }
    HdrCurveSettings effective=followDovi?engine::doviCurveFromLevel1(latestDovi_,hdrCurve,graph.doviFollowAverage(),smoothedAvgPq,smoothedPeakPq):hdrCurve;
    // Custom (2026-12-01): content peak detection, following mpv's semantics.
    //
    // The display peak answers "how bright can this panel go"; the content peak
    // answers "how bright is this scene". libplacebo and mpv keep them apart for a
    // reason: tone-mapping a 100-nit scene against a 446-nit ceiling does nothing,
    // because the shoulder is never reached. Pulling the curve's reference down to
    // the measured scene peak lets the same highlight actually be compressed.
    //
    // mpv's option is `--hdr-compute-peak=<auto|yes|no>` and its DEFAULT IS `auto`,
    // not `yes`:
    //
    //   "The special value auto (default) will enable HDR peak computation ...
    //    if the video is static HDR10 ... without [dynamic] metadata"
    //
    // i.e. measure only when the stream has nothing better to offer, which on this
    // machine means:
    //   * static HDR10 (no RPU, no ST 2094-40 SEI) -> measure;
    //   * Dolby Vision (any profile)               -> skip, the RPU's L1 says it;
    //   * HDR10+ (ST 2094-40 scene metadata)       -> skip, scene-max says it.
    // Both dynamic formats arrive in DoviFrameInfo (HDR10+ is tagged with
    // kHdr10PlusProfile, see FramePacket.h), so `latestDovi_.valid` covers both.
    // layering a second estimate on top of either would fight the metadata.
    //
    // Only the curve's own reference moves. The display peak (and therefore the
    // physical ceiling) is untouched, so this can never brighten beyond the panel;
    // it only stops the curve from sitting idle on dim content.
    const bool hasDynamicMetadata=latestDovi_.valid;
    if(contentPeakKnown_&&contentPeakNits_>10.0&&!hasDynamicMetadata&&effective.enabled){
        // Never raise the reference above the display's stated peak - the measurement
        // is a floor on what content needs, not a licence to exceed the panel.
        const double displayPeak=effective.displayPeakNits>0?double(effective.displayPeakNits):0.0;
        const double reference=displayPeak>0.0
            ?std::min(contentPeakNits_,displayPeak)
            :contentPeakNits_;
        // Reuse the roll-off fields: the content peak re-anchors the highlight knee
        // the same way the display peak does, just per scene instead of per session.
        if(effective.highlightStartNits==0||double(effective.highlightStartNits)>reference)
            effective.highlightStartNits=unsigned(std::lround(std::max(100.0,reference*0.9)));
    } else if(veyra::log::verboseFrameLogs()&&contentPeakKnown_&&hasDynamicMetadata){
        // mpv's auto verdict: dynamic metadata wins, the measurement is ignored.
        // Logged once per source so "why is content peak not doing anything" is
        // answerable without reading the code.
        if(!contentPeakSkippedLogged_){
            contentPeakSkippedLogged_=true;
            veyra::log::info("content-peak",std::format(
                "scene peak={:.1f} nit ignored: stream carries {} metadata, which states the scene brightness itself (mpv's hdr-compute-peak=auto skips measurement in this case)",
                contentPeakNits_,latestDovi_.profile==pipeline::kHdr10PlusProfile?"HDR10+":"Dolby Vision"));
        }
    }
    // Custom: smooth the value that actually reaches the blit. Smoothing the peak is
    // not enough: the knee goes through clamp() and min(user), both of which flatten
    // or step, so the output can jump while the input is already smooth. This is what
    // the sky flicker on the HDR10+ test clip actually was.
    if(followDovi&&graph.hdrOutput()){
        const float target=float(effective.highlightStartNits);
        if(smoothedStartNits_<=0.0f)smoothedStartNits_=target;
        else smoothedStartNits_+=(target-smoothedStartNits_)*0.12f;
        effective.highlightStartNits=unsigned(std::lround(smoothedStartNits_));
    }else{
        smoothedStartNits_=0.0f;
    }
    // The trace is its own gate: a user who turns the switch on must not get a
    // line per frame pair for the length of a film. It also records the switch
    // itself, so "RPU present but the setting did not arrive" is diagnosable.
    // Custom (2026-12-01): CB1's adaptive per-pixel highlight expansion.
    bool doviExpansionActive=false;
    double doviMasterNits=0.0,doviCeilingNits=0.0;
    float doviLiftNits=0.0f;
    const bool expansionWanted=std::getenv("VEYRA_DOVI_ENHANCED")!=nullptr;
    if(followDovi&&expansionWanted&&graph.hdrOutput()&&hdrCurve.enabled){
        doviMasterNits=engine::pqToNits(smoothedPeakPq>0.0?smoothedPeakPq:latestDovi_.maxPq);
        doviCeilingNits=effective.displayPeakNits?double(effective.displayPeakNits)
                                              :double(effective.peakCapNits);
        if(doviCeilingNits>10.0){
            pipeline::DoviExpansionInput in;
            in.sourcePeakNits=doviMasterNits;
            in.sceneAvgNits=engine::pqToNits(smoothedAvgPq>0.0?smoothedAvgPq:latestDovi_.avgPq);
            in.displayPeakNits=doviCeilingNits;
            in.valid=doviMasterNits>10.0;
            auto plan=pipeline::buildDoviExpansion(in,&latestDovi_.cm4);
            const auto now=std::chrono::steady_clock::now();
            const double dt=doviPlanTemporal_?std::chrono::duration<double>(now-doviPlanStamp_).count():0.0;
            pipeline::transitionDoviExpansion(plan,doviPreviousPlan_,dt,!doviPlanTemporal_);
            doviPlanTemporal_=true;doviPlanStamp_=now;
            doviPlan_=plan;doviPreviousPlan_=plan;
            if(plan.active&&ensureDoviTable(ctx.device())){
                const unsigned tableSlot=doviTableSlot_;
                float* dst=doviTableMapped_+size_t(tableSlot)*kDoviTableFloatsPerSlot;
                for(int k=0;k<pipeline::kDoviExtraEntries;++k)dst[k]=plan.extra[std::size_t(k)];
                float* hue=dst+pipeline::kDoviExtraEntries+3;
                for(int k=0;k<65;++k)hue[k]=plan.colorValid?plan.hue[std::size_t(k)]:0.0f;
                hue[68]=plan.colorValid?plan.chroma:0.0f;
                hue[69]=plan.colorValid?plan.saturation:0.0f;
                hue[70]=plan.colorValid?1.0f:0.0f;
                doviTableSlot_=(doviTableSlot_+1)%kDoviTableSlots;
                doviTableBound_=tableSlot;
                doviExpansionActive=true;
                doviLiftNits=plan.extra[pipeline::kDoviExtraEntries-1];
            }
        }else if(doviPlanTemporal_){
            doviPlan_={};doviPreviousPlan_={};doviPlanStamp_={};
        }
    }else if(doviPlanTemporal_){
        doviPlan_={};doviPreviousPlan_={};doviPlanTemporal_=false;doviPlanStamp_={};
    }
    doviExpansionLive_=doviExpansionActive;
    static const bool envTraceDovi=std::getenv("VEYRA_DOVI_TRACE")!=nullptr;
    // Gated trace: a switch that never reached the blit, or a ceiling that never
    // allowed expansion, has to be visible. Throttled like the follow trace.
    if(envTraceDovi){
        static int doviExpandCount=0;
        if(doviExpandCount<3||doviExpandCount%200==0)
            veyra::log::info("dovi-expand",std::format(
                "n={} on={} live={} masterNits={:.1f} ceilingNits={:.1f} amount={:.4f} liftNits={:.1f} color={} chroma={:.3f} sat={:.3f} tableSlot={}",
                doviExpandCount,expansionWanted?1:0,doviExpansionActive?1:0,
                doviMasterNits,doviCeilingNits,doviPlan_.amount,doviLiftNits,
                doviPlan_.colorValid?1:0,doviPlan_.chroma,doviPlan_.saturation,doviTableBound_));
        ++doviExpandCount;
    }
    const bool traceDovi=latestDovi_.valid&&envTraceDovi;
    const RetainedFrame retained{graph.presentationReadyFenceObject(slot,generated),graph.presentationReadyFence(slot,generated),
        slot,unsigned(rc.right),unsigned(rc.bottom),generated,referencesValid,baseReference,IsWindowVisible(window_)!=FALSE,
        comparison,split,view,identity,MonitorFromWindow(window_,MONITOR_DEFAULTTONEAREST),graph.hdrOutput()?effective:HdrCurveSettings{},frameStatsCorner_,
        frameOverlays.subtitleSerial(),frameOverlays.gameSubSerial(),frameOverlays.danmakuSerial(),frameOverlays.hdrOverlayNits};
    // Pausing keeps the last flip-model buffer visible. Re-submit only when
    // its producer fence, view, comparison, visibility, monitor or size changes.
    // Deferred resize must keep polling until the actual buffers match.
    static const bool disablePausedReuse=GetEnvironmentVariableW(L"VEYRA_TEST_DISABLE_PAUSED_PRESENT_REUSE",nullptr,0)>0;
    if(retainUnchanged&&(!capture_||!capture_->needsFrame())&&retained.producer&&retained.fence&&retainedFrame_&&*retainedFrame_==retained&&
        !windowChanging&&targetWidth==sink_.width()&&targetHeight==sink_.height()&&
        SUCCEEDED(ctx.device()->GetDeviceRemovedReason())&&
        !disablePausedReuse){
        applyHdrMetadata(graph,hdrMetadata,effective,identity);
        return true;
    }
    if(!prepareOnly)retainedFrame_.reset(); // A failed present never seeds an idle cache.
    if(!windowChanging&&(targetWidth!=sink_.width()||targetHeight!=sink_.height())&&GetTickCount64()>=deferUntil&&now-lastResize_>=std::chrono::milliseconds(100)&&sink_.resizeDue()) {
        resized=true;
        if(!ring.drainQueue())return false;sink_.resize(targetWidth,targetHeight);
        // A capture hook may temporarily retain a DXGI buffer. Keep the old
        // valid buffers and let DXGI scale them until a later resize succeeds.
        if(!sink_.currentBackBuffer()||FAILED(ctx.device()->GetDeviceRemovedReason()))return false;
        if(!refresh(ctx.device()))return false;lastResize_=now;xessWasEnabled_=false;
        log::info("present", std::format("resize source={}x{} work={}x{} client={}x{} buffer={}x{}",
            graph.sourceWidth(), graph.sourceHeight(), graph.workWidth(), graph.workHeight(),
            rc.right, rc.bottom, sink_.bufferWidth(), sink_.bufferHeight()));
        metadataDirty_=true;
    }
    if(overlays_&&sink_.bufferWidth()&&sink_.bufferHeight()){
        const auto packed=GpuOverlayMailbox::pack(sink_.bufferWidth(),sink_.bufferHeight());
        overlays_->subtitles.extent.store(packed,std::memory_order_relaxed);
        overlays_->gameSubHud.extent.store(packed,std::memory_order_relaxed);
        overlays_->danmakuChat.extent.store(packed,std::memory_order_relaxed);
    }
    applyHdrMetadata(graph,hdrMetadata,effective,identity);
    diagnostics::PresentCallTrace::mark("Inline.window and HDR setup");
    const auto resizeEnd=std::chrono::steady_clock::now();
    if(auto* xess=sink_.xess()){
        uint32_t preparedId=0;
        for(auto& work:xessWork_)if(work.id&&work.identity==identity){preparedId=work.id;work.id=0;break;}
        if(!xess->beginFrame(preparedId,identity)){xessFailed_=true;return false;}
    }
    const auto beginEnd=std::chrono::steady_clock::now();
    if(presentationQueue_){
        auto* producerFence=graph.presentationReadyFenceObject(slot,generated);
        if(!producerFence){veyra::log::error("present","missing producer fence");return false;}
        const HRESULT hr=presentationQueue_->Wait(producerFence,graph.presentationReadyFence(slot,generated));
        diagnostics::PresentCallTrace::mark("Inline.queue Wait enqueue");
        if(FAILED(hr)){veyra::log::error("present",std::format("producer handoff wait hr=0x{:X}",unsigned(hr)));return false;}
    }
    Status st=Status::Ok;uint32_t commandSlot=0;auto* list=ring.acquireNext(commandSlot,st);
    diagnostics::PresentCallTrace::mark("Inline.command slot acquire");
    if(!list)return false;
    reflex_.blitStart(reflexFrame);
    gpuTimer_.frame(identity.sourceFrameId?identity:pipeline::FrameIdentity{0,0,submittedCount()+1},fence);gpuTimer_.mark(list,diagnostics::GpuStage::Blit);
    uint32_t backBufferIndex=0;
    auto* source=generated?graph.generatedFrameResource(slot):graph.videoFrameResource(slot);auto* bb=sink_.currentBackBuffer(&backBufferIndex);if(!bb)return false;
    auto* renderTarget=copyBeforePresent_?compositeTarget_.Get():bb;
    if(!source||!renderTarget)return false;
    bool overlayPendingCommit=false;
    struct OverlayUploadGuard{
        GpuOverlayCompositor& compositor;
        bool& pending;
        ~OverlayUploadGuard(){if(pending)compositor.discardUploads();}
    } overlayGuard{overlayCompositor_,overlayPendingCommit};
    const bool overlayCompositorReady=overlayCompositor_.prepareAndUpload(ctx.device(),list,commandSlot,graph.outputFormat(),frameOverlays);
    overlayPendingCommit=true;
    if(overlays_&&!frameOverlays.empty()){
        const bool failed=!overlayCompositorReady;
        if(frameOverlays.subtitles)overlays_->subtitles.failed.store(failed,std::memory_order_relaxed);
        if(frameOverlays.gameSubHud)overlays_->gameSubHud.failed.store(failed,std::memory_order_relaxed);
        if(frameOverlays.danmakuChat)overlays_->danmakuChat.failed.store(failed,std::memory_order_relaxed);
    }
    const bool hasGpuOverlays=!frameOverlays.empty()&&overlayCompositorReady;
    const auto [renderW,renderH]=view.renderedSize(float(rc.right),float(rc.bottom),float(graph.workWidth()),float(graph.workHeight()));
    const float curveFlag=(hdrCurve.enabled&&graph.hdrOutput())?16.0f:0.0f;
    const bool p7Frame=graph.doviP7Active();
    const float ditherFlag=(graph.hdrOutput()&&p7Frame)?512.0f:0.0f;   // 256 is the alpha round trip in 2.1.6
    const auto srcDesc=source->GetDesc();
    const auto bbDesc=bb->GetDesc();
    const bool fastCopy1to1=!copyBeforePresent_&&!sink_.xess()&&!comparison&&
        widthRatio==1.0f&&view.quarterTurns()==0&&view.zoom==1.0f&&view.centerX==0.5f&&view.centerY==0.5f&&
        uint32_t(rc.right)==graph.workWidth()&&uint32_t(rc.bottom)==graph.workHeight()&&
        sink_.bufferWidth()==graph.workWidth()&&sink_.bufferHeight()==graph.workHeight()&&
        renderW==float(rc.right)&&renderH==float(rc.bottom)&&curveFlag==0.0f&&ditherFlag==0.0f&&!doviExpansionActive&&
        srcDesc.Width==bbDesc.Width&&srcDesc.Height==bbDesc.Height&&srcDesc.Format==bbDesc.Format;
    const auto bufferWidth=sink_.bufferWidth(),bufferHeight=sink_.bufferHeight();
    ID3D12DescriptorHeap* heaps[]={pass_.heap.Get()};
    float mainFlags=0.0f;
    float dims[20]{};
    int overlayCorner=-1;
    bool probeIssued=false;
    if(fastCopy1to1){
        D3D12_RESOURCE_BARRIER copyBarriers[2]{};
        copyBarriers[0].Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        copyBarriers[0].Transition={source,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_SOURCE};
        copyBarriers[1].Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        copyBarriers[1].Transition={bb,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,D3D12_RESOURCE_STATE_PRESENT,D3D12_RESOURCE_STATE_COPY_DEST};
        list->ResourceBarrier(2,copyBarriers);
        list->CopyResource(bb,source);
        const bool frameStatsReady=frameStatsCorner_>=0&&frameStats_.prepare(ctx.device(),graph.outputFormat());
        if(hasGpuOverlays||frameStatsReady){
            copyBarriers[0].Transition.StateBefore=D3D12_RESOURCE_STATE_COPY_SOURCE;
            copyBarriers[0].Transition.StateAfter=D3D12_RESOURCE_STATE_COMMON;
            copyBarriers[1].Transition.StateBefore=D3D12_RESOURCE_STATE_COPY_DEST;
            copyBarriers[1].Transition.StateAfter=D3D12_RESOURCE_STATE_RENDER_TARGET;
            list->ResourceBarrier(2,copyBarriers);
            const D3D12_CPU_DESCRIPTOR_HANDLE rtv{rtvs_->GetCPUDescriptorHandleForHeapStart().ptr+size_t(backBufferIndex)*inc_};
            const D3D12_VIEWPORT viewport{0,0,float(bufferWidth),float(bufferHeight),0,1};
            list->RSSetViewports(1,&viewport);
            if(hasGpuOverlays)overlayCompositor_.draw(list,bb,rtv,bufferWidth,bufferHeight,graph.outputFormat(),frameOverlays,false);
            if(frameStatsReady)frameStats_.draw(list,rtv,bufferWidth,bufferHeight,frameStatsCorner_);
            D3D12_RESOURCE_BARRIER done{};
            done.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            done.Transition={bb,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_PRESENT};
            list->ResourceBarrier(1,&done);
        }else{
            std::swap(copyBarriers[0].Transition.StateBefore,copyBarriers[0].Transition.StateAfter);
            std::swap(copyBarriers[1].Transition.StateBefore,copyBarriers[1].Transition.StateAfter);
            list->ResourceBarrier(2,copyBarriers);
        }
        if(probePending_&&pipeline::fenceComplete(fence,probeFenceValue_))publishLiveCoverage(hdrCurve,identity);
        liveCoverage_={};
    } else {
    D3D12_RESOURCE_BARRIER barriers[2]{};
    for(auto& b:barriers){b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;b.Transition.StateBefore=D3D12_RESOURCE_STATE_COMMON;b.Transition.Subresource=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;}
    barriers[0].Transition.pResource=source;barriers[0].Transition.StateAfter=D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    barriers[1].Transition.pResource=renderTarget;barriers[1].Transition.StateAfter=D3D12_RESOURCE_STATE_RENDER_TARGET;list->ResourceBarrier(2,barriers);
    D3D12_CPU_DESCRIPTOR_HANDLE rtv{rtvs_->GetCPUDescriptorHandleForHeapStart().ptr+size_t(copyBeforePresent_?4:backBufferIndex)*inc_};
    // PresentBlit fullscreen quad writes every pixel of the swapchain backbuffer
    // (including letterbox black at PresentBlit.hlsl:259), so ClearRenderTargetView
    // is completely redundant unless alpha-premultiplied overlay compositing is active.
    list->OMSetRenderTargets(1,&rtv,FALSE,nullptr);
    // DXGI stretches the retained buffer while the native workspace unfolds.
    // Compute contain in CURRENT client coordinates, then map back to buffer
    // coordinates so that the onscreen image keeps its aspect throughout.
    D3D12_VIEWPORT viewport{0,0,float(sink_.bufferWidth()),float(sink_.bufferHeight()),0,1};
    D3D12_RECT rect{0,0,LONG(sink_.bufferWidth()),LONG(sink_.bufferHeight())};list->RSSetViewports(1,&viewport);list->RSSetScissorRects(1,&rect);
    list->SetDescriptorHeaps(1,heaps);list->SetGraphicsRootSignature(pass_.rootSig.Get());list->SetPipelineState(blitState);
    const float rotationFlags=float(view.quarterTurns()<<6);
    const float samplingFlags=((graph.highQualityPresentation()&&highQualityScaling_)?2.0f:0.0f)+rotationFlags;
    // PresentBlit uses a contain mapping. Cancel its fit so these dimensions
    // express the exact shared display transform, including stretch/SAR/fill.
    const float inverseFit=1.0f/std::min(float(rc.right)/renderW,float(rc.bottom)/renderH);
    // Custom: static HDR curve. The present blit applies it on absolute nits just
    // before the PQ encode, so it never touches the exported or the graded frame.
    // Main HDR10/FG surfaces already contain PQ BT.2020. Decode only when
    // tuning, then encode back; disabled tuning keeps the original exact blit.
    // Display tuning also applies after RTX Video HDR converted an SDR source.
    // 抖动位：HDR 输出、且这一帧来自 P7 重建时开启。
    // 重建出的是 12 位，而交换链是 R10G10B10A2（10 位），硬件在 resolve 时截断，
    // 平滑渐变会因此出现色带。加一个亚于 1 个台阶的偏移把台阶变成人眼会平均掉的噪声。
    // The dither bit: on for HDR output when this frame came from the P7 reconstruction.
    // The reconstruction produces 12 bits and the swapchain takes 10, and the hardware
    // truncates on resolve, which leaves banding in smooth gradients. A sub-LSB offset
    // turns that step into noise the eye averages away.
    mainFlags=samplingFlags+curveFlag+(curveFlag&&graph.hdr10Output()?36.0f:0.0f)+ditherFlag;
    dims[0]=renderW;dims[1]=renderH;dims[2]=mainFlags;dims[3]=inverseFit;
    dims[4]=float(rc.right);dims[5]=float(rc.bottom);dims[6]=view.centerX;dims[7]=view.centerY;
    // The blit sees the per-frame curve when Dolby Vision follow is on; every
    // other frame (and every non-DV source) passes the user's settings through.
    dims[8]=float(effective.shadowLiftEv100)/100.0f;
    dims[9]=float(effective.shadowRangeNits);
    dims[10]=float(effective.midGrayNits);
    dims[11]=float(effective.highlightStartNits);
    {
        // The roll-off has to close at a real ceiling. Following the frame means
        // closing at the frame's own peak, so the knee is not a slope stretched
        // across the whole panel range (a 4000 nit ceiling with a 286 nit knee
        // would barely compress anything the frame actually contains). The hard
        // ceiling itself (dims[13]) stays the user's: it also anchors the mid-gray
        // gamma, so moving it would reshape the whole tone scale.
        // When the user set no hard ceiling, close the roll-off at the expansion's
        // own target instead of the 1000-nit fallback. With a display peak of
        // 1500-2000 the expansion lifts the highlight, then a 1000-nit closing point
        // compressed it straight back - the feature looked enabled and did nothing.
        float peak=effective.peakCapNits?float(effective.peakCapNits)
                                       :(doviExpansionActive?float(doviCeilingNits):1000.0f);
        const float start=float(effective.highlightStartNits);
        if(followDovi){
            float framePeak=float(engine::pqToNits(latestDovi_.maxPq));
            // The expansion lifts the frame's own highlight, so the roll-off has to
            // end at the lifted peak. Leaving it at the unexpanded peak would let the
            // follow path's narrow ceiling compress the lift back out in the very next
            // step - the table would be applied and invisible.
            if(doviExpansionActive)framePeak+=doviLiftNits;
            peak=std::min(peak,std::max(framePeak,start+1.0f));
        }
        dims[12]=std::max(1.0f,peak-start)*float(effective.rollOffPercent)/100.0f;
        dims[13]=float(effective.peakCapNits);
    }
    dims[14]=widthRatio;
    // curve1.w is the guard's envelope: the coverage probe counts samples whose
    // luminance or any channel exceeds it. max(M,T) is the brightest the picture
    // can legitimately reach (M = the RPU's own peak, T = the display's), so a
    // sample above it means the frame is not what its metadata claims. Zero keeps
    // the check off, which is what happens while the expansion is not running.
    dims[15]=doviExpansionActive?float(std::max(doviMasterNits,doviCeilingNits)):0.0f;
    // The expansion's two nits values and its whole-picture verdict in extras.z.
    // Both nits stay 0 while the expansion is off, which disables it in the shader.
    dims[16]=doviExpansionActive?float(doviMasterNits):0.0f;
    dims[17]=doviExpansionActive?float(doviCeilingNits):0.0f;
    // extras.z is CB1's whole-picture verdict. The shader expands only when it is
    // 1, so the entire frame either gets the lift or none of it does - "there is no
    // per-pixel mixture of expanded and unexpanded content". When the probe is not
    // producing samples (not yet issued, failed, or a different curve scope) the
    // guard cannot have tripped, so allow.
    dims[18]=(doviExpansionActive&&doviGuardOverflow_==0)?1.0f:0.0f;
    dims[19]=0.0f;
    if(traceDovi){
        // Gated trace: proves the per-frame curve reached the blit constants.
        // Throttled like the source-side dovi-probe so a long file stays small.
        static int doviFollowCount=0;
        if(doviFollowCount<3||doviFollowCount%200==0){
            const std::string sourceLabel=latestDovi_.profile==pipeline::kHdr10PlusProfile?"HDR10+":
                (latestDovi_.profile==0?"none":std::format("DV{}",int(latestDovi_.profile)));
            veyra::log::info("dovi-follow",std::format("n={} follow={} applied={} source={} maxPq={:.4f} smoothedMaxPq={:.4f} peakNits={:.1f} highlightStartNits={} (user={}) peakCapNits={} (user={})",
                doviFollowCount,followDovi?1:0,curveFlag!=0.0f?1:0,sourceLabel,latestDovi_.maxPq,
                // -1 means no value survived the plausibility filter (all frames claimed
                // over 4000 nits, e.g. Dolby's P10 test signal at ~10000); fall back to
                // the raw peak so the trace does not print a bare -1.0000.
                smoothedPeakPq>0.0?smoothedPeakPq:latestDovi_.maxPq,
                engine::pqToNits(smoothedPeakPq>0.0?smoothedPeakPq:latestDovi_.maxPq),effective.highlightStartNits,hdrCurve.highlightStartNits,
                effective.peakCapNits,hdrCurve.peakCapNits));
        }
        // The counter advances outside the branch, so the periodic sample fires.
        ++doviFollowCount;
    }
    list->SetGraphicsRoot32BitConstants(0,20,dims,0);
    // Custom (2026-12-01): the expansion table is a root CBV at b1, so it is bound
    // next to the constants rather than through the descriptor heap.
    if(doviTable_)list->SetGraphicsRootConstantBufferView(2,doviTable_->GetGPUVirtualAddress()+UINT64(doviTableBound_)*kDoviTableSlotBytes);
    list->SetGraphicsRootDescriptorTable(1,{pass_.heap->GetGPUDescriptorHandleForHeapStart().ptr+size_t(graph.outputIndex(slot,generated))*pass_.increment});
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);list->DrawInstanced(3,1,0,0);
    // The probe must run whenever something consumes it, not only while the
    // statistics panel is open.
    //
    // Before this, `observe` was `probeObserved_ && curveFlag`, and probeObserved_
    // is driven purely by the UI (panel visible AND both accordions open). Two
    // things silently depended on it that have nothing to do with the panel:
    //   * content-peak detection - no probe means no measurement, so
    //     hdr-compute-peak style detection was off during normal playback;
    //   * the CB1 whole-picture guard - the lines below forced
    //     doviGuardOverflow_=0 whenever the panel was closed, so dims[18] became 1
    //     for EVERY frame and the "expand all or none" verdict was bypassed.
    //
    // Now the probe runs when the curve is on OR the DV expansion is live OR the
    // panel asked for it. probeObserved_ only decides whether the counters are
    // published for display, never whether they exist.
    const bool observe=(probeObserved_||curveFlag!=0.0f||doviExpansionActive);
    const bool sameScope=probeCurve_==hdrCurve&&probeIdentity_.epoch==identity.epoch&&probeIdentity_.settingsRevision==identity.settingsRevision;
    if(!observe||!sameScope)liveCoverage_={};
    if(probePending_&&pipeline::fenceComplete(fence,probeFenceValue_))publishLiveCoverage(hdrCurve,identity);
    if(!observe)liveCoverage_={};
    const auto probeNow=std::chrono::steady_clock::now();
    if(observe&&!probePending_&&probeNow>=probeNext_&&!probeFailed_&&ensureCoverageProbe(ctx.device())){
        probeNext_=probeNow+std::chrono::milliseconds(250);
        // One descriptor per outstanding probe; never rewrite it while in flight.
        pipeline::makeSrv(ctx.device(),source,graph.outputFormat(),probePass_.heap->GetCPUDescriptorHandleForHeapStart());
        pipeline::StateTracker state;state.set(source,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        state.transition(list,source,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        state.transition(list,probeStats_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        const auto gpu=probePass_.heap->GetGPUDescriptorHandleForHeapStart();
        const auto cpu=probeCpuViews_->GetCPUDescriptorHandleForHeapStart();
        probePass_.bind(list,dims,gpu.ptr,gpu.ptr+probePass_.increment);
        const UINT zero[4]{};list->ClearUnorderedAccessViewUint({gpu.ptr+probePass_.increment},cpu,probeStats_.Get(),zero,0,nullptr);
        // Clear the content-peak histogram before the same dispatch that fills both
        // buffers. One dispatch writes stats[] and the histogram together (see
        // HdrCurveCoverage.hlsl); dispatching twice would count every sample twice.
        const bool hasHistogram=peakHistogram_&&peakHistogramReadback_;
        if(hasHistogram){
            const auto hgpu=probePass_.heap->GetGPUDescriptorHandleForHeapStart().ptr+probePass_.increment*2;
            const auto hcpu=probeCpuViews_->GetCPUDescriptorHandleForHeapStart().ptr+probePass_.increment*2;
            list->ClearUnorderedAccessViewUint({hgpu},{hcpu},peakHistogram_.Get(),zero,0,nullptr);
            state.uavBarrier(list,peakHistogram_.Get());
        }
        state.uavBarrier(list,probeStats_.Get());list->Dispatch(8,5,1);
        state.transition(list,probeStats_.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->CopyBufferRegion(probeReadback_.Get(),0,probeStats_.Get(),0,kProbeStatsBytes);
        state.transition(list,probeStats_.Get(),D3D12_RESOURCE_STATE_COMMON);
        if(hasHistogram){
            state.transition(list,peakHistogram_.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE);
            list->CopyBufferRegion(peakHistogramReadback_.Get(),0,peakHistogram_.Get(),0,kPeakHistogramBytes);
            state.transition(list,peakHistogram_.Get(),D3D12_RESOURCE_STATE_COMMON);
        }
        state.transition(list,source,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        // Restore the present state for comparisons, subtitles and provider work.
        list->SetDescriptorHeaps(1,heaps);list->SetGraphicsRootSignature(pass_.rootSig.Get());list->SetPipelineState(blitState);
        list->SetGraphicsRoot32BitConstants(0,20,dims,0);
        list->SetGraphicsRootDescriptorTable(1,{pass_.heap->GetGPUDescriptorHandleForHeapStart().ptr+size_t(graph.outputIndex(slot,generated))*pass_.increment});
        probeCurve_=hdrCurve;probeIdentity_=identity;probeIssued=true;
    }
    if(comparison&&!generated&&referencesValid){
        auto* reference=baseReference?graph.baseReference(slot):graph.sourceReference(slot);
        if(reference){
            const unsigned refIndex=slot+(baseReference?2u:0u);
            if(boundComparisonRefs_[refIndex]!=reference){
                pipeline::makeSrv(ctx.device(),reference,DXGI_FORMAT_R16G16B16A16_FLOAT,
                    {pass_.heap->GetCPUDescriptorHandleForHeapStart().ptr+size_t(pipeline::kPresentableSlots+refIndex)*pass_.increment});
                boundComparisonRefs_[refIndex]=reference;
            }
            D3D12_RESOURCE_BARRIER b{};b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;b.Transition.pResource=reference;b.Transition.Subresource=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;b.Transition.StateBefore=D3D12_RESOURCE_STATE_COMMON;b.Transition.StateAfter=D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;list->ResourceBarrier(1,&b);
            dims[2]=samplingFlags+curveFlag+(graph.hdr10Output()?4:graph.hdrOutput()?0:1)+(graph.videoHdrActive()?8:0);list->SetGraphicsRoot32BitConstants(0,20,dims,0);list->SetGraphicsRootDescriptorTable(1,{pass_.heap->GetGPUDescriptorHandleForHeapStart().ptr+size_t(pipeline::kPresentableSlots+refIndex)*pass_.increment});
            if(comparison==2)rect.right=LONG(std::clamp((rc.right*.5f+(std::clamp(split,0.0f,1.0f)-view.centerX)*renderW)*sink_.bufferWidth()/rc.right,0.0f,float(sink_.bufferWidth())));list->RSSetScissorRects(1,&rect);list->DrawInstanced(3,1,0,0);
            std::swap(b.Transition.StateBefore,b.Transition.StateAfter);list->ResourceBarrier(1,&b);
            if(veyra::log::verboseFrameLogs())veyra::log::info("comparison",std::format("real-frame source={} epoch={} revision={} reference={} mode={} split={} (same leased frame)",identity.sourceFrameId,identity.epoch,identity.settingsRevision,baseReference?"base":"input",comparison,split));
        }
    }
    const bool frameStatsReady=frameStatsCorner_>=0&&frameStats_.prepare(ctx.device(),graph.outputFormat());
    if((frameStatsReady||hasGpuOverlays)&&sink_.xess()&&!exclusionUiEnabled_&&!xessFrameStatsFailed_){
        xessFrameStatsFailed_=!ensureXessUiSurfaces(ctx.device(),bb->GetDesc());
        if(!xessFrameStatsFailed_){
            pipeline::StateTracker clean;
            clean.set(bb,D3D12_RESOURCE_STATE_RENDER_TARGET);
            clean.transition(list,bb,D3D12_RESOURCE_STATE_COPY_SOURCE);
            clean.transition(list,exclusionHudlessTarget_.Get(),D3D12_RESOURCE_STATE_COPY_DEST);
            list->CopyResource(exclusionHudlessTarget_.Get(),bb);
            clean.transition(list,exclusionHudlessTarget_.Get(),D3D12_RESOURCE_STATE_COMMON);
            clean.transition(list,bb,D3D12_RESOURCE_STATE_RENDER_TARGET);
        }
    }
    if(hasGpuOverlays)overlayCompositor_.draw(list,renderTarget,rtv,bufferWidth,bufferHeight,graph.outputFormat(),frameOverlays,false);
    overlayCorner=frameStatsReady&&!xessFrameStatsFailed_?frameStatsCorner_:-1;
    frameStats_.draw(list,rtv,bufferWidth,bufferHeight,overlayCorner);
    for(auto& b:barriers)std::swap(b.Transition.StateBefore,b.Transition.StateAfter);
    if(copyBeforePresent_)barriers[1].Transition.StateAfter=D3D12_RESOURCE_STATE_COPY_SOURCE;
    list->ResourceBarrier(2,barriers);
    if(copyBeforePresent_){
        D3D12_RESOURCE_BARRIER copy{};copy.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        copy.Transition.pResource=bb;copy.Transition.Subresource=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        copy.Transition.StateBefore=D3D12_RESOURCE_STATE_PRESENT;copy.Transition.StateAfter=D3D12_RESOURCE_STATE_COPY_DEST;
        list->ResourceBarrier(1,&copy);list->CopyResource(bb,renderTarget);
        copy.Transition.StateBefore=D3D12_RESOURCE_STATE_COPY_DEST;copy.Transition.StateAfter=D3D12_RESOURCE_STATE_PRESENT;
        barriers[1].Transition.StateBefore=D3D12_RESOURCE_STATE_COPY_SOURCE;barriers[1].Transition.StateAfter=D3D12_RESOURCE_STATE_COMMON;
        list->ResourceBarrier(1,&barriers[1]);list->ResourceBarrier(1,&copy);
    }
    }
    // Live recording reads the frame here, in this list: the source is back in
    // COMMON, and the consumer fence signalled after this list covers the read.
    bool captureRecorded=false;
    struct CaptureGuard{PresentCapture* capture;bool& recorded;~CaptureGuard(){if(recorded&&capture)capture->discarded();}} captureGuard{capture_,captureRecorded};
    static const bool traceLuma=GetEnvironmentVariableW(L"VEYRA_TEST_VFG_LUMA",nullptr,0)!=0;
    if(traceLuma&&!sink_.xess()&&!contentReadback_)contentReadback_=std::make_unique<ConsoleAimReadback>(true);
    auto* contentTap=sink_.xess()?nullptr:contentReadback_.get();
    bool contentRecorded=false;
    CaptureGuard contentGuard{contentTap,contentRecorded};
    if(capture_||contentTap){
        const uint32_t hdrMode=graph.hdrOutput()?(graph.hdr10Output()?2u:1u):0u;
        const uint32_t preferredWidth=graph.usesPreviewDisplayResolution()?graph.workWidth():graph.sourceWidth();
        const uint32_t preferredHeight=graph.usesPreviewDisplayResolution()?graph.workHeight():graph.sourceHeight();
        PresentCapture::Frame captureFrame{source,graph.outputFormat(),graph.workWidth(),graph.workHeight(),hdrMode,graph.outputDitherStep(),generated,preferredWidth,preferredHeight,graph.highQualityPresentation()};
        captureFrame.pacingOffset100ns=displaySlotOffset100ns.value_or(0);
        if(capture_)captureRecorded=capture_->record(list,captureFrame);
        if(contentTap){
            // A new blit replaces any prepared frame that did not flip.
            contentTap->discarded();
            contentRecorded=contentTap->record(list,captureFrame);
        }
    }
    // Interpolation region for the XeSS present-sink FG backend.
    // It must follow the PresentBlit view mapping (contain * zoom, view
    // center) rather than assuming the default centered view: the previous
    // exact `view == PreviewView{}` guard disabled generation forever after
    // any wheel zoom or drag, even when the user zoomed back out. The rect is
    // clipped to the window and aligned to even coordinates for the providers.
    const RECT fgRect=presentationRegion(graph.workWidth(),graph.workHeight(),rc.right,rc.bottom,sink_.bufferWidth(),sink_.bufferHeight(),view);
    const bool regionVisible=fgRect.right>fgRect.left&&fgRect.bottom>fgRect.top;
    if(auto* xess=sink_.xess()){
        static const bool testXessFailure=GetEnvironmentVariableW(L"VEYRA_TEST_XESS_PRESENT_FAILURE",nullptr,0)>0;
        if(testXessFailure){
            veyra::log::warn("backend-test","Injected XeSS tagging failure with recorded commands");xessFailed_=true;return false;
        }
        // A history break is not a user disable: the graph supplies initialized
        // zero motion in this case. Keep the current color in XeSS history so
        // the next continuous frame can interpolate without another warmup.
        const bool enabled=regionVisible&&!generated&&!comparison&&graph.presentMotion(slot)&&graph.presentDepth()&&identity.sourceFrameId!=lastXessIdentity_.sourceFrameId&&!xessGenerationSuppressed_;
        const bool reset=!graph.presentMotionValid(slot)||!xessWasEnabled_||identity.epoch!=lastXessIdentity_.epoch||identity.settingsRevision!=lastXessIdentity_.settingsRevision||graph.motionPreviousSource(slot)!=lastXessIdentity_.sourceFrameId||view.quarterTurns()!=previousXessView_.quarterTurns();
        // frameRenderTime is the provider's only independent period estimate on
        // non-Intel GPUs. Feeding present-to-present time back would include the
        // provider's own wait and lengthen the next burst (measured 2026-09-21).
        // Zero makes it infer the period from observed presents, which under
        // load fed the owner-thread Present block back into the burst spacing
        // (8.5 ms in-burst at 4X against a 16.67 ms source, review 2026-09-22).
        // Supply the real consecutive source PTS delta instead: only with valid
        // history, an identity that advanced by exactly one, increasing PTS and
        // a plausible range. Resets, skips and repeats keep zero.
        // VEYRA_DISABLE_XESS_SOURCE_TIMING restores the old zero for A/B runs.
        float elapsed=0.0f;
        static const bool sourceTiming=GetEnvironmentVariableW(L"VEYRA_DISABLE_XESS_SOURCE_TIMING",nullptr,0)==0;
        // Identity may advance by more than one across a bounded preview
        // skip (history kept); the interval the provider must bridge is then
        // the real PTS delta of the two presented sources, not zero.
        if(sourceTiming&&!reset&&lastXessPts100ns_>=0&&sourcePts100ns>lastXessPts100ns_&&
           identity.sourceFrameId>lastXessIdentity_.sourceFrameId){
            const auto delta=double(sourcePts100ns-lastXessPts100ns_)/10000;
            if(delta>=0.125&&delta<500)elapsed=float(delta);
        }
        auto* motion=graph.presentMotion(slot);
        auto* depth=graph.presentDepth();
        if(enabled){
            // Stable full-buffer interpolation avoids provider letterbox
            // reallocations. Guidance must follow the same displayed domain.
            auto* mapped=presentMotion_[slot].Get();
            pipeline::StateTracker states;
            states.transition(list,motion,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            states.transition(list,mapped,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            const auto previous=reset?view:previousXessView_;
            const auto [prevRenderW,prevRenderH]=previous.renderedSize(float(reset?rc.right:previousXessWidth_),float(reset?rc.bottom:previousXessHeight_),float(graph.workWidth()),float(graph.workHeight()));
            const float prevWidthRatio=previous.adaptiveWidthRatio(float(reset?rc.right:previousXessWidth_),
                float(reset?rc.bottom:previousXessHeight_),float(graph.workWidth()),float(graph.workHeight()));
            const bool mappedWidth=adaptiveBlit_&&(widthRatio!=1.0f||prevWidthRatio!=1.0f);
            const float mapping[20]={float(graph.workWidth()),float(graph.workHeight()),float(rc.right),float(rc.bottom),
                renderW,view.centerX,view.centerY,reset?1.0f:0.0f,
                renderH,previous.centerX,previous.centerY,float(view.quarterTurns()),
                float(reset?rc.right:previousXessWidth_),float(reset?rc.bottom:previousXessHeight_),prevRenderW,prevRenderH,
                widthRatio,1.0f/prevWidthRatio,0,0};
            const auto& motionPass=mappedWidth?adaptiveMotionPass_:presentMotionPass_;
            motionPass.bind(list,mapping,pipeline::gpuHandleOf(motionPass,slot*2).ptr,pipeline::gpuHandleOf(motionPass,slot*2+1).ptr);
            auto* objectDepth=amdObjectDepth_[slot].Get();
            const uint32_t div=objectDepth?kAmdPlaneXeSSMotionDivisor:1u;
            const auto motionW=std::max(1u,(graph.workWidth()+div-1u)/div);
            const auto motionH=std::max(1u,(graph.workHeight()+div-1u)/div);
            list->Dispatch((motionW+7)/8,(motionH+7)/8,1);
            states.transition(list,mapped,D3D12_RESOURCE_STATE_COMMON);
            states.transition(list,motion,D3D12_RESOURCE_STATE_COMMON);
            if(objectDepth){
                ID3D12Resource* mask=nullptr;
                ID3D12Resource* confidence=nullptr;
                if(amdObjectDepthEnabled_){
                    // The object's mask is in source coordinates. A cropped, padded,
                    // rotated or re-mapped view still gets the provider's far plane.
                    const bool plainView=!mappedWidth&&view.quarterTurns()==0&&
                        std::abs(view.centerX-.5f)<1e-4f&&std::abs(view.centerY-.5f)<1e-4f&&
                        std::abs(renderW-float(rc.right))<.5f&&std::abs(renderH-float(rc.bottom))<.5f;
                    if(int(plainView)!=amdObjectDepthView_){
                        veyra::log::info("amd-object-flow",plainView?"XeSS depth: plain view":"XeSS depth: flat for transformed view");
                        amdObjectDepthView_=int(plainView);
                    }
                    mask=!reset&&plainView?graph.amdObjectMask(slot):nullptr;
                    confidence=mask?graph.amdObjectConfidence(slot):nullptr;
                }
                const auto grid=mask?mask->GetDesc():D3D12_RESOURCE_DESC{};
                if(mask)states.transition(list,mask,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                if(confidence)states.transition(list,confidence,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                states.transition(list,objectDepth,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                const float depthConstants[8]={float(motionW),float(motionH),float(grid.Width),float(grid.Height),
                    float(graph.amdObjectFlowWidth()),float(graph.amdObjectFlowHeight()),mask?1.f:0.f,confidence?1.f:0.f};
                amdObjectDepthPass_.bind(list,depthConstants,pipeline::gpuHandleOf(amdObjectDepthPass_,slot*3).ptr,
                    pipeline::gpuHandleOf(amdObjectDepthPass_,slot*3+2).ptr);
                list->Dispatch((motionW+15)/16,(motionH+15)/16,1);
                states.transition(list,objectDepth,D3D12_RESOURCE_STATE_COMMON);
                if(mask)states.transition(list,mask,D3D12_RESOURCE_STATE_COMMON);
                if(confidence)states.transition(list,confidence,D3D12_RESOURCE_STATE_COMMON);
                depth=objectDepth;
            }
            // No graph work or resource reuse may occur between tagging and
            // Present. XeSS transitions from/to COMMON on this same queue.
            // This timer covers application commands, not provider execution.
            gpuTimer_.mark(list,diagnostics::GpuStage::FgBatch);
            const RECT fullBuffer{0,0,LONG(sink_.bufferWidth()),LONG(sink_.bufferHeight())};
            ID3D12Resource* ui=nullptr;
            ID3D12Resource* hudless=nullptr;
            if(exclusionUiEnabled_){
                ui=exclusionUiTarget_.Get();
                auto* sourceUi=graph.exclusionUi(slot);
                pipeline::StateTracker uiState;
                uiState.transition(list,sourceUi,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
                uiState.transition(list,ui,D3D12_RESOURCE_STATE_RENDER_TARGET);
                const D3D12_CPU_DESCRIPTOR_HANDLE uiRtv{rtvs_->GetCPUDescriptorHandleForHeapStart().ptr+size_t(5)*inc_};
                const float transparent[4]{};
                list->ClearRenderTargetView(uiRtv,transparent,0,nullptr);
                list->OMSetRenderTargets(1,&uiRtv,FALSE,nullptr);
                const D3D12_RECT all{0,0,LONG(sink_.bufferWidth()),LONG(sink_.bufferHeight())};
                list->RSSetScissorRects(1,&all);
                list->SetDescriptorHeaps(1,heaps);
                list->SetGraphicsRootSignature(pass_.rootSig.Get());list->SetPipelineState(blitState);
                auto uiDims=std::to_array(dims);uiDims[2]=mainFlags+256.f;
                list->SetGraphicsRoot32BitConstants(0,20,uiDims.data(),0);
                list->SetGraphicsRootDescriptorTable(1,{pass_.heap->GetGPUDescriptorHandleForHeapStart().ptr+
                    size_t(pipeline::kPresentableSlots+4+slot)*pass_.increment});
                list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                list->DrawInstanced(3,1,0,0);
                if(hasGpuOverlays)overlayCompositor_.draw(list,nullptr,uiRtv,bufferWidth,bufferHeight,graph.outputFormat(),frameOverlays,true);
                frameStats_.draw(list,uiRtv,bufferWidth,bufferHeight,overlayCorner);
                uiState.transition(list,sourceUi,D3D12_RESOURCE_STATE_COMMON);
                uiState.transition(list,ui,D3D12_RESOURCE_STATE_COMMON);
                hudless=exclusionHudlessTarget_.Get();
                auto* sourceHudless=graph.fgInput(slot);
                uiState.transition(list,sourceHudless,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
                uiState.transition(list,hudless,D3D12_RESOURCE_STATE_RENDER_TARGET);
                const D3D12_CPU_DESCRIPTOR_HANDLE hudlessRtv{rtvs_->GetCPUDescriptorHandleForHeapStart().ptr+size_t(6)*inc_};
                const float black[4]{0,0,0,1};
                list->ClearRenderTargetView(hudlessRtv,black,0,nullptr);
                list->OMSetRenderTargets(1,&hudlessRtv,FALSE,nullptr);
                list->RSSetScissorRects(1,&all);
                list->SetDescriptorHeaps(1,heaps);
                list->SetGraphicsRootSignature(pass_.rootSig.Get());list->SetPipelineState(blitState);
                list->SetGraphicsRoot32BitConstants(0,20,dims,0);
                list->SetGraphicsRootDescriptorTable(1,{pass_.heap->GetGPUDescriptorHandleForHeapStart().ptr+
                    size_t(pipeline::kPresentableSlots+6+slot)*pass_.increment});
                list->DrawInstanced(3,1,0,0);
                uiState.transition(list,sourceHudless,D3D12_RESOURCE_STATE_COMMON);
                uiState.transition(list,hudless,D3D12_RESOURCE_STATE_COMMON);
            }else if((overlayCorner>=0||(hasGpuOverlays&&!xessFrameStatsFailed_))&&exclusionUiTarget_&&exclusionHudlessTarget_){
                ui=exclusionUiTarget_.Get();hudless=exclusionHudlessTarget_.Get();
                pipeline::StateTracker uiState;
                uiState.transition(list,ui,D3D12_RESOURCE_STATE_RENDER_TARGET);
                const D3D12_CPU_DESCRIPTOR_HANDLE uiRtv{rtvs_->GetCPUDescriptorHandleForHeapStart().ptr+size_t(5)*inc_};
                const float transparent[4]{};
                list->ClearRenderTargetView(uiRtv,transparent,0,nullptr);
                if(hasGpuOverlays)overlayCompositor_.draw(list,nullptr,uiRtv,bufferWidth,bufferHeight,graph.outputFormat(),frameOverlays,true);
                frameStats_.draw(list,uiRtv,bufferWidth,bufferHeight,overlayCorner);
                uiState.transition(list,ui,D3D12_RESOURCE_STATE_COMMON);
            }
            if(!xess->tag(list,bb,mapped,depth,fullBuffer,true,reset,elapsed,ui,hudless)){xessFailed_=true;return false;}
            gpuTimer_.mark(list,diagnostics::GpuStage::FgBatch,true);
        }else if(!xess->tag(list,bb,motion,depth,fgRect,false,reset,elapsed)){xessFailed_=true;return false;}
        // A present that carried no NEW source frame is a repeat, not a
        // discontinuity: the provider's history is still valid, there is just
        // nothing new to interpolate from. Clearing the flag on a repeat made
        // the very next frame set reset=1, so under load the provider re-warmed
        // at the repeat rate - which is the XeSS flicker users reported
        // (2026-09-22). Only a real gap invalidates the history.
        const bool xessRepeatOnly=identity.sourceFrameId==lastXessIdentity_.sourceFrameId;
        lastXessFrame_=now;xessWasEnabled_=enabled||(xessWasEnabled_&&xessRepeatOnly);
        if(!xessRepeatOnly)lastXessIdentity_=identity;else lastXessIdentity_.epoch=identity.epoch,lastXessIdentity_.settingsRevision=identity.settingsRevision;
        if(enabled)lastXessPts100ns_=sourcePts100ns;
        previousXessView_=view;previousXessWidth_=rc.right;previousXessHeight_=rc.bottom;
    }

    gpuTimer_.mark(list,diagnostics::GpuStage::Blit,true);gpuTimer_.resolve(list);
    if(identity.sourceFrameId)ring.traceNextSubmission(commandSlot,identity,"PresentBlit",generated?"generated":"real");
    diagnostics::PresentCallTrace::mark("Inline.record blit commands");
    const bool blitSubmitted=ring.submitAndSignal(commandSlot);
    diagnostics::PresentCallTrace::mark("Inline.submit blit commands");
    if(!blitSubmitted)return false;
    overlayPendingCommit=false;overlayCompositor_.commitUploads();
    gpuTimer_.submitted(ring.lastSignaledValue());
    reflex_.blitEnd(reflexFrame);
    const bool observePresent=captureRecorded;
    if(captureRecorded){captureRecorded=false;capture_->submitted(fence,ring.lastSignaledValue());}
    const bool observeContent=contentRecorded;
    if(contentRecorded){contentRecorded=false;contentTap->submitted(fence,ring.lastSignaledValue());}
    if(probeIssued){probePending_=true;probeFenceValue_=ring.lastSignaledValue();}
    // Custom: collect the previous probe as soon as the GPU reports it complete.
    // GetCompletedValue is a plain read, so presentation never waits here.
    if(probePending_&&probeReadback_&&pipeline::fenceComplete(fence,probeFenceValue_))
        publishLiveCoverage(hdrCurve,identity);
    if(presentationQueue_)graph.presentationSubmitted(slot,fence,ring.lastSignaledValue());
    if(prepareOnly){
        lastPreblitFence_=ring.lastSignaledValue();
        prepared_={true,slot,generated,referencesValid,baseReference,comparison,split,identity,requestedView,sourcePts100ns,
            unsigned(rc.right),unsigned(rc.bottom),sink_.width(),sink_.height(),backBufferIndex,generation_,reflexFrame,
            MonitorFromWindow(window_,MONITOR_DEFAULTTONEAREST),retained,ring.lastSignaledValue(),observeContent};
        ++preblitPrepared_;
        return true;
    }
    return finishPresent(ctx,ring,presentStart,slotWaitStart,resized,resizeEnd,beginEnd,reflexFrame,generated,identity,observePresent,retained,backBufferIndex,false,displaySlotOffset100ns.has_value(),observeContent);
}
bool VideoPresenter::finishPresent(gfx::D3D12DeviceContext& ctx,gfx::CommandSlotRing& ring,std::chrono::steady_clock::time_point presentStart,double slotWaitStart,
                                   bool resized,std::chrono::steady_clock::time_point resizeEnd,std::chrono::steady_clock::time_point beginEnd,
                                   uint64_t reflexFrame,bool generated,pipeline::FrameIdentity identity,bool observePresent,const RetainedFrame& retained,
                                   unsigned backBufferIndex,bool prepared,bool retainDisplaySlot,bool observeContent){
    Status st=Status::Ok;
    lastBuffer_=backBufferIndex;hasPresented_=true;
    const auto dxgiStart=std::chrono::steady_clock::now();
    diagnostics::PresentCallTrace::mark("VideoPresenter.finishPresent entry");
    lastPresentCallHost100ns_=std::chrono::duration_cast<std::chrono::nanoseconds>(dxgiStart.time_since_epoch()).count()/100;
    reflex_.presentStart(reflexFrame,generated);
    diagnostics::PresentCallTrace::mark("Reflex.presentStart");
    const bool presented=sink_.present(st,retainDisplaySlot);
    if(observePresent)capture_->presented(presented?lastPresentCallHost100ns_:0);
    if(observeContent)contentReadback_->presented(presented?lastPresentCallHost100ns_:0);
    reflex_.presentEnd(reflexFrame,generated);
    const auto presentEnd=std::chrono::steady_clock::now();
    const auto ms=[](auto d){return std::chrono::duration<double,std::milli>(d).count();};
    const bool slow=ms(presentEnd-presentStart)>=80.0;
    if(slow||presentEnd>=nextCostLog_){
        nextCostLog_=presentEnd+std::chrono::seconds(1);
        // Display-side sample (F4, review 2026-09-22): which submissions the
        // display actually scanned out. This is still not a photon measurement.
        static const bool displayStats=GetEnvironmentVariableW(L"VEYRA_TEST_NO_DISPLAY_STATS",nullptr,0)==0;
        const auto stats=displayStats?sink_.sampleFrameStatistics():gfx::PresentSink::FrameStatisticsDelta{};
        if(stats.supported)veyra::log::info("display-stats",std::format("refreshHz={:.3f} presentCalls={} dxgiPresentCount={} refreshes={} presentRefreshDelta={} presentsAhead={} backend={} (DXGI GetFrameStatistics delta over ~1s. These counters CANNOT tell how many frames the panel actually showed: with vsync off and tearing allowed, dxgiPresentCount tracks completed Present calls, and both refresh counters just advance with the monitor. presentsAhead = submitted presents after the last shown one at the sample: the display queue under VSync; with Automatic Present(0,0) it includes frames a newer one replaces; -1 unavailable. Measuring scanout needs PresentMon. XeSS generated presents are provider-internal.)",sink_.displayRefreshHz(),stats.presents,stats.displayed,stats.refreshes,stats.displayedRefresh,stats.ahead,sink_.xess()?"XeSS":"DXGI"));
        else if(FAILED(stats.result))veyra::log::info("display-stats",std::format("unavailable hr=0x{:X} backend={}",unsigned(stats.result),sink_.xess()?"XeSS":"DXGI"));
        const auto scanout=displayStats?sink_.takeDisplayLatency():gfx::PresentSink::DisplayLatencySummary{};
        displayCompositionMode_=scanout.compositionMode;
        displayScanoutP95Ms_=scanout.samples>=10?scanout.p95Ms:-1;
        const auto liveTelemetry=displayStats?sink_.scanoutTelemetry():gfx::ScanoutTelemetry{};
        const bool vrrCapable = gfx::vrrPresentationAvailable(vrr_);
        // ADL reports FreeSync availability in this mode, without a scanout-active flag.
        const bool vrrActive = currentVrrActive();
        const bool fixedSlotCounts = !vrrActive && (!liveTelemetry.supported || liveTelemetry.fixedRefreshSlotCounters);
        if(liveTelemetry.supported&&liveTelemetry.fps>0.0){
            displayedFps_=liveTelemetry.fps;
        }else{
            displayedFps_=fixedSlotCounts&&scanout.scanoutElapsedMs>=200.0
                ? double(scanout.scanoutDisplayed)*1000.0/scanout.scanoutElapsedMs : -1.0;
        }
        lastScanoutDrops_=fixedSlotCounts?scanout.scanoutDrops:0;
        lastScanoutRepeats_=fixedSlotCounts?scanout.scanoutRepeats:0;
        sink_.setVrrActive(vrrActive);
        if(scanout.samples||scanout.compositionMode>=0||scanout.scanoutDisplayed>0||liveTelemetry.supported){
            const auto slotCount=[fixedSlotCounts](uint64_t count){return fixedSlotCounts?int64_t(count):int64_t{-1};};
            veyra::log::info("display-latency",std::format(
                "presentToScanoutP50Ms={:.3f} presentToScanoutP95Ms={:.3f} presentToScanoutMaxMs={:.3f} samples={} "
                "replacedAtLeast={} compositionMode={} refreshHz={:.3f} vrrCapable={} vrrActive={} displayedFps={:.2f} "
                "scanoutDrops={} scanoutRepeats={} (DXGI frame statistics; VRR FPS counts observed display IDs; "
                "-1 means unavailable; compositionMode 0 composed 1 overlay 2 none 3 failure)",
                scanout.p50Ms,scanout.p95Ms,scanout.maxMs,scanout.samples,slotCount(scanout.replacedAtLeast),
                scanout.compositionMode,sink_.displayRefreshHz(),vrrCapable,vrrActive,displayedFps_,
                slotCount(scanout.scanoutDrops),slotCount(scanout.scanoutRepeats)));
        }
        const double sampleSeconds = scanoutSampleAt_.time_since_epoch().count() > 0
            ? std::chrono::duration<double>(presentEnd - scanoutSampleAt_).count() : 0;
        scanoutSampleAt_ = presentEnd;
        const bool countersValid = stats.supported && !sink_.xess() && refreshQueried_
            && observedDisplayGeneration_ == displayGeneration_ && sink_.lastPresentTiming().result == S_OK;
        if (tearingDetector_.sample({sampleSeconds, refreshHz_, scanout.p50Ms, stats.refreshes,
                                     scanout.samples, stats.presents, scanoutSync_, countersValid,
                                     vrrCapable, vrrActive})) {
            tearingHint_ = ctx.adapter().isNvidia ? TearingHint::Nvidia : TearingHint::Driver;
            veyra::log::warn("display-tearing", std::format(
                "possible-immediate-flip sync={} refreshHz={:.3f} observedHz={:.3f} submittedHz={:.3f} vrrCapable={} spanSeconds={:.3f} samples={} p50Ms={:.3f} compositionMode={}",
                unsigned(scanoutSync_), refreshHz_, double(stats.refreshes) / sampleSeconds,
                double(stats.presents) / sampleSeconds, vrrCapable, tearingDetector_.seconds(),
                tearingDetector_.samples(), scanout.p50Ms, scanout.compositionMode));
        }
        const auto& timing=sink_.lastPresentTiming();
        veyra::log::info("present-cost",std::format("generated={} prepared={} preblit={}/{}/{} totalMs={:.3f} recordSubmitMs={:.3f} slotWaitMs={:.3f} dxgiMs={:.3f} slow={} source={} epoch={} backend={} resized={} resizeMs={:.3f} beginMs={:.3f} commandsMs={:.3f} beforeMs={:.3f} presentCallMs={:.3f} bufferMs={:.3f} afterMs={:.3f} hr=0x{:X} (prepared: blit submitted ahead of the deadline, this call only flipped; preblit = prepared/flipped/re-blitted)",generated,prepared,preblitPrepared_,preblitFlips_,preblitDiscards_,
            std::chrono::duration<double,std::milli>(presentEnd-presentStart).count(),
            std::chrono::duration<double,std::milli>(dxgiStart-presentStart).count(),ring.cpuWaitMilliseconds()-slotWaitStart,
            ms(presentEnd-dxgiStart),slow,identity.sourceFrameId,identity.epoch,sink_.xess()?"XeSS":"DXGI",resized,
            ms(resizeEnd-presentStart),ms(beginEnd-resizeEnd),ms(dxgiStart-beginEnd),timing.beforeMs,timing.callMs,timing.bufferMs,timing.afterMs,unsigned(timing.result)));
    }
    xessFailed_=sink_.xessFailed();if(presented)retainedFrame_=retained;return presented;
}
bool VideoPresenter::readPresentedFrameForTest(gfx::D3D12DeviceContext& ctx,gfx::CommandSlotRing& ring,sink::RgbaImage& image){
    if(presentationQueue_&&!presentationRing_.drainQueue())return false;
    if(!hasPresented_||!sink_.swapChain()||!ring.drainQueue())return false;
    Microsoft::WRL::ComPtr<ID3D12Resource> buffer;
    return SUCCEEDED(sink_.swapChain()->GetBuffer(lastBuffer_,IID_PPV_ARGS(&buffer)))&&sink::readRgba8(ctx,ring,buffer.Get(),image);
}
bool VideoPresenter::ensureCoverageProbe(ID3D12Device* device){
    if(probeStats_)return true;
    std::vector<uint8_t> cs;
    if(!pipeline::loadShaderBytes("HdrCurveCoverage.dxil",cs)||!probePass_.create(device,cs,2,1,1,16)){probeFailed_=true;return false;}
    D3D12_RESOURCE_DESC desc{};desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;desc.Width=kProbeStatsBytes;
    desc.Height=1;desc.DepthOrArraySize=desc.MipLevels=1;desc.SampleDesc.Count=1;desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    D3D12_HEAP_PROPERTIES heap{};heap.Type=D3D12_HEAP_TYPE_DEFAULT;
    HRESULT hr=device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&probeStats_));
    if(SUCCEEDED(hr)){heap.Type=D3D12_HEAP_TYPE_READBACK;desc.Flags=D3D12_RESOURCE_FLAG_NONE;hr=device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&probeReadback_));}
    if(FAILED(hr)){log::warn("present-probe",std::format("statistics unavailable hr=0x{:X}",unsigned(hr)));probeStats_.Reset();probeReadback_.Reset();probeFailed_=true;return false;}
    // The content-peak histogram, beside the counters. Same traffic shape as the
    // statistics: one small UAV buffer, copied to a readback buffer as a whole,
    // never mapped while a probe is in flight.
    {
        D3D12_RESOURCE_DESC hd{};hd.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;hd.Width=kPeakHistogramBytes;
        hd.Height=1;hd.DepthOrArraySize=hd.MipLevels=1;hd.SampleDesc.Count=1;hd.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        hd.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        D3D12_HEAP_PROPERTIES hh{};hh.Type=D3D12_HEAP_TYPE_DEFAULT;
        hr=device->CreateCommittedResource(&hh,D3D12_HEAP_FLAG_NONE,&hd,D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&peakHistogram_));
        if(SUCCEEDED(hr)){hh.Type=D3D12_HEAP_TYPE_READBACK;hd.Flags=D3D12_RESOURCE_FLAG_NONE;hr=device->CreateCommittedResource(&hh,D3D12_HEAP_FLAG_NONE,&hd,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&peakHistogramReadback_));}
        if(FAILED(hr)){log::warn("present-probe",std::format("content-peak histogram unavailable hr=0x{:X}",unsigned(hr)));peakHistogram_.Reset();peakHistogramReadback_.Reset();}
    }
    D3D12_DESCRIPTOR_HEAP_DESC views{};views.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;views.NumDescriptors=3;
    hr=device->CreateDescriptorHeap(&views,IID_PPV_ARGS(&probeCpuViews_));
    if(FAILED(hr)){log::warn("present-probe",std::format("statistics CPU descriptor failed hr=0x{:X}",unsigned(hr)));probeStats_.Reset();probeReadback_.Reset();probeFailed_=true;return false;}
    D3D12_UNORDERED_ACCESS_VIEW_DESC uav{};uav.Format=DXGI_FORMAT_R32_UINT;uav.ViewDimension=D3D12_UAV_DIMENSION_BUFFER;uav.Buffer.NumElements=kProbeStatsBytes/sizeof(uint32_t);
    device->CreateUnorderedAccessView(probeStats_.Get(),nullptr,&uav,{probePass_.heap->GetCPUDescriptorHandleForHeapStart().ptr+probePass_.increment});
    device->CreateUnorderedAccessView(probeStats_.Get(),nullptr,&uav,probeCpuViews_->GetCPUDescriptorHandleForHeapStart());
    if(peakHistogram_){
        D3D12_UNORDERED_ACCESS_VIEW_DESC hu{};hu.Format=DXGI_FORMAT_R32_UINT;hu.ViewDimension=D3D12_UAV_DIMENSION_BUFFER;hu.Buffer.NumElements=kPeakHistogramBins;
        device->CreateUnorderedAccessView(peakHistogram_.Get(),nullptr,&hu,{probePass_.heap->GetCPUDescriptorHandleForHeapStart().ptr+probePass_.increment*2});
        device->CreateUnorderedAccessView(peakHistogram_.Get(),nullptr,&hu,{probeCpuViews_->GetCPUDescriptorHandleForHeapStart().ptr+probePass_.increment*2});
    }
    log::info("present-probe",std::format("GPU statistics 64x36; readback={} bytes ({} counters + {} histogram bins), interval>=250ms, pixelReadbacks=0, additionalSubmits=0",
        kProbeStatsBytes+(peakHistogram_?kPeakHistogramBytes:0u),kProbeStatsBytes/sizeof(uint32_t),peakHistogram_?kPeakHistogramBins:0u));
    return true;
}
void VideoPresenter::publishLiveCoverage(const HdrCurveSettings& curve,pipeline::FrameIdentity identity){
    probePending_=false;
    // 2026-12-05 (merge 2.2.4): probeObserved_ must NOT gate the readback. It only
    // says whether the statistics panel is open; the samples themselves are consumed
    // by content-peak detection and the DV whole-picture guard whether or not anyone
    // is looking at the panel. Gating here threw every probe result away during
    // normal playback (panel closed), so content-peak never ran and
    // doviGuardOverflow_ stayed 0 forever - the CB1 "expand the whole frame or none
    // of it" rule was silently bypassed. Matches the comment at the call site: the
    // flag decides what is published, never whether the data exists.
    if(!probeReadback_||probeCurve_!=curve||probeIdentity_.epoch!=identity.epoch||probeIdentity_.settingsRevision!=identity.settingsRevision){liveCoverage_={};doviGuardOverflow_=0;doviGuardSamples_=0;return;}
    void* mapped=nullptr;const D3D12_RANGE read{0,kProbeStatsBytes};
    const HRESULT hr=probeReadback_->Map(0,&read,&mapped);
    if(FAILED(hr)||!mapped){log::warn("present-probe",std::format("statistics Map failed hr=0x{:X}",unsigned(hr)));liveCoverage_={};doviGuardOverflow_=0;doviGuardSamples_=0;return;}
    uint32_t counts[7]{};std::memcpy(counts,mapped,sizeof(counts));const D3D12_RANGE written{};probeReadback_->Unmap(0,&written);
    liveCoverage_={counts[0],counts[1],counts[2],counts[3],counts[0]==kProbeWidth*kProbeHeight};
    // Custom (2026-11-30): CB1's whole-picture guard verdict for this frame.
    // The expansion applies to all of the frame or none of it; a frame that
    // trips either bound must not be partly lifted.
    doviGuardOverflow_=counts[5];
    doviGuardSamples_=counts[0];
    // Custom (2026-12-01): fold the histogram into the content-peak detector.
    //
    // The detector wants per-sample luminances, but the GPU already binned them
    // (2304 samples would be a wasteful readback). Re-expand the bins into a
    // compacted sample list: each bin contributes its centre luminance repeated
    // `count` times, which is exactly what the detector's own histogram does.
    if(peakHistogramReadback_&&counts[6]>0){
        void* hmapped=nullptr;const D3D12_RANGE hread{0,kPeakHistogramBytes};
        if(SUCCEEDED(peakHistogramReadback_->Map(0,&hread,&hmapped))&&hmapped){
            const auto* bins=static_cast<const uint32_t*>(hmapped);
            static thread_local std::vector<double> expanded;
            expanded.clear();
            expanded.reserve(pipeline::kPeakDetectSamples);
            for(unsigned b=0;b<kPeakHistogramBins&&expanded.size()<size_t(pipeline::kPeakDetectSamples);++b){
                if(!bins[b])continue;
                const double pq=double(b)/double(kPeakHistogramBins-1);
                const double nits=pipeline::pqToNits(pq);
                const unsigned n=std::min<unsigned>(bins[b],unsigned(pipeline::kPeakDetectSamples-expanded.size()));
                expanded.insert(expanded.end(),n,nits);
            }
            const D3D12_RANGE hwritten{};peakHistogramReadback_->Unmap(0,&hwritten);
            if(!expanded.empty()){
                const auto result=contentPeak_.frame(expanded.data(),int(expanded.size()));
                if(result.valid){
                    contentPeakNits_=result.smoothedPeakNits;
                    contentPeakKnown_=result.smoothedPeakNits>0.0;
                    // One line per probe is too noisy for a 250 ms probe; report on
                    // the first measurement after a reset and whenever it moves by
                    // more than 20%, which is what a scene change looks like.
                    const bool moved=contentPeakLoggedNits_<=0.0
                        ||result.smoothedPeakNits>contentPeakLoggedNits_*1.2
                        ||result.smoothedPeakNits<contentPeakLoggedNits_/1.2;
                    if(moved&&veyra::log::verboseFrameLogs()){
                        veyra::log::info("content-peak",std::format(
                            "scene peak={:.1f} nit raw={:.1f} samples={} (percentile={} smoothing={} frames; display peak is unchanged, only the curve's reference moves)",
                            result.smoothedPeakNits,result.framePeakNits,result.samples,
                            contentPeak_.settings().percentile,contentPeak_.settings().smoothingFrames));
                        contentPeakLoggedNits_=result.smoothedPeakNits;
                    }
                }
            }
        }
    }
    // A real black frame has samples with zero events and is valid.
}

void VideoPresenter::close(){
    prepared_.valid=false;
    regionCheckedAt_={};windowOccluded_=false;
    tearingDetector_.resetWindow();scanoutSampleAt_={};observedDisplayGeneration_=0;
    metadataSent_=false;metadataDirty_=false;lastMetadata_={};sourceMetadata_={};metadataAttempt_={};
    hdrPeakInfo_={};
    refreshMonitor_=nullptr;refreshHz_=0;vrr_={};refreshQueried_=false;vrrSync_=false;displayStateSerial_=0;vrrConfirmAt_.reset();
    displayCompositionMode_=-1;displayScanoutP95Ms_=-1;displayedFps_=-1.0;lastScanoutDrops_=0;lastScanoutRepeats_=0;
    
    retainedFrame_.reset();
    xessInputId_=0;xessWork_={};xessWorkPosition_=0;
    reflex_.close();reflexFrame_=reflexInputFrame_=0;
    if(presentationRing_.initialized())presentationRing_.drainQueue();
    if(contentReadback_){contentReadback_->discarded();contentReadback_->collectCompleted();}
    // Drain the presenting queue (including shared-queue XeSS work) and release
    // the swapchain BEFORE releasing any D3D12 resources referenced by command lists (#169).
    sink_.shutdown();
    hasPresented_=false;gpuTimer_.close();compositeTarget_.Reset();exclusionUiTarget_.Reset();exclusionHudlessTarget_.Reset();exclusionUiEnabled_=false;copyBeforePresent_=copyEligible_=false;rtvs_.Reset();
    // The expansion table is an UPLOAD heap resource with a live mapping; unmap
    // before releasing it, or the next chain leaks both.
    if(doviTable_){doviTable_->Unmap(0,nullptr);doviTable_.Reset();}
    doviTableMapped_=nullptr;doviTableSlot_=doviTableBound_=0;doviExpansionLive_=false;
    doviPlan_={};doviPreviousPlan_={};doviPlanTemporal_=false;
    peakHistogram_.Reset();peakHistogramReadback_.Reset();contentPeak_.reset();contentPeakNits_=0.0;contentPeakKnown_=false;contentPeakLoggedNits_=0.0;contentPeakSkippedLogged_=false;doviGuardOverflow_=0;doviGuardSamples_=0;
    probeStats_.Reset();probeReadback_.Reset();probeCpuViews_.Reset();probePass_={};probePending_=false;probeFailed_=false;probeNext_={};probeCurve_={};probeIdentity_={};liveCoverage_={};pass_={};frameStats_.resetPass();overlayCompositor_.reset();boundComparisonRefs_={};
    adaptiveBlit_.Reset();adaptiveMotionPass_={};adaptivePassesAttempted_=false;
    presentMotionPass_={};presentMotion_={};previousXessWidth_=previousXessHeight_=0;
    amdObjectDepthPass_={};amdObjectDepth_={};amdObjectDepthEnabled_=false;amdObjectDepthView_=-1;
    presentationRing_.shutdown();presentationFence_.Reset();presentationQueue_.Reset();
    lastPreblitFence_=orderedPreblitFence_=0;orderedPreblitQueue_=nullptr;
    if(presentationEvent_){CloseHandle(presentationEvent_);presentationEvent_=nullptr;}
    presentationDevice_=nullptr;presentationFormat_=DXGI_FORMAT_UNKNOWN;window_=nullptr;temporarySurface_=nullptr;
}
void VideoPresenter::startDisplayState(){
    displayCompositionMode_=-1;displayScanoutP95Ms_=-1;displayedFps_=-1.0;lastScanoutDrops_=0;lastScanoutRepeats_=0;
    // A new presentation chain (session start): the monitor's stored state
    // applies at once and is checked once more in the background; without one
    // the first configuration waits up to 100 ms for the first answer.
    if(!displayStates_||!window_)return;
    const auto monitor=MonitorFromWindow(window_,MONITOR_DEFAULTTONEAREST);
    refreshMonitor_=monitor;displayGeneration_=displayStates_->generation();
    auto state=displayStates_->state(monitor);
    const bool cached=state.has_value();
    displayStates_->request(window_,"session-start",cached);
    if(!cached)state=displayStates_->wait(monitor,std::chrono::milliseconds(100));
    if(state)applyDisplayState(*state);
    veyra::log::info("display-query",std::format("presentation chain start monitor=0x{:X} cached={} answered={} (read again only on events, never on a timer)",
        reinterpret_cast<uintptr_t>(monitor),cached,state.has_value()));
}
void VideoPresenter::applyDisplayState(const DisplayState& state){
    if(state.monitor!=refreshMonitor_)return;
    const auto hz=state.refreshHz;const auto& vrr=state.vrr;
    if (!refreshQueried_ || std::abs(hz - refreshHz_) > 0.5 || vrr != vrr_
        || observedDisplayGeneration_ != state.generation) {
        tearingDetector_.resetWindow();
        scanoutSampleAt_ = {};
        displayCompositionMode_=-1;displayScanoutP95Ms_=-1;displayedFps_=-1.0;lastScanoutDrops_=0;lastScanoutRepeats_=0;
    }
    observedDisplayGeneration_ = state.generation;
    if(refreshQueried_&&std::abs(hz-refreshHz_)>0.5)veyra::log::info("display-refresh",std::format("monitor refresh={:.3f} Hz (was {:.3f}; window moved or display mode changed)",hz,refreshHz_));
    refreshHz_=hz;sink_.setDisplayRefreshHz(hz);
    if(!(vrr==vrr_)||!refreshQueried_)veyra::log::info("display-vrr",std::format("level={} known={} monitorSupportsVrr={} currentlyCapable={} trueGsync={} capsKnown={} possible={} requested={} active={} displayInVrrMode={} indicator={} simulated={} driver={} status={} refreshHz={:.3f} (NVIDIA G-SYNC / G-SYNC Compatible or AMD FreeSync state of the window's monitor; read-only monitor query, per-application setup is a separate explicit action)",gfx::vrrLevel(vrr),vrr.known,vrr.supportsVrr,vrr.currentlyCapable,vrr.trueGsync,vrr.capsKnown,vrr.possible,vrr.requested,vrr.enabled,vrr.inVrrMode,vrr.indicator,vrr.simulated,vrr.amd?"amd":"nvidia",vrr.status,hz));
    vrr_=vrr;refreshQueried_=true;displayStateSerial_=state.serial;
    sink_.setVrrActive(currentVrrActive());
}
double VideoPresenter::displayRefreshHz(){
    if(!window_)return 0;
    if(!displayStates_)return refreshHz_;
    const auto monitor=MonitorFromWindow(window_,MONITOR_DEFAULTTONEAREST);
    const char* reason="presenter";
    if(monitor!=refreshMonitor_){
        // Never apply the previous monitor's VRR/cap to a moved window; its own
        // stored state (an earlier visit) applies at once when there is one.
        refreshMonitor_=monitor;refreshHz_=0;vrr_={};refreshQueried_=false;displayStateSerial_=0;reason="monitor-change";
        sink_.setVrrActive(currentVrrActive());
        tearingDetector_.resetWindow();scanoutSampleAt_={};displayCompositionMode_=-1;displayScanoutP95Ms_=-1;displayedFps_=-1.0;lastScanoutDrops_=0;lastScanoutRepeats_=0;
    }
    if(const auto generation=displayStates_->generation();generation!=displayGeneration_){displayGeneration_=generation;reason="display-change";}
    // request() starts a query only when this monitor's state is stale or
    // missing, so calling it every loop costs a lock and a lookup.
    if(vrrConfirmAt_&&std::chrono::steady_clock::now()>=*vrrConfirmAt_){vrrConfirmAt_.reset();displayStates_->request(window_,"vrr-confirm",true);}
    else displayStates_->request(window_,reason);
    if(const auto state=displayStates_->state(monitor);state&&state->serial!=displayStateSerial_)applyDisplayState(*state);
    return refreshHz_;
}
PresentationSettings VideoPresenter::configurePresentation(gfx::D3D12DeviceContext& ctx,PresentationSettings requested,bool fg,std::wstring& status){
    prepared_.valid=false;   // pacing, latency or the chain may change under a prepared blit
    if (scanoutSync_ != requested.display || scanoutFullscreen_ != requested.fullscreen) {
        tearingDetector_.resetWindow();
        scanoutSampleAt_ = {};
        displayCompositionMode_=-1;displayScanoutP95Ms_=-1;displayedFps_=-1.0;lastScanoutDrops_=0;lastScanoutRepeats_=0;
        scanoutSync_ = requested.display;
        scanoutFullscreen_ = requested.fullscreen;
    }
    // The NVIDIA choice only runs on an NVIDIA adapter, where it implies the
    // low queue. Another adapter keeps the plain switch's value; the UI retains
    // the choice for the next NVIDIA session (syncNvidiaLowLatencyQueue).
    if (highQualityScaling_ != requested.highQualityScaling) {
        highQualityScaling_ = requested.highQualityScaling;
        retainedFrame_.reset();
    }
    const bool nvidia=ctx.adapter().isNvidia;
    if(!nvidia)requested.nvidiaLowLatency=NvidiaLowLatency::Off;
    else if(requested.nvidiaLowLatency!=NvidiaLowLatency::Off)requested.enabled=true;
    bool wanted=requested.hdrFgCompatibility&&copyEligible_;
    wchar_t copyOverride[4]{};
    if(GetEnvironmentVariableW(L"VEYRA_TEST_HDR_PRESENT_COPY",copyOverride,4)&&copyOverride[1]==L'\0'){
        if(copyOverride[0]==L'0')wanted=false;
        // Only bounded regression tests may force the copy path on SDR.
        else if(copyOverride[0]==L'1'&&!sink_.xess())wanted=true;
    }
    if(wanted!=copyBeforePresent_){
        // Switching is infrequent and runs on the presentation owner thread.
        // Drain once before changing the target, never in the per-frame path.
        if(presentationRing_.initialized()&&!presentationRing_.drainQueue()){
            veyra::log::warn("present-copy","compatibility switch deferred: presentation queue drain failed");
        }else{
            copyBeforePresent_=wanted;
            if(wanted&&!refresh(ctx.device())){
                copyBeforePresent_=false;
                veyra::log::warn("present-copy","compatibility target setup failed; retaining direct presentation");
            }
            if(!copyBeforePresent_)compositeTarget_.Reset();
            veyra::log::info("present-copy",std::format("requested={} eligible={} enabled={} (user preference; switch drains once)",requested.hdrFgCompatibility,copyEligible_,copyBeforePresent_));
        }
    }
    const bool reflexDisabled=reflex_.disable();reflexFrame_=reflexInputFrame_=0;
    const bool followDisplay=requested.outputRate==OutputRateMode::FollowDisplay;
    if(followDisplay){
        const double hz=displayRefreshHz();
        if(hz>=1.0&&std::isfinite(hz)){requested.outputRate=OutputRateMode::Custom;requested.customFps=hz;}
        else requested.outputRate=OutputRateMode::Off;
    }
    auto effective=requested;
    effective.hdrFgCompatibility=copyBeforePresent_;
    effective.highQualityScaling=highQualityScaling_;
    std::wstring capNotice;
    if((xessActive())&&requested.outputRate!=OutputRateMode::Off){
        // Provider owns generated Present calls. Capping our real-frame input
        // would change the source cadence, not cap its final output.
        effective.outputRate=OutputRateMode::Off;
        capNotice=L"此补帧提供方暂不支持独立输出限帧，已保留设置";
    }
    // A VRR request or a G-SYNC display already active with application FG
    // uses an ordered one-deep flip queue. Present(0,0) can discard the frame
    // ahead of it even when the GPU and media clock are keeping up.
    displayRefreshHz();
    const bool wasVrrSync=vrrSync_;
    vrrSync_=vrrSyncWanted(requested,vrr_,fg&&!xessActive());
    sink_.setVrrActive(currentVrrActive());
    // VRR presentation just started: ask the driver once more whether it runs.
    if(vrrSync_&&!wasVrrSync)vrrConfirmAt_=std::chrono::steady_clock::now()+std::chrono::seconds(3);
    if(vrrSync_){requested.display=DisplaySync::Vsync;effective.display=DisplaySync::Vsync;}
    // Never silently force DXGI_PRESENT_ALLOW_TEARING on non-VRR or unconfirmed displays
    // under Automatic sync: tearing is only enabled when the user explicitly selects Tearing
    // (the previous `!vrrSync_` fallback had inverted logic and enabled tearing on fixed-refresh monitors).
    const bool vsync=presentationVsync(requested),tearing=presentationTearing(requested);
    providerOwnedPresentation_=xessActive();
    // The interface translates this line piece by piece at " · " and "；"
    // (UiLanguage), so every piece is its own catalog entry without separators.
    const auto join=[](std::initializer_list<std::wstring> pieces){
        std::wstring line;
        for(const auto& piece:pieces)if(!piece.empty())line+=(line.empty()?L"":L" · ")+piece;
        return line;
    };
    const std::wstring syncMode=vrrSync_?L"显示同步：自动 + 可变刷新":requested.display==DisplaySync::Automatic?L"显示同步：自动":vsync?L"显示同步：垂直同步":L"显示同步：允许撕裂";
    const std::wstring syncDetail=!vrrSync_&&requested.display==DisplaySync::Automatic
        ?L"不撕裂，也不等待垂直同步（延迟最低）":L"";
    if(!reflexDisabled){effective.enabled=false;effective.nvidiaLowLatency=NvidiaLowLatency::Off;sink_.configurePacing(false,vsync,tearing);status=join({L"英伟达低延迟撤销失败，请关闭视频后重试",syncMode,syncDetail});return effective;}
    if(xessActive()){
        // The provider owns Present for its generated frames, so neither the
        // latency waiter nor an output cap can reach them. Only the DXGI VSync
        // bit still applies (XeSS accepts it on the proxy chain).
        effective.enabled=false;
        effective.nvidiaLowLatency=NvidiaLowLatency::Off;
        providerOwnedPresentation_=true;
        sink_.configurePacing(false,vsync,tearing);
        status=join({L"XeSS 提供方自行调度：英伟达低延迟与输出上限不生效，选择已保留",syncMode,syncDetail});
        return effective;
    }
    providerOwnedPresentation_=false;
    // Only explicit VSync can queue presents behind the display, so only VSync
    // keeps a one-deep display queue, and the engine really waits for it: it
    // acquires the latency object before reading the next capture frame
    // (without frame generation) and before every present, so no frame sits
    // in DXGI's queue. Before latency-min B3 VSync set latency 1 without
    // anyone waiting, which does not limit the queue (7 frames in the DXGI
    // probe; DLSS 6X on 320 Hz 12.2/18.4 ms present->scanout, field: "twice
    // 1.4.4's latency" on a 60 Hz panel, 2026-10-01). Automatic replaces an
    // unshown frame and Tearing never waits: acquiring the latency object
    // there would throttle presents to the refresh, the wait they avoid.
    const bool paced=vsync&&sink_.configurePacing(true,vsync,tearing);
    const bool restored=paced||sink_.configurePacing(false,vsync,tearing);
    const std::wstring queue=paced?(vrrSync_?L"可变刷新：超过屏幕最高刷新时只排 1 帧":L"垂直同步：屏幕队列 1 帧，读帧前等待刷新"):vsync?L"垂直同步：屏幕队列控制不可用":restored?L"":L"显示队列恢复失败";
    std::wstring cap;
    if(followDisplay)cap=std::format(L"输出上限：跟随显示器 {:.0f} Hz",requested.customFps);
    else if(requested.outputRate==OutputRateMode::Custom)cap=std::format(L"输出上限：{:.3f} FPS",requested.customFps);
    else cap=L"输出上限：关闭";
    if(!requested.enabled){status=join({nvidia?L"英伟达低延迟：关":L"",queue,syncMode,syncDetail,effective.outputRate==OutputRateMode::Custom?cap:L"",capNotice});return effective;}
    // Source cadence owns Sleep. Generated/copy work on the presentation queue
    // carries out-of-band markers, never another source-frame Sleep.
    std::wstring latency=L"低延迟队列：已开启";
    if(requested.nvidiaLowLatency!=NvidiaLowLatency::Off){
        // Never Boost, also not for the UltraLow capture profile (see PresentationSettings.h).
        if(reflex_.enable(ctx.device(),fg,presentationQueue_.Get()))
            latency=L"英伟达低延迟：开（已启用）";
        else{effective.nvidiaLowLatency=NvidiaLowLatency::Off;latency=L"英伟达低延迟不可用，当前使用低排队（详见日志）";}
    }
    status=join({latency,cap,queue,syncMode,syncDetail});
    return effective;
}
Microsoft::WRL::ComPtr<ID3D12Resource> VideoPresenter::presentedResourceForTest() {
    Microsoft::WRL::ComPtr<ID3D12Resource> buffer;
    if(presentationQueue_&&!presentationRing_.drainQueue())return buffer;
    if(hasPresented_&&sink_.swapChain())sink_.swapChain()->GetBuffer(lastBuffer_,IID_PPV_ARGS(&buffer));
    return buffer;
}

// Optional HDR10 metadata hint. Windows/monitors may ignore it; the curve itself
// is applied to pixels independently. Cache only accepted swapchain state.
void VideoPresenter::applyHdrMetadata(pipeline::EnhanceGraph& graph,const HdrMetadataSettings& m,const HdrCurveSettings& resolvedCurve,pipeline::FrameIdentity identity) {
    const auto& src=graph.sourceColor();
    sourceMetadata_.observe(identity.epoch,src.isHdrPath(),src.hdrMasteringPeakNits,src.hdrMaxCllNits,src.hdrMaxFallNits);
    // An SDR clip carries no HDR metadata, so resolving it would report the generic
    // HDR10 fallback (1000 nit) as if it were measured. Treat that as "no hint" and
    // clear instead - unless the user forced values, which stays their explicit call.
    const bool forced=m.masteringPeakNits||m.maxCllNits||m.maxFallNits;
    const bool hint=m.enabled&&graph.hdr10Output()&&(src.isHdrPath()||forced);
    if(!hint&&!metadataSent_)return;
    auto* chain=sink_.swapChain4();
    if(!chain)return;
    const auto now=std::chrono::steady_clock::now();
    if(!hint){
        if(metadataSent_&&now-metadataAttempt_>=std::chrono::seconds(2)){
            metadataAttempt_=now;
            const HRESULT hr=chain->SetHDRMetaData(DXGI_HDR_METADATA_TYPE_NONE,0,nullptr);
            log::info("hdr-metadata",std::format("clear swapchain metadata hr=0x{:08X}",unsigned(hr)));
            if(SUCCEEDED(hr)){metadataSent_=false;metadataDirty_=false;metadataAttempt_={};}
        }
        return;
    }
    DXGI_HDR_METADATA_HDR10 md{};
    // BT.2020 primaries and D65 in DXGI's 1/50000 units.
    md.RedPrimary[0]=35400;md.RedPrimary[1]=14600;
    md.GreenPrimary[0]=8500;md.GreenPrimary[1]=39850;
    md.BluePrimary[0]=6550;md.BluePrimary[1]=2300;
    md.WhitePoint[0]=15635;md.WhitePoint[1]=16450;
    // ① Output-aware: describe what the curve actually produces, not the source.
    auto light=resolveHdrMetadataLuminance(m,sourceMetadata_);
    if(resolvedCurve.enabled&&resolvedCurve.peakCapNits){light.cll=std::min(light.cll,resolvedCurve.peakCapNits);light.fall=std::min(light.fall,light.cll);}
    md.MaxMasteringLuminance=light.peak;md.MinMasteringLuminance=light.minX10000;
    md.MaxContentLightLevel=uint16_t(light.cll);md.MaxFrameAverageLightLevel=uint16_t(light.fall);
    if(metadataSent_&&!metadataDirty_&&std::memcmp(&lastMetadata_,&md,sizeof(md))==0)return;
    if(now-metadataAttempt_<std::chrono::seconds(2))return;
    const HRESULT hr=chain->SetHDRMetaData(DXGI_HDR_METADATA_TYPE_HDR10,sizeof(md),&md);
    log::info("hdr-metadata",std::format("SetHDRMetaData hr=0x{:08X} masteringPeak={} minX10000={} maxCLL={} maxFALL={} epoch={} (swapchain hint; monitor delivery unverified)",
        unsigned(hr),md.MaxMasteringLuminance,md.MinMasteringLuminance,md.MaxContentLightLevel,md.MaxFrameAverageLightLevel,identity.epoch));
    if(SUCCEEDED(hr)){
        lastMetadata_=md;metadataSent_=true;metadataDirty_=false;metadataAttempt_={};
    }else{
        metadataAttempt_=now;
    }
}

}
