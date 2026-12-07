#include "veyra/gfx/CommandSlotRing.h"
#include "veyra/gfx/D3D12DeviceContext.h"
#include "veyra/pipeline/Lanczos2Reduce.h"
#include <string_view>
#include <DirectXPackedVector.h>
#include <array>
#include <bit>
#include <cstring>
#include <d3d12sdklayers.h>
#include <iostream>
#include <random>

namespace {
using namespace veyra;
using namespace veyra::pipeline;
constexpr auto LinearFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
constexpr auto ProxyFormat = DXGI_FORMAT_R8G8B8A8_UNORM;

struct Footprint {
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
    UINT64 bytes=0, rowBytes=0;
    UINT rows=0;

    explicit Footprint(ID3D12Device* device, ID3D12Resource* texture) {
        const auto desc=texture->GetDesc();
        device->GetCopyableFootprints(&desc,0,1,0,&layout,&rows,&rowBytes,&bytes);
    }

    D3D12_TEXTURE_COPY_LOCATION inBuffer(ID3D12Resource* buffer) const {
        D3D12_TEXTURE_COPY_LOCATION location{};
        location.pResource=buffer;
        location.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        location.PlacedFootprint=layout;
        return location;
    }
};

ComPtr<ID3D12Resource> readbackBuffer(ID3D12Device* device, UINT64 bytes) {
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type=D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width=bytes;
    desc.Height=1;
    desc.DepthOrArraySize=1;
    desc.MipLevels=1;
    desc.SampleDesc.Count=1;
    desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> result;
    device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COPY_DEST,
                                    nullptr,IID_PPV_ARGS(&result));
    return result;
}

bool fillSource(ID3D12Resource* upload, const Footprint& footprint, unsigned width, bool hdr) {
    void* data=nullptr;
    const D3D12_RANGE noReads{};
    if(FAILED(upload->Map(0,&noReads,&data))) return false;
    constexpr float boundary[]={0,0.00006104f,0.0031308f,0.18f,0.75f,1.44702f,2.5375f,16.f};
    std::mt19937 random(48131);
    std::uniform_real_distribution<float> unit(0,1);
    for(unsigned y=0;y<footprint.rows;++y){
        auto* row=reinterpret_cast<uint16_t*>(static_cast<uint8_t*>(data)+y*footprint.layout.Footprint.RowPitch);
        for(unsigned x=0;x<width;++x){
            for(unsigned c=0;c<3;++c){
                const float sample=unit(random);
                float value=hdr ? sample*6-0.125f : sample*1.6f;
                if(x<32) value=boundary[(x+y+c)%std::size(boundary)];
                row[4*x+c]=DirectX::PackedVector::XMConvertFloatToHalf(value);
            }
            row[4*x+3]=DirectX::PackedVector::XMConvertFloatToHalf(unit(random));
        }
    }
    upload->Unmap(0,nullptr);
    return true;
}

size_t differentBytes(ID3D12Resource* expected, ID3D12Resource* actual, const Footprint& footprint) {
    void* a=nullptr;
    void* b=nullptr;
    const D3D12_RANGE readRange{0,size_t(footprint.bytes)}, noWrites{};
    if(FAILED(expected->Map(0,&readRange,&a))) return SIZE_MAX;
    if(FAILED(actual->Map(0,&readRange,&b))){
        expected->Unmap(0,&noWrites);
        return SIZE_MAX;
    }
    size_t changes=0;
    for(unsigned row=0;row<footprint.rows;++row){
        const auto offset=size_t(row)*footprint.layout.Footprint.RowPitch;
        const auto* p=static_cast<const uint8_t*>(a)+offset;
        const auto* q=static_cast<const uint8_t*>(b)+offset;
        if(std::memcmp(p,q,size_t(footprint.rowBytes))==0) continue;
        for(size_t byte=0;byte<footprint.rowBytes;++byte) changes+=p[byte]!=q[byte];
    }
    expected->Unmap(0,&noWrites);
    actual->Unmap(0,&noWrites);
    return changes;
}

bool runCase(gfx::D3D12DeviceContext& ctx, gfx::CommandSlotRing& ring,
             uint32_t sw,uint32_t sh,uint32_t w,uint32_t h,bool hdr,bool exactThreeToTwo=false) {
    auto* device=ctx.device();
    auto source=makeTexture(device,sw,sh,LinearFormat,true);
    auto legacyLinear=makeTexture(device,w,h,LinearFormat,true);
    auto fusedLinear=makeTexture(device,w,h,LinearFormat,true);
    auto legacyProxy=makeTexture(device,w,h,ProxyFormat,true);
    auto fusedProxy=makeTexture(device,w,h,ProxyFormat,true);
    if(!source||!legacyLinear||!fusedLinear||!legacyProxy||!fusedProxy) return false;

    const Footprint sourceLayout(device,source.Get()), linearLayout(device,legacyLinear.Get()),
                    proxyLayout(device,legacyProxy.Get());
    auto upload=makeUploadBuffer(device,sourceLayout.bytes);
    std::array<ComPtr<ID3D12Resource>,4> output{
        readbackBuffer(device,linearLayout.bytes),readbackBuffer(device,linearLayout.bytes),
        readbackBuffer(device,proxyLayout.bytes),readbackBuffer(device,proxyLayout.bytes)
    };
    if(!upload||!fillSource(upload.Get(),sourceLayout,sw,hdr)) return false;
    for(const auto& buffer:output) if(!buffer) return false;

    ComputePass downsample, encode, fused;
    std::vector<uint8_t> cs;
    const char* fusedShader=exactThreeToTwo?"NrDownsampleEncode3To2.dxil":"NrDownsampleEncode.dxil";
    const char* referenceShader=exactThreeToTwo?"NrDownsampleEncode.dxil":"NrDownsample.dxil";
    if(!fused.loadShader(fusedShader,cs)||!fused.create(device,cs,3,1,2)||
       !downsample.loadShader(referenceShader,cs)||
       !downsample.create(device,cs,exactThreeToTwo?3u:2u,1,exactThreeToTwo?2u:1u)) return false;
    if(!exactThreeToTwo&&(!encode.loadShader("ParityEncode.dxil",cs)||!encode.create(device,cs,2,1,1))) return false;
    DescriptorStager staging;
    if(!staging.initialize(device,3)) return false;
    staging.stageSrv(source.Get(),nullptr,downsample.heap.Get(),0);
    if(!exactThreeToTwo)staging.stageSrv(legacyLinear.Get(),nullptr,encode.heap.Get(),0);
    staging.stageSrv(source.Get(),nullptr,fused.heap.Get(),0);
    makeUav(device,legacyLinear.Get(),LinearFormat,cpuHandleOf(downsample,1));
    makeUav(device,legacyProxy.Get(),ProxyFormat,
            exactThreeToTwo?cpuHandleOf(downsample,2):cpuHandleOf(encode,1));
    makeUav(device,fusedLinear.Get(),LinearFormat,cpuHandleOf(fused,1));
    makeUav(device,fusedProxy.Get(),ProxyFormat,cpuHandleOf(fused,2));

    Status status=Status::Ok;
    StateTracker states;
    unsigned slot=0;
    auto* list=ring.acquireNext(slot,status);
    if(!list) return false;
    auto location=[](ID3D12Resource* texture) {
        D3D12_TEXTURE_COPY_LOCATION result{};
        result.pResource=texture;
        result.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        return result;
    };
    states.transition(list,source.Get(),D3D12_RESOURCE_STATE_COPY_DEST);
    const auto uploaded=sourceLayout.inBuffer(upload.Get()), destination=location(source.Get());
    list->CopyTextureRegion(&destination,0,0,0,&uploaded,nullptr);
    states.transition(list,source.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);

    states.transition(list,legacyLinear.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    if(exactThreeToTwo)
        states.transition(list,legacyProxy.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    recordLanczos2Reduce(list,downsample,sw,sh,w,h,hdr,0,1);
    if(!exactThreeToTwo){
        states.transition(list,legacyLinear.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        states.transition(list,legacyProxy.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        const float constants[8]={1,1,1,hdr?1.f:0.f,std::bit_cast<float>(w),std::bit_cast<float>(h),0,0};
        encode.bind(list,constants,gpuHandleOf(encode,0).ptr,gpuHandleOf(encode,1).ptr);
        list->Dispatch((w+15)/16,(h+15)/16,1);
    }

    states.transition(list,fusedLinear.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    states.transition(list,fusedProxy.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    recordLanczos2Reduce(list,fused,sw,sh,w,h,hdr,0,1);
    auto copyOutput=[&](ID3D12Resource* texture,const Footprint& footprint,size_t index) {
        states.transition(list,texture,D3D12_RESOURCE_STATE_COPY_SOURCE);
        const auto from=location(texture), to=footprint.inBuffer(output[index].Get());
        list->CopyTextureRegion(&to,0,0,0,&from,nullptr);
    };
    copyOutput(legacyLinear.Get(),linearLayout,0);
    copyOutput(fusedLinear.Get(),linearLayout,1);
    copyOutput(legacyProxy.Get(),proxyLayout,2);
    copyOutput(fusedProxy.Get(),proxyLayout,3);
    if(!ring.submitAndSignal(slot)||!ring.waitIdle()) return false;

    const size_t linearDiff=differentBytes(output[0].Get(),output[1].Get(),linearLayout);
    const size_t proxyDiff=differentBytes(output[2].Get(),output[3].Get(),proxyLayout);
    std::cout<<(hdr?"HDR":"SDR")<<' '<<sw<<'x'<<sh<<" -> "<<w<<'x'<<h
             <<" different linear bytes="<<linearDiff<<" different proxy bytes="<<proxyDiff<<std::endl;
    return linearDiff==0&&proxyDiff==0;
}
}

int main(int argc,char** argv) {
    using namespace veyra;
    gfx::D3D12DeviceContext ctx;
    gfx::CommandSlotRing ring;
    gfx::DeviceContextDesc desc;
    desc.enableDebugLayer=true;
    Status status=Status::Ok;
    if(!ctx.initialize(desc,status)||!ring.initialize(ctx.device(),ctx.directQueue(),ctx.fence(),ctx.fenceEvent(),4,status))
        return 2;
    bool ok=true;
    const bool exactThreeToTwo=argc==2&&std::string_view(argv[1])=="--exact-three-to-two";
    for(bool hdr:{false,true}){
        if(exactThreeToTwo){
            ok=runCase(ctx,ring,3840,2160,2560,1440,hdr,true)&&ok;
            ok=runCase(ctx,ring,1920,1080,1280,720,hdr,true)&&ok;
            ok=runCase(ctx,ring,117,153,78,102,hdr,true)&&ok;
            ok=runCase(ctx,ring,27,33,18,22,hdr,true)&&ok;
            ok=runCase(ctx,ring,3,3,2,2,hdr,true)&&ok;
        }else{
            ok=runCase(ctx,ring,257,131,257,131,hdr)&&ok;
            ok=runCase(ctx,ring,512,288,256,144,hdr)&&ok;
            ok=runCase(ctx,ring,421,249,223,133,hdr)&&ok;
            ok=runCase(ctx,ring,389,217,11,7,hdr)&&ok;
        }
    }
    veyra::pipeline::ComPtr<ID3D12InfoQueue> info;
    if(FAILED(ctx.device()->QueryInterface(IID_PPV_ARGS(&info)))) return 2;
    for(UINT64 i=0;i<info->GetNumStoredMessages();++i){
        SIZE_T size=0;
        info->GetMessage(i,nullptr,&size);
        std::vector<uint8_t> bytes(size);
        auto* message=reinterpret_cast<D3D12_MESSAGE*>(bytes.data());
        if(FAILED(info->GetMessage(i,message,&size))) return 2;
        if(message->Severity<=D3D12_MESSAGE_SEVERITY_ERROR){
            std::cerr<<message->pDescription<<std::endl;
            ok=false;
        }
    }
    return ok?0:1;
}
