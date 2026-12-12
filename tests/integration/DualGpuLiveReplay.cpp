// Offline live-scheduler regression. Feed the same 1080p30 YUY2 AVI to
// both runs, changing only the process-local VEYRA_DUAL_LEGACY_BUDGET switch.
// No physical capture. The optional --fullscreen path is a borderless window
// on the current desktop, not a mode change or an HDMI latency measurement.
#include "veyra/engine/EngineController.h"
#include "veyra/engine/FgCompatibilityProbe.h"
#include "veyra/gfx/D3D12DeviceContext.h"
#include "veyra/source/ScreenCaptureSource.h"
#include "veyra/Log.h"
#include "veyra/RuntimePaths.h"
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string_view>
#include <thread>

namespace {
using namespace veyra;
using namespace veyra::engine;
using Clock=std::chrono::steady_clock;
using namespace std::chrono_literals;
namespace fs=std::filesystem;

bool localAvi(const fs::path& path) {
    if(!path.is_absolute()||path.root_name().native().size()!=2||
       GetDriveTypeW(path.root_path().c_str())!=DRIVE_FIXED||
       _wcsicmp(path.extension().c_str(),L".avi")!=0||!fs::is_regular_file(path))return false;
    char header[12]{};
    std::ifstream in(path,std::ios::binary);
    return in.read(header,sizeof header)&&std::string_view(header,4)=="RIFF"&&
           std::string_view(header+8,4)=="AVI ";
}

void pump() {
    MSG msg{};
    while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    std::this_thread::sleep_for(4ms);
}

// A stock build can compile this harness unchanged for the --single control.
// Keep the member lookup dependent so the missing setter is never instantiated.
template<class Controller>
bool selectGpuMode(Controller& engine,bool single) {
    if constexpr(requires(Controller& c) {c.setDualGpuCapture(true);}) {
        engine.setDualGpuCapture(!single);
        return true;
    } else {
        if(!single)std::cerr<<"This build only supports --single\n";
        return single;
    }
}

enum class Fault {None,Handoff,Init,Producer};
struct Replay {
    int seconds=8;
    bool qhd=false,nr1080=false,dedup=false,single=false,hotSwitch=false,background=false,fullscreen=false;
    Fault fault=Fault::None;
    bool runtimeFailure() const {return fault==Fault::Handoff||fault==Fault::Producer;}
};
constexpr std::array faultNames={L"",L"VEYRA_TEST_DUAL_FAIL_HANDOFF_ONCE",
    L"VEYRA_TEST_DUAL_FAIL_INIT_ONCE",L"VEYRA_TEST_DUAL_LOSE_PRODUCER_ONCE"};
constexpr std::array faultMarkers={"","[dual-gpu] injected fail-handoff-once",
    "[dual-gpu] injected fail-init-once","[dual-gpu] injected lose-producer-once"};

// Exercise the list-mode settings transaction in both directions without
// reopening the file. Counters and leases are per revision. A restored UI
// checkbox alone is insufficient: require new real and generated presents.
bool switchAndRecover(EngineController& engine,const PlayerSnapshot& initial,bool qhd) {
    using Policy=pipeline::NrSizePolicy;
    const auto original=initial.applied;
    const auto other=original.nrPolicy==Policy::Native?Policy::Realtime:Policy::Native;
    const bool dlaa=fs::is_regular_file(runtime::localRuntimeDirectory()/L"nvngx_dlss.dll");
    struct Stage {const char* name;Policy nr;bool aa;AntiAliasMethod method;};
    const Stage steps[]={
        {"SMAA",original.nrPolicy,true,AntiAliasMethod::Smaa},
        {"DLAA",original.nrPolicy,true,AntiAliasMethod::Dlaa},
        {"AA-off",original.nrPolicy,false,AntiAliasMethod::Smaa},
        {"NR-alternate",other,false,AntiAliasMethod::Smaa},
        {"NR-restored",original.nrPolicy,false,AntiAliasMethod::Smaa},
    };
    for(const auto& stage:steps){
        if(stage.method==AntiAliasMethod::Dlaa&&!dlaa){
            std::cout<<"switch=DLAA skipped=missing-runtime"<<std::endl;
            continue;
        }
        auto next=original;
        next.nrPolicy=stage.nr;
        next.antiAlias.enabled=stage.aa;
        next.antiAlias.method=stage.method;
        next.antiAlias.quality=stage.method==AntiAliasMethod::Dlaa?0:2;
        const auto oldRevision=engine.snapshot().applied.revision;
        uint64_t target=0;
        const auto requested=Clock::now();
        if(!engine.requestSettings(next,std::nullopt,&target)||target==oldRevision){
            std::cerr<<"No settings transaction for "<<stage.name<<std::endl;return false;
        }
        bool recovered=false;
        while(Clock::now()-requested<65s){
            pump();
            const auto snap=engine.snapshot();
            if(snap.failed||snap.transport==TransportState::Ended||snap.rejectedRevision==target||
               snap.sessionId!=initial.sessionId)break;
            const auto& flow=snap.metrics.flow;
            if(snap.applying||snap.applied.revision!=target||snap.metrics.identity.settingsRevision!=target||
               flow.latest.frame.settingsRevision!=target)continue;
            const auto& c=flow.counters;
            if(!snap.nrActive||!snap.srActive||!snap.fgActive||c.realPresented<12||!c.generatedPresented)continue;
            const auto& res=snap.metrics.resolution;
            const auto& active=snap.applied;
            recovered=active.nrPolicy==stage.nr&&active.nrRuntime==original.nrRuntime&&
                active.multiplier==4&&active.frameGenerationBackend==FrameGenerationBackend::Vfg&&
                active.antiAlias.enabled==stage.aa&&(!stage.aa||active.antiAlias.method==stage.method)&&
                res.nr.height==(stage.nr==Policy::Native?(qhd?1440u:2160u):1080u)&&
                res.output.width==(qhd?2560u:3840u)&&res.output.height==(qhd?1440u:2160u);
            std::cout<<"switch="<<stage.name<<" revision="<<target<<" nrHeight="<<res.nr.height
                     <<" aa="<<active.antiAlias.enabled<<" real="<<c.realPresented
                     <<" generated="<<c.generatedPresented<<" recovered="<<recovered<<" ms="
                     <<std::chrono::duration<double,std::milli>(Clock::now()-requested).count()<<std::endl;
            break;
        }
        if(!recovered){
            const auto end=engine.snapshot();
            std::cerr<<"Recovery failed: "<<stage.name<<" requested="<<target
                     <<" applied="<<end.applied.revision<<" rejected="<<end.rejectedRevision
                     <<" nr/sr/fg="<<end.nrActive<<end.srActive<<end.fgActive<<std::endl;
            return false;
        }
    }
    return true;
}

bool run(HWND hwnd,const fs::path& input,const Replay& profile) {
    const auto seconds=profile.seconds;
    const bool nr1080=profile.nr1080,dedup=profile.dedup,single=profile.single;
    const auto display=source::displayAdapterLuid(MonitorFromWindow(hwnd,MONITOR_DEFAULTTOPRIMARY));
    if(!display){std::cerr<<"No adapter for display\n";return false;}
    gfx::setPreferredAdapterLuid(display);
    auto engine=std::make_unique<EngineController>();
    engine->setVolume(0,true);
    engine->setCaptureAudioMonitoring(false);
    engine->setDisplayProcessing(false);
    if(!selectGpuMode(*engine,single))return false;
    if(profile.fullscreen){
        PresentationSettings presentation;
        presentation.fullscreen=true;
        presentation.variableRefresh=false;
        engine->requestPresentation(presentation);
    }
    EnhancementSettings s;
    s.nr=s.sr=true;
    s.videoSrQuality=19;
    s.srTarget=profile.qhd?pipeline::SrTarget::Qhd:pipeline::SrTarget::Uhd4K;
    s.nrRuntime=NrRuntime::NvidiaOriginal;
    s.nrPolicy=nr1080?pipeline::NrSizePolicy::Realtime:pipeline::NrSizePolicy::Native;
    s.model.performance=false;
    s.multiplier=4;
    s.frameGenerationBackend=FrameGenerationBackend::Vfg;
    s.vfgQuality=1;
    s.vfgFlowResolution=1080;
    s.vfgPerfOptimized=s.vfgAutoRegulate=s.fgAdaptive=false;
    s.content=dedup?ContentRate::Auto:ContentRate::Transport;
    auto opts=PlayerOptions::from(s);
    opts.captureReplayForTest=true;
    opts.softwareDecode=true;
    opts.deinterlace=false;
    std::cout<<"replay=YUY2-"<<(dedup?"60-auto":"30")<<" target="<<(profile.qhd?"2560x1440":"3840x2160")<<" nr="<<(nr1080?1080:profile.qhd?1440:2160)
             <<" VFG=4x single="<<single<<" displayLuid="<<display<<" legacyBudget="
             <<(GetEnvironmentVariableW(L"VEYRA_DUAL_LEGACY_BUDGET",nullptr,0)>0)<<std::endl;
    engine->open(hwnd,input.wstring(),opts);
    auto start=Clock::time_point{};
    auto timeout=Clock::now()+90s+std::chrono::seconds(seconds);
    diagnostics::FrameFlowCounters baseline{};
    int reported=0;
    bool passed=false,switched=false;
    while(Clock::now()<timeout) {
        pump();
        const auto snap=engine->snapshot();
        if(snap.failed||snap.transport==TransportState::Ended){
            std::wcerr<<L"Replay failed or ended early: "<<snap.status<<L" "<<snap.backendWarning<<std::endl;
            break;
        }
        const auto& c=snap.metrics.flow.counters;
        if(start==Clock::time_point{}){
            // Runtime injection occurs on input 46. Start the comparison
            // window after recovery, never across the cancelled GPU batch.
            if(profile.runtimeFailure()&&snap.frames<65)continue;
            if(c.realPresented<30)continue;
            const auto& res=snap.metrics.resolution;
            if(!snap.nrActive||!snap.srActive||!snap.fgActive||
               snap.applied.frameGenerationBackend!=FrameGenerationBackend::Vfg||
               snap.applied.multiplier!=4||snap.sourceWidth!=1920||snap.sourceHeight!=1080||
               !std::isfinite(snap.nominalSourceFps)||std::abs(snap.nominalSourceFps-(dedup?60:30))>0.1||
               res.output.width!=(profile.qhd?2560u:3840u)||res.output.height!=(profile.qhd?1440u:2160u)){
                std::cerr<<"Unexpected profile: nr/sr/fg="<<snap.nrActive<<snap.srActive<<snap.fgActive
                         <<" source="<<snap.sourceWidth<<'x'<<snap.sourceHeight<<'@'<<snap.nominalSourceFps
                         <<" output="<<res.output.width<<'x'<<res.output.height<<std::endl;
                break;
            }
            if(profile.hotSwitch&&!switched){
                if(!switchAndRecover(*engine,snap,profile.qhd))break;
                switched=true;
                timeout=Clock::now()+30s+std::chrono::seconds(seconds);
                continue;
            }
            baseline=c;start=Clock::now();
        }
        const double elapsed=std::chrono::duration<double>(Clock::now()-start).count();
        if(int(elapsed)<=reported)continue;
        reported=int(elapsed);
        if(c.realPresented<baseline.realPresented||c.generatedPresented<baseline.generatedPresented||
           c.fgReduced<baseline.fgReduced||c.fgEvaluated<baseline.fgEvaluated||
           c.generatedExpiredAfterEval<baseline.generatedExpiredAfterEval){
            std::cerr<<"Counters reset in measured interval\n";break;
        }
        const auto real=c.realPresented-baseline.realPresented;
        const auto generated=c.generatedPresented-baseline.generatedPresented;
        std::cout<<"seconds="<<elapsed<<" real="<<real<<" generated="<<generated
                 <<" submittedPerSec="<<(real+generated)/elapsed
                 <<" generatedPerReal="<<(real?double(generated)/real:0.)
                 <<" evaluated="<<c.fgEvaluated-baseline.fgEvaluated
                 <<" reduced="<<c.fgReduced-baseline.fgReduced
                 <<" expired="<<c.generatedExpiredAfterEval-baseline.generatedExpiredAfterEval
                 <<" stepDown="<<snap.fgStepDownActive
                 <<" active="<<snap.nrActive<<snap.srActive<<snap.fgActive;
        if(profile.fullscreen)
            std::cout<<" displayedFps="<<snap.scanoutFps.value_or(-1.0)
                     <<" displayedLow1="<<snap.scanoutLow1Fps.value_or(-1.0)
                     <<" displayed="<<snap.scanoutDisplayed<<" composed="<<snap.scanoutComposed
                     <<" slotsKnown="<<snap.scanoutSlotCountsKnown;
        std::cout<<std::endl;
        if(reported>=seconds) {
            passed=real>0&&snap.nrActive&&snap.srActive&&snap.fgActive&&
                   snap.applied.multiplier==4&&snap.applied.frameGenerationBackend==FrameGenerationBackend::Vfg;
            break;
        }
    }
    engine->stop();
    const auto stopDeadline=Clock::now()+15s;
    while(!engine->idle()&&Clock::now()<stopDeadline)pump();
    if(!engine->idle()){
        std::cerr<<"Replay stop timed out"<<std::endl;
        std::_Exit(3);
    }
    return passed;
}
} // namespace

int wmain(int argc,wchar_t** argv) {
    using namespace veyra;
    using namespace veyra::engine;
    wchar_t executable[32768]{};
    GetModuleFileNameW(nullptr,executable,32768);
    setFgCompatibilityProbeExecutable(executable);
    if(argc==3&&std::wstring_view(argv[1])==L"--fg-compat-probe")
        return runFgCompatibilityProbe(reinterpret_cast<HANDLE>(_wcstoui64(argv[2],nullptr,10)));
    if(argc<3){
        std::cerr<<"Usage: DualGpuLiveReplay file.avi logDirectory [seconds] [--single] [--qhd] [--nr1080] "
                    "[--dedup60] [--switch | --switch-async | --fallback | --fallback-init | --fallback-producer] [--fullscreen]\n";
        return 2;
    }
    const bool haveSeconds=argc>=4&&argv[3][0]!=L'-';
    Replay profile;
    if(haveSeconds)profile.seconds=_wtoi(argv[3]);
    for(int i=haveSeconds?4:3;i<argc;++i){
        const auto arg=std::wstring_view(argv[i]);
        if(arg==L"--nr1080")profile.nr1080=true;
        else if(arg==L"--dedup60")profile.dedup=true;
        else if(arg==L"--qhd")profile.qhd=true;
        else if(arg==L"--single")profile.single=true;
        else if(arg==L"--switch")profile.hotSwitch=true;
        else if(arg==L"--switch-async")profile.hotSwitch=profile.background=true;
        else if(arg==L"--fullscreen")profile.fullscreen=true;
        else if(profile.fault!=Fault::None)return 2;
        else if(arg==L"--fallback")profile.fault=Fault::Handoff;
        else if(arg==L"--fallback-init")profile.fault=Fault::Init;
        else if(arg==L"--fallback-producer")profile.fault=Fault::Producer;
        else return 2;
    }
    if(profile.seconds<2||profile.seconds>60||(profile.single&&profile.background)||
       ((profile.single||profile.hotSwitch)&&profile.fault!=Fault::None))return 2;
    try{
        const auto input=fs::absolute(argv[1]).lexically_normal();
        if(!localAvi(input)){std::cerr<<"Expected local uncompressed YUY2 AVI\n";return 2;}
        const auto report=fs::absolute(argv[2])/L"engine.log";
        fs::create_directories(report.parent_path());
        auto& log=Logger::instance();
        if(!log.openFile(report.wstring()))return 2;
        log.setConsoleEnabled(false);
        log.startAsync();
        for(size_t i=1;i<faultNames.size();++i){
            if(i==size_t(profile.fault)){
                if(!SetEnvironmentVariableW(faultNames[i],L"1"))return 2;
            }else SetEnvironmentVariableW(faultNames[i],nullptr);
        }
        if(profile.background){
            if(!SetEnvironmentVariableW(L"VEYRA_TEST_DUAL_BACKGROUND_SWITCH",L"1"))return 2;
        }else SetEnvironmentVariableW(L"VEYRA_TEST_DUAL_BACKGROUND_SWITCH",nullptr);
        if(!SetEnvironmentVariableW(L"VEYRA_TEST_REPLAY_AS_CARD",L"1")||
           FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED)))return 2;
        // The explicit fullscreen test needs an active top-level window:
        // the NVIDIA driver can ignore per-app refresh policy without focus.
        // Never change the desktop mode or refresh rate here.
        RECT area{0,0,320,180};
        if(profile.fullscreen){
            SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
            MONITORINFO info{sizeof(info)};
            if(!GetMonitorInfoW(MonitorFromPoint(POINT{0,0},MONITOR_DEFAULTTOPRIMARY),&info)){
                CoUninitialize();return 2;
            }
            area=info.rcMonitor;
        }
        const HWND window=CreateWindowExW(profile.fullscreen?WS_EX_TOPMOST:WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,L"STATIC",L"Veyra test",
            WS_POPUP,area.left,area.top,area.right-area.left,area.bottom-area.top,
            nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        if(window&&profile.fullscreen)ShowWindow(window,SW_SHOW);
        const bool ok=window&&run(window,input,profile);
        if(window)DestroyWindow(window);
        CoUninitialize();
        log.flush();log.closeFile();
        bool dual=false,lead=false,fellBack=false,singleAfter=false,smaa=false,dlaa=false;
        unsigned injected=0,hotSwitches=0;
        bool unexpectedFallback=false;
        std::ifstream in(report);
        for(std::string line;std::getline(in,line);){
            const auto has=[&](const char* text){return line.find(text)!=std::string::npos;};
            if(profile.fault!=Fault::None&&has(faultMarkers[size_t(profile.fault)]))++injected;
            if(has("[dual-gpu] runtime fallback to one GPU"))fellBack=true;
            if(has("[capture-startup] event=hot-switch"))++hotSwitches;
            if(has("[dual-gpu] single GPU:")||has("[dual-gpu] split initialization failed"))
                unexpectedFallback=true;
            if(fellBack&&has("[capture-timing]")&&has("dualGpuActive=0"))singleAfter=true;
            if(has("[anti-alias]")&&has("SMAA ")&&!has("failed"))smaa=true;
            if(has("[anti-alias]")&&has("DLAA extent=")&&has("mode=dlss")&&!has("failed"))dlaa=true;
            if(line.find("[dual-gpu] active")!=std::string::npos)dual=true;
            if(line.find("[dual-pipeline]")!=std::string::npos&&
               line.find("enabled=true")!=std::string::npos)lead=true;
        }
        const bool modeOk=profile.single?(!dual&&!lead):
            profile.runtimeFailure()?(dual&&fellBack&&singleAfter):
            (dual&&lead&&!fellBack&&!unexpectedFallback&&(!profile.background||hotSwitches>0));
        const bool stagesOk=!profile.hotSwitch||(smaa&&(dlaa||
            !fs::is_regular_file(runtime::localRuntimeDirectory()/L"nvngx_dlss.dll")));
        const bool faultsOk=profile.fault==Fault::None||injected==1;
        std::cout<<"replayCompleted="<<ok<<" dual="<<dual<<" pipeline="<<lead
                 <<" injected="<<injected<<" fallback="<<fellBack<<" singleAfter="<<singleAfter
                 <<" smaa="<<smaa<<" dlaa="<<dlaa<<" backgroundSwitches="<<hotSwitches
                 <<(profile.fullscreen?" (DXGI display figures where available)":" (submission statistics only)")<<std::endl;
        return ok&&in.is_open()&&!in.bad()&&modeOk&&stagesOk&&faultsOk?0:1;
    }catch(const std::exception& e){
        std::cerr<<e.what()<<std::endl;
        return 2;
    }
}
