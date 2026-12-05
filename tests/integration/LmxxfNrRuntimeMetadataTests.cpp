// Real upstream modules and real D3D12 objects. No PrepareFrame/HIP inference.
#include "veyra/pipeline/LmxxfNrBackend.h"
#include "veyra/gfx/D3D12DeviceContext.h"
#include <iostream>
#include <memory>
#include <cstdlib>
#include <string_view>
using namespace veyra;
int wmain(int argc,wchar_t** argv){
    if(argc!=3&&argc!=4)return 2;
    const std::filesystem::path runtime=argv[1],scratch=argv[2];
    if(!runtime.is_absolute()||!scratch.is_absolute()||std::filesystem::exists(scratch))return 2;
    unsigned failures=0,checks=0;
    auto check=[&](bool ok,const char* text){++checks;failures+=!ok;std::cout<<(ok?"PASS ":"FAIL ")<<text<<std::endl;};
    gfx::D3D12DeviceContext ctx;Status status=Status::Ok;gfx::DeviceContextDesc desc{};
    if(!ctx.initialize(desc,status))return 2;
    pipeline::LmxxfNrBackend smallBackend,original;
    if(argc==4){
        if(std::wstring_view(argv[3])!=L"--reject-config")return 2;
        check(!smallBackend.open(runtime,ctx.device(),ctx.directQueue(),0x1002,true)&&
            smallBackend.error().find("Veyra-owned history")!=std::string::npos,
            "real runtime config is checked inside its own CRT after Create");
        check(!smallBackend.ready(),"rejected real runtime context is fully closed");
        return failures?1:0;
    }
    check(!smallBackend.open(runtime,ctx.device(),ctx.directQueue(),0x10de),"actual NVIDIA vendor remains blocked");
    _putenv_s("DLSS5_MULTI_PASS","3"); // Must not override either compiled model.
    check(smallBackend.open(runtime,ctx.device(),ctx.directQueue(),0x1002,true),"real Small Create/PrepareSession metadata");
    check(original.open(runtime,ctx.device(),ctx.directQueue(),0x1002,false),"real Original metadata coexists with Small");
    check(smallBackend.ready()&&original.ready()&&smallBackend.admits(1920,1080)&&!smallBackend.admits(3840,2160),"actual capability budget retained");
    original.close();check(smallBackend.ready(),"closing Original preserves Small session");smallBackend.close();
    _putenv_s("DLSS5_MULTI_PASS","");
    _putenv_s("DLSS5_TEMPORAL_MODE","1");
    check(!smallBackend.open(runtime,ctx.device(),ctx.directQueue(),0x1002,true),"hidden temporal mode cannot silently select Original geometry");
    _putenv_s("DLSS5_TEMPORAL_MODE","");
    std::filesystem::create_directories(scratch/L"assets");
    std::filesystem::copy_file(runtime/L"LmxxfNrRuntime.dll",scratch/L"LmxxfNrRuntime.dll");
    check(!smallBackend.open(scratch,ctx.device(),ctx.directQueue(),0x1002,true)&&smallBackend.error().find("Small model assets")!=std::string::npos,"real missing Small assets fail before Create; no silent fallback");
    std::filesystem::copy_file(runtime/L"LmxxfNrRuntime-Original.dll",scratch/L"LmxxfNrRuntime.dll",std::filesystem::copy_options::overwrite_existing);
    check(!smallBackend.open(scratch,ctx.device(),ctx.directQueue(),0x1002,true)&&smallBackend.error().find("model module mismatch")!=std::string::npos,"actual swapped module refuses wrong model");
    check(original.open(runtime,ctx.device(),ctx.directQueue(),0x1002,false),"real module reopens after metadata teardown");original.close();
    // an idle session is parked across graph rebuilds and reused only for
    // the same device, queue, runtime directory and model.
    {
        auto parked=std::make_unique<pipeline::LmxxfNrBackend>();
        check(parked->open(runtime,ctx.device(),ctx.directQueue(),0x1002,true)&&parked->idle(),"fresh session is idle");
        const auto key=parked->parkKey();auto* identity=parked.get();
        check(pipeline::LmxxfNrBackend::park(std::move(parked)),"idle session parks");
        auto otherModel=key;otherModel.performance=false;
        check(!pipeline::LmxxfNrBackend::takeParked(otherModel),"different model is not reused (and closes the parked one)");
        check(!pipeline::LmxxfNrBackend::takeParked(key),"slot is empty after a mismatch");
        auto again=std::make_unique<pipeline::LmxxfNrBackend>();
        check(again->open(runtime,ctx.device(),ctx.directQueue(),0x1002,true),"reopen for the reuse check");
        identity=again.get();
        check(pipeline::LmxxfNrBackend::park(std::move(again)),"parks again");
        auto reused=pipeline::LmxxfNrBackend::takeParked(key);
        check(reused&&reused.get()==identity&&reused->ready(),"same key returns the same live session");
        check(reused&&pipeline::LmxxfNrBackend::park(std::move(reused)),"re-park");
        pipeline::LmxxfNrBackend::releaseParked("test");
        check(!pipeline::LmxxfNrBackend::takeParked(key),"releaseParked empties the slot");
    }
    // a job left behind by a failed frame (inputs recorded, never enqueued or
    // retired) neither blocks the next frame nor stops the session from being parked.
    // The recorded lists are never executed, so no inference runs.
    {
        D3D12_HEAP_PROPERTIES heap{};heap.Type=D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC rd{};rd.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;rd.Width=1920;rd.Height=1080;
        rd.DepthOrArraySize=1;rd.MipLevels=1;rd.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;rd.SampleDesc.Count=1;
        rd.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        Microsoft::WRL::ComPtr<ID3D12Resource> color;Microsoft::WRL::ComPtr<ID3D12CommandAllocator> alloc;
        Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> list;
        const bool made=SUCCEEDED(ctx.device()->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&rd,
            D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,nullptr,IID_PPV_ARGS(&color)))&&
            SUCCEEDED(ctx.device()->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&alloc)))&&
            SUCCEEDED(ctx.device()->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,alloc.Get(),nullptr,IID_PPV_ARGS(&list)));
        check(made,"test frame resources");
        auto backend=std::make_unique<pipeline::LmxxfNrBackend>();
        check(made&&backend->open(runtime,ctx.device(),ctx.directQueue(),0x1002,true),"open for the leftover-job check");
        if(made&&backend->ready()){
            const bool first=backend->recordInputs(list.Get(),color.Get(),1,true);
            check(first?!backend->idle():backend->idle(),"a failed input leaves no job; a recorded one stays until retired");
            list->Close();list->Reset(alloc.Get(),nullptr);
            const bool second=backend->recordInputs(list.Get(),color.Get(),2,false);
            check(second==first,"the next frame is not refused because of the leftover job");
            list->Close();
            const auto key=backend->parkKey();auto* identity=backend.get();
            check(pipeline::LmxxfNrBackend::park(std::move(backend)),"session with a leftover job still parks");
            auto reused=pipeline::LmxxfNrBackend::takeParked(key);
            check(reused&&reused.get()==identity&&reused->idle(),"parked session is reused idle");
            reused.reset();
        }
    }
    uint32_t removed=0;check(ctx.checkDeviceAlive(removed),"device alive after metadata lifecycle");
    std::cout<<"Real lmxxf metadata: "<<checks<<" checks, "<<failures<<" failures. NO AMD inference/quality/performance measured.\n";
    return failures?1:0;
}
