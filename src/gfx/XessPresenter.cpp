#include "veyra/gfx/XessPresenter.h"
#include "veyra/diagnostics/CpuStallTrace.h"
#include "veyra/Log.h"
#include "veyra/RuntimePaths.h"
#include "veyra/gfx/XessMfgUnlock.h"
#include "veyra/gfx/XessPacing.h"
#include <atomic>
#ifdef VEYRA_HAS_XESS
#include <xess_fg/xefg_swapchain_d3d12.h>
#include <xess_fg/xefg_swapchain_debug.h>
#include <xell/xell_d3d12.h>
#include <mutex>
#include <wrl/client.h>
#endif

namespace {
std::atomic<uint64_t> nextTraceInstance{0};
#ifdef VEYRA_HAS_XESS
// Native and modified sessions can share the same module during an adapter switch.
enum class ProviderMode { Stock, Intel, Unlocked };
std::mutex providerModeMutex;
unsigned nativeContexts=0, unlockedContexts=0, legacyContexts=0;

uint32_t renderVendor(ID3D12Device* device) {
    Microsoft::WRL::ComPtr<IDXGIFactory4> factory;
    Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
    DXGI_ADAPTER_DESC1 desc{};
    if(!device||FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))||
        FAILED(factory->EnumAdapterByLuid(device->GetAdapterLuid(),IID_PPV_ARGS(&adapter)))||
        FAILED(adapter->GetDesc1(&desc)))return 0;
    return desc.VendorId;
}
#endif
int64_t traceHost(){return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()/100;}
// Local wide->narrow for log lines (the presenter's detail strings are wide).
std::string narrowDetail(const std::wstring& value){
    if(value.empty())return {};
    const int length=WideCharToMultiByte(CP_UTF8,0,value.c_str(),int(value.size()),nullptr,0,nullptr,nullptr);
    if(length<=0)return {};
    std::string text(size_t(length),'\0');
    WideCharToMultiByte(CP_UTF8,0,value.c_str(),int(value.size()),text.data(),length,nullptr,nullptr);
    return text;
}
}

namespace veyra::gfx {
struct XessPresenter::Impl {
    const bool testTraceEnabled=GetEnvironmentVariableW(L"VEYRA_TEST_TRACE_XESS",nullptr,0)>0;
    bool traceEnabled() const {return testTraceEnabled||diagnostics::privateFrameTraceActive();}
    const uint64_t traceInstance=++nextTraceInstance;
    pipeline::FrameIdentity traceIdentity{};
    uint32_t preparationCycle=0;
    // Presents whose source was prepared in another XeLL cycle (the next
    // cycle's sleep then ran inside Present). latency-min B1 keeps it 0.
    uint64_t cycleMismatches=0;
    int64_t presentBegin=0;
    uint64_t generated=0,presented=0;
    uint32_t requestedGenerated=0;   // generated frames requested by the user (0 = 2X stock)
    uint32_t maxInterpolations=1;    // runtime-reported ceiling on the current device
#ifdef VEYRA_HAS_XESS
    ProviderMode mode=ProviderMode::Stock;
    bool usesLegacyState=false;
    HMODULE fgDll=nullptr,llDll=nullptr;
    xefg_swapchain_handle_t fg=nullptr;
    xell_context_handle_t ll=nullptr;
    uint32_t id=0,nextId=0;
    void record(diagnostics::TraceKind kind,uint32_t cycle,int64_t begin,int64_t end,uint32_t count=0){
        diagnostics::FrameTraceEvent event;
        event.kind=kind;event.host100ns=end;
        if(kind!=diagnostics::TraceKind::XessSleep)event.identity=traceIdentity;
        event.providerInstance=traceInstance;event.providerCycle=cycle;
        event.preparationCycle=kind==diagnostics::TraceKind::XessSleep?0:preparationCycle;
        event.presentBeginHost=begin;event.presentEndHost=end;
        event.milliseconds=double(end-begin)/10000;event.count=count;
        if(testTraceEnabled)Logger::instance().recordFrame(event);
        else diagnostics::recordPrivateFrame(event);
    }
    bool cycleOpen=false,renderSubmitStarted=false,renderSubmitEnded=false;
#define XESS_PROC(name) decltype(&name) name##Fn=nullptr
    XESS_PROC(xefgSwapChainD3D12CreateContext);
    XESS_PROC(xefgSwapChainD3D12GetProperties);
    XESS_PROC(xefgSwapChainGetProperties);
    XESS_PROC(xefgSwapChainSetNumInterpolatedFrames);
    XESS_PROC(xefgSwapChainD3D12InitFromSwapChain);
    XESS_PROC(xefgSwapChainD3D12InitFromSwapChainDesc);
    XESS_PROC(xefgSwapChainD3D12GetSwapChainPtr);
    XESS_PROC(xefgSwapChainD3D12TagFrameResource);
    XESS_PROC(xefgSwapChainTagFrameConstants);
    XESS_PROC(xefgSwapChainSetEnabled);
    XESS_PROC(xefgSwapChainSetPresentId);
    XESS_PROC(xefgSwapChainGetLastPresentStatus);
    XESS_PROC(xefgSwapChainSetLatencyReduction);
    XESS_PROC(xefgSwapChainDestroy);
    XESS_PROC(xellD3D12CreateContext);
    XESS_PROC(xellDestroyContext);
    XESS_PROC(xellSetSleepMode);
    XESS_PROC(xellSleep);
    XESS_PROC(xellAddMarkerData);
#undef XESS_PROC
    bool check(int result,const char* operation,bool always=false){
        if(result!=0||always||log::verboseFrameLogs())log::info("xess-fg",std::format("{} result={} presentId={}",operation,result,id));
        return result>=0;
    }
    bool marker(xell_latency_marker_type_t m,uint32_t frameId){
        const auto result=xellAddMarkerDataFn(ll,frameId,m);
        if(result!=0||log::verboseFrameLogs())log::info("xess-fg",std::format("XeLL marker type={} frameId={} result={} presentId={}",int(m),frameId,int(result),id));
        return result>=0;
    }
    bool marker(xell_latency_marker_type_t m){return marker(m,id);}
    ~Impl(){
        if(fg&&xefgSwapChainDestroyFn)check(xefgSwapChainDestroyFn(fg),"Destroy",true);
        if(ll&&xellDestroyContextFn)check(xellDestroyContextFn(ll),"XeLL destroy",true);
        bool releaseLegacy=false;
        {
            std::lock_guard lock(providerModeMutex);
            if(usesLegacyState&&legacyContexts>0){
                --legacyContexts;
                releaseLegacy=(legacyContexts==0);
            }
            if(mode==ProviderMode::Intel&&nativeContexts>0)--nativeContexts;
            else if(mode==ProviderMode::Unlocked&&unlockedContexts>0)--unlockedContexts;
        }
        // Intel's native session does not own either legacy hook; release only when last legacy context closes.
        if(releaseLegacy){XessMfgUnlock::release();XessPacing::release();}
        if(fgDll)FreeLibrary(fgDll);if(llDll)FreeLibrary(llDll);
    }
#endif
};
XessPresenter::XessPresenter():p_(std::make_unique<Impl>()){}
XessPresenter::~XessPresenter()=default;
bool XessPresenter::initialize(ID3D12Device* device,ID3D12CommandQueue* queue,IDXGIFactory2* factory,HWND window,const DXGI_SWAP_CHAIN_DESC1& desc,IDXGISwapChain3** swapchain,uint32_t fgMultiplier,bool lowLatencySleep,uint32_t adapterVendorId){
    return prepare(device,fgMultiplier,lowLatencySleep,false,adapterVendorId)&&bindSwapChain(queue,factory,window,desc,swapchain);
}
bool XessPresenter::prepare(ID3D12Device* device,uint32_t fgMultiplier,bool lowLatencySleep,bool buildPipelines,uint32_t adapterVendorId){
    if(GetEnvironmentVariableW(L"VEYRA_TEST_XESS_INIT_FAILURE",nullptr,0)){
        log::warn("xess-fg","test-only initialization rejection; runtime not loaded");return false;
    }
#ifdef VEYRA_HAS_XESS
    auto& p=*p_;const auto root=runtime::localDataDirectory()/"intel"/"experimental";
    if(!adapterVendorId)adapterVendorId=renderVendor(device);
    const bool intel=adapterVendorId==0x8086;
    p.requestedGenerated=fgMultiplier>1?fgMultiplier-1:0;
    if(!adapterVendorId&&p.requestedGenerated>1){
        log::warn("xess-mfg","render adapter could not be identified for multi-frame generation");
        return false;
    }
    {
        std::lock_guard lock(providerModeMutex);
        if(intel||p.requestedGenerated>1){
            if(intel?unlockedContexts!=0:nativeContexts!=0){
                log::warn("xess-mfg","active XeSS context uses a different provider mode");
                return false;
            }
            if(intel){++nativeContexts;p.mode=ProviderMode::Intel;}
            else{++unlockedContexts;p.mode=ProviderMode::Unlocked;}
        }
        p.usesLegacyState=!intel;
        if(p.usesLegacyState)++legacyContexts;
    }
    auto load=[&](const wchar_t* name){auto path=std::filesystem::absolute(root/name);
        auto module=LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_APPLICATION_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
        if(module){HMODULE pinned=nullptr;GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(module),&pinned);}
        log::info("xess-fg",std::format("load {} result={} win32={}",veyra::runtime::pathUtf8(path),module!=nullptr,module?0:GetLastError()));return module;};
    p.llDll=load(L"libxell.dll");if(!p.llDll)return false;
    p.fgDll=load(L"libxess_fg.dll");if(!p.fgDll)return false;
#define LOAD(module,name) p.name##Fn=reinterpret_cast<decltype(p.name##Fn)>(GetProcAddress(p.module,#name));if(!p.name##Fn){log::error("xess-fg","missing export " #name);return false;}
    LOAD(fgDll,xefgSwapChainD3D12CreateContext)
    LOAD(fgDll,xefgSwapChainD3D12GetProperties)
    LOAD(fgDll,xefgSwapChainGetProperties)
    LOAD(fgDll,xefgSwapChainSetNumInterpolatedFrames)
    LOAD(fgDll,xefgSwapChainD3D12InitFromSwapChain)
    LOAD(fgDll,xefgSwapChainD3D12InitFromSwapChainDesc)
    LOAD(fgDll,xefgSwapChainD3D12GetSwapChainPtr)
    LOAD(fgDll,xefgSwapChainD3D12TagFrameResource)
    LOAD(fgDll,xefgSwapChainTagFrameConstants)
    LOAD(fgDll,xefgSwapChainSetEnabled)
    LOAD(fgDll,xefgSwapChainSetPresentId)
    LOAD(fgDll,xefgSwapChainGetLastPresentStatus)
    LOAD(fgDll,xefgSwapChainSetLatencyReduction)
    LOAD(fgDll,xefgSwapChainDestroy)
    LOAD(llDll,xellD3D12CreateContext)
    LOAD(llDll,xellDestroyContext)
    LOAD(llDll,xellSetSleepMode)
    LOAD(llDll,xellSleep)
    LOAD(llDll,xellAddMarkerData)
#undef LOAD
    // Keep SDK-owned frame generation and pacing on Intel. Other devices
    // retain stock 2X and the existing audited unlock for higher requests.
    if(p.mode==ProviderMode::Unlocked){
        const auto unlock=XessMfgUnlock::apply(p.fgDll,p.requestedGenerated);
        p.maxInterpolations=unlock.maxInterpolations;
        veyra::log::info("xess-mfg",std::format("unlock requestedGenerated={} applied={} identityVerified={} recognisedBuild={}",
            p.requestedGenerated,unlock.applied,unlock.identityVerified,unlock.recognisedBuild));
        log::info("xess-mfg",std::format("unlock detail={}",narrowDetail(unlock.detail)));
        if(!unlock.applied){
            log::error("xess-mfg",std::format("unlock unavailable for {}X request; keeping stock presentation",p.requestedGenerated+1));
            return false;
        }
        // Above 2X the provider presents a burst of generated frames back to
        // back; hand its intermediate frames to its own frame scheduler.
        if(GetEnvironmentVariableW(L"VEYRA_DISABLE_XESS_PACING",nullptr,0)==0){
            const auto pacing=XessPacing::install(p.fgDll,p.requestedGenerated);
            log::info("xess-pacing",std::format("install requestedGenerated={} installed={} structureVerified={} detail={}",
                p.requestedGenerated,pacing.installed,pacing.structureVerified,
                narrowDetail(pacing.detail)));
        }else{
            log::warn("xess-pacing","disabled by VEYRA_DISABLE_XESS_PACING (diagnostic only)");
        }
    }
    if(!p.check(p.xellD3D12CreateContextFn(device,&p.ll),"XeLL create",true)||!p.check(p.xefgSwapChainD3D12CreateContextFn(device,&p.fg),"Create",true))return false;
    if(!p.check(p.xefgSwapChainSetLatencyReductionFn(p.fg,p.ll),"Attach XeLL",true))return false;
    xell_sleep_params_t sleep{};sleep.bLowLatencyMode=lowLatencySleep?1:0;
    if(!p.check(p.xellSetSleepModeFn(p.ll,&sleep),"XeLL sleep mode",true))return false;
    log::info("xess-fg",std::format("XeLL bLowLatencyMode={} (0 = pass-through; sleep/markers still issued per XeLL contract)",unsigned(sleep.bLowLatencyMode)));
    // Use the actual runtime limit without increasing swapchain allocation.
    {
        xefg_swapchain_properties_t runtimeProperties{};
        const bool reported=p.check(p.xefgSwapChainGetPropertiesFn(p.fg,&runtimeProperties),"GetProperties(runtime)",true);
        if(intel&&(!reported||runtimeProperties.maxSupportedInterpolations==0))return false;
        if(reported){
            p.maxInterpolations=runtimeProperties.maxSupportedInterpolations>0?runtimeProperties.maxSupportedInterpolations:1;
            if(intel)log::info("xess-mfg",std::format("Intel native requested={}X maximum={}X",p.requestedGenerated+1,p.maxInterpolations+1));
            else XessMfgUnlock::reportRuntimeCeiling(p.maxInterpolations);
        }
        if(p.requestedGenerated>0&&p.maxInterpolations>0&&p.maxInterpolations<p.requestedGenerated){
            // Clamp to the runtime ceiling instead of dropping the whole XeSS
            // session; the UI ladder is corrected from maxInterpolatedFrames().
            log::warn("xess-mfg",std::format("requested {}X clamped to runtime ceiling {}X",p.requestedGenerated+1,p.maxInterpolations+1));
            p.requestedGenerated=p.maxInterpolations;
        }
    }
    if(buildPipelines){
        const auto build=reinterpret_cast<decltype(&xefgSwapChainD3D12BuildPipelines)>(
            GetProcAddress(p.fgDll,"xefgSwapChainD3D12BuildPipelines"));
        if(build)return p.check(build(p.fg,nullptr,1,0),"BuildPipelines",true);
        log::warn("xess-fg","pipeline prebuild unavailable in this runtime");
    }
    return true;
#else
    (void)device;(void)fgMultiplier;(void)lowLatencySleep;(void)buildPipelines;(void)adapterVendorId;
    log::error("xess-fg","Intel XeSS SDK unavailable at build time");return false;
#endif
}
bool XessPresenter::bindSwapChain(ID3D12CommandQueue* queue,IDXGIFactory2* factory,HWND window,
                                  const DXGI_SWAP_CHAIN_DESC1& desc,IDXGISwapChain3** swapchain){
#ifdef VEYRA_HAS_XESS
    auto& p=*p_;
    if(!p.fg||!p.ll)return false;
    xefg_swapchain_d3d12_init_params_t init{};init.maxInterpolatedFrames=XEFG_SWAPCHAIN_USE_MAX_SUPPORTED_INTERPOLATED_FRAMES;init.uiMode=XEFG_SWAPCHAIN_UI_MODE_AUTO;
    xefg_swapchain_properties_t properties{};
    // The API can wrap a caller-owned native swapchain if one is supplied.
    // Veyra's sink supplies an empty pointer after releasing the old backend;
    // independent FSR dispatch never creates or retains an HWND swapchain.
    DXGI_SWAP_CHAIN_DESC1 existingDesc{};
    IDXGISwapChain3* existing=swapchain!=nullptr?*swapchain:nullptr;
    const bool wrapExisting=existing!=nullptr&&SUCCEEDED(existing->GetDesc1(&existingDesc));
    if(wrapExisting){
        init.pApplicationSwapChain=existing;
        if(!p.check(p.xefgSwapChainD3D12GetPropertiesFn(p.fg,&init,existingDesc.Width,existingDesc.Height,existingDesc.Format,&properties),"Properties(wrap)",true)||properties.maxSupportedInterpolations<1)return false;
        log::info("xess-fg",std::format("wrapping retained swapchain {}x{} fmt={} maxInterpolations={} bufferHeap={} textureHeap={}",existingDesc.Width,existingDesc.Height,int(existingDesc.Format),properties.maxSupportedInterpolations,properties.tempBufferHeapSize,properties.tempTextureHeapSize));
        if(!p.check(p.xefgSwapChainD3D12InitFromSwapChainFn(p.fg,queue,&init),"Init(wrap)",true))return false;
    }else{
    if(!p.check(p.xefgSwapChainD3D12GetPropertiesFn(p.fg,&init,desc.Width,desc.Height,desc.Format,&properties),"Properties",true)||properties.maxSupportedInterpolations<1)return false;
    log::info("xess-fg",std::format("swapchain={}x{} maxInterpolations={} bufferHeap={} textureHeap={} estimated-motion constant-depth experimental",desc.Width,desc.Height,properties.maxSupportedInterpolations,properties.tempBufferHeapSize,properties.tempTextureHeapSize));
    if(!p.check(p.xefgSwapChainD3D12InitFromSwapChainDescFn(p.fg,window,&desc,nullptr,queue,factory,&init),"Init",true))return false;
    }
    if(p.requestedGenerated>0&&!p.check(p.xefgSwapChainSetNumInterpolatedFramesFn(p.fg,p.requestedGenerated),"SetNumInterpolatedFrames",true))return false;
    // Test-only (frame-generation quality experiments): present only interpolated
    // frames so a screen capture can score them. The product never sets this.
    if(GetEnvironmentVariableW(L"VEYRA_TEST_XESS_ONLY_INTERPOLATED",nullptr,0)>0){
        const auto enableDebug=reinterpret_cast<decltype(&xefgSwapChainEnableDebugFeature)>(GetProcAddress(p.fgDll,"xefgSwapChainEnableDebugFeature"));
        if(!enableDebug||!p.check(enableDebug(p.fg,XEFG_SWAPCHAIN_DEBUG_FEATURE_SHOW_ONLY_INTERPOLATION,1,nullptr),"Debug show-only-interpolation (test)",true))return false;
    }
    return p.check(p.xefgSwapChainD3D12GetSwapChainPtrFn(p.fg,__uuidof(IDXGISwapChain3),reinterpret_cast<void**>(swapchain)),"GetSwapChain",true);
#else
    (void)queue;(void)factory;(void)window;(void)desc;(void)swapchain;
    return false;
#endif
}
uint32_t XessPresenter::beginInput(){
#ifdef VEYRA_HAS_XESS
    auto& p=*p_;
    // XeLL tracks presentation cycles, not every queued source. Complete each
    // cycle before allocating another ID; the source queue stays asynchronous.
    if(p.cycleOpen)return p.nextId;
    const auto frameId=++p.nextId;
    diagnostics::CpuStallTrace trace("xess-begin-stall",frameId);
    const auto sleepBegin=p.traceEnabled()?traceHost():0;
    const bool slept=p.check(p.xellSleepFn(p.ll,frameId),"XeLL sleep");trace.mark("sleep");
    if(sleepBegin)p.record(diagnostics::TraceKind::XessSleep,frameId,sleepBegin,traceHost(),slept?1:0);
    p.cycleOpen=slept&&p.marker(XELL_SIMULATION_START,frameId);
    p.renderSubmitStarted=p.renderSubmitEnded=false;
    return p.cycleOpen?frameId:0;
#else
    return 0;
#endif
}
bool XessPresenter::beginProcessing(uint32_t frameId){
#ifdef VEYRA_HAS_XESS
    auto& p=*p_;
    if(!frameId)return false;
    if(!p.cycleOpen||frameId!=p.nextId||p.renderSubmitStarted)return true;
    p.renderSubmitStarted=p.marker(XELL_SIMULATION_END,frameId)&&p.marker(XELL_RENDERSUBMIT_START,frameId);
    return p.renderSubmitStarted;
#else
    (void)frameId;return false;
#endif
}
bool XessPresenter::endProcessing(uint32_t frameId){
#ifdef VEYRA_HAS_XESS
    auto& p=*p_;
    if(!frameId)return false;
    if(!p.cycleOpen||frameId!=p.nextId||p.renderSubmitEnded)return true;
    p.renderSubmitEnded=beginProcessing(frameId)&&p.marker(XELL_RENDERSUBMIT_END,frameId);
    return p.renderSubmitEnded;
#else
    (void)frameId;return false;
#endif
}
bool XessPresenter::beginFrame(uint32_t preparedFrameId,pipeline::FrameIdentity identity){
#ifdef VEYRA_HAS_XESS
    auto& p=*p_;
    p.id=beginInput();
    p.traceIdentity=identity;p.preparationCycle=preparedFrameId;
    p.cycleMismatches+=preparedFrameId&&preparedFrameId!=p.id;
    if(p.traceEnabled()){const auto now=traceHost();p.record(diagnostics::TraceKind::XessBind,p.id,now,now);}
    if(log::verboseFrameLogs()&&preparedFrameId!=p.id)
        log::info("xess-fg",std::format("presentation cycle id={} preparationCycle={}; cycle timing is not source-frame latency",p.id,preparedFrameId));
    return p.id&&beginProcessing(p.id);
#else
    (void)preparedFrameId;(void)identity;
    return false;
#endif
}
bool XessPresenter::tag(ID3D12GraphicsCommandList* list,ID3D12Resource* color,ID3D12Resource* motion,ID3D12Resource* depth,RECT region,bool enabled,bool reset,float elapsedMs,ID3D12Resource* ui,ID3D12Resource* hudless){
#ifdef VEYRA_HAS_XESS
    auto& p=*p_;
    if(!p.check(p.xefgSwapChainSetEnabledFn(p.fg,enabled?1:0),"SetEnabled"))return false;
    if(!enabled)return true;
    if(!color||!motion||!depth||!list||region.right<=region.left||region.bottom<=region.top)return false;
    // The presenter owns these inputs until Present returns and submits on the
    // same queue. Let the provider defer its reads to Present instead of making
    // immediate staging copies while our blit list is still being recorded.
    auto resource=[&](xefg_swapchain_resource_type_t type,ID3D12Resource* tex,bool regionColor){
        xefg_swapchain_d3d12_resource_data_t data{};data.type=type;data.validity=XEFG_SWAPCHAIN_RV_UNTIL_NEXT_PRESENT;
        data.pResource=tex;data.incomingState=D3D12_RESOURCE_STATE_COMMON;
        const auto d=tex->GetDesc();data.resourceSize={uint32_t(d.Width),d.Height};
        if(regionColor){data.resourceBase={uint32_t(region.left),uint32_t(region.top)};data.resourceSize={uint32_t(region.right-region.left),uint32_t(region.bottom-region.top)};}
        return p.check(p.xefgSwapChainD3D12TagFrameResourceFn(p.fg,nullptr,p.id,&data),"Tag resource");
    };
    const auto backbuffer=color->GetDesc();
    const auto mv=motion->GetDesc(),z=depth->GetDesc();
    if(mv.Width!=z.Width||mv.Height!=z.Height||region.left<0||region.top<0||
       uint64_t(region.right)>backbuffer.Width||uint32_t(region.bottom)>backbuffer.Height){
        log::error("xess-fg","tagged guidance extents or backbuffer region are invalid");
        return false;
    }
    const bool letterboxed=region.left||region.top||uint64_t(region.right)!=backbuffer.Width||uint32_t(region.bottom)!=backbuffer.Height;
    // The proxy owns its backbuffer. Tag it only to override the valid
    // rectangle. HUD-less and UI are distinct textures only when composited.
    if((letterboxed&&!resource(XEFG_SWAPCHAIN_RES_BACKBUFFER,color,true))||
       (ui&&!resource(XEFG_SWAPCHAIN_RES_UI,ui,true))||
       (hudless&&!resource(XEFG_SWAPCHAIN_RES_HUDLESS_COLOR,hudless,true))||
       !resource(XEFG_SWAPCHAIN_RES_MOTION_VECTOR,motion,false)||!resource(XEFG_SWAPCHAIN_RES_DEPTH,depth,false))return false;
    xefg_swapchain_frame_constant_data_t constants{};
    for(unsigned i=0;i<4;++i){constants.viewMatrix[i*5]=1;constants.projectionMatrix[i*5]=1;}
    constants.motionVectorScaleX=constants.motionVectorScaleY=1;
    constants.resetHistory=reset?1:0;constants.frameRenderTime=elapsedMs;
    return p.check(p.xefgSwapChainTagFrameConstantsFn(p.fg,p.id,&constants),"Tag constants");
#else
    (void)list;(void)color;(void)motion;(void)depth;(void)region;(void)enabled;(void)reset;(void)elapsedMs;(void)ui;(void)hudless;return false;
#endif
}
bool XessPresenter::beforePresent(){
#ifdef VEYRA_HAS_XESS
    auto& p=*p_;const bool ok=endProcessing(p.id)&&p.check(p.xefgSwapChainSetPresentIdFn(p.fg,p.id),"SetPresentId")&&p.marker(XELL_PRESENT_START);
    p.presentBegin=ok&&p.traceEnabled()?traceHost():0;return ok;
#else
    return false;
#endif
}
bool XessPresenter::afterPresent(){
#ifdef VEYRA_HAS_XESS
    auto& p=*p_;
    if(p.presentBegin)p.record(diagnostics::TraceKind::XessPresent,p.id,p.presentBegin,traceHost());
    if(!p.marker(XELL_PRESENT_END))return false;
    p.cycleOpen=false;
    xefg_swapchain_present_status_t status{};
    if(!p.check(p.xefgSwapChainGetLastPresentStatusFn(p.fg,&status),"PresentStatus"))return false;
    if(status.isFrameGenEnabled&&status.frameGenResult==XEFG_SWAPCHAIN_RESULT_SUCCESS&&status.framesPresented>1)p.generated+=status.framesPresented-1;
    if(status.frameGenResult>=0)p.presented+=status.framesPresented;
    if(log::verboseFrameLogs()||p.id%60==0||status.frameGenResult<0)log::info("xess-fg",std::format("presentId={} enabled={} result={} framesPresented={} generatedTotal={} cycleMismatches={} (SDK submissions, not measured scanout; cycleMismatches = presents of a source prepared in another XeLL cycle)",p.id,status.isFrameGenEnabled,int(status.frameGenResult),status.framesPresented,p.generated,p.cycleMismatches));
    return status.frameGenResult>=0;
#else
    return false;
#endif
}
uint64_t XessPresenter::generatedCount()const{return p_->generated;}
uint64_t XessPresenter::presentedCount()const{return p_->presented;}
uint32_t XessPresenter::maxInterpolatedFrames()const{return p_->maxInterpolations;}
}
