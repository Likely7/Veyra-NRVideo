#pragma once
#include "veyra/source/MediaFileSource.h"
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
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
            open.preferHardwareDecode=false;if(test.playback)open.interpolateChroma=true;open.d3d12Device=ctx.device();open.d3d12Queue=ctx.directQueue();
            pipeline::FramePacket packet;const AVFrame* decoded=nullptr;
            if(source.open(open)&&source.read(packet,&decoded)==source::SourceReadStatus::Frame&&decoded) {
                flagged=packet.colorInfo.reconstructChroma;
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
