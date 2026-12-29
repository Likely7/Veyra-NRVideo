#include "veyra/media/D3D12MotionDeinterlace.h"
#include "veyra/Log.h"
#include "veyra/pipeline/GpuPassUtils.h"
#include <algorithm>
#include <array>
#include <format>
#include <initializer_list>
#include <string>
#include <utility>

namespace veyra::media {
namespace {
using Microsoft::WRL::ComPtr;
// In the order of the PASS_ numbers in DeinterlaceMotion.hlsl.
enum Pass:unsigned{Split,Change,Scene,Search,Refine,Spread,Moments,Decide,Agree,ChromaCheck,BlendLuma,BlendChroma,kPasses};
constexpr std::array<const char*,kPasses> kNames{"Split","Change","Scene","Search","Refine","Spread","Moments","Decide","Agree","ChromaCheck","BlendLuma","BlendChroma"};
constexpr unsigned kSrvs=9,kUavs=2,kSlotsPerDispatch=kSrvs+kUavs;
// A field needs five fields and four change maps around it; after a gap all of them are new.
constexpr unsigned kFields=8,kChanges=4,kDispatches=5+3+(kPasses-2);
constexpr unsigned kMoments=3;
unsigned parts(unsigned size,unsigned part){return (size+part-1)/part;}
}
struct D3D12MotionDeinterlace::Impl {
    struct Texture{ComPtr<ID3D12Resource> resource;DXGI_FORMAT format=DXGI_FORMAT_UNKNOWN;unsigned slices=1;};
    struct View{ID3D12Resource* resource=nullptr;DXGI_FORMAT format=DXGI_FORMAT_UNKNOWN;unsigned slices=1,first=0,plane=0;bool array=false;};
    struct StoredField{uint64_t picture=0;unsigned lines=0;bool filled=false;Texture samples,half;};
    ID3D12Device* device=nullptr;
    unsigned width=0,height=0;
    bool tenBit=false;
    std::array<pipeline::ComputePass,kPasses> passes;
    ComPtr<ID3D12DescriptorHeap> heap;
    unsigned increment=0,slots=0,nextSlot=0;
    pipeline::DescriptorStager stager;
    pipeline::StateTracker states;
    std::array<StoredField,kFields> fields;
    unsigned nextField=0;
    std::array<Texture,kChanges> changes;
    Texture flags,coarse,refined,refinedCost,vectors,known,stats,verdict,choice,chromaSafe,baseLuma,baseChroma;
    std::array<Texture,2> past;
    // Where the field before this one stood; the evidence only counts without a gap.
    uint64_t count=0,lastPicture=0;
    unsigned lastLines=0;
    bool lastSecond=false,continuous=false;

    bool make(Texture& texture,unsigned w,unsigned h,DXGI_FORMAT format,unsigned slices=1){
        D3D12_HEAP_PROPERTIES heapProperties{};
        heapProperties.Type=D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width=w;desc.Height=h;desc.DepthOrArraySize=UINT16(slices);desc.MipLevels=1;
        desc.Format=format;desc.SampleDesc.Count=1;
        desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        texture.format=format;texture.slices=slices;
        const HRESULT hr=device->CreateCommittedResource(&heapProperties,D3D12_HEAP_FLAG_NONE,&desc,
            D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(texture.resource.ReleaseAndGetAddressOf()));
        if(FAILED(hr))log::error("deinterlace",std::format("motion texture {}x{} slices={} format={} failed hr=0x{:08X}",w,h,slices,int(format),unsigned(hr)));
        return SUCCEEDED(hr);
    }
    static View view(const Texture& texture){return {texture.resource.Get(),texture.format,texture.slices,0,0,texture.slices>1};}
    View planeOf(const Picture& picture,bool chroma,bool written=false)const{
        const auto format=chroma?(tenBit?DXGI_FORMAT_R16G16_UINT:DXGI_FORMAT_R8G8_UINT):(tenBit?DXGI_FORMAT_R16_UINT:DXGI_FORMAT_R8_UINT);
        return {chroma?picture.chroma:picture.luma,format,1,picture.slice,chroma?picture.chromaPlane:0,!written};
    }
    void writeSrv(const View& source,unsigned slot){
        D3D12_SHADER_RESOURCE_VIEW_DESC desc{};
        desc.Format=source.resource?source.format:DXGI_FORMAT_R8_UNORM;
        desc.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        if(source.array){
            desc.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
            desc.Texture2DArray.MipLevels=1;desc.Texture2DArray.FirstArraySlice=source.first;
            desc.Texture2DArray.ArraySize=source.slices;desc.Texture2DArray.PlaneSlice=source.plane;
        }else{
            desc.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
            desc.Texture2D.MipLevels=1;desc.Texture2D.PlaneSlice=source.plane;
        }
        stager.stageSrv(source.resource,&desc,heap.Get(),slot);
    }
    void writeUav(const View& target,unsigned slot){
        D3D12_UNORDERED_ACCESS_VIEW_DESC desc{};
        desc.Format=target.resource?target.format:DXGI_FORMAT_R8_UNORM;
        if(target.array){
            desc.ViewDimension=D3D12_UAV_DIMENSION_TEXTURE2DARRAY;
            desc.Texture2DArray.ArraySize=target.slices;
        }else{
            desc.ViewDimension=D3D12_UAV_DIMENSION_TEXTURE2D;
            desc.Texture2D.PlaneSlice=target.plane;
        }
        device->CreateUnorderedAccessView(target.resource,nullptr,&desc,
            {heap->GetCPUDescriptorHandleForHeapStart().ptr+SIZE_T(slot)*increment});
    }
    struct Constants{uint32_t width,height,keptLines,secondField,sampleShift,sampleMax,hasPast,reserved;};
    Constants constants(unsigned keptLines,bool second,bool hasPast)const{
        return {width,height,keptLines,second?1u:0u,tenBit?6u:0u,tenBit?1023u:255u,hasPast?1u:0u,0u};
    }
    // Own textures are tracked; pictures and output belong to the caller.
    void run(ID3D12GraphicsCommandList* list,Pass which,const Constants& values,std::initializer_list<View> inputs,
            std::initializer_list<View> outputs,unsigned groupsX,unsigned groupsY){
        const unsigned base=nextSlot;
        nextSlot=(nextSlot+kSlotsPerDispatch)%slots;
        unsigned slot=base;
        for(const auto& input:inputs)writeSrv(input,slot++);
        while(slot<base+kSrvs)writeSrv({},slot++);
        for(const auto& output:outputs)writeUav(output,slot++);
        while(slot<base+kSlotsPerDispatch)writeUav({},slot++);
        for(const auto& input:inputs)if(owns(input.resource))states.queueTransition(list,input.resource,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        for(const auto& output:outputs)if(owns(output.resource))states.queueUavAccess(list,output.resource);
        states.flushBarriers(list);
        const auto start=heap->GetGPUDescriptorHandleForHeapStart().ptr;
        passes[which].bind(list,reinterpret_cast<const float*>(&values),start+UINT64(base)*increment,start+UINT64(base+kSrvs)*increment);
        list->Dispatch(groupsX,groupsY,1);
    }
    std::vector<ID3D12Resource*> own;
    bool owns(ID3D12Resource* resource)const{return std::find(own.begin(),own.end(),resource)!=own.end();}

    StoredField& field(ID3D12GraphicsCommandList* list,const Picture& picture,unsigned lines){
        for(auto& stored:fields)if(stored.filled&&stored.picture==picture.id&&stored.lines==lines)return stored;
        auto& stored=fields[nextField];
        nextField=(nextField+1)%kFields;
        stored.picture=picture.id;stored.lines=lines;stored.filled=true;
        run(list,Split,constants(lines,false,false),{planeOf(picture,false)},{view(stored.samples),view(stored.half)},
            parts(width/2,8),parts(height/2,8));
        return stored;
    }
};
D3D12MotionDeinterlace::D3D12MotionDeinterlace()=default;
D3D12MotionDeinterlace::~D3D12MotionDeinterlace()=default;
bool D3D12MotionDeinterlace::open(ID3D12Device* device,unsigned width,unsigned height,bool tenBit,unsigned inFlight){
    impl_.reset();
    auto impl=std::make_unique<Impl>();
    auto& i=*impl;
    // Whole lines of chroma in both fields, and room for the search.
    if(!device||width<64||height<64||(width&1)||(height&3)||!inFlight){
        log::warn("deinterlace",std::format("motion following cannot take pictures of {}x{}",width,height));
        return false;
    }
    i.device=device;i.width=width;i.height=height;i.tenBit=tenBit;
    i.slots=(inFlight+1)*kDispatches*kSlotsPerDispatch;
    for(unsigned n=0;n<kPasses;++n){
        std::vector<uint8_t> shader;
        const auto name=std::string("DeinterlaceMotion")+kNames[n]+".dxil";
        if(!pipeline::loadShaderBytes(name.c_str(),shader)||!i.passes[n].create(device,shader,n?1:i.slots,kSrvs,kUavs,8,0,true)){
            log::error("deinterlace",std::format("motion pass {} failed for {}x{}, device state 0x{:08X}",kNames[n],width,height,unsigned(device->GetDeviceRemovedReason())));
            return false;
        }
        if(n)i.passes[n].heap=i.passes[0].heap;   // one heap for all, no switching between passes
    }
    i.heap=i.passes[0].heap;i.increment=i.passes[0].increment;
    const unsigned lines=height/2,tilesX=parts(width,8),tilesY=parts(lines,4),cellsX=parts(width,32),cellsY=parts(lines,8);
    bool made=i.stager.initialize(device,kSrvs*2);
    for(auto& stored:i.fields)made=made&&i.make(stored.samples,width,lines,DXGI_FORMAT_R16G16_UNORM)&&i.make(stored.half,width/2,lines,DXGI_FORMAT_R16_UNORM);
    for(auto& change:i.changes)made=made&&i.make(change,cellsX,cellsY,DXGI_FORMAT_R16G16_FLOAT);
    for(auto& past:i.past)made=made&&i.make(past,tilesX,tilesY,DXGI_FORMAT_R16_FLOAT,kMoments+1);
    made=made&&i.make(i.flags,cellsX,cellsY,DXGI_FORMAT_R8_UINT)
        &&i.make(i.coarse,parts(width/2,4),parts(lines,2),DXGI_FORMAT_R8G8_SINT)
        &&i.make(i.refined,width,lines,DXGI_FORMAT_R8G8_SINT)&&i.make(i.refinedCost,width,lines,DXGI_FORMAT_R16_FLOAT)
        &&i.make(i.vectors,width,lines,DXGI_FORMAT_R8G8_SINT)&&i.make(i.known,width,lines,DXGI_FORMAT_R8G8_UNORM)
        &&i.make(i.stats,tilesX,tilesY,DXGI_FORMAT_R16G16B16A16_FLOAT,kMoments+1)
        &&i.make(i.verdict,tilesX,tilesY,DXGI_FORMAT_R16G16_FLOAT)&&i.make(i.choice,tilesX,tilesY,DXGI_FORMAT_R16G16B16A16_FLOAT)
        &&i.make(i.chromaSafe,parts(width/2,8),parts(height/4,4),DXGI_FORMAT_R8_UNORM)
        &&i.make(i.baseLuma,width,height,tenBit?DXGI_FORMAT_R16_UINT:DXGI_FORMAT_R8_UINT)
        &&i.make(i.baseChroma,width/2,height/2,tenBit?DXGI_FORMAT_R16G16_UINT:DXGI_FORMAT_R8G8_UINT);
    if(!made){
        log::error("deinterlace",std::format("motion following could not be set up for {}x{}",width,height));
        return false;
    }
    for(auto& stored:i.fields){i.own.push_back(stored.samples.resource.Get());i.own.push_back(stored.half.resource.Get());}
    for(auto& change:i.changes)i.own.push_back(change.resource.Get());
    for(auto& past:i.past)i.own.push_back(past.resource.Get());
    for(auto* texture:{&i.flags,&i.coarse,&i.refined,&i.refinedCost,&i.vectors,&i.known,&i.stats,&i.verdict,&i.choice,&i.chromaSafe,&i.baseLuma,&i.baseChroma})
        i.own.push_back(texture->resource.Get());
    impl_=std::move(impl);
    return true;
}
void D3D12MotionDeinterlace::beginBase(ID3D12GraphicsCommandList* list){
    impl_->states.queueUavAccess(list,impl_->baseLuma.resource.Get());
    impl_->states.queueUavAccess(list,impl_->baseChroma.resource.Get());
    impl_->states.flushBarriers(list);
}
ID3D12Resource* D3D12MotionDeinterlace::baseLuma()const{return impl_->baseLuma.resource.Get();}
ID3D12Resource* D3D12MotionDeinterlace::baseChroma()const{return impl_->baseChroma.resource.Get();}
void D3D12MotionDeinterlace::record(ID3D12GraphicsCommandList* list,const Field& field,const Picture& output,ID3D12Resource* chromaRows){
    auto& i=*impl_;
    const unsigned kept=field.keptLines,missing=1-kept;
    const auto view=[](const Impl::Texture& texture){return Impl::view(texture);};
    // The field before this one, or a gap?
    const bool follows=i.continuous&&i.lastLines==missing&&i.lastSecond!=field.second&&
        field.current.id==(field.second?i.lastPicture:i.lastPicture+1);
    i.count=follows?i.count+1:0;
    i.continuous=true;i.lastPicture=field.current.id;i.lastLines=kept;i.lastSecond=field.second;

    const auto p=i.field(list,field.previous,kept),a=i.field(list,field.second?field.current:field.previous,missing),
        c=i.field(list,field.current,kept),b=i.field(list,field.second?field.next:field.current,missing),n=i.field(list,field.next,kept);
    const auto values=i.constants(kept,field.second,follows);
    const unsigned lines=i.height/2,tilesX=parts(i.width,8),tilesY=parts(lines,4),cellsX=parts(i.width,32),cellsY=parts(lines,8);
    // changes[(count+k)%4] is the change around field m-2+k. Without a field before
    // this one, nothing is known of m-2 and the map of m-1 stands in for it.
    const auto change=[&](unsigned k)->Impl::Texture&{return i.changes[(i.count+k)%kChanges];};
    const auto compare=[&](const Impl::StoredField& earlier,const Impl::StoredField& later,unsigned k){
        i.run(list,Change,values,{view(earlier.half),view(later.half)},{view(change(k))},parts(cellsX,8),parts(cellsY,8));
    };
    if(!follows){compare(p,c,1);compare(a,b,2);}
    compare(c,n,3);
    i.run(list,Scene,values,{view(change(follows?0:1)),view(change(1)),view(change(2)),view(change(3))},{view(i.flags)},parts(cellsX,8),parts(cellsY,8));

    i.run(list,Search,values,{view(p.half),view(a.half),view(c.half),view(b.half),view(n.half),view(i.flags)},{view(i.coarse)},
        parts(parts(i.width/2,4),16),parts(parts(lines,2),8));
    i.run(list,Refine,values,{view(p.samples),view(a.samples),view(c.samples),view(b.samples),view(n.samples),view(i.flags),view(i.coarse)},
        {view(i.refined),view(i.refinedCost)},parts(i.width,32),parts(lines,16));
    i.run(list,Spread,values,{view(p.samples),view(a.samples),view(c.samples),view(b.samples),view(n.samples),view(i.flags),view(i.refined),view(i.refinedCost)},
        {view(i.vectors),view(i.known)},parts(i.width,32),parts(lines,16));
    i.run(list,Moments,values,{view(a.samples),view(c.samples),view(b.samples),view(i.vectors),view(i.known)},{view(i.stats)},
        parts(i.width,32),parts(lines,16));
    auto& before=i.past[i.count%2];
    auto& after=i.past[(i.count+1)%2];
    i.run(list,Decide,values,{view(i.stats),view(before),view(i.flags)},{view(i.verdict),view(after)},parts(tilesX,8),parts(tilesY,8));
    i.run(list,Agree,values,{view(i.stats),view(i.verdict)},{view(i.choice)},parts(tilesX,8),parts(tilesY,8));
    i.run(list,BlendLuma,values,{view(a.samples),view(c.samples),view(b.samples),view(i.vectors),view(i.known),view(i.choice),view(i.baseLuma)},
        {i.planeOf(output,false,true)},parts(i.width,8),parts(lines,8));
    const auto previous=i.planeOf(field.previous,true),current=i.planeOf(field.current,true),next=i.planeOf(field.next,true);
    const Impl::View rows{chromaRows,DXGI_FORMAT_R32_FLOAT};
    i.run(list,ChromaCheck,values,{previous,current,next,view(i.vectors),view(i.known),view(i.choice),{},{},rows},{view(i.chromaSafe)},
        parts(i.width/2,32),parts(i.height/4,16));
    i.run(list,BlendChroma,values,{previous,current,next,view(i.vectors),view(i.known),view(i.choice),view(i.baseChroma),view(i.chromaSafe),rows},
        {i.planeOf(output,true,true)},parts(i.width/2,8),parts(i.height/2,8));
}
}
