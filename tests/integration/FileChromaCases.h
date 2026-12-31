#pragma once
#include "veyra/source/MediaFileSource.h"
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

// Plays small uncompressed files through the shipped file source and colour
// conversion. 4:2:0 colour must be interpolated at the position its tag
// declares; layouts that are point sampled down to 4:2:0 keep repeated samples,
// and so does a source opened without the playback option, as export does.
inline int fileChromaCases(veyra::gfx::D3D12DeviceContext& ctx,veyra::gfx::CommandSlotRing& ring) {
    using namespace veyra;
    constexpr int w=192,h=108;
    struct Case { const char* name; const char* tag; int shiftX,shiftY,bits; bool playback,interpolated; double siteX,siteY; };
    constexpr Case cases[]={
        {"4:2:0 left","C420mpeg2",1,1,8,true,true,0,.5},
        {"4:2:0 center","C420jpeg",1,1,8,true,true,.5,.5},
        {"4:2:0 top left","C420paldv",1,1,8,true,true,0,0},
        {"4:2:0 10-bit","C420p10",1,1,10,true,true,0,.5},
        {"4:2:0 without the option","C420mpeg2",1,1,8,false,false,0,.5},
        {"4:2:2","C422",1,0,8,true,false,0,0},
        {"4:4:4","C444",0,0,8,true,false,0,0},
    };
    int failures=0;
    for(const auto& test:cases) {
        const int cw=(w+test.shiftX)>>test.shiftX,ch=(h+test.shiftY)>>test.shiftY,scale=1<<(test.bits-8);
        // Slanted coloured stripes and blocks: hard edges in both directions, only
        // between 2x2 blocks, so that it is the same whichever sample a finer
        // layout keeps.
        std::vector<int> planes[3];
        planes[0].assign(size_t(w)*h,0);
        for(int y=0;y<h;++y)for(int x=0;x<w;++x)planes[0][size_t(y)*w+x]=(110+(x+2*y)%24)*scale;
        for(int plane=1;plane<3;++plane) {
            planes[plane].assign(size_t(cw)*ch,0);
            for(int y=0;y<ch;++y)for(int x=0;x<cw;++x) {
                const int fx=(x<<test.shiftX)/2*2,fy=(y<<test.shiftY)/2*2;
                const bool on=plane==1?((fx+fy)/10)%2!=0:((fx/14)+(fy/12))%2!=0;
                planes[plane][size_t(y)*cw+x]=(on?150:112)*scale;
            }
        }
        const auto path=std::filesystem::temp_directory_path()/("veyra_file_chroma_"+std::to_string(GetCurrentProcessId())+".y4m");
        {
            std::ofstream file(path,std::ios::binary|std::ios::trunc);
            file<<"YUV4MPEG2 W"<<w<<" H"<<h<<" F25:1 Ip A1:1 "<<test.tag<<" XCOLORRANGE=LIMITED\n";
            for(int picture=0;picture<3;++picture) {
                file<<"FRAME\n";
                for(const auto& plane:planes)for(const int value:plane) {
                    file.put(char(value&255));
                    if(test.bits>8)file.put(char(value>>8));
                }
            }
        }
        bool ok=false;double maximum=0;bool flagged=false;
        {
            source::MediaFileSource source;source::SourceOpenDesc open;open.path=path.wstring();
            open.preferHardwareDecode=false;if(test.playback)open.filterChroma=true;open.d3d12Device=ctx.device();open.d3d12Queue=ctx.directQueue();
            pipeline::FramePacket packet;const AVFrame* decoded=nullptr;
            if(source.open(open)&&source.read(packet,&decoded)==source::SourceReadStatus::Frame&&decoded) {
                flagged=packet.colorInfo.filterChroma;
                pipeline::EnhanceGraph graph(ctx,ring);pipeline::EnhanceGraphDesc desc;
                desc.sourceWidth=desc.workWidth=w;desc.sourceHeight=desc.workHeight=h;
                desc.enableNr=desc.enableSr=desc.enableFg=false;desc.noFeatures=true;desc.captureBitDepth=test.bits;
                pipeline::EnhanceGraph::FrameOutputs output;sink::RgbaImage image;
                ok=graph.initialize(desc)&&graph.createViews()&&graph.process(decoded,0,true,output,1,&packet.colorInfo)&&
                    sink::readRgba8(ctx,ring,graph.videoFrameResource(output.videoSlot),image)&&
                    image.width==unsigned(w)&&image.height==unsigned(h)&&packet.colorInfo.matrix==pipeline::YuvMatrix::BT601;
                auto sample=[&](int plane,int x,int y) {
                    x=std::clamp(x,0,(w+1)/2-1);y=std::clamp(y,0,(h+1)/2-1);
                    return double(planes[plane][size_t(y<<(1-test.shiftY))*cw+(x<<(1-test.shiftX))])/scale;
                };
                auto colour=[&](int plane,int x,int y) {
                    if(!test.interpolated)return sample(plane,x/2,y/2);
                    const double px=(x-test.siteX)/2,py=(y-test.siteY)/2;
                    const int ix=int(std::floor(px)),iy=int(std::floor(py));
                    return std::lerp(std::lerp(sample(plane,ix,iy),sample(plane,ix+1,iy),px-ix),
                        std::lerp(sample(plane,ix,iy+1),sample(plane,ix+1,iy+1),px-ix),py-iy);
                };
                if(ok)for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
                    const double l=(double(planes[0][size_t(y)*w+x])/scale-16)/219;
                    const double u=(colour(1,x,y)-128)/224,v=(colour(2,x,y)-128)/224;
                    const double rgb[]={l+1.402*v,l-.344136*u-.714136*v,l+1.772*u};
                    for(int c=0;c<3;++c)maximum=std::max(maximum,std::abs(image.pixels[(size_t(y)*w+x)*4+c]-255*std::clamp(rgb[c],0.0,1.0)));
                }
                output={};ring.drainQueue();graph.shutdown();
            }
            source.close();
        }
        std::error_code ignored;std::filesystem::remove(path,ignored);
        ok=ok&&maximum<1.5&&flagged==test.interpolated;
        std::cout<<"FILE_CHROMA "<<test.name<<" interpolated="<<flagged<<" maxCodeError="<<maximum<<" pass="<<ok<<std::endl;
        failures+=!ok;
    }
    return failures;
}

// Decoded surfaces are larger than the picture. The padding holds a loud colour that
// must not reach the last column and row: with an even size those lie beyond the last
// colour sample.
inline int fileChromaSurfaceCases(veyra::gfx::D3D12DeviceContext& ctx,veyra::gfx::CommandSlotRing& ring) {
    using namespace veyra;
    constexpr int tw=224,th=128;
    struct Case { const char* name; AVChromaLocation location; int w,h; bool wide; double siteX,siteY; };
    constexpr Case cases[]={
        {"8-bit surface left",AVCHROMA_LOC_LEFT,192,108,false,0,.5},{"8-bit surface top, odd size",AVCHROMA_LOC_TOP,191,107,false,.5,0},
        {"P010 surface bottom left",AVCHROMA_LOC_BOTTOMLEFT,192,108,true,0,1},{"P010 surface bottom, odd size",AVCHROMA_LOC_BOTTOM,191,107,true,.5,1},
    };
    auto luma=[](int x,int y){return 110+(x+2*y)%24;};
    auto chroma=[](int plane,int x,int y){return (plane==0?((x+y)/5)%2!=0:((x/7)+(y/6))%2!=0)?150:112;};
    int failures=0;
    for(const auto& test:cases) {
        const int w=test.w,h=test.h,cw=(w+1)/2,ch=(h+1)/2;
        D3D12_RESOURCE_DESC texture{};texture.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;texture.Width=tw;texture.Height=th;
        texture.DepthOrArraySize=texture.MipLevels=1;texture.SampleDesc.Count=1;texture.Format=test.wide?DXGI_FORMAT_P010:DXGI_FORMAT_NV12;
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT planes[2]{};UINT64 bytes=0;
        ctx.device()->GetCopyableFootprints(&texture,0,2,0,planes,nullptr,nullptr,&bytes);
        D3D12_RESOURCE_DESC buffer{};buffer.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;buffer.Width=bytes;buffer.Height=1;
        buffer.DepthOrArraySize=buffer.MipLevels=1;buffer.SampleDesc.Count=1;buffer.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        const D3D12_HEAP_PROPERTIES local{D3D12_HEAP_TYPE_DEFAULT},upload{D3D12_HEAP_TYPE_UPLOAD};
        Microsoft::WRL::ComPtr<ID3D12Resource> surface,staging;uint8_t* mapped=nullptr;
        bool ok=SUCCEEDED(ctx.device()->CreateCommittedResource(&local,D3D12_HEAP_FLAG_NONE,&texture,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&surface)))&&
            SUCCEEDED(ctx.device()->CreateCommittedResource(&upload,D3D12_HEAP_FLAG_NONE,&buffer,D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&staging)))&&
            SUCCEEDED(staging->Map(0,nullptr,reinterpret_cast<void**>(&mapped)));
        if(ok) {
            auto put=[&](int plane,int x,int y,int value) {
                auto* row=mapped+planes[plane].Offset+size_t(y)*planes[plane].Footprint.RowPitch;
                if(test.wide)reinterpret_cast<uint16_t*>(row)[x]=uint16_t(value<<8);else row[x]=uint8_t(value);
            };
            for(int y=0;y<th;++y)for(int x=0;x<tw;++x)put(0,x,y,x<w&&y<h?luma(x,y):235);
            for(int y=0;y<th/2;++y)for(int x=0;x<tw/2;++x)for(int c=0;c<2;++c)put(1,x*2+c,y,x<cw&&y<ch?chroma(c,x,y):240);
            staging->Unmap(0,nullptr);
            Status status;uint32_t slot=0;auto* list=ring.acquireNext(slot,status);ok=list!=nullptr;
            if(ok) {
                for(UINT plane=0;plane<2;++plane) {
                    D3D12_TEXTURE_COPY_LOCATION to{},from{};to.pResource=surface.Get();to.SubresourceIndex=plane;
                    from.pResource=staging.Get();from.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;from.PlacedFootprint=planes[plane];
                    list->CopyTextureRegion(&to,0,0,0,&from,nullptr);
                }
                D3D12_RESOURCE_BARRIER barrier{};
                barrier.Transition={surface.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_COMMON};
                list->ResourceBarrier(1,&barrier);ok=ring.submitAndSignal(slot)&&ring.drainQueue();
            }
        }
        double maximum=0;
        if(ok) {
            std::unique_ptr<AVFrame,void(*)(AVFrame*)> frame(av_frame_alloc(),[](AVFrame* f){av_frame_free(&f);});
            frame->format=AV_PIX_FMT_D3D11;frame->width=w;frame->height=h;frame->colorspace=AVCOL_SPC_BT470BG;
            frame->color_range=AVCOL_RANGE_MPEG;frame->chroma_location=test.location;
            frame->buf[0]=av_buffer_alloc(1); // the graph keeps a reference to a hardware frame
            pipeline::ColorDescription color;color.filterChroma=true;color.preserveSdrCodeValues=true;
            const pipeline::HardwareSurfaceInput input{surface.Get(),0,nullptr,0,tw,th};
            pipeline::EnhanceGraph graph(ctx,ring);pipeline::EnhanceGraphDesc desc;
            desc.sourceWidth=desc.workWidth=w;desc.sourceHeight=desc.workHeight=h;
            desc.enableNr=desc.enableSr=desc.enableFg=false;desc.noFeatures=true;desc.captureBitDepth=test.wide?10:8;
            pipeline::EnhanceGraph::FrameOutputs output;sink::RgbaImage image;
            ok=graph.initialize(desc)&&graph.createViews()&&graph.process(frame.get(),0,true,output,1,&color,&input)&&
                sink::readRgba8(ctx,ring,graph.videoFrameResource(output.videoSlot),image)&&image.width==unsigned(w)&&image.height==unsigned(h);
            auto colour=[&](int plane,int x,int y) {
                const double px=(x-test.siteX)/2,py=(y-test.siteY)/2;const int ix=int(std::floor(px)),iy=int(std::floor(py));
                auto at=[&](int cx,int cy){return double(chroma(plane,std::clamp(cx,0,cw-1),std::clamp(cy,0,ch-1)));};
                return std::lerp(std::lerp(at(ix,iy),at(ix+1,iy),px-ix),std::lerp(at(ix,iy+1),at(ix+1,iy+1),px-ix),py-iy);
            };
            if(ok)for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
                const double l=(luma(x,y)-16)/219.0,u=(colour(0,x,y)-128)/224,v=(colour(1,x,y)-128)/224;
                const double rgb[]={l+1.402*v,l-.344136*u-.714136*v,l+1.772*u};
                for(int c=0;c<3;++c)maximum=std::max(maximum,std::abs(image.pixels[(size_t(y)*w+x)*4+c]-255*std::clamp(rgb[c],0.0,1.0)));
            }
            output={};ring.drainQueue();graph.shutdown();
        }
        ok=ok&&maximum<1.5;
        std::cout<<"FILE_CHROMA "<<test.name<<" maxCodeError="<<maximum<<" pass="<<ok<<std::endl;
        failures+=!ok;
    }
    return failures;
}

// A Dolby Vision profile 7 picture adds its enhancement layer to the stored base
// layer samples, so the graph must not interpolate it even when asked to.
inline int fileChromaP7Case(veyra::gfx::D3D12DeviceContext& ctx,veyra::gfx::CommandSlotRing& ring) {
    using namespace veyra;
    constexpr int w=192,h=108;
    auto release=[](AVFrame* f){av_frame_free(&f);};
    using Frame=std::unique_ptr<AVFrame,decltype(release)>;
    auto make=[&](AVPixelFormat format,int width,int height) {
        Frame f(av_frame_alloc(),release);f->format=format;f->width=width;f->height=height;
        if(av_frame_get_buffer(f.get(),32)<0)f.reset();
        return f;
    };
    Frame base=make(AV_PIX_FMT_P010LE,w,h),layer=make(AV_PIX_FMT_YUV420P10LE,w/2,h/2);
    if(!base||!layer)return 1;
    auto word=[](AVFrame* f,int plane,int x,int y)->uint16_t& {return reinterpret_cast<uint16_t*>(f->data[plane]+ptrdiff_t(y)*f->linesize[plane])[x];};
    for(int y=0;y<h;++y)for(int x=0;x<w;++x)word(base.get(),0,x,y)=uint16_t((440+(x+2*y)%96)<<6);
    for(int y=0;y<h/2;++y)for(int x=0;x<w/2;++x) {
        word(base.get(),1,x*2,y)=uint16_t((((x+y)/5)%2?600:448)<<6);
        word(base.get(),1,x*2+1,y)=uint16_t((((x/7)+(y/6))%2?600:448)<<6);
        word(layer.get(),0,x,y)=uint16_t(512+(x/3+y/3)%2*20);
    }
    for(int y=0;y<h/4;++y)for(int x=0;x<w/4;++x)for(int plane=1;plane<3;++plane)word(layer.get(),plane,x,y)=uint16_t(512-(x/4+y/3+plane)%2*20);
    pipeline::DoviP7Constants p7;p7.ready=true;
    for(int c=0;c<3;++c) {p7.params[c*4]=512;p7.params[c*4+1]=12800;p7.params[c*4+3]=float(1<<23);}
    p7.params[12]=23;p7.params[13]=10;p7.params[14]=12;p7.params[16]=w/2;p7.params[17]=h/2;p7.params[27]=2;
    pipeline::EnhanceGraph graph(ctx,ring);pipeline::EnhanceGraphDesc desc;
    desc.sourceWidth=desc.workWidth=w;desc.sourceHeight=desc.workHeight=h;
    desc.enableNr=desc.enableSr=desc.enableFg=false;desc.noFeatures=true;desc.captureBitDepth=10;
    bool ok=graph.initialize(desc)&&graph.createViews();
    uint64_t id=0;
    auto picture=[&](bool interpolate,bool enhanced) {
        pipeline::ColorDescription color;color.filterChroma=interpolate;pipeline::EnhanceGraph::FrameOutputs output;sink::RgbaImage image;++id;
        ok=ok&&graph.process(base.get(),double(id)*40,true,output,id,&color,nullptr,true,{},0,false,{},enhanced?layer.get():nullptr,enhanced?&p7:nullptr)&&
            sink::readRgba8(ctx,ring,graph.videoFrameResource(output.videoSlot),image)&&image.width==unsigned(w)&&image.height==unsigned(h);
        return image.pixels;
    };
    const auto layered=picture(false,true),layeredOption=picture(true,true),stored=picture(false,false),interpolated=picture(true,false);
    ring.drainQueue();graph.shutdown();
    ok=ok&&layered==layeredOption&&layered!=stored&&interpolated!=stored;
    std::cout<<"FILE_CHROMA Dolby Vision P7 same="<<(layered==layeredOption)<<" layerActive="<<(layered!=stored)<<" withoutLayerInterpolated="<<(interpolated!=stored)<<" pass="<<ok<<std::endl;
    return ok?0:1;
}
