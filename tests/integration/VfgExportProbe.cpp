// Diagnostic entry into the actual graph + D3D12 NVENC + mux/verify path.
// This file contains no interpolation or encoding implementation.
#include "veyra/engine/VideoExportJob.h"
#include <atomic>
#include <filesystem>
#include <iostream>
#include <string>
int wmain(int argc,wchar_t** argv){
    using namespace veyra::engine;
    if(argc<5)return 2;const unsigned m=std::stoul(argv[3]),quality=std::stoul(argv[4]);
    if(m<2||m>8||quality>2)return 2;
    CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    EnhancementSettings s;s.frameGenerationBackend=FrameGenerationBackend::Vfg;s.multiplier=m;s.vfgQuality=quality;
    bool cancelTest=false;
    s.exportBitrateMbps=18;
    for(int i=5;i<argc;++i){const std::wstring flag=argv[i];
        if(flag==L"--anr")s.frameGenerationBackend=FrameGenerationBackend::Anr;
        else if(flag==L"--dlss")s.frameGenerationBackend=FrameGenerationBackend::Dlss;
        else if(flag==L"--nr")s.nr=true;
        else if(flag==L"--zero-motion")s.fgMotion=MotionSource::Zero;
        else if(flag==L"--areas")s.fgAreas=true;
        else if(flag==L"--target-fps"&&i+1<argc)s.fgTargetFps=std::stoul(argv[++i]);
        else if(flag==L"--sr"){s.sr=true;s.videoSrQuality=4;s.srTarget=veyra::pipeline::SrTarget::Uhd4K;}
        else if(flag==L"--dynamic-hud")s.dynamicHud=true;
        else if(flag==L"--hud-lock")s.hudLock=true;
        else if(flag==L"--hud-all")s.hudAllEffects=true;
        else if(flag==L"--subtitle-hold")s.subtitleHold=true;
        else if(flag==L"--border-guard")s.fgBorderGuard=true;
        else if(flag==L"--native-vfg")s.vfgPerfOptimized=false;
        else if(flag==L"--vfg-high-flow"&&i+1<argc)s.vfgHighFlowResolution=std::stoul(argv[++i]);
        else if(flag==L"--bitrate-mbps"&&i+1<argc){
            const auto rate=std::stoul(argv[++i]);
            if(rate<1||rate>300)return 2;
            s.exportBitrateMbps=rate;
        }
        else if(flag==L"--hud-protect")s.hudProtect=HudProtectMode::Center;
        else if(flag==L"--cancel")cancelTest=true;
        else return 2;
    }
    s.nrPolicy=veyra::pipeline::NrSizePolicy::Native;
    auto options=PlayerOptions::from(s);options.exportRateControl=veyra::sink::ExportRateControl::Vbr;
    std::atomic<bool> cancel{false};ExportCounts last;
    const bool ok=exportVideo(argv[1],argv[2],options,true,cancel,
        [](double p,const std::wstring& msg){std::wcout<<int(p*100)<<L"% "<<msg<<L'\n';},0,{},
        [&](const ExportCounts& c){last=c;if(cancelTest&&c.source>=2)cancel=true;});
    std::cout<<"FG_PRODUCT source="<<last.source<<" generated="<<last.generated<<" hold="<<last.holds<<" output="<<last.encoded<<" multiplier="<<m<<" quality="<<quality<<" ok="<<ok<<" cancelled="<<cancel.load()<<'\n';
    CoUninitialize();
    if(cancelTest)return !ok&&cancel&&!std::filesystem::exists(argv[2])?0:1;
    return ok&&last.source>1&&last.generated>0&&last.encoded==last.source*m?0:1;
}
