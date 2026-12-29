#include "veyra/pipeline/VfgBackend.h"
#include "veyra/pipeline/VfgAmpereCompat.h"
#include "veyra/pipeline/VfgFlowScalePatch.h"
#include "veyra/pipeline/FrameBatch.h"
#include "veyra/pipeline/GpuPassUtils.h"
#include "veyra/core/SceneCadenceAnalyzer.h"
#include "veyra/engine/EnhancementSettings.h"
#include "veyra/gfx/D3D12DeviceContext.h"
#include "veyra/Log.h"
#include <Windows.h>
#include <array>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <atomic>
#include <condition_variable>
#include <cstring>
#include <cwchar>
#include <deque>
#include <filesystem>
#include <format>
#include <mutex>
#include <thread>
#include <vector>
#ifdef VEYRA_HAVE_CUDA_DRIVER_HEADERS
#include <cuda.h>
#endif

namespace veyra::pipeline {
namespace {
namespace fs=std::filesystem;
std::atomic<bool> g_cudaProcessPoisoned{false};
constexpr unsigned kOutputs=2*(FrameBatch::MaxMultiplier-1);
constexpr unsigned kShotChangeConstants=12;  // VfgShotChange.hlsl cbuffer
constexpr UINT64 kShotChangeBytes=256;       // flags, scores and a cut count
void transition(D3D12_RESOURCE_BARRIER& barrier,ID3D12Resource* resource,D3D12_RESOURCE_STATES from,D3D12_RESOURCE_STATES to){
    barrier={};barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;barrier.Transition={resource,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,from,to};
}
constexpr DWORD kDllFlags=LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_APPLICATION_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32|LOAD_LIBRARY_SEARCH_USER_DIRS;
bool regularFile(const fs::path& path){std::error_code error;return fs::is_regular_file(path,error);}
HMODULE load(const fs::path& path){
    const auto dll=LoadLibraryExW(path.c_str(),nullptr,kDllFlags);
    if(!dll){const auto error=GetLastError();const auto bytes=path.u8string();
        log::error("vfg",std::format("LoadLibrary failed path={} win32={}",std::string(reinterpret_cast<const char*>(bytes.data()),bytes.size()),error));}
    return dll;
}
template<class T> bool bind(HMODULE dll,const char* name,T& fn){
    fn=reinterpret_cast<T>(GetProcAddress(dll,name));
    if(!fn)log::error("vfg",std::format("missing API {} win32={}",name,GetLastError()));
    return fn!=nullptr;
}
bool hr(HRESULT value,const char* operation){
    if(SUCCEEDED(value))return true;
    log::error("vfg",std::format("{} HRESULT=0x{:08X}",operation,unsigned(value)));return false;
}
// nvVFXVideoFrameGeneration.dll imports getenv() from dynamic UCRT (ucrtbase.dll),
// while statically-linked or separately-linked binaries maintain their own CRT _environ
// table. Update our CRT, the Win32 PEB block, AND ucrtbase.dll's _environ so live
// switches between 540p / 720p / 864p / 1080p always take effect on the pinned DLL.
void setVfgRuntimeEnv(const char* name,const char* value){
    const char* v=value?value:"";
    _putenv_s(name,v);
    SetEnvironmentVariableA(name,*v?v:nullptr);
    if(HMODULE ucrt=GetModuleHandleW(L"ucrtbase.dll")){
        using PutEnvFn=errno_t(__cdecl*)(const char*,const char*);
        if(auto fn=reinterpret_cast<PutEnvFn>(GetProcAddress(ucrt,"_putenv_s")))fn(name,v);
    }
}
}

std::wstring VfgBackend::runtimeDirectory(const std::wstring& root){
    std::array<wchar_t,32768> overridePath{};
    const auto size=GetEnvironmentVariableW(L"VEYRA_VFG_RUNTIME",overridePath.data(),DWORD(overridePath.size()));
    if(size){
        if(size>=overridePath.size()||!fs::path(overridePath.data()).is_absolute())return {};
        return fs::path(overridePath.data()).lexically_normal().wstring();
    }
    if(!fs::path(root).is_absolute())return {};
    const std::array<fs::path,3> choices={fs::path(root)/L"vfg",fs::path(root).parent_path()/L"nvidia-vfg",fs::path(root)};
    for(const auto& directory:choices)if(regularFile(directory/L"NVVideoEffects.dll"))return directory.lexically_normal().wstring();
    return choices[0].lexically_normal().wstring();
}
bool VfgBackend::runtimeAvailable(const std::wstring& root){
#ifdef VEYRA_HAVE_CUDA_DRIVER_HEADERS
    const auto directory=runtimeDirectory(root);
    return !directory.empty()&&regularFile(fs::path(directory)/L"NVVideoEffects.dll")&&
        regularFile(fs::path(directory)/L"NVCVImage.dll")&&
        regularFile(fs::path(directory)/L"nvVFXVideoFrameGeneration.dll");
#else
    return false;
#endif
}
bool VfgBackend::cudaProcessPoisoned(){
#ifdef VEYRA_HAVE_CUDA_DRIVER_HEADERS
    if(GetEnvironmentVariableW(L"VEYRA_TEST_VFG_RESET_CUDA_POISON",nullptr,0)>0)
        g_cudaProcessPoisoned.store(false,std::memory_order_relaxed);
    return g_cudaProcessPoisoned.load(std::memory_order_relaxed);
#else
    return false;
#endif
}

struct VfgBackend::Impl {
#ifdef VEYRA_HAVE_CUDA_DRIVER_HEADERS
    // Only function signatures from the public C API. NVCV owns its opaque
    // image descriptors; format conversion and the tested RGB10A2/P32 mapping
    // do not duplicate proprietary image struct definitions.
    int (__cdecl* create)(const char*,void**)=nullptr;
    void (__cdecl* destroy)(void*)=nullptr;
    int (__cdecl* setU32)(void*,const char*,unsigned)=nullptr;
    int (__cdecl* setImage)(void*,const char*,void*)=nullptr;
    int (__cdecl* setStream)(void*,const char*,CUstream)=nullptr;
    int (__cdecl* loadEffect)(void*)=nullptr;
    int (__cdecl* run)(void*,int)=nullptr;
    int (__cdecl* getVersion)(unsigned*)=nullptr;
    int (__cdecl* imageCreate)(unsigned,unsigned,int,int,unsigned,unsigned,unsigned,void**)=nullptr;
    void (__cdecl* imageDealloc)(void*)=nullptr;
    void (__cdecl* imageDestroy)(void*)=nullptr;
    int (__cdecl* imageInit)(void*,unsigned,unsigned,int,void*,int,int,unsigned,unsigned)=nullptr;
    int (__cdecl* fromD3D)(DXGI_FORMAT,int*,int*,unsigned char*)=nullptr;
    const char* (__cdecl* errorString)(int)=nullptr;
#define CU_FN(name) decltype(&name) name##Fn=nullptr
    CU_FN(cuInit);CU_FN(cuDeviceGetCount);CU_FN(cuDeviceGet);CU_FN(cuDeviceGetLuid);CU_FN(cuDeviceGetAttribute);
    CU_FN(cuDevicePrimaryCtxRetain);CU_FN(cuDevicePrimaryCtxRelease);CU_FN(cuCtxPushCurrent);CU_FN(cuCtxPopCurrent);
    CU_FN(cuStreamCreate);CU_FN(cuStreamCreateWithPriority);CU_FN(cuCtxGetStreamPriorityRange);CU_FN(cuStreamDestroy);CU_FN(cuStreamSynchronize);CU_FN(cuStreamQuery);CU_FN(cuCtxDestroy);
    CU_FN(cuImportExternalMemory);CU_FN(cuExternalMemoryGetMappedBuffer);CU_FN(cuDestroyExternalMemory);CU_FN(cuMemFree);
    CU_FN(cuImportExternalSemaphore);CU_FN(cuDestroyExternalSemaphore);CU_FN(cuWaitExternalSemaphoresAsync);CU_FN(cuSignalExternalSemaphoresAsync);
    CU_FN(cuGetErrorName);CU_FN(cuGetErrorString);
    CU_FN(cuEventCreate);CU_FN(cuEventRecord);CU_FN(cuEventQuery);CU_FN(cuEventElapsedTime);CU_FN(cuEventDestroy);
#undef CU_FN
    struct Buffer {
        Microsoft::WRL::ComPtr<ID3D12Resource> resource;
        CUexternalMemory memory=nullptr;
        CUdeviceptr pointer=0;
        void* image=nullptr;
    };
    std::array<Buffer,2> inputs;
    std::array<Buffer,kOutputs> outputs;
    gfx::D3D12DeviceContext* context=nullptr;
    Microsoft::WRL::ComPtr<ID3D12Fence> producer,completion;
    CUexternalSemaphore inputSemaphore=nullptr,outputSemaphore=nullptr;
    CUcontext cudaContext=nullptr;CUstream stream=nullptr;CUdevice device=0;
    using CreateContextV2=CUresult (CUDAAPI*)(CUcontext*,unsigned int,CUdevice);
    CreateContextV2 cuCtxCreateFn=nullptr;
    bool retained=false,privateContext=false;
    // [0] runs every subframe, or only the middle one of a mixed tier; [1]
    // (mixed tiers only) the others. Both share the stream, so their CUDA work
    // stays serial and the producer/completion fences are unchanged.
    struct Effect {void* handle=nullptr;unsigned mode=1;uint64_t boundPair=0;unsigned boundMultiplier=0;uint64_t lastSubmittedFence=0;};
    std::array<Effect,2> effects{};
    HANDLE pairDrainEvent=nullptr;
    bool mixed=false;
    std::vector<HMODULE> libraries;
    VfgAmpereCompat ampereCompat;
    VfgFlowScalePatch highFlowPatch;
    unsigned mediumFlowRes=540,highFlowRes=540;
    bool mediumEnvOwned=false;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    uint64_t bytes=0,signalValue=0;
    unsigned width=0,height=0,maxMultiplier=2;
    DXGI_FORMAT format=DXGI_FORMAT_UNKNOWN;
    bool ready=false;
    // pairSerial advances when a new A/B pair starts; each effect rebinds its
    // inputs once per pair (boundPair), whichever subframe reaches it first.
    uint64_t inputRevision=0,pairSerial=0,lastRevision=0;
    unsigned lastParity=2;
    bool lastReset=false;
    // GPU shot-change test (shaders/VfgShotChange.hlsl) instead of the SDK's
    // AutomaticShotChangeDetection; VEYRA_TEST_VFG_AUTO_SHOT_CHANGE=1 restores
    // the SDK detection (and skips this test) for same-EXE A/B runs.
    bool gpuShotChange=false;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> cutRoot;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> cutPso;
    Microsoft::WRL::ComPtr<ID3D12Resource> cutResults;
    D3D12_RESOURCE_STATES cutState=D3D12_RESOURCE_STATE_COMMON;
    struct Job {unsigned parity,sub,multiplier;bool reset;uint64_t revision,value;bool fast;bool mixedFallback;};
    std::array<std::atomic<SubmissionState>,kOutputs> states{};
    std::atomic<bool> failed=false;
    std::atomic<bool> adaMemoryFault=false;
    bool adaMedium=false;
    unsigned injectAdaFaultRun=0; // Explicit deterministic test hook, no failing GPU command.
    uint64_t queuedFence=0; // jobsMutex: greatest completion dependency queued for D3D12
    std::mutex jobsMutex,profileMutex,cudaSubmissionMutex;
    std::condition_variable jobsChanged;
    std::deque<Job> jobs;
    std::thread worker;
    bool asynchronous=false,stopping=false;
    unsigned outstanding=0;
    unsigned rejectRun=0,runCount=0; // process-local deterministic failure test
    double testRunDelayMs=0; // VEYRA_TEST_VFG_DELAY_MS: a slower GPU, on this worker only
    double subframeYieldMs=1.0; // idle gap after a mixed tier's High subframe so its copy/present blit does not contend with sub+1 CUDA
    uint64_t subframeYields=0;
    std::atomic<bool> stopRequested{false};
    // HAGS CUDA slice guard (2026-12-06, claude/vfg-smooth-20261206). The NVIDIA hardware
    // scheduler gives a CUDA run segment about 2.06 ms before a waiting graphics packet
    // preempts it; a Present/blit packet that arrives ~1.97 ms into the segment can be
    // missed and then waits for the whole VFG batch (~13.5 ms; 54-minute DxgKrnl ETW:
    // 8 of 9 such stalls). This watcher records, on the engine's host clock, when each
    // job's CUDA work could start (its producer fence signalled after the worker launched
    // it) so the presenter can keep its packets out of that window. Preview worker only.
    std::thread runWatcher;
    std::mutex watchMutex;
    std::condition_variable watchChanged;
    std::deque<uint64_t> watchValues;
    bool watchStopping=false;
    std::array<std::atomic<uint64_t>,16> launchValue{};
    std::array<std::atomic<int64_t>,16> launchHost{};
    std::atomic<int64_t> runStartHost{0}; // 0 while CUDA is idle
    static int64_t hostNow100ns(){
        return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()/100;
    }
    void noteLaunch(uint64_t value){
        const auto slot=size_t(value%launchHost.size());
        launchHost[slot].store(hostNow100ns(),std::memory_order_relaxed);
        launchValue[slot].store(value,std::memory_order_release);
    }
    int64_t launchedAt(uint64_t value)const{
        const auto slot=size_t(value%launchHost.size());
        return launchValue[slot].load(std::memory_order_acquire)==value?launchHost[slot].load(std::memory_order_relaxed):0;
    }
    void watchRuns(){
        SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_TIME_CRITICAL);
        HANDLE event=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        if(!event)return;
        const auto waitFence=[&](ID3D12Fence* fence,uint64_t value)->bool{
            while(fence->GetCompletedValue()<value){
                if(FAILED(fence->SetEventOnCompletion(value,event)))return false;
                if(fence->GetCompletedValue()>=value)break;
                WaitForSingleObject(event,20);
                std::lock_guard lock(watchMutex);
                if(watchStopping)return false;
            }
            return fence->GetCompletedValue()!=UINT64_MAX;
        };
        for(;;){
            uint64_t value=0;
            {
                std::unique_lock lock(watchMutex);
                watchChanged.wait(lock,[&]{return watchStopping||!watchValues.empty();});
                if(watchStopping)break;
                value=watchValues.front();watchValues.pop_front();
            }
            if(!waitFence(producer.Get(),value))break;
            const auto signalled=hostNow100ns();
            // The worker normally launches long before the GPU reaches the producer signal.
            int64_t launched=launchedAt(value);
            for(int spin=0;!launched&&spin<200&&!failed.load();++spin){Sleep(0);launched=launchedAt(value);}
            const auto start=std::max(signalled,launched);
            // A job that follows a still-running job continues the same CUDA run segment.
            if(!(runStartHost.load(std::memory_order_relaxed)>0&&completion->GetCompletedValue()+1>=value&&
                 completion->GetCompletedValue()<value&&launched&&launched<=signalled))
                runStartHost.store(start,std::memory_order_release);
            if(!waitFence(completion.Get(),value))break;
            bool continues=false;
            {
                std::lock_guard lock(watchMutex);
                if(!watchValues.empty()){
                    const auto next=watchValues.front();
                    continues=producer->GetCompletedValue()>=next&&launchedAt(next)!=0;
                }
            }
            if(!continues)runStartHost.store(0,std::memory_order_release);
        }
        runStartHost.store(0,std::memory_order_release);
        CloseHandle(event);
    }
    bool profileCpu=false;
    std::array<double,13> cpuSum{},cpuMax{};
    std::array<unsigned,13> cpuSamples{};
    std::chrono::steady_clock::time_point nextCpuLog{};
    template<class F> auto cpuCall(unsigned stage,F&& operation){
        if(!profileCpu)return operation();
        const auto start=std::chrono::steady_clock::now();const auto result=operation();
        const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        std::lock_guard lock(profileMutex);
        cpuSum[stage]+=ms;cpuMax[stage]=std::max(cpuMax[stage],ms);++cpuSamples[stage];return result;
    }
    void logCpu(){
        if(!profileCpu)return;
        std::lock_guard lock(profileMutex);
        if(std::chrono::steady_clock::now()<nextCpuLog)return;
        static constexpr std::array<const char*,13> names={"push","producer","cudaWait","src0","src1","dst","shot","multiplier","index","run","cudaSignal","queueWait","pop"};
        std::string message;
        for(unsigned i=0;i<names.size();++i)message+=std::format(" {}MeanMs={:.4f} {}MaxMs={:.4f} {}Calls={}",names[i],cpuSamples[i]?cpuSum[i]/cpuSamples[i]:0,names[i],cpuMax[i],names[i],cpuSamples[i]);
        log::info("vfg-cpu",message);cpuSum={};cpuMax={};cpuSamples={};nextCpuLog=std::chrono::steady_clock::now()+std::chrono::seconds(1);
    }
    // Test-only GPU split (VEYRA_TEST_VFG_GPU_PROFILE): CUDA events on the SDK
    // stream around each Run. "handoff" is the stream idle time between two
    // subframes of one pair (D3D copy/signal round trip); "pair" is the idle
    // time before a pair's first Run, which includes the rest of the graph.
    bool profileGpu=false,profileGap=true;
    // Ring of per-job event pairs ([2*i] after the producer wait, [2*i+1]
    // after Run), resolved in order whenever ready and never synchronized.
    // One slot stays free so the previous job's end event survives until the
    // next one resolves; a full ring skips profiling and marks a gap.
    static constexpr unsigned kProfileJobs=32;
    std::array<CUevent,2*kProfileJobs> events{};
    std::array<unsigned,kProfileJobs> profiledSub{};std::array<bool,kProfileJobs> profiledAfterGap{},profiledSecond{};
    uint64_t profileHead=0,profileTail=0;
    std::array<double,4> gpuSum{},gpuMax{};std::array<unsigned,4> gpuSamples{};
    std::chrono::steady_clock::time_point nextGpuLog{};
    void resolveGpu(){
        while(profileTail<profileHead){
            const unsigned slot=unsigned(profileTail%kProfileJobs);
            if(cuEventQueryFn(events[2*slot+1])!=CUDA_SUCCESS)return;
            float ms=0;
            if(cuEventElapsedTimeFn(&ms,events[2*slot],events[2*slot+1])==CUDA_SUCCESS)gpuSample(profiledSecond[slot]?3:0,ms);
            if(!profiledAfterGap[slot]){
                const unsigned previous=unsigned((profileTail-1)%kProfileJobs);
                if(cuEventElapsedTimeFn(&ms,events[2*previous+1],events[2*slot])==CUDA_SUCCESS)gpuSample(profiledSub[slot]>1?1:2,ms);
            }
            ++profileTail;
        }
    }
    void gpuSample(unsigned index,double ms){
        if(!std::isfinite(ms)||ms<0)return;
        gpuSum[index]+=ms;gpuMax[index]=std::max(gpuMax[index],ms);++gpuSamples[index];
    }
    void logGpu(){
        if(!profileGpu||std::chrono::steady_clock::now()<nextGpuLog)return;
        // "run": the first (or only) model; "runSecond": a mixed tier's second model.
        static constexpr std::array<const char*,4> names={"run","handoffIdle","pairIdle","runSecond"};
        std::string message;
        for(unsigned i=0;i<names.size();++i)message+=std::format(" {}MeanMs={:.4f} {}MaxMs={:.4f} {}Calls={}",names[i],gpuSamples[i]?gpuSum[i]/gpuSamples[i]:0,names[i],gpuMax[i],names[i],gpuSamples[i]);
        log::info("vfg-gpu",message+" (CUDA events on the SDK stream; test profile)");
        gpuSum={};gpuMax={};gpuSamples={};nextGpuLog=std::chrono::steady_clock::now()+std::chrono::seconds(1);
    }
    bool cv(int code,const char* name){
        if(code==0)return true;
        log::error("vfg",std::format("{} status={} detail={}",name,code,errorString?errorString(code):"unavailable"));return false;
    }
    bool cu(CUresult code,const char* name){
        if(code==CUDA_SUCCESS)return true;
        if(adaMedium&&(code==CUDA_ERROR_ILLEGAL_ADDRESS||code==CUDA_ERROR_MISALIGNED_ADDRESS||
                       code==CUDA_ERROR_ILLEGAL_INSTRUCTION||code==CUDA_ERROR_LAUNCH_FAILED))
            adaMemoryFault.store(true);
        const char* label=nullptr;const char* detail=nullptr;
        if(cuGetErrorNameFn)cuGetErrorNameFn(code,&label);
        if(cuGetErrorStringFn)cuGetErrorStringFn(code,&detail);
        log::error("vfg-cuda",std::format("{} result={} name={} detail={}",name,unsigned(code),label?label:"?",detail?detail:"?"));return false;
    }
    struct Current {
        Impl& owner;bool active=false;bool pushed=false;
        explicit Current(Impl& p,bool alreadyCurrent=false):owner(p){
            if(alreadyCurrent){active=true;return;}
            active=p.cu(p.cpuCall(0,[&]{return p.cuCtxPushCurrentFn(p.cudaContext);}),"cuCtxPushCurrent");
            pushed=active;
        }
        ~Current(){if(pushed){CUcontext previous=nullptr;owner.cu(owner.cpuCall(12,[&]{return owner.cuCtxPopCurrentFn(&previous);}),"cuCtxPopCurrent");}}
    };
    bool importFence(ID3D12Fence* fence,CUexternalSemaphore& semaphore){
        HANDLE handle=nullptr;
        if(!hr(context->device()->CreateSharedHandle(fence,nullptr,GENERIC_ALL,nullptr,&handle),"CreateSharedHandle fence"))return false;
        CUDA_EXTERNAL_SEMAPHORE_HANDLE_DESC desc{};desc.type=CU_EXTERNAL_SEMAPHORE_HANDLE_TYPE_D3D12_FENCE;desc.handle.win32.handle=handle;
        const auto code=cuImportExternalSemaphoreFn(&semaphore,&desc);CloseHandle(handle);
        return cu(code,"cuImportExternalSemaphore");
    }
    bool makeBuffer(Buffer& buffer,int pixelFormat,int componentType,unsigned layout){
        D3D12_HEAP_PROPERTIES heap{};heap.Type=D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC desc{};desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;desc.Width=bytes;desc.Height=1;
        desc.DepthOrArraySize=1;desc.MipLevels=1;desc.SampleDesc.Count=1;desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if(!hr(context->device()->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_SHARED,&desc,D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&buffer.resource)),"Create shared buffer"))return false;
        HANDLE handle=nullptr;
        if(!hr(context->device()->CreateSharedHandle(buffer.resource.Get(),nullptr,GENERIC_ALL,nullptr,&handle),"CreateSharedHandle buffer"))return false;
        CUDA_EXTERNAL_MEMORY_HANDLE_DESC imported{};
        imported.type=CU_EXTERNAL_MEMORY_HANDLE_TYPE_D3D12_RESOURCE;imported.handle.win32.handle=handle;
        imported.size=context->device()->GetResourceAllocationInfo(0,1,&desc).SizeInBytes;imported.flags=CUDA_EXTERNAL_MEMORY_DEDICATED;
        const auto code=cuImportExternalMemoryFn(&buffer.memory,&imported);CloseHandle(handle);
        if(!cu(code,"cuImportExternalMemory"))return false;
        CUDA_EXTERNAL_MEMORY_BUFFER_DESC mapped{};mapped.size=bytes;
        if(!cu(cuExternalMemoryGetMappedBufferFn(&buffer.pointer,buffer.memory,&mapped),"cuExternalMemoryGetMappedBuffer"))return false;
        // Allocate descriptor storage through the SDK and release its tiny owned
        // pixel allocation before binding the borrowed CUDA mapping. Init does
        // not transfer ownership of external pixels to NvCVImage_Destroy.
        if(!cv(imageCreate(1,1,pixelFormat,componentType,layout,0,1,&buffer.image),"NvCVImage_Create"))return false;
        imageDealloc(buffer.image);
        if(!cv(imageInit(buffer.image,width,height,int(footprint.Footprint.RowPitch),reinterpret_cast<void*>(buffer.pointer),pixelFormat,componentType,layout,1),"NvCVImage_Init"))return false;
        return true;
    }
    // Root signature: 12 constants (b0), the previous/current input buffers as
    // raw root SRVs (t0/t1) and the result buffer as a raw root UAV (u0). The
    // shared inputs are plain byte buffers, so no descriptor heap is involved.
    bool createShotChangeTest(){
        std::vector<uint8_t> cs;if(!loadShaderBytes("VfgShotChange.dxil",cs))return false;
        D3D12_ROOT_PARAMETER1 parameters[4]{};
        parameters[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;parameters[0].Constants.Num32BitValues=kShotChangeConstants;
        parameters[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;parameters[1].Descriptor.ShaderRegister=0;
        parameters[2].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;parameters[2].Descriptor.ShaderRegister=1;
        parameters[3].ParameterType=D3D12_ROOT_PARAMETER_TYPE_UAV;parameters[3].Descriptor.ShaderRegister=0;
        for(auto& parameter:parameters)parameter.ShaderVisibility=D3D12_SHADER_VISIBILITY_ALL;
        D3D12_VERSIONED_ROOT_SIGNATURE_DESC desc{};desc.Version=D3D_ROOT_SIGNATURE_VERSION_1_1;
        desc.Desc_1_1.NumParameters=4;desc.Desc_1_1.pParameters=parameters;
        Microsoft::WRL::ComPtr<ID3DBlob> blob,error;
        if(!hr(D3D12SerializeVersionedRootSignature(&desc,&blob,&error),"serialize shot-change root signature")||
           !hr(context->device()->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&cutRoot)),"CreateRootSignature shot change"))return false;
        D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline{};pipeline.pRootSignature=cutRoot.Get();pipeline.CS={cs.data(),cs.size()};
        if(!hr(context->device()->CreateComputePipelineState(&pipeline,IID_PPV_ARGS(&cutPso)),"CreateComputePipelineState shot change"))return false;
        D3D12_HEAP_PROPERTIES heap{};heap.Type=D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC buffer{};buffer.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;buffer.Width=kShotChangeBytes;buffer.Height=1;
        buffer.DepthOrArraySize=1;buffer.MipLevels=1;buffer.SampleDesc.Count=1;buffer.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        buffer.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        if(!hr(context->device()->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&buffer,D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&cutResults)),
               "Create shot-change results"))return false;
        cutState=D3D12_RESOURCE_STATE_COMMON;return true;
    }
    // Runs after the pair's current input was copied (COPY_DEST); leaves both
    // inputs in COMMON for CUDA and the result in PREDICATION for copyOutput().
    void recordShotChangeTest(ID3D12GraphicsCommandList* list,unsigned parity,bool compare){
        auto* current=inputs[parity].resource.Get();auto* previous=inputs[1-parity].resource.Get();
        std::array<D3D12_RESOURCE_BARRIER,3> barriers{};
        transition(barriers[0],current,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        transition(barriers[1],previous,D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        transition(barriers[2],cutResults.Get(),cutState,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        list->ResourceBarrier(UINT(barriers.size()),barriers.data());
        // Same thresholds as the CPU scene analysis (core::SceneCadenceAnalyzer).
        const core::SceneCadenceAnalyzer::Config scene{};
        const std::array<float,6> thresholds={float(scene.sceneCutSadThreshold),float(scene.sceneCutHistogramThreshold),
            float(scene.replacementSadThreshold),float(scene.replacementHistogramThreshold),float(scene.flashSadThreshold),float(scene.flashHistogramThreshold)};
        std::array<uint32_t,kShotChangeConstants> constants={width,height,footprint.Footprint.RowPitch,format==DXGI_FORMAT_R10G10B10A2_UNORM?1u:0u,parity,compare?1u:0u};
        std::memcpy(constants.data()+6,thresholds.data(),sizeof(thresholds));
        list->SetComputeRootSignature(cutRoot.Get());list->SetPipelineState(cutPso.Get());
        list->SetComputeRoot32BitConstants(0,kShotChangeConstants,constants.data(),0);
        list->SetComputeRootShaderResourceView(1,previous->GetGPUVirtualAddress());
        list->SetComputeRootShaderResourceView(2,current->GetGPUVirtualAddress());
        list->SetComputeRootUnorderedAccessView(3,cutResults->GetGPUVirtualAddress());
        list->Dispatch(1,1,1);
        transition(barriers[0],current,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COMMON);
        transition(barriers[1],previous,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COMMON);
        transition(barriers[2],cutResults.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_PREDICATION);
        list->ResourceBarrier(UINT(barriers.size()),barriers.data());cutState=D3D12_RESOURCE_STATE_PREDICATION;
    }
    void releaseBuffer(Buffer& buffer){
        if(buffer.image){imageDestroy(buffer.image);buffer.image=nullptr;}
        if(buffer.pointer){cu(cuMemFreeFn(buffer.pointer),"cuMemFree external mapping");buffer.pointer=0;}
        if(buffer.memory){cu(cuDestroyExternalMemoryFn(buffer.memory),"cuDestroyExternalMemory");buffer.memory=nullptr;}
        buffer.resource.Reset();
    }
    bool cudaJob(const Job& job,bool ctxAlreadyCurrent=false){
        const auto [parity,sub,multiplier,reset,revision,value,fast,mixedFallback]=job;
        Current current(*this,ctxAlreadyCurrent);if(!current.active)return false;
        // NVIDIA MIT sample, commit 52011f89c1741d06b40ea312af1f20be8be9ec62,
        // VideoFrameGenerationEffectApp: both input images must be rebound for
        // each NEW pair, even when their pointers are unchanged. Rebinding for
        // every subframe instead starts a new pair inside the SDK. Keep the
        // same pair bound while selecting its remaining intermediate frames.
        // capture() revisions also handle callers that start at another index.
        if(sub==1||revision!=lastRevision||parity!=lastParity||reset!=lastReset){
            ++pairSerial;lastRevision=revision;lastParity=parity;lastReset=reset;
        }
        // Fast fallback runs all subframes on the faster model (effects[1]);
        // mixedFallback runs the primary (middle) subframe on effects[0] (High)
        // and side subframes on effects[1] (Medium) so 3X/4X sustains full target FPS.
        const bool fastUsesSecond=(fast&&effects[1].handle)||
            (mixedFallback&&effects[1].handle&&sub!=engine::vfgPrimarySubframe(multiplier));
        const bool second=(mixed&&sub!=engine::vfgPrimarySubframe(multiplier))||fastUsesSecond;
        auto& e=effects[second?1:0];
        bool ok=!failed.load();
        // Never mutate SrcImage0/SrcImage1/ShotChange on an NvVFX_Handle while a
        // DIFFERENT prior pair's async NvVFX_Run is still executing on GPU.
        // Intra-pair subframes (sub=2..N) share boundPair==pairSerial and stay
        // pipelined without waiting.
        if(ok&&e.boundPair!=pairSerial&&e.lastSubmittedFence>0&&completion){
            uint64_t done=completion->GetCompletedValue();
            if(done<e.lastSubmittedFence&&done!=UINT64_MAX){
                const bool armed=pairDrainEvent&&SUCCEEDED(completion->SetEventOnCompletion(e.lastSubmittedFence,pairDrainEvent));
                while(ok&&!failed.load()&&!stopRequested.load(std::memory_order_relaxed)&&done<e.lastSubmittedFence&&done!=UINT64_MAX){
                    const DWORD wr=armed?WaitForSingleObject(pairDrainEvent,4):WAIT_TIMEOUT;
                    if(!armed)Sleep(1);
                    done=completion->GetCompletedValue();
                    if(done>=e.lastSubmittedFence||done==UINT64_MAX)break;
                    if(wr==WAIT_TIMEOUT&&stream){
                        const auto q=cuStreamQueryFn(stream);
                        if(q!=CUDA_SUCCESS&&q!=CUDA_ERROR_NOT_READY){
                            cu(q,"asynchronous VFG pair drain");
                            ok=false;failed.store(true);
                            break;
                        }
                    }
                }
                if(done==UINT64_MAX||stopRequested.load(std::memory_order_relaxed))ok=false;
            }
        }
        CUDA_EXTERNAL_SEMAPHORE_WAIT_PARAMS wait{};wait.params.fence.value=value;
        ok=ok&&!failed.load()&&cu(cpuCall(2,[&]{return cuWaitExternalSemaphoresAsyncFn(&inputSemaphore,&wait,1,stream);}),"cuWaitExternalSemaphoresAsync");
        bool profiling=false;const unsigned profileSlot=unsigned(profileHead%kProfileJobs);
        if(profileGpu){
            resolveGpu();logGpu();
            if(profileHead-profileTail<kProfileJobs-1)profiling=ok&&cu(cuEventRecordFn(events[2*profileSlot],stream),"profile cuEventRecord");
            if(!profiling)profileGap=true;
        }
        if(ok&&e.boundPair!=pairSerial){
            ok=cv(cpuCall(3,[&]{return setImage(e.handle,"SrcImage0",inputs[reset?parity:1-parity].image);}),"SetImage previous")&&
                cv(cpuCall(4,[&]{return setImage(e.handle,"SrcImage1",inputs[parity].image);}),"SetImage current")&&
                cv(cpuCall(6,[&]{return setU32(e.handle,"ShotChange",reset?1u:0u);}),"SetU32 ShotChange");
            if(ok)e.boundPair=pairSerial;
        }
        if(ok&&e.boundMultiplier!=multiplier){
            ok=cv(cpuCall(7,[&]{return setU32(e.handle,"FrameMultiplier",multiplier);}),"SetU32 FrameMultiplier");
            if(ok)e.boundMultiplier=multiplier;
        }
        ok=ok&&cv(cpuCall(5,[&]{return setImage(e.handle,"DstImage0",outputs[parity+2*(sub-1)].image);}),"SetImage output")&&
            cv(cpuCall(8,[&]{return setU32(e.handle,"FrameIndex",sub);}),"SetU32 FrameIndex");
        if(ok&&testRunDelayMs>0){
            const auto until=std::chrono::steady_clock::now()+std::chrono::duration<double,std::milli>(testRunDelayMs*(second?.3:1));
            while(std::chrono::steady_clock::now()<until)std::this_thread::yield();
        }
        if(ok){
            if(injectAdaFaultRun||rejectRun)++runCount;
            if(injectAdaFaultRun&&runCount==injectAdaFaultRun){
                adaMemoryFault.store(true);
                log::warn("vfg","injected Ada Medium CUDA 700 recovery test; no failing GPU work submitted");
                ok=false;
            }else if(rejectRun&&runCount==rejectRun){log::warn("vfg","injected VFG Run rejection (test hook)");ok=false;}
            else{
                if(asynchronous)noteLaunch(value);
                ok=cv(cpuCall(9,[&]{return run(e.handle,1);}),"NvVFX_Run async");
            }
        }
        if(profiling){
            if(ok&&cu(cuEventRecordFn(events[2*profileSlot+1],stream),"profile cuEventRecord")){
                profiledSub[profileSlot]=sub;profiledSecond[profileSlot]=second;profiledAfterGap[profileSlot]=profileGap;profileGap=false;++profileHead;
            }else profileGap=true;
        }
        // Publish rejection before releasing the consumer. Its GPU copy still
        // drains, but resolveFrame must never present that slot as a success.
        if(!ok)failed.store(true);
        CUDA_EXTERNAL_SEMAPHORE_SIGNAL_PARAMS signal{};signal.params.fence.value=value;
        if(!cu(cpuCall(10,[&]{return cuSignalExternalSemaphoresAsyncFn(&outputSemaphore,&signal,1,stream);}),"cuSignalExternalSemaphoresAsync")){
            failed.store(true);
            // Exceptional recovery only: drain any earlier CUDA writes before
            // releasing a prequeued D3D wait. Normal frames never synchronize.
            cu(cuStreamSynchronizeFn(stream),"failed handoff cuStreamSynchronize");
            hr(completion->Signal(value),"release rejected VFG completion");
            ok=false;
        }
        if(ok)e.lastSubmittedFence=value;
        return ok;
    }
    void checkCudaCompletion(bool ctxAlreadyCurrent=false){
        // An accepted async Run can fail on the GPU after it returned. A
        // subsequent D3D12 wait may prevent another submission from ever
        // observing that failure.
        std::lock_guard submit(cudaSubmissionMutex);
        Current current(*this,ctxAlreadyCurrent);
        const auto result=current.active?cuStreamQueryFn(stream):CUDA_ERROR_INVALID_CONTEXT;
        if(result==CUDA_SUCCESS||result==CUDA_ERROR_NOT_READY)return;
        cu(result,"asynchronous VFG completion");
        std::lock_guard lock(jobsMutex);
        failed.store(true);
        for(auto& state:states)state.store(SubmissionState::Failed);
        if(completion->GetCompletedValue()<queuedFence)
            hr(completion->Signal(queuedFence),"release VFG waits after CUDA fault");
    }
    void work(){
        // Keep CUDA submission responsive under high-priority engine/audio load
        // without competing with MMCSS "Pro Audio" real-time threads.
        SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_ABOVE_NORMAL);
        // Keep the CUDA context bound persistently on this dedicated worker thread
        // (avoids per-subframe cuCtxPushCurrent/cuCtxPopCurrent overhead).
        Current workerCtx(*this,false);
        struct WaitTimer {
            HANDLE handle=nullptr;
            ~WaitTimer(){if(handle)CloseHandle(handle);}
            void ensure(){if(!handle)handle=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);}
            void pause(int64_t hundredNs){
                LARGE_INTEGER due{};due.QuadPart=-hundredNs;
                if(handle&&SetWaitableTimer(handle,&due,0,nullptr,nullptr,FALSE))WaitForSingleObject(handle,5);
                else std::this_thread::yield();
            }
        } yieldTimer;
        for(;;){
            Job job{};
            {
                std::unique_lock lock(jobsMutex);
                if(jobs.empty()&&!stopping){
                    if(!failed.load()&&queuedFence&&completion->GetCompletedValue()<queuedFence){
                        jobsChanged.wait_for(lock,std::chrono::milliseconds(4),[&]{return stopping||!jobs.empty();});
                    }else{
                        jobsChanged.wait(lock,[&]{return stopping||!jobs.empty()||
                            (!failed.load()&&queuedFence&&completion->GetCompletedValue()<queuedFence);});
                    }
                }
                if(jobs.empty()){
                    if(stopping)return;
                    const bool pending=!failed.load()&&queuedFence&&completion->GetCompletedValue()<queuedFence;
                    lock.unlock();
                    if(pending)checkCudaCompletion(workerCtx.active);
                    continue;
                }
                job=jobs.front();jobs.pop_front();
            }
            bool ok=false;
            try{ok=cudaJob(job,workerCtx.active);}catch(...){log::error("vfg","SDK worker exception; disabling VFG");}
            if(!ok){
                failed.store(true);
                // A context push failure/exception must also release its wait.
                // cudaJob normally signals on the CUDA stream, so only force a
                // CPU signal after draining it in the same CUDA context.
                Current current(*this,workerCtx.active);
                if(current.active&&stream)cu(cuStreamSynchronizeFn(stream),"rejected job drain");
                hr(completion->Signal(job.value),"release failed VFG job");
            }
            states[job.parity+2*(job.sub-1)].store(ok?SubmissionState::Succeeded:SubmissionState::Failed);
            logCpu();
            {std::lock_guard lock(jobsMutex);--outstanding;}
            // PERMANENT INVARIANT (AGENTS.md — 60/120 Hz fixed-refresh frame pacing & 1% low):
            // NEVER remove or zero this 4X mixed High-subframe yield by default.
            // A mixed tier's High subframe finishes close to its deadline (e.g. 4X middle
            // subframe). Letting the GPU go idle briefly once that subframe completes lets
            // its post-FG copyOutput and presentation blit execute without waiting for the
            // next subframe's CUDA time slice (L3-M2). Fast paths (2X, single-model tiers,
            // Medium+Low mixed, reset pairs, sync/export) never yield.
            // VEYRA_TEST_VFG_SUBFRAME_YIELD_MS (default 1.0 ms, 0 disables).
            if(ok&&!job.reset&&effects[0].mode==2u&&(mixed||(job.mixedFallback&&effects[1].handle))&&
               job.sub==engine::vfgPrimarySubframe(job.multiplier)&&job.sub+1<job.multiplier&&
               subframeYieldMs>0.0&&!stopRequested.load(std::memory_order_relaxed)){
                yieldTimer.ensure();
                const auto start=std::chrono::steady_clock::now();
                uint64_t completed=completion->GetCompletedValue();
                while(!failed.load()&&!stopRequested.load(std::memory_order_relaxed)&&
                      completed<job.value&&completed!=UINT64_MAX&&
                      std::chrono::steady_clock::now()-start<std::chrono::milliseconds(40)){
                    yieldTimer.pause(1000);
                    completed=completion->GetCompletedValue();
                }
                if(!failed.load()&&!stopRequested.load(std::memory_order_relaxed)&&completed!=UINT64_MAX){
                    const auto until=std::chrono::steady_clock::now()+std::chrono::duration<double,std::milli>(subframeYieldMs);
                    while(!failed.load()&&!stopRequested.load(std::memory_order_relaxed)&&
                          std::chrono::steady_clock::now()<until){
                        yieldTimer.pause(2000);
                    }
                    ++subframeYields;
                }
            }
        }
    }
    bool enqueueOnly(unsigned parity,unsigned sub,unsigned multiplier,bool reset,bool fast,bool mixedFallback,uint64_t& outToken){
        const unsigned slot=parity+2*(sub-1);
        if(!asynchronous){
            std::lock_guard submit(cudaSubmissionMutex);
            const uint64_t value=++signalValue;
            if(!hr(cpuCall(1,[&]{return context->directQueue()->Signal(producer.Get(),value);}),"signal VFG producer"))return false;
            const bool ok=cudaJob({parity,sub,multiplier,reset,inputRevision,value,fast,mixedFallback},false);
            if(!ok){
                failed.store(true);Current current(*this);
                if(current.active&&stream)cu(cuStreamSynchronizeFn(stream),"rejected synchronous job drain");
                hr(completion->Signal(value),"release failed synchronous VFG job");
            }
            states[slot].store(ok?SubmissionState::Succeeded:SubmissionState::Failed);
            outToken=value;
            logCpu();return ok;
        }
        std::lock_guard lock(jobsMutex);
        if(stopping||failed.load()||outstanding>=kOutputs){
            log::error("vfg","bounded VFG submission rejected; no GPU wait queued");return false;
        }
        const uint64_t value=++signalValue;
        if(!hr(cpuCall(1,[&]{return context->directQueue()->Signal(producer.Get(),value);}),"signal VFG producer"))return false;
        jobs.push_back({parity,sub,multiplier,reset,inputRevision,value,fast,mixedFallback});
        if(runWatcher.joinable()){std::lock_guard watch(watchMutex);watchValues.push_back(value);watchChanged.notify_one();}
        states[slot].store(SubmissionState::Pending);++outstanding;jobsChanged.notify_one();
        outToken=value;
        return true;
    }
    bool waitOnly(uint64_t value){
        std::lock_guard lock(jobsMutex);
        if(!hr(cpuCall(11,[&]{return context->directQueue()->Wait(completion.Get(),value);}),"queue wait VFG completion"))return false;
        if(value>queuedFence)queuedFence=value;
        if(failed.load()&&completion->GetCompletedValue()<value)
            hr(completion->Signal(value),"release VFG wait after concurrent CUDA fault");
        jobsChanged.notify_one();
        return true;
    }
    bool handoff(unsigned parity,unsigned sub,unsigned multiplier,bool reset,bool fast,bool mixedFallback){
        uint64_t token=0;
        const bool ok=enqueueOnly(parity,sub,multiplier,reset,fast,mixedFallback,token);
        if(!token)return false;
        if(!waitOnly(token))return false;
        return ok;
    }
    void stopWorker(){
        {std::lock_guard lock(watchMutex);watchStopping=true;watchValues.clear();}
        watchChanged.notify_all();
        if(runWatcher.joinable())runWatcher.join();
        stopRequested.store(true,std::memory_order_relaxed);
        {std::lock_guard lock(jobsMutex);stopping=true;}
        jobsChanged.notify_one();if(worker.joinable())worker.join();
    }
#endif
};
VfgBackend::VfgBackend():impl_(std::make_unique<Impl>()){}
VfgBackend::~VfgBackend(){shutdown();}

bool VfgBackend::initialize(gfx::D3D12DeviceContext& context,const std::wstring& root,unsigned width,unsigned height,DXGI_FORMAT format,unsigned multiplier,unsigned quality,bool asynchronousSubmission,bool fastFallback,unsigned mediumFlowResolution,unsigned highFlowResolution){
    shutdown();
#ifdef VEYRA_HAVE_CUDA_DRIVER_HEADERS
    if(cudaProcessPoisoned()){
        log::error("vfg","CUDA context poisoned in this process; restart Veyra before using VFG");
        return false;
    }
    // Guarantee leak-free teardown (including private CUDA context, patches,
    // env vars, and DLL refs) if any later initialization step fails.
    struct InitGuard {
        VfgBackend& self;
        bool committed=false;
        ~InitGuard(){if(!committed)self.shutdown();}
    } initGuard{*this};
    auto& p=*impl_;
    if(context.adapter().vendorId!=0x10DE||!runtimeAvailable(root)||!width||!height||multiplier<2||multiplier>FrameBatch::MaxMultiplier||quality>=engine::kVfgQualityCount||
       (format!=DXGI_FORMAT_R8G8B8A8_UNORM&&format!=DXGI_FORMAT_R10G10B10A2_UNORM)){
        log::error("vfg","unsupported adapter/runtime/dimensions/multiplier/quality/encoding");return false;
    }
    p.context=&context;p.width=width;p.height=height;p.format=format;p.maxMultiplier=multiplier;
    p.mixed=engine::vfgMixedQuality(quality);
    p.effects[0].mode=engine::vfgPrimaryMode(quality);p.effects[1].mode=engine::vfgSecondaryMode(quality);
    p.mediumFlowRes=mediumFlowResolution;
    p.highFlowRes=highFlowResolution;
    {
        wchar_t envMed[16]{};
        if(GetEnvironmentVariableW(L"VEYRA_TEST_VFG_MED_FLOW_RES",envMed,16)>0){
            const unsigned v=unsigned(std::clamp(_wtoi(envMed),360,1440));
            if(v)p.mediumFlowRes=v;
        }
        wchar_t envHigh[16]{};
        if(GetEnvironmentVariableW(L"VEYRA_TEST_VFG_HIGH_FLOW_RES",envHigh,16)>0){
            const unsigned v=unsigned(std::clamp(_wtoi(envHigh),384,540));
            if(v)p.highFlowRes=v;
        }
    }
    p.gpuShotChange=GetEnvironmentVariableW(L"VEYRA_TEST_VFG_AUTO_SHOT_CHANGE",nullptr,0)==0;
    p.profileCpu=GetEnvironmentVariableW(L"VEYRA_TEST_VFG_CPU_PROFILE",nullptr,0)>0;
    {wchar_t delay[16]{};if(GetEnvironmentVariableW(L"VEYRA_TEST_VFG_DELAY_MS",delay,16))p.testRunDelayMs=std::clamp(_wtof(delay),0.0,40.0);}
    // Permanent 60/120 Hz frame pacing invariant (AGENTS.md): 4X mixed High-subframe yield (default 1.0 ms).
    {wchar_t yield[16]{};if(GetEnvironmentVariableW(L"VEYRA_TEST_VFG_SUBFRAME_YIELD_MS",yield,16))p.subframeYieldMs=std::clamp(_wtof(yield),0.0,3.0);}
    wchar_t reject[16]{};
    const auto rejectLength=GetEnvironmentVariableW(L"VEYRA_TEST_VFG_REJECT_RUN",reject,16);
    if(rejectLength&&rejectLength<16)p.rejectRun=unsigned(std::clamp(_wtoi(reject),0,1000000));
    std::array<wchar_t,32768> system{};const auto n=GetSystemDirectoryW(system.data(),UINT(system.size()));if(!n||n>=system.size())return false;
    HMODULE driver=load(fs::path(system.data())/L"nvcuda.dll");if(!driver)return false;p.libraries.push_back(driver);
#define BIND_CU(name,exported) if(!bind(driver,exported,p.name##Fn))return false
    BIND_CU(cuInit,"cuInit");BIND_CU(cuDeviceGetCount,"cuDeviceGetCount");BIND_CU(cuDeviceGet,"cuDeviceGet");BIND_CU(cuDeviceGetLuid,"cuDeviceGetLuid");BIND_CU(cuDeviceGetAttribute,"cuDeviceGetAttribute");
    BIND_CU(cuDevicePrimaryCtxRetain,"cuDevicePrimaryCtxRetain");BIND_CU(cuDevicePrimaryCtxRelease,"cuDevicePrimaryCtxRelease_v2");
    BIND_CU(cuCtxPushCurrent,"cuCtxPushCurrent_v2");BIND_CU(cuCtxPopCurrent,"cuCtxPopCurrent_v2");
    BIND_CU(cuStreamCreate,"cuStreamCreate");BIND_CU(cuStreamDestroy,"cuStreamDestroy_v2");BIND_CU(cuStreamSynchronize,"cuStreamSynchronize");
    p.cuStreamCreateWithPriorityFn=reinterpret_cast<decltype(p.cuStreamCreateWithPriorityFn)>(GetProcAddress(driver,"cuStreamCreateWithPriority"));
    p.cuCtxGetStreamPriorityRangeFn=reinterpret_cast<decltype(p.cuCtxGetStreamPriorityRangeFn)>(GetProcAddress(driver,"cuCtxGetStreamPriorityRange"));
    BIND_CU(cuStreamQuery,"cuStreamQuery");BIND_CU(cuCtxDestroy,"cuCtxDestroy_v2");
    p.cuCtxCreateFn=reinterpret_cast<Impl::CreateContextV2>(GetProcAddress(driver,"cuCtxCreate_v2"));
    BIND_CU(cuImportExternalMemory,"cuImportExternalMemory");BIND_CU(cuExternalMemoryGetMappedBuffer,"cuExternalMemoryGetMappedBuffer");
    BIND_CU(cuDestroyExternalMemory,"cuDestroyExternalMemory");BIND_CU(cuMemFree,"cuMemFree_v2");
    BIND_CU(cuImportExternalSemaphore,"cuImportExternalSemaphore");BIND_CU(cuDestroyExternalSemaphore,"cuDestroyExternalSemaphore");
    BIND_CU(cuWaitExternalSemaphoresAsync,"cuWaitExternalSemaphoresAsync");BIND_CU(cuSignalExternalSemaphoresAsync,"cuSignalExternalSemaphoresAsync");
    BIND_CU(cuGetErrorName,"cuGetErrorName");BIND_CU(cuGetErrorString,"cuGetErrorString");
    p.profileGpu=GetEnvironmentVariableW(L"VEYRA_TEST_VFG_GPU_PROFILE",nullptr,0)>0;
    if(p.profileGpu){
        BIND_CU(cuEventCreate,"cuEventCreate");BIND_CU(cuEventRecord,"cuEventRecord");BIND_CU(cuEventQuery,"cuEventQuery");
        BIND_CU(cuEventElapsedTime,"cuEventElapsedTime");BIND_CU(cuEventDestroy,"cuEventDestroy_v2");
    }
#undef BIND_CU
    if(!p.cu(p.cuInitFn(0),"cuInit"))return false;
    int count=0;if(!p.cu(p.cuDeviceGetCountFn(&count),"cuDeviceGetCount"))return false;
    bool matched=false;
    for(int i=0;i<count;++i){CUdevice device=0;uint64_t luid=0;unsigned node=0;
        if(!p.cu(p.cuDeviceGetFn(&device,i),"cuDeviceGet")||!p.cu(p.cuDeviceGetLuidFn(reinterpret_cast<char*>(&luid),&node,device),"cuDeviceGetLuid"))return false;
        if(luid==context.adapter().luid&&node){p.device=device;matched=true;break;}
    }
    if(!matched){log::error("vfg","CUDA/D3D12 adapter LUID mismatch");return false;}
    int major=0,minor=0;
    if(!p.cu(p.cuDeviceGetAttributeFn(&major,CU_DEVICE_ATTRIBUTE_COMPUTE_CAPABILITY_MAJOR,p.device),"compute major")||
       !p.cu(p.cuDeviceGetAttributeFn(&minor,CU_DEVICE_ATTRIBUTE_COMPUTE_CAPABILITY_MINOR,p.device),"compute minor"))return false;
    if(VfgAmpereCompat::restoreUncertain()){log::error("vfg","VFG import restoration uncertain; restart before using VFG");return false;}
    const bool ampere=vfgAmpereArchitecture(major,minor);
    if(!ampere&&!vfgNativeArchitecture(major,minor)){log::error("vfg",std::format("Windows VFG requires SM86 (experimental), Ada or Blackwell; compute={}.{}",major,minor));return false;}
    const bool isAda=(major==8&&minor==9);
    const bool adaAllowFastMedium=GetEnvironmentVariableW(L"VEYRA_TEST_VFG_ADA_ALLOW_FAST_MEDIUM",nullptr,0)>0;
    bool effectiveFastFallback=fastFallback&&!p.mixed&&quality>0;
    if(effectiveFastFallback&&quality==2&&isAda&&!adaAllowFastMedium){
        log::info("vfg","skipping Medium (mode=1) fast-fallback model on Ada (SM 8.9) to prevent known SDK CUDA 700 fault (#145)");
        effectiveFastFallback=false;
    }
    if(effectiveFastFallback){
        uint64_t preBudget=0,preUsage=0;
        const bool preFastFits=context.videoMemoryInfo(preBudget,preUsage)&&preBudget>preUsage+(uint64_t(4300)<<20);
        if(!preFastFits){
            log::info("vfg",std::format("fast model not loaded: budgetMB={} usageMB={}",preBudget>>20,preUsage>>20));
            effectiveFastFallback=false;
        }
    }
    const bool willLoadHigh=p.effects[0].mode==2||(p.mixed&&p.effects[1].mode==2);
    const bool willLoadMedium=p.effects[0].mode==1||(p.mixed&&p.effects[1].mode==1)||(effectiveFastFallback&&quality==2);
    const bool adaMedium=isAda&&willLoadMedium;
    p.adaMedium=adaMedium;
    if(willLoadMedium){
        wchar_t test[16]{};
        const auto len=GetEnvironmentVariableW(L"VEYRA_TEST_VFG_ADA_FAULT_RUN",test,DWORD(std::size(test)));
        if(len&&len<std::size(test))p.injectAdaFaultRun=unsigned(std::clamp(_wtoi(test),0,1000000));
    }
    // Isolate VFG High, mixed tiers (3/4/5), and Ada Medium in a private CUDA
    // context by default on Ada/Blackwell so legacy CUDA VFG does not share the
    // primary context with NGX NR/VSR/DLSS (#517 static 47/53 blend freeze;
    // #145 Ada CUDA 700). Keep Ampere (SM 8.6, e.g. RTX 3050) on the primary
    // context where private-context init fails (#557).
    // Diagnostic override: VEYRA_TEST_VFG_PRIVATE_CONTEXT=0 forces primary
    // context for A/B testing; any other non-empty value forces private context.
    bool usePrivateContext=!ampere&&(adaMedium||willLoadHigh||p.mixed);
    {
        wchar_t privEnv[16]{};
        const auto privLen=GetEnvironmentVariableW(L"VEYRA_TEST_VFG_PRIVATE_CONTEXT",privEnv,DWORD(std::size(privEnv)));
        if(privLen>0){
            usePrivateContext=(privLen>=std::size(privEnv))||(std::wstring_view(privEnv)!=L"0");
        }
    }
    if(usePrivateContext){
        // Keep the affected provider tier off the primary context that other
        // GPU features may be using. Destroying this context does not reset
        // their allocations or streams when an illegal address poisons it.
        if(!p.cuCtxCreateFn){log::error("vfg",std::format("missing API cuCtxCreate_v2 win32={}",GetLastError()));return false;}
        const auto ctxRes=p.cuCtxCreateFn(&p.cudaContext,CU_CTX_SCHED_AUTO,p.device);
        if(ctxRes==CUDA_ERROR_ILLEGAL_ADDRESS||ctxRes==CUDA_ERROR_MISALIGNED_ADDRESS)
            g_cudaProcessPoisoned.store(true,std::memory_order_relaxed);
        if(!p.cu(ctxRes,"cuCtxCreate (VFG isolated)"))return false;
        p.privateContext=true;
        CUcontext popped=nullptr;
        if(!p.cu(p.cuCtxPopCurrentFn(&popped),"cuCtxPopCurrent (VFG isolated)")||popped!=p.cudaContext)return false;
    }else{
        const auto ctxRes=p.cuDevicePrimaryCtxRetainFn(&p.cudaContext,p.device);
        if(ctxRes==CUDA_ERROR_ILLEGAL_ADDRESS||ctxRes==CUDA_ERROR_MISALIGNED_ADDRESS)
            g_cudaProcessPoisoned.store(true,std::memory_order_relaxed);
        if(!p.cu(ctxRes,"cuDevicePrimaryCtxRetain"))return false;
        p.retained=true;
    }
    log::info("vfg",p.privateContext?"VFG uses a private CUDA context":"VFG uses the selected device's primary CUDA context");
    Impl::Current current(p);if(!current.active)return false;
    // Default-priority stream, as in 2.2.2. (The 2.2.3 overhaul created it "at the
    // least priority so D3D12 presentation is never preempted"; the least CUDA stream
    // priority is 0, the default, and CUDA stream priority does not order work against
    // D3D12 queues anyway - removed in the stabilisation, D1.)
    if(!p.cu(p.cuStreamCreateFn(&p.stream,CU_STREAM_NON_BLOCKING),"cuStreamCreate"))return false;
    if(p.profileGpu)for(auto& event:p.events)if(!p.cu(p.cuEventCreateFn(&event,CU_EVENT_DEFAULT),"cuEventCreate profile"))return false;
    const fs::path runtime=runtimeDirectory(root);
    // VFG consumes our encoded shared CUDA buffers directly. Create/Init wrap
    // these pixels without NvCVImage_Transfer or other NPP conversion effects.
    // Keep the original core/plugin/CUDA bytes; unrelated SDK image-processing
    // DLLs are not dependencies of this path (native 8/10-bit tests cover it).
    const std::array<const wchar_t*,5> dependencies={L"cudart64_12.dll",L"NVCVImage.dll",L"nvngxruntime.dll",L"NVVideoEffects.dll",L"nvVFXVideoFrameGeneration.dll"};
    HMODULE core=nullptr,image=nullptr,vfg=nullptr;
    for(auto name:dependencies){auto dll=load(runtime/name);if(!dll)return false;p.libraries.push_back(dll);
        if(!ampere){HMODULE pinned=nullptr;GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(dll),&pinned);}
        if(std::wstring_view(name)==L"NVVideoEffects.dll")core=dll;if(std::wstring_view(name)==L"NVCVImage.dll")image=dll;
        if(std::wstring_view(name)==L"nvVFXVideoFrameGeneration.dll")vfg=dll;}
    if(ampere){
        std::string why;
        if(!p.ampereCompat.install(vfg,driver,p.device,why)){log::error("vfg-ampere",why);return false;}
    }
    // Medium (Mode=1) natively reads process-wide FGX_LARGE_FLOW_RESOLUTION (default 540) via ucrtbase!getenv.
    // Apply only when explicitly configured, updating Win32 + local CRT + ucrtbase.dll without touching DLL bytes.
    if(p.mediumFlowRes!=540u){
        const std::string val=std::to_string(p.mediumFlowRes);
        setVfgRuntimeEnv("FGX_LARGE_FLOW_RESOLUTION",val.c_str());
        p.mediumEnvOwned=true;
        log::info("vfg",std::format("Medium flow short-edge={}p (via native FGX_LARGE_FLOW_RESOLUTION; default=540p)",p.mediumFlowRes));
    }else if(GetEnvironmentVariableW(L"FGX_LARGE_FLOW_RESOLUTION",nullptr,0)==0){
        p.mediumEnvOwned=false;
    }
    // High (Mode=2, dim32) opt-in experimental flow short-edge override (default 540p installs nothing).
    if(p.highFlowRes!=540u&&!VfgFlowScalePatch::restoreUncertain()){
        std::string why;
        if(!p.highFlowPatch.apply(vfg,p.highFlowRes,why)){
            log::warn("vfg-flow-scale",why);
            p.highFlowRes=540u;
        }
    }
    log::info("vfg",std::format("compatibility={} compute={}.{} medFlowRes={}p highFlowRes={}p",ampere?"SM86-experimental":"native-no-patches",major,minor,p.mediumFlowRes,p.highFlowPatch.activeResolution()));
#define BIND_VFX(member,name) if(!bind(core,name,p.member))return false
    BIND_VFX(create,"NvVFX_CreateEffect");BIND_VFX(destroy,"NvVFX_DestroyEffect");BIND_VFX(setU32,"NvVFX_SetU32");BIND_VFX(setImage,"NvVFX_SetImage");
    BIND_VFX(setStream,"NvVFX_SetCudaStream");BIND_VFX(loadEffect,"NvVFX_Load");BIND_VFX(run,"NvVFX_Run");BIND_VFX(getVersion,"NvVFX_GetVersion");
#undef BIND_VFX
#define BIND_IMAGE(member,name) if(!bind(image,name,p.member))return false
    BIND_IMAGE(imageCreate,"NvCVImage_Create");BIND_IMAGE(imageDealloc,"NvCVImage_Dealloc");BIND_IMAGE(imageDestroy,"NvCVImage_Destroy");
    BIND_IMAGE(imageInit,"NvCVImage_Init");BIND_IMAGE(fromD3D,"NvCVImage_FromD3DFormat");BIND_IMAGE(errorString,"NvCV_GetErrorStringFromCode");
#undef BIND_IMAGE
    unsigned version=0;if(!p.cv(p.getVersion(&version),"NvVFX_GetVersion"))return false;
    log::info("vfg",std::format("SDK version=0x{:08X} LUID={} compute={}.{} size={}x{} multiplier={} quality={} models={}{} shotChange={} async=1",
        version,context.adapter().luidString,major,minor,width,height,multiplier,quality,p.effects[0].mode,
        p.mixed?std::format("+{} (middle subframe {} / others {})",p.effects[1].mode,p.effects[0].mode,p.effects[1].mode):std::string(),
        p.gpuShotChange?"gpu-pair-test":"sdk-automatic"));
    D3D12_RESOURCE_DESC texture{};texture.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;texture.Width=width;texture.Height=height;texture.DepthOrArraySize=1;texture.MipLevels=1;texture.Format=format;texture.SampleDesc.Count=1;
    UINT rows=0;uint64_t rowBytes=0,total=0;context.device()->GetCopyableFootprints(&texture,0,1,0,&p.footprint,&rows,&rowBytes,&total);
    p.bytes=uint64_t(p.footprint.Footprint.RowPitch)*height;
    int pixelFormat=0,componentType=0;unsigned char layout=0;
    if(format==DXGI_FORMAT_R10G10B10A2_UNORM){
        // SDK 1.3's older FromD3DFormat helper rejects this DXGI format. The
        // packed NvCV API uses the appended RGB10A2=13 and P32=11 (interleaved).
        // NvCVImage_Create/Init and Load admit this pair; the GPU identity test
        // additionally verifies the actual R10/G10/B10/A2 bit layout.
        pixelFormat=13;componentType=11;layout=0;
    }else if(!p.cv(p.fromD3D(format,&pixelFormat,&componentType,&layout),"NvCVImage_FromD3DFormat"))return false;
    log::info("vfg",std::format("encoded format={} NvCV pixel={} component={} layout={} pitch={} sharedBytes={}",unsigned(format),pixelFormat,componentType,layout,p.footprint.Footprint.RowPitch,p.bytes*(2+2*(multiplier-1))));
    for(auto& buffer:p.inputs)if(!p.makeBuffer(buffer,pixelFormat,componentType,layout))return false;
    for(unsigned i=0;i<2*(multiplier-1);++i)if(!p.makeBuffer(p.outputs[i],pixelFormat,componentType,layout))return false;
    if(!hr(context.device()->CreateFence(0,D3D12_FENCE_FLAG_SHARED,IID_PPV_ARGS(&p.producer)),"CreateFence producer")||
       !hr(context.device()->CreateFence(0,D3D12_FENCE_FLAG_SHARED,IID_PPV_ARGS(&p.completion)),"CreateFence completion")||
       !p.importFence(p.producer.Get(),p.inputSemaphore)||!p.importFence(p.completion.Get(),p.outputSemaphore))return false;
    p.pairDrainEvent=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    // With the GPU pair test the SDK's own detection is off: it made every
    // NvVFX_Run wait on the GPU (measured 2026-10-11: host 3.5 ms -> 0.13 ms per
    // 4K Run) and repeated per subframe (+0.2 ms GPU each).
    const unsigned automaticShotChange=p.gpuShotChange?0u:1u;
    const auto createEffect=[&](Impl::Effect& e,const char* loadName){
        if(!p.cv(p.create("VideoFrameGeneration",&e.handle),"NvVFX_CreateEffect")||
           !p.cv(p.setStream(e.handle,"CudaStream",p.stream),"SetCudaStream")||
           !p.cv(p.setU32(e.handle,"InputWidth",width),"InputWidth")||!p.cv(p.setU32(e.handle,"InputHeight",height),"InputHeight")||
           !p.cv(p.setU32(e.handle,"Mode",e.mode),"Mode")||!p.cv(p.setU32(e.handle,"AutomaticShotChangeDetectionEnabled",automaticShotChange),"AutomaticShotChangeDetectionEnabled")||
           !p.cv(p.setImage(e.handle,"SrcImage0",p.inputs[0].image),"initial previous")||!p.cv(p.setImage(e.handle,"SrcImage1",p.inputs[1].image),"initial current")||
           !p.cv(p.loadEffect(e.handle),loadName)||!p.cv(p.setImage(e.handle,"DstImage0",p.outputs[0].image),"initial output")||
           !p.cv(p.setU32(e.handle,"FrameMultiplier",multiplier),"initial multiplier"))return false;
        e.boundMultiplier=multiplier;return true;
    };
    for(unsigned i=0;i<(p.mixed?2u:1u);++i)if(!createEffect(p.effects[i],i?"NvVFX_Load second model":"NvVFX_Load"))return false;
    // Live 2X: the next faster model, for the pairs the engine picks (LivePresentationTiming.h).
    // Without it the chosen model runs every pair, so a failure here costs nothing else.
    // It takes about 1.9 GB at 4K, as much again as the chosen model, which D3D's usage
    // may not count (RTX 5070, 2026-11-01), so 4.3 GB of the budget must be free.
    if(effectiveFastFallback){
        uint64_t memoryBudget=0,memoryUsage=0;
        const bool fastFits=context.videoMemoryInfo(memoryBudget,memoryUsage)&&memoryBudget>memoryUsage+(uint64_t(4300)<<20);
        if(!fastFits)log::info("vfg",std::format("fast model not loaded: budgetMB={} usageMB={}",memoryBudget>>20,memoryUsage>>20));
        else{
            auto& e=p.effects[1];e.mode=quality-1;
            const auto start=std::chrono::steady_clock::now();
            if(createEffect(e,"NvVFX_Load fast model"))log::info("vfg",std::format("fast model mode={} loadMs={:.0f}",e.mode,std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()));
            else{
                if(e.handle){p.destroy(e.handle);e.handle=nullptr;}
                log::warn("vfg","fast model unavailable; the chosen model runs every pair");
            }
        }
    }
    if(p.gpuShotChange&&!p.createShotChangeTest())return false;
    p.asynchronous=asynchronousSubmission;
    try{p.worker=std::thread([&p]{p.work();});}
    catch(...){log::error("vfg","VFG worker creation failed");return false;}
    const bool sliceWatchDisabled=[]{
        wchar_t value[64]{};
        const bool guardOff=GetEnvironmentVariableW(L"VEYRA_TEST_CUDA_SLICE_GUARD",value,64)>0&&value[0]==L'0'&&value[1]==0;
        const bool probeActive=GetEnvironmentVariableW(L"VEYRA_TEST_CUDA_SLICE_PROBE_MS",value,64)>0&&std::wcstod(value,nullptr)>0.0;
        return guardOff&&!probeActive;
    }();
    if(p.asynchronous&&!sliceWatchDisabled){
        try{p.runWatcher=std::thread([&p]{p.watchRuns();});}
        catch(...){log::warn("vfg","CUDA run watcher unavailable; present slice guard off");}
    }
    log::info("vfg",std::format("SDK submission={} capacity={} (CUDA work remains serial)",p.asynchronous?"bounded worker":"graph owner",kOutputs));
    p.ready=true;initGuard.committed=true;log::info("vfg","native VFG initialized; GPU-only D3D12 buffer/fence bridge");return true;
#else
    (void)context;(void)root;(void)width;(void)height;(void)format;(void)multiplier;(void)quality;(void)asynchronousSubmission;(void)fastFallback;
    log::error("vfg","VFG unavailable: configure VEYRA_CUDA_DRIVER_INCLUDE_DIR");return false;
#endif
}
bool VfgBackend::adaMediumMemoryFault() const {
#ifdef VEYRA_HAVE_CUDA_DRIVER_HEADERS
    return impl_&&impl_->adaMemoryFault.load();
#else
    return false;
#endif
}
bool VfgBackend::created()const{
#ifdef VEYRA_HAVE_CUDA_DRIVER_HEADERS
    return impl_->ready;
#else
    return false;
#endif
}
bool VfgBackend::capture(ID3D12GraphicsCommandList* list,ID3D12Resource* texture,unsigned parity,CaptureMode mode){
#ifdef VEYRA_HAVE_CUDA_DRIVER_HEADERS
    auto& p=*impl_;if(!p.ready||p.failed.load()||!list||!texture||parity>1)return false;
    const auto desc=texture->GetDesc();if(desc.Width!=p.width||desc.Height!=p.height||desc.Format!=p.format)return false;
    auto* buffer=p.inputs[parity].resource.Get();
    D3D12_RESOURCE_BARRIER barrier{};barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;barrier.Transition={buffer,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_DEST};
    list->ResourceBarrier(1,&barrier);
    D3D12_TEXTURE_COPY_LOCATION src{};src.pResource=texture;src.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    D3D12_TEXTURE_COPY_LOCATION dst{};dst.pResource=buffer;dst.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;dst.PlacedFootprint=p.footprint;
    list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
    if(p.gpuShotChange&&mode!=CaptureMode::HistoryOnly)
        p.recordShotChangeTest(list,parity,mode==CaptureMode::ComparePair);
    else{std::swap(barrier.Transition.StateBefore,barrier.Transition.StateAfter);list->ResourceBarrier(1,&barrier);}
    ++p.inputRevision;return true;
#else
    (void)list;(void)texture;(void)parity;(void)mode;return false;
#endif
}
bool VfgBackend::refreshInputRegion(ID3D12GraphicsCommandList* list,ID3D12Resource* texture,unsigned parity,const D3D12_BOX& box){
#ifdef VEYRA_HAVE_CUDA_DRIVER_HEADERS
    auto& p=*impl_;if(!p.ready||p.failed.load()||!list||!texture||parity>1)return false;
    if(box.left>=box.right||box.top>=box.bottom||box.right>p.width||box.bottom>p.height)return false;
    const auto desc=texture->GetDesc();if(desc.Width!=p.width||desc.Height!=p.height||desc.Format!=p.format)return false;
    auto* buffer=p.inputs[parity].resource.Get();
    D3D12_RESOURCE_BARRIER barrier{};barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;barrier.Transition={buffer,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_DEST};
    list->ResourceBarrier(1,&barrier);
    D3D12_TEXTURE_COPY_LOCATION src{};src.pResource=texture;src.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    D3D12_TEXTURE_COPY_LOCATION dst{};dst.pResource=buffer;dst.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;dst.PlacedFootprint=p.footprint;
    list->CopyTextureRegion(&dst,box.left,box.top,0,&src,&box);
    std::swap(barrier.Transition.StateBefore,barrier.Transition.StateAfter);
    list->ResourceBarrier(1,&barrier);
    return true;
#else
    (void)list;(void)texture;(void)parity;(void)box;return false;
#endif
}
bool VfgBackend::fastReady()const{
#ifdef VEYRA_HAVE_CUDA_DRIVER_HEADERS
    return impl_->ready&&impl_->effects[1].handle;
#else
    return false;
#endif
}
bool VfgBackend::generate(unsigned parity,unsigned sub,unsigned multiplier,bool reset,bool fast,bool mixedFallback){
#ifdef VEYRA_HAVE_CUDA_DRIVER_HEADERS
    auto& p=*impl_;if(!p.ready||p.failed.load()||parity>1||multiplier<2||multiplier>p.maxMultiplier||sub<1||sub>=multiplier)return false;
    return p.handoff(parity,sub,multiplier,reset,fast,mixedFallback);
#else
    (void)parity;(void)sub;(void)multiplier;(void)reset;(void)fast;(void)mixedFallback;return false;
#endif
}
bool VfgBackend::enqueueGenerate(unsigned parity,unsigned sub,unsigned multiplier,bool reset,bool fast,uint64_t& token,bool mixedFallback){
#ifdef VEYRA_HAVE_CUDA_DRIVER_HEADERS
    auto& p=*impl_;if(!p.ready||p.failed.load()||parity>1||multiplier<2||multiplier>p.maxMultiplier||sub<1||sub>=multiplier)return false;
    return p.enqueueOnly(parity,sub,multiplier,reset,fast,mixedFallback,token);
#else
    (void)parity;(void)sub;(void)multiplier;(void)reset;(void)fast;(void)mixedFallback;token=0;return false;
#endif
}
int64_t VfgBackend::cudaRunStartHost100ns()const{
#ifdef VEYRA_HAVE_CUDA_DRIVER_HEADERS
    return impl_->ready&&!impl_->failed.load()?impl_->runStartHost.load(std::memory_order_acquire):0;
#else
    return 0;
#endif
}
bool VfgBackend::waitCompletion(uint64_t token){
#ifdef VEYRA_HAVE_CUDA_DRIVER_HEADERS
    auto& p=*impl_;if(!p.ready||!token)return false;
    return p.waitOnly(token);
#else
    (void)token;return false;
#endif
}
VfgBackend::SubmissionState VfgBackend::submissionState(unsigned slot)const{
#ifdef VEYRA_HAVE_CUDA_DRIVER_HEADERS
    return slot<kOutputs&&!impl_->failed.load()?impl_->states[slot].load():SubmissionState::Failed;
#else
    (void)slot;return SubmissionState::Failed;
#endif
}
bool VfgBackend::copyOutput(ID3D12GraphicsCommandList* list,ID3D12Resource* texture,unsigned slot){
#ifdef VEYRA_HAVE_CUDA_DRIVER_HEADERS
    auto& p=*impl_;if(!p.ready||!list||!texture||slot>=2*(p.maxMultiplier-1))return false;
    const auto desc=texture->GetDesc();if(desc.Width!=p.width||desc.Height!=p.height||desc.Format!=p.format)return false;
    auto* buffer=p.outputs[slot].resource.Get();
    D3D12_TEXTURE_COPY_LOCATION src{};src.pResource=buffer;src.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;src.PlacedFootprint=p.footprint;
    D3D12_TEXTURE_COPY_LOCATION dst{};dst.pResource=texture;dst.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    if(!p.gpuShotChange){
        D3D12_RESOURCE_BARRIER barrier{};transition(barrier,buffer,D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->ResourceBarrier(1,&barrier);
        list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
        std::swap(barrier.Transition.StateBefore,barrier.Transition.StateAfter);list->ResourceBarrier(1,&barrier);return true;
    }
    // On a cut every subframe of the pair shows the current input B, as the
    // SDK's own detection did. The GPU picks the copy source by predication on
    // the pair test result: no readback, no CPU wait, no extra pass.
    auto* current=p.inputs[slot%2].resource.Get();
    std::array<D3D12_RESOURCE_BARRIER,3> barriers{};UINT count=2;
    transition(barriers[0],buffer,D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_SOURCE);
    transition(barriers[1],current,D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_SOURCE);
    if(p.cutState!=D3D12_RESOURCE_STATE_PREDICATION){
        transition(barriers[2],p.cutResults.Get(),p.cutState,D3D12_RESOURCE_STATE_PREDICATION);count=3;p.cutState=D3D12_RESOURCE_STATE_PREDICATION;
    }
    list->ResourceBarrier(count,barriers.data());
    const UINT64 flag=(slot%2)*8;
    list->SetPredication(p.cutResults.Get(),flag,D3D12_PREDICATION_OP_NOT_EQUAL_ZERO);   // skipped on a cut
    list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
    src.pResource=current;
    list->SetPredication(p.cutResults.Get(),flag,D3D12_PREDICATION_OP_EQUAL_ZERO);       // skipped unless a cut
    list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
    list->SetPredication(nullptr,0,D3D12_PREDICATION_OP_EQUAL_ZERO);
    transition(barriers[0],buffer,D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_COMMON);
    transition(barriers[1],current,D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_COMMON);
    list->ResourceBarrier(2,barriers.data());return true;
#else
    (void)list;(void)texture;(void)slot;return false;
#endif
}
ID3D12Resource* VfgBackend::shotChangeResults()const{
#ifdef VEYRA_HAVE_CUDA_DRIVER_HEADERS
    return impl_->gpuShotChange?impl_->cutResults.Get():nullptr;
#else
    return nullptr;
#endif
}
void VfgBackend::shutdown(){
#ifdef VEYRA_HAVE_CUDA_DRIVER_HEADERS
    auto& p=*impl_;p.ready=false;p.stopWorker();
    const bool hadAdaFault=p.adaMemoryFault.load();
    bool teardownPoisoned=false;
    const auto isPoisonCode=[](CUresult code){
        return code==CUDA_ERROR_ILLEGAL_ADDRESS||code==CUDA_ERROR_MISALIGNED_ADDRESS;
    };
    if(p.cudaContext&&p.cuCtxPushCurrentFn&&p.cuCtxPopCurrentFn){
        Impl::Current current(p);
        if(current.active){
            // This is teardown, not per-frame synchronization. The graph owner
            // drains its direct queue before destroying shared staging buffers.
            if(p.stream){
                const auto syncRes=p.cuStreamSynchronizeFn(p.stream);
                if(isPoisonCode(syncRes))teardownPoisoned=true;
                p.cu(syncRes,"teardown cuStreamSynchronize");
            }
            for(auto& e:p.effects)if(e.handle){p.destroy(e.handle);e.handle=nullptr;log::info("vfg","NvVFX_DestroyEffect completed (void API)");}
            for(auto& b:p.outputs)p.releaseBuffer(b);for(auto& b:p.inputs)p.releaseBuffer(b);
            for(auto event:p.events)if(event)p.cu(p.cuEventDestroyFn(event),"cuEventDestroy profile");
            if(p.outputSemaphore)p.cu(p.cuDestroyExternalSemaphoreFn(p.outputSemaphore),"destroy output semaphore");
            if(p.inputSemaphore)p.cu(p.cuDestroyExternalSemaphoreFn(p.inputSemaphore),"destroy input semaphore");
            if(p.stream)p.cu(p.cuStreamDestroyFn(p.stream),"cuStreamDestroy");
        }else if(hadAdaFault){
            teardownPoisoned=true;
        }
    }
    if(p.retained&&p.cuDevicePrimaryCtxReleaseFn){
        p.cu(p.cuDevicePrimaryCtxReleaseFn(p.device),"cuDevicePrimaryCtxRelease");
        p.retained=false;
    }
    if(p.privateContext&&p.cudaContext&&p.cuCtxDestroyFn){
        const auto destroyRes=p.cuCtxDestroyFn(p.cudaContext);
        if(isPoisonCode(destroyRes))teardownPoisoned=true;
        p.cu(destroyRes,"cuCtxDestroy (VFG isolated)");
        p.cudaContext=nullptr;
        p.privateContext=false;
    }
    if(hadAdaFault&&teardownPoisoned&&p.cuCtxCreateFn&&p.cuCtxDestroyFn){
        // Do NOT call cuDevicePrimaryCtxReset_v2: NGX NR/VSR may share the primary context.
        // Probe with a fresh isolated context to confirm sticky process-wide CUDA poison.
        CUcontext probeCtx=nullptr;
        const auto probeRes=p.cuCtxCreateFn(&probeCtx,CU_CTX_SCHED_AUTO,p.device);
        if(probeRes==CUDA_SUCCESS&&probeCtx){
            CUcontext popped=nullptr;
            if(p.cuCtxPopCurrentFn)(void)p.cuCtxPopCurrentFn(&popped);
            (void)p.cuCtxDestroyFn(probeCtx);
        }else if(isPoisonCode(probeRes)){
            g_cudaProcessPoisoned.store(true,std::memory_order_relaxed);
            log::error("vfg-cuda",std::format("CUDA process context poisoned after Ada Medium fault (probe cuCtxCreate_v2 result={}); restart Veyra to restore VFG",unsigned(probeRes)));
        }
    }
    if(p.mediumEnvOwned){setVfgRuntimeEnv("FGX_LARGE_FLOW_RESOLUTION","");p.mediumEnvOwned=false;}
    if(!p.highFlowPatch.reset())log::error("vfg-flow-scale","cannot prove VFG High flow patch restoration; keeping safe state until process exit");
    if(!p.ampereCompat.reset())log::error("vfg-ampere","cannot prove restoration; compatibility modules retained until process exit");
    p.producer.Reset();p.completion.Reset();
    if(p.pairDrainEvent){CloseHandle(p.pairDrainEvent);p.pairDrainEvent=nullptr;}
    for(auto i=p.libraries.rbegin();i!=p.libraries.rend();++i)FreeLibrary(*i);
    impl_=std::make_unique<Impl>();
#endif
}
}
