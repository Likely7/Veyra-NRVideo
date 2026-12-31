#include "veyra/media/D3D12Nnedi.h"
#include "veyra/Log.h"
#include "veyra/pipeline/GpuPassUtils.h"
#include <format>

namespace veyra::media {
namespace {
// DeinterlaceNnediShare.hlsl: three pictures in, share and field lines out.
// DeinterlaceNnedi.dxil: the pictures and those two in, the finished plane out.
constexpr unsigned kPictures=3,kSrvs=kPictures+2,kUavs=2,kPassSlots=kSrvs+kUavs,kFieldSlots=2*kPassSlots;
}
struct D3D12Nnedi::Impl {
    ID3D12Device* device=nullptr;
    unsigned width=0,height=0,fields=0,nextField=0;
    DXGI_FORMAT lumaFormat=DXGI_FORMAT_UNKNOWN;
    pipeline::ComputePass sharePass,fillPass;
    pipeline::DescriptorStager stager;
    pipeline::StateTracker states;
    Microsoft::WRL::ComPtr<ID3D12Resource> share,lines;

    void readPlane(const Picture& picture,unsigned slot){
        D3D12_SHADER_RESOURCE_VIEW_DESC view{};
        view.Format=lumaFormat;
        view.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
        view.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        view.Texture2DArray.MipLevels=1;
        view.Texture2DArray.FirstArraySlice=picture.slice;
        view.Texture2DArray.ArraySize=1;
        stager.stageSrv(picture.texture,&view,sharePass.heap.Get(),slot);
    }
    void read(ID3D12Resource* texture,DXGI_FORMAT format,unsigned slot){
        D3D12_SHADER_RESOURCE_VIEW_DESC view{};
        view.Format=format;
        view.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
        view.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        view.Texture2D.MipLevels=1;
        stager.stageSrv(texture,&view,sharePass.heap.Get(),slot);
    }
    void write(ID3D12Resource* texture,DXGI_FORMAT format,unsigned slot){
        pipeline::makeUav(device,texture,format,{sharePass.heap->GetCPUDescriptorHandleForHeapStart().ptr+SIZE_T(slot)*sharePass.increment});
    }
    uint64_t gpuHandle(unsigned slot)const{return sharePass.heap->GetGPUDescriptorHandleForHeapStart().ptr+uint64_t(slot)*sharePass.increment;}
};
D3D12Nnedi::D3D12Nnedi()=default;
D3D12Nnedi::~D3D12Nnedi()=default;
bool D3D12Nnedi::open(ID3D12Device* device,unsigned width,unsigned height,bool tenBit,unsigned inFlight){
    impl_.reset();
    auto impl=std::make_unique<Impl>();
    auto& i=*impl;
    i.device=device;i.width=width;i.height=height;i.fields=inFlight;
    i.lumaFormat=tenBit?DXGI_FORMAT_R16_UINT:DXGI_FORMAT_R8_UINT;
    std::vector<uint8_t> shareShader,fillShader;
    if(!device||!inFlight||!pipeline::loadShaderBytes("DeinterlaceNnediShare.dxil",shareShader)||
            !pipeline::loadShaderBytes("DeinterlaceNnedi.dxil",fillShader)||
            !i.sharePass.create(device,shareShader,inFlight*kFieldSlots,kSrvs,kUavs)||
            !i.fillPass.create(device,fillShader,1,kSrvs,kUavs,8,0,true)||
            !i.stager.initialize(device,kFieldSlots)||
            !(i.share=pipeline::makeTexture(device,width,height/2,DXGI_FORMAT_R8_UNORM,true))||
            !(i.lines=pipeline::makeTexture(device,width,height/2,DXGI_FORMAT_R16_FLOAT,true))){
        log::error("deinterlace",std::format("NNEDI setup failed for {}x{}, device state 0x{:08X}",width,height,
            unsigned(device?device->GetDeviceRemovedReason():E_POINTER)));
        return false;
    }
    i.fillPass.heap=i.sharePass.heap;   // one heap for both, no switching between passes
    impl_=std::move(impl);
    return true;
}
void D3D12Nnedi::record(ID3D12GraphicsCommandList* list,const std::array<Picture,3>& pictures,ID3D12Resource* output,const std::array<uint32_t,8>& constants){
    auto& i=*impl_;
    const unsigned share=i.nextField*kFieldSlots,fill=share+kPassSlots;
    i.nextField=(i.nextField+1)%i.fields;
    for(const unsigned base:{share,fill}){
        for(unsigned n=0;n<kPictures;++n)i.readPlane(pictures[n],base+n);
        i.read(i.share.Get(),DXGI_FORMAT_R8_UNORM,base+kPictures);
        i.read(i.lines.Get(),DXGI_FORMAT_R16_FLOAT,base+kPictures+1);
    }
    i.write(i.share.Get(),DXGI_FORMAT_R8_UNORM,share+kSrvs);
    i.write(i.lines.Get(),DXGI_FORMAT_R16_FLOAT,share+kSrvs+1);
    i.write(output,i.lumaFormat,fill+kSrvs);
    i.write(nullptr,i.lumaFormat,fill+kSrvs+1);

    const auto* values=reinterpret_cast<const float*>(constants.data());
    i.states.queueUavAccess(list,i.share.Get());
    i.states.queueUavAccess(list,i.lines.Get());
    i.states.flushBarriers(list);
    i.sharePass.bind(list,values,i.gpuHandle(share),i.gpuHandle(share+kSrvs));
    list->Dispatch((i.width+63)/64,i.height/2,1);
    i.states.queueTransition(list,i.share.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    i.states.queueTransition(list,i.lines.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    i.states.flushBarriers(list);
    i.fillPass.bind(list,values,i.gpuHandle(fill),i.gpuHandle(fill+kSrvs));
    list->Dispatch((i.width+7)/8,(i.height/2+7)/8,1);
}
}
