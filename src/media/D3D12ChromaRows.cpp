#include "veyra/media/D3D12ChromaRows.h"
#include "veyra/Log.h"
#include "veyra/pipeline/GpuPassUtils.h"
#include <array>
#include <format>
#include <string>

namespace veyra::media {
namespace {
using Microsoft::WRL::ComPtr;
// In the order of the PASS_ numbers in DeinterlaceChromaRows.hlsl.
enum Pass:unsigned{Measure,Decide,Place,kPasses};
constexpr std::array<const char*,kPasses> kNames{"Measure","Decide","Place"};
constexpr unsigned kSrvs=2,kUavs=2,kSlotsPerDispatch=kSrvs+kUavs;
struct View{ID3D12Resource* resource=nullptr;DXGI_FORMAT format=DXGI_FORMAT_R8_UNORM;unsigned slice=0,plane=0;bool array=false;};
}
struct D3D12ChromaRows::Impl {
    ComPtr<ID3D12Device> device;
    unsigned width=0,height=0,inFlight=0;
    bool tenBit=false;
    std::array<pipeline::ComputePass,kPasses> passes;
    pipeline::DescriptorStager stager;
    pipeline::StateTracker states;
    unsigned slots=0,nextSlot=0;
    ComPtr<ID3D12Resource> sums,verdict,laid;

    DXGI_FORMAT lumaFormat()const{return tenBit?DXGI_FORMAT_R16_UINT:DXGI_FORMAT_R8_UINT;}
    DXGI_FORMAT chromaFormat()const{return tenBit?DXGI_FORMAT_R16G16_UINT:DXGI_FORMAT_R8G8_UINT;}
    void run(ID3D12GraphicsCommandList* list,Pass which,unsigned keptLines,const std::array<View,kSrvs>& inputs,
            const std::array<View,kUavs>& outputs,unsigned groupsX,unsigned groupsY){
        const auto& heap=passes[0].heap;
        const auto increment=passes[0].increment;
        const unsigned base=nextSlot;
        nextSlot=(nextSlot+kSlotsPerDispatch)%slots;
        for(unsigned n=0;n<kSrvs;++n){
            const auto& input=inputs[n];
            D3D12_SHADER_RESOURCE_VIEW_DESC desc{};
            desc.Format=input.format;
            desc.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            desc.ViewDimension=input.array?D3D12_SRV_DIMENSION_TEXTURE2DARRAY:D3D12_SRV_DIMENSION_TEXTURE2D;
            if(input.array)desc.Texture2DArray={0,1,input.slice,1,input.plane,0};
            else desc.Texture2D={0,1,input.plane,0};
            stager.stageSrv(input.resource,&desc,heap.Get(),base+n);
        }
        for(unsigned n=0;n<kUavs;++n){
            const auto& output=outputs[n];
            D3D12_UNORDERED_ACCESS_VIEW_DESC desc{};
            desc.Format=output.format;
            desc.ViewDimension=D3D12_UAV_DIMENSION_TEXTURE2D;
            desc.Texture2D.PlaneSlice=output.plane;
            device->CreateUnorderedAccessView(output.resource,nullptr,&desc,
                {heap->GetCPUDescriptorHandleForHeapStart().ptr+SIZE_T(base+kSrvs+n)*increment});
        }
        states.flushBarriers(list);
        const uint32_t constants[8]{width,height,keptLines,tenBit?6u:0u,tenBit?1023u:255u,0,0,0};
        const auto start=heap->GetGPUDescriptorHandleForHeapStart().ptr;
        passes[which].bind(list,reinterpret_cast<const float*>(constants),start+UINT64(base)*increment,start+UINT64(base+kSrvs)*increment);
        list->Dispatch(groupsX,groupsY,1);
    }
};
D3D12ChromaRows::D3D12ChromaRows()=default;
D3D12ChromaRows::~D3D12ChromaRows()=default;
bool D3D12ChromaRows::open(ID3D12Device* device,unsigned width,unsigned height,bool tenBit,unsigned inFlight){
    impl_.reset();
    auto impl=std::make_unique<Impl>();
    auto& i=*impl;
    if(!device||!width||!height||!inFlight)return false;
    i.device=device;i.width=width;i.height=height;i.tenBit=tenBit;i.inFlight=inFlight;
    i.slots=(inFlight+1)*kPasses*kSlotsPerDispatch;
    for(unsigned n=0;n<kPasses;++n){
        std::vector<uint8_t> shader;
        const auto name=std::string("DeinterlaceChromaRows")+kNames[n]+".dxil";
        if(!pipeline::loadShaderBytes(name.c_str(),shader)||!i.passes[n].create(device,shader,n?1:i.slots,kSrvs,kUavs)){
            log::error("deinterlace",std::format("colour row pass {} failed, device state 0x{:08X}",kNames[n],unsigned(device->GetDeviceRemovedReason())));
            return false;
        }
        if(n)i.passes[n].heap=i.passes[0].heap;   // one heap for all, no switching between passes
    }
    // Sums and verdict start as zeros: nothing known, the usual rows.
    i.sums=pipeline::makeTexture(device,2*7,1,DXGI_FORMAT_R32_UINT,true);
    i.verdict=pipeline::makeTexture(device,1+2*7,1,DXGI_FORMAT_R32_FLOAT,true);
    i.laid=pipeline::makeTexture(device,width/2,height/2,i.chromaFormat(),true);
    if(!i.sums||!i.verdict||!i.laid||!i.stager.initialize(device,kSrvs*2)){
        log::error("deinterlace",std::format("colour rows could not be set up for {}x{}",width,height));
        return false;
    }
    impl_=std::move(impl);
    return true;
}
bool D3D12ChromaRows::opened(ID3D12Device* device,unsigned width,unsigned height,bool tenBit,unsigned inFlight)const{
    return impl_&&impl_->device.Get()==device&&impl_->width==width&&impl_->height==height&&impl_->tenBit==tenBit&&impl_->inFlight==inFlight;
}
void D3D12ChromaRows::measure(ID3D12GraphicsCommandList* list,const Plane& luma,const Plane& chroma,unsigned keptLines){
    auto& i=*impl_;
    const View sums{i.sums.Get(),DXGI_FORMAT_R32_UINT},verdict{i.verdict.Get(),DXGI_FORMAT_R32_FLOAT};
    i.states.queueUavAccess(list,i.sums.Get());
    i.run(list,Measure,keptLines,{View{luma.texture,i.lumaFormat(),luma.slice,luma.plane,true},
        View{chroma.texture,i.chromaFormat(),chroma.slice,chroma.plane,true}},{sums,View{}},(i.width/2+7)/8,(i.height/4+7)/8);
    i.states.queueUavAccess(list,i.sums.Get());
    i.states.queueUavAccess(list,i.verdict.Get());
    i.run(list,Decide,keptLines,{},{sums,verdict},1,1);
    i.states.transition(list,i.verdict.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
}
ID3D12Resource* D3D12ChromaRows::verdict()const{return impl_->verdict.Get();}
void D3D12ChromaRows::beginLaid(ID3D12GraphicsCommandList* list){
    impl_->states.queueUavAccess(list,impl_->laid.Get());
    impl_->states.flushBarriers(list);
}
ID3D12Resource* D3D12ChromaRows::laid()const{return impl_->laid.Get();}
void D3D12ChromaRows::place(ID3D12GraphicsCommandList* list,const Plane& output){
    auto& i=*impl_;
    i.states.queueTransition(list,i.laid.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    i.run(list,Place,0,{View{i.laid.Get(),i.chromaFormat()},View{i.verdict.Get(),DXGI_FORMAT_R32_FLOAT}},
        {View{output.texture,i.chromaFormat(),0,output.plane},View{}},(i.width/2+7)/8,(i.height/2+7)/8);
}
}
