#include "veyra/engine/EngineController.h"
#include "veyra/diagnostics/PresentCallTrace.h"
#include "veyra/pipeline/HdrToneMap.h"
#include "veyra/sink/AudioGain.h"
#include "veyra/engine/BufferingGate.h"
#include "veyra/engine/PlaybackRate.h"
#include "veyra/engine/PreviewFrameReadiness.h"
#include "veyra/engine/FgCompatibilityProbe.h"
#include "veyra/engine/VideoPresenter.h"
#include "veyra/engine/LiveRecorder.h"
#include "veyra/engine/HdrDisplayState.h"
#include "veyra/engine/VideoExportJob.h"
#include "veyra/engine/LivePresentationTiming.h"
#include "veyra/engine/PresentationScheduler.h"
#include "veyra/engine/DeadlineWait.h"
#include "veyra/engine/EnhancementDelayEstimate.h"
#include "veyra/engine/LiveGpuScheduler.h"
#include "veyra/engine/PreviewGpuCompletion.h"
#include "veyra/engine/LivePresentationResetPolicy.h"
#include "veyra/engine/TimingWindow.h"
#include "veyra/gfx/GpuKeepWarm.h"
#include "veyra/engine/FrameFlowWindow.h"
#include "veyra/engine/ProviderSubmissionCounter.h"
#include "veyra/engine/AutoNrController.h"
#include "veyra/engine/AutoNrReuseController.h"
#include "veyra/engine/LiveFgAdmission.h"
#include "veyra/engine/FgRecoveryBudget.h"
#include "veyra/engine/GpuOverloadGuard.h"
#include "veyra/gfx/GpuSchedulingPriority.h"
#include "veyra/engine/VfgQueueBudget.h"
#include "veyra/engine/VfgOverloadEstimate.h"
#include "veyra/engine/LivePairLatency.h"
#include "veyra/engine/DisplayLockedPacing.h"
#include "veyra/engine/CudaSliceGuard.h"
#include "veyra/engine/LiveContentLagReserve.h"
#include "veyra/engine/RealtimePreviewScheduling.h"
#include "veyra/engine/CaptureHalfRate.h"
#include "veyra/engine/ContentDedup.h"
#include "veyra/engine/CapturePreviewClock.h"
#include "veyra/engine/CaptureReconnectBudget.h"
#include "veyra/engine/DisplayFgBudget.h"
#include "veyra/engine/AdaptiveFgMultiplier.h"
#include "veyra/engine/FramePacingRepair.h"
#include "veyra/source/MediaFileSource.h"
#include "veyra/source/CaptureCardSource.h"
#include "veyra/source/DeckLinkCapture.h"
#include "veyra/source/ScreenCaptureSource.h"
#include "veyra/xbox/DisconnectPolicy.h"
#ifdef VEYRA_ENABLE_XBOX
#include "veyra/source/XboxSessionSource.h"
#include "veyra/source/XboxWebSource.h"
#endif
#ifdef VEYRA_ENABLE_REMOTEPLAY
#include "veyra/source/RemotePlaySessionSource.h"
#endif
#include "veyra/pipeline/CaptureUploadFrame.h"
#include "veyra/pipeline/EnhanceGraph.h"
#include "veyra/pipeline/VfgAmdDmlBackend.h"
#include "veyra/pipeline/VfgBackend.h"
#include "veyra/pipeline/AmdFlowPyramid.h"
#include "veyra/pipeline/ResetCoordinator.h"
#include "veyra/gfx/XessMfgUnlock.h"
#include "veyra/ngx/AdaMfgUnlock.h"
#include "veyra/ngx/AmpereMfgUnlock.h"
#include "veyra/ngx/DlssgTransfusion.h"
#include "veyra/ngx/NgxCoreCache.h"
#include "veyra/pipeline/LmxxfNrBackend.h"
#include "veyra/diagnostics/ResetCause.h"
#include "veyra/diagnostics/CpuStallTrace.h"
#include "veyra/sink/WasapiAudioSink.h"
#include "veyra/sink/ImageExportSink.h"
#include "veyra/engine/LiveScreenshot.h"
#include "veyra/gfx/D3D12DeviceContext.h"
#include "veyra/gfx/CommandSlotRing.h"
#include "veyra/gfx/PresentationHooks.h"
#include "veyra/RuntimePaths.h"
#include "veyra/engine/GraphDescription.h"
#include "veyra/engine/RecentGraphCache.h"
#include "veyra/engine/PreviewGpuSession.h"
#include "CaptureGraphPreparation.h"
#include "CaptureDriverWorker.h"
#include "veyra/engine/EffectChain.h"
#include "veyra/engine/PosterFrame.h"
#include <avrt.h>
#include <chrono>
#include <filesystem>
#include <format>
#include <limits>
#include <new>
#include <cmath>
#include <deque>
#include <algorithm>
#include <utility>
#include <vector>
extern "C" {
#include <libavutil/frame.h>
#include <libavutil/pixfmt.h>
}
namespace veyra::engine {
using Clock=std::chrono::steady_clock;
namespace {
double elapsedMs(Clock::time_point from){return std::chrono::duration<double,std::milli>(Clock::now()-from).count();}
int64_t monotonic100ns(){return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count()/100;}
struct OnExit {std::function<void()> action;~OnExit(){action();}};
// Preparing one immutable PSO on a worker keeps the AMD driver compiler off
// the video owner. The callback holds the device until compilation returns,
// even if a session stops or switches away. A new request can reuse that job.
class AmdObjectShaderJob {
public:
    enum class State { Pending, Ready, Failed };
    static std::shared_ptr<AmdObjectShaderJob> start(ID3D12Device* device) {
        static std::mutex lock;
        static std::weak_ptr<AmdObjectShaderJob> previous;
        std::lock_guard guard(lock);
        if(auto existing=previous.lock()){
            if(existing->device_.Get()==device)return existing;
            if(existing->state()==State::Pending)return {};
        }
        auto job=std::make_shared<AmdObjectShaderJob>();
        job->device_=device;
        previous=job;
        auto* context=new(std::nothrow) std::shared_ptr<AmdObjectShaderJob>(job);
        if(!context||!TrySubmitThreadpoolCallback(&complete,context,nullptr)){
            delete context;
            job->state_.store(State::Failed,std::memory_order_release);
            veyra::log::warn("amd-object-flow","could not start shader preparation");
        }
        return job;
    }
    bool owns(ID3D12Device* device) const { return device_.Get()==device; }
    State state() const { return state_.load(std::memory_order_acquire); }
    const pipeline::ComputePass& shader() const { return shader_; }

private:
    static void CALLBACK complete(PTP_CALLBACK_INSTANCE,void* context) noexcept {
        std::unique_ptr<std::shared_ptr<AmdObjectShaderJob>> owner(
            static_cast<std::shared_ptr<AmdObjectShaderJob>*>(context));
        auto& job=**owner;
        bool ready=false;
        try{
            veyra::log::info("amd-object-flow","background AmdThinGrow compile started");
            ready=pipeline::AmdFlowPyramid::prepareObjectShader(job.device_.Get(),job.shader_);
        }catch(...){
            // Playback can keep using the previous AMD field.
        }
        job.state_.store(ready?State::Ready:State::Failed,std::memory_order_release);
    }

    Microsoft::WRL::ComPtr<ID3D12Device> device_;
    pipeline::ComputePass shader_;
    std::atomic<State> state_{State::Pending};
};

bool needsAmdObjectShader(const pipeline::EnhanceGraphDesc& desc) {
    if(!desc.amdFlowObject||desc.noFeatures||desc.stillImage||
       desc.opticalFlowBackend!=OpticalFlowBackend::AmdFidelityFx)return false;
    const uint32_t divisor=desc.amdFlowHalfResolution&&!desc.borderGuardOwnHalfFlow?2:1;
    const uint32_t width=desc.flowWidth?desc.flowWidth:desc.sourceWidth;
    const uint32_t height=desc.flowHeight?desc.flowHeight:desc.sourceHeight;
    return pipeline::AmdFlowPyramid::supportsObjectExtent(width/divisor,height/divisor);
}

bool adapterIsAda(const gfx::AdapterInfo& adapter) {
    if (!adapter.isNvidia) return false;
    if (ngx::AdaMfgUnlock::adapterIsAda(adapter.vendorId, adapter.deviceId)) return true;
    return adapter.description.find(L"RTX 40") != std::wstring::npos ||
        adapter.description.find(L"Ada Generation") != std::wstring::npos;
}
bool vfgWantsFastFallback(const EnhancementSettings& s, bool isImage, bool avoidVfgMedium, bool isAda) {
    if (isImage || s.frameGenerationBackend != FrameGenerationBackend::Vfg || s.multiplier < 2) return false;
    if (GetEnvironmentVariableW(L"VEYRA_TEST_VFG_SYNC_SUBMIT", nullptr, 0) != 0) return false;
    if (GetEnvironmentVariableW(L"VEYRA_TEST_LEGACY_LIVE_PACING", nullptr, 0) != 0) return false;
    if (vfgMixedQuality(s.vfgQuality) || s.vfgQuality == 0) return false;
    const bool adaAllowFastMedium = GetEnvironmentVariableW(L"VEYRA_TEST_VFG_ADA_ALLOW_FAST_MEDIUM", nullptr, 0) > 0;
    // Never silently load Medium (models=1) on Ada or when Medium is fault-locked (#145/#454).
    if (s.vfgQuality == 2 && (avoidVfgMedium || (isAda && !adaAllowFastMedium))) return false;
    const bool autoReg = s.vfgAutoRegulate && s.multiplier == 2;
    const bool highMultiFallback = (s.vfgQuality == 2 && s.multiplier >= 3);
    return autoReg || highMultiFallback;
}
bool usesVfgMedium(const EnhancementSettings& s, bool isImage) {
    if (s.frameGenerationBackend != FrameGenerationBackend::Vfg || s.multiplier <= 1) return false;
    if (vfgPrimaryMode(s.vfgQuality) == 1 || (vfgMixedQuality(s.vfgQuality) && vfgSecondaryMode(s.vfgQuality) == 1))
        return true;
    // High (quality=2) only loads Medium as an explicit 2X auto-regulation fallback (never 3X+).
    return s.vfgQuality == 2 && !isImage && s.vfgAutoRegulate && s.multiplier == 2;
}
bool vfgRoutedToDml(const EnhancementSettings& s, uint32_t vendorId, const std::wstring& runtimeRoot) {
    if (s.frameGenerationBackend != FrameGenerationBackend::Vfg || s.multiplier <= 1) return false;
    const bool wantDml = (vendorId == 0x1002u) || (vendorId == 0x10DEu && s.vfgPerfOptimized);
    if (!wantDml) return false;
    if (s.vfgQuality == 1u) return pipeline::VfgAmdDmlBackend::mediumRuntimeAvailable(runtimeRoot);
    if (s.vfgQuality == 2u) return pipeline::VfgAmdDmlBackend::runtimeAvailable(runtimeRoot);
    return false;
}
std::filesystem::path vfgFaultRecord(const gfx::AdapterInfo& adapter) {
    if(!adapter.isNvidia||adapter.driverVersion.empty()||adapter.driverVersion.size()>64||
       adapter.driverVersion.find_first_not_of(L"0123456789.")!=std::wstring::npos)return {};
    return runtime::userDataDirectory()/std::format(L"vfg-ada-{:04x}-{}.low",adapter.deviceId,adapter.driverVersion);
}
void rememberVfgFault(const std::filesystem::path& file) {
    if(file.empty())return;
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(),ec);
    if(ec)return;
    const auto handle=CreateFileW(file.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(handle!=INVALID_HANDLE_VALUE)CloseHandle(handle);
}
void logFrameFlow(const diagnostics::FrameFlowMetrics& m,const char* state){
    const auto& c=m.counters;const auto& id=m.latest;
    if(c.xessSdkPresented)veyra::log::info("provider-flow",std::format("state={} session={} revision={} sdkPresented={} sdkGenerated={} sdkSubmitFps={:.2f} measurement=provider-report-not-scanout",state,id.sessionId,id.frame.settingsRevision,c.xessSdkPresented,c.xessSdkGenerated,m.xessSdkSubmitFps));
    const auto& r=m.reset; const auto ms=[&](diagnostics::ResetStage s){return r.stageMs[size_t(s)].value_or(-1.0);};
    veyra::log::info("frame-flow",std::format("state={} session={} revision={} epoch={} source={} batch={} readyFence={} consumerFence={} captureReceived={} mailboxOverwritten={} sourceAccepted={} sourceSkippedBeforeGraph={} realSubmitted={} fgCandidate={} fgSkippedBeforeEval={} fgEvaluated={} fgWarmup={} fgSkippedForReset={} fgReduced={} fgReadyValid={} fgInvalid={} realPresented={} generatedPresented={} generatedExpiredAfterEval={} cancelledBeforePresent={} commandSlots={} commandHighWater={} presentationHighWater={} slotWaitCount={} slotWaitMs={:.3f} generatedFps={:.2f} presentSubmitFps={:.2f} resetRevision={} resetEpoch={} resetReason={} resetOutcome={} resetDrainMs={:.3f} resetDestroyMs={:.3f} resetCreateMs={:.3f} resetWarmupMs={:.3f} resetFirstValidMs={:.3f} resetTotalMs={:.3f}",state,id.sessionId,id.frame.settingsRevision,id.frame.epoch,id.frame.sourceFrameId,id.batchId,id.readyFence,id.consumerFence,c.captureReceived,c.mailboxOverwritten,c.sourceAccepted,c.sourceSkippedBeforeGraph,c.realSubmitted,c.fgCandidate,c.fgSkippedBeforeEval,c.fgEvaluated,c.fgWarmup,c.fgSkippedForReset,c.fgReduced,c.fgReadyValid,c.fgInvalid,c.realPresented,c.generatedPresented,c.generatedExpiredAfterEval,c.cancelledBeforePresent,c.commandSlotsInFlight,c.commandSlotHighWater,c.presentationBatchHighWater,m.slotReuseWaitCount,m.slotReuseWaitMs.value_or(0),m.validGeneratedFps,m.presentSubmitFps,r.settingsRevision,r.epoch,unsigned(r.reason),unsigned(r.outcome),ms(diagnostics::ResetStage::Drain),ms(diagnostics::ResetStage::Destroy),ms(diagnostics::ResetStage::Create),ms(diagnostics::ResetStage::Warmup),ms(diagnostics::ResetStage::FirstValid),r.totalMs.value_or(-1.0)));
}
}
EngineController::EngineController()
    : hdmiBitstream_(std::make_shared<sink::HdmiBitstreamOutput>(sink::setBitstreamRenderEndpoint)) {
    virtualCamera_->setOverlays(&captureOverlays_);
    recorder_->setOverlays(&captureOverlays_);
    replay_->setOverlays(&captureOverlays_);
    watchdog_=std::make_unique<EngineWatchdog>([this](uint64_t stalledMs,bool captureDriver){noteEngineHang(stalledMs,captureDriver);});
    worker_=std::thread(&EngineController::dispatch,this);
}
EngineController::~EngineController(){
#ifdef VEYRA_ENABLE_XBOX
    stopXboxControl();
#endif
#ifdef VEYRA_ENABLE_REMOTEPLAY
    // The PS5 手柄控制 thread starts closing its session now; joined below.
    controlThread_.request_stop();
#endif
    {std::lock_guard lock(mutex_);shutdown_=true;pending_={};stop_=true;}wake_.notify_one();
    if(!worker_.joinable()){watchdog_.reset();return;}
    // Field logs(15): an owner thread blocked inside a driver call never returns,
    // and closing the app waited for it forever (the process had to be killed).
    // Wait a bounded time, then end the process instead of hanging on exit.
    const auto started=Clock::now();
    {std::unique_lock lock(mutex_);
        while(!dispatchDone_.wait_for(lock,std::chrono::milliseconds(100),[&]{return dispatchExited_;})){
            const double waited=elapsedMs(started);
            if(waited<(watchdog_->hung()?3000.0:20000.0))continue;
            veyra::log::error("engine-hang",std::format("shutdown: owner thread still blocked after {:.0f} ms; ending the process instead of waiting",waited));
            Logger::instance().flush();
            TerminateProcess(GetCurrentProcess(),0);
        }
    }
    worker_.join();
#ifdef VEYRA_ENABLE_REMOTEPLAY
    if(controlThread_.joinable()){
        const auto closing=Clock::now();
        {std::unique_lock lock(controlMutex_);
            while(!controlIdle_.wait_for(lock,std::chrono::milliseconds(100),[&]{return controlExited_;})){
                if(elapsedMs(closing)<8000.0)continue;
                veyra::log::error("engine-hang","shutdown: PS5 controller-only session still closing after 8 s; ending the process instead of waiting");
                Logger::instance().flush();
                TerminateProcess(GetCurrentProcess(),0);
            }
        }
        controlThread_.join();
    }
#endif
    // The watchdog callback reads snapshot_ and hangPreviousStatus_. Detach it
    // while all controller members are still alive, before reverse destruction
    // reaches hangPreviousStatus_ (declared after watchdog_).
    watchdog_.reset();
}
void EngineController::dispatch(){
    for(;;){std::function<void()> task;{std::unique_lock lock(mutex_);wake_.wait(lock,[&]{return shutdown_||bool(pending_);});if(shutdown_)break;task=std::move(pending_);pending_={};busy_=true;stop_=false;}
        try{task();}catch(const std::exception&){status(L"任务异常，已停止；请查看诊断",true);}
        {std::lock_guard lock(mutex_);busy_=false;snapshot_.running=false;snapshot_.hdrOutput=false;if(snapshot_.transport==TransportState::Stopping)snapshot_.transport=TransportState::Empty;}
    }
    prewarmed_.reset();
    {std::lock_guard lock(mutex_);dispatchExited_=true;}dispatchDone_.notify_all();
}
// Watchdog thread. try_lock: an owner stuck while holding mutex_ must not take
// the watchdog down with it.
void EngineController::noteEngineHang(uint64_t stalledMs,bool captureDriver){
    std::unique_lock lock(mutex_,std::try_to_lock);if(!lock.owns_lock())return;
    if(captureDriver){snapshot_.captureDriverWaitMs=stalledMs;return;}
    if(stalledMs){if(snapshot_.status!=kEngineHangStatus){hangPreviousStatus_=snapshot_.status;snapshot_.status=kEngineHangStatus;}}
    else if(snapshot_.status==kEngineHangStatus)snapshot_.status=hangPreviousStatus_;
}
void EngineController::post(std::function<void()> task){ {std::lock_guard lock(mutex_);stop_=true;pending_=std::move(task);}wake_.notify_one(); }
bool EngineController::idle()const{std::lock_guard lock(mutex_);return !busy_&&!pending_;}
bool EngineController::prewarmEnhancement(EnhancementSettings settings,unsigned width,unsigned height,bool coreOnly){
    const auto enabled=[this,coreOnly]{return coreOnly?corePrewarmEnabled_.load():prewarmEnabled_.load();};
    if(!enabled()||!(coreOnly?PreviewGpuSession::coreRequestAllowed(settings):PreviewGpuSession::requestAllowed(settings)))return false;
    {
        std::lock_guard lock(mutex_);
        if(shutdown_||busy_||pending_)return false;
        pending_=[this,settings,width,height,coreOnly,enabled]{
            if(!enabled()||(coreOnly&&prewarmed_))return;
            const auto com=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
            {
                auto candidate=std::make_unique<PreviewGpuSession>();
                prewarmed_.reset();
                const auto kind=coreOnly?"ngx-core":"full";
                log::info("prewarm",std::format("event=begin kind={} owner=engine-dispatcher",kind));
                const bool ready=coreOnly?candidate->prepareCore(settings,width,height):candidate->prepare(settings,width,height);
                bool keep=false;
                {std::lock_guard lock(mutex_);keep=ready&&enabled()&&!shutdown_&&(!stop_||bool(pending_));}
                if(keep)prewarmed_=std::move(candidate);
                else log::info("prewarm",std::format("event=discard kind={} reason=not-ready-disabled-or-cancelled",kind));
            }
            if(SUCCEEDED(com))CoUninitialize();
        };
    }
    wake_.notify_one();
    return true;
}
void EngineController::setEnhancementPrewarmEnabled(bool enabled){
    prewarmEnabled_=enabled;
    if(!enabled){
        std::lock_guard lock(mutex_);
        if(!busy_&&!pending_)pending_=[this]{
            if(prewarmed_&&(!corePrewarmEnabled_||prewarmed_->prepared))prewarmed_.reset();
        };
    }
    wake_.notify_one();
}
void EngineController::setNgxCorePrewarmEnabled(bool enabled){
    if(corePrewarmEnabled_.exchange(enabled)==enabled||enabled)return;
    {
        std::lock_guard lock(mutex_);
        if(!busy_&&!pending_)pending_=[this]{
            if(prewarmed_&&(!prewarmEnabled_||!prewarmed_->prepared))prewarmed_.reset();
        };
    }
    wake_.notify_one();
}
bool EngineController::setPlaybackRate(double rate){
    if(!validPlaybackRate(rate))return false;
    std::lock_guard lock(mutex_);
    if(!snapshot_.running||snapshot_.capture||snapshot_.image)return false;
    if(requestedPlaybackRate_==rate)return true;
    requestedPlaybackRate_=rate;snapshot_.playbackRate=rate;
    if(seekSeconds_<0){snapshot_.seekTarget=snapshot_.position;++snapshot_.seekRequested;seekSeconds_=snapshot_.position;}
    veyra::log::info("playback-rate",std::format("requested {:.2f}x at {:.3f}s",rate,snapshot_.position));
    idleWake_.notify();
    return true;
}
void EngineController::setFullscreenMemoryProtection(bool enabled){
    fullscreenMemoryProtection_=enabled;
    if(!enabled){std::lock_guard lock(mutex_);snapshot_.vramFullscreenUnsafe=false;}
}
bool EngineController::vfgAdaFaultLockActive() const {
    std::error_code ec;
    const auto dir=runtime::userDataDirectory();
    if(dir.empty()||!std::filesystem::is_directory(dir,ec))return false;
    for(const auto& entry:std::filesystem::directory_iterator(dir,ec)){
        if(ec)break;
        if(!entry.is_regular_file(ec))continue;
        const auto name=entry.path().filename().wstring();
        if(name.starts_with(L"vfg-ada-")&&name.ends_with(L".low"))return true;
    }
    return false;
}
bool EngineController::clearVfgAdaFaultLock() {
    std::error_code ec;
    const auto dir=runtime::userDataDirectory();
    bool removedAny=false;
    if(!dir.empty()&&std::filesystem::is_directory(dir,ec)){
        std::vector<std::filesystem::path> targets;
        for(const auto& entry:std::filesystem::directory_iterator(dir,ec)){
            if(ec)break;
            if(!entry.is_regular_file(ec))continue;
            const auto name=entry.path().filename().wstring();
            if(name.starts_with(L"vfg-ada-")&&name.ends_with(L".low"))targets.push_back(entry.path());
        }
        for(const auto& path:targets){
            std::error_code removeEc;
            if(std::filesystem::remove(path,removeEc)){
                removedAny=true;
                veyra::log::info("vfg",std::format("cleared VFG Ada Medium fault lock: {}",path.filename().string()));
            }else if(removeEc){
                veyra::log::warn("vfg",std::format("failed to remove VFG Ada Medium fault lock {}: {}",path.filename().string(),removeEc.message()));
            }
        }
    }
    vfgFaultLockGeneration_.fetch_add(1,std::memory_order_release);
    return removedAny;
}
void EngineController::open(HWND video,const std::wstring& path,PlayerOptions opts){
    const bool captureReplay=opts.captureReplayForTest;
    // Diagnostics-only PlayerOptions fields never enter EnhancementSettings;
    // keep them across the snapshot round-trip below.
    const bool captureCpuUnpack=opts.captureCpuUnpack;
    const bool softwareDecode=opts.softwareDecode;const bool deinterlace=opts.deinterlace;const bool hardwareDecodeOnly=opts.hardwareDecodeOnly;
    const media::NetworkSettings network=opts.network; // #48: buffering / reconnect choices
    // Per-open state that EnhancementSettings does not carry, so the snapshot round-trip
    // below would drop it: the DASH audio address is the difference between a Bilibili
    // video that has sound and one that is silent.
    const std::wstring audioPath=opts.audioPath;
#ifdef VEYRA_ENABLE_REMOTEPLAY
    // PS5 手柄控制 belongs to a capture card source; any other source ends it.
    if(!path.starts_with(L"capture:")&&!path.starts_with(L"capture2:"))stopRemoteControl();
#endif
#ifdef VEYRA_ENABLE_XBOX
    if(!path.starts_with(L"capture:")&&!path.starts_with(L"capture2:"))stopXboxControl();
#endif
    {std::lock_guard lock(mutex_);snapshot_={};requestedPlaybackRate_=1;activeFlow_.reset();previewView_={};fgMultiFrameMaxCap_=0;xessMaxInterpolatedFramesCap_=0;fsrMaxGeneratedFramesCap_=0;snapshot_.sessionId=++sessionId_;snapshot_.transport=TransportState::Opening;savePath_.clear();desired_=opts.snapshot();desiredNodeOrder_=opts.nodeOrder;desired_.revision=++nextRevision_;snapshot_.desired=desired_;opts=PlayerOptions::from(desired_,desiredNodeOrder_,&opts);}
    opts.captureReplayForTest=captureReplay;
    opts.captureCpuUnpack=captureCpuUnpack;
    opts.softwareDecode=softwareDecode;opts.deinterlace=deinterlace;opts.hardwareDecodeOnly=hardwareDecodeOnly;
    opts.network=network;
    opts.audioPath=audioPath;
    post([this,video,path,opts]{paused_=false;seekSeconds_=-1;run(video,path,opts);});
}
#ifdef VEYRA_ENABLE_REMOTEPLAY
void EngineController::openRemotePlay(HWND window,source::RemotePlayConnectDesc desc,PlayerOptions opts){
    stopRemoteControl();
#ifdef VEYRA_ENABLE_XBOX
    stopXboxControl();
#endif
    auto request=std::make_shared<source::RemotePlayConnectDesc>(std::move(desc));
    {std::lock_guard lock(mutex_);snapshot_={};requestedPlaybackRate_=1;activeFlow_.reset();previewView_={};fgMultiFrameMaxCap_=0;xessMaxInterpolatedFramesCap_=0;fsrMaxGeneratedFramesCap_=0;snapshot_.sessionId=++sessionId_;snapshot_.transport=TransportState::Opening;snapshot_.remotePlay=true;snapshot_.capture=true;savePath_.clear();desired_=opts.snapshot();desiredNodeOrder_=opts.nodeOrder;desired_.revision=++nextRevision_;snapshot_.desired=desired_;opts=PlayerOptions::from(desired_,desiredNodeOrder_,&opts);}
    post([this,window,request,opts]{paused_=false;seekSeconds_=-1;waitRemoteControlIdle();run(window,L"remoteplay:",opts,request);});
}
// A PS5 stream (activeRemote_) takes precedence; otherwise PS5 手柄控制.
remoteplay::ControllerFeedback EngineController::remotePlayFeedback(){std::lock_guard lock(mutex_);if(activeRemote_)return activeRemote_->takeFeedback();return controlRemote_?controlRemote_->takeFeedback():remoteplay::ControllerFeedback{};}
void EngineController::remotePlayController(const remoteplay::ControllerState& state){
    std::lock_guard lock(mutex_);
    const auto& target=activeRemote_?activeRemote_:controlRemote_;
    if(!target)return;
    target->controller(remotePlayTouchpadPressOnly_ ? remoteplay::touchpadPressOnly(state) : state);
}
bool EngineController::remotePlayMappedController(uint64_t destination, std::weak_ptr<remoteplay::MappedController> input) {
    std::lock_guard lock(mutex_);
    if ((destination >> 1) != snapshot_.sessionId) return false;
    const auto& target = (destination & 1) ? controlRemote_ : activeRemote_;
    if (!target) return false;
    target->setMappedController(std::move(input), remotePlayTouchpadPressOnly_);
    return true;
}
void EngineController::setRemotePlayGyroToStick(const remoteplay::GyroToStick::Config& cfg, const remoteplay::AimCurve& curve) {
    std::lock_guard lock(mutex_);
    gyroToStickConfig_ = cfg;
    gyroAimCurve_ = curve;
    if (activeRemote_) activeRemote_->setGyroToStick(cfg, curve);
    if (controlRemote_) controlRemote_->setGyroToStick(cfg, curve);
}
bool EngineController::remotePlayInputActive() const {
    std::lock_guard lock(mutex_);
    return snapshot_.remotePlay && (snapshot_.running || snapshot_.transport == TransportState::Opening);
}
void EngineController::setRemotePlayTouchpadPressOnly(bool enabled) {
    std::lock_guard lock(mutex_);
    remotePlayTouchpadPressOnly_ = enabled;
    if (activeRemote_) activeRemote_->setTouchpadPressOnly(enabled);
    if (controlRemote_) controlRemote_->setTouchpadPressOnly(enabled);
}
void EngineController::remotePlayMicrophoneMuted(bool muted){std::lock_guard lock(mutex_);if(activeRemote_)activeRemote_->microphoneMuted(muted);}
bool EngineController::remotePlayLoginPin(uint64_t requestId,std::string_view pin){
    std::lock_guard lock(mutex_);
    if(snapshot_.transport==TransportState::Stopping)return false;
    const auto& target=snapshot_.remotePlay?activeRemote_:controlRemote_;
    return target&&target->loginPin(requestId,pin);
}
bool EngineController::cancelRemotePlayLoginPin(uint64_t requestId,bool& controllerOnly){
    if(!requestId)return false;
    {
        std::lock_guard lock(mutex_);
        if(snapshot_.remotePlay&&activeRemote_&&!snapshot_.failed&&!stop_&&snapshot_.sessionId==activeRemoteSessionId_){
            const auto s=activeRemote_->sessionSnapshot();
            if(s.state==remoteplay::SessionState::LoginPinRequired&&s.loginPin.requestId==requestId){
                controllerOnly=false;
                stop_=true;pending_={};snapshot_.transport=busy_?TransportState::Stopping:TransportState::Empty;
                snapshot_.captureEnhancementLoading=false;
                if(!busy_)pending_=[this]{prewarmed_.reset();};
                wake_.notify_one();
                return true;
            }
        }
        if(controlRemote_&&!controlCancel_&&controlRemoteRequestId_==controlRequestId_.load()){
            const auto s=controlRemote_->sessionSnapshot();
            if(s.state==remoteplay::SessionState::LoginPinRequired&&s.loginPin.requestId==requestId){
                std::lock_guard controlLock(controlMutex_);
                if(controlRemoteRequestId_!=controlRequestId_.load())return false;
                controllerOnly=true;
                ++controlRequestId_;controlCancel_=true;controlPending_=std::shared_ptr<source::RemotePlayConnectDesc>{};
                controlWake_.notify_all();
                return true;
            }
        }
    }
    return false;
}
EngineController::RemoteStreamEndStatus EngineController::remotePlayEndStatusLocked()const{
    if(!activeRemote_||!snapshot_.remotePlay||snapshot_.sessionId!=activeRemoteSessionId_){
        auto out=lastRemoteEndStatus_.sessionId==snapshot_.sessionId?lastRemoteEndStatus_:RemoteStreamEndStatus{};
        if(snapshot_.remotePlay&&!snapshot_.failed&&!stop_&&snapshot_.transport==TransportState::Opening){out.sessionId=snapshot_.sessionId;out.canEnd=true;}
        return out;
    }
    RemoteStreamEndStatus out;out.sessionId=activeRemoteSessionId_;
    const auto stop=activeRemote_->stopStatus();
    out.requested=stop.requested;out.finished=stop.finished;out.standby=stop.standby;out.commandSent=stop.commandSent;
    out.disconnected=stop.disconnected;out.error=stop.error;out.attempt=stop.attempt;
    out.ending=stop.requested&&!stop.finished;
    const auto session=activeRemote_->sessionSnapshot();
    out.connected=session.state==remoteplay::SessionState::WaitingFirstFrame||session.state==remoteplay::SessionState::Streaming;
    out.canEnd=!stop_&&!snapshot_.failed&&!activeRemote_->failed()&&!out.ending&&!out.disconnected&&
        (activeRemote_->alive()||snapshot_.transport==TransportState::Opening);
    return out;
}
EngineController::RemoteStreamEndStatus EngineController::remotePlayEndStatus()const{
    std::lock_guard lock(mutex_);return remotePlayEndStatusLocked();
}
bool EngineController::endRemotePlay(bool standby){
    std::lock_guard lock(mutex_);const auto state=remotePlayEndStatusLocked();
    if(!state.canEnd||(standby&&!state.connected))return false;
    if(activeRemote_&&activeRemoteSessionId_==snapshot_.sessionId&&activeRemote_->stopStreaming(standby))return true;
    // Before the native owner is ready, an ordinary disconnect cancels the
    // queued/opening run. Standby is never sent through this fallback.
    if(!standby&&snapshot_.remotePlay&&snapshot_.transport==TransportState::Opening){
        stop_=true;pending_={};snapshot_.transport=busy_?TransportState::Stopping:TransportState::Empty;
        snapshot_.captureEnhancementLoading=false;
        if(!busy_)pending_=[this]{prewarmed_.reset();};wake_.notify_one();return true;
    }
    return false;
}
void EngineController::startRemoteControl(source::RemotePlayConnectDesc desc){
    desc.controlOnly=true;desc.request.viewOnly=false;
    auto request=std::make_shared<source::RemotePlayConnectDesc>(std::move(desc));
    {std::lock_guard lock(controlMutex_);++controlRequestId_;controlCancel_=true;controlPending_=std::move(request);
        if(!controlThread_.joinable())controlThread_=std::jthread([this](std::stop_token stop){controlLoop(stop);});}
    controlWake_.notify_all();
}
void EngineController::stopRemoteControl(){
    {std::lock_guard lock(controlMutex_);if(!controlThread_.joinable())return;
        ++controlRequestId_;controlCancel_=true;controlPending_=std::shared_ptr<source::RemotePlayConnectDesc>{};}
    controlWake_.notify_all();
}
void EngineController::controlLoop(std::stop_token stop){
    for(;;){
        std::shared_ptr<source::RemotePlayConnectDesc> request;
        uint64_t requestId=0;
        {std::unique_lock lock(controlMutex_);
            if(!controlWake_.wait(lock,stop,[&]{return controlPending_.has_value();}))break;
            request=std::move(*controlPending_);requestId=controlRequestId_;controlPending_.reset();controlCancel_=false;controlBusy_=true;controlStarting_=bool(request);}
        // One Remote Play slot per console: the old session ends before a new one starts.
        std::shared_ptr<source::RemotePlaySessionSource> old;
        {std::lock_guard lock(mutex_);old=std::move(controlRemote_);}
        if(old){const auto closing=Clock::now();old->close();veyra::log::info("remoteplay-control",std::format("controller-only session closed in {:.0f} ms",elapsedMs(closing)));}
        if(request&&!stop.stop_requested()){
            auto session=std::make_shared<source::RemotePlaySessionSource>();
            {std::lock_guard lock(mutex_);session->setGyroToStick(gyroToStickConfig_,gyroAimCurve_);}
            const bool ok=session->connect(std::move(*request),stop,&controlCancel_);
            veyra::log::info("remoteplay-control",std::format("controller-only session start ok={} alive={}",ok,session->alive()));
            // Kept even when the start failed: its status carries the reason.
            std::lock_guard lock(mutex_);
            session->setGyroToStick(gyroToStickConfig_,gyroAimCurve_);
            controlRemote_=std::move(session);controlRemoteRequestId_=requestId;
        }
        {std::lock_guard lock(controlMutex_);controlBusy_=controlStarting_=false;}
        controlIdle_.notify_all();
    }
    std::shared_ptr<source::RemotePlaySessionSource> last;
    {std::lock_guard lock(mutex_);last=std::move(controlRemote_);}
    if(last)last->close();
    {std::lock_guard lock(controlMutex_);controlBusy_=controlStarting_=false;controlPending_.reset();controlExited_=true;}
    controlIdle_.notify_all();
}
// A PS5 stream needs the console's only Remote Play slot: wait until the
// controller-only session has closed (bounded, and cut short by Stop).
void EngineController::waitRemoteControlIdle(){
    const auto deadline=Clock::now()+std::chrono::seconds(10);
    std::unique_lock lock(controlMutex_);
    while((controlBusy_||controlPending_.has_value())&&!stop_.load()){
        if(Clock::now()>=deadline){veyra::log::warn("remoteplay-control","controller-only session still closing after 10 s; starting the PS5 stream anyway");return;}
        controlIdle_.wait_for(lock,std::chrono::milliseconds(100));
    }
}
EngineController::RemoteControlStatus EngineController::remoteControlStatus()const{
    RemoteControlStatus out;
    std::shared_ptr<source::RemotePlaySessionSource> session;
    {std::lock_guard lock(mutex_);session=controlRemote_;}
    {std::lock_guard lock(controlMutex_);out.starting=controlStarting_||(controlPending_.has_value()&&*controlPending_);}
    out.requested=out.starting||bool(session);
    if(!session)return out;
    out.alive=session->alive();out.failed=session->failed();
    const auto s=session->sessionSnapshot();
    out.connected=s.state==remoteplay::SessionState::WaitingFirstFrame||s.state==remoteplay::SessionState::Streaming;
    out.pinRequired=s.state==remoteplay::SessionState::LoginPinRequired;
    if(out.alive&&!out.failed)out.loginPin=s.loginPin;
    const auto recovery=session->recoveryStatus();out.recovering=recovery.active;out.message=recovery.message;
    const auto rates=session->rates();out.keepaliveReady=rates.ready;out.keepaliveFps=rates.receivedFps;
    return out;
}
bool EngineController::remoteControlRequested()const{
    {std::lock_guard lock(mutex_);if(controlRemote_)return true;}
    std::lock_guard lock(controlMutex_);return controlStarting_||(controlPending_.has_value()&&*controlPending_);
}
#endif
#ifdef VEYRA_ENABLE_MOONLIGHT
// Input goes straight to the session: the shared pointer is copied under the lock, the send is not.
#define VEYRA_MOONLIGHT_INPUT(call) std::shared_ptr<source::MoonlightSessionSource> m;{std::lock_guard lock(mutex_);m=activeMoonlight_;}if(m)m->call
void EngineController::moonlightController(const remoteplay::ControllerState& state){VEYRA_MOONLIGHT_INPUT(controller(state));}
remoteplay::ControllerFeedback EngineController::moonlightFeedback(){std::shared_ptr<source::MoonlightSessionSource> m;{std::lock_guard lock(mutex_);m=activeMoonlight_;}return m?m->takeFeedback():remoteplay::ControllerFeedback{};}
void EngineController::moonlightKey(uint32_t vk,uint32_t scan,bool extended,bool down){VEYRA_MOONLIGHT_INPUT(keyboard(vk,scan,extended,down));}
void EngineController::moonlightMouseMove(int dx,int dy){VEYRA_MOONLIGHT_INPUT(mouseMove(dx,dy));}
void EngineController::moonlightMouseButton(int button,bool down){VEYRA_MOONLIGHT_INPUT(mouseButton(button,down));}
void EngineController::moonlightScroll(int delta,bool horizontal){VEYRA_MOONLIGHT_INPUT(scroll(delta,horizontal));}
void EngineController::moonlightReleaseInput(){VEYRA_MOONLIGHT_INPUT(releaseInput());}
#undef VEYRA_MOONLIGHT_INPUT
#endif
#ifdef VEYRA_ENABLE_XBOX
std::shared_ptr<source::IXboxSource> EngineController::xboxInputSession(uint64_t target) const {
    if (target & 1) return xboxControl_.source(target >> 1);
    {
        std::lock_guard lock(mutex_);
        if (snapshot_.xboxActive && (!target || target >> 1 == snapshot_.sessionId)) return activeXbox_;
    }
    return target ? nullptr : xboxControl_.source();
}
uint64_t EngineController::xboxInputTarget() const {
    {
        std::lock_guard lock(mutex_);
        if (snapshot_.xboxActive) return activeXbox_ && activeXbox_->inputReady() ? snapshot_.sessionId << 1 : 0;
    }
    const auto generation = xboxControl_.inputTarget();
    return generation ? (generation << 1) | 1 : 0;
}
bool EngineController::startXboxControl(source::XboxConnectDesc desc) {
    if (desc.serverId.empty()) return false;
    {
        std::lock_guard lock(mutex_);
        if (snapshot_.xboxActive && (snapshot_.running || snapshot_.transport == TransportState::Opening)) return false;
    }
    xboxControl_.start(std::move(desc));
    return true;
}
void EngineController::xboxController(const remoteplay::ControllerState& state) {
    if (const auto session = xboxInputSession()) session->controller(state);
}
remoteplay::ControllerFeedback EngineController::xboxFeedback() {
    const auto session = xboxInputSession();
    return session ? session->takeFeedback() : remoteplay::ControllerFeedback{};
}
bool EngineController::xboxResyncGamepad() {
    std::shared_ptr<source::IXboxSource> session;
    {
        std::lock_guard lock(mutex_);
        if (snapshot_.xboxActive && activeXbox_ && activeXbox_->inputReady()) session = activeXbox_;
    }
    if (session) {
        session->resyncGamepad();
        return true;
    }
    return xboxControl_.resyncGamepad();
}
bool EngineController::xboxMappedController(uint64_t target, std::weak_ptr<remoteplay::MappedController> input, bool native) {
    if (!target) return false;
    const auto session = xboxInputSession(target);
    if (!session) return false;
    session->setMappedController(std::move(input), native);
    return true;
}
void EngineController::xboxNativeKey(uint64_t target, xbox::KeyboardFrame report) {
    if (const auto session = xboxInputSession(target)) session->nativeKey(report);
}
void EngineController::xboxNativeMouse(uint64_t target, xbox::MouseFrame report) {
    if (const auto session = xboxInputSession(target)) session->nativeMouse(report);
}
#endif
#ifdef VEYRA_ENABLE_MOONLIGHT
void EngineController::openMoonlight(HWND window,source::MoonlightConnectDesc desc,PlayerOptions opts){
#ifdef VEYRA_ENABLE_REMOTEPLAY
    stopRemoteControl();
#endif
#ifdef VEYRA_ENABLE_XBOX
    stopXboxControl();
#endif
    auto request=std::make_shared<source::MoonlightConnectDesc>(std::move(desc));
    {std::lock_guard lock(mutex_);snapshot_={};requestedPlaybackRate_=1;activeFlow_.reset();previewView_={};fgMultiFrameMaxCap_=0;xessMaxInterpolatedFramesCap_=0;fsrMaxGeneratedFramesCap_=0;snapshot_.sessionId=++sessionId_;snapshot_.transport=TransportState::Opening;snapshot_.moonlightActive=true;snapshot_.capture=true;savePath_.clear();desired_=opts.snapshot();desiredNodeOrder_=opts.nodeOrder;desired_.revision=++nextRevision_;snapshot_.desired=desired_;opts=PlayerOptions::from(desired_,desiredNodeOrder_,&opts);}
    post([this,window,request,opts]{paused_=false;seekSeconds_=-1;run(window,L"moonlight:",opts,{},request);});
}
#endif
#ifdef VEYRA_ENABLE_XBOX
void EngineController::openXbox(HWND window,source::XboxConnectDesc desc,PlayerOptions opts){
    stopXboxControl();
#ifdef VEYRA_ENABLE_REMOTEPLAY
    stopRemoteControl();
#endif
    auto request=std::make_shared<source::XboxConnectDesc>(std::move(desc));
    {std::lock_guard lock(mutex_);snapshot_={};requestedPlaybackRate_=1;activeFlow_.reset();previewView_={};fgMultiFrameMaxCap_=0;xessMaxInterpolatedFramesCap_=0;fsrMaxGeneratedFramesCap_=0;snapshot_.sessionId=++sessionId_;snapshot_.transport=TransportState::Opening;snapshot_.xboxActive=true;snapshot_.capture=true;savePath_.clear();desired_=opts.snapshot();desiredNodeOrder_=opts.nodeOrder;desired_.revision=++nextRevision_;snapshot_.desired=desired_;opts=PlayerOptions::from(desired_,desiredNodeOrder_,&opts);}
    post([this,window,request,opts]{
        if (!xboxControl_.waitIdle(stop_)) {
            if (!stop_) status(L"Xbox 手柄控制尚未断开，请稍后重试。", true);
            return;
        }
        paused_=false;seekSeconds_=-1;run(window,L"xbox:",opts,{},{},request);
    });
}
#endif
void EngineController::stop(){
#ifdef VEYRA_ENABLE_XBOX
    stopXboxControl();
#endif
    {std::lock_guard lock(mutex_);stop_=true;pending_={};snapshot_.transport=busy_?TransportState::Stopping:TransportState::Empty;
     snapshot_.captureEnhancementLoading=false;
     if(!busy_)pending_=[this]{prewarmed_.reset();};}
    wake_.notify_one();
    idleWake_.notify();
}
void EngineController::pause(bool p){paused_=p;idleWake_.notify();std::lock_guard lock(mutex_);if(snapshot_.running)snapshot_.transport=p?TransportState::Paused:TransportState::Playing;}
void EngineController::setVolume(float gain,bool mute){if(!std::isfinite(gain))return;volume_=sink::clampAudioGain(gain);muted_=mute;}
void EngineController::setCaptureAudioMonitoring(bool enabled){
    if(captureAudioMonitoring_.exchange(enabled)!=enabled)
        log::info("capture-audio-monitor",std::format("enabled={} recordingBeforeGain=1 inputUnchanged=1",enabled));
}
bool EngineController::selectAudioTrack(uint64_t session,int streamIndex){
    std::lock_guard lock(mutex_);
    if(session!=snapshot_.sessionId||!snapshot_.running||snapshot_.failed||snapshot_.capture||snapshot_.image)return false;
    if(std::none_of(snapshot_.audioTracks.begin(),snapshot_.audioTracks.end(),[&](const auto& t){return t.streamIndex==streamIndex;}))return false;
    pendingAudioSession_=session;pendingAudioTrack_=streamIndex;idleWake_.notify();return true;
}
bool EngineController::requestSettings(EnhancementSettings s,std::optional<ChainRuntimeOrder> order,uint64_t* acceptedRevision){
    if(!s.validate().empty()){veyra::log::warn("settings","invalid whole settings transaction rejected");status(L"整套设置无效，未应用任何字段",false);return false;}
    if(order){
        // Fail before changing desired state. This is a shape admission check,
        // not a GPU test; actual dimensions are compiled again at graph creation.
        StageRequest r;r.width=64;r.height=64;r.nr=s.nr;r.sr=s.sr;
        r.fg=s.multiplier>1;r.fgMultiplier=s.multiplier;r.nodeOrder=&*order;
        pipeline::EnhanceGraphDesc desc;describeStages(r,s,desc);
        if(const auto error=desc.validateFixedExecutionPlan();!error.empty()){
            veyra::log::warn("settings",std::format("node order rejected before commit: {}",error));
            status(L"当前执行器尚不支持此节点顺序，原配置保持不变",false);return false;
        }
    }
    std::lock_guard lock(mutex_);if(snapshot_.image)s.multiplier=1;
    // Capability gate: refuse a multiplier the active GPU/runtime cannot honour
    // instead of letting the graph fail and silently turning frame generation
    // off. The previous value is preserved and the reason is surfaced.
    if(s.multiplier>1&&s.frameGenerationBackend==FrameGenerationBackend::Dlss&&fgMultiFrameMaxCap_>0&&
       int(s.multiplier)-1>fgMultiFrameMaxCap_){
        snapshot_.status=std::format(L"此显卡最多支持 {}X 帧生成；请求未应用",fgMultiFrameMaxCap_+1);
        snapshot_.failed=false;
        veyra::log::info("settings",std::format("multiplier gate: requested={} maxGeneratedFrames={} applied=unchanged",s.multiplier,fgMultiFrameMaxCap_));
        return false;
    }
    // XeSS's current ceiling describes this context, not the next one: 2X
    // intentionally runs without the MFG unlock. Validate a higher request in
    // XessPresenter after applying the unlock; rebuild failure rolls it back.
    // The AMD 3.1.x frame-generation provider delivers exactly one generated
    // frame per presented frame; the probe (tools/fsr_probe) measured this on
    // every requested count, so anything above 2X is refused instead of
    // silently presenting 2X under a 4X label.
    if(s.multiplier>2&&twoXFrameGeneration(s.frameGenerationBackend)){
        snapshot_.status=L"AMD FSR 帧生成上限为 2X；请求未应用";
        snapshot_.failed=false;
        veyra::log::info("settings",std::format("fsr multiplier gate: requested={} maxGeneratedFrames=1 applied=unchanged",s.multiplier));
        return false;
    }
    if (consoleScope_.mode != ConsoleRenderMode::Normal && consoleScope_.session == snapshot_.sessionId) {
        consoleScope_.multiplier = s.multiplier;
        s.multiplier = consoleScope_.mode == ConsoleRenderMode::MeasureWithFg ? std::max(2u, s.multiplier) : 1;
    }
    const auto revision = publishSettingsRequest(s, order);
    if (acceptedRevision) *acceptedRevision = revision;
    return true;
}
uint64_t EngineController::publishSettingsRequest(EnhancementSettings s, std::optional<ChainRuntimeOrder> order) {
    // Revision partitions GPU history and measurements. Saved bypassed-effect
    // parameters and audio-only edits must not invalidate in-flight video.
    s.revision=desired_.revision;
    if(s==desired_&&order==desiredNodeOrder_)return desired_.revision;
    if(!s.sameVideoConfiguration(desired_)||order!=desiredNodeOrder_)s.revision=++nextRevision_;
    desiredNodeOrder_=order;desired_=s;snapshot_.desired=s;snapshot_.applying=snapshot_.applied!=desired_;
    idleWake_.notify();
    return s.revision;
}
void EngineController::saveFrame(const std::wstring& path,uint64_t requiredRevision,sink::HdrScreenshotMode hdrMode){
    std::lock_guard lock(mutex_);savePath_=path;saveRevision_=requiredRevision;saveHdrMode_=hdrMode;
    snapshot_.savedFramePath.clear();snapshot_.savedFrameSecondaryPath.clear();snapshot_.savedFrameConvertedToSdr=false;
    idleWake_.notify();
}
bool EngineController::requestRecording(const RecordingSettings& options,std::wstring& error){return recorder_->start(options,error);}
bool EngineController::setRecordingPaused(bool paused){return recorder_->setPaused(paused);}
void EngineController::stopRecording(){recorder_->stop();}
RecordingStatus EngineController::recordingSnapshot()const{return recorder_->status();}
bool EngineController::setVirtualCamera(bool enabled,uint32_t fps,std::wstring& error){
    if(!enabled){virtualCamera_->stop();return true;}return virtualCamera_->start(fps,error);
}
void EngineController::setVirtualCameraIncludeOverlays(bool enabled){virtualCamera_->setIncludeOverlays(enabled);}
bool EngineController::uninstallVirtualCamera(std::wstring& error){return virtualCamera_->uninstall(error);}
bool EngineController::installVirtualCamera(std::wstring& error){return virtualCamera_->installForAllUsers(error);}
VirtualCameraStatus EngineController::virtualCameraSnapshot()const{return virtualCamera_->status();}
void EngineController::setScreenText(bool enabled,const ScreenTextOptions& options){
    if(enabled)screenText_->start(options);else screenText_->stop();
}
ScreenTextStatus EngineController::screenTextSnapshot()const{return screenText_->status();}
bool EngineController::setReplay(bool enabled,const RecordingSettings& options,std::wstring& error){
    error.clear();
    if(!enabled){replay_->stop();return true;}
    return replay_->start(options,error);
}
bool EngineController::saveReplay(const std::wstring& directory,std::wstring& error){return replay_->saveReplay(directory,error);}
RecordingStatus EngineController::replaySnapshot()const{return replay_->status();}
void EngineController::startExport(const std::wstring& input,const std::wstring& output,PlayerOptions opts,bool hevc){
    if(opts.nodeOrder){
        veyra::log::warn("node-order","export has no runtime node-order transport; request rejected before posting");
        status(L"节点链尚未接入导出执行器，请切换列表模式后导出",false);return;
    }
#ifdef VEYRA_ENABLE_REMOTEPLAY
    stopRemoteControl(); // the export replaces the capture run it belonged to
#endif
#ifdef VEYRA_ENABLE_XBOX
    stopXboxControl();
#endif
    const auto frozen=opts.snapshot();const int audioStream=opts.audioStreamIndex;
    post([this,input,output,frozen,audioStream,hevc]{prewarmed_.reset();CoInitializeEx(nullptr,COINIT_MULTITHREADED);auto options=PlayerOptions::from(frozen);options.audioStreamIndex=audioStream;bool ok=exportVideo(input,output,options,hevc,stop_,[this](double p,const std::wstring& s){std::lock_guard lock(mutex_);snapshot_.status=s;snapshot_.position=p;snapshot_.duration=1;snapshot_.running=true;});{std::lock_guard lock(mutex_);snapshot_.running=false;snapshot_.failed=!ok&&!stop_;}CoUninitialize();});
}
void EngineController::requestPresentation(PresentationSettings settings){
    if(!settings.valid())return;
    std::lock_guard lock(mutex_);
    if (consoleScope_.mode != ConsoleRenderMode::Normal) {
        consoleScope_.presentation = settings;
        if (consoleScope_.mode == ConsoleRenderMode::LowLatency && consoleScope_.session == snapshot_.sessionId) {
            settings.enabled = true;
            settings.nvidiaLowLatency = NvidiaLowLatency::On;
            settings.display = DisplaySync::Automatic;
            settings.variableRefresh = false;
        }
    }
    if(presentation_==settings)return;
    presentation_=settings;++presentationRevision_;
    idleWake_.notify();
}
bool EngineController::setConsoleRenderMode(ConsoleRenderMode mode) {
    std::lock_guard lock(mutex_);
    auto& scope = consoleScope_;
    if (scope.mode == mode && (mode == ConsoleRenderMode::Normal || scope.session == snapshot_.sessionId)) return true;
    if (mode != ConsoleRenderMode::Normal && (!snapshot_.running || snapshot_.image)) return false;
    if (scope.mode == ConsoleRenderMode::Normal) scope = {mode, snapshot_.sessionId, desired_.multiplier, presentation_};
    const bool sameSession = scope.session == snapshot_.sessionId;
    if (!sameSession && mode != ConsoleRenderMode::Normal) return false;
    auto request = desired_;
    if (sameSession) {
        request.multiplier = mode == ConsoleRenderMode::Normal ? scope.multiplier :
            mode == ConsoleRenderMode::MeasureWithFg ? std::max(2u, scope.multiplier) : 1;
        publishSettingsRequest(request, desiredNodeOrder_);
    }
    auto presentation = scope.presentation;
    if (mode == ConsoleRenderMode::LowLatency) {
        presentation.enabled = true;
        presentation.nvidiaLowLatency = NvidiaLowLatency::On;
        presentation.display = DisplaySync::Automatic;
        presentation.variableRefresh = false;
    }
    if (presentation_ != presentation) { presentation_ = presentation; ++presentationRevision_; }
    scope.mode = mode;
    log::info("console-render", std::format("mode={} session={} multiplier={} lowQueue={} nvidiaLowLatency={} display={} vrr={}",
        int(mode), snapshot_.sessionId, desired_.multiplier, presentation.enabled, unsigned(presentation.nvidiaLowLatency),
        unsigned(presentation.display), presentation.variableRefresh));
    return true;
}
bool EngineController::consoleRenderReady() const {
    std::lock_guard lock(mutex_);
    const auto mode = consoleScope_.mode;
    if (!snapshot_.running || snapshot_.applying) return false;
    if (mode == ConsoleRenderMode::Normal) return true;
    if (consoleScope_.session != snapshot_.sessionId) return false;
    return mode == ConsoleRenderMode::MeasureWithFg
        ? snapshot_.applied.multiplier > 1
        : snapshot_.applied.multiplier == 1;
}
double EngineController::mappedGameFps() const {
    std::lock_guard lock(mutex_);
    if (snapshot_.captureHalfRate) return snapshot_.nominalSourceFps * .5;
    return snapshot_.contentFps > 0 ? double(snapshot_.contentFps) : snapshot_.nominalSourceFps;
}
PlayerSnapshot EngineController::snapshot()const{
    // The flow window has its own mutex and percentile work; take it after
    // releasing the engine mutex so UI polling does not hold the owner thread
    // (sweep 2026-09-22 B3). Consecutive UI callers within 50 ms share one
    // flow snapshot.
    PlayerSnapshot copy;std::shared_ptr<FrameFlowWindow> flowWindow;
    // The session pointers are copied under the lock: teardown resets them on the
    // engine thread while the UI polls.
#ifdef VEYRA_ENABLE_REMOTEPLAY
    std::shared_ptr<source::RemotePlaySessionSource> activeRemote;
#endif
#ifdef VEYRA_ENABLE_MOONLIGHT
    std::shared_ptr<source::MoonlightSessionSource> activeMoonlight;
#endif
#ifdef VEYRA_ENABLE_XBOX
    std::shared_ptr<source::IXboxSource> activeXbox;
#endif
    {std::lock_guard lock(mutex_);copy=snapshot_;copy.presentation=presentation_;flowWindow=activeFlow_;
#ifdef VEYRA_ENABLE_REMOTEPLAY
        activeRemote=activeRemote_;
#endif
#ifdef VEYRA_ENABLE_MOONLIGHT
        activeMoonlight=activeMoonlight_;
#endif
#ifdef VEYRA_ENABLE_XBOX
        activeXbox=activeXbox_;
#endif
    }
    copy.volume=volume_;copy.muted=muted_;
    const bool playing=copy.running&&!copy.image&&copy.transport==TransportState::Playing;
    // EOF publishes the drained counters before marking the transport ended.
    // A cached live reading can still precede the last Present by one frame.
    if(flowWindow&&copy.transport!=TransportState::Ended){
        static std::mutex cacheMutex;static diagnostics::FrameFlowMetrics cached;static const FrameFlowWindow* cachedFor=nullptr;static int64_t cachedAt=0;
        const auto now=monotonic100ns();
        std::lock_guard lock(cacheMutex);
        if(cachedFor!=flowWindow.get()||now-cachedAt>500000){cached=flowWindow->snapshot(now);cachedFor=flowWindow.get();cachedAt=now;}
        copy.metrics.flow=cached;
    }
    copy.fgBudgetLimited=playing&&copy.metrics.flow.lastFgRejected100ns>0&&monotonic100ns()-copy.metrics.flow.lastFgRejected100ns<10000000;
#ifdef VEYRA_ENABLE_REMOTEPLAY
    if(copy.remotePlay&&activeRemote){
        const auto s=activeRemote->sessionSnapshot();copy.remoteStream=s;copy.remotePlayState=int(s.state);
        const auto recovery=activeRemote->recoveryStatus();copy.remoteRecovering=recovery.active;copy.remoteReconnectAttempts=recovery.attempts;copy.remoteRecoveryMessage=recovery.message;
        copy.remoteReceivedFps=s.receivedFps;copy.remoteDecodedFps=s.decodedFps;copy.remoteRatesReady=s.ratesReady;
        copy.remoteReceived=s.video.accessUnits;copy.remoteDecoded=s.decodedFrames;copy.remoteIngressDropped=s.video.dropped;
        copy.remotePlaySkipped=activeRemote->skipped();copy.captureAudio=activeRemote->audioState();copy.audioAvailable=copy.captureAudio.available;
    }
#endif
#ifdef VEYRA_ENABLE_MOONLIGHT
    if(copy.moonlightActive&&activeMoonlight){
        copy.moonlight=activeMoonlight->stats();
        copy.captureAudio=activeMoonlight->audioState();copy.audioAvailable=copy.captureAudio.available;
    }
#endif
#ifdef VEYRA_ENABLE_XBOX
    if(copy.xboxActive&&activeXbox){
        copy.xbox=activeXbox->stats();
        copy.captureAudio=activeXbox->audioState();copy.audioAvailable=copy.captureAudio.available;
    }
#endif
    auto& flow=copy.metrics.flow;
    if(!playing||flow.latest.frame.settingsRevision!=copy.applied.revision)flow.fgPresented.reset();
    if(!playing){
        flow.sourceCompletedFps=flow.outputCompletedFps=flow.validGeneratedFps=flow.presentSubmitFps=flow.xessSdkSubmitFps=0;
        flow.presentLow1Fps.reset();
        copy.scanoutStatsSupported=false;
        copy.scanoutComposed=false;
        copy.scanoutSlotCountsKnown=false;
        copy.scanoutFps.reset();
        copy.scanoutLow1Fps.reset();
        copy.scanoutDisplayLow1Fps.reset();
        copy.displayLockActive=false;
        copy.metrics.displayFps.reset();
    }
    copy.fps=flow.sourceCompletedFps;
    copy.submissionFps=playing?std::optional<double>(flow.presentSubmitFps):std::nullopt;
    copy.submissionLow1Fps=flow.presentLow1Fps;
    return copy;
}
void EngineController::status(const std::wstring& s,bool failed){std::lock_guard lock(mutex_);snapshot_.status=s;snapshot_.failed=failed;if(failed)snapshot_.transport=TransportState::Failed;}
namespace {
constexpr std::array gpuTraceStageNames{
    "Color","Sr","Flow","Nr","Residual","Fg1","Fg2","Fg3","Fg4","Fg5","Fg6","Fg7",
    "FgBatch","VideoDenoise","Blit","VideoHdr","NrLayer0","NrLayer1","NrLayer2","NrLayer3",
    "ColorNode0","ColorNode1","ColorNode2","ColorNode3","ColorNode4","ColorNode5",
    "AaNode0","AaNode1","BeautyNode0","BeautyNode1","BeautyNode2","BeautyNode3",
    "BeautyNode4","BeautyNode5","BeautyDetect","HudMask","HudRepair","HudMotion",
    "HudCompose1","HudCompose2","HudCompose3","HudCompose4","HudCompose5","HudCompose6","HudCompose7",
    "BorderGuard1","BorderGuard2","BorderGuard3","BorderGuard4","BorderGuard5","BorderGuard6","BorderGuard7",
    "NrPrep","FgAntiFlicker"
};
static_assert(gpuTraceStageNames.size()==size_t(diagnostics::GpuStage::Count));
const char* frameTraceKind(pipeline::FrameKind kind){
    switch(kind){
    case pipeline::FrameKind::Real:return "real";
    case pipeline::FrameKind::Generated:return "generated";
    case pipeline::FrameKind::Hold:return "hold";
    }
    return "";
}
// MMCSS registration keeps the graph owner and capture callback threads ahead
// of ordinary UI/background work; failure is logged once and ignored.
struct MmcssScope {
    HANDLE handle=nullptr;
    explicit MmcssScope(const wchar_t* task){DWORD index=0;handle=AvSetMmThreadCharacteristicsW(task,&index);
        static std::atomic<bool> reported{false};
        if(!handle&&!reported.exchange(true))veyra::log::warn("scheduler",std::format("MMCSS unavailable error={} (continuing at normal priority)",GetLastError()));}
    ~MmcssScope(){if(handle)AvRevertMmThreadCharacteristics(handle);}
};
}
void EngineController::run(HWND window,std::wstring path,PlayerOptions options,std::shared_ptr<source::RemotePlayConnectDesc> remoteRequest,std::shared_ptr<source::MoonlightConnectDesc> moonlightRequest,std::shared_ptr<source::XboxConnectDesc> xboxRequest){
    watchdog_->beginSession();
    const bool physicalCapture=path.starts_with(L"capture:")||path.starts_with(L"capture2:");
    const bool testCaptureDriverWait=options.captureReplayForTest
        &&GetEnvironmentVariableW(L"VEYRA_TEST_REPLAY_CAPTURE_NO_VIDEO",nullptr,0)
        &&GetEnvironmentVariableW(L"VEYRA_TEST_REPLAY_CAPTURE_DRIVER_WAIT",nullptr,0);
    if(captureDriver_&&captureDriver_->waitClosed())captureDriver_.reset();
    CaptureDriverWorker* captureDriver=nullptr;
    if(physicalCapture||testCaptureDriverWait){
        // Keep at most one driver graph. A closed session can finish tearing
        // down in the background, but another capture must wait for its lease.
        const auto deadline=Clock::now()+std::chrono::milliseconds(500);
        while(captureDriver_&&!captureDriver_->waitClosed(std::chrono::milliseconds(20))){
            if(stop_)return;
            if(Clock::now()>=deadline){
                log::warn("capture-driver","previous session still closing; new capture deferred");
                status(L"采集卡驱动仍在释放上一会话，请稍后手动重试",true);
                return;
            }
        }
        if(stop_)return;
        captureDriver_=std::make_unique<CaptureDriverWorker>();
        captureDriver=captureDriver_.get();
    }
    OnExit closeCaptureDriver{[&]{if(captureDriver)captureDriver->close();}};
    const uint64_t runSessionId=[&]{std::lock_guard lock(mutex_);return snapshot_.sessionId;}();
    auto publishCaptureDriverWait=[&](uint64_t stalled){
        std::lock_guard lock(mutex_);
        if(snapshot_.sessionId==runSessionId)snapshot_.captureDriverWaitMs=stalled;
    };
    auto awaitCaptureStart=[&]{
        // No input can be played before negotiation/Run. Check stop between
        // waits so closing or replacing an opening source can still proceed.
        while(!stop_){
            const auto result=captureDriver->takeResult(std::chrono::milliseconds(20));
            publishCaptureDriverWait(result?0:captureDriver->stalledMs());
            if(result)return *result&&!stop_;
        }
        return false;
    };
    CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    MmcssScope mmcss(L"Pro Audio");
    status(L"正在初始化GPU与本地运行时…");
    // A recording belongs to the session (and device) it started in.
    if(recorder_->active())recorder_->sessionEnded(L"已切换播放内容，录制已保存");
    replay_->sessionEnded({});
    virtualCamera_->sessionEnded();
    screenText_->sessionEnded();
    auto extension=std::filesystem::path(path).extension().wstring();for(auto& c:extension)c=towlower(c);
    const bool ordinaryFile=!remoteRequest&&!moonlightRequest&&!xboxRequest&&
        !path.starts_with(L"capture:")&&!path.starts_with(L"capture2:")&&!path.starts_with(L"screen:")&&
        extension!=L".png"&&extension!=L".jpg"&&extension!=L".jpeg";
    if(!(prewarmEnabled_||corePrewarmEnabled_)||!ordinaryFile)prewarmed_.reset();
    // A prewarmed session belongs to the adapter that was preferred when it
    // started; a different compute GPU choice opens a new one.
    if(prewarmed_&&prewarmed_->context.initialized()&&gfx::preferredAdapterLuid()&&prewarmed_->context.adapter().luid!=gfx::preferredAdapterLuid())prewarmed_.reset();
    auto gpu=prewarmed_?std::move(prewarmed_):std::make_unique<PreviewGpuSession>();
    auto& ctx=gpu->context;auto& ring=gpu->ring;source::MediaFileSource source;
    // A GPU hang is reported before Windows resets the GPU (field logs: 13 s later). DRED can
    // only name the stopped command list after the removal, so teardown checks once more.
    bool gpuFailureAwaitingRemoval=false;
    sink::AudioPipeline audioPipe;sink::AudioRenderer audio;
    CapturePreviewWindow capturePreviewWindow;
    HWND provisionalCaptureSurface=nullptr;
    LiveScreenshot liveScreenshot;
    PresentCaptureFanout capturesWithScreenshot(captures_, liveScreenshot);
    const auto publishScreenshot = [&](const LiveScreenshot::Result& result) {
        std::lock_guard lock(mutex_);
        if (snapshot_.sessionId != runSessionId) return;
        if (result.saved) {
            snapshot_.savedFramePath = result.path;
            snapshot_.savedFrameSecondaryPath = result.secondaryPath;
            snapshot_.savedFrameConvertedToSdr = result.convertedToSdr;
        }
        if (snapshot_.failed) return;
        if (result.saved) {
            if (!result.secondaryPath.empty()) snapshot_.status = L"SDR 与 HDR 截图已保存：" + result.path;
            else if (result.convertedToSdr) snapshot_.status = L"HDR 截图已转为 SDR 并已保存：" + result.path;
            else snapshot_.status = (result.hdr ? L"HDR截图已保存：" : L"图片已保存：") + result.path;
        } else {
            snapshot_.status = result.hdr ? L"HDR截图保存失败，请查看日志" : L"保存失败（目标文件可能已存在），播放已保留";
        }
    };
    auto presenter=std::make_unique<VideoPresenter>();
    presenter->setCapture(&captures_);presenter->setDisplayStates(&displayStates_);presenter->setOverlays(&displayOverlays_);
    auto& coreCache=gpu->core;auto& recentGraphCache=gpu->recent;auto& graph=gpu->graph;
    CaptureGraphPreparation capturePreparation;
    auto& graphBytes=gpu->graphBytes;auto cacheBudgetPolledAt=Clock::now();
    const bool recentCacheAllowed=!GetEnvironmentVariableW(L"VEYRA_TEST_DISABLE_RECENT_GRAPH_CACHE",nullptr,0);
    AVFrame* imageFrame=nullptr;AVFrame* cachedFrame=nullptr;pipeline::FramePacket cachedPacket;
    std::optional<source::CaptureCardSource> inactiveCapture;
    auto& captureSource=captureDriver?captureDriver->source():inactiveCapture.emplace();
    if(physicalCapture)captureSource.setHdmiBitstream(hdmiBitstream_);
    source::ScreenCaptureSource screenSource;const bool isScreen=path.starts_with(L"screen:");
    // Set when a live parameter change arrives while paused (or on a still
    // image): the cached source frame must be re-rendered before the next
    // present, otherwise the new colour tables never reach the GPU.
    bool refreshPausedFrame_=false;
#ifdef VEYRA_ENABLE_REMOTEPLAY
    auto remote=remoteRequest?std::make_shared<source::RemotePlaySessionSource>(true):nullptr;
    const bool isRemote=bool(remote);
    {std::lock_guard lock(mutex_);if(remote)remote->setGyroToStick(gyroToStickConfig_,gyroAimCurve_);activeRemote_=remote;activeRemoteSessionId_=snapshot_.sessionId;}
    const auto reportRemoteStop=[&]{
        if(!remote)return false;
        const auto ending=remote->stopStatus();
        if(!ending.finished||!ending.disconnected)return false;
        status(ending.standby&&ending.commandSent?L"已发送主机待机请求，串流已断开。":
               ending.standby?L"串流已结束，未能确认主机待机请求已发送。":L"串流已断开，主机保持运行。");
        return true;
    };
#else
    (void)remoteRequest;const bool isRemote=false;
#endif
#ifdef VEYRA_ENABLE_MOONLIGHT
    auto moon=moonlightRequest?std::make_shared<source::MoonlightSessionSource>():nullptr;
    const bool isMoonlight=bool(moon);
    {std::lock_guard lock(mutex_);activeMoonlight_=moon;}
#else
    (void)moonlightRequest;const bool isMoonlight=false;
#endif
#ifdef VEYRA_ENABLE_XBOX
    std::shared_ptr<source::IXboxSource> xb;
    if(xboxRequest){
        if(xboxRequest->transportEngine==1 || xboxRequest->controlOnly) xb=std::make_shared<source::XboxSessionSource>();
        else xb=std::make_shared<source::XboxWebSource>();
    }
    xbox::ReconnectBudget xboxReconnectBudget;
    const bool isXbox=bool(xb);
    {std::lock_guard lock(mutex_);activeXbox_=xb;}
#else
    (void)xboxRequest;const bool isXbox=false;
#endif
    // PS5, Moonlight and Xbox are all decoded network streams with the same live scheduling.
    const bool isStream=isRemote||isMoonlight||isXbox;
    const bool isCapture=physicalCapture||options.captureReplayForTest||isStream||isScreen;
    // File replay has no hardware arrival clock; retain its continuous PTS anchor.
    // VEYRA_TEST_REPLAY_AS_CARD=1 delivers it like a capture card instead (see below).
    const bool testReplayAsCard=options.captureReplayForTest&&GetEnvironmentVariableW(L"VEYRA_TEST_REPLAY_AS_CARD",nullptr,0)>0;
    const bool cardTiming=physicalCapture||testReplayAsCard;
    const bool pairAnchoredLive=physicalCapture||isStream||isScreen||testReplayAsCard;
    source::IFrameSource* activeSource=physicalCapture?static_cast<source::IFrameSource*>(&captureSource):&source;
    if(isScreen)activeSource=&screenSource;
#ifdef VEYRA_ENABLE_REMOTEPLAY
    if(remote)activeSource=remote.get();
#endif
#ifdef VEYRA_ENABLE_MOONLIGHT
    if(moon)activeSource=moon.get();
#endif
#ifdef VEYRA_ENABLE_XBOX
    if(xb)activeSource=xb.get();
#endif
    if(options.captureReplayForTest)veyra::log::info("capture-test","file replay exercises live scheduler; no physical capture device or latency measurement");
    bool audioStarted=false;bool failed=false;
    try {
        do {
            Status st=Status::Ok;gfx::DeviceContextDesc dd;dd.commandSlotCount=16;
            // Two bounded jobs, each up to three enhancement lists plus five
            // MFG lists. Allocators must not stall the presentation owner.
            wchar_t testSlots[16]{};unsigned commandSlots=16;
            if(GetEnvironmentVariableW(L"VEYRA_TEST_COMMAND_SLOTS",testSlots,16))commandSlots=std::clamp(unsigned(_wtoi(testSlots)),6u,24u);
            if(!gpu->initialize(commandSlots)){status(L"D3D12初始化失败，请查看诊断",true);break;}
            auto ext=std::filesystem::path(path).extension().wstring();for(auto& c:ext)c=towlower(c);
            const bool networkMedia=media::networkMediaInput(path);
            const bool isImage=!networkMedia&&(ext==L".png"||ext==L".jpg"||ext==L".jpeg");
            // Parallel connect for separate HTTP DASH audio tracks (YouTube / Bilibili):
            // overlaps audio TLS/HTTP handshake + probe with video open, prebuffer & graph init.
            // RAII destructor guarantees cancellation and join on every early exit or exception.
            struct ParallelAudioOpener {
                sink::AudioPipeline& pipe;
                std::thread worker;
                bool launched = false;
                bool opened = false;
                std::wstring target;
                std::wstring headers;
                std::wstring ua;
                explicit ParallelAudioOpener(sink::AudioPipeline& p) : pipe(p) {}
                ~ParallelAudioOpener() {
                    if (worker.joinable()) {
                        pipe.abortOpen();
                        worker.join();
                        pipe.prepareOpen();
                    }
                }
                void start(const std::wstring& url, const std::wstring& hdrs, const std::wstring& userAgent,
                           const std::atomic<bool>* stopFlag) {
                    launched = true;
                    target = url;
                    headers = hdrs;
                    ua = userAgent;
                    pipe.prepareOpen();
                    worker = std::thread([this, stopFlag] {
                        try {
                            opened = pipe.open(target, stopFlag, headers, ua);
                        } catch (const std::exception& e) {
                            veyra::log::error("audio", std::format(
                                "parallel open failed: {} (targetLen={})", e.what(), target.size()));
                            opened = false;
                        }
                    });
                }
                bool joinResult() {
                    if (worker.joinable()) worker.join();
                    return opened;
                }
                void abortAndJoin() {
                    if (worker.joinable()) {
                        pipe.abortOpen();
                        worker.join();
                    }
                    pipe.prepareOpen();
                    opened = false;
                }
            };
            ParallelAudioOpener parallelAudio(audioPipe);
            if (!isImage && !isCapture && !options.audioPath.empty() && media::httpMediaInput(options.audioPath)) {
                parallelAudio.start(options.audioPath, options.network.requestHeaders, options.network.userAgent, &stop_);
            }
            sink::RgbaImage image;
            uint32_t width=0,height=0;double duration=0;
            if(isImage){
                if(!sink::loadImage(path,image)){status(L"无法解码PNG/JPEG",true);break;}
                if(!pipeline::Extent{image.width,image.height}.valid()||uint64_t(image.width)*image.height>16777216){
                    runLargeImage(window,image,options,ctx,ring);break;
                }
                imageFrame=av_frame_alloc();imageFrame->format=AV_PIX_FMT_RGBA;imageFrame->width=image.width;imageFrame->height=image.height;imageFrame->pts=0;imageFrame->color_range=AVCOL_RANGE_JPEG;imageFrame->colorspace=AVCOL_SPC_RGB;imageFrame->color_trc=AVCOL_TRC_IEC61966_2_1;
                if(av_frame_get_buffer(imageFrame,32)<0){status(L"图片资源分配失败",true);break;}
                for(unsigned y=0;y<image.height;++y)memcpy(imageFrame->data[0]+size_t(y)*imageFrame->linesize[0],image.pixels.data()+size_t(y)*image.width*4,size_t(image.width)*4);
                width=image.width;height=image.height;options.fg=false;
                {std::lock_guard lock(mutex_);desired_.multiplier=1;snapshot_.image=true;snapshot_.desired=desired_;
                 snapshot_.sourceWidth=image.width;snapshot_.sourceHeight=image.height;
                 snapshot_.sourceDisplayAspect=image.height>0?double(image.width)/image.height:0.0;
                 snapshot_.sourceRotationDegrees=0;}
            }else{
                source::SourceOpenDesc od;od.path=path;
                od.cancelled=&stop_;
                od.deinterlace=options.deinterlace;
                // Network sources and files on a server (#48): buffer settings, reads that may report
                // "buffering" instead of blocking the loop, and tolerance for damaged packets. Local
                // files and capture sources ignore all three.
                od.network=options.network;
                // Site-specific request headers (Bilibili's CDN checks the Referer).
                od.networkHeaders=options.network.requestHeaders;
                // DASH audio arrives as its own address, not inside the video container.
                od.audioPath=options.audioPath;
                // "HLG auto-detect", playback only. Capture sources keep their own
                // colour override and export goes through VideoExportJob, so an
                // exported file is never re-interpreted.
                if(!isCapture&&!isImage)od.iptvHlgMode=options.iptvHlgMode;
                od.nonBlocking=!isCapture;
                od.tolerateCorruption=!isCapture;
                // Files use the same shared D3D12 device as the graph-> Capture
                // uses it for the compressed-payload decoder (H.264/HEVC/AV1/
                // VP9 through D3D12VA; MJPEG stays on the software path inside
                // CaptureCompressedDecoder). Each source performs its own
                // capability check and records its fallback.
                // Capture replay may decode on the CPU like a physical capture card (content-cadence tests).
                od.preferHardwareDecode=!(options.softwareDecode&&(!isCapture||options.captureReplayForTest));
                od.requireHardwareDecode=options.hardwareDecodeOnly&&!options.softwareDecode&&!isCapture&&!isImage; // stills have no hardware decoder
                od.d3d12Device=ctx.device();od.d3d12Queue=ctx.directQueue();
                od.d3d12AdapterLuid=ctx.adapter().luid;
                od.decodeDolbyEnhancementLayer=options.settings.doviP7Compose;
                veyra::log::info("decode", std::format("p7 compose setting={}", options.settings.doviP7Compose?1:0));
                if(!isCapture)veyra::log::info("decode",std::format("file decode preference={}",options.softwareDecode?"software":options.hardwareDecodeOnly?"hardware-only":"hardware-first"));
                // Diagnostic uses the production graph/presenter to validate
                // D3D12VA imports without needing a paired PS5 or credentials.
                if(!isCapture&&GetEnvironmentVariableW(L"VEYRA_TEST_FILE_HW_DECODE",nullptr,0)){
                    od.preferHardwareDecode=true;od.d3d12Device=ctx.device();od.d3d12Queue=ctx.directQueue();od.d3d12AdapterLuid=ctx.adapter().luid;
                }
                // Audio ingress policy has to be in place before the capture
                // graph negotiates its media type, otherwise the first connect
                // silently uses the previous mode. Kept above the branch chain:
                // inserting statements between `}else` and the open call
                // silently re-binds the `else` and made PS5 sessions fall
                // through to the file open check (fixed 2026-09-16).
                if(physicalCapture)captureSource.setAudioIngress(unsigned(options.settings.captureAudio));
                if(physicalCapture)captureSource.setVerticalFlip(options.settings.captureFlipVertical);
                if(physicalCapture)captureSource.setBufferMode(unsigned(options.settings.captureBuffer));
                if(physicalCapture)captureSource.setCpuUnpack(options.captureCpuUnpack);
#ifdef VEYRA_ENABLE_MOONLIGHT
                if(moon){
                    status(L"正在连接串流主机…");
                    ctx.device()->AddRef();moonlightRequest->decodeDevice=std::shared_ptr<ID3D12Device>(ctx.device(),[](ID3D12Device* device){device->Release();});
                    ctx.directQueue()->AddRef();moonlightRequest->decodeQueue=std::shared_ptr<ID3D12CommandQueue>(ctx.directQueue(),[](ID3D12CommandQueue* queue){queue->Release();});
                    if(!moon->connect(std::move(*moonlightRequest))){const auto message=moon->stats().message;status(message.empty()?L"串流连接失败，请查看诊断":message,true);break;}
                    moonlightRequest.reset();
                    const auto firstFrameDeadline=Clock::now()+std::chrono::seconds(20);
                    while(!stop_){
                        const AVFrame* first=nullptr;const auto result=moon->read(cachedPacket,&first);
                        if(result==source::SourceReadStatus::Frame){cachedFrame=av_frame_clone(first);break;}
                        if(result==source::SourceReadStatus::Error){const auto message=moon->stats().message;status(message.empty()?L"主机没有返回可解码的画面，请检查主机和网络后重新连接。":message,true);break;}
                        if(Clock::now()>firstFrameDeadline){status(L"已连接，但 20 秒内没有收到画面。请检查主机画面输出和编码设置。",true);break;}
                        std::this_thread::sleep_for(std::chrono::milliseconds(2));
                    }
                    if(stop_||!cachedFrame)break;
                }
#endif
#ifdef VEYRA_ENABLE_XBOX
                if(xb){
                    status(L"正在连接 Xbox…");
                    ctx.device()->AddRef();xboxRequest->decodeDevice=std::shared_ptr<ID3D12Device>(ctx.device(),[](ID3D12Device* device){device->Release();});
                    ctx.directQueue()->AddRef();xboxRequest->decodeQueue=std::shared_ptr<ID3D12CommandQueue>(ctx.directQueue(),[](ID3D12CommandQueue* queue){queue->Release();});
                    xboxRequest->stopRequested=&stop_;
                    if(!xb->connect(*xboxRequest)){const auto message=xb->stats().message;status(message.empty()?L"Xbox 串流连接失败，请查看诊断":message,true);break;}
                    const auto firstFrameDeadline=Clock::now()+std::chrono::seconds(20);
                    while(!stop_){
                        const AVFrame* first=nullptr;const auto result=xb->read(cachedPacket,&first);
                        if(result==source::SourceReadStatus::Frame){cachedFrame=av_frame_clone(first);break;}
                        if(result==source::SourceReadStatus::Error){const auto message=xb->stats().message;status(message.empty()?L"Xbox 没有返回可解码的画面，请重新连接。":message,true);break;}
                        if(Clock::now()>firstFrameDeadline){status(L"已连接 Xbox，但 20 秒内没有收到画面。请重新连接。",true);break;}
                        std::this_thread::sleep_for(std::chrono::milliseconds(2));
                    }
                    if(stop_||!cachedFrame)break;
                }
#endif
#ifdef VEYRA_ENABLE_REMOTEPLAY
                if(remote){
                    status(remoteRequest->request.ps5?L"正在连接 PS5…":L"正在连接 PS4…");
                    ctx.device()->AddRef();remoteRequest->decodeDevice=std::shared_ptr<ID3D12Device>(ctx.device(),[](ID3D12Device* device){device->Release();});
                    if(!remote->connect(std::move(*remoteRequest),{},&stop_)){if(!stop_.load())status(L"PlayStation 连接失败，请查看诊断",true);break;}
                    remoteRequest.reset();
                    while(!stop_){
                        const AVFrame* first=nullptr;const auto result=remote->read(cachedPacket,&first);
                        const auto session=remote->sessionSnapshot();const auto state=session.state;
                        {std::lock_guard lock(mutex_);snapshot_.remotePlayState=int(state);}
                        if(result==source::SourceReadStatus::Frame){cachedFrame=av_frame_clone(first);break;}
                        if(result==source::SourceReadStatus::Error){
                            if(!reportRemoteStop()){const auto recovery=remote->recoveryStatus();status(recovery.message.empty()?L"PS5 未返回可解码画面，请检查主机及网络后重新连接。":recovery.message,true);}
                            break;
                        }
                        if(state==remoteplay::SessionState::LoginPinRequired){
                            status(session.loginPin.pending?L"登录 PIN 已提交，等待主机确认…":
                                   session.loginPin.submitFailed?L"登录 PIN 提交失败，请重试或重新连接。":
                                   session.loginPin.incorrect?L"主机提示登录 PIN 不正确，请重新输入。":
                                   L"PlayStation 要求登录 PIN，请在弹出的登录窗口输入");
                        }else if(session.dataConnecting)status(L"正在建立 PlayStation 串流数据连接…");
                        else if(session.loginPinAccepted)status(L"登录 PIN 已通过，等待串流画面…");
                        std::this_thread::sleep_for(std::chrono::milliseconds(2));
                    }
                    if(stop_||!cachedFrame)break;
                }else{
#endif
                // Opening a source runs FFmpeg's demuxer, which can throw. Letting that
                // escape ends the whole session with a message that says nothing about
                // where it came from.
                bool sourceOpened=false;
                try{
                    sourceOpened=isMoonlight||isXbox||(physicalCapture
                        ?captureDriver->configure(od)&&awaitCaptureStart():activeSource->open(od));
                }catch(const std::exception& e){
                    veyra::log::error("source-open",std::format("threw: {} (headers={} audio={})",
                        e.what(),od.networkHeaders.size(),od.audioPath.size()));
                    sourceOpened=false;
                }
                if(stop_)break;
                if(!isMoonlight&&!isXbox&&!sourceOpened){status(isScreen?screenSource.status():physicalCapture&&!captureSource.errorMessage().empty()?captureSource.errorMessage():!isCapture&&!source.errorMessage().empty()?source.errorMessage():L"无法打开视频，请查看诊断",true);break;}
#ifdef VEYRA_ENABLE_REMOTEPLAY
                }
#endif
                // A file's actual decoded pixel format and HDR VUI are only
                // reliable on AVFrame. Prime one frame before constructing
                // the graph so AV1/MOV 10-bit and HDR inputs do not get an
                // SDR graph by mistake. The cloned frame is consumed by the
                // normal owner-thread loop below, preserving its PTS.
                if(!isCapture){
                    source.setDecodeAheadAllowed(!options.fg||options.settings.frameGenerationBackend!=FrameGenerationBackend::Vfg);
                    pipeline::FramePacket firstPacket;const AVFrame* firstFrame=nullptr;
                    auto firstStatus=activeSource->read(firstPacket,&firstFrame);
                    // A network source collects its start-up buffer before the first picture; show the
                    // progress instead of an empty window, and let the user stop at any time.
                    {
                        auto nextShown=Clock::now();
                        while(firstStatus==source::SourceReadStatus::Waiting&&!stop_){
                            if(Clock::now()>=nextShown){
                                nextShown=Clock::now()+std::chrono::milliseconds(150);
                                const auto stats=source.networkStats();
                                {std::lock_guard lock(mutex_);snapshot_.network=stats;}
                                if(!stats.message.empty())status(stats.message);
                            }
                            firstStatus=activeSource->read(firstPacket,&firstFrame);
                        }
                        if(stop_)break;
                    }
                    if(firstStatus!=source::SourceReadStatus::Frame||firstFrame==nullptr||firstPacket.pts.isUnknown()){
                        status(activeSource->info().kind==pipeline::SourceKind::File&&source.errorMessage().empty()
                            ?L"视频首帧无法解码或没有有效时间戳，请查看诊断":source.errorMessage().empty()?L"视频首帧读取失败":source.errorMessage(),true);
                        break;
                    }
                    cachedFrame=av_frame_clone(firstFrame);
                    if(!cachedFrame){status(L"视频首帧缓存失败",true);break;}
                    cachedPacket=firstPacket;
                }
                width=activeSource->info().width;height=activeSource->info().height;duration=isCapture?0:activeSource->info().duration.toDouble();
                {std::lock_guard lock(mutex_);
                 const auto& si=activeSource->info();
                 snapshot_.sourceWidth=si.width;snapshot_.sourceHeight=si.height;
                 snapshot_.sourceVideoCodec=si.videoCodecName;
                 snapshot_.sourceDeinterlaced=si.deinterlaced;
                 snapshot_.captureCardInput=physicalCapture;
                 snapshot_.sourceDisplayAspect=si.displayAspect;
                 previewView_.rotationDegrees=si.rotationDegrees;
                 if(si.width&&si.height&&std::isfinite(si.displayAspect)&&si.displayAspect>0&&std::abs(si.displayAspect-double(si.width)/si.height)>.001)
                     previewView_.displayAspect=si.displayAspect;
                 snapshot_.sourceRotationDegrees=si.rotationDegrees;
                 // Poster for the minimal-mode bar. Built once, from the frame
                 // we already decoded; failure leaves it empty on purpose.
                 std::vector<uint8_t> poster;uint32_t pw=0,ph=0;
                 const AVFrame* posterSource=cachedFrame?cachedFrame:imageFrame;
                 if(posterSource&&makePosterFrame(posterSource,320,180,poster,pw,ph)){
                     snapshot_.posterRgba=std::make_shared<const std::vector<uint8_t>>(std::move(poster));snapshot_.posterWidth=pw;snapshot_.posterHeight=ph;
                 }else{snapshot_.posterRgba.reset();snapshot_.posterWidth=snapshot_.posterHeight=0;}}
                {std::lock_guard lock(mutex_);snapshot_.sourceNotice=activeSource->info().dolbyVision.description();
                 const auto& si=activeSource->info();if(si.deinterlaced)snapshot_.sourceNotice+=std::format(L"{}去隔行：{} · {:.3f}i → {:.3f}p",snapshot_.sourceNotice.empty()?L"":L" · ",si.deinterlacePath=="d3d12-video-processor"?L"GPU":L"兼容软解",si.averageFps*0.5,si.averageFps);}
            }
            if(!pipeline::Extent{width,height}.valid()){status(L"图像尺寸超出单张GPU纹理能力，需要分块处理",true);break;}
            HdrDisplayState displayHdrState;
            bool displayQueryFailed=false;
            uint64_t hdrDisplaySerial=0;
            // Windows HDR comes from the shared display state (the same background
            // query as refresh and VRR, asked again only on a display change, a
            // monitor change or 刷新显示器状态). A new graph waits for a missing or
            // answer once (100ms maximum). A stale target-local cache stays
            // usable while the worker refreshes it; a settings transaction must
            // never wait for an unrelated slow VRR/driver call to finish.
            auto displayHdrActive=[&]{
                const HMONITOR target=displayStates_.monitorOf(window);
                auto known=displayStates_.state(target);
                if(!known||known->generation!=displayStates_.generation()){
                    displayStates_.request(window,"hdr-output");
                    if(!known)known=displayStates_.wait(target,std::chrono::milliseconds(100));
                }
                const std::optional<bool> queried=known?known->color.hdr:std::nullopt;
                if(known)hdrDisplaySerial=known->serial;
                const bool active=displayHdrState.update(reinterpret_cast<std::uintptr_t>(target),queried);
                if(!queried&&!displayQueryFailed)veyra::log::warn("display-color",std::format("HDR display query unavailable; using target-local hdr={} (unknown target defaults to SDR)",active));
                if(queried&&displayQueryFailed)veyra::log::info("display-color",std::format("HDR display query recovered hdr={}",active));
                displayQueryFailed=!queried.has_value();
                return active;
            };
            pipeline::EnhanceGraphDesc gd;gd.sourceWidth=width;gd.sourceHeight=height;gd.hdrInput=!isImage&&activeSource->info().color.isHdrPath();
            {const auto& sourceColor=activeSource->info().color;
    const unsigned sourceMastering=hdrMetadataNits(sourceColor.hdrMasteringPeakNits);
    const unsigned sourceCll=hdrMetadataNits(sourceColor.hdrMaxCllNits);
    const unsigned sourceFall=hdrMetadataNits(sourceColor.hdrMaxFallNits);
    std::lock_guard lock(mutex_);snapshot_.sourceHdr=gd.hdrInput;
    snapshot_.sourceColorSource=sourceColor.colorSource;
    snapshot_.sourceLooksLikeUndeclaredHlg=activeSource->info().looksLikeUndeclaredHlg;
    snapshot_.sourceLooksLikeUndeclaredHlgSession=snapshot_.sessionId;
    snapshot_.sourceMasteringPeakNits=sourceMastering;snapshot_.sourceMaxCllNits=sourceCll;
    snapshot_.sourceMaxFallNits=sourceFall;
      const auto& dvinfo=activeSource->info().dolbyVision;
      snapshot_.sourceDoviProfile=dvinfo.present?dvinfo.profile:0;
      snapshot_.sourceDoviRpu=dvinfo.present&&dvinfo.rpuDeclared;
      snapshot_.sourceDoviEnhancement=dvinfo.present&&dvinfo.enhancementLayer;
      snapshot_.sourceHdr10Plus=activeSource->info().hdr10Plus.present;}
            // Every source is resampled to the screen with the high-quality present
            // path (bounded Catmull-Rom up, Catmull-Rom widened by the shrink factor
            // down; PresentBlit.hlsl).
            // Until 2026-11-18 only PS5 Remote Play was: fullscreen captures and files
            // were magnified bilinearly (soft) and shrunk without filtering (jagged).
            // VEYRA_TEST_PRESENT_BILINEAR=1 restores the old sampling for comparison.
            static const bool bilinearPresent=GetEnvironmentVariableW(L"VEYRA_TEST_PRESENT_BILINEAR",nullptr,0)>0;
            gd.highQualityPresentation=!bilinearPresent;
            gd.rgbInput=isImage||isScreen||(isCapture&&activeSource->info().color.pixelFormat==pipeline::SourcePixelFormat::Bgra8);
            auto ingressBitDepth=[](pipeline::SourcePixelFormat format){
                using Format=pipeline::SourcePixelFormat;
                switch(format){
                case Format::P010:case Format::Y210:case Format::P210:case Format::V210:case Format::Rgb10xLE:return 10u;
                case Format::P016:return 16u;
                default:return 8u;
                }
            };
            gd.captureBitDepth=ingressBitDepth(activeSource->info().color.pixelFormat);
            gd.p210Input=isCapture&&activeSource->info().color.pixelFormat==pipeline::SourcePixelFormat::P210;
            gd.yuy2Input=isCapture&&activeSource->info().color.pixelFormat==pipeline::SourcePixelFormat::Yuy2;gd.stillImage=isImage;
            gd.packedInput=isCapture?pipeline::packedInputCode(activeSource->info().color.pixelFormat):0;
            auto captureGraphColor=activeSource->info().color;
            const bool nvidiaAdapter=ctx.adapter().isNvidia;
            const bool adaAdapter=adapterIsAda(ctx.adapter());
            // AMD adapters run NR on the lmxxf runtime. Both the normalization
            // and the stage description used to drop NR on every non-NVIDIA
            // adapter, so AMD NR never ran in the product (field log 2026-10-05,
            // RX 9070 XT: "normalized ... nr=false").
            const bool amdNrAdapter=ctx.adapter().vendorId==0x1002;
            auto stageRequest=[&](const PlayerOptions& o){
                StageRequest r;r.nr=o.nr;r.sr=o.sr;r.fg=o.fg;r.fgMultiplier=o.fgMultiplier;
                r.width=width;r.height=height;r.stillImage=isImage;r.nvidiaAdapter=nvidiaAdapter;r.amdNr=amdNrAdapter;r.amdAdapter=amdNrAdapter;
                // CaptureGraphPreparation creates the graph on a worker and hands it
                // over. The XeSS-SR SDK requires calls on its initializing thread.
                r.liveSource=isCapture;
                r.uncompressedSource=isScreen||(physicalCapture&&!captureSource.compressedVideo());
                // G2b: the monitor the video window is on (physical pixels), when asked for.
                if(displayProcessing_&&!isImage&&window){
                    MONITORINFO info{sizeof(info)};
                    if(GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&info))
                        r.baseCap={uint32_t(info.rcMonitor.right-info.rcMonitor.left),uint32_t(info.rcMonitor.bottom-info.rcMonitor.top)};
                }
                // Area frame generation is for films on disk: it looks eight pictures ahead.
                if(!isCapture&&!isImage&&!networkMedia){
                    const auto& file=activeSource->info();
                    const double stated=file.nominalRateNum>0&&file.nominalRateDen>0?double(file.nominalRateNum)/file.nominalRateDen:file.averageFps;
                    r.fileFps=pipeline::AreaFgRate::ofFile(stated,file.averageFps);r.fileEven=pipeline::AreaFgRate::evenFile(stated,file.averageFps);
                }
                r.nodeOrder=o.nodeOrder?&*o.nodeOrder:nullptr;return r;
            };
            describeStages(stageRequest(options),options.snapshot(),gd);
            gd.noFeatures=false;
            gd.hdrOutput=options.settings.useHdrPreview(gd.hdrInput,displayHdrActive());
            veyra::log::info("display-color",std::format("hdrInput={} hdrOutput={} forceSdrPreview={}",gd.hdrInput,gd.hdrOutput,options.settings.forceSdrPreview));
            gd.runtimeAbsPath=runtime::localRuntimeDirectory().wstring();
            gd.compatibilityPreflight=[this](const auto& desc,const auto& device){return checkFgCompatibility(desc,device,stop_);};
            std::wstring backendRecoveryWarning;
            const auto guardPreviewDeblur=[&](PlayerOptions& selected,pipeline::EnhanceGraphDesc& desc,
                                             std::wstring& warning,bool budgetVerified=false){
                auto safe=selected.snapshot();
                if(!applyPreviewDeblurFallback(stageRequest(selected),desc,ctx.adapter().vendorId,
                                               ctx.adapter().deviceId,safe,budgetVerified))return false;
                log::warn("gpu-preview-safety",std::format("deblur-ultra fallback=medium adapter=0x{:X} source={}x{} sr={}x{} revision={}",
                    ctx.adapter().deviceId,desc.sourceWidth,desc.sourceHeight,desc.srInputWidth,desc.srInputHeight,safe.revision));
                selected=PlayerOptions::from(safe,selected.nodeOrder,&selected);
                describeStages(stageRequest(selected),safe,desc);
                if(!warning.empty())warning+=L"；";
                warning+=L"当前预览的超高去模糊未通过 GPU 安全预算，已应用中档";
                return true;
            };
            const auto vfgFaultFile=vfgFaultRecord(ctx.adapter());
            std::error_code vfgRecordError;
            bool avoidVfgMedium=!vfgFaultFile.empty()&&std::filesystem::is_regular_file(vfgFaultFile,vfgRecordError);
            uint64_t seenVfgLockGen=vfgFaultLockGeneration_.load(std::memory_order_acquire);
            const auto refreshAvoidVfgMedium=[&]{
                const uint64_t gen=vfgFaultLockGeneration_.load(std::memory_order_acquire);
                std::error_code ec;
                if(gen!=seenVfgLockGen){
                    seenVfgLockGen=gen;
                    avoidVfgMedium=!vfgFaultFile.empty()&&std::filesystem::is_regular_file(vfgFaultFile,ec);
                }else if(!avoidVfgMedium&&!vfgFaultFile.empty()&&std::filesystem::is_regular_file(vfgFaultFile,ec)){
                    avoidVfgMedium=true;
                }
            };
            constexpr auto vfgLowWarning=L"当前显卡和驱动的 VFG 中档发生显存访问错误，已避开中档（改用低档或关闭自动调控）。";
            constexpr auto vfgHighAutoWarning=L"当前显卡和驱动的 VFG 中档发生显存访问错误，已关闭自动降档以保持高档运行。";
            constexpr auto vfgCudaPoisonSuffix=L"；本次进程内 CUDA 上下文已受损，请重启 Veyra 后即可正常使用 VFG 高档或低档";
            const auto vfgFaultWarningText=[&](bool keptHigh,bool poisoned){
                std::wstring msg=keptHigh?vfgHighAutoWarning:vfgLowWarning;
                if(poisoned)msg+=vfgCudaPoisonSuffix;
                return msg;
            };
            const auto lowerVfg=[&](EnhancementSettings& settings){
                // High loads Medium only as the auto-regulation fallback: turning that off keeps High (#454).
                if(settings.vfgQuality!=2)settings.vfgQuality=0;
                settings.vfgAutoRegulate=false;
            };
            const auto rememberVfg=[&]{
                avoidVfgMedium=true;
                rememberVfgFault(vfgFaultFile);
            };
            bool nrAutoPoolUnavailable=false;
            std::wstring nrAutoStatus;
            auto openPreparedPresenter=[&](const PlayerOptions& selected,bool createViews=true,
                                           std::unique_ptr<VideoPresenter::PreparedOpening> prepared={}){
                // NGX creation cannot be interrupted. Observe exit when it
                // returns, before touching a UI-owned HWND or creating views.
                const bool ok=!stop_&&presenter->open(ctx,window,*graph,selected.settings.captureCompatible,!isCapture&&!isImage,
                                                      std::move(prepared),provisionalCaptureSurface)&&
                    !stop_&&(!createViews||graph->createViews());
                if(ok){std::lock_guard lock(mutex_);snapshot_.hdrOutput=graph->hdrOutput()||graph->videoHdrActive();}
                return ok;
            };
            std::shared_ptr<AmdObjectShaderJob> amdObjectJob;
            bool deferredAmdObject=false;
            const auto prepareAmdObject=[&](pipeline::EnhanceGraphDesc& desc){
                desc.amdObjectShaderRequired=needsAmdObjectShader(desc);
                desc.amdObjectShader.reset();
                if(!desc.amdObjectShaderRequired)return true;
                if(amdObjectJob&&!amdObjectJob->owns(ctx.device()))amdObjectJob.reset();
                if(!amdObjectJob)amdObjectJob=AmdObjectShaderJob::start(ctx.device());
                if(!amdObjectJob)return false;
                const auto state=amdObjectJob->state();
                if(state==AmdObjectShaderJob::State::Pending)return false;
                if(state==AmdObjectShaderJob::State::Ready)
                    desc.amdObjectShader=std::shared_ptr<const pipeline::ComputePass>(amdObjectJob,&amdObjectJob->shader());
                return true;
            };
            auto initializePreview=[&](pipeline::EnhanceGraphDesc& desc,PlayerOptions& selected,bool preserveWorkingFg=false,
                                       bool preserveWorkingNr=false,bool deblurBudgetVerified=false){
                backendRecoveryWarning.clear();
                auto supported=selected.snapshot();
                const bool disabled=disableUnsupportedNvidiaEffects(supported,nvidiaAdapter,amdNrAdapter);
                if(disabled||supported!=selected.snapshot()){
                    selected=PlayerOptions::from(supported,selected.nodeOrder,&selected);
                    describeStages(stageRequest(selected),selected.snapshot(),desc);
                }
                if(disabled){
                    backendRecoveryWarning=L"当前 GPU 不支持部分所选增强，已关闭不兼容的效果";
                    veyra::log::warn("capability","normalized requested NVIDIA effects before graph creation; applied settings reflect actual disabled stages");
                }
                guardPreviewDeblur(selected,desc,backendRecoveryWarning,deblurBudgetVerified);
                refreshAvoidVfgMedium();
                const bool dmlVfg = vfgRoutedToDml(selected.snapshot(), ctx.adapter().vendorId, desc.runtimeAbsPath);
                if(!dmlVfg&&pipeline::VfgBackend::cudaProcessPoisoned()&&
                   selected.settings.frameGenerationBackend==FrameGenerationBackend::Vfg&&
                   selected.snapshot().multiplier>1){
                    if(preserveWorkingFg){
                        backendRecoveryWarning=std::wstring(L"NVIDIA VFG 无法在当前进程启用，已恢复上一套参数")+vfgCudaPoisonSuffix;
                        return false;
                    }
                    auto safe=selected.snapshot();
                    safe.multiplier=1;
                    selected=PlayerOptions::from(safe,selected.nodeOrder,&selected);
                    describeStages(stageRequest(selected),selected.snapshot(),desc);
                    if(!backendRecoveryWarning.empty())backendRecoveryWarning+=L"；";
                    backendRecoveryWarning+=std::wstring(L"NVIDIA VFG 无法在当前进程启用，已关闭补帧")+vfgCudaPoisonSuffix;
                }else if(!dmlVfg&&avoidVfgMedium&&usesVfgMedium(selected.snapshot(),isImage)){
                    auto safe=selected.snapshot();
                    const bool keptHigh=safe.vfgQuality==2;
                    lowerVfg(safe);
                    selected=PlayerOptions::from(safe,selected.nodeOrder,&selected);
                    describeStages(stageRequest(selected),selected.snapshot(),desc);
                    if(!backendRecoveryWarning.empty())backendRecoveryWarning+=L"；";
                    backendRecoveryWarning+=vfgFaultWarningText(keptHigh,false);
                }
                for(unsigned attempt=0;attempt<6;++attempt){
                    if(stop_)return false;
                    desc.deferRdna3Init=!isImage;
                    desc.vfgAsyncSubmission=!isImage&&selected.settings.frameGenerationBackend==FrameGenerationBackend::Vfg&&
                        GetEnvironmentVariableW(L"VEYRA_TEST_VFG_SYNC_SUBMIT",nullptr,0)==0;
                    desc.vfgFastFallback=desc.vfgAsyncSubmission&&vfgWantsFastFallback(selected.snapshot(),isImage,avoidVfgMedium,adaAdapter);
                    // NR inference reuse belongs to the realtime preview only:
                    // export, the image path and the paused frame infer every frame.
                    desc.nrReusePreview=!isImage;
                    desc.videoHdr=selected.settings.videoHdr;
                    desc.hdrOutput=selected.settings.useHdrPreview(desc.hdrInput,displayHdrActive());
                    // Auto is optional and preview-only; fixed/export policies
                    // retain their existing contract. A prewarmed graph has no pool.
                    desc.nrAutoPoolLayer.reset();
                    const auto automatic=std::find(desc.nrLayersSizePolicy.begin(),desc.nrLayersSizePolicy.end(),pipeline::NrSizePolicy::Auto);
                    const bool autoRequested=selected.nr&&automatic!=desc.nrLayersSizePolicy.end();
                    const bool tested=GetEnvironmentVariableW(L"VEYRA_TEST_NR_AUTO_POOL",nullptr,0)>0;
                    const bool admitted=(tested||(autoRequested&&automatic==desc.nrLayersSizePolicy.begin()&&selected.settings.activeAutoNrLayerCount()==1))&&
                       !nrAutoPoolUnavailable&&selected.settings.activeNrLayerCount()<=2&&
                       !isCapture&&!isImage&&desc.enableNr&&!desc.enableSr&&!desc.enableFg&&
                       !desc.hdrWorking()&&!desc.videoHdr.enabled&&!desc.color.enabled&&!desc.additionalColorCount&&!desc.videoDenoiseEnabled&&!desc.antiAliasActive()&&!desc.beautyActive()&&!desc.runtimeNodeOrder&&desc.nrHoldStrength==0&&
                       desc.nrReuse==NrReuseMode::Off&&desc.nrModelLab.enabledModels==0&&
                       currentNrRuntime(desc.nrRuntime)==NrRuntime::Ampere&&desc.opticalFlowBackend==OpticalFlowBackend::Nvidia&&
                       desc.nrMotion==MotionSource::OpticalFlow&&
                       nvidiaAdapter&&ctx.adapter().deviceId==0x2f04&&desc.workWidth==1920&&desc.workHeight==1080&&
                       desc.sourceWidth==1920&&desc.sourceHeight==1080&&
                       !desc.nrLayersExtent.empty()&&desc.nrLayersExtent[0]==pipeline::Extent{1920,1080}&&
                       std::none_of(desc.nrLayersTemporal.begin(),desc.nrLayersTemporal.end(),[](bool value){return value;});
                    nrAutoStatus.clear();
                    if(admitted)desc.nrAutoPoolLayer=0;
                    else if(autoRequested)nrAutoStatus=nrAutoPoolUnavailable?
                        L"自动NR实例池不可用，保留1080p NR":L"当前配置未启用自动NR，保留1080p NR";
                    // The only graph allowed beside an inactive NR adapter is
                    // effects-off. Evict before any other NGX initialization.
                    if(recentGraphCache.hasCachedGraph()&&!RecentGraphCache::effectsOff(desc)){
                        recentGraphCache.evict("enhancement-build");
                        graph=std::make_unique<pipeline::EnhanceGraph>(ctx,ring,&coreCache);
                    }
                    uint64_t buildBudget=0,buildUsage=0;const bool measuredBefore=ctx.videoMemoryInfo(buildBudget,buildUsage);
                    deferredAmdObject=!prepareAmdObject(desc);
                    const bool adopted=gpu->adopt(selected.snapshot(),desc);
                    if(!adopted&&!gpu->configureQueue(desc,!isCapture&&!isImage))return false;
                    bool opened=adopted||graph->initialize(desc,&stop_);
                    if(stop_){veyra::log::info("engine","preview initialization cancelled after graph creation");return false;}
                    if(!opened&&graph->supersededAbort())return false;
                    auto failure=graph->failedBackend();
                    if(opened){
                        opened=openPreparedPresenter(selected);
                        failure=FailedBackend::Infrastructure;
                        if(opened&&graph->xessEnabled()&&!presenter->xessActive()){opened=false;failure=FailedBackend::Fg;}
                        if(opened&&graph->fsrEnabled()&&!graph->fsrActive()){opened=false;failure=FailedBackend::Fg;}
                        // Requested AMD FSR upscaling that could not be created
                        // (missing local runtime, unsupported layout) degrades
                        // to the plain scale path with a visible warning.
                        if(opened&&graph->fsrSrRequested()&&!graph->fsrSrEnabled()){opened=false;failure=FailedBackend::Sr;}
                        if(opened&&graph->fsr4SrRequested()&&!graph->fsr4SrEnabled()){opened=false;failure=FailedBackend::Sr;}
                    }
                if(stop_)return false;
                if(opened){
                    uint64_t afterBudget=0,afterUsage=0;
                    const auto newBytes=measuredBefore&&ctx.videoMemoryInfo(afterBudget,afterUsage)&&afterUsage>buildUsage?afterUsage-buildUsage:0;
                    graphBytes=adopted?graphBytes+newBytes:newBytes;
                    {std::lock_guard lock(mutex_);snapshot_.nrAutoStatus=nrAutoStatus;snapshot_.nrAutoActive=false;
                     snapshot_.nrAutoPercent=snapshot_.nrAutoWidth=snapshot_.nrAutoHeight=0;
                     snapshot_.smartSrActive=snapshot_.smartSrSettled=snapshot_.smartSrBlocked=false;snapshot_.smartSrWidth=snapshot_.smartSrHeight=0;}
                    return true;
                }
                if (graph->nrModelLabFailed() && !preserveWorkingNr && SUCCEEDED(ctx.device()->GetDeviceRemovedReason())) {
                    auto stock = selected.snapshot();
                    stock.nrModelLab.enabledModels = 0;
                    graph->shutdown();
                    selected = PlayerOptions::from(stock, selected.nodeOrder, &selected);
                    describeStages(stageRequest(selected), selected.snapshot(), desc);
                    if (!backendRecoveryWarning.empty()) backendRecoveryWarning += L"；";
                    backendRecoveryWarning += L"NR 模型权重未能应用，已使用原权重；详见诊断日志";
                    continue;
                }
                if(desc.nrAutoPoolLayer&&failure==FailedBackend::Nr&&SUCCEEDED(ctx.device()->GetDeviceRemovedReason())){
                    nrAutoPoolUnavailable=true;graph->shutdown();
                    veyra::log::warn("nr-auto","pool initialization unavailable; retrying the same NR settings at fixed 1080p");
                    continue;
                }
                // A live backend/multiplier switch must not turn a working FG
                // session into effects-off playback when the new provider fails.
                // FSR 4 ML that the provider does not offer switches to FSR 3.1
                // below rather than rolling the request back.
                const bool retryLow=failure==FailedBackend::Fg&&usesVfgMedium(selected.snapshot(),isImage)&&graph->vfgAdaMediumMemoryFault();
                if(retryLow)rememberVfg();
                if(preserveWorkingFg&&failure==FailedBackend::Fg&&!retryLow&&selected.settings.frameGenerationBackend!=FrameGenerationBackend::Fsr4)return false;
                if(preserveWorkingNr&&failure==FailedBackend::Nr)return false;
                auto reduced=selected.snapshot();
                // Requested multiplier above this GPU's capability: clamp to what
                // the runtime supports and say so, instead of dropping frame
                // generation entirely (the old behaviour users saw as "选了 4X
                // 之后补帧直接没了").
                bool clampedOverCapability=false;
                int capabilityGeneratedFrames=-1;
                if(failure==FailedBackend::Fg&&reduced.multiplier>1){
                    if(reduced.frameGenerationBackend==FrameGenerationBackend::Dlss)capabilityGeneratedFrames=graph->fgMultiFrameCountMax();
                    else if(reduced.frameGenerationBackend==FrameGenerationBackend::XeSS){
                        const auto xessState=gfx::XessMfgUnlock::snapshot();
                        if(xessState.applied)capabilityGeneratedFrames=int(xessState.maxInterpolations);
                    }
                    else if(fsrFrameGeneration(reduced.frameGenerationBackend)){
                        capabilityGeneratedFrames=1;
                    }
                    else if(reduced.frameGenerationBackend==FrameGenerationBackend::AmdFrc){
                        capabilityGeneratedFrames=1;
                    }
                    else if(reduced.frameGenerationBackend==FrameGenerationBackend::Rife){
                        capabilityGeneratedFrames=graph->rifeActive()?graph->fgMultiFrameCountMax():0;
                    }
                    else if(reduced.frameGenerationBackend==FrameGenerationBackend::AmdVfg||reduced.frameGenerationBackend==FrameGenerationBackend::Vfg){
                        capabilityGeneratedFrames=graph->fgCreated()?graph->fgMultiFrameCountMax():0;
                    }
                }
                if(capabilityGeneratedFrames>0&&int(reduced.multiplier)-1>capabilityGeneratedFrames){
                    const uint32_t clamped=uint32_t(capabilityGeneratedFrames+1);
                    veyra::log::warn("backend-recovery",std::format("requested multiplier {} exceeds capability maxGeneratedFrames={}; applying {}X with frame generation kept",reduced.multiplier,capabilityGeneratedFrames,clamped));
                    reduced.multiplier=clamped;
                    clampedOverCapability=true;
                    if(!backendRecoveryWarning.empty())backendRecoveryWarning+=L"；";
                    backendRecoveryWarning+=std::format(L"当前最多支持 {}X 帧生成，已按 {}X 应用",clamped,clamped);
                }
                if(FAILED(ctx.device()->GetDeviceRemovedReason()))return false;
                const bool keptHigh=selected.snapshot().vfgQuality==2;
                const bool cudaPoisonedBeforeShutdown=pipeline::VfgBackend::cudaProcessPoisoned();
                if(retryLow){
                    lowerVfg(reduced);
                    if(cudaPoisonedBeforeShutdown)reduced.multiplier=1;
                }
                else if(!clampedOverCapability&&!disableFailedBackend(reduced,failure))return false;
                    veyra::log::warn("backend-recovery",std::format("initialization failed component={} attempt={} revision={} -> nr={} sr={} multiplier={}; original SDK error above",unsigned(failure),attempt+1,reduced.revision,reduced.nr,reduced.sr,reduced.multiplier));
                    if((selected.settings.frameGenerationBackend==FrameGenerationBackend::Vfg||
                        selected.settings.frameGenerationBackend==FrameGenerationBackend::AmdVfg)&&
                       failure==FailedBackend::Fg&&ctx.adapter().vendorId!=0x10DE&&ctx.adapter().vendorId!=0x1002){
                        veyra::log::warn("backend-recovery",std::format(
                            "VFG init failed on non-NVIDIA/AMD adapter vendorId={} (0x{:04X}) deviceId=0x{:04X}; "
                            "on Optimus/hybrid laptops select the discrete NVIDIA or AMD GPU in Veyra Settings or Windows Graphics Settings",
                            ctx.adapter().vendorIdHex,ctx.adapter().vendorId,ctx.adapter().deviceId));
                    }
                    if(!backendRecoveryWarning.empty())backendRecoveryWarning+=L"；";
                    const uint32_t ngxResult=uint32_t(graph->failedNgxResult());
                    if(retryLow)backendRecoveryWarning+=vfgFaultWarningText(keptHigh,cudaPoisonedBeforeShutdown);
                    else if(selected.settings.frameGenerationBackend==FrameGenerationBackend::Anr&&failure==FailedBackend::Fg)
                        backendRecoveryWarning+=L"ANR 帧生成未能启用，已关闭补帧；请检查运行组件、驱动与工作尺寸（至少 640×360），详细原因见日志";
                    else if(selected.settings.frameGenerationBackend==FrameGenerationBackend::Vfg&&failure==FailedBackend::Fg)
                        backendRecoveryWarning+=ctx.adapter().vendorId==0x1002
                            ?std::wstring(L"VFG（性能优化版）未能启用（需要 DirectML / ONNX Runtime 与 nvVFXVideoFrameGeneration.dll 运行组件），已关闭补帧；原因见日志")
                            :cudaPoisonedBeforeShutdown
                                ?std::wstring(L"VFG 无法在当前进程启用，已关闭补帧")+vfgCudaPoisonSuffix
                                :std::wstring(L"VFG 未能启用（需要 RTX 30/40/50 或 AMD 显卡、VFG 运行组件和支持的输出格式），已关闭补帧；原因见日志");
                    else if(selected.settings.frameGenerationBackend==FrameGenerationBackend::AmdVfg&&failure==FailedBackend::Fg)
                        backendRecoveryWarning+=L"VFG（性能优化版）未能启用（需要 DirectML / ONNX Runtime 与 nvVFXVideoFrameGeneration.dll 运行组件），已关闭补帧；原因见日志";
                    else if(selected.settings.frameGenerationBackend==FrameGenerationBackend::AmdFrc&&failure==FailedBackend::Fg)
                        backendRecoveryWarning+=L"AMD FRC 未能启用（需要 AMD 显卡和驱动自带的 AMF 运行库），已关闭补帧；原因见日志";
                    else if(selected.settings.frameGenerationBackend==FrameGenerationBackend::Rife&&failure==FailedBackend::Fg)
                        backendRecoveryWarning+=L"RIFE 未能启用（需要 runtime/rife 运行组件和 SDR 输出），已关闭补帧；原因见日志";
                    else if(selected.settings.frameGenerationBackend==FrameGenerationBackend::Fsr4&&failure==FailedBackend::Fg)
                    {
                        backendRecoveryWarning+=L"FSR 4 ML 提供方不可用（需要支持的 RX 9000 和驱动），已改用 FSR 3.1；原因见日志";
                        veyra::log::warn("fsr-fg","FSR 4 ML unavailable on this adapter/driver; switching to FSR 3.1 at 2X");
                    }
                    else if(selected.settings.fsrSrVersion==FsrSrVersion::Fsr4&&reduced.fsrSrVersion==FsrSrVersion::Fsr31&&failure==FailedBackend::Sr)
                    {
                        backendRecoveryWarning+=L"FSR 4 ML 超分提供方不可用（需要支持的 RX 9000 和驱动），已改用 FSR 3.1；原因见日志";
                        veyra::log::warn("fsr-sr","FSR 4 ML SR unavailable on this adapter/driver; switching to FSR 3.1");
                    }
                    else if((selected.settings.videoSrQuality==kVideoSrFsr4||(selected.settings.dualSrEnabled&&selected.settings.dualSrQuality==kVideoSrFsr4))&&failure==FailedBackend::Sr)
                    {
                        backendRecoveryWarning+=L"FSR 4 ML 超分（Intel Arc）未能启用（需要 Intel Arc 显卡，并将 amdxcffx64.dll 放入 runtime_local/amd/fidelityfx），已关闭超分；原因见日志";
                        veyra::log::warn("fsr4-sr","Intel Arc FSR4 ML SR unavailable on this adapter/runtime; SR disabled");
                    }
                    else if((ngxResult&0xFFF00000u)==0xBAD00000u)
                        backendRecoveryWarning+=std::wstring(backendFailureName(failure))+L"："+ngxFailureHint(ngxResult)+std::format(L"（NGX 0x{:08X}，驱动 {}），已关闭依赖效果",ngxResult,ctx.adapter().driverVersion);
                    else if(!clampedOverCapability)
                        backendRecoveryWarning+=std::wstring(backendFailureName(failure))+L" 初始化失败，已关闭依赖效果；原因见诊断日志";
                    if(!graph->driverRequirementNotice().empty())backendRecoveryWarning+=L"；"+graph->driverRequirementNotice();
                    if(failure==FailedBackend::Fg&&(ngx::AmpereMfgUnlock::applied()||(ngx::DlssgTransfusion::applied()&&ngx::DlssgTransfusion::snapshot().target==ngx::DlssgTransfusion::Target::Ampere)))backendRecoveryWarning+=L"；RTX 30 系补帧解锁已应用，但当前驱动/运行库组合下运行时不开放补帧，可改用 AMD FSR 补帧";

                    if(!ring.drainQueue()||!ring.discardRecording())return false;
                    if(!presenter->prepareGraphChange())return false;
                    graph->shutdown();
                    if(pipeline::VfgBackend::cudaProcessPoisoned()&&
                       reduced.frameGenerationBackend==FrameGenerationBackend::Vfg&&
                       reduced.multiplier>1){
                        reduced.multiplier=1;
                        if(backendRecoveryWarning.find(vfgCudaPoisonSuffix)==std::wstring::npos)
                            backendRecoveryWarning+=vfgCudaPoisonSuffix;
                    }
                    selected=PlayerOptions::from(reduced,selected.nodeOrder,&selected);
                    describeStages(stageRequest(selected),selected.snapshot(),desc);
                }
                return false;
            };
            auto publishFrameGenerationCapabilities=[&]{
                // Read the active provider after every rebuild or rollback;
                // an initial effects-off graph has no DLSS capability yet.
                std::lock_guard lock(mutex_);
                fgMultiFrameMaxCap_=graph->fgMultiFrameCountMax();
                snapshot_.fgMultiFrameMax=fgMultiFrameMaxCap_;
                snapshot_.fgCapabilityKnown=fgMultiFrameMaxCap_>0;
                snapshot_.dlssgLiteState=graph->dlssgLiteState();
                snapshot_.vfgDmlActive=graph->amdVfgActive();
                const auto xessState=gfx::XessMfgUnlock::snapshot();
                // Unknown until the XeSS provider actually ran: a DLSS-only
                // session must not restrict the XeSS choices in the UI.
                snapshot_.xessIntelNative=ctx.adapter().vendorId==0x8086;
                if(snapshot_.xessIntelNative){
                    if(presenter->xessActive())xessMaxInterpolatedFramesCap_=int(presenter->xessMaxInterpolatedFrames());
                }else xessMaxInterpolatedFramesCap_=presenter->xessActive()?int(std::max(1u,xessState.maxInterpolations)):0;
                snapshot_.xessMaxInterpolatedFrames=xessMaxInterpolatedFramesCap_;
                // AMD FSR ceiling comes from the active graph provider; 0 keeps the
                // settings UI on its static 2X fallback until a session ran.
                fsrMaxGeneratedFramesCap_=graph->fsrEnabled()&&graph->fsrActive()?int((graph->fsrActive()?1u:0u)):0;
                snapshot_.fsrMaxGeneratedFrames=fsrMaxGeneratedFramesCap_;
                snapshot_.fsrProviderVersion=graph->fsrProviderVersion();
                snapshot_.fsrSrProviderVersion=graph->fsrSrProviderVersion();
                snapshot_.hudLockState=graph->hudLockState();
                snapshot_.dynamicHudState=graph->dynamicHudState();
                if(fgMultiFrameMaxCap_>0)veyra::log::info("settings",std::format("frame-generation capability: maxGeneratedFrames={} maxMultiplier={}",fgMultiFrameMaxCap_,fgMultiFrameMaxCap_+1));
                veyra::log::info("settings",std::format("xess capability: active={} maxInterpolatedFrames={} unlockApplied={} intelNative={}",presenter->xessActive(),xessMaxInterpolatedFramesCap_,!snapshot_.xessIntelNative&&xessState.applied,snapshot_.xessIntelNative));
                if(fsrMaxGeneratedFramesCap_>0)veyra::log::info("settings",std::format("fsr capability: generatedPerPresent={} => maxMultiplier={}",fsrMaxGeneratedFramesCap_,fsrMaxGeneratedFramesCap_+1));
            };
            const auto initialRequested=options.snapshot();
            // Only local screen/card capture opens with a provisional graph.
            // The source, audio and normal live scheduler are shared by both.
            bool captureStarting=(isScreen||physicalCapture)&&!RecentGraphCache::effectsOff(gd)&&
                ring.queue()->GetDesc().Type==D3D12_COMMAND_LIST_TYPE_DIRECT;
            int64_t rawFirstPresent=0,lastRawPresent=0;
            uint64_t firstEnhancedRevision=0;
            std::unique_ptr<CaptureGraphPreparation::Result> retiredCapturePreview;
            Clock::time_point retireCaptureAt;
            bool rawSurfaceRevealed=false;
            const auto capturePreflight=gd.compatibilityPreflight;
            struct StartupRequest {
                EnhancementSettings settings;
                std::optional<ChainRuntimeOrder> order;
                PlayerOptions selected;
                pipeline::EnhanceGraphDesc desc;
                bool deferredAmdObject=false;
            };
            std::optional<StartupRequest> startupRequest;
            std::optional<EnhancementSettings> startupFallback;
            struct CaptureSwitch {
                PlayerOptions previous;
                PlayerOptions raw;
                pipeline::EnhanceGraphDesc rawDesc;
                std::optional<EnhancementSettings> attempted;
            };
            std::optional<CaptureSwitch> captureSwitch;
            std::wstring startupWarning;
            constexpr auto startupFailedText=L"增强初始化失败，继续播放原画。详细原因见日志";
            unsigned startupFailures=0;
            const auto restoreCaptureSettings=[&](const EnhancementSettings& target){
                if(!captureSwitch||startupFallback)return false;
                auto previous=captureSwitch->previous.snapshot();
                previous.revision=target.revision;
                previous.audioSync=target.audioSync;previous.audioOffsetMs=target.audioOffsetMs;
                previous.captureAudio=target.captureAudio;previous.captureBuffer=target.captureBuffer;
                previous.captureFlipVertical=target.captureFlipVertical;
                startupFallback=previous;
                startupWarning=L"设置应用失败，已恢复上一套参数";
                return true;
            };
            const auto rawCaptureOptions=[](const PlayerOptions& active){
                const auto requested=active.snapshot();
                EnhancementSettings raw;
                raw.nr=raw.sr=false;raw.multiplier=1;
                raw.content=requested.content;raw.pacingRepair=requested.pacingRepair;
                raw.revision=requested.revision;raw.forceSdrPreview=requested.forceSdrPreview;
                raw.hdrOutputMode=requested.multiplier>1?HdrOutputMode::Hdr10:requested.hdrOutputMode;
                raw.captureCompatible=requested.captureCompatible;
                raw.captureAudio=requested.captureAudio;raw.captureBuffer=requested.captureBuffer;
                raw.captureFlipVertical=requested.captureFlipVertical;
                raw.audioSync=requested.audioSync;raw.audioOffsetMs=requested.audioOffsetMs;
                return PlayerOptions::from(raw,std::nullopt,&active);
            };
            const auto describeRawCapture=[&](const PlayerOptions& raw,pipeline::EnhanceGraphDesc& desc){
                describeStages(stageRequest(raw),raw.snapshot(),desc);
                desc.hdrOutput=raw.settings.useHdrPreview(desc.hdrInput,displayHdrActive());
                desc.compatibilityPreflight={};
            };
            bool previewInitialized=false;
            if(captureStarting){
                const bool finalHdr=gd.hdrOutput;
                const bool providerSwapChain=gd.enableFg&&gd.frameGenerationBackend==FrameGenerationBackend::XeSS;
                // The temporary graph has no core and must never close a core
                // that the background graph is creating on this device.
                graph=std::make_unique<pipeline::EnhanceGraph>(ctx,ring,nullptr);
                options=rawCaptureOptions(options);
                describeRawCapture(options,gd);
                if(providerSwapChain||gd.hdrOutput!=finalHdr)provisionalCaptureSurface=capturePreviewWindow.open(window);
                previewInitialized=graph->initialize(gd)&&openPreparedPresenter(options);
                std::lock_guard lock(mutex_);
                if(desired_.revision==options.settings.revision)desired_.revision=++nextRevision_;
                snapshot_.applying=true;
            }else previewInitialized=initializePreview(gd,options);
            if(stop_)break;
            publishFrameGenerationCapabilities();
            if(!previewInitialized){status(L"视频初始化失败，请查看对应组件的诊断日志",true);break;}
            if(!backendRecoveryWarning.empty()){
                std::lock_guard lock(mutex_);desired_.rejectVideoRequest(initialRequested,options.snapshot());snapshot_.desired=desired_;snapshot_.rejectedRevision=initialRequested.revision;snapshot_.backendWarning=backendRecoveryWarning;
            }
            if(!nvidiaAdapter&&nvidiaOnlyStagesRequested(options.nr,options.sr,options.fg,options.settings,amdNrAdapter)){
                veyra::log::warn("capability",std::format("non-NVIDIA adapter disabled requested features: nr={} sr={} fgBackend={} flowBackend={}",options.nr,options.sr,frameGenerationBackendName(options.settings.frameGenerationBackend),opticalFlowBackendName(options.settings.opticalFlowBackend)));
                status(L"当前非 NVIDIA 适配器：NR、NVIDIA 超分与 DLSS 已禁用；可使用 XeSS 预览和 AMD 光流",false);
            }
            if(gd.hdrInput)status(gd.hdrOutput?L"HDR输入 · HDR保留增强/显示":L"HDR输入 · SDR色调映射后增强/显示（1000nit参考峰值）",false);
            if(graph->xessEnabled()&&!presenter->xessActive())status(L"XeSS 未启用：运行时或设备不兼容；当前为普通呈现",false);
            {
                std::lock_guard lock(mutex_);
                if(!nvidiaAdapter&&nvidiaOnlyStagesRequested(options.nr,options.sr,options.fg,options.settings,amdNrAdapter))snapshot_.backendWarning=L"当前 GPU 不支持所选 NVIDIA 增强";
                if(graph->xessEnabled()&&!presenter->xessActive())snapshot_.backendWarning=L"XeSS 初始化失败；当前为普通呈现";
            }
            captureSource.setAudioSync(unsigned(options.settings.audioSync),options.settings.audioOffsetMs);
            captureSource.setAudioIngress(unsigned(options.settings.captureAudio));
            captureSource.setVerticalFlip(options.settings.captureFlipVertical);
            captureSource.setBufferMode(unsigned(options.settings.captureBuffer));
            if(physicalCapture){
                // Commit monitoring before the first PCM can reach the endpoint,
                // including deferred bitstream/vendor sessions.
                const float gain=muted_||!captureAudioMonitoring_?0.0f:volume_.load();
                const auto syncMode=unsigned(options.settings.audioSync);
                const int offset=options.settings.audioOffsetMs;
                const bool started=captureDriver->submit([gain,syncMode,offset](source::CaptureCardSource& capture){
                    capture.setAudioGain(gain);
                    capture.setAudioSync(syncMode,offset);
                    return capture.start();
                })&&awaitCaptureStart();
                if(stop_)break;
                if(!started){status(captureSource.errorMessage().empty()?L"无法启动采集，请查看诊断":captureSource.errorMessage(),true);break;}
            }
            {std::lock_guard lock(mutex_);snapshot_.duration=duration;snapshot_.nominalSourceFps=isImage?0:activeSource->info().averageFps;snapshot_.running=true;snapshot_.nrPreparing=graph->nrPreparing();snapshot_.transport=TransportState::Playing;snapshot_.image=isImage;snapshot_.capture=isCapture;snapshot_.applied=options.snapshot();snapshot_.desired=desired_;
             snapshot_.captureEnhancementLoading=captureStarting;}
            status(captureStarting?L"原画预览 · 正在准备增强":isImage?L"图片已增强，可保存PNG/JPEG":std::format(L"{} | 输入 {}×{} / 底图 {}×{} / NR {}×{} / 光流 {}×{} / FG与输出 {}×{} | {}",isRemote?L"PS5 串流":isMoonlight?L"PC 串流":isXbox?L"Xbox 串流":isCapture?L"实时采集":L"播放",width,height,gd.workWidth,gd.workHeight,gd.nrWidth,gd.nrHeight,graph->flowWidth(),graph->flowHeight(),gd.workWidth,gd.workHeight,gd.nrBeforeSr?L"低延迟 · NR先行后超分":gd.nrWidth<gd.workWidth?L"实时内部处理并回填":L"原生NR（性能成本较高）"));
            // Area frame generation gives out the picture eight pictures back: what is still
            // needed of the pictures inside it, how often the last one was sent again at the end
            // of the file, and the place to start over from after a change (seconds, -1 none).
            std::deque<pipeline::FramePacket> areaPackets;
            int areaTail=0;
            double areaRestart=-1;
            // What was on screen when a rebuild began that a newer request replaced: was area frame
            // generation running, and the place (ms).
            std::optional<std::pair<bool,double>> areaKept;
            // What to go back to when the first picture after a change fails.
            struct AreaPrevious{decltype(options.snapshot()) settings;decltype(options.nodeOrder) order;pipeline::EnhanceGraphDesc desc;};
            std::optional<AreaPrevious> areaPrevious;
            pipeline::AreaFgLoad areaLoad;
            // Up to twelve batches wait for their time. A pause ends with the batch being shown and leaves
            // the others in the queue: `out` is then the batch on screen and areaNewest the last one made.
            std::optional<pipeline::EnhanceGraph::FrameOutputs> areaNewest,areaShown;
            bool areaPausing=false;Clock::time_point areaResumedAt{};
            double areaOnScreenMs=-1;   // what is on screen since the last start; where a picture stays much longer than the others, its own time
            constexpr unsigned kAreaFew=4;          // batches that may be left out instead
            Clock::time_point areaChangedAt{};
            pipeline::EnhanceGraph::FrameOutputs out;bool reset=true,hasOutput=false,audioRebuffering=false,seekPreviewPending=false;
            bool initialRemoteFramePending=isStream;
            bool initialFileFramePending=!isImage&&!isCapture;
            uint64_t activeSeekId=0;
            // When the demuxer finished re-positioning; the gap to the first presented
            // frame is decode + first enhanced frame.
            Clock::time_point seekDemuxDone{};
            Clock::time_point seekStarted{};
            uint64_t seekDecoded=0;
            bool fileAwaitingVideo=true,fileAudioAlignPending=true,fileInputEnded=false;double lastFilePresentedMs=0,lastFilePresentLateness=0;
            TimingWindow presentEntryDeviation,presentReturnDeviation;
            // Network sources and files on a server share ONE connection between picture and sound:
            // the audio pipeline reads the same demux session instead of opening the address again.
            const auto demuxSession=isImage||isCapture?std::shared_ptr<media::DemuxSession>{}:source.sharedSession();
            // A DASH source (Bilibili/YouTube) has no audio in its video container: the audio
            // arrives as its own address, so that address wins over the shared video
            // session, which carries no audio stream at all. If DemuxSession::open() switched
            // to a same-tier fallback or refreshed its endpoint on initial 403, pick up its
            // synchronized audio endpoint here.
            bool separateAudio=!options.audioPath.empty();
            std::wstring activeAudioTarget=separateAudio?options.audioPath:path;
            std::wstring activeAudioHeaders=options.network.requestHeaders;
            std::wstring activeAudioUa=options.network.userAgent;
            uint64_t seenAudioRefreshVersion=0;
            if(demuxSession){
                const auto freshAtOpen=demuxSession->refreshedAudioEndpoint();
                if(freshAtOpen.version>0){
                    seenAudioRefreshVersion=freshAtOpen.version;
                    if(freshAtOpen.useSharedSession){
                        separateAudio=false;
                    }else if(!freshAtOpen.audioUrl.empty()){
                        separateAudio=true;
                        activeAudioTarget=freshAtOpen.audioUrl;
                        activeAudioHeaders=freshAtOpen.requestHeaders;
                        activeAudioUa=freshAtOpen.userAgent;
                    }
                }
            }
            // Opening the audio address runs FFmpeg's demuxer, which can throw. Without
            // this guard a failure there escapes into the engine's outer catch and ends
            // the whole session, which is exactly what "bad allocation" was reporting.
            bool audioOpened=false;
            try{
                if(parallelAudio.launched){
                    const bool sameEndpoint=separateAudio&&activeAudioTarget==parallelAudio.target&&
                        activeAudioHeaders==parallelAudio.headers&&activeAudioUa==parallelAudio.ua;
                    if(sameEndpoint){
                        audioOpened=!stop_&&parallelAudio.joinResult();
                    }else{
                        parallelAudio.abortAndJoin();
                        audioOpened=!stop_&&!isImage&&!isCapture&&((demuxSession&&!separateAudio)
                            ?audioPipe.open(demuxSession)
                            :audioPipe.open(activeAudioTarget,&stop_,activeAudioHeaders,activeAudioUa));
                    }
                }else{
                    // The DASH audio address needs the same Referer/UA the video one uses.
                    audioOpened=!isImage&&!isCapture&&((demuxSession&&!separateAudio)
                        ?audioPipe.open(demuxSession)
                        :audioPipe.open(activeAudioTarget,&stop_,activeAudioHeaders,activeAudioUa));
                }
                // If primary separate DASH audio failed (e.g., 403) while video succeeded, try any
                // distinct fallback audio endpoint before giving up on audio.
                if(!audioOpened&&!stop_&&separateAudio&&!options.network.fallbackEndpoints.empty()){
                    for(const auto& fb:options.network.fallbackEndpoints){
                        if(stop_)break;
                        if(fb.audioUrl.empty()||fb.audioUrl==activeAudioTarget)continue;
                        veyra::log::warn("audio",std::format("primary separate audio failed; trying fallback audio label={}",fb.label));
                        activeAudioTarget=fb.audioUrl;
                        activeAudioHeaders=fb.requestHeaders;
                        activeAudioUa=fb.userAgent;
                        if(audioPipe.open(activeAudioTarget,&stop_,activeAudioHeaders,activeAudioUa)){
                            audioOpened=true;
                            break;
                        }
                    }
                }
            }catch(const std::exception& e){
                veyra::log::error("audio",std::format("open failed: {} (separateAudio={} targetLen={})",
                                                      e.what(),separateAudio?1:0,activeAudioTarget.size()));
                audioOpened=false;
            }
            if(audioOpened){
                {std::lock_guard lock(mutex_);snapshot_.audioTracks=audioPipe.tracks();snapshot_.selectedAudioTrack=audioPipe.selectedTrack();}
                audioPipe.holdForVideo();audioPipe.startThread(&audio,true);audioStarted=true;
                std::lock_guard lock(mutex_);snapshot_.audioAvailable=true;
                veyra::log::info("audio",std::format("pipeline started separateAudio={} tracks={}",separateAudio?1:0,audioPipe.tracks().size()));
            }else if(demuxSession){
                demuxSession->selectAudioStream(-1);   // nobody reads audio: stop queueing it
                veyra::log::info("net-session","no audio pipeline for this source; audio packets are dropped");
            }
            auto holdFileAudio=[&]{if(audioStarted)audioPipe.holdForVideo();fileAwaitingVideo=true;fileInputEnded=false;};
            TimingWindow captureAges,scheduleWaits,processTimes,presentTimes,decodeTimes;
            // PR #415: GPU timings are logged every second; over a whole revision (up to
            // 1200 samples) their P95 hid the warm-up after a rebuild and later spikes. A
            // 2 s window shows what the last seconds did, with max and over-budget counts.
            constexpr auto gpuTimingAge=std::chrono::seconds(2);
            TimingWindow gpuReadyTimes{gpuTimingAge};
            auto gpuStageTimes=[&]<size_t... I>(std::index_sequence<I...>){
                return std::array<TimingWindow,sizeof...(I)>{((void)I,TimingWindow{gpuTimingAge})...};
            }(std::make_index_sequence<size_t(diagnostics::GpuStage::Count)>{});
            std::array<uint64_t,size_t(diagnostics::GpuStage::Count)> lastGpuSampleEnd{};
            auto nextTimingLog=Clock::now()+std::chrono::seconds(1);
            auto nextGpuClockPair=Clock::now();
            // Video memory watchdog. A field log (RTX 5060 Ti, 2026-10-01) grew +3 GB a minute while
            // fullscreen, kept it after leaving fullscreen, and every pass slowed down once usage
            // passed the budget (5 fps). Unreproduced here. On growth beyond max(2 GiB, budget/4)
            // with no settings change the log names every third-party module, and the loop
            // rebuilds first the presentation swapchain, then (if that released less than half)
            // the processing graph too, logging what each released: the swapchain step points
            // at the driver or an overlay hooked on it, the graph step at our own passes.
            uint64_t vramFloor=0,vramRevision=~0ull,vramRecoverBefore=0,vramRecoverGrowth=0;auto vramSettleUntil=Clock::now(),vramRecoverCheckAt=Clock::now();
            bool vramWarned=false;int vramRecoverStep=0,vramRecoverDone=0,vramRecoveries=0;
            bool vramFullscreenBlocked=false;unsigned vramGrowthSamples=0;
            bool vramProtectionEnabled=fullscreenMemoryProtection_.load();
            // VEYRA_TEST_VRAM_LEAK_MIB=n: hold on to n MiB more of video memory every second;
            // VEYRA_TEST_VRAM_LEAK_RELEASE=1 lets the swapchain rebuild free it (as a leak tied
            // to the swapchain would), otherwise nothing frees it.
            const uint64_t testLeakMiB=[]{wchar_t v[16]{};return GetEnvironmentVariableW(L"VEYRA_TEST_VRAM_LEAK_MIB",v,16)?uint64_t(_wtoi(v)):0ull;}();
            const uint64_t testLeakLimitMiB=[]{wchar_t v[16]{};return GetEnvironmentVariableW(L"VEYRA_TEST_VRAM_LEAK_LIMIT_MIB",v,16)?uint64_t(std::max(0,_wtoi(v))):0ull;}();
            const bool testLeakReleases=GetEnvironmentVariableW(L"VEYRA_TEST_VRAM_LEAK_RELEASE",nullptr,0)>0;
            const bool testLeakFullscreenOnly=GetEnvironmentVariableW(L"VEYRA_TEST_VRAM_LEAK_FULLSCREEN_ONLY",nullptr,0)>0;
            std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> testLeak;
            int vramCriticalStreak=0;
            Clock::time_point vramCriticalWarnAt{};
            auto watchVram=[&](uint64_t usage,uint64_t budget){
                (void)recentGraphCache.checkBudget();
                if(captureStarting||retiredCapturePreview||capturePreparation.pending())return;
                // Proactive >94% VRAM pressure guard: evict idle cached graphs before
                // WDDM starts paging active VFG/NR surfaces to system RAM (destroys 1% Low).
                if(budget>0&&usage*100>=budget*94){
                    if(++vramCriticalStreak>=5){
                        recentGraphCache.evict("vram-pressure-94pct");
                        const auto nowTp=Clock::now();
                        if(nowTp>=vramCriticalWarnAt){
                            vramCriticalWarnAt=nowTp+std::chrono::seconds(30);
                            veyra::log::warn("vram-watch",std::format("sustained high VRAM pressure usage={} MiB / budget={} MiB ({:.1f}%); evicted idle graph cache",
                                usage>>20,budget>>20,100.0*double(usage)/double(budget)));
                        }
                    }
                }else if(budget>0&&usage*100<budget*90){
                    vramCriticalStreak=0;
                }
                bool fullscreen=false;
                {std::lock_guard lock(mutex_);fullscreen=presentation_.fullscreen;}
                if(testLeakMiB&&(!testLeakLimitMiB||uint64_t(testLeak.size()+1)*testLeakMiB<=testLeakLimitMiB)&&(!testLeakFullscreenOnly||fullscreen)){
                    const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
                    D3D12_RESOURCE_DESC desc{};desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;desc.Width=testLeakMiB<<20;desc.Height=1;desc.DepthOrArraySize=1;desc.MipLevels=1;desc.SampleDesc.Count=1;desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
                    Microsoft::WRL::ComPtr<ID3D12Resource> r;
                    const auto hr=ctx.device()->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&r));
                    if(SUCCEEDED(hr))testLeak.push_back(r);
                    log::info("vram-test",std::format("allocationMiB={} heldMiB={} limitMiB={} hr=0x{:X}",testLeakMiB,uint64_t(testLeak.size())*testLeakMiB,testLeakLimitMiB,unsigned(hr)));
                }
                const bool protection=fullscreenMemoryProtection_.load();
                if(protection!=vramProtectionEnabled){
                    vramProtectionEnabled=protection;vramFullscreenBlocked=false;vramGrowthSamples=0;vramFloor=0;
                    vramSettleUntil=Clock::now()+std::chrono::seconds(10);
                }
                if(!usage)return;
                // Leaving fullscreen stopped further growth in both field logs. Preserve
                // the source/effects and avoid repeated failed graph rebuilds. This only
                // contains the observed trigger; it does not identify the allocation owner
                // or promise that already retained memory is returned.
                if(vramFullscreenBlocked)return;
                if(vramRecoverDone){
                    if(Clock::now()<vramRecoverCheckAt)return;
                    const int64_t released=(int64_t(vramRecoverBefore)-int64_t(usage))/(1<<20);
                    veyra::log::warn("vram-watch",std::format("{} rebuild released {} MiB of {} MiB growth (before {} MiB, now {} MiB)",
                        vramRecoverDone==1?"swapchain":"graph+swapchain",released,vramRecoverGrowth>>20,vramRecoverBefore>>20,usage>>20));
                    // The graph is rebuilt only with room for it: a rebuild that runs out of budget
                    // stops the session, which is worse than running slowly.
                    if(vramRecoverDone==1&&released<int64_t(vramRecoverGrowth>>21)){
                        if(budget&&usage<budget/100*85)vramRecoverStep=2;
                        else veyra::log::warn("vram-watch","graph rebuild skipped: too close to the budget to rebuild safely");
                    }
                    vramRecoverDone=0;vramFloor=0;vramSettleUntil=Clock::now()+std::chrono::seconds(5);
                    return;
                }
                if(vramRecoverStep)return;
                if(options.settings.revision!=vramRevision){vramRevision=options.settings.revision;vramFloor=0;vramGrowthSamples=0;vramSettleUntil=Clock::now()+std::chrono::seconds(10);}
                if(Clock::now()<vramSettleUntil)return;
                if(!vramFloor||usage<vramFloor)vramFloor=usage;
                const uint64_t growth=usage-vramFloor;
                const uint64_t fullscreenLimit=std::max<uint64_t>(512ull<<20,std::min<uint64_t>(2048ull<<20,budget/8));
                if(vramProtectionEnabled&&fullscreen&&growth>fullscreenLimit){
                    if(++vramGrowthSamples<3)return;
                    vramFullscreenBlocked=true;vramWarned=true;
                    const std::wstring injected=gfx::riskyInjections();
                    {
                        std::lock_guard lock(mutex_);
                        snapshot_.vramRunawayMiB=growth>>20;snapshot_.vramInjected=injected;snapshot_.vramFullscreenUnsafe=true;
                    }
                    veyra::log::warn("vram-watch",std::format("sustained fullscreen growth {} MiB (usage {} / budget {} MiB); requesting windowed playback, preserving source/effects; allocation owner unconfirmed; modules: {}",
                        growth>>20,usage>>20,budget>>20,gfx::thirdPartyModules()));
                    return;
                }
                vramGrowthSamples=0;
                const uint64_t limit=std::max<uint64_t>(2048ull<<20,budget/4);
                if(growth<=limit)return;
                // Module presence is diagnostic context, not proof of allocation ownership.
                // Evaluate a bounded recovery by the measured memory result, regardless of
                // whether NVIDIA's plug-in (also present in stable local runs) is loaded.
                const std::wstring injected=gfx::riskyInjections();
                if(!vramWarned){
                    vramWarned=true;
                    veyra::log::warn("vram-watch",std::format("video memory grew {} MiB with no settings change (now {} of {} MiB budget); third-party modules: {}",
                        growth>>20,usage>>20,budget>>20,gfx::thirdPartyModules()));
                    std::lock_guard lock(mutex_);snapshot_.vramRunawayMiB=growth>>20;snapshot_.vramInjected=injected;
                }else veyra::log::warn("vram-watch",std::format("video memory grew {} MiB again (now {} MiB)",growth>>20,usage>>20));
                if(vramRecoveries<3){++vramRecoveries;vramRecoverStep=1;vramRecoverGrowth=growth;}
                else{vramFloor=usage;}   // give up rebuilding; report again only on further growth
            };
            double playbackRate=1.0;
            auto anchor=Clock::now(),statsStart=anchor;double anchorMs=0;uint64_t frames=0,sourceFrames=0;bool wasPaused=false;double discardBefore=0;
            // Where area frame generation starts over from: the picture on screen. While playing several
            // batches wait behind it.
            const auto areaShownMs=[&]{
                if(hasOutput&&!paused_&&areaOnScreenMs>=0&&areaOnScreenMs<out.ptsMs)return areaOnScreenMs;
                if(!hasOutput)return seekPreviewPending?discardBefore:!areaPackets.empty()?areaPackets.front().pts.toDouble()*1000:cachedFrame?cachedPacket.pts.toDouble()*1000:-1;
                return !paused_&&lastFilePresentedMs<out.ptsMs&&lastFilePresentedMs>out.ptsMs-1000?lastFilePresentedMs:out.ptsMs;
            };
            // A time stamp that repeats or is a little early is no break in the film: starting over would
            // give up the pictures that wait.
            const auto areaSteady=[&](pipeline::FramePacket& next){
                if(!graph->areaFgActive()||graph->areaComparing()||reset||areaPackets.empty()||next.pts.isUnknown())return;
                const auto last=areaPackets.back().pts.to100ns(),step=next.pts.to100ns()-last;
                if(step>0||step<=-2500000)return;
                next.pts={last+10000,10000000};next.flags&=~static_cast<pipeline::FrameFlags>(pipeline::FrameFlagBits::Discontinuity);
            };
            // Pausing a file takes effect once the frames prepared before it are shown (see the
            // paused branch of the loop); captures and images stop at once.
            bool pauseSettled=false;
            const auto pauseReached=[&]{return paused_&&(isCapture||isImage||pauseSettled);};
            Clock::time_point captureRateStart{};
            uint64_t captureVideoBytes=0,captureAudioBytes=0,captureRateEpoch=0;
            double lastAudioClockMs=0;bool audioClockExhausted=false;auto audioTailAnchor=anchor;
            bool publishedAudioRecovery=false;HRESULT publishedAudioError=S_OK;uint64_t publishedAudioRecoveries=0;
            const bool injectFileEndpointLoss=GetEnvironmentVariableW(L"VEYRA_TEST_FILE_ENDPOINT_LOSS",nullptr,0)>0;
            bool fileEndpointLossInjected=false;
            auto publishAudioStatus=[&]{
                const bool recovering=audioPipe.endpointRecovering();const auto error=audioPipe.endpointError();const auto count=audioPipe.endpointRecoveries();
                {std::lock_guard lock(mutex_);snapshot_.audioRebuffering=audioPipe.waitingForVideo();snapshot_.audioVideoWaits=audioPipe.videoWaitCount();}
                if(recovering!=publishedAudioRecovery||error!=publishedAudioError||count!=publishedAudioRecoveries){
                    publishedAudioRecovery=recovering;publishedAudioError=error;publishedAudioRecoveries=count;
                    std::lock_guard lock(mutex_);snapshot_.audioInputChannels=audioPipe.pcmFormat().channels;snapshot_.audioOutputChannels=audio.outputFormat().channels;snapshot_.audioEndpointRecovering=recovering;snapshot_.audioEndpointError=error;snapshot_.audioEndpointRecoveries=count;
                }
            };
            PresentationScheduler liveTimeline;uint64_t submitted=0,expired=0;std::deque<int64_t> submissionTimes;
            DeadlineWait deadlineWait;
            // Live capture: the GPU fence of a submitted frame wakes this thread
            // directly. The 0.2 ms ready poll alone left a finished frame waiting
            // up to one timer slice (plus timer jitter) before its Present.
            struct EventHandle{HANDLE handle=CreateEventW(nullptr,FALSE,FALSE,nullptr);~EventHandle(){if(handle)CloseHandle(handle);}} gpuReadyEvent;
            // Realtime file preview scheduling (P2/P3): expired decoded
            // candidates lose their enhancement opportunity against the audio
            // master clock; FG admission predicts pair completion; XeSS-FG
            // generation is suppressed over stable intervals when sustained
            // late. Export/images/paused frames never enter these paths.
            uint64_t previewSkippedTotal=0,previewSkippedSinceSubmit=0,previewSkipRetained=0;int64_t nextPreviewSkipLog=0;
            // Media PTS of the last frame the graph actually processed. The
            // temporal stages care about the gap to that frame, not about how
            // many candidates were dropped on the way (see boundedSkip below).
            double lastProcessedPtsMs=std::numeric_limits<double>::quiet_NaN();
            bool previewSkipSinceProcess=false;
            // Cumulative provider-submission totals already fed to the frame
            // flow. The AMD provider reports presentation from its own thread,
            // so per-call deltas systematically miss updates that land just
            // after a submission; feeding the cumulative difference at the
            // next submission cannot lose them. Reset with the presenter.
            ProviderSubmissionCounter xessSubmissions;
            double playbackSpeedLastPts=0;Clock::time_point playbackSpeedLastWall{};
            CaptureHalfRate captureSampler;
            uint64_t halfRateRetainedExactReferenceSource=0,halfRateRetainedExactPicture=0;
            CapturePreviewClock capturePreviewClock;
            // Auto removal follows picture changes and keeps content timestamps.
            // Both half-rate variants sample before the graph and align to
            // first copies at 30 fps. Only the compatible variant waits for
            // a new picture when a scheduled sample repeats the last one.
            // VEYRA_TEST_CONTENT_DEDUP_LEGACY=1 restores the report-only content modes
            // for A/B runs.
            ContentDedup contentDedup;uint64_t dedupRevision=0;
            // A1 (2.2.3 plan): stills refresh on the content beat; =1 restores the
            // 2.2.0-2.2.3 refresh on every sample from the third (A/B only).
            contentDedup.setLegacyHold(GetEnvironmentVariableW(L"VEYRA_TEST_DEDUP_HOLD_PER_SAMPLE",nullptr,0)>0);
            // A2: =1 keeps off-beat small changes as their own frame generation pairs.
            const bool dedupKeepOverlays=GetEnvironmentVariableW(L"VEYRA_TEST_DEDUP_KEEP_OVERLAYS",nullptr,0)>0;
            // Frame pacing repair (FramePacingRepair.h, from PushFPS): even times for the kept
            // frames of a locked game whose frames the console shows unevenly.
            FramePacingRepair pacingRepair;int64_t pacingLastPts=0;bool pacingHaveLast=false;int64_t nextPacingLog=0;
            ContentDedup::Stats dedupLogged{};
            static const bool legacyCadence=GetEnvironmentVariableW(L"VEYRA_TEST_CONTENT_DEDUP_LEGACY",nullptr,0)>0;
            const auto dedupContent=[](ContentRate content){return content!=ContentRate::Transport&&!isCaptureHalfRate(content);};
            // CPU frames are compared here; capture-card frames arrive numbered by the callback.
            pipeline::PictureReference enginePictures{2};
            unsigned dedupRepeatMax8=0;uint64_t dedupRepeatMaxOver=0,dedupNewMinOver=UINT64_MAX;
            FrameLineageTracker lineageTracker;
            auto completedProcessing=[&](pipeline::FrameIdentity id){std::lock_guard lock(mutex_);if(snapshot_.applied.revision==id.settingsRevision)++snapshot_.processedCompleted;};
            auto host100ns=[](Clock::time_point time=Clock::now()){return std::chrono::duration_cast<std::chrono::nanoseconds>(time.time_since_epoch()).count()/100;};
            // Live ingress stays latest-frame; file preview keeps the audio clock
            // and may skip expired enhancement opportunities, never PCM.
            // Graph, query collection and presentation remain on this owner.
            graph->recordGpuTimings();presenter->recordGpuTimings();
            struct LiveStats {uint64_t submitted=0,expired=0;double waitMs=0,presentMs=0,readyMs=0,ageMs=0,fps=0,ageP95=0,waitP95=0,presentP95=0,readyP95=0;diagnostics::GpuSample blit;};
            LiveStats liveStats;std::deque<int64_t> liveSubmissions;
            // PR #415: 2 s like the GPU windows. Without an age limit these held ~20 s
            // (1200 samples), so one disturbance pinned the logged P95 for 20 s.
            TimingWindow liveAges{std::chrono::seconds(2)},liveWaits{std::chrono::seconds(2)};
            TimingWindow liveReady{std::chrono::seconds(2)};
            // GPU overload guard (2.2.4 redesign, GpuOverloadGuard.h): only runs under
            // Automatic fullscreen Realtime; manual Realtime is a hard user override.
            GpuOverloadGuard overloadGuard;
            // A confirmation from an earlier session must not carry over.
            AutoRealtimeGate autoRealtimeGate;
            const bool priorAutoPolicy=GetEnvironmentVariableW(L"VEYRA_TEST_P3_LEGACY",nullptr,0)!=0;
            gfx::setGpuPriorityAutoRealtime(false);
            OnExit autoRealtimeReset{[]{gfx::setGpuPriorityAutoRealtime(false);}};
            int64_t fgLastFull100ns=0,fgLastStep100ns=0,fgLastBudgetStep100ns=0,overloadGuardSteadyFrom=0,fgStepSince100ns=0;
            unsigned fgStepEffective=0,fgFullPairsStreak=0,fgStepPairsInStreak=0;bool fgStepFaster=false,fgStepMixed=false,fgStepAutoRegOnly=false,fgStepLogged=false;
            uint64_t overloadGuardRevision=UINT64_MAX,overloadGuardPresenterGen=UINT64_MAX;
            bool overloadGuardFullscreen=false;double overloadGuardIntervalMs=0;
            gfx::setGpuPriorityOverloadCap(gfx::GpuPriority::Realtime);
            OnExit releaseOverloadCap{[]{gfx::setGpuPriorityOverloadCap(gfx::GpuPriority::Realtime);}};
            OnExit releaseAreaFgCap{[]{gfx::setGpuPriorityAreaFgCap(false);}};
            TimingWindow livePresent{std::chrono::seconds(1)};
            TimingWindow livePresentGpu{std::chrono::seconds(1)};
            FgRecoveryBudget fgBudget;uint64_t fgBudgetRevision=options.settings.revision;
            // Decode-ahead, preblit and faster wakeups can feed more VFG work than
            // the GPU can sustain alongside the desktop. Keep the previous file
            // schedule during startup and while the measured full tier is over budget.
            bool fileGpuHeadroom=false;
            pipeline::Rational lastFileDuration=cachedPacket.duration;
            auto fileSchedulingHeadroom=[&](int64_t sourceInterval){
                if(!options.fg||options.settings.frameGenerationBackend!=FrameGenerationBackend::Vfg||graph->areaFgActive())return true;
                if(fileAwaitingVideo||options.settings.revision!=fgBudgetRevision)return false;
                const auto groupMs=fgBudget.predictedFull(host100ns());
                const auto intervalMs=double(sourceInterval)/10000.0/playbackRate;
                return groupMs&&*groupMs+livePresentGpu.p95()<=intervalMs*.985;
            };
            Clock::time_point settingsChangeAt{},coalesceChangeAt{},coalesceSince{}; // G1
            uint64_t coalesceRevision=0;bool coalesceLogged=false;
            // B4/B5 (2.2.3 plan): the full tier is judged on the fastest beat of the last
            // minute, and the FG phase allowance switches with hysteresis.
            RecentShortestInterval recentNominal;
            PhaseAllowanceHysteresis phaseHysteresis;
            CapturePairBudgetClock pairBudgetClock;
            // A beat faster than 3/4 of the current one (a minute of 60 fps menu in a 30 fps
            // game) is not this content's rate: ignore it (review P0, round 2).
            const auto fullTierInterval=[&](int64_t nominal){
                const auto fastest=recentNominal.shortest();
                return fastest>0&&nominal>0&&fastest*4>=nominal*3?std::min(nominal,fastest):nominal;
            };
            // File playback has no FgCostSettling: its first two full FG groups after a
            // reset are warm-up too (a cold 4K VFG High 3X group measured 74-80 ms against
            // ~39 ms steady and, taken as steady, kept even the 2X step-down out for 24 s).
            unsigned fileFgWarmGroups=0;
            const bool reducedGroups=GetEnvironmentVariableW(L"VEYRA_TEST_FG_NO_REDUCED",nullptr,0)==0;
            const bool vfgMeasuredReducedQueue=GetEnvironmentVariableW(L"VEYRA_TEST_VFG_FULL_REDUCED_QUEUE_COST",nullptr,0)==0;
            int64_t nextVfgQueueLog=0;
            VfgOverloadEstimate vfgOverload;
            const bool vfgRetainOverload=GetEnvironmentVariableW(L"VEYRA_TEST_VFG_NO_OVERLOAD_ESTIMATE",nullptr,0)==0;
            int64_t nextVfgOverloadLog=0;
            unsigned previewFgMultiplier=options.fgMultiplier;
            // Live output hint (DisplayFgBudget.h): a status-line suggestion only.
            // VEYRA_TEST_DISPLAY_HZ=<hz> replaces the measured refresh for it.
            DisplayFgBudgetGate displayFgGate;
            // Adaptive multiplier (AdaptiveFgMultiplier.h, from PushFPS): per-pair multiplier from
            // the measured content rate, the configured one being the ceiling.
            AdaptiveFgGate adaptiveFgGate;bool adaptiveFgWas=false;int64_t nextAdaptiveFgLog=0;
            static const double displayFgTestHz=[]{wchar_t v[16]{};return GetEnvironmentVariableW(L"VEYRA_TEST_DISPLAY_HZ",v,16)?std::clamp(_wtof(v),0.0,1000.0):0.0;}();
            // Live graph FG presents on a smoothed anchor (LiveArrivalSmoother).
            // VEYRA_TEST_LEGACY_LIVE_PACING=1 restores the callback anchor, the
            // 2 ms capacity wait and the lone VFG probe for A/B runs.
            static const bool legacyLivePacing=GetEnvironmentVariableW(L"VEYRA_TEST_LEGACY_LIVE_PACING",nullptr,0)>0;
            // A/B: the capacity wait before it followed the measured callback jitter.
            static const bool fixedCapacityWait=GetEnvironmentVariableW(L"VEYRA_TEST_FIXED_CAPACITY_WAIT",nullptr,0)>0;
            LiveArrivalSmoother liveArrival;int64_t liveGeneratedGrace=kLiveGeneratedGrace100ns,nextLiveAnchorLog=0;
            LiveCapturePacer capturePacer;
            bool capturePacerActive=false;
            FgCostSettling vfgCostSettling;
            double vfgChosenFgMs=0,vfgFastFgMs=0,vfgMixedFgMs=0;uint64_t vfgFastPairs=0,vfgFastBudgetPairs=0,vfgMixedBudgetPairs=0,vfgChosenPairs=0;int64_t vfgChosenAt=0,nextVfgFastLog=0;
            // Why each capture FG pair ran or not (2.2.3 performance plan M2), session totals,
            // logged once a second as [fg-reasons]. Short = the pair spans < 3/4 of the nominal
            // content period (a held repeat or an off-beat sample paired with a new picture).
            enum FgReason : unsigned { FgAdmitted, FgWarmup, FgFaster, FgReduced, FgSettling, FgCooling, FgUnsustainable, FgLateShort, FgLate, FgDryRun, FgReasonCount };
            const bool legacyRejectionHold=GetEnvironmentVariableW(L"VEYRA_TEST_LEGACY_REJECTION_HOLD",nullptr,0)>0;
            // B8: =1 restores the 2.2.3 overhaul's late generated frames (shown until 2.5 ms before the next).
            const bool legacyLateGenerated=GetEnvironmentVariableW(L"VEYRA_TEST_LEGACY_LATE_GENERATED",nullptr,0)>0;
            std::array<uint64_t,FgReasonCount> fgReasons{};uint64_t fgShortPairs=0,fgSeeded=0,fgCostResets=0,fgAnchorResets=0,fgBudgetExtent=0;int64_t nextFgReasonLog=0;
            uint64_t generatedDropDeadline=0,generatedDropCapacity=0,generatedDropCap=0;
            LivePairLatency pairLatency;
            LiveContentLagReserve contentLagReserve;
            int64_t lastContentLagReserve100ns=0;
            int64_t vblankNudge100ns=0;
            // Last capture pair's phase interval, for the early-ingest gate below.
            int64_t lastNominalPhaseInterval100ns=0;
            int64_t fullTierCooldownUntil=0;
            // Full-tier probe backoff (P0-2 / #496): 8 -> 16 -> 32 s, then bounded 60 s
            // periodic re-probing (never permanently deadlocked when NR/SR is off so
            // baseCooled() cannot trigger). Require 3 consecutive step-downs before entering
            // cooldown, 3 consecutive >1% over-budget frames to fail a probe, and 5 s within
            // budget to clear backoff.
            unsigned fullTierBackoffShift=0,fullTierStepDownStreak=0,fullTierProbeOverStreak=0;
            int64_t fullTierProbeCleanSince=0;
            bool fullTierProbeActive=false,fullTierProbeDisabled=false;
            unsigned fullTierProbeConsecutiveFailures=0;
            double fullTierDisabledAtNomMs=0.0;
            auto clearFullTierBackoff=[&]{fullTierCooldownUntil=0;fullTierBackoffShift=0;fullTierStepDownStreak=0;fullTierProbeOverStreak=0;fullTierProbeCleanSince=0;fullTierProbeActive=false;fullTierProbeDisabled=false;fullTierProbeConsecutiveFailures=0;fullTierDisabledAtNomMs=0.0;};
            unsigned lastPreviewFgMultiplier=options.fgMultiplier;
            const bool legacyAutoCaptureTiming=GetEnvironmentVariableW(L"VEYRA_TEST_LEGACY_AUTO_CAPTURE_TIMING",nullptr,0)>0;
            // Capture-card FG pairs: automatic deadline margin (0-1 ms) on top of the phase.
            LiveDeadlineMargin deadlineMargin;
            // Fixed-refresh presentation lock (DisplayLockedPacing.h): live FG frames in Automatic
            // display sync go out as soon as the refresh before theirs begins, each in its own refresh.
            // VEYRA_TEST_NO_DISPLAY_LOCK=1 disables it for clean A/B benchmarking.
            const bool isLiveStream=isCapture&&!isImage;
            DisplayLockedPacing displayLock;
            LockEarlyAllowance displayLockAllowance;
            struct DisplayLockStats{uint64_t frames=0,held=0,repeat=0,behind=0,tooLate=0,dropped=0,missed=0;double advanceMs=0;uint64_t epoch=0,revision=0;unsigned batchCount=0;} displayLockStats;
            bool displayLockActive=false;
            double displayLockRefreshHz=0.0;
            bool displayLockLastDedup=false,displayLockLastHalfRate=false;
            int64_t displayLockLastNominal=0,nextDisplayLockLog=0;
            static const bool displayLockDisabled=GetEnvironmentVariableW(L"VEYRA_TEST_NO_DISPLAY_LOCK",nullptr,0)>0;
            const auto sliceGuard=CudaSliceGuard::fromEnvironment();
            uint64_t sliceHoldCount=0,slicePrepareSkips=0;
            int64_t nextSliceLog=0;
            uint64_t fgSmoothPromoted3x=0,fgSmoothFallback2x=0;
            int64_t nextFgSmoothLog=0;
            auto setDisplayLockActive=[&](bool active){
                if(displayLockActive!=active){
                    displayLockActive=active;
                    if(presenter)presenter->setEarlyReleaseActive(active);
                    std::lock_guard lock(mutex_);
                    snapshot_.displayLockActive=active;
                }
            };
            auto resetDisplayLock=[&]{
                displayLock.reset();
                displayLockAllowance.reset();
                setDisplayLockActive(false);
            };
            // Capture-card FG pairs rejected for a second: real frames without the FG phase.
            LiveFgRejectionHold fgRejectionHold;uint64_t fgHeldPairs=0,fgHeldProbes=0;
            // VEYRA_TEST_ADAPTIVE_SCREEN_PHASE=1 and VEYRA_TEST_ARRIVAL_JITTER_MS=<sd> give
            // window capture what a USB card has: this phase and a late callback.
            const bool adaptiveCapturePhase=(physicalCapture||testReplayAsCard||(isScreen&&GetEnvironmentVariableW(L"VEYRA_TEST_ADAPTIVE_SCREEN_PHASE",nullptr,0)>0))&&GetEnvironmentVariableW(L"VEYRA_TEST_LEGACY_CAPTURE_PHASE",nullptr,0)==0;
            static const double testArrivalJitterMs=[]{wchar_t v[16]{};return GetEnvironmentVariableW(L"VEYRA_TEST_ARRIVAL_JITTER_MS",v,16)?std::clamp(_wtof(v),0.0,10.0):0.0;}();
            uint32_t testArrivalSeed=7;int64_t testCardStart=0,testCardFirstSample=0;
            const unsigned testReplayDropEvery=[]{wchar_t value[16]{};return GetEnvironmentVariableW(L"VEYRA_TEST_REPLAY_DROP_EVERY",value,16)?unsigned(std::clamp(_wtoi(value),0,120)):0u;}();
            bool testReplayDropPending=false;
            int64_t nextFgAdmissionLog=0,nextFgRejectionLog=0;
            uint64_t fgAdmittedPairs=0,fgRejectedPairs=0,fgReducedPairs=0;int64_t nextFgReducedLog=0;
            std::atomic<uint64_t> historyResets=0,presentationDrains=0,presentationCompletedReal=0,presentationSkippedGenerated=0,presentationCancelledJobs=0;
            std::atomic<uint64_t> presentationGeneration{0};
            std::unique_ptr<LiveGpuScheduler> liveScheduler;
            struct CompletionWatch {
                uint64_t reflexFrame=0;
                int64_t captureArrival=0;
                int64_t phaseAnchor=0, phaseReserve=0, nominalInterval=0;
                bool stretchedPair=false;
                bool smoothPromoted3x=false;
                // B1: FG was skipped for a reason other than its cost (a short pair, or
                // a dry run while LiveFgRejectionHold holds): no failed probe.
                bool fgSkipExcused=false;
                uint64_t presentationGeneration=0;
                pipeline::EnhanceGraph::FrameOutputs output;
                std::shared_ptr<FrameFlowWindow> flow;
                Clock::time_point processStart;
                int64_t predictedGpuStart100ns=0;
                std::optional<double> gpuExecutionMs,fgExecutionMs,firstFgExecutionMs;
                std::optional<double> srExecutionMs;
                Clock::time_point submittedAt{};
                bool real=false;
                // B1: presented before the GPU finished; the completion poll
                // records the GPU-ready time (from jobStart) instead of the job.
                bool presentedBeforeReady=false;
                Clock::time_point jobStart{};
                std::atomic<bool> ready=false;
                Clock::time_point readyObserved{};
                std::array<int64_t,pipeline::FrameBatch::Capacity> frameReadyObserved{};
            };
            int64_t nextFgDeadlineLog=0;
            std::vector<std::shared_ptr<CompletionWatch>> pendingCompletions;
            constexpr unsigned kDeblurHeadroomFrames=8;
            constexpr unsigned kDeblurOverBudgetFrames=4;
            constexpr auto gpuCompletionTimeout=std::chrono::seconds(3);
            bool gpuCompletionStalled=false;
            uint64_t gpuCompletionRequestedFence=0;
            uint64_t deblurTimingRevision=0;
            unsigned deblurHeadroomFrames=0,deblurOverBudgetFrames=0;
            Clock::time_point deblurTimingAt{};
            std::shared_ptr<FrameFlowWindow> frameFlow;
            // Re-read at every use: 性能诊断 can start or stop mid-session. With
            // nothing recording this is a relaxed atomic load.
            struct LiveTraceFlag{explicit operator bool()const noexcept{return diagnostics::privateFrameTraceActive();}};
            const LiveTraceFlag privateTrace{};
            const bool traceSubframes=GetEnvironmentVariableW(L"VEYRA_TEST_TRACE_SUBFRAMES",nullptr,0)>0;
            pipeline::ResetReason pendingResetCause=pipeline::ResetReason::Open;
            auto traceFrame=[&](diagnostics::TraceKind kind,pipeline::FrameIdentity identity,uint64_t batch,
                uint64_t fence,int64_t pts,uint32_t detail,uint32_t count,double ms){
                Logger::instance().recordFrame({host100ns(),runSessionId,identity,batch,fence,pts,kind,detail,count,ms});
            };
            auto traceCpu=[&](const char* stage,const pipeline::FrameBatch& batch,int64_t host,double ms,
                              const pipeline::BatchFrame* item=nullptr){
                if(!privateTrace||!diagnostics::privateFrameTraceActive())return;
                diagnostics::FrameTraceEvent event{host,runSessionId,batch.identity,batch.batchId,0,
                    item?item->pts100ns:batch.b100ns,diagnostics::TraceKind::Cpu,item?item->subframe:0u,1,ms};
                event.frameKind=item?frameTraceKind(item->kind):"real";event.stage=stage;
                diagnostics::recordPrivateFrame(event);
            };
            auto traceSourceSkip=[&](const pipeline::FramePacket& packet,const char* reason,uint64_t revision){
                if(!privateTrace||!diagnostics::privateFrameTraceActive())return;
                diagnostics::FrameTraceEvent event{host100ns(),runSessionId,{0,revision,packet.sequence},0,0,
                    packet.pts.isUnknown()?0:packet.pts.to100ns(),diagnostics::TraceKind::SourceSkipped,packet.flags,1,0};
                event.frameKind="real";event.stage=reason;event.arrivalHost=packet.arrivalHost100ns;
                event.decodedHost=packet.decodedHost100ns;
                diagnostics::recordPrivateFrame(event);
            };
            auto traceSubframe=[&](diagnostics::TraceKind kind,const pipeline::FrameBatch& batch,
                                   const pipeline::BatchFrame& item,int64_t host,uint32_t count,double ms,
                                   const char* stage,bool legacy){
                const bool recordLegacy=legacy&&traceSubframes;
                if(!recordLegacy&&(!privateTrace||!diagnostics::privateFrameTraceActive()))return;
                diagnostics::FrameTraceEvent event{host,runSessionId,item.identity,batch.batchId,
                    item.lease?item.lease->readyFence:0,item.pts100ns,kind,item.subframe,count,ms};
                event.frameKind=frameTraceKind(item.kind);event.stage=stage;
                if(kind==diagnostics::TraceKind::FrameReady)event.readyHost=host;
                if(recordLegacy)Logger::instance().recordFrame(event);
                else diagnostics::recordPrivateFrame(event);
            };
            auto observeFrameReady=[&](CompletionWatch& watch,unsigned index){
                const auto& batch=watch.output.batch;const auto& item=batch.frames[index];
                auto& observed=watch.frameReadyObserved[index];
                if(observed||!item.lease||!item.lease->ready())return;
                observed=host100ns();
                if(traceSubframes||privateTrace)
                    traceSubframe(diagnostics::TraceKind::FrameReady,batch,item,observed,1,
                                  double(observed-host100ns(watch.processStart))/10000,"",true);
            };
            std::optional<diagnostics::FrameFlowMetrics::ResetRecord> resetRecord;
            std::optional<diagnostics::FrameFlowMetrics::ResetRecord> lastResetRecord;
            bool rollbackWarmupPending=false;
            Clock::time_point resetStart{},resetStageStart{};
            auto markResetStage=[&](diagnostics::ResetStage stage){
                if(!resetRecord)return;
                const auto now=Clock::now();
                resetRecord->stageMs[size_t(stage)]=std::chrono::duration<double,std::milli>(now-resetStageStart).count();
                resetStageStart=now;
                if(frameFlow)frameFlow->resetLifecycle(*resetRecord);
            };
            auto finishReset=[&](diagnostics::ResetOutcome outcome){
                if(!resetRecord)return;
                resetRecord->outcome=outcome;resetRecord->totalMs=elapsedMs(resetStart);
                lastResetRecord=resetRecord;
                if(outcome==diagnostics::ResetOutcome::RolledBack)rollbackWarmupPending=true;
                if(frameFlow)frameFlow->resetLifecycle(*resetRecord);
                const auto& r=*resetRecord;const auto ms=[&](diagnostics::ResetStage s){return r.stageMs[size_t(s)].value_or(-1.0);};
                traceFrame(diagnostics::TraceKind::Reset,{r.epoch,r.settingsRevision,r.sourceFrameId},0,0,0,r.reason,unsigned(outcome),*r.totalMs);
                veyra::log::info("reset-lifecycle",std::format("session={} revision={} epoch={} source={} reason={} outcome={} drainMs={:.3f} destroyMs={:.3f} createMs={:.3f} warmupSubmitMs={:.3f} firstValidObserveMs={:.3f} totalMs={:.3f} (CPU observed; -1=not measured)",r.sessionId,r.settingsRevision,r.epoch,r.sourceFrameId,unsigned(r.reason),unsigned(r.outcome),ms(diagnostics::ResetStage::Drain),ms(diagnostics::ResetStage::Destroy),ms(diagnostics::ResetStage::Create),ms(diagnostics::ResetStage::Warmup),ms(diagnostics::ResetStage::FirstValid),*r.totalMs));
                resetRecord.reset();
            };
            auto completeReset=[&](pipeline::FrameIdentity identity){
                if(!resetRecord||resetRecord->settingsRevision!=identity.settingsRevision||resetRecord->epoch!=identity.epoch||resetRecord->sourceFrameId!=identity.sourceFrameId)return;
                markResetStage(diagnostics::ResetStage::FirstValid);
                finishReset(diagnostics::ResetOutcome::Completed);
            };
            OnExit resetExit{[&]{finishReset(stop_?diagnostics::ResetOutcome::Cancelled:diagnostics::ResetOutcome::Failed);
                // The recording ends with the session; its file is finished in the background.
                recorder_->sessionEnded(stop_?L"播放已停止，录制已保存":L"播放已结束，录制已保存");
                replay_->sessionEnded({});virtualCamera_->sessionEnded();screenText_->sessionEnded();}};
            auto collectTimings=[&]{
                auto record=[&](const diagnostics::GpuFrameTiming& sample){
                    const auto& fgCost=sample.gpu[size_t(diagnostics::GpuStage::FgBatch)];
                    const auto& srCost=sample.gpu[size_t(diagnostics::GpuStage::Sr)];
                    for(auto& watch:pendingCompletions){
                        const auto& id=watch->output.batch.identity;
                        if(id.epoch==sample.identity.epoch&&id.settingsRevision==sample.identity.settingsRevision&&id.sourceFrameId==sample.identity.sourceFrameId){
                            if(const auto span=diagnostics::graphExecutionSpanMs(sample))watch->gpuExecutionMs=span;
                            if(fgCost.state==diagnostics::SampleState::Measured)watch->fgExecutionMs=fgCost.milliseconds;
                            if(srCost.state==diagnostics::SampleState::Measured)watch->srExecutionMs=srCost.milliseconds;
                            const auto& first=sample.gpu[size_t(diagnostics::GpuStage::Fg1)];
                            if(first.state==diagnostics::SampleState::Measured)watch->firstFgExecutionMs=first.milliseconds;
                        }
                    }
                    const auto& blit=sample.gpu[size_t(diagnostics::GpuStage::Blit)];
                    if(sample.identity.settingsRevision==fgBudgetRevision&&blit.state==diagnostics::SampleState::Measured&&blit.milliseconds)livePresentGpu.add(*blit.milliseconds);
                    if(frameFlow)frameFlow->gpuFrame(sample,host100ns());
                    const bool recordGpu=privateTrace&&diagnostics::privateFrameTraceActive();
                    const auto observedHost=recordGpu?host100ns():0;
                    for(size_t i=0;i<sample.gpu.size();++i){const auto& gpu=sample.gpu[i];
                        if(gpu.state==diagnostics::SampleState::Measured&&gpu.milliseconds){
                            diagnostics::FrameTraceEvent event{recordGpu?observedHost:host100ns(),runSessionId,sample.identity,
                                0,0,0,diagnostics::TraceKind::Gpu,unsigned(i),1,*gpu.milliseconds};
                            if(recordGpu){
                                event.stage=gpuTraceStageNames[i];event.gpuBegin=gpu.begin;
                                event.gpuEnd=gpu.end;event.gpuFrequency=gpu.frequency;
                            }
                            Logger::instance().recordFrame(event);
                            if(*gpu.milliseconds>=80.0)veyra::log::info("gpu-stage-stall",std::format("source={} epoch={} revision={} stage={} gpuMs={:.3f}",sample.identity.sourceFrameId,sample.identity.epoch,sample.identity.settingsRevision,i,*gpu.milliseconds));
                        }else if(recordGpu&&gpu.state==diagnostics::SampleState::Unavailable){
                            diagnostics::FrameTraceEvent event{observedHost,runSessionId,sample.identity,
                                0,0,0,diagnostics::TraceKind::GpuUnavailable,unsigned(i),0,0};
                            event.stage=gpuTraceStageNames[i];event.gpuBegin=gpu.begin;
                            event.gpuEnd=gpu.end;event.gpuFrequency=gpu.frequency;
                            diagnostics::recordPrivateFrame(event);
                        }
                    }
                };
                // The graph object is replaced on rebuilds (core reuse, recent-graph
                // cache, prewarm adoption). Re-arm recording on whichever graph is
                // current; arming only the first one left every later graph
                // unmeasured ("未测量" after any effect change, 2026-10-05).
                graph->recordGpuTimings();
                for(const auto& sample:graph->takeGpuTimings())record(sample);
                for(const auto& sample:presenter->takeGpuTimings(ctx.fence()))record(sample);
            };
            // Shared with the presenter: resolve each batch on this single
            // object so SDK status and generated counts are consumed once.
            auto pollCompletions=[&]{
                diagnostics::CpuStallTrace trace("completion-stall");
                collectTimings();
                for(auto it=pendingCompletions.begin();it!=pendingCompletions.end();){
                    auto& watch=**it;auto& batch=watch.output;
                    for(unsigned i=0;i<batch.batch.count;++i)observeFrameReady(watch,i);
                    if(!graph->resolveGeneration(batch)){++it;continue;}
                    // The GPU may finish between the first poll and resolve.
                    // Collect its timestamps before removing this watch.
                    if(!watch.gpuExecutionMs)collectTimings();
                    unsigned valid=0,invalid=0,failed=0;
                    for(unsigned i=0;i<batch.batch.count;++i)if(batch.batch.frames[i].kind==pipeline::FrameKind::Generated){
                        if(batch.batch.frames[i].validity==pipeline::GenerationValidity::Valid)++valid;else ++invalid;
                        failed+=batch.batch.frames[i].validity==pipeline::GenerationValidity::Failed;
                    }
                    watch.flow->ready(batch.batch.batchId,watch.real,valid,invalid,host100ns());
                    traceFrame(diagnostics::TraceKind::Ready,batch.batch.identity,batch.batch.batchId,std::max(batch.videoFenceValue,batch.genFenceValue),batch.batch.b100ns,invalid,valid,elapsedMs(watch.processStart));
                    if(watch.real)completedProcessing(batch.batch.identity);
                    // A reduced (2X) group must not lower the full-group FG
                    // cost estimate, but its base cost is a normal sample -
                    // see FgRecoveryBudget::complete. A history reset, an FG
                    // recovery and a live VFG pair settling after a long skip
                    // (FgCostSettling) are warmup samples.
                    const bool currentCost=batch.batch.identity.settingsRevision==fgBudgetRevision&&
                        watch.presentationGeneration==presentationGeneration.load();
                    const auto vfgHeldUntil=vfgCostSettling.holdUntil();
                    const bool costSettling=currentCost&&isCapture&&!legacyLivePacing&&options.fg&&
                        !presentSinkFrameGeneration(options.settings.frameGenerationBackend)&&
                        vfgCostSettling.observe(batch.fgCandidates>0&&batch.fgEvaluated==0,
                            batch.fgEvaluated>0&&!batch.fgReduced&&!batch.fgFast&&!batch.fgMixedFallback&&!batch.historyReset&&!batch.fgRecovery,host100ns(),!watch.fgSkipExcused,batch.fgReduced);
                    bool fileWarmup=false;
                    if(currentCost&&!isCapture&&options.fg&&!presentSinkFrameGeneration(options.settings.frameGenerationBackend)&&
                       batch.fgEvaluated>0&&!batch.fgReduced&&!batch.fgFast&&!batch.fgMixedFallback&&!batch.historyReset&&!batch.fgRecovery&&fileFgWarmGroups<2){
                        fileWarmup=true;++fileFgWarmGroups;
                    }
                    // Each model's own time. The steady time is the low envelope: an
                    // evaluation after skips can cost 1.7x (see FgCostSettling).
                    if(currentCost&&watch.fgExecutionMs&&batch.fgEvaluated>0&&!batch.fgReduced&&!batch.historyReset&&!batch.fgRecovery&&!costSettling&&!fileWarmup&&!watch.smoothPromoted3x){
                        auto& cost=batch.fgMixedFallback?vfgMixedFgMs:(batch.fgFast?vfgFastFgMs:vfgChosenFgMs);const double ms=*watch.fgExecutionMs;
                        cost=cost>0&&ms>=cost?cost+.1*(ms-cost):ms;
                        if(!batch.fgFast&&!batch.fgMixedFallback){vfgChosenAt=host100ns();++vfgChosenPairs;}
                    }
                    if(vfgCostSettling.holdUntil()!=vfgHeldUntil)veyra::log::info("fg-probe",std::format("backend={} revision={} retryInMs={} (FG probe stayed over budget; backoff 2/4/8 s)",frameGenerationBackendName(options.settings.frameGenerationBackend),options.settings.revision,(vfgCostSettling.holdUntil()-host100ns())/10000));
                    if(currentCost){
                        const auto completedAt=host100ns();
                        if(ctx.adapter().isNvidia&&!isImage&&gd.enableSr&&watch.real){
                            constexpr auto medium=videoSrQualityFor(VideoSrFamily::Deblur,2);
                            constexpr auto ultra=videoSrQualityFor(VideoSrFamily::Deblur,4);
                            const bool atUltra=gd.finalSrQuality()==ultra||gd.firstSrRuns(ultra);
                            const bool atMedium=gd.finalSrQuality()==medium||gd.firstSrRuns(medium);
                            const auto now=Clock::now();
                            if(deblurTimingRevision!=options.settings.revision||now-deblurTimingAt>std::chrono::milliseconds(500)){
                                deblurTimingRevision=options.settings.revision;
                                deblurHeadroomFrames=deblurOverBudgetFrames=0;
                            }
                            deblurTimingAt=now;
                            const double intervalMs=double(watch.nominalInterval)/10000.0;
                            const double groupMs=watch.gpuExecutionMs.value_or(0)+livePresentGpu.p95();
                            const double srMs=watch.srExecutionMs.value_or(0);
                            const bool measured=(atUltra||atMedium)&&intervalMs>0&&srMs>0&&watch.gpuExecutionMs&&groupMs>=srMs&&!batch.historyReset;
                            const bool fullGroup=!options.fg||(batch.fgEvaluated>0&&!batch.fgReduced&&!batch.fgFast&&!batch.fgMixedFallback&&!batch.fgRecovery&&!watch.smoothPromoted3x);
                            // 4K measurements showed roughly 3–4x the medium SR cost. Plan for 5x,
                            // plus the measured rest of the graph and 20% scheduling headroom.
                            if(!watch.smoothPromoted3x){
                                deblurHeadroomFrames=measured&&fullGroup&&previewDeblurFitsBudget(groupMs,srMs,intervalMs,atUltra)?
                                    std::min(deblurHeadroomFrames+1,kDeblurHeadroomFrames):0;
                                deblurOverBudgetFrames=measured&&atUltra&&groupMs>intervalMs*.95?
                                    std::min(deblurOverBudgetFrames+1,kDeblurOverBudgetFrames):0;
                            }
                            if(deblurOverBudgetFrames==kDeblurOverBudgetFrames){
                                auto safe=options.snapshot();
                                if(applyPreviewDeblurFallback(stageRequest(options),gd,ctx.adapter().vendorId,ctx.adapter().deviceId,safe)){
                                    std::lock_guard lock(mutex_);
                                    if(desired_.revision==options.settings.revision){
                                        desired_.revision=++nextRevision_;
                                        snapshot_.desired=desired_;
                                        snapshot_.applying=true;
                                        log::warn("gpu-preview-safety",std::format("deblur-ultra over budget groupMs={:.2f} intervalMs={:.2f}; requesting safe preview",
                                            groupMs,intervalMs));
                                    }
                                }
                                deblurOverBudgetFrames=0;
                            }
                        }
                        if(!(watch.smoothPromoted3x&&!watch.fgExecutionMs)){
                            fgBudget.complete(watch.gpuExecutionMs,batch.fgEvaluated>0,batch.historyReset||batch.fgRecovery||costSettling||fileWarmup,completedAt,watch.fgExecutionMs,!batch.fgReduced&&!batch.fgFast&&!batch.fgMixedFallback&&!watch.smoothPromoted3x);
                        }
                        if(batch.fgCandidates>0&&batch.fgEvaluated==0)
                            fgBudget.noteStepDown(completedAt);
                        else if(batch.fgEvaluated>0&&!batch.fgFast&&!batch.fgMixedFallback&&!batch.fgReduced&&!batch.historyReset&&!batch.fgRecovery)
                            fgBudget.noteFullEval(completedAt);
                        if(!legacyLivePacing&&(fullTierProbeDisabled||fullTierBackoffShift>0)&&fullTierDisabledAtNomMs>0.0&&watch.nominalInterval>0){
                            const double nomMs=double(watch.nominalInterval)/10000.0;
                            if(nomMs>fullTierDisabledAtNomMs*1.15){
                                const double prevNomMs=fullTierDisabledAtNomMs;
                                clearFullTierBackoff();
                                veyra::log::info("fg-probe",std::format("backend={} revision={} fullTierNomGrew=1 prevNomMs={:.2f} nomMs={:.2f} (nominal budget widened; clearing full-tier probe backoff)",
                                    frameGenerationBackendName(options.settings.frameGenerationBackend),options.settings.revision,prevNomMs,nomMs));
                            }
                        }
                        if(!legacyLivePacing&&fgBudget.baseCooled()){
                            if(isCapture&&vfgCostSettling.holding(completedAt)){
                                vfgCostSettling.clearHoldOnCooling();
                                veyra::log::info("fg-probe",std::format("backend={} revision={} cooledWakeup=1 (GPU base cost returned to headroom; resuming FG probe early)",
                                    frameGenerationBackendName(options.settings.frameGenerationBackend),options.settings.revision));
                            }
                            if(fullTierCooldownUntil>completedAt||fullTierProbeDisabled){
                                const double nomMs=watch.nominalInterval>0?double(watch.nominalInterval)/10000.0:33.33;
                                const double cooledBase=fgBudget.baseCost(completedAt).value_or(0.0);
                                if(vfgChosenFgMs<=0.0||(cooledBase+vfgChosenFgMs+livePresentGpu.p95())<=nomMs*0.98){
                                    clearFullTierBackoff();
                                    veyra::log::info("fg-probe",std::format("backend={} revision={} fullTierCooledWakeup=1 baseMs={:.2f} chosenFgMs={:.2f} nomMs={:.2f}",
                                        frameGenerationBackendName(options.settings.frameGenerationBackend),options.settings.revision,cooledBase,vfgChosenFgMs,nomMs));
                                }
                            }
                        }
                        if(!legacyLivePacing&&previewFgMultiplier>=3&&fullTierProbeActive&&!costSettling&&batch.fgEvaluated>0&&!batch.fgFast&&!batch.fgMixedFallback&&!batch.fgReduced&&!batch.historyReset&&!batch.fgRecovery){
                            const double nomMs=watch.nominalInterval>0?double(watch.nominalInterval)/10000.0:33.33;
                            const double probeCost=watch.gpuExecutionMs?*watch.gpuExecutionMs+livePresentGpu.p95():0.0;
                            if(watch.gpuExecutionMs&&probeCost>nomMs*1.01){
                                ++fullTierProbeOverStreak;
                                if(probeCost>nomMs*1.03)fullTierProbeCleanSince=0;
                                const bool probeFailed=fullTierProbeOverStreak>=3u||(probeCost>nomMs*1.12&&fullTierProbeOverStreak>=2u);
                                if(probeFailed){
                                    if(probeCost>nomMs*1.02)++fullTierProbeConsecutiveFailures;
                                    else fullTierProbeConsecutiveFailures=0;
                                    const int64_t retry=fullTierProbeConsecutiveFailures>=3u?600000000LL:(int64_t(80000000)<<fullTierBackoffShift);
                                    fullTierCooldownUntil=completedAt+retry;
                                    fullTierBackoffShift=std::min(fullTierBackoffShift+1u,2u);
                                    fullTierProbeActive=false;fullTierProbeCleanSince=0;fullTierProbeOverStreak=0;
                                    fullTierDisabledAtNomMs=nomMs;
                                    fgBudget.noteStepDown(completedAt);
                                    veyra::log::info("fg-probe",std::format("backend={} revision={} fullTierProbe=failed groupMs={:.3f} budgetMs={:.3f} consecutiveFailures={} retryInMs={} (full tier stays stepped down; backoff 8/16/32 s, bounded 60 s periodic retry)",
                                        frameGenerationBackendName(options.settings.frameGenerationBackend),options.settings.revision,probeCost,nomMs,fullTierProbeConsecutiveFailures,retry/10000));
                                }
                            }else if(watch.gpuExecutionMs){
                                fullTierProbeOverStreak=0;
                                if(!fullTierProbeCleanSince)fullTierProbeCleanSince=completedAt;
                                if(completedAt-fullTierProbeCleanSince>=50000000){
                                    clearFullTierBackoff();
                                    veyra::log::info("fg-probe",std::format("backend={} revision={} fullTierProbe=passed (5 s within budget; backoff cleared)",
                                        frameGenerationBackendName(options.settings.frameGenerationBackend),options.settings.revision));
                                }
                            }
                        }
                        if(isCapture&&options.settings.frameGenerationBackend==FrameGenerationBackend::Rife&&options.fgMultiplier==3&&
                            !batch.historyReset&&!batch.fgRecovery&&batch.fgEvaluated&&watch.firstFgExecutionMs)
                            fgBudget.observeSingleInterpolation(*watch.firstFgExecutionMs,completedAt,batch.fgEvaluated==1);
                    }
                    if(options.fg&&!presentSinkFrameGeneration(options.settings.frameGenerationBackend)&&currentCost){
                        if(batch.historyReset)vfgOverload.reset();
                        if(!batch.historyReset&&!batch.fgRecovery&&!batch.fgReduced&&!batch.fgMixedFallback&&!costSettling&&batch.fgEvaluated+1==options.fgMultiplier)
                            vfgOverload.observe(watch.fgExecutionMs,watch.firstFgExecutionMs,host100ns());
                    }
                    // A group whose frames were all evaluated but then marked a content
                    // duplicate or provider-disabled did the same GPU work, so its
                    // readiness is a valid phase sample. Learning only from displayed
                    // groups let samples expire during static/duplicate content (60->30:
                    // B held 33 ms) and re-converge for ~1 s once motion resumed.
                    // VEYRA_TEST_PAIR_PHASE_VALID_ONLY=1 restores the old rule for A/B.
                    static const bool phaseValidOnly=GetEnvironmentVariableW(L"VEYRA_TEST_PAIR_PHASE_VALID_ONLY",nullptr,0)>0;
                    // resolveGeneration clears hasGenerated when no frame stayed valid,
                    // so the evaluated group is recognised by its generated frames.
                    const bool phaseSample=phaseValidOnly?valid==batch.fgCandidates&&batch.hasGenerated:
                        batch.fgCandidates>0&&valid+invalid==batch.fgCandidates&&!failed;
                    // A stretched pair (a game frame held for 3 slots: 50 ms instead of 33)
                    // is learned like any other, as in 2.2.2: its generated frame sits 25 ms
                    // before B and needs the extra phase to be ready there. The 2.2.3 overhaul
                    // excluded it (#401) and every stretched pair then showed 33 + 17 ms
                    // instead of 25 + 25 (60->30 replay, 2026-11-29). The phase cap
                    // (schedulerSafeCap) still bounds the #401 drift.
                    const bool allowFastPhaseLearn=host100ns()<fullTierCooldownUntil;
                    if(adaptiveCapturePhase&&watch.phaseAnchor>0&&phaseSample&&!watch.smoothPromoted3x&&
                       !batch.historyReset&&!batch.fgRecovery&&!costSettling&&((!batch.fgFast&&!batch.fgMixedFallback)||allowFastPhaseLearn)&&
                       batch.batch.identity.settingsRevision==fgBudgetRevision&&watch.presentationGeneration==presentationGeneration.load()){
                        int64_t requiredDelay=0;
                        const auto observed=host100ns();
                        for(unsigned i=0;i<batch.batch.count;++i){const auto& item=batch.batch.frames[i];
                            // resolveGeneration can observe a fence after the
                            // first poll. Its current host time is a safe upper bound.
                            const auto ready=watch.frameReadyObserved[i]?watch.frameReadyObserved[i]:observed;
                            requiredDelay=std::max(requiredDelay,ready-watch.phaseAnchor+batch.batch.b100ns-item.pts100ns);
                        }
                        pairLatency.observe(observed,requiredDelay+watch.phaseReserve);
                    }
                    completeReset(batch.batch.identity);
                    watch.readyObserved=Clock::now();
                    if(watch.presentedBeforeReady&&watch.flow==frameFlow&&liveScheduler){
                        const double readyMs=std::max(0.0,std::chrono::duration<double,std::milli>(watch.readyObserved-watch.jobStart).count());
                        watch.flow->cpu(diagnostics::CpuStage::ReadyWait,readyMs,host100ns());
                        liveReady.add(readyMs);liveStats.readyMs=readyMs;liveStats.readyP95=liveReady.p95();overloadGuard.observeReady(host100ns(),readyMs);
                    }
                    watch.ready=true;it=pendingCompletions.erase(it);
                }
                collectTimings();
            };
            if(!isImage){liveScheduler=std::make_unique<LiveGpuScheduler>();veyra::log::info("scheduler",std::format("single GPU owner thread={} capacity=2 source={} (bounded enhanced lookahead)",GetCurrentThreadId(),isCapture?"live":"file"));}
            PresentationCadence cadence;
            PresentationSettings presentationEffective;
            // presentationPaced: VSync keeps a one-deep display queue (latency
            // object). A failed wait turns pacing off for this configuration.
            // VEYRA_TEST_LEGACY_VSYNC_QUEUE=1 restores the unwaited VSync queue
            // (no read gate, waits only with the toggle/cap) for A/B runs.
            bool presentationPaced=false;
            // Cover all live streams (physical capture, capture replay, Xbox, PS5 Remote Play,
            // Moonlight, screen capture) so live streaming gets 1 s GPU completion recovery and
            // 250 ms DXGI capacity recovery instead of failing after 3 s (#520 / #512).
            const bool cardCapacityRecovery=isLiveStream;
            bool liveDisplayCapacityStalled=false;
            bool liveDisplayHistoryResetPending=false;
            constexpr auto liveDisplayCapacityTimeout=std::chrono::milliseconds(250);
            // A missed capacity notification should cost a frame, not a queue drain.
            static constexpr auto liveDisplayCapacityRetry=std::chrono::milliseconds(20);
            static const bool legacyVsyncQueue=GetEnvironmentVariableW(L"VEYRA_TEST_LEGACY_VSYNC_QUEUE",nullptr,0)>0;
            // XeSS live presentation (latency-min B1): the presenter records on the
            // graph's own queue, so a real frame can be tagged and presented right
            // after its graph submission; GPU order keeps it after the enhancement.
            // One loop is then one XeLL cycle: sleep -> read -> submit -> present.
            // Waiting for the CPU fence first let the next source enter the same
            // cycle, so the following present opened the next cycle and slept
            // inside Present. VEYRA_TEST_XESS_PRESENT_AFTER_READY=1 restores the
            // fence wait; VEYRA_TEST_XESS_STACKED_READS=1 lets XeSS read the next
            // source while the previous one is still on the GPU, as before.
            static const bool xessPresentAfterReady=GetEnvironmentVariableW(L"VEYRA_TEST_XESS_PRESENT_AFTER_READY",nullptr,0)>0;
            static const bool xessStackedReads=GetEnvironmentVariableW(L"VEYRA_TEST_XESS_STACKED_READS",nullptr,0)>0;
            uint64_t pacingRevision=0,presenterGeneration=0;double pacingRefreshHz=0;
            auto applyPresentation=[&]{
                PresentationSettings requested;uint64_t revision;
                {std::lock_guard lock(mutex_);requested=presentation_;revision=presentationRevision_;}
                presenter->setFullscreenFrameStats(requested.fullscreen&&!isImage?fullscreenFrameStatsCorner_.load():-1);
                // Poll completed display/VRR queries before comparing policy.
                // It must not make synchronous driver calls on the GPU owner.
                const double refreshHz=presenter->displayRefreshHz();
                if(refreshHz>=1.0){
                    if(displayLockRefreshHz>=1.0&&std::abs(refreshHz-displayLockRefreshHz)>0.05)resetDisplayLock();
                    displayLockRefreshHz=refreshHz;
                }
                const bool capRefreshChanged=requested.outputRate==OutputRateMode::FollowDisplay&&std::abs(refreshHz-pacingRefreshHz)>0.001;
                // 可变刷新: the monitor's VRR availability is read again on events
                // (another monitor, a display change, 重新检测, the VRR
                // confirmation); a change re-applies.
                const bool vrrChanged=presenter->vrrSync()!=VideoPresenter::vrrSyncWanted(
                    requested,presenter->displayVrr(),options.fg&&!presenter->xessActive());
                if(revision==pacingRevision&&presenterGeneration==presenter->generation()&&!vrrChanged&&!capRefreshChanged){
                    // Reflex dropped out at runtime: the queue-depth part of the
                    // low-latency setting stays, so only the status line changes.
                    if(presentationEffective.nvidiaLowLatency!=NvidiaLowLatency::Off&&!presenter->reflexActive()&&presenter->reflexFailed()){
                        presentationEffective.nvidiaLowLatency=NvidiaLowLatency::Off;
                        std::lock_guard lock(mutex_);snapshot_.presentationEffective=presentationEffective;snapshot_.presentationStatus=presenter->reflexDisablePending()?L"英伟达低延迟调用及撤销失败；请关闭视频后重试":
                            presenter->reflexStalled()?L"英伟达低延迟：驱动每帧等待过长，本次播放已关闭；当前使用低排队":L"英伟达低延迟调用失败，当前使用低排队；详见日志";
                    }
                    if(presentationPaced&&!presenter->pacingActive()){
                        // The sink already stopped waiting; reconfiguring would arm it again.
                        presentationPaced=false;liveDisplayCapacityStalled=false;cadence.reset();
                        std::lock_guard lock(mutex_);snapshot_.presentationStatus=L"显示队列等待失败，垂直同步屏幕队列不再限制；详见日志";
                    }
                    return;
                }
                if(isImage){requested.enabled=false;requested.nvidiaLowLatency=NvidiaLowLatency::Off;}
                const bool genChanged=presenterGeneration!=presenter->generation();
                std::wstring message;
                presentationEffective=presenter->configurePresentation(ctx,requested,options.fg,message);
                presentationPaced=presenter->pacingActive()&&!legacyVsyncQueue;
                if(!presentationPaced)liveDisplayCapacityStalled=false;
                pacingRevision=revision;presenterGeneration=presenter->generation();pacingRefreshHz=refreshHz;cadence.reset();
                resetDisplayLock();
                if(genChanged)presenter->setEarlyReleaseActive(false);
                {std::lock_guard lock(mutex_);snapshot_.presentationEffective=presentationEffective;snapshot_.presentationRevision=revision;snapshot_.presentationStatus=message;snapshot_.presentationProviderOwned=presenter->providerOwnedPresentation();}
                veyra::log::info("pacing",std::format("revision={} requested={}/{}/{} effective={}/{}/{} displayQueuePaced={} variableRefresh={} vrrLevel={} vrrSync={}",revision,requested.enabled,unsigned(requested.mode),unsigned(requested.display),presentationEffective.enabled,unsigned(presentationEffective.mode),unsigned(presentationEffective.display),presentationPaced,requested.variableRefresh,gfx::vrrLevel(presenter->displayVrr()),presenter->vrrSync()));
            };
            auto clearFgStepState=[&]{fgLastFull100ns=fgLastStep100ns=fgLastBudgetStep100ns=fgStepSince100ns=0;fgStepEffective=0;fgFullPairsStreak=0;fgStepPairsInStreak=0;fgStepFaster=fgStepMixed=fgStepAutoRegOnly=fgStepLogged=false;};
            auto drainLivePresentation=[&]{areaNewest.reset();liveDisplayCapacityStalled=false;liveDisplayHistoryResetPending=false;cadence.reset();if(liveScheduler){++presentationDrains;liveScheduler->cancel();pollCompletions();pendingCompletions.clear();}pairLatency.reset();contentLagReserve.reset();lastContentLagReserve100ns=0;vblankNudge100ns=0;clearFullTierBackoff();deadlineMargin.reset();fgRejectionHold.reset();resetDisplayLock();};
            // How many batches area frame generation makes ahead. Right after a change only a few: the next
            // one shows sooner then.
            const auto areaDepth=[&]{
                const unsigned most=graph->outputBatches();
                return Clock::now()-areaChangedAt<std::chrono::seconds(3)||presenter->frameDovi().valid?std::min(kAreaFew,most):most;
            };
            // More waits in the queue than may be left out.
            const auto areaWaits=[&]{return areaNewest.has_value()||(graph->areaFgActive()&&liveScheduler&&liveScheduler->occupancy()>kAreaFew);};
            const bool preciseDeadlines=GetEnvironmentVariableW(L"VEYRA_TEST_LEGACY_DEADLINE_WAIT",nullptr,0)==0;
            // Files wake on the frame's fence too (capture always has): polling the
            // readiness at 1 ms slices saw it 0.6–1.0 ms (P50) / 1.3–1.7 ms (P95) late.
            const bool fileReadyEvent=GetEnvironmentVariableW(L"VEYRA_TEST_FILE_READY_POLL",nullptr,0)==0;
            // A ready frame whose deadline has come goes out before the completion
            // poll: the poll collects GPU timings and FG budget samples, and a frame
            // due meanwhile waited for it (the P99 present interval is the 1% low).
            // The step checks its own fence; it does not need the poll.
            auto windowVisibilityState=[&](bool probe){
                struct Visibility{bool iconic=false;bool zeroClient=false;bool foreground=false;bool occluded=false;};
                Visibility v;
                const HWND root=window?GetAncestor(window,GA_ROOT):nullptr;
                const HWND top=root?root:window;
                v.iconic=top&&IsIconic(top)!=FALSE;
                RECT rc{};
                v.zeroClient=!window||!IsWindow(window)||!GetClientRect(window,&rc)||rc.right<1||rc.bottom<1;
                const HWND fg=GetForegroundWindow();
                v.foreground=top&&fg&&(fg==top||GetAncestor(fg,GA_ROOT)==top);
                v.occluded=presenter&&(probe?presenter->probeOccluded():presenter->occluded());
                return v;
            };
            bool gpuOcclusionHoldLogged=false;
            bool gpuOcclusionResetPending=false;
            auto advanceLive=[&]{applyPresentation();if(liveScheduler){
                const auto halted=[&]{return stop_||(pauseReached()&&!seekPreviewPending)||areaNewest||seekSeconds_>=0;};
                if(gpuOcclusionResetPending){
                    const auto vis=windowVisibilityState(true);
                    if(!vis.iconic&&!vis.zeroClient&&!vis.occluded){
                        gpuOcclusionResetPending=false;
                        gpuOcclusionHoldLogged=false;
                        cadence.reset();
                        resetDisplayLock();
                        if(presenter)presenter->resetScanoutPace();
                        liveDisplayHistoryResetPending=true;
                        log::info("gpu-preview-safety","window visible again after occluded/minimized GPU hold; pacing and history reset");
                    }
                }
                if(!halted()&&preciseDeadlines&&liveScheduler->preciseWake()){const auto now=host100ns(),due=liveScheduler->wakeAt();if(due>0&&due<=now)liveScheduler->advance(now);}
                pollCompletions();
                if(halted()){
                    if(!areaNewest||stop_||seekSeconds_>=0)liveScheduler->cancel();
                    cadence.reset();resetDisplayLock();return;
                }
                // A dropped present job can leave its enhancement commands in flight.
                // Watch GPU completion even after no job is waiting on that frame.
                if(!liveScheduler->failed()&&!pendingCompletions.empty()){
                    const auto& oldest=*pendingCompletions.front();
                    if(Clock::now()-oldest.submittedAt>=gpuCompletionTimeout&&!oldest.output.gpuComplete()){
                        const auto& output=oldest.output;
                        const auto completed=[](ID3D12Fence* fence){return fence?fence->GetCompletedValue():uint64_t{0};};
                        const auto describeFence=[&] {
                            const auto vis=windowVisibilityState(false);
                            return std::format("source={} revision={} videoTarget={} videoCompleted={} generatedTarget={} generatedCompleted={} presentationTarget={} presentationCompleted={} iconic={} foreground={} occluded={} sr={} nr={} fg={}",
                                output.batch.identity.sourceFrameId,output.batch.identity.settingsRevision,
                                output.videoFenceValue,completed(output.videoFenceObject.Get()),
                                output.genFenceValue,completed(output.genFenceObject.Get()),
                                presenter?presenter->presentationFenceTarget():uint64_t{0},
                                presenter?presenter->presentationFenceCompleted():uint64_t{0},
                                vis.iconic?1:0,vis.foreground?1:0,vis.occluded?1:0,
                                options.sr,options.nr,options.fg);
                        };
                        auto recovery=PreviewGpuCompletionResult::TimedOut;
                        if(cardCapacityRecovery){
                            uint32_t removedReason=0;
                            if(!ctx.checkDeviceAlive(removedReason)){
                                recovery=PreviewGpuCompletionResult::DeviceLost;
                            }else{
                                const auto vis=windowVisibilityState(true);
                                if(vis.iconic||vis.zeroClient||vis.occluded){
                                    if(!gpuOcclusionHoldLogged){
                                        gpuOcclusionHoldLogged=true;
                                        log::warn("gpu-preview-safety","holding live GPU completion wait while window minimized/occluded "+describeFence());
                                    }
                                    gpuOcclusionResetPending=true;
                                    watchdog_->beat();
                                    std::unique_lock lock(mutex_);
                                    wake_.wait_for(lock,std::chrono::milliseconds(15),halted);
                                    return;
                                }
                                // Hold new submissions during this bounded check (~10 s total including the
                                // initial 3 s threshold). Focus-switch / DWM stalls clear without a reset,
                                // while a real 2 s Windows TDR triggers DeviceLost immediately (#520 / #512).
                                constexpr auto recoveryWindow=std::chrono::seconds(7);
                                log::warn("gpu-preview-safety","capture GPU completion late; checking pending fences (up to 7s) "+describeFence());
                                recovery=waitForPreviewGpuCompletion(Clock::now()+recoveryWindow,
                                    []{return Clock::now();},halted,[&]{uint32_t reason=0;return ctx.checkDeviceAlive(reason);},
                                    [&]{return output.gpuComplete();},[&](Clock::time_point until){
                                        watchdog_->beat();
                                        std::unique_lock lock(mutex_);
                                        wake_.wait_until(lock,until,halted);
                                    });
                                if(recovery==PreviewGpuCompletionResult::Cancelled||halted()){
                                    liveScheduler->cancel();cadence.reset();return;
                                }
                                if(recovery==PreviewGpuCompletionResult::Ready){
                                    log::info("gpu-preview-safety","capture GPU completion recovered "+describeFence());
                                    pollCompletions();
                                    cadence.reset();
                                    resetDisplayLock();
                                    if(presenter)presenter->resetScanoutPace();
                                    liveDisplayHistoryResetPending=true;
                                    liveScheduler->advance(host100ns());
                                    return;
                                }
                                if(recovery==PreviewGpuCompletionResult::TimedOut){
                                    uint32_t postReason=0;
                                    const auto postVis=windowVisibilityState(true);
                                    if(ctx.checkDeviceAlive(postReason)&&(postVis.iconic||postVis.zeroClient||postVis.occluded)){
                                        if(!gpuOcclusionHoldLogged){
                                            gpuOcclusionHoldLogged=true;
                                            log::warn("gpu-preview-safety","holding live GPU completion wait after window became minimized/occluded "+describeFence());
                                        }
                                        gpuOcclusionResetPending=true;
                                        watchdog_->beat();
                                        return;
                                    }
                                }
                            }
                        }
                        gpuCompletionStalled=true;
                        if(output.videoFenceObject.Get()==ctx.fence()&&completed(output.videoFenceObject.Get())<output.videoFenceValue)
                            gpuCompletionRequestedFence=output.videoFenceValue;
                        else if(output.genFenceObject.Get()==ctx.fence()&&completed(output.genFenceObject.Get())<output.genFenceValue)
                            gpuCompletionRequestedFence=output.genFenceValue;
                        log::error("gpu-preview-safety",std::string(recovery==PreviewGpuCompletionResult::DeviceLost?
                            "GPU device removed while waiting for preview completion ":"GPU completion timed out ")+describeFence());
                        liveScheduler->fail();
                        return;
                    }
                }
                liveScheduler->advance(host100ns());}};
            FrameFlowWindow* waitingFlow=nullptr;uint64_t waitingPresented=0;size_t waitingPending=0;
            auto publishWaitingProgress=[&](bool force=false){
                if(!frameFlow)return;
                const auto presented=presentationCompletedReal.load();const auto pending=pendingCompletions.size();
                if(!force&&waitingFlow==frameFlow.get()&&waitingPresented==presented&&waitingPending==pending)return;
                waitingFlow=frameFlow.get();waitingPresented=presented;waitingPending=pending;
                // A source can stop delivering after submitting its last batch.
                // Publish actual completion/presentation progress without waiting
                // for another input. No GPU work, timer change or frame replay.
                const auto flow=frameFlow->snapshot(host100ns(),false);
                std::lock_guard lock(mutex_);snapshot_.metrics.flow=flow;
            };
            const bool checkpointPresentation=GetEnvironmentVariableW(L"VEYRA_TEST_NO_PROCESS_PRESENT",nullptr,0)==0;
            // P0-6 A/B switch: VEYRA_TEST_FILE_GPU_QUEUE_UNBOUNDED=1 restores the 2.2.2 two-group file queue.
            const bool fileGpuQueueBound=GetEnvironmentVariableW(L"VEYRA_TEST_FILE_GPU_QUEUE_UNBOUNDED",nullptr,0)==0;
            const bool capturePresentAfterReady=GetEnvironmentVariableW(L"VEYRA_TEST_CAPTURE_PRESENT_AFTER_READY",nullptr,0)>0;
            bool processingGraph=false;
            auto waitLive=[&](bool waitingForSource = false){
                const auto due=liveScheduler?liveScheduler->wakeAt():0;
                DeadlineWait::WakeTiming timing{};
                auto* wake=physicalCapture&&diagnostics::detailedTimingTraceActive()?&timing:nullptr;
                const auto recordWake=[&]{
                    if(!wake)return;
                    diagnostics::FrameTraceEvent event{};
                    event.presentEndHost=host100ns();
                    event.host100ns=timing.resumed?timing.resumed:event.presentEndHost;
                    event.session=runSessionId;
                    event.kind=diagnostics::TraceKind::Wake;
                    event.stage=timing.reason;
                    event.detail=waitingForSource;
                    event.arrivalHost=timing.armBegin;
                    event.processHost=timing.armEnd;
                    event.deadlineHost=timing.planned;
                    event.sourceAHost=due;
                    diagnostics::recordPrivateFrame(event);
                };
                HANDLE arrivalEvent=nullptr;
                // Only wait on source arrival events when actively waiting to read
                // the source. CaptureCardSource and ScreenCaptureSource use manual-reset
                // events that stay signaled until readSource() consumes the sample;
                // passing them while blocked on GPU/scheduler backpressure causes a
                // 100% CPU busy-spin under MMCSS "Pro Audio", starving DirectShow
                // capture callbacks and the VFG submission worker.
                if(waitingForSource){
                    if(physicalCapture)arrivalEvent=captureSource.frameEvent();
                    else if(isScreen)arrivalEvent=screenSource.frameEvent();
#ifdef VEYRA_ENABLE_REMOTEPLAY
                    else if(remote)arrivalEvent=remote->frameEvent();
#endif
#ifdef VEYRA_ENABLE_MOONLIGHT
                    else if(moon)arrivalEvent=moon->frameEvent();
#endif
#ifdef VEYRA_ENABLE_XBOX
                    else if(xb)arrivalEvent=xb->frameEvent();
#endif
                }
                // Subscribe to idle-source wake when read() is waiting and older work has drained.
                if (waitingForSource && arrivalEvent && due<=0 && pendingCompletions.empty() &&
                    (!liveScheduler || liveScheduler->occupancy()==0)) {
                    if(!stop_){
                        deadlineWait.waitForIdleSource(arrivalEvent,wake);
                        recordWake();
                    }
                    return;
                }
                const auto readyEvent=(isCapture||(fileReadyEvent&&fileGpuHeadroom))?gpuReadyEvent.handle:nullptr;
                const auto capacityEvent=(presenter&&!presenter->presentationReady())?presenter->latencyHandle():nullptr;
                const auto waitNow=host100ns();
                // Only use DeadlineWait::until() when the deadline is still in the future;
                // an already-overdue frame waiting on GPU/DXGI capacity must sleep on its
                // handles instead of returning immediately in a 100% CPU busy loop.
                if(preciseDeadlines&&liveScheduler&&liveScheduler->preciseWake()&&due>waitNow){
                    deadlineWait.until(due,arrivalEvent,readyEvent,[&]{return stop_||(pauseReached()&&!seekPreviewPending)||seekSeconds_>=0;},capacityEvent,wake);
                }else deadlineWait.slice(due>waitNow?std::min(1.0,double(due-waitNow)/10000):1.0,arrivalEvent,readyEvent,capacityEvent,wake);
                // Critical: DXGI's frame-latency waitable object is a semaphore whose
                // count is decremented whenever WaitForMultipleObjects/WaitForSingleObject
                // succeeds on it. Tell PresentSink immediately so capacityAcquired_ stays
                // in sync; otherwise presentationReady() stays false forever (VFG hang).
                if(capacityEvent&&deadlineWait.thirdEventWoke())presenter->markPresentationReady();
                recordWake();
            };
            // No full advanceLive here: it collects the graph's timing queries
            // and can apply presentation settings. Only older leased outputs
            // may run, on the presenter's independent ring; never XeSS/file.
            // Never wait here for a frame that is not due yet. Holds of up to 0.3 ms
            // (2026-11-13) sent real frames on time but started this batch's GPU work as
            // much later: learned, the pair phase and capture-to-present grew 0.3-0.4 ms;
            // left out of the learning, the generated frames lost their margin and the
            // result swung between runs (DLSS 2X 1% low 113-118). The single owner thread
            // cannot do both; a frame due here goes out at the next checkpoint.
            // HDR output never presents mid-process (as in 2.2.2): its metadata, curve and
            // recording state are only consistent at the regular presentation points. The
            // 2.2.3 overhaul had narrowed this to Dolby Vision P7 without a test (P0-4, A5).
            // E1 step 1 (2.2.3 plan, issue #267): HDR output may present a due frame while
            // the next one is recorded too. The tone curve and mastering metadata the
            // presenter reads come from the graph description, fixed for a settings
            // revision (a settings change drains presentation first); only per-frame
            // dynamic metadata (Dolby Vision RPU, HDR10+) is set ahead of the frame being
            // processed, so a source carrying it keeps waiting, as does Dolby Vision P7.
            // VEYRA_TEST_HDR_NO_CHECKPOINT=1 restores the 2.2.2 exclusion of all HDR.
            static const bool hdrNoCheckpoint=GetEnvironmentVariableW(L"VEYRA_TEST_HDR_NO_CHECKPOINT",nullptr,0)>0;
            auto presentDuringProcess=[&]{
                // Recording a batch of area frame generation takes several outputs' time.
                if(!checkpointPresentation||!(isCapture||graph->areaFgActive())||!options.fg||(graph->hdrOutput()&&(hdrNoCheckpoint||presenter->frameDovi().valid))||graph->doviP7Active()||!presenter->independentQueue()||
                   !liveScheduler||stop_||(paused_&&!seekPreviewPending)||seekSeconds_>=0)return;
                const auto due=liveScheduler->wakeAt(),now=host100ns();
                if(due>0&&due<=now)liveScheduler->advance(now);
            };
            uint64_t metricsRevision=options.settings.revision,metricsEpoch=0,metricsWindowEpoch=0,statsSourceBase=0;
            uint64_t slotWaitBase=ring.cpuWaitCount(),submitBase=ring.submitCount();double slotWaitMsBase=ring.cpuWaitMilliseconds();
            std::shared_ptr<FrameCompletionRates> completionRates;
            source::CaptureMetrics captureFlowBase{},captureFlowLast{};
            uint64_t rateSkippedBase=0;
            // Queued steps capture these locals; cancel before their destruction.
            const bool injectSourceGap=options.captureReplayForTest&&GetEnvironmentVariableW(L"VEYRA_TEST_REPLAY_SOURCE_GAP",nullptr,0)>0;
            std::optional<Clock::time_point> sourceGapUntil;
            // Master media clock for file playback: the audio device clock when
            // mapped, a monotonic anchor without audio, and its frozen value
            // while an endpoint recovers. Steady-state video scheduling reads
            // this clock; it never waits on audio coverage.
            // 网络源是否正被缓冲按住。nowMs() 要用它区分「音频真的放完了」和
            // 「只是网络暂时没数据」：后者不能把媒体时钟交给墙钟。
            std::atomic<bool> networkHolding{false};
            // 缓冲相位每秒会在 buffering / playing 之间抖好几次，直接拿它去暂停音频会
            // 让声音断断续续。只有连续处于缓冲状态半秒以上才真的停声音；恢复则立即生效。
            // The buffering phase flaps between buffering and playing several times a
            // second; pausing the audio straight from it makes the sound stutter. Only a
            // stretch of half a second really stops it, while resuming applies at once.
            Clock::time_point audioHoldSince{};
            bool audioHoldPushed=false;
            auto nowMs=[&](){
                if(!audioStarted)return anchorMs+std::chrono::duration<double,std::milli>(Clock::now()-anchor).count()*playbackRate;
                publishAudioStatus();const double a=audio.mediaTimeMs();
                // 音频正在等网络重试：让媒体时钟停住，画面跟着停下等声音。不这么做
                // 画面会一直往前跑，声音补上来时就落后几秒，对不上口型 —— 现场
                // 2026-10-25：leadMs 到过 -1081 和 -7495。
                // The audio is between read attempts: freeze the media clock so the picture
                // waits for the sound. Otherwise the picture runs ahead and the sound comes
                // back seconds behind (field log 2026-10-25: leadMs -1081, -7495).
                if(audioPipe.retryingRead()){audioClockExhausted=false;return lastAudioClockMs;}
                if(std::isfinite(a)){lastAudioClockMs=a;audioClockExhausted=false;return a;}
                // A disconnected endpoint freezes the shared media clock. Only a
                // fully exhausted audio stream may hand its tail to the wall clock.
                if(audioPipe.clockExhausted()){
                    // 但网络正在缓冲时必须继续冻结：网络源的数据是「暂时没有」，不是
                    // 「放完了」。这时若用墙钟推进，媒体时钟会跑到没有画面的地方去，
                    // 缓冲恢复后视频要等很久才追上来 —— 观感就是「画面卡住不恢复」
                    // （现场 2026-10-24：clockMs 8 秒内前进 10 秒，coverage 停在原处）。
                    if(networkHolding.load()){
                        audioClockExhausted=false;
                        return lastAudioClockMs;
                    }
                    if(!audioClockExhausted){audioClockExhausted=true;audioTailAnchor=Clock::now();}
                    return lastAudioClockMs+std::chrono::duration<double,std::milli>(Clock::now()-audioTailAnchor).count()*playbackRate;
                }
                return lastAudioClockMs;
            };
            // Network sources and files on a server: statistics for the signal panel, and the buffering /
            // reconnect explanation on the status line while playback is held. The previous status comes
            // back when the hold ends, unless something else replaced the text in the meantime.
            std::wstring networkSavedStatus,networkShownStatus;
            bool networkClockFrozen=false;double networkFrozenMs=0;
            auto nextNetworkPublish=Clock::now();
            auto publishNetwork=[&]{
                const auto stats=source.networkStats();
                std::lock_guard lock(mutex_);
                snapshot_.network=stats;
                const bool explain=!stats.message.empty()&&(stats.holding()||stats.state==media::NetworkStats::State::Reconnecting);
                if(explain){
                    if(networkShownStatus.empty())networkSavedStatus=snapshot_.status;
                    snapshot_.status=networkShownStatus=stats.message;
                }else if(!networkShownStatus.empty()){
                    if(snapshot_.status==networkShownStatus)snapshot_.status=networkSavedStatus;
                    networkShownStatus.clear();
                }
            };
            // Runs every loop turn and inside the presentation back-pressure wait: while playback is held
            // for buffering the frozen clock keeps queued pictures from presenting, and that wait must
            // neither look like a hang to the watchdog nor stop the statistics.
            // P0 缓冲闸门：视频侧的水位由 demux 的 phase 给出，音频侧没有对应信号 ——
            // B 站那种音轨单独打开（session_ 为空）的来源掉数据时，demux 一无所知，
            // 于是画面照跑、声音断了。这里用音频自己的两个水位把它补上：PCM 缓冲见底，
            // 或者预读队列见底。阈值带滞回（300→1000、500→1500），否则会在阈值附近
            // 一秒钟抖好几次，声音断断续续。
            // P0 buffering gate: the video side reports through the demux phase, the audio
            // side has no such signal - for a separately opened track (Bilibili) the demux
            // knows nothing when the sound runs dry, so the picture kept going in silence.
            // Two audio water levels fill that gap, with hysteresis so it cannot flap.
            // P2：阈值从环境变量读，现场按网络情况调，不必重新编译。
            // P2: thresholds come from the environment so a field can be tuned without
            // rebuilding; anything unset or <= 0 falls back to the built-in value.
            auto gateEnvMs=[](const char* name,double fallback){
                const char* value=std::getenv(name);
                if(!value||!*value)return fallback;
                const double parsed=std::atof(value);
                return parsed>0.0?parsed:fallback;
            };
            engine::BufferingGateLimits gateLimits;
            gateLimits.enterPcmMs=gateEnvMs("VEYRA_GATE_ENTER_PCM_MS",gateLimits.enterPcmMs);
            gateLimits.enterQueuedMs=gateEnvMs("VEYRA_GATE_ENTER_QUEUED_MS",gateLimits.enterQueuedMs);
            gateLimits.exitPcmMs=gateEnvMs("VEYRA_GATE_EXIT_PCM_MS",gateLimits.exitPcmMs);
            gateLimits.exitQueuedMs=gateEnvMs("VEYRA_GATE_EXIT_QUEUED_MS",gateLimits.exitQueuedMs);
            gateLimits.warmupMs=static_cast<long long>(gateEnvMs("VEYRA_GATE_WARMUP_MS",static_cast<double>(gateLimits.warmupMs)));
            // 判定在 BufferingGate 里，有单元测试兜着（tests/unit/BufferingGateTests.cpp）：
            // 阈值滞回、5 秒窗口、重连预算、放弃。
            // The decision lives in BufferingGate, covered by unit tests: the hysteresis,
            // the 5 s window, the reconnect budget and giving up.
            engine::BufferingGate bufferingGate(gateLimits);
            auto gateNow=[]{
                return std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now().time_since_epoch()).count();
            };
            bool audioGateNotified=false,audioGateWasHolding=false;
            Clock::time_point nextGateLog{};
            auto networkTick=[&]{
                if(!demuxSession)return;
                const bool videoHolding=demuxSession->holding();
                long long gateNowMs=0;
                // A shared demux session already gates both tracks. Its audio has
                // no independent read-ahead queue, so queuedMs() is always zero.
                if(audioStarted&&separateAudio){
                    const double pcmMs=audioPipe.bufferedMs();
                    const double queuedMs=audioPipe.queuedMs();
                    // 流已经读到结尾时水位自然会掉到 0 —— 那不是断流。当成断流会做一次毫无
                    // 意义的重连（地址已经播完），重连失败又把会话标成 failed，B 站层据此
                    // 「换镜像重开」，表现就是播完之后重新缓冲、又把最后几秒重播一遍。
                    // A finished stream drains its queue: that is not dryness. Treating it as
                    // such fired a pointless reconnect, marked the session failed, and made the
                    // Bilibili layer reopen on another mirror - replaying the last few seconds.
                    const bool streamEnded = audioPipe.decodingComplete() || audioPipe.clockExhausted() ||
                                             (demuxSession && demuxSession->eof());
                    gateNowMs=gateNow();
                    const auto gateAction=bufferingGate.update(!streamEnded,pcmMs,queuedMs,gateNowMs);
                    const bool gateHolding=bufferingGate.holding();
                    if(gateHolding&&!audioGateWasHolding)
                        veyra::log::warn("buffering-gate",std::format(
                            "audio running dry: pcmMs={:.0f} queuedMs={:.0f}; holding the picture with the sound",
                            pcmMs,queuedMs));
                    else if(!gateHolding&&audioGateWasHolding)
                        veyra::log::info("buffering-gate",std::format(
                            "audio recovered: pcmMs={:.0f} queuedMs={:.0f}",pcmMs,queuedMs));
                    audioGateWasHolding=gateHolding;
                    // P1：5 秒还没回来就不是「慢」，是连接死了。用原地址重开一次（B 站音频
                    // 地址在播放期内仍有效），从当前媒体时刻接上。刻意让**音频**当基准：
                    // 画面为此微跳一帧，好过让口型一直漂。
                    // P1: five seconds means the connection is dead, not slow. Reopen the same
                    // audio address and continue from the current media time. The sound stays
                    // the reference on purpose - the picture takes one small step instead of
                    // drifting out of sync.
                    const bool audioUrlExpired=audioPipe.authExpired();
                    if(gateAction==engine::BufferingGate::Action::Reconnect||audioUrlExpired){
                        EngineWatchdog::ScopedGrace audioReconnectGrace(watchdog_.get(), 35000, "audio-reconnect");
                        const double resumeMs=lastAudioClockMs;
                        bool updatedFromDemux=false;
                        if(demuxSession){
                            const auto fresh=demuxSession->refreshedAudioEndpoint();
                            if(fresh.version>seenAudioRefreshVersion&&!fresh.audioUrl.empty()){
                                seenAudioRefreshVersion=fresh.version;
                                activeAudioTarget=fresh.audioUrl;
                                activeAudioHeaders=fresh.requestHeaders;
                                activeAudioUa=fresh.userAgent;
                                updatedFromDemux=true;
                            }
                        }
                        bool refreshedDirectly=false;
                        if(audioUrlExpired&&!updatedFromDemux&&options.network.refreshCallback&&(*options.network.refreshCallback)){
                            refreshedDirectly=true;
                            try{
                                if(auto refreshed=(*options.network.refreshCallback)(
                                       AVERROR_HTTP_FORBIDDEN,int64_t(std::max(0.0,resumeMs)*1000.0));
                                   refreshed&&!refreshed->audioUrl.empty()){
                                    activeAudioTarget=refreshed->audioUrl;
                                    activeAudioHeaders=refreshed->requestHeaders;
                                    activeAudioUa=refreshed->userAgent;
                                }
                            }catch(const std::exception& e){
                                veyra::log::error("buffering-gate",std::format("audio URL refresh threw: {}",e.what()));
                            }
                        }
                        veyra::log::warn("buffering-gate",std::format(
                            "reopening the audio address (attempt {}, authExpired={}, fromDemux={}) at {:.0f} ms",
                            bufferingGate.reconnects(),audioUrlExpired?1:0,updatedFromDemux?1:0,resumeMs));
                        audioPipe.stopThread();
                        bool reopened=false;
                        try{
                            reopened=audioPipe.open(activeAudioTarget,&stop_,activeAudioHeaders,activeAudioUa);
                        }catch(const std::exception& e){
                            veyra::log::error("buffering-gate",std::format("audio reopen threw: {}",e.what()));
                        }
                        if(!reopened&&!refreshedDirectly&&options.network.refreshCallback&&(*options.network.refreshCallback)){
                            try{
                                if(auto refreshed=(*options.network.refreshCallback)(
                                       AVERROR_HTTP_FORBIDDEN,int64_t(std::max(0.0,resumeMs)*1000.0));
                                   refreshed&&!refreshed->audioUrl.empty()){
                                    activeAudioTarget=refreshed->audioUrl;
                                    activeAudioHeaders=refreshed->requestHeaders;
                                    activeAudioUa=refreshed->userAgent;
                                    reopened=audioPipe.open(activeAudioTarget,&stop_,activeAudioHeaders,activeAudioUa);
                                }
                            }catch(const std::exception& e){
                                veyra::log::error("buffering-gate",std::format("audio fallback refresh threw: {}",e.what()));
                            }
                        }
                        if(reopened){
                            audioPipe.holdForVideo();audioPipe.startThread(&audio,true);
                            {
                                std::lock_guard lock(mutex_);
                                snapshot_.audioTracks=audioPipe.tracks();
                                snapshot_.selectedAudioTrack=audioPipe.selectedTrack();
                                snapshot_.audioAvailable=true;
                            }
                            if(std::isfinite(resumeMs)&&resumeMs>0.0)(void)audioPipe.requestSeek(resumeMs);
                            audioGateWasHolding=false;
                            watchdog_->beat();
                            veyra::log::info("buffering-gate",std::format(
                                "audio reopened; continuing at {:.0f} ms (the picture follows the sound)",resumeMs));
                        }else{
                            veyra::log::error("buffering-gate","audio address could not be reopened");
                            // 重连也失败：这次会话没有可用的声音了。把音频从时钟与闸门里摘掉，
                            // 否则水位恒为 0，闸门会永远保持，用户点播放只看到冻结的画面。
                            // Reopening failed too: this session has no usable sound left. Take the
                            // audio out of the clock and the gate, or a zero water level holds the
                            // picture for ever and pressing play changes nothing.
                            audioStarted=false;
                            bufferingGate.abandon();
                            {
                                std::lock_guard lock(mutex_);
                                snapshot_.audioAvailable=false;   // 界面上也不要再声称有声音
                            }
                        }
                    }
                }
                const bool holding=videoHolding||bufferingGate.holding();
                networkHolding.store(holding);
                // P2：每秒把两路水位和判定结果写一行，掉一次缓冲也能从日志还原现场。
                // P2: one line a second with both water levels and the verdict, so a single
                // buffering episode can be reconstructed from the log alone.
                if(Clock::now()>=nextGateLog){
                    // 五秒一条：既能在掉一次缓冲时还原现场，又不会把日志撑爆
                    // （每秒一条意味着看两小时片子多出七千行）。
                    // One line every five seconds: enough to reconstruct an episode,
                    // few enough not to flood a two-hour session.
                    nextGateLog=Clock::now()+std::chrono::seconds(5);
                    veyra::log::info("buffering-gate",std::format(
                        "pcmMs={:.0f} queuedMs={:.0f} videoHolding={} audioHolding={} holding={} reconnects={}",
                        audioStarted?audioPipe.bufferedMs():-1.0,
                        audioStarted?audioPipe.queuedMs():-1.0,
                        videoHolding,bufferingGate.holding(),holding,bufferingGate.reconnects()));
                }
                // B 站那种「音轨单独打开」的来源，音频管道看不到视频会话的阶段，
                // 必须由这里把缓冲状态推过去：否则画面因缓冲停住、声音继续播。
                // For a source whose audio is opened separately (Bilibili) the pipeline
                // cannot see the video session's phase, so the buffering state is pushed
                // here - otherwise the picture stalls while the sound keeps going.
                // 半秒防抖后再停声音（见上面 audioHoldSince 的说明）。
                // Half a second of debounce before the sound is actually stopped.
                if(holding){
                    if(audioHoldSince==Clock::time_point{})audioHoldSince=Clock::now();
                    if(!audioHoldPushed&&Clock::now()-audioHoldSince>std::chrono::milliseconds(500)){
                        audioPipe.setNetworkHold(true);
                        audioHoldPushed=true;
                    }
                }else{
                    audioHoldSince=Clock::time_point{};
                    if(audioHoldPushed){audioPipe.setNetworkHold(false);audioHoldPushed=false;}
                }
                if(holding)watchdog_->beat();
                // Without an audio device the media clock is the wall clock: stand it still while the
                // session pauses playback for buffering (with audio, pausing the endpoint does that).
                if(!audioStarted){
                    if(holding){
                        if(!networkClockFrozen){networkClockFrozen=true;networkFrozenMs=nowMs();}
                        anchor=Clock::now();anchorMs=networkFrozenMs;
                    }else networkClockFrozen=false;
                }
                // Where playback is decides how far ahead the session reads and when it pauses for buffering.
                source.setPlaybackPositionMs(nowMs());
                if(Clock::now()>=nextNetworkPublish){nextNetworkPublish=Clock::now()+std::chrono::milliseconds(100);publishNetwork();}
            };
            uint64_t hdrDisplayCheck=0;
            CaptureReconnectBudget captureRetries;
            std::optional<Clock::time_point> captureRetryAt;
            enum class CaptureWork { Release, Reconnect, Maintenance };
            std::optional<CaptureWork> captureWork;
            auto queueCaptureWork=[&](CaptureWork work,CaptureDriverWorker::Operation operation){
                if(!captureDriver->submit(std::move(operation))){
                    log::error("capture-driver","could not queue capture operation");
                    status(L"无法启动采集，请查看诊断",true);
                    return false;
                }
                captureWork=work;
                return true;
            };
            std::wstring captureDisconnectReason;
            std::chrono::seconds captureReleaseDelay{};
            // A file-backed integration test simulates one removal followed by
            // successful opens that never deliver video. It never calls the driver.
            const bool testCaptureNoVideo=options.captureReplayForTest
                &&GetEnvironmentVariableW(L"VEYRA_TEST_REPLAY_CAPTURE_NO_VIDEO",nullptr,0);
            const bool testCaptureRelease=testCaptureNoVideo
                &&GetEnvironmentVariableW(L"VEYRA_TEST_REPLAY_CAPTURE_RELEASE",nullptr,0);
            auto testCaptureFrameDeadline=Clock::time_point::min();
            auto readSource=[&](pipeline::FramePacket& packet,const AVFrame** frame){
                if(testCaptureNoVideo&&frames>=120)
                    return Clock::now()>=testCaptureFrameDeadline?source::SourceReadStatus::Error:source::SourceReadStatus::Waiting;
                if(!isCapture){
                    const auto interval=liveSourceInterval100ns(lastFileDuration,activeSource->info().averageFps);
                    fileGpuHeadroom=fileSchedulingHeadroom(interval);
                    source.setDecodeAheadAllowed(fileGpuHeadroom);
                }
                const auto result=physicalCapture?captureSource.tryRead(packet,frame):activeSource->read(packet,frame);
                if(!isCapture&&result==source::SourceReadStatus::Frame)lastFileDuration=packet.duration;
                return result;
            };
            auto scheduleCaptureRetry=[&]{
                const auto now=Clock::now();
                const bool testRemoval=testCaptureNoVideo&&captureRetries.attempts()==0;
                const auto code=testRemoval?HRESULT_FROM_WIN32(ERROR_NO_SUCH_DEVICE):captureSource.lastFailureCode();
                const auto detail=testRemoval?source::captureFailureAdvice(code):captureSource.errorMessage();
                if(source::isCaptureDisconnect(code))captureDisconnectReason=detail;
                const auto decision=captureRetries.afterFailure(now,testRemoval||captureSource.deviceRemoved(),testCaptureRelease||captureSource.noVideoAfterRun());
                const bool exhausted=decision.limit!=CaptureReconnectBudget::Limit::None;
                const char* limit=decision.limit==CaptureReconnectBudget::Limit::DeviceRemovals?"device-removals":
                    decision.limit==CaptureReconnectBudget::Limit::NoVideoAfterRelease?"no-video-after-release":
                    exhausted?"no-frames":"none";
                log::warn("capture-reconnect",std::format("attempts={} delaySec={} removals10min={} limit={} hr=0x{:08X} reason={}",
                    captureRetries.attempts(),decision.delay.count(),captureRetries.recentRemovals(),limit,uint32_t(code),
                    !detail.empty()?"source-error":"no-valid-frame"));
                {
                    std::lock_guard lock(mutex_);
                    snapshot_.captureRecovering=!exhausted;
                    snapshot_.captureReconnectAttempts=captureRetries.attempts();
                    snapshot_.captureFps=0;
                }
                if(exhausted){
                    const auto& reason=captureDisconnectReason.empty()?detail:captureDisconnectReason;
                    std::wstring message=decision.limit==CaptureReconnectBudget::Limit::NoVideoAfterRelease
                        ?L"重新打开采集设备后仍没有画面。请重新插拔采集卡或重启 Veyra 后重试。"
                        :L"自动重连已停止。请检查采集设备和输入信号，然后手动重试。";
                    if(!reason.empty())message+=L"\n"+reason;
                    status(message,true);
                    return false;
                }
                if(decision.releaseDevice){
                    status(L"采集卡连续两次重连未出画面，正在释放设备后重试");
                    log::warn("capture-reconnect","releasing video, DirectShow audio and WASAPI before the last attempt");
                    if(physicalCapture){
                        captureReleaseDelay=decision.delay;
                        if(!queueCaptureWork(CaptureWork::Release,[](source::CaptureCardSource& capture){
                            capture.releaseForRetry();
                            return true;
                        }))return false;
                        return true;
                    }
                }else{
                    status(detail.empty()?L"采集信号中断，等待原设备恢复":detail);
                }
                captureRetryAt=Clock::now()+decision.delay;
                return true;
            };
            auto finishCaptureReconnect=[&]{
                reset=true;pendingResetCause=pipeline::ResetReason::DeviceLost;captureSampler.reset();
                {
                    std::lock_guard lock(mutex_);
                    if(captureSource.info().videoDecodePath=="decklink")snapshot_.nominalSourceFps=captureSource.info().averageFps;
                }
                status(L"采集设备已重新连接，等待新画面");
            };
            bool xessPresentationRecovery=false;
            auto recoverXessPresentation=[&]{
                if(!presenter->xessFailed()||FAILED(ctx.device()->GetDeviceRemovedReason()))return false;
                auto reduced=options.snapshot();
                if(!disableFailedBackend(reduced,FailedBackend::Fg))return false;
                holdFileAudio();fileAudioAlignPending=true;
                drainLivePresentation();
                if(!ring.drainQueue()||!ring.discardRecording())return false;
                out={};hasOutput=false;
                // A failed scheduler stays failed after cancel. Recreate it on
                // its owner, then rebuild the SDK swapchain via settings below.
                if(liveScheduler)liveScheduler=std::make_unique<LiveGpuScheduler>();
                {
                    std::lock_guard lock(mutex_);
                    desired_.rejectVideoRequest(options.snapshot(),reduced);
                    desired_.revision=++nextRevision_;snapshot_.desired=desired_;snapshot_.applying=true;
                    snapshot_.backendWarning=L"XeSS 呈现失败，正在恢复基础播放；错误码见日志";
                }
                veyra::log::warn("backend-recovery",std::format("{} presentation failed; drained commands, requesting swapchain rebuild without FG","XeSS"));
                xessPresentationRecovery=true;
                reset=true;pendingResetCause=pipeline::ResetReason::Settings;
                return true;
            };
            // Disarmed after stopPresentation's teardown, so a teardown that blocks is
            // reported too.
            OnExit leaveWatchdog{[&]{watchdog_->disarm();}};
            // Test hook: block the owner once, after 120 loop frames, for the given ms
            // (-1 = forever), to exercise the hang watchdog and bounded shutdown.
            wchar_t testHangText[16]{};
            int testHangMs=GetEnvironmentVariableW(L"VEYRA_TEST_ENGINE_HANG_MS",testHangText,16)?_wtoi(testHangText):0;
            // Two identical waits on a file exercise capture diagnostics and
            // dump deduplication without opening a physical capture device.
            const bool testCaptureHang=ordinaryFile&&testHangMs>0
                &&GetEnvironmentVariableW(L"VEYRA_TEST_CAPTURE_DRIVER_STALLS",nullptr,0);
            unsigned testHangsLeft=testCaptureHang?2:1;
            uint64_t testHangAt=120;
            // Test hook: VEYRA_TEST_GPU_FAILURE=<frames>:<removeAfterMs> fails live presentation
            // once, as a GPU frame-ready timeout does, and removes this device that many ms
            // later as the driver reset does (-1 = never), for the recovery paths.
            wchar_t testGpuFailureText[32]{};int testGpuFailureFrames=0,testGpuRemoveMs=-1;bool testGpuFailure=false;
            if(GetEnvironmentVariableW(L"VEYRA_TEST_GPU_FAILURE",testGpuFailureText,32)){
                testGpuFailureFrames=_wtoi(testGpuFailureText);
                if(const wchar_t* colon=wcschr(testGpuFailureText,L':'))testGpuRemoveMs=_wtoi(colon+1);
            }
            // Declared LAST before the loop on purpose: it is destroyed first at
            // scope exit, so the scheduler (whose queued step/finish lambdas
            // capture the locals above by reference) is torn down before any of
            // those locals (sweep 2026-09-22 B1). Do not move declarations that
            // the lambdas reference below this line.
            AutoNrController autoNrControl;autoNrControl.reset(host100ns());
            uint64_t autoNrRevision=options.settings.revision;int64_t autoNrLogAt=0;
            AutoNrReuseController nrReuseControl;nrReuseControl.reset(host100ns());
            uint64_t nrReuseRevision=options.settings.revision;int64_t nrReuseLogAt=0;
            // A simultaneous seek/speed change may discard the cached frame
            // after a successful rebuild. Keep its status acknowledgement
            // until the first successfully processed frame, across loop turns.
            bool pendingSettingsAck=false;
            // R2: the last settings rebuild was superseded; the graph is an empty placeholder
            // until the newest settings are built.
            bool rebuildAfterSupersede=false;uint64_t supersededRebuilds=0;
            int64_t settingsGraphReadyHost=0;
            const bool supersedeRebuilds=GetEnvironmentVariableW(L"VEYRA_TEST_NO_REBUILD_SUPERSEDE",nullptr,0)==0;
            // A GPU wait inside CommandSlotRing::acquire neither beats the watchdog nor
            // presents: a slot stuck for 8 s must still produce the engine-hang dump, and
            // presentDuringProcess() runs only at its fixed checkpoints where the graph's
            // published state is consistent (2.2.3 stabilisation P0-3/A3; the overhaul had
            // fed the watchdog every 25 ms and presented from inside any wait).
            OnExit stopPresentation{[&]{liveScheduler.reset();finishReset(stop_?diagnostics::ResetOutcome::Cancelled:diagnostics::ResetOutcome::Failed);std::lock_guard lock(mutex_);if(snapshot_.sessionId==runSessionId){if(frameFlow)snapshot_.metrics.flow=frameFlow->snapshot(host100ns());activeFlow_.reset();snapshot_.captureEnhancementLoading=false;}}};
            while(!stop_){
                watchdog_->beat();
#ifdef VEYRA_ENABLE_REMOTEPLAY
                // A paused presenter may not read another frame. Observe the
                // owner's completed disconnect independently of media reads.
                if(reportRemoteStop())break;
#endif
                if(testHangMs&&testHangsLeft&&frames>=testHangAt){
                    if(testCaptureHang)watchdog_->setCaptureDriverStage(source::CaptureDriverStage::Stop);
                    veyra::log::warn("engine-test",std::format("blocking owner thread for {} ms captureDriver={}",testHangMs,testCaptureHang));
                    Sleep(testHangMs<0?INFINITE:DWORD(testHangMs));
                    if(testCaptureHang)watchdog_->setCaptureDriverStage(source::CaptureDriverStage::None);
                    --testHangsLeft;
                    testHangAt=frames+40;
                }
                if(Clock::now()-cacheBudgetPolledAt>=std::chrono::milliseconds(500)){
                    (void)recentGraphCache.checkBudget();cacheBudgetPolledAt=Clock::now();
                }
                diagnostics::CpuStallTrace loopTrace("engine-stall",frames,45.0,watchdog_->stage());
                collectTimings();
                loopTrace.mark("collect");
                networkTick();
                // P0 缓冲闸门：音频 5 秒没回来就不再一起等 —— 暂停并明确告诉用户重开，
                // 而不是让画面和声音一起冻住、什么提示都没有。
                // P0: once the sound has been gone for five seconds, stop waiting together:
                // pause and say so, instead of freezing picture and sound in silence.
                if(bufferingGate.gaveUp()){
                    if(!audioGateNotified){
                        audioGateNotified=true;
                        status(L"音频已中断超过 5 秒，已暂停播放，请重新打开该视频", true);
                        pause(true);
                    }
                }else if(audioGateNotified)audioGateNotified=false;
                if(captureWork){
                    const auto result=captureDriver->takeResult();
                    publishCaptureDriverWait(result?0:captureDriver->stalledMs());
                    if(!result){
                        capturePreviewWindow.dispatchMessages();
                        const auto idleStart=Clock::now();
                        // Same 10 ms bound as the old sleep, but the driver thread's
                        // result ends the wait at once (sleep_for(10) was ~15.6 ms
                        // at the default system tick and always ran to the end).
                        captureDriver->waitForResult(std::chrono::milliseconds(10));
                        loopTrace.excludeIdle(Clock::now()-idleStart);
                        continue;
                    }
                    if(stop_)break;
                    const auto work=*captureWork;
                    captureWork.reset();
                    if(work==CaptureWork::Reconnect){
                        if(!*result){
                            if(!scheduleCaptureRetry())break;
                            continue;
                        }
                        finishCaptureReconnect();
                    }else if(work==CaptureWork::Release){
                        if(!*result){status(L"自动重连已停止。请检查采集设备和输入信号，然后手动重试。",true);break;}
                        captureRetryAt=Clock::now()+captureReleaseDelay;
                    }else if(!*result||!captureSource.info().opened){
                        if(!scheduleCaptureRetry())break;
                        continue;
                    }
                }
                if(captureRetryAt){
                    if(const auto now=Clock::now();now<*captureRetryAt){
                        // Wait out the reconnect backoff in slices of at most 20 ms, but
                        // never past the retry time, and let stop()/control calls end
                        // the wait at once (sleep_for(20) could overshoot by a tick).
                        const auto idleStart=now;
                        idleWake_.waitFor(std::min<Clock::duration>(*captureRetryAt-now,std::chrono::milliseconds(20)));
                        loopTrace.excludeIdle(Clock::now()-idleStart);continue;
                    }
                    captureRetryAt.reset();
                    captureRetries.attemptStarted();
                    {std::lock_guard lock(mutex_);snapshot_.captureReconnectAttempts=captureRetries.attempts();}
                    status(std::format(L"采集信号中断，正在重连原设备（第 {} 次）",captureRetries.attempts()));
                    log::info("capture-reconnect",std::format("opening attempt={}",captureRetries.attempts()));
                    captureSource.setAudioIngress(unsigned(options.settings.captureAudio));
                    captureSource.setVerticalFlip(options.settings.captureFlipVertical);
                    captureSource.setBufferMode(unsigned(options.settings.captureBuffer));
                    if(testCaptureNoVideo)testCaptureFrameDeadline=Clock::now()+std::chrono::seconds(3);
                    if(testCaptureDriverWait){
                        if(!queueCaptureWork(CaptureWork::Reconnect,[](source::CaptureCardSource&){
                            log::info("capture-test","driver operation entered an indefinite wait");
                            Sleep(INFINITE);
                            return false;
                        }))break;
                        continue;
                    }
                    if(physicalCapture){
                        const float gain=muted_||!captureAudioMonitoring_?0.0f:volume_.load();
                        const auto syncMode=unsigned(options.settings.audioSync);
                        const int offset=options.settings.audioOffsetMs;
                        if(!queueCaptureWork(CaptureWork::Reconnect,[gain,syncMode,offset](source::CaptureCardSource& capture){
                            return capture.reconnect(gain,syncMode,offset);
                        }))break;
                        continue;
                    }
                    finishCaptureReconnect();
                }
                // Windows HDR flips with a newer display answer (a display or monitor
                // change, 刷新显示器状态, a session start). Reading it calls no driver; the
                // owner used to enumerate DXGI outputs here every 2 s (0.25-0.64 ms each).
                if((gd.hdrInput||options.settings.videoHdr.enabled)&&GetTickCount64()-hdrDisplayCheck>250){
                    hdrDisplayCheck=GetTickCount64();
                    const HMONITOR target=displayStates_.monitorOf(window);
                    if(const auto known=displayStates_.state(target);known&&known->serial!=hdrDisplaySerial){
                        hdrDisplaySerial=known->serial;
                        const bool active=displayHdrState.update(reinterpret_cast<std::uintptr_t>(target),known->color.hdr);
                        const bool native=options.settings.useHdrPreview(gd.hdrInput,active);
                        if(native!=gd.hdrOutput){std::lock_guard lock(mutex_);if(desired_.revision==options.settings.revision){desired_.revision=++nextRevision_;snapshot_.desired=desired_;snapshot_.applying=true;}}
                    }
                }
                if(audioStarted)publishAudioStatus();
                capturePreviewWindow.dispatchMessages();
                if(audioStarted&&injectFileEndpointLoss&&!fileEndpointLossInjected&&frames>=20){audioPipe.requestEndpointLossForTest();fileEndpointLossInjected=true;}
                advanceLive();
                if(testGpuFailureFrames>0&&frames>=uint64_t(testGpuFailureFrames)&&liveScheduler){
                    testGpuFailureFrames=0;testGpuFailure=true;
                    veyra::log::warn("engine-test",std::format("simulating a GPU frame-ready timeout; device removal after {} ms",testGpuRemoveMs));
                    if(testGpuRemoveMs>=0){
                        Microsoft::WRL::ComPtr<ID3D12Device5> device;
                        if(SUCCEEDED(ctx.device()->QueryInterface(IID_PPV_ARGS(&device))))
                            std::thread([device,delay=testGpuRemoveMs]{Sleep(DWORD(delay));device->RemoveDevice();veyra::log::warn("engine-test","device removed");}).detach();
                    }
                }
                if((liveScheduler&&liveScheduler->failed())||testGpuFailure){
                    if(!testGpuFailure&&!gpuCompletionStalled&&recoverXessPresentation())continue;
                    // No "soft" same-settings rebuild here: the 2.2.3 overhaul drained the queue
                    // for up to 30 s on the engine thread (watchdog: 8 s) and rebuilt the
                    // identical graph twice, delaying the backend fallback below; the existing
                    // VEYRA_TEST_GPU_FAILURE injection deliberately bypassed it, so it never ran.
                    // Removed in the stabilisation (P0-3/A4): failures take the 2.2.2 path.
                    testGpuFailure=false;
                    bool alive=ctx.reportDeviceFailure(gpuCompletionStalled?"preview-GPU-completion-timeout":"live-presentation-failed",
                        gpuCompletionRequestedFence);
                    // Capture completion timeouts already checked actual progress.
                    // Keep the existing bounded DRED wait for other presentation failures.
                    if(!(gpuCompletionStalled&&cardCapacityRecovery)){
                        for(int i=0;alive&&i<50&&!stop_;++i){Sleep(100);uint32_t removed=0;alive=ctx.checkDeviceAlive(removed);}
                    }
                    if(stop_)break;
                    if(!alive)ctx.reportDeviceFailure("live-presentation-failed-after-reset",gpuCompletionRequestedFence);
                    gpuFailureAwaitingRemoval=alive;
                    {std::lock_guard lock(mutex_);snapshot_.gpuFailed=true;}
                    status(alive?L"视频队列或呈现失败；GPU 未报告设备移除，请查看诊断":L"GPU 设备已移除或驱动已重置；请稍后重新连接，可切换 NR 运行库后重试",true);break;
                }
                const float gain=muted_?0.0f:volume_.load();audio.setGain(gain);
                const float captureGain=captureAudioMonitoring_?gain:0.0f;
                if(physicalCapture){
                    const auto syncMode=unsigned(options.settings.audioSync);
                    const int offset=options.settings.audioOffsetMs;
                    const bool resumeVideo=captureSource.videoFallbackNeeded();
                    const bool recoverAudio=captureSource.audioRecoveryNeeded();
                    const bool applyGain=captureSource.driverAudioGainNeeded(captureGain);
                    if(resumeVideo||recoverAudio||applyGain){
                        if(resumeVideo||recoverAudio){
                            drainLivePresentation();
                            if(!ring.drainQueue()){status(L"采集恢复时GPU排空失败",true);break;}
                        }
                        if(!queueCaptureWork(CaptureWork::Maintenance,[=](source::CaptureCardSource& capture){
                            if(resumeVideo&&!capture.resumeDirectShowVideo())return false;
                            if(recoverAudio)capture.recoverAudio(captureGain,syncMode,offset,true);
                            if(applyGain)capture.setAudioGain(captureGain);
                            return capture.info().opened;
                        }))break;
                        continue;
                    }
                    captureSource.setAudioSync(syncMode,offset);
                    captureSource.setVerticalFlip(options.settings.captureFlipVertical);
                    const bool available=captureSource.setAudioGain(captureGain);
                    const auto audioState=captureSource.audioState();
                    std::lock_guard lock(mutex_);
                    snapshot_.audioAvailable=available;snapshot_.captureAudio=audioState;
                    snapshot_.audioInputChannels=audioState.inputChannels;snapshot_.audioOutputChannels=audioState.outputChannels;
                }
#ifdef VEYRA_ENABLE_REMOTEPLAY
                if(remote){remote->setAudioGain(gain);remote->setAudioSync(unsigned(options.settings.audioSync),options.settings.audioOffsetMs);
                    const auto state=remote->audioState();const auto session=remote->sessionSnapshot();const auto rates=remote->rates();
                    std::lock_guard lock(mutex_);snapshot_.audioAvailable=state.available;snapshot_.captureAudio=state;snapshot_.remotePlayState=int(session.state);snapshot_.remotePlaySkipped=remote->skipped();snapshot_.remoteReceivedFps=rates.receivedFps;snapshot_.remoteDecodedFps=rates.decodedFps;snapshot_.remoteRatesReady=rates.ready;snapshot_.remoteReceived=rates.received;snapshot_.remoteDecoded=rates.decoded;snapshot_.remoteIngressDropped=rates.ingressDropped;}
#endif
#ifdef VEYRA_ENABLE_MOONLIGHT
                if(moon){moon->setAudioGain(gain);moon->setAudioSync(unsigned(options.settings.audioSync),options.settings.audioOffsetMs);
                    const auto state=moon->audioState();
                    std::lock_guard lock(mutex_);snapshot_.audioAvailable=state.available;snapshot_.captureAudio=state;}
#endif
#ifdef VEYRA_ENABLE_XBOX
                if(xb){xb->setAudioGain(gain);xb->setAudioSync(unsigned(options.settings.audioSync),options.settings.audioOffsetMs);
                    const auto state=xb->audioState();
                    std::lock_guard lock(mutex_);snapshot_.audioAvailable=state.available;snapshot_.captureAudio=state;}
#endif
                if (liveScreenshot.active()) {
                    if (auto result = liveScreenshot.poll()) publishScreenshot(*result);
                    presenter->setCapture(liveScreenshot.needsFrame() ? &capturesWithScreenshot : &captures_);
                }
                // Playing video and capture share the presenter's asynchronous
                // readback. Paused file frames and still-image export use the
                // current graph output, including the still image's alpha.
                std::wstring save;sink::HdrScreenshotMode saveHdrMode=sink::HdrScreenshotMode::AutoSdr;EnhancementSettings requested;std::optional<ChainRuntimeOrder> requestedOrder;
                {std::lock_guard lock(mutex_);requested=desired_;requestedOrder=desiredNodeOrder_;
                 if(isImage)requested.multiplier=1;
                 if(saveRevision_&&(snapshot_.rejectedRevision==saveRevision_||requested.revision>saveRevision_))savePath_.clear();
                 if(!savePath_.empty()&&hasOutput&&!liveScreenshot.active()&&(!paused_||isImage||!graph->areaFgActive()||pauseReached())&&
                    (!saveRevision_||snapshot_.applied.revision==saveRevision_)&&
                    ((!paused_&&!isImage)||(!refreshPausedFrame_&&requestedOrder==options.nodeOrder&&
                        requested.sameActiveVideoParameters(snapshot_.applied)))){save.swap(savePath_);saveHdrMode=saveHdrMode_;}
                 if(savePath_.empty())saveRevision_=0;}
                if (!save.empty() && (isCapture || (!isImage && !paused_))) {
                    const float hdrPeakNits = graph->sourceColor().isHdrPath()
                        ? pipeline::hdrToneMapPeak(graph->sourceColor()).nits
                        : 1000.0f;
                    liveScreenshot.request(std::move(save), saveHdrMode, hdrPeakNits);
                    presenter->setCapture(&capturesWithScreenshot);
                } else if(!save.empty()){try{sink::RgbaImage result;auto e=std::filesystem::path(save).extension().wstring();for(auto& c:e)c=towlower(c);
                    const auto saved=[this](const std::wstring& path,const std::wstring& secondaryPath,bool convertedToSdr,const std::wstring& message){
                        {std::lock_guard lock(mutex_);snapshot_.savedFramePath=path;snapshot_.savedFrameSecondaryPath=secondaryPath;snapshot_.savedFrameConvertedToSdr=convertedToSdr;}
                        status(message);
                    };
                    if(!areaNewest)drainLivePresentation();     // else nothing moves until the pause ends
                    if(graph->hdrOutput()){
                        const float hdrPeakNits = graph->sourceColor().isHdrPath()
                            ? pipeline::hdrToneMapPeak(graph->sourceColor()).nits
                            : 1000.0f;
                        const auto hdrRes = sink::saveHdrFrame(save, ctx, ring, graph->videoFrameResource(out.videoSlot), saveHdrMode, hdrPeakNits);
                        if(hdrRes.saved){
                            const std::wstring msg = !hdrRes.secondaryPath.empty()
                                ? (L"SDR 与 HDR 截图已保存：" + hdrRes.primaryPath)
                                : (hdrRes.convertedToSdr ? (L"HDR 截图已转为 SDR 并已保存：" + hdrRes.primaryPath)
                                                         : (L"HDR截图已保存：" + hdrRes.primaryPath));
                            saved(hdrRes.primaryPath, hdrRes.secondaryPath, hdrRes.convertedToSdr, msg);
                        } else status(L"HDR截图保存失败，请查看日志",false);
                    }else if(!sink::readRgba8(ctx,ring,graph->videoFrameResource(out.videoSlot),result)||!sink::saveImage(save,result,e==L".jpg"||e==L".jpeg",isImage?sink::ImageAlpha::Preserve:sink::ImageAlpha::Opaque))status(L"保存失败（目标文件可能已存在），播放已保留",false);else{saved(save,{},false,L"图片已保存："+save);veyra::log::info("image-save",std::format("saved extent={}x{} revision={}",gd.workWidth,gd.workHeight,options.settings.revision));}}
                    catch(const std::exception& e){veyra::log::warn("image-save",std::format("save exception; retaining session: {}",e.what()));status(L"保存异常，播放已保留；可再次保存",false);}}
                if(captureStarting||capturePreparation.pending()||(!paused_&&retiredCapturePreview)){
                    // Audio settings may be edited while the model is loading.
                    // Route the video request to the background graph below,
                    // rather than rebuilding it in the synchronous settings path.
                    if(startupRequest&&startupRequest->settings.revision!=requested.revision)
                        capturePreparation.cancel();
                    options.settings.audioSync=requested.audioSync;
                    options.settings.audioOffsetMs=requested.audioOffsetMs;
                    options.settings.captureFlipVertical=requested.captureFlipVertical;
                    requested=options.snapshot();
                    requestedOrder=options.nodeOrder;
                }
                if(requested.revision==options.settings.revision&&requested!=options.settings){
                    options.settings.audioSync=requested.audioSync;options.settings.audioOffsetMs=requested.audioOffsetMs;
                    captureSource.setAudioSync(unsigned(requested.audioSync),requested.audioOffsetMs);
                    // Audio ingress is negotiated when the capture graph is
                    // built: record it now and tell the user a reconnect applies
                    // it instead of pretending it is already live.
                    if(requested.captureAudio!=options.settings.captureAudio){
                        options.settings.captureAudio=requested.captureAudio;
                        captureSource.setAudioIngress(unsigned(requested.captureAudio));
                        status(L"采集音频模式已记录；重新连接采集卡后生效",false);
                    }
                    // The manual capture flip is applied per sample on the
                    // DirectShow callback thread, so it is a live edit.
                    if(requested.captureFlipVertical!=options.settings.captureFlipVertical){
                        options.settings.captureFlipVertical=requested.captureFlipVertical;
                        captureSource.setVerticalFlip(requested.captureFlipVertical);
                        status(requested.captureFlipVertical?L"采集画面已上下翻转（仅影响本机采集画面）":L"采集画面方向已恢复",false);
                    }
                    // The video-pin allocator is created while the graph is
                    // built: record the mode now and let the reconnect below
                    // (or the next connect) apply it.
                    if(requested.captureBuffer!=options.settings.captureBuffer){
                        options.settings.captureBuffer=requested.captureBuffer;
                        captureSource.setBufferMode(unsigned(requested.captureBuffer));
                        status(L"设备缓冲模式已记录；重新连接采集卡后生效",false);
                    }
                    std::lock_guard lock(mutex_);snapshot_.applied=options.snapshot();snapshot_.applying=desired_!=snapshot_.applied;
                    veyra::log::info("settings",std::format("Audio applied videoRevision={} mode={} offsetMs={} (video history retained)",requested.revision,unsigned(requested.audioSync),requested.audioOffsetMs));
                }
                const auto previous=options.snapshot();const auto previousDesc=gd;const auto previousOrder=options.nodeOrder;bool transaction=false;
                if(settingsGraphReadyHost){
                    const bool waitForPicture=!paused_&&!isImage&&host100ns()-settingsGraphReadyHost<2'500'000&&
                        presenter->lastPresentCallHost100ns()<settingsGraphReadyHost;
                    if(waitForPicture){requested=previous;requestedOrder=previousOrder;}
                    else settingsGraphReadyHost=0;
                }
                // G1 (2.2.3 plan, revised after review): a change that rebuilds the graph and
                // arrives within 400 ms of the last applied one (a slider drag, quick toggles)
                // waits until the requests pause for 80 ms, at most 300 ms, so one rebuild
                // serves the burst instead of a chain of rebuilds that each stall the picture.
                // Frames keep coming with the old settings meanwhile (nothing is drained or
                // held); a lone change, an in-place change or a paused player applies at once.
                // VEYRA_TEST_SETTINGS_NO_COALESCE=1 disables it.
                static const bool noCoalesce=GetEnvironmentVariableW(L"VEYRA_TEST_SETTINGS_NO_COALESCE",nullptr,0)>0;
                if(requested.revision!=previous.revision&&!noCoalesce&&!paused_&&!isImage&&!rebuildAfterSupersede){
                    const auto nowC=Clock::now();
                    if(requested.revision!=coalesceRevision){coalesceRevision=requested.revision;coalesceChangeAt=nowC;if(coalesceSince==Clock::time_point{})coalesceSince=nowC;}
                    const bool rebuildLike=engine::requiresGraphRebuild(previous,requested)||requestedOrder!=previousOrder;
                    auto prevNoLabC=previous;prevNoLabC.nrModelLab=requested.nrModelLab;
                    const bool onlyNrLabHot=rebuildLike&&requestedOrder==previousOrder&&previous.nr&&requested.nr&&
                        !engine::requiresGraphRebuild(prevNoLabC,requested);
                    const bool burst=settingsChangeAt!=Clock::time_point{}&&nowC-settingsChangeAt<std::chrono::milliseconds(400);
                    if(rebuildLike&&!onlyNrLabHot&&burst&&nowC-coalesceChangeAt<std::chrono::milliseconds(80)&&nowC-coalesceSince<std::chrono::milliseconds(300)){
                        requested=previous;requestedOrder=previousOrder;
                        if(!coalesceLogged){coalesceLogged=true;veyra::log::info("settings","coalescing a burst of graph changes (within 400 ms of the last one); old settings keep running until it pauses for 80 ms, at most 300 ms");}
                    }
                }
                // A saved-on file can open using regular AMD flow while the
                // shader compiles. Promote it through the normal settings
                // transaction after the job finishes, if still requested.
                if(deferredAmdObject){
                    if(!requested.usesAmdObjectFlow(amdNrAdapter))deferredAmdObject=false;
                    else {
                        auto completed=gd;
                        if(prepareAmdObject(completed)){
                            deferredAmdObject=false;
                            if(completed.amdObjectShader){
                                std::lock_guard lock(mutex_);
                                if(desired_.revision==requested.revision&&desired_.revision==previous.revision){
                                    desired_.revision=++nextRevision_;
                                    requested=desired_;
                                    snapshot_.desired=desired_;
                                    snapshot_.applying=true;
                                }
                            }
                        }
                    }
                }
                // Check before draining queues or holding audio. Closing or
                // turning off stays responsive while a cold PSO is compiling.
                // Never defer when completing a superseded rebuild (the old graph
                // has already been torn down; line below falls back to regular AMD
                // flow and sets deferredAmdObject until warmup completes).
                if(!rebuildAfterSupersede&&requested.revision!=previous.revision&&requested.usesAmdObjectFlow(amdNrAdapter)){
                    auto pending=gd;
                    auto pendingOptions=PlayerOptions::from(requested,requestedOrder,&options);
                    describeStages(stageRequest(pendingOptions),pendingOptions.snapshot(),pending);
                    if(!prepareAmdObject(pending)){
                        requested=previous;
                        requestedOrder=previousOrder;
                    }
                }
                if(requested.revision!=previous.revision||rebuildAfterSupersede){
                    const bool completingSupersededSettings=rebuildAfterSupersede;
                    settingsChangeAt=Clock::now();coalesceSince={};coalesceLogged=false;
                    holdFileAudio();
                    finishReset(diagnostics::ResetOutcome::Cancelled);
                    resetStart=resetStageStart=Clock::now();
                    resetRecord=diagnostics::FrameFlowMetrics::ResetRecord{};
                    resetRecord->sessionId=runSessionId;resetRecord->settingsRevision=requested.revision;
                    resetRecord->reason=static_cast<uint8_t>(pipeline::ResetReason::Settings);
                    if(frameFlow)frameFlow->resetLifecycle(*resetRecord);
                    const bool areaLeftOut=areaWaits();areaChangedAt=Clock::now();
                    drainLivePresentation();
                    // Rebuilding the video graph must not tear down a healthy
                    // capture audio endpoint; only the new video mapping is
                    // invalidated here. Audio transport reset is reserved for
                    // an actual pause/stop or input discontinuity.
                    if(physicalCapture)captureSource.videoReset(false);
#ifdef VEYRA_ENABLE_REMOTEPLAY
                    if(remote)remote->videoReset(false);
#endif
#ifdef VEYRA_ENABLE_MOONLIGHT
                    if(moon)moon->videoReset(false);
#endif
#ifdef VEYRA_ENABLE_XBOX
                    if(xb)xb->videoReset(false);
#endif

                    // A drain may outlive several slider notifications. Build
                    // only the latest pending configuration at this boundary.
                    {std::lock_guard lock(mutex_);requested=desired_;requestedOrder=desiredNodeOrder_;}
                    if(requested.revision==previous.revision&&!rebuildAfterSupersede){finishReset(diagnostics::ResetOutcome::Cancelled);continue;}
                    resetRecord->settingsRevision=requested.revision;
                    auto next=PlayerOptions::from(requested,requestedOrder,&options);auto nextDesc=gd;
                    const bool nvidiaAdapter=ctx.adapter().isNvidia;
                    describeStages(stageRequest(next),next.snapshot(),nextDesc);
                    nextDesc.hdrOutput=requested.useHdrPreview(nextDesc.hdrInput,displayHdrActive());
                    bool deblurBudgetVerified=false;
                    // The shared SR timestamp does not separate the two passes of a dual-SR graph.
                    if(!gd.dualSr&&!nextDesc.dualSr&&deblurTimingRevision==previous.revision&&deblurHeadroomFrames>=kDeblurHeadroomFrames&&
                       Clock::now()-deblurTimingAt<=std::chrono::milliseconds(500)&&previousOrder==requestedOrder&&
                       previous.content==requested.content&&gd.hdrOutput==nextDesc.hdrOutput&&
                       gd.srInputWidth==nextDesc.srInputWidth&&gd.srInputHeight==nextDesc.srInputHeight&&
                       gd.srOutputWidth==nextDesc.srOutputWidth&&gd.srOutputHeight==nextDesc.srOutputHeight&&
                       gd.firstSrWidth==nextDesc.firstSrWidth&&gd.firstSrHeight==nextDesc.firstSrHeight){
                        auto baseline=next.snapshot();
                        applyPreviewDeblurFallback(stageRequest(next),nextDesc,ctx.adapter().vendorId,ctx.adapter().deviceId,baseline);
                        deblurBudgetVerified=previous.sameActiveVideoParameters(baseline)||
                            previous.sameActiveVideoParameters(next.snapshot());
                    }
                    std::wstring deblurSafetyWarning;
                    guardPreviewDeblur(next,nextDesc,deblurSafetyWarning,deblurBudgetVerified);
                    const auto nextSettings=next.snapshot();
                    nextDesc.hdrOutput=nextSettings.useHdrPreview(nextDesc.hdrInput,displayHdrActive());
                    const bool waitingForAmdObject=!prepareAmdObject(nextDesc);
                    // Rebuild decision.
                    //  - requiresGraphRebuild(): everything derivable from the
                    //    settings (stages, order, sizes inputs, master switches,
                    //    LUT reference). Verified against the legacy
                    //    field-by-field expression over six settings smoke cases
                    //    (master, settings, fg-only, view, output-cap, rollback)
                    //    with zero disagreements before the legacy list was
                    //    removed.
                    //  - the rest cannot come from the settings alone: the
                    //    effective HDR output depends on the display, the
                    //    extents come from the resolution plan, and a non-NVIDIA
                    //    adapter resolves requested effects differently than the
                    //    settings record.
                    const bool sameFixedNrPlan=gd.nrLayersSizePolicy!=nextDesc.nrLayersSizePolicy&&
                        engine::sameFixedNrAllocation(gd,nextDesc);
                    auto previousShape=previous,nextShape=nextSettings;
                    if(!gd.enableSr&&!nextDesc.enableSr&&!gd.smartSr&&!nextDesc.smartSr){
                        // Native-resolution spatial SR can be selected in the
                        // preset while the resolved graph bypasses the stage.
                        previousShape.sr=nextShape.sr=false;
                    }
                    bool rebuild=rebuildAfterSupersede||engine::requiresGraphRebuild(previousShape,nextShape,sameFixedNrPlan)||previousOrder!=requestedOrder||
                        (nextDesc.amdObjectShader&&!gd.amdObjectShader&&!graph->amdObjectFlowActive());
                    if(gd.hdrOutput!=nextDesc.hdrOutput||
                       (!nvidiaAdapter&&nvidiaOnlyStagesRequested(next.nr,next.sr,next.fg,next.settings,amdNrAdapter))||
                       gd.enableNr!=nextDesc.enableNr||gd.enableSr!=nextDesc.enableSr||gd.enableFg!=nextDesc.enableFg||
                       gd.nrBeforeSr!=nextDesc.nrBeforeSr||
                       gd.workWidth!=nextDesc.workWidth||gd.workHeight!=nextDesc.workHeight||
                       gd.nrWidth!=nextDesc.nrWidth||gd.nrHeight!=nextDesc.nrHeight||
                       (gd.enableNr&&gd.nrLayersExtent!=nextDesc.nrLayersExtent)||
                       gd.flowWidth!=nextDesc.flowWidth||gd.flowHeight!=nextDesc.flowHeight||
                       gd.dualSr!=nextDesc.dualSr||gd.dualSrQuality!=nextDesc.dualSrQuality||gd.firstSrWidth!=nextDesc.firstSrWidth||gd.firstSrHeight!=nextDesc.firstSrHeight||
                       gd.smartSr!=nextDesc.smartSr||gd.smartSrNativeCopy!=nextDesc.smartSrNativeCopy||gd.smartSrBlocked!=nextDesc.smartSrBlocked||
                       gd.srInputWidth!=nextDesc.srInputWidth||gd.srInputHeight!=nextDesc.srInputHeight||
                       gd.srOutputWidth!=nextDesc.srOutputWidth||gd.srOutputHeight!=nextDesc.srOutputHeight)rebuild=true;
                    const auto [areaBefore,shownMs]=areaKept.value_or(std::pair{graph->areaFgActive(),areaShownMs()});
                    areaKept.reset();
                    bool accepted=ring.drainQueue();out={};hasOutput=false;
                    resetRecord->rebuilt=rebuild;
                    markResetStage(diagnostics::ResetStage::Drain);
                    if(stop_)break;
                    if(!accepted){finishReset(diagnostics::ResetOutcome::Failed);status(L"设置切换排空失败，已停止",true);break;}
                    backendRecoveryWarning.clear();
                    const bool prevFgSmoothActive=previous.multiplier==2&&previous.frameGenerationBackend==FrameGenerationBackend::Vfg&&previous.fgSmooth&&previous.content==ContentRate::Capture60To30;
                    const bool reqFgSmoothActive=requested.multiplier==2&&requested.frameGenerationBackend==FrameGenerationBackend::Vfg&&requested.fgSmooth&&requested.content==ContentRate::Capture60To30;
                    const bool preserveWorkingFg=previous.multiplier>1&&requested.multiplier>1&&
                        (previous.frameGenerationBackend!=requested.frameGenerationBackend||previous.multiplier!=requested.multiplier||previous.vfgQuality!=requested.vfgQuality||previous.vfgAutoRegulate!=requested.vfgAutoRegulate||prevFgSmoothActive!=reqFgSmoothActive||previous.vfgPerfOptimized!=requested.vfgPerfOptimized);
                    const bool labChanged=previous.nrModelLab.effective(previous.selectedNrLabModels())!=
                        requested.nrModelLab.effective(requested.selectedNrLabModels());
                    const bool preserveWorkingNr=previous.nr&&requested.nr&&(previous.nrRuntime!=requested.nrRuntime||labChanged);
                    bool hotReloadedNrLab=false;
                    if(accepted&&rebuild&&!rebuildAfterSupersede&&labChanged&&previousOrder==requestedOrder&&
                       previous.nr&&requested.nr&&
                       gd.hdrOutput==nextDesc.hdrOutput&&gd.enableNr==nextDesc.enableNr&&gd.enableFg==nextDesc.enableFg&&
                       gd.nrBeforeSr==nextDesc.nrBeforeSr&&gd.workWidth==nextDesc.workWidth&&gd.workHeight==nextDesc.workHeight&&
                       gd.nrWidth==nextDesc.nrWidth&&gd.nrHeight==nextDesc.nrHeight&&
                       gd.nrLayersExtent==nextDesc.nrLayersExtent&&
                       gd.flowWidth==nextDesc.flowWidth&&gd.flowHeight==nextDesc.flowHeight&&
                       gd.dualSr==nextDesc.dualSr&&gd.dualSrQuality==nextDesc.dualSrQuality&&
                       gd.firstSrWidth==nextDesc.firstSrWidth&&gd.firstSrHeight==nextDesc.firstSrHeight&&
                       gd.smartSr==nextDesc.smartSr&&gd.smartSrNativeCopy==nextDesc.smartSrNativeCopy&&gd.smartSrBlocked==nextDesc.smartSrBlocked&&
                       gd.srInputWidth==nextDesc.srInputWidth&&gd.srInputHeight==nextDesc.srInputHeight&&
                       gd.srOutputWidth==nextDesc.srOutputWidth&&gd.srOutputHeight==nextDesc.srOutputHeight&&
                       !(nextDesc.amdObjectShader&&!gd.amdObjectShader&&!graph->amdObjectFlowActive())){
                        auto prevNoLab=previous;prevNoLab.nrModelLab=nextSettings.nrModelLab;
                        if(!engine::requiresGraphRebuild(prevNoLab,nextSettings)){
                            EngineWatchdog::ScopedGrace hotGrace(watchdog_.get(), 15000, "nr-lab-hot-reload");
                            if(graph->reloadNrModelLab(nextSettings,nextDesc)){
                                hotReloadedNrLab=true;
                                rebuild=false;
                                if(paused_||isImage)refreshPausedFrame_=true;
                            }
                        }
                    }
                    if(accepted&&rebuild){
                        // Reuse the capture startup worker for hot changes on
                        // the same DXGI surface. Keep the card and sound open,
                        // and hand the old graph to the sole provider worker.
                        const bool nextHdr10=nextDesc.hdrOutput&&
                            (nextDesc.enableFg||nextDesc.hdrOutputMode==HdrOutputMode::Hdr10);
                        const bool canPrepareInBackground=(physicalCapture||isScreen)&&!paused_&&!retiredCapturePreview&&
                            !rebuildAfterSupersede&&!xessPresentationRecovery&&!presenter->xessActive()&&
                            !(nextDesc.enableFg&&nextDesc.frameGenerationBackend==FrameGenerationBackend::XeSS)&&
                            gd.hdrOutput==nextDesc.hdrOutput&&graph->hdr10Output()==nextHdr10&&
                            previous.captureCompatible==nextSettings.captureCompatible&&
                            ring.queue()==ctx.directQueue()&&!deblurBudgetVerified;
                        if(canPrepareInBackground){
                            auto rawOptions=rawCaptureOptions(options);
                            auto rawDesc=gd;
                            describeRawCapture(rawOptions,rawDesc);
                            auto rawGraph=std::make_unique<pipeline::EnhanceGraph>(ctx,ring,nullptr);
                            if(rawGraph->initialize(rawDesc,&stop_)&&rawGraph->outputFormat()==graph->outputFormat()){
                                auto old=std::exchange(graph,std::move(rawGraph));
                                if(openPreparedPresenter(rawOptions)){
                                    captureSwitch=CaptureSwitch{options,rawOptions,rawDesc,{}};
                                    options=std::move(rawOptions);gd=std::move(rawDesc);graphBytes=0;
                                    capturePreparation.retire(ctx,ring,std::move(old));
                                    captureStarting=true;startupFallback.reset();startupWarning.clear();startupFailures=0;
                                    rawFirstPresent=lastRawPresent=0;
                                    firstEnhancedRevision=0;
                                    deferredAmdObject=false;
                                    reset=true;pendingResetCause=pipeline::ResetReason::Settings;
                                    finishReset(diagnostics::ResetOutcome::Cancelled);
                                    {std::lock_guard lock(mutex_);snapshot_.captureEnhancementLoading=true;}
                                    log::info("capture-startup",std::format("event=hot-switch revision={} previous={}",requested.revision,previous.revision));
                                    continue;
                                }
                                graph=std::move(old);
                                if(stop_||!openPreparedPresenter(options)){status(L"设置失败且旧资源恢复失败，已停止",true);break;}
                            }
                        }
                        if(!presenter->prepareGraphChange()){finishReset(diagnostics::ResetOutcome::Failed);status(L"设置切换呈现排空失败，已停止",true);break;}
                        // hold GPU clocks through the ~0.5 s rebuild (GpuKeepWarm.h).
                        gfx::GpuKeepWarm keepWarm(ctx.device(),ctx.adapter().vendorId);
                        bool reused=false;
                        const bool mayRetain=recentCacheAllowed&&!isCapture&&!isImage&&
                            RecentGraphCache::eligible(gd)&&RecentGraphCache::effectsOff(nextDesc);
                        if(mayRetain&&recentGraphCache.retain(graph,RecentGraphCache::key(previous,previousOrder,gd),graphBytes)){
                            graph=std::make_unique<pipeline::EnhanceGraph>(ctx,ring,nullptr);
                            graphBytes=0;
                        }else{
                            graph->shutdown();
                            const auto cachedBytes=recentGraphCache.bytes();
                            auto cached=RecentGraphCache::effectsOff(nextDesc)?std::unique_ptr<pipeline::EnhanceGraph>{}:
                                recentGraphCache.take(RecentGraphCache::key(requested,requestedOrder,nextDesc));
                            if(cached){graph=std::move(cached);graphBytes=cachedBytes;reused=true;}
                            else{
                                if(!RecentGraphCache::effectsOff(nextDesc))recentGraphCache.evict("new-enhancement-key");
                                graph=std::make_unique<pipeline::EnhanceGraph>(ctx,ring,recentGraphCache.hasCachedGraph()?nullptr:&coreCache);
                            }
                        }
                        markResetStage(diagnostics::ResetStage::Destroy);
                        rebuildAfterSupersede=false;
                        const bool previousDlssFg=gd.enableFg&&gd.frameGenerationBackend==FrameGenerationBackend::Dlss;
                        const bool nextDlssFg=nextDesc.enableFg&&nextDesc.frameGenerationBackend==FrameGenerationBackend::Dlss;
                        const bool changesCoreKey=gd.nrRuntime!=nextDesc.nrRuntime||previousDlssFg!=nextDlssFg||
                            (nextDlssFg&&(gd.fgMultiplier!=nextDesc.fgMultiplier||gd.dlssgLite!=nextDesc.dlssgLite));
                        // After one cancellation, finish the retry and let it present. A
                        // core key transition also needs to finish: cancelling even before
                        // Init can waste work and extend the upcoming cold restart.
                        if(supersedeRebuilds&&!reused&&!completingSupersededSettings&&!changesCoreKey)graph->setSupersededCheck([this,revision=requested.revision]{
                            std::lock_guard lock(mutex_);return desired_.revision!=revision;});
                        // Cold RTX 50-series PTX JIT (e.g. first-run nvngx_vsr.dll) can block
                        // CreateFeature synchronously for 14-16 s; grant a bounded 35 s init
                        // grace so the 8 s hang watchdog does not misreport it as a deadlock.
                        {
                            EngineWatchdog::ScopedGrace initGrace(watchdog_.get(), 35000, "graph-rebuild");
                            accepted=reused?(graph->applySettings(nextSettings)&&openPreparedPresenter(next)):
                                initializePreview(nextDesc,next,preserveWorkingFg,preserveWorkingNr,deblurBudgetVerified);
                        }
                        keepWarm.stop();
                        const bool superseded=!accepted&&!reused&&graph->supersededAbort();
                        graph->setSupersededCheck({});
                        markResetStage(diagnostics::ResetStage::Create);
                        if(stop_){veyra::log::info("engine","settings rebuild cancelled; skipping rollback on exit");break;}
                        if(superseded){
                            // Not a failure: nothing is rolled back or disabled. The newest
                            // request is built on the next pass (no coalescing wait).
                            ++supersededRebuilds;rebuildAfterSupersede=true;areaKept={areaBefore,shownMs};
                            graph->shutdown();graph=std::make_unique<pipeline::EnhanceGraph>(ctx,ring,&coreCache);graphBytes=0;
                            veyra::log::info("settings",std::format("rebuild for revision={} superseded by a newer request; building the newest settings next (superseded={})",
                                requested.revision,supersededRebuilds));
                            finishReset(diagnostics::ResetOutcome::Cancelled);
                            continue;
                        }
                        if(!accepted){
                            if(!presenter->prepareGraphChange()){status(L"设置恢复呈现排空失败，已停止",true);break;}
                            graph->shutdown();recentGraphCache.evict("build-rollback");
                            graph=std::make_unique<pipeline::EnhanceGraph>(ctx,ring,&coreCache);graphBytes=0;
                            EngineWatchdog::ScopedGrace rollbackGrace(watchdog_.get(), 35000, "graph-rollback");
                            if(!gpu->configureQueue(gd,!isCapture&&!isImage)||!graph->initialize(gd,&stop_)||!openPreparedPresenter(options)){if(!stop_)status(L"设置失败且旧资源恢复失败，已停止",true);break;}
                        }
                    }else if(accepted&&!hotReloadedNrLab)accepted=graph->applySettings(nextSettings,sameFixedNrPlan?&nextDesc:nullptr);
                    if(accepted&&waitingForAmdObject)deferredAmdObject=true;
                    if(rebuild)publishFrameGenerationCapabilities();
                    // A burst may leave another graph pending as this one is
                    // restored or becomes ready. Let playback submit before
                    // the next rebuild so two cold waits cannot join together.
                    if(rebuild&&supersedeRebuilds)settingsGraphReadyHost=host100ns();
                    if(accepted){
                        if(xessPresentationRecovery){backendRecoveryWarning=L"XeSS 呈现失败，已关闭补帧并恢复播放；错误码见日志";xessPresentationRecovery=false;}
                        if(!deblurSafetyWarning.empty()){
                            if(!backendRecoveryWarning.empty())backendRecoveryWarning+=L"；";
                            backendRecoveryWarning+=deblurSafetyWarning;
                        }
                        if(!backendRecoveryWarning.empty()){
                            std::lock_guard lock(mutex_);desired_.rejectVideoRequest(requested,next.snapshot());snapshot_.desired=desired_;snapshot_.rejectedRevision=requested.revision;snapshot_.backendWarning=backendRecoveryWarning;
                        }
                        options=next;gd=nextDesc;transaction=true;pendingSettingsAck=true;reset=true;
                        if(areaBefore||graph->areaFgActive()){
                            // The last decoded picture is not the one on screen: start again from that one,
                            // or, with the graph kept, go on with the pictures it holds.
                            transaction=false;areaPrevious=AreaPrevious{previous,previousOrder,previousDesc};
                            if(rebuild||paused_||areaLeftOut)areaRestart=std::max(0.0,shownMs/1000);else reset=false;
                        }
                        clearFullTierBackoff();clearFgStepState();
                        vfgChosenFgMs=vfgFastFgMs=vfgMixedFgMs=0;vfgChosenAt=0;
                        lastPreviewFgMultiplier=options.fgMultiplier;
                        {
                            std::lock_guard lock(mutex_);
                            snapshot_.fgStepDownActive=false;snapshot_.fgStepDownRequested=options.fgMultiplier;
                            snapshot_.fgStepDownEffective=0;snapshot_.fgStepDownFasterModel=false;
                            snapshot_.fgStepDownMixed=false;snapshot_.fgStepDownAutoRegulate=false;
                            snapshot_.fgStepDownEffectiveVfgQuality=-1;
                            snapshot_.fgStepDownFullMs=-1;snapshot_.fgStepDownBudgetMs=-1;
                        }
                        resetRecord->epoch=0;
                        if(!nvidiaAdapter&&nvidiaOnlyStagesRequested(next.nr,next.sr,next.fg,next.settings,amdNrAdapter))veyra::log::warn("capability",std::format("non-NVIDIA adapter disabled requested settings revision={} nr={} sr={} fgBackend={} flowBackend={}",requested.revision,next.nr,next.sr,frameGenerationBackendName(requested.frameGenerationBackend),opticalFlowBackendName(requested.opticalFlowBackend)));
                    }
                    else {
                        if(areaBefore)areaRestart=std::max(0.0,shownMs/1000);
                        finishReset(diagnostics::ResetOutcome::RolledBack);
                        std::lock_guard lock(mutex_);if(desired_.revision==requested.revision)desiredNodeOrder_=previousOrder;desired_.rejectVideoRequest(requested,previous);snapshot_.desired=desired_;snapshot_.rejectedRevision=requested.revision;snapshot_.applying=desired_!=previous;snapshot_.status=L"设置应用失败，已恢复上一套参数";snapshot_.backendWarning=labChanged?L"NR 模型权重未能应用，已恢复上一套参数；详见诊断日志":requested.nrRuntime!=previous.nrRuntime?L"NR运行版本切换失败，已恢复上一套参数":requested.frameGenerationBackend==FrameGenerationBackend::Vfg&&pipeline::VfgBackend::cudaProcessPoisoned()?(std::wstring(L"VFG 无法在当前进程启用，已恢复上一套参数")+vfgCudaPoisonSuffix):requested.frameGenerationBackend==FrameGenerationBackend::XeSS?L"XeSS 未能启用，已恢复上一套参数":requested.frameGenerationBackend==FrameGenerationBackend::AmdFrc?L"AMD FRC 未能启用（需要 AMD 显卡和驱动自带的 AMF 运行库），已恢复上一套参数":(requested.frameGenerationBackend==FrameGenerationBackend::AmdVfg||(requested.frameGenerationBackend==FrameGenerationBackend::Vfg&&ctx.adapter().vendorId==0x1002))?L"VFG（性能优化版）未能启用（需要 DirectML / ONNX Runtime 与 nvVFXVideoFrameGeneration.dll 运行组件），已恢复上一套参数":
                            requested.frameGenerationBackend==FrameGenerationBackend::Fsr4?L"FSR 4 ML 未能启用（需要支持的 RX 9000 和驱动），已恢复上一套参数":requested.fsrSrVersion==FsrSrVersion::Fsr4&&requested.usesFsrSr()?L"FSR 4 ML 超分未能启用（需要支持的 RX 9000 和驱动），已恢复上一套参数":(requested.sr&&(requested.videoSrQuality==kVideoSrFsr4||(requested.dualSrEnabled&&requested.dualSrQuality==kVideoSrFsr4)))?L"FSR 4 ML 超分（Intel Arc）未能启用，已恢复上一套参数":fsrFrameGeneration(requested.frameGenerationBackend)?L"FSR 3.1 帧生成未能启用，已恢复上一套参数":L"后端切换失败，已恢复上一套参数";}
                }
                // Live uniform update. The revision identifies the graph *shape*
                // (NR/SR/FG/resolution and the colour master switch); colour
                // parameters keep the same revision on purpose, so they must be
                // pushed into the running graph here - no rebuild, no history
                // reset. Without this the panel only took effect after an
                // unrelated rebuild (toggling NR): the "sliders do nothing" report.
                if(requested.revision==previous.revision&&!(requested==previous)){
                    const bool videoChanged=!requested.sameActiveVideoParameters(previous);
                    // applySettings updates descriptors and resets NR history.
                    // A stored-only edit must not call it, even while paused.
                    if(!videoChanged||graph->applySettings(requested)){
                        options=PlayerOptions::from(requested,requestedOrder,&options);
                        if(videoChanged)areaChangedAt=Clock::now();
                        {std::lock_guard lock(mutex_);snapshot_.applied=options.snapshot();snapshot_.applying=desired_!=snapshot_.applied;}
                        veyra::log::info("settings",std::format("{} revision={} colourEnabled={} exposure={:.2f} contrast={:.2f} temperature={:.2f}",videoChanged?"live parameter update":"stored inactive/non-video parameters; GPU untouched",requested.revision,requested.color.enabled?1:0,requested.color.exposure,requested.color.contrast,requested.color.temperature));
                        // Colour lives inside the ingest dispatch, so a paused
                        // frame has no process() call to upload the new tables or
                        // re-run the chain: remember that the cached frame must
                        // be re-rendered before the next present.
                        if(videoChanged&&(paused_||isImage))refreshPausedFrame_=true;
                    }else{
                        std::lock_guard lock(mutex_);if(desired_.revision==requested.revision)desiredNodeOrder_=previousOrder;desired_.rejectVideoRequest(requested,previous);snapshot_.desired=desired_;snapshot_.applying=desired_!=previous;snapshot_.status=L"这套参数需要重建管线，已回到上一套数值";
                    }
                }
                if(stop_)break;
                int track=-1;double trackPosition=0;
                {std::lock_guard lock(mutex_);if(pendingAudioSession_==snapshot_.sessionId)track=pendingAudioTrack_;pendingAudioTrack_=-1;trackPosition=snapshot_.position;}
                bool switchedAudio=false;
                if(track>=0&&audioStarted&&track!=audioPipe.selectedTrack()){
                    const double clock=audio.mediaTimeMs();if(std::isfinite(clock))trackPosition=clock/1000;
                    holdFileAudio();audioPipe.stopThread();
                    const bool changed=audioPipe.selectTrack(track);
                    audioPipe.setPaused(paused_);audioPipe.startThread(&audio,true,std::max(0.0,trackPosition*1000));
                    switchedAudio=true;
                    {std::lock_guard lock(mutex_);snapshot_.selectedAudioTrack=audioPipe.selectedTrack();snapshot_.audioInputChannels=audioPipe.pcmFormat().channels;
                        if(changed)snapshot_.inputAudioBps=0;
                        else snapshot_.backendWarning=L"音轨切换失败，已保留原音轨";
                        if(seekSeconds_.load()<0){snapshot_.seekTarget=trackPosition;++snapshot_.seekRequested;seekSeconds_=trackPosition;}}
                    log::info("audio-track",std::format("requested={} selected={} changed={} positionSeconds={:.3f}",track,audioPipe.selectedTrack(),changed,trackPosition));
                    bufferingGate.rearm(gateNow());   // 换音轨后缓冲会先清空再填，别当成断流
                }
                if(!isImage&&!isCapture&&playbackRate!=requestedPlaybackRate_.load()){
                    playbackRate=requestedPlaybackRate_.load();audioPipe.setPlaybackRate(playbackRate);
                    playbackSpeedLastWall={};cadence.reset();deblurTimingAt={};
                }
                double seek;{std::lock_guard lock(mutex_);seek=seekSeconds_.exchange(-1);if(seek>=0)activeSeekId=snapshot_.seekRequested;}
                if(graph->areaFgActive()&&graph->areaComparing()!=(comparisonMode_!=0)){
                    if(areaRestart<0&&(hasOutput||!areaPackets.empty()))areaRestart=std::max(0.0,areaShownMs()/1000);
                    graph->setAreaComparing(comparisonMode_!=0);
                }
                const double restart=std::exchange(areaRestart,-1);const bool areaJump=seek<0&&restart>=0;
                if(areaJump)seek=restart;
                if (const auto session=source.sharedSession();session&&session->timeshiftEnabled()) {
                    const bool evicted=!paused_&&session->takeTimeshiftOverrun();
                    if (seek>=0||evicted) {
                        const auto window=session->stats();
                        if (window.timeshiftEndSeconds>window.timeshiftStartSeconds) {
                            const double edge=std::max(window.timeshiftStartSeconds,
                                window.timeshiftEndSeconds-std::max(0.25,session->plan().startSeconds));
                            seek=evicted&&seek<0?window.timeshiftStartSeconds:std::clamp(seek,window.timeshiftStartSeconds,edge);
                        } else seek=-1;
                    }
                }
                if(seek>=0&&!isImage&&!isCapture){
                    seekStarted=Clock::now();seekDecoded=0;
                    holdFileAudio();fileAudioAlignPending=true;
                    drainLivePresentation();
                    if(!ring.drainQueue()){status(L"跳转失败",true);break;}
                    const bool jumped=activeSource->seek({static_cast<int64_t>(seek*1000000),1000000});
                    if(!jumped&&areaJump){
                        // The film cannot jump: go on with the next picture instead.
                        veyra::log::warn("area-fg",std::format("cannot go back to {:.3f} s, going on with the next picture",seek));
                        if(cachedFrame)seek=std::max(seek,cachedPacket.pts.toDouble()+.001);
                    }else if(!jumped){
                        const auto session=source.sharedSession();
                        if(!session||!session->timeshiftEnabled()){status(L"跳转失败",true);break;}
                        // The live window can lose its last keyframe at the memory cap.
                        // Keep the receiver alive and let the next keyframe recover it.
                        audioRebuffering=false;
                        continue;
                    }
                    seekDemuxDone=Clock::now();
                    veyra::log::info("seek-latency",std::format("request={} targetSeconds={:.3f} drainAndDemuxMs={:.3f}",activeSeekId,seek,elapsedMs(seekStarted)));
                    initialFileFramePending=false;av_frame_free(&cachedFrame);out={};hasOutput=false;
                    areaPackets.clear();areaTail=0;areaKept.reset();areaOnScreenMs=-1;
                    if(paused_)pauseSettled=true;
                    discardBefore=seek*1000;seekPreviewPending=true;reset=true;pendingResetCause=pipeline::ResetReason::Seek;anchorMs=discardBefore;anchor=Clock::now();lastAudioClockMs=discardBefore;audioClockExhausted=false;audioRebuffering=false;if(audioStarted){audioPipe.setPaused(paused_);if(jumped&&(!switchedAudio||std::abs(seek-trackPosition)>.001))audioPipe.requestSeek(discardBefore);}
                    if(frameFlow)frameFlow->resetPace();
                    if(presenter)presenter->resetScanoutPace();
                    bufferingGate.rearm(gateNow());   // 跳转后同理：先清空再填
                }
                if(!paused_)pauseSettled=false;
                if(!transaction&&((paused_&&!seekPreviewPending)||(isImage&&hasOutput))){
                    if(graph->areaFgActive()&&!hasOutput&&cachedFrame){
                        // Paused before the first picture came out: start again like after a jump.
                        areaRestart=std::max(0.0,areaShownMs()/1000);continue;
                    }
                    // A pause begins with area frame generation: the batch being shown ends, the others wait.
                    if(paused_&&!pauseReached()&&graph->areaFgActive()&&liveScheduler&&liveScheduler->occupancy()){
                        const auto finishStarted=Clock::now();
                        const double finishMs=1000.0/gd.fgAreaSourceFps/playbackRate+kPauseFinishGraceMs;
                        areaPausing=true;
                        while(!fileAwaitingVideo&&!areaShown&&liveScheduler->occupancy()&&!liveScheduler->failed()&&paused_&&!stop_&&seekSeconds_<0&&elapsedMs(finishStarted)<finishMs){
                            advanceLive();if(!areaShown&&liveScheduler->occupancy())waitLive();
                        }
                        areaPausing=false;const auto shown=std::exchange(areaShown,std::nullopt);
                        loopTrace.excludeIdle(Clock::now()-finishStarted);
                        if(!paused_||stop_||seekSeconds_>=0||liveScheduler->failed())continue;
                        if(!shown){
                            // Paused before anything of them was shown: back to the picture on screen, or
                            // to the first one waiting.
                            const double interval=1000.0/gd.fgAreaSourceFps,first=out.ptsMs-(std::max(1u,liveScheduler->occupancy())-1)*interval;
                            areaRestart=std::max(0.0,(areaOnScreenMs>=0?areaOnScreenMs:first)/1000);continue;
                        }
                        if(liveScheduler->occupancy()){areaNewest=std::move(out);out=*shown;}
                        cadence.reset();resetDisplayLock();pauseSettled=true;
                    }
                    // A pause begins: show the frames already prepared at their own time, then stop
                    // picture and sound together. The still picture is always the last prepared
                    // frame (the texture of the frame on screen may already be reused), so dropping
                    // the queue skipped up to two frames and left position and sound behind it.
                    if(paused_&&!pauseReached()){
                        if(liveScheduler&&liveScheduler->occupancy()&&!fileAwaitingVideo){
                            const auto finishStarted=Clock::now();
                            const double finishMs=pauseFinishWaitMs(out.ptsMs,nowMs(),playbackRate);
                            while(liveScheduler->occupancy()&&!liveScheduler->failed()&&paused_&&!stop_&&seekSeconds_<0&&elapsedMs(finishStarted)<finishMs){
                                advanceLive();if(liveScheduler->occupancy())waitLive();
                            }
                            loopTrace.excludeIdle(Clock::now()-finishStarted);
                            // A failed queue is handled at the top of the loop, like during playback.
                            if(!paused_||stop_||seekSeconds_>=0||liveScheduler->failed())continue;
                        }
                        pauseSettled=true;
                    }
                    // A parameter change while paused (or on a still image) only
                    // reaches the picture if the cached source frame is pushed
                    // through the graph again: the grade is fused into the ingest
                    // dispatch, so nothing else would upload the new tables.
                    // NR inference reuse is a realtime-preview strategy only: the
                    // paused picture must be a fully inferred frame, so a reused
                    // last frame is re-rendered once when the pause begins.
                    // Not with area frame generation: that picture went in long ago.
                    if(!wasPaused&&graph->nrReuseActive()&&!graph->areaFgActive()){
                        const bool reusedLast=graph->nrReuseLastFrameReused();
                        if(reusedLast)refreshPausedFrame_=true;
                        veyra::log::info("nr-reuse",std::format("pause began lastFrameReused={}{}",reusedLast,reusedLast?"; re-rendering it with full inference":""));
                    }
                    if(refreshPausedFrame_){
                        refreshPausedFrame_=false;
                        if(graph->areaFgActive()&&hasOutput){areaRestart=std::max(0.0,out.ptsMs/1000);continue;}
                        if(cachedFrame){
                            pipeline::EnhanceGraph::FrameOutputs refreshed;
                            const double refreshPtsMs=cachedPacket.pts.toDouble()*1000.0;
                            if(graph->process(cachedFrame,refreshPtsMs,true,refreshed,cachedPacket.sequence,&cachedPacket.colorInfo,&cachedPacket.hardwareSurface,false,{},0,true,{},cachedPacket.doviEl,&cachedPacket.doviP7)){
                                out=refreshed;
                                hasOutput=true;
                                // Custom: the still frame is re-presented below, so
                                // keep its Dolby Vision level 1 alongside it.
                                presenter->setFrameDovi(cachedPacket.dovi);
                                {std::lock_guard lock(mutex_);++snapshot_.pausedFrameRefreshes;}
                                veyra::log::info("settings",std::format("paused frame re-rendered with the new parameters ptsMs={:.3f}",refreshPtsMs));
                            }else{
                                veyra::log::warn("settings","paused frame re-render failed; keeping the previous output");
                            }
                        }
                    }
                    if(!areaNewest)drainLivePresentation();
                    if(!wasPaused){holdFileAudio();if(frameFlow)frameFlow->resetPace();if(presenter)presenter->resetScanoutPace();if(physicalCapture)captureSource.videoReset();
#ifdef VEYRA_ENABLE_REMOTEPLAY
                    if(remote)remote->videoReset();
#endif
#ifdef VEYRA_ENABLE_MOONLIGHT
                    if(moon)moon->videoReset();
#endif
#ifdef VEYRA_ENABLE_XBOX
                    if(xb)xb->videoReset();
#endif
}
                    presenter->cancelReflexInput();
                    if(audioStarted)audioPipe.setPaused(true);wasPaused=true;
                    const bool referencesValid=hasOutput&&out.batch.count&&out.batch.frames[out.batch.count-1].lease&&out.batch.frames[out.batch.count-1].lease->referencesValid;
                    if(hasOutput&&!presenter->present(ctx,ring,*graph,out.videoSlot,false,referencesValid,comparisonMode_,comparisonBase_,comparisonSplit_,out.batch.identity,previewView(),-1,true)){if(recoverXessPresentation())continue;status(L"画面呈现失败",true);break;}
                    if(hasOutput&&graph->resolveGeneration(out))completeReset(out.batch.identity);
                    // Poll live view/size changes at 50 ms; unchanged flip
                    // buffers are retained without commands or another Present.
                    // Control calls (resume, seek, settings, view, save, stop)
                    // wake this wait at once instead of after the full poll.
                    const auto idleStarted=Clock::now();
                    idleWake_.waitFor(std::chrono::milliseconds(refreshPausedFrame_?1:50));
                    loopTrace.excludeIdle(Clock::now()-idleStarted);
                    continue;
                }
                if(wasPaused&&!paused_){holdFileAudio();audioRebuffering=false;if(audioStarted)audioPipe.setPaused(false);anchor=Clock::now();anchorMs=out.ptsMs;if(!graph->areaFgActive()||!hasOutput){reset=true;pendingResetCause=pipeline::ResetReason::PauseResume;}if(areaNewest){out=std::move(*areaNewest);areaNewest.reset();areaResumedAt=Clock::now();}wasPaused=false;resetDisplayLock();if(frameFlow)frameFlow->resetPace();if(presenter)presenter->resetScanoutPace();}
                // Backpressure before reading the capacity-one source mailbox:
                // when a lease frees we consume the newest available sample.
                if(liveScheduler&&!transaction){
                    const auto enhancementPending=[&]{
                        // A jump while paused shows one picture. Preparing the next one as well made
                        // that the still picture, one frame past the position.
                        if(paused_&&seekPreviewPending&&liveScheduler->occupancy()>=1)return true;
                        const bool fgRunning=options.fg;
                        if(presentationEffective.enabled&&!fgRunning&&(isCapture||!fileAwaitingVideo)&&liveScheduler->occupancy()>=1)return true;
                        // Explicit VSync, live, no generation: throttle only before the
                        // read. A frame read while the display queue is full would wait
                        // there a refresh; waiting first lets the mailbox hand over a
                        // newer frame instead (latency-min B3).
                        if(isCapture&&presentationPaced&&(!fgRunning||liveDisplayCapacityStalled)){
                            if(liveScheduler->occupancy()>=1||!presenter->presentationReady())return true;
                            liveDisplayCapacityStalled=false;
                        }
                        // Live sources: never stack a second frame behind one the GPU
                        // is still enhancing. When NR/SR cost more than one source
                        // interval, a second queued frame doubled capture-to-present
                        // latency (3 NR layers at 1440p60: 49 ms for 20 ms of GPU
                        // work); waiting and then taking the newest mailbox sample
                        // keeps it at one GPU pass. However, once a sole FG batch's
                        // real-frame videoFence has finished (only CUDA/FG subframes
                        // remain) and GPU load is within budget, allow bounded early
                        // CPU read/upload/record overlap to eliminate the 1.8-2.5 ms
                        // inter-frame bubble at 80-90% GPU load.
                        if(isCapture&&!(fgRunning&&presentSinkFrameGeneration(options.settings.frameGenerationBackend)&&(xessStackedReads||xessPresentAfterReady))&&!pendingCompletions.empty()){
                            // Only while the whole group fits its interval (2.2.3 stabilisation):
                            // at or over the budget, reading the next frame early stacked its base
                            // work behind the running FG, every following pair started later, and
                            // all generated frames expired (VFG High 2X 1080p60 replay: P95 17-19 ms
                            // on 16.7 ms, 2.2.2 110 fps with 15 expired; with early ingest 60 fps,
                            // ~60 expired per second at 88% GPU). 2.2.2 always waited here.
                            // Native CUDA VfgBackend shares one NvVFX_Handle per tier and a
                            // 2-slot D3D12/CUDA input ring; never overlap a new capture pair
                            // ahead of an in-flight VFG pair (matches 2.2.2).
                            const bool earlyIngestAllowed=fgRunning&&!presentSinkFrameGeneration(options.settings.frameGenerationBackend)&&
                                options.settings.frameGenerationBackend!=FrameGenerationBackend::Vfg&&
                                pendingCompletions.size()==1&&liveScheduler->occupancy()<2&&!fgBudget.limited()&&
                                lastNominalPhaseInterval100ns>0&&fgBudget.sustainableForInterval(host100ns(),lastNominalPhaseInterval100ns,0.0,0.0)&&
                                pendingCompletions[0]->output.videoFenceObject&&
                                pipeline::fenceComplete(pendingCompletions[0]->output.videoFenceObject.Get(),pendingCompletions[0]->output.videoFenceValue);
                            return !earlyIngestAllowed;
                        }
                        // File playback (2.2.3 stabilisation P0-6): never queue more than one
                        // source interval of GPU work. 2.2.2 stacked a second group behind the
                        // executing one (4K VFG High 3X: ready P95 56-58 ms, ~1.7 intervals),
                        // the case in which every other program starved worst; the audio
                        // clock does not need that depth - the next frame is read and enhanced
                        // a little later within its interval, as capture already does.
                        if(fileGpuQueueBound&&!isCapture&&!isImage&&!pendingCompletions.empty()){
                            const double fps=activeSource->info().averageFps*playbackRate;
                            const auto now=host100ns();
                            const auto nextCost=options.fg?fgBudget.predicted(now,false):fgBudget.baseCost(now);
                            if(fileAwaitingVideo||!nextCost||!std::isfinite(fps)||fps<=1.0)
                                return std::any_of(pendingCompletions.begin(),pendingCompletions.end(),
                                    [](const auto& pending){return !pending->output.gpuComplete();});
                            const double intervalMs=1000.0/fps;
                            int64_t finish=0;
                            for(const auto& previous:pendingCompletions){
                                if(previous->output.gpuComplete())continue;
                                const auto began=std::chrono::duration_cast<std::chrono::nanoseconds>(previous->processStart.time_since_epoch()).count()/100;
                                const auto cost=previous->output.fgEvaluated?fgBudget.predicted(now,previous->output.historyReset||previous->output.fgRecovery):fgBudget.baseCost(now);
                                if(!cost)return true;
                                finish=std::max({finish,began,previous->predictedGpuStart100ns})+int64_t(*cost*10000);
                            }
                            if(finish!=0){
                                const double outstanding=double(std::max<int64_t>(0,finish-now))/10000;
                                // Measured work can overlap by a short tail, up to 4 ms.
                                const double overlapMargin=std::min(4.0,intervalMs*0.25);
                                if(outstanding>std::max(overlapMargin,intervalMs-*nextCost))return true;
                            }
                        }
                        return false;
                    };
                    const auto leaseWaitStart=Clock::now();
                    std::optional<Clock::time_point> displayCapacityWaitStart;
                    Clock::time_point nextDisplayCapacityProbe{};
                    liveScheduler->setCapacity(areaDepth());
                    while((liveScheduler->full()||!graph->nextFrameSlotAvailable()||enhancementPending())&&!stop_&&(!paused_||seekPreviewPending)&&!liveScheduler->failed()){
                        networkTick();
                        advanceLive();if(seekSeconds_>=0)break;
                        if(liveScheduler->occupancy()==0&&!graph->nextFrameSlotAvailable()&&elapsedMs(leaseWaitStart)>2000){status(L"等待输出纹理释放超时",true);stop_=true;break;}
                        if(liveScheduler->full()||!graph->nextFrameSlotAvailable()||enhancementPending()){
                            const auto idleStart=Clock::now();
                            // Only the display queue is outstanding: wake on its latency object
                            // (acquiring it) instead of a 1 ms poll.
                            if(isCapture&&presentationPaced&&liveScheduler->occupancy()==0&&pendingCompletions.empty()&&graph->nextFrameSlotAvailable()){
                                if(presenter->waitPresentationReady(1)){
                                    displayCapacityWaitStart.reset();
                                }else if(cardCapacityRecovery&&!paused_){
                                    const auto now=Clock::now();
                                    if(!displayCapacityWaitStart){
                                        displayCapacityWaitStart=now;
                                        nextDisplayCapacityProbe=liveDisplayCapacityStalled?now:now+liveDisplayCapacityRetry;
                                    }
                                    const bool timedOut=now-*displayCapacityWaitStart>=liveDisplayCapacityTimeout;
                                    if(now>=nextDisplayCapacityProbe||(!liveDisplayCapacityStalled&&timedOut)){
                                        if(presenter->recoverPresentationCapacity()){
                                            displayCapacityWaitStart.reset();
                                        }else if(!liveDisplayCapacityStalled&&timedOut){
                                            liveDisplayCapacityStalled=true;
                                            log::warn("pacing","live DXGI capacity timed out before reading a frame");
                                        }
                                        nextDisplayCapacityProbe=now+(liveDisplayCapacityStalled?liveDisplayCapacityTimeout:liveDisplayCapacityRetry);
                                    }
                                }
                            }else{
                                displayCapacityWaitStart.reset();
                                waitLive();
                            }
                            loopTrace.excludeIdle(Clock::now()-idleStart);
                        }
                        std::lock_guard lock(mutex_);if(desired_.revision!=options.settings.revision)break;
                    }
                    if(stop_||seekSeconds_>=0||(paused_&&!seekPreviewPending)||liveScheduler->failed()||liveScheduler->full()||!graph->nextFrameSlotAvailable()||enhancementPending())continue;
                }
                if(graph->autoNrPoolReady()&&frameFlow&&!transaction&&!paused_){
                    const auto now=host100ns();
                    if(autoNrRevision!=options.settings.revision||autoNrControl.level()!=graph->autoNrLevel()){
                        autoNrControl.reset(now,graph->autoNrLevel());autoNrRevision=options.settings.revision;
                    }
                    if(reset)autoNrControl.discardObservations(now);
                    const auto timing=frameFlow->snapshot(now,false).enhancementProcessing;
                    const bool nrBudgetHalf=isCapture&&isCaptureHalfRate(options.settings.content)&&CaptureHalfRate::supported(activeSource->info().averageFps);
                    const bool nrBudgetDedup=isCapture&&!isImage&&!legacyCadence&&dedupContent(options.settings.content);
                    const double effectiveNrFps=nrBudgetDedup&&contentDedup.contentFps()>0.01?contentDedup.contentFps():
                        activeSource->info().averageFps*(nrBudgetHalf?0.5:1.0)*playbackRate;
                    const double budget=std::isfinite(effectiveNrFps)&&effectiveNrFps>0?800.0/effectiveNrFps:0;
                    const auto next=autoNrControl.observe(now,timing.p95,timing.samples,budget);
                    if(now>=autoNrLogAt){
                        veyra::log::info("nr-auto",std::format("level={} budgetMs={:.3f} p95Ms={:.3f} samples={} reason=observe",
                            AutoNrController::percent(graph->autoNrLevel()),budget,timing.p95.value_or(0),timing.samples));
                        autoNrLogAt=now+10000000;
                    }
                    if(next){
                        const auto started=Clock::now();
                        // Finish submitted pictures in order. Cancel would drop
                        // real frames and conceal the switch gap.
                        while(liveScheduler&&liveScheduler->occupancy()&&!stop_&&!paused_&&seekSeconds_<0&&!liveScheduler->failed()){
                            advanceLive();if(liveScheduler->occupancy())waitLive();
                        }
                        if(stop_||paused_||seekSeconds_>=0)continue;
                        if((liveScheduler&&liveScheduler->failed())||!ring.drainQueue()){
                            status(L"自动NR切档排空失败",true);break;
                        }
                        pollCompletions();pendingCompletions.clear();out={};hasOutput=false;
                        if(!graph->selectAutoNrLevel(*next)){
                            veyra::log::error("nr-auto","normal playback switch refused after draining presentation leases");
                            status(L"自动NR切档失败",true);break;
                        }
                        autoNrControl.discardObservations(host100ns());
                        veyra::log::info("nr-auto",std::format("level={} budgetMs={:.3f} p95Ms={:.3f} reason={} boundaryMs={:.3f} cancelledJobs={}",
                            AutoNrController::percent(*next),budget,timing.p95.value_or(0),timing.p95.value_or(0)>budget?"over-budget":"sustained-headroom",
                            elapsedMs(started),presentationCancelledJobs.load()));
                    }
                }
                // NR inference reuse, Auto: a level change is a scheduling choice
                // inside the graph, so nothing drains or rebuilds (AutoNrReuseController).
                if(graph->nrReuseAutomatic()&&frameFlow&&!transaction&&!paused_){
                    const auto now=host100ns();
                    if(nrReuseRevision!=options.settings.revision||nrReuseControl.level()!=graph->nrReuseLevel()){
                        nrReuseControl.reset(now,graph->nrReuseLevel());nrReuseRevision=options.settings.revision;
                    }
                    if(reset)nrReuseControl.discardObservations(now);
                    const auto flow=frameFlow->snapshot(now,false);
                    std::optional<double> nrMs;
                    for(auto stage:{diagnostics::GpuStage::NrLayer0,diagnostics::GpuStage::NrLayer1,diagnostics::GpuStage::NrLayer2,diagnostics::GpuStage::NrLayer3}){
                        const auto& a=flow.gpuTiming[size_t(stage)];
                        // Reused frames add zero-length samples, so the mean is per
                        // source frame; the P95 is the cost of one inference.
                        if(a.samples&&a.p95&&std::isfinite(*a.p95))nrMs=nrMs.value_or(0)+*a.p95;
                    }
                    const bool reuseBudgetHalf=isCapture&&isCaptureHalfRate(options.settings.content)&&CaptureHalfRate::supported(activeSource->info().averageFps);
                    const bool reuseBudgetDedup=isCapture&&!isImage&&!legacyCadence&&dedupContent(options.settings.content);
                    const double effectiveReuseFps=reuseBudgetDedup&&contentDedup.contentFps()>0.01?contentDedup.contentFps():
                        activeSource->info().averageFps*(reuseBudgetHalf?0.5:1.0)*playbackRate;
                    const double budget=std::isfinite(effectiveReuseFps)&&effectiveReuseFps>0?800.0/effectiveReuseFps:0;
                    const auto& timing=flow.enhancementProcessing;
                    if(const auto next=nrReuseControl.observe(now,timing.mean,timing.samples,nrMs,budget)){
                        graph->setNrReuseLevel(*next);
                        veyra::log::info("nr-reuse",std::format("auto level={} framesPerReuse={} meanMs={:.3f} nrMs={:.3f} budgetMs={:.3f} samples={}",
                            *next,pipeline::NrReuseScheduler::framesPerReuse(*next),timing.mean.value_or(0),nrMs.value_or(0),budget,timing.samples));
                    }else if(now>=nrReuseLogAt){
                        veyra::log::info("nr-reuse",std::format("auto observe level={} meanMs={:.3f} nrMs={:.3f} budgetMs={:.3f} samples={} reused={}",
                            graph->nrReuseLevel(),timing.mean.value_or(0),nrMs.value_or(0),budget,timing.samples,graph->metrics().nrReuseFrames));
                        nrReuseLogAt=now+100000000;
                    }
                }
                // XeSS (XeLL) needs beginSourceInput before source read; native
                // NVIDIA Reflex sleeps + stamps SIMULATION_START only AFTER a real
                // live capture sample has arrived so idle wait time (up to 16 ms)
                // never inflates Reflex's simulated CPU frame time.
                const auto reflexStallUs=isCapture?uint64_t(std::max(6000.0,0.6e6/std::clamp(activeSource->info().averageFps,10.0,500.0))):0;
                const bool deferReflexToArrival=isCapture&&!presenter->xessActive();
                if(!deferReflexToArrival&&!presenter->beginSourceInput(reflexStallUs)){status(L"XeSS input timing failed",true);break;}
                const auto decodeStart=Clock::now();
                loopTrace.mark("controlAndSchedule");
                if(injectSourceGap&&frames>=12){
                    if(!sourceGapUntil){sourceGapUntil=Clock::now()+std::chrono::milliseconds(400);veyra::log::info("capture-test","inject 400ms Waiting before next source read");}
                    if(Clock::now()<*sourceGapUntil){advanceLive();publishWaitingProgress();waitLive();continue;}
                }
                pipeline::FramePacket pkt;const AVFrame* frame=imageFrame;bool areaTailPicture=false;
                if(cachedFrame&&((initialRemoteFramePending||initialFileFramePending)||(transaction&&(!isCapture||paused_)))){frame=cachedFrame;pkt=cachedPacket;initialRemoteFramePending=false;initialFileFramePending=false;}
                else if(!isImage){
                    auto rs=readSource(pkt,&frame);
                    // Keep the accepted transaction and rollback state alive until
                    // the next real capture sample arrives. Never bind old PTS to now.
                    while(transaction&&isCapture&&rs==source::SourceReadStatus::Waiting&&!stop_){
                        if(physicalCapture&&captureSource.videoFallbackNeeded())break;
                        if(paused_&&cachedFrame){frame=cachedFrame;pkt=cachedPacket;rs=source::SourceReadStatus::Frame;break;}
                        const auto idleStart=Clock::now();
                        advanceLive();publishWaitingProgress();waitLive(true);rs=readSource(pkt,&frame);
                        loopTrace.excludeIdle(Clock::now()-idleStart);
                    }
                    if(stop_)break;
                    if(rs==source::SourceReadStatus::Waiting){if(isScreen){std::lock_guard lock(mutex_);snapshot_.sourceNotice=screenSource.status();}const auto idleStart=Clock::now();advanceLive();publishWaitingProgress();waitLive(true);loopTrace.excludeIdle(Clock::now()-idleStart);continue;}
                    if(rs==source::SourceReadStatus::Frame){areaTail=0;areaSteady(pkt);}
                    else if(rs==source::SourceReadStatus::Eos&&cachedFrame&&graph->areaFgActive()&&!graph->areaComparing()&&areaTail<pipeline::EnhanceGraph::areaDelay()){
                        // The last pictures come out once as many have followed them: send the last one
                        // again. The repeats themselves never come out.
                        ++areaTail;areaTailPicture=true;
                        frame=cachedFrame;pkt=cachedPacket;++pkt.sequence;pkt.flags&=~pipeline::historyBreakingFlags();
                        pkt.pts={pkt.pts.to100ns()+liveSourceInterval100ns(pkt.duration,activeSource->info().averageFps),10000000};
                        cachedPacket=pkt;rs=source::SourceReadStatus::Frame;
                    }
                    if(rs==source::SourceReadStatus::Eos){
                        fileInputEnded=true;
                        while(liveScheduler&&liveScheduler->occupancy()&&!stop_&&(!paused_||seekPreviewPending)&&!liveScheduler->failed()){const auto idleStart=Clock::now();advanceLive();if(liveScheduler->occupancy())waitLive();loopTrace.excludeIdle(Clock::now()-idleStart);}
                        if(stop_)break;
                        if(liveScheduler&&liveScheduler->failed()){status(L"视频尾帧呈现失败，请查看诊断",true);break;}
                        if(paused_)continue;
                        collectTimings();seekPreviewPending=false;status(L"视频已播放完毕");paused_=true;
                        publishWaitingProgress(true);{std::lock_guard lock(mutex_);snapshot_.transport=TransportState::Ended;}
                        continue;
                    }
                    if(rs!=source::SourceReadStatus::Frame||pkt.pts.isUnknown()){
                        if(physicalCapture||testCaptureNoVideo){
                            drainLivePresentation();if(!ring.drainQueue()){status(L"采集恢复时GPU排空失败",true);break;}
                            if(physicalCapture)captureSource.videoReset();
                            av_frame_free(&cachedFrame);hasOutput=false;out={};
                            if(!scheduleCaptureRetry())break;
                            continue;
                        }
#ifdef VEYRA_ENABLE_REMOTEPLAY
                        if(remote){
                            if(!reportRemoteStop()){const auto recovery=remote->recoveryStatus();status(recovery.message.empty()?L"PS5 串流异常，请检查主机状态后重新连接。":recovery.message,true);}
                            break;
                        }
#endif
#ifdef VEYRA_ENABLE_MOONLIGHT
                        if(moon){const auto message=moon->stats().message;status(message.empty()?L"串流中断，请检查主机和网络后重新连接。":message,true);break;}
#endif
#ifdef VEYRA_ENABLE_XBOX
                        if(xb){
                            const auto failure=xb->stats();
                            if(failure.reconnectable && xboxRequest && !stop_){
                                xboxReconnectBudget.disconnected();
                                drainLivePresentation();
                                if(!ring.drainQueue()){status(L"Xbox 重连时 GPU 排空失败",true);break;}
                                xb->videoReset();av_frame_free(&cachedFrame);out={};hasOutput=false;
                                bool recovered=false;
                                while(!stop_ && xboxReconnectBudget.take()){
                                    const auto attempt=xboxReconnectBudget.attempts();
                                    status(std::format(L"Xbox 串流中断（{}），正在重连 {}/3…",std::wstring(failure.disconnectReason.begin(),failure.disconnectReason.end()),attempt));
                                    veyra::log::warn("xbox-reconnect",std::format("attempt={} reason={}",attempt,failure.disconnectReason));
                                    for(unsigned wait=0;wait<attempt*10&&!stop_;++wait)std::this_thread::sleep_for(std::chrono::milliseconds(100));
                                    if(stop_)break;
                                    if(!xb->connect(*xboxRequest))continue;
                                    const auto deadline=Clock::now()+std::chrono::seconds(20);
                                    while(!stop_&&Clock::now()<deadline){
                                        const AVFrame* first=nullptr;
                                        const auto result=xb->read(cachedPacket,&first);
                                        if(result==source::SourceReadStatus::Frame){cachedFrame=av_frame_clone(first);recovered=cachedFrame!=nullptr;break;}
                                        if(result==source::SourceReadStatus::Error)break;
                                        std::this_thread::sleep_for(std::chrono::milliseconds(2));
                                    }
                                    if(recovered)break;
                                    xb->close();
                                }
                                if(recovered){
                                    initialRemoteFramePending=true;reset=true;pendingResetCause=pipeline::ResetReason::SourceSwitch;
                                    status(L"Xbox 已重新连接");veyra::log::info("xbox-reconnect","first decoded frame received; reset all graph history");
                                    continue;
                                }
                                if(stop_)break;
                                status(L"Xbox 重连失败："+xb->stats().message,true);break;
                            }
                            status(failure.message.empty()?L"Xbox 串流中断，请重新连接。":failure.message,true);break;
                        }
#endif
                        status(isScreen?screenSource.status():isCapture?L"采集信号中断，请检查设备连接或格式":source.errorMessage().empty()?L"视频解码或时间戳错误":source.errorMessage(),true);break;}
                    if(physicalCapture&&captureRetries.attempts()&&frame&&frame!=cachedFrame){
                        log::info("capture-reconnect",std::format("first valid frame after attempt={}",captureRetries.attempts()));
                        captureRetries.frameDelivered();
                        captureDisconnectReason.clear();
                        {std::lock_guard lock(mutex_);snapshot_.captureRecovering=false;snapshot_.captureReconnectAttempts=0;}
                        status(L"采集卡已自动重连，画面已恢复");
                    }
                }
                if(isScreen){std::lock_guard lock(mutex_);snapshot_.sourceNotice=screenSource.status();}
                const bool nativeCapture=physicalCapture&&activeSource->info().videoDecodePath=="decklink";
                // An IPTV channel can insert an SDR segment before its HLG
                // program. A later HEVC VUI may change without a new extent.
                const bool networkHdrChanged=networkMedia&&!isCapture&&!isStream&&frame&&pkt.colorInfo.isHdrPath()!=gd.hdrInput;
                if(networkHdrChanged||((isStream||isScreen||nativeCapture)&&frame&&(uint32_t(frame->width)!=width||uint32_t(frame->height)!=height||
                    (isScreen&&gd.hdrInput!=activeSource->info().color.isHdrPath())||
                    (nativeCapture&&!source::decklink::sameColor(captureGraphColor,activeSource->info().color))))){
                    if(captureStarting)capturePreparation.cancel();
                    drainLivePresentation();if(!ring.drainQueue()){status(L"串流尺寸切换排空失败",true);break;}
                    deblurTimingAt={};
                    width=uint32_t(frame->width);height=uint32_t(frame->height);
                    describeStages(stageRequest(options),options.snapshot(),gd);
                    const auto resizeRequested=options.snapshot();
                    std::wstring resizeSafetyWarning;
                    guardPreviewDeblur(options,gd,resizeSafetyWarning);
                    const auto resizeSourceColor=networkHdrChanged?pkt.colorInfo:activeSource->info().color;
                    gd.hdrInput=!isImage&&resizeSourceColor.isHdrPath();gd.hdrOutput=options.settings.useHdrPreview(gd.hdrInput,displayHdrActive());
                    const unsigned resizeMastering=hdrMetadataNits(resizeSourceColor.hdrMasteringPeakNits);
                    const unsigned resizeCll=hdrMetadataNits(resizeSourceColor.hdrMaxCllNits);
                    const unsigned resizeFall=hdrMetadataNits(resizeSourceColor.hdrMaxFallNits);
                    if(nativeCapture){
                        captureGraphColor=activeSource->info().color;gd.rgbInput=captureGraphColor.pixelFormat==pipeline::SourcePixelFormat::Bgra8;
                        gd.yuy2Input=false;
                        gd.p210Input=captureGraphColor.pixelFormat==pipeline::SourcePixelFormat::P210;
                        gd.packedInput=pipeline::packedInputCode(captureGraphColor.pixelFormat);gd.captureBitDepth=ingressBitDepth(captureGraphColor.pixelFormat);
                    }
                    // Window capture publishes the same geometry used to rebuild
                    // the graph, rather than retaining its opening DAR.
                    if(isScreen||nativeCapture||networkHdrChanged){
                        std::lock_guard lock(mutex_);snapshot_.sourceWidth=width;snapshot_.sourceHeight=height;snapshot_.sourceHdr=gd.hdrInput;snapshot_.sourceMasteringPeakNits=resizeMastering;snapshot_.sourceMaxCllNits=resizeCll;snapshot_.sourceMaxFallNits=resizeFall;snapshot_.sourceDisplayAspect=activeSource->info().displayAspect;
                    }
                    if(!presenter->prepareGraphChange()){status(L"输入尺寸切换呈现排空失败",true);break;}
                    graph->shutdown();recentGraphCache.evict(networkHdrChanged?"source-color":"source-resize");
                    graph=std::make_unique<pipeline::EnhanceGraph>(ctx,ring,captureStarting?nullptr:&coreCache);graphBytes=0;out={};hasOutput=false;
                    deferredAmdObject=!prepareAmdObject(gd);
                    {
                        EngineWatchdog::ScopedGrace resizeGrace(watchdog_.get(), 35000, "graph-resize");
                        if(!graph->initialize(gd,&stop_)||!openPreparedPresenter(options)){if(!stop_)status(L"串流尺寸切换失败",true);break;}
                    }
                    if(!resizeSafetyWarning.empty()){
                        std::lock_guard lock(mutex_);
                        desired_.rejectVideoRequest(resizeRequested,options.snapshot());
                        snapshot_.desired=desired_;snapshot_.rejectedRevision=resizeRequested.revision;
                        snapshot_.backendWarning=resizeSafetyWarning;
                    }
                    if(networkHdrChanged)log::info("display-color",std::format("network color change frame={} transfer={} hdrInput={} hdrOutput={}",
                        pkt.sequence,int(resizeSourceColor.transfer),gd.hdrInput,gd.hdrOutput));
                    reset=true;pendingResetCause=networkHdrChanged?pipeline::ResetReason::SourceSwitch:pipeline::ResetReason::Resize;
                }
                if(captureStarting&&rawFirstPresent&&!paused_){
                    EnhancementSettings target;
                    std::optional<ChainRuntimeOrder> order;
                    {std::lock_guard lock(mutex_);target=desired_;order=desiredNodeOrder_;}
                    bool lostPresenter=false;
                    const auto promote=[&](CaptureGraphPreparation::Result& prepared){
                        if(stop_)return false;
                        drainLivePresentation();
                        if(!ring.drainQueue())return false;
                        if(!presenter->prepareGraphChange())return false;
                        if(!prepared.graph->useRenderRing(ring))return false;
                        out={};hasOutput=false;
                        auto raw=std::move(graph);
                        graph=std::move(prepared.graph);
                        if(prepared.presenter){
                            std::swap(presenter,prepared.presenter);
                            presenter->setCapture(liveScreenshot.needsFrame() ? &capturesWithScreenshot : &captures_);
                            presenter->setDisplayStates(&displayStates_);
                            presenter->setOverlays(&displayOverlays_);
                            presenterGeneration=0;
                            provisionalCaptureSurface=nullptr;
                            {std::lock_guard lock(mutex_);snapshot_.hdrOutput=graph->hdrOutput()||graph->videoHdrActive();}
                        }else if(!openPreparedPresenter(startupRequest->selected,false,std::move(prepared.opening))||
                           (graph->xessEnabled()&&!presenter->xessActive())){
                            prepared.graph=std::move(graph);
                            (void)prepared.graph->useRenderRing(prepared.ring);
                            graph=std::move(raw);
                            lostPresenter=!stop_&&!openPreparedPresenter(options,false);
                            if(lostPresenter)
                                status(L"设置失败且旧资源恢复失败，已停止",true);
                            return false;
                        }
                        prepared.graph=std::move(raw);
                        prepared.retiringPreview=true;
                        if(captureSwitch){
                            captureSwitch->raw=options;
                            captureSwitch->rawDesc=gd;
                            captureSwitch->attempted=target;
                        }
                        options=startupRequest->selected;gd=startupRequest->desc;graphBytes=prepared.bytes;
                        deferredAmdObject=startupRequest->deferredAmdObject;
                        publishFrameGenerationCapabilities();
                        {
                            std::lock_guard lock(mutex_);
                            if(!startupWarning.empty()){
                                if(captureSwitch&&startupFallback&&desired_.revision==target.revision)
                                    desiredNodeOrder_=options.nodeOrder;
                                desired_.rejectVideoRequest(target,options.snapshot());
                                snapshot_.desired=desired_;snapshot_.rejectedRevision=target.revision;snapshot_.backendWarning=startupWarning;
                            }
                        }
                        transaction=reset=pendingSettingsAck=true;
                        pendingResetCause=pipeline::ResetReason::Settings;
                        firstEnhancedRevision=options.settings.revision;
                        retireCaptureAt=Clock::now()+std::chrono::seconds(1);
                        return true;
                    };
                    if(auto prepared=capturePreparation.takeReady()){
                        const auto& desc=startupRequest->desc;
                        const bool current=!prepared->cancelled&&startupRequest->settings==target&&startupRequest->order==order&&
                            desc.sourceWidth==width&&desc.sourceHeight==height&&desc.hdrInput==gd.hdrInput&&
                            desc.captureBitDepth==gd.captureBitDepth&&desc.packedInput==gd.packedInput&&desc.p210Input==gd.p210Input&&
                            desc.rgbInput==gd.rgbInput&&desc.yuy2Input==gd.yuy2Input&&
                            desc.hdrOutput==startupRequest->selected.settings.useHdrPreview(gd.hdrInput,displayHdrActive());
                        if(!current){
                            log::info("capture-startup",std::format("event=discard revision={} requested={} reason=source-or-settings-changed",
                                desc.settingsRevision,target.revision));
                            capturePreparation.discard(std::move(prepared));
                            startupFallback.reset();startupWarning.clear();startupFailures=0;
                        }else if(prepared->ready&&promote(*prepared)){
                            captureStarting=false;
                            retiredCapturePreview=std::move(prepared);
                        }else{
                            if(lostPresenter)break;
                            const auto failure=prepared->ready&&prepared->graph&&prepared->graph->xessEnabled()?
                                FailedBackend::Fg:prepared->ready?FailedBackend::Infrastructure:prepared->failure;
                            const bool retryVfg=prepared->vfgMediumFault&&usesVfgMedium(startupRequest->selected.snapshot(),false);
                            const int maxGenerated=prepared->maxGeneratedFrames;
                            if(prepared->graph)capturePreparation.discard(std::move(prepared));
                            auto fallback=startupRequest->selected.snapshot();
                            const bool keptHigh=fallback.vfgQuality==2;
                            const bool cudaPoisoned=pipeline::VfgBackend::cudaProcessPoisoned();
                            const bool clamp=maxGenerated>0&&failure==FailedBackend::Fg&&!retryVfg&&
                                fallback.multiplier>unsigned(maxGenerated)+1;
                            if(retryVfg){
                                rememberVfg();lowerVfg(fallback);
                                if(cudaPoisoned)fallback.multiplier=1;
                            }
                            if(clamp)fallback.multiplier=unsigned(maxGenerated)+1;
                            const bool restoring=restoreCaptureSettings(target);
                            if(!restoring&&!captureSwitch&&++startupFailures<6&&(retryVfg||clamp||disableFailedBackend(fallback,failure))){
                                startupFallback=fallback;
                                startupWarning=retryVfg?vfgFaultWarningText(keptHigh,cudaPoisoned):
                                    clamp?std::format(L"当前最多支持 {}X 帧生成，已按 {}X 应用",fallback.multiplier,fallback.multiplier):
                                    (cudaPoisoned&&startupRequest->selected.settings.frameGenerationBackend==FrameGenerationBackend::Vfg&&failure==FailedBackend::Fg)
                                        ?(std::wstring(L"NVIDIA VFG 无法在当前进程启用，已关闭补帧")+vfgCudaPoisonSuffix)
                                        :std::format(L"{} 初始化失败，已改用兼容设置",backendFailureName(failure));
                            }else if(!restoring){
                                captureStarting=false;
                                startupWarning=startupFailedText;
                            }
                        }
                        startupRequest.reset();
                    }
                    if(captureStarting&&!capturePreparation.pending()){
                        auto settings=startupFallback.value_or(target);
                        if(settings.revision!=target.revision){startupFallback.reset();settings=target;startupWarning.clear();startupFailures=0;}
                        if(disableUnsupportedNvidiaEffects(settings,nvidiaAdapter,amdNrAdapter))
                            startupWarning=L"当前 GPU 不支持部分所选增强，已关闭不兼容的效果";
                        refreshAvoidVfgMedium();
                        const bool dmlVfg = vfgRoutedToDml(settings, ctx.adapter().vendorId, gd.runtimeAbsPath);
                        if(!dmlVfg&&pipeline::VfgBackend::cudaProcessPoisoned()&&
                           settings.frameGenerationBackend==FrameGenerationBackend::Vfg&&
                           settings.multiplier>1){
                            if(restoreCaptureSettings(target))continue;
                            settings.multiplier=1;
                            startupWarning=std::wstring(L"NVIDIA VFG 无法在当前进程启用，已关闭补帧")+vfgCudaPoisonSuffix;
                        }else if(!dmlVfg&&avoidVfgMedium&&usesVfgMedium(settings,false)){
                            const bool keptHigh=settings.vfgQuality==2;
                            lowerVfg(settings);
                            startupWarning=vfgFaultWarningText(keptHigh,false);
                        }
                        // Reuse the same AMD/NVIDIA, fast-fallback and input
                        // contract as the interactive settings transaction.
                        const auto selectedOrder=captureSwitch&&startupFallback?captureSwitch->previous.nodeOrder:order;
                        auto next=PlayerOptions::from(settings,selectedOrder,&options);
                        auto desc=gd;
                        describeStages(stageRequest(next),settings,desc);
                        guardPreviewDeblur(next,desc,startupWarning);
                        settings=next.snapshot();
                        desc.hdrOutput=settings.useHdrPreview(desc.hdrInput,displayHdrActive());
                        desc.compatibilityPreflight=capturePreflight;
                        desc.nrReusePreview=true;
                        desc.deferRdna3Init=false;  // this preparation is already off the presentation thread
                        desc.vfgAsyncSubmission=settings.frameGenerationBackend==FrameGenerationBackend::Vfg&&
                            GetEnvironmentVariableW(L"VEYRA_TEST_VFG_SYNC_SUBMIT",nullptr,0)==0;
                        desc.vfgFastFallback=desc.vfgAsyncSubmission&&vfgWantsFastFallback(settings,false,avoidVfgMedium,adaAdapter);
                        const bool captureDeferredAmdObject=!prepareAmdObject(desc);
                        startupRequest=StartupRequest{target,order,std::move(next),desc,captureDeferredAmdObject};
                        if(!capturePreparation.start(ctx,ring,coreCache,std::move(desc),stop_,
                                                     provisionalCaptureSurface?window:nullptr,settings.captureCompatible)){
                            startupRequest.reset();
                            if(!restoreCaptureSettings(target)){
                                captureStarting=false;
                                startupWarning=startupFailedText;
                            }
                        }
                    }
                    if(!captureStarting&&!firstEnhancedRevision){
                        captureSwitch.reset();
                        std::lock_guard lock(mutex_);
                        desired_.rejectVideoRequest(target,options.snapshot());
                        if(desired_.revision==target.revision)desiredNodeOrder_=options.nodeOrder;
                        snapshot_.desired=desired_;snapshot_.rejectedRevision=target.revision;snapshot_.backendWarning=startupWarning;
                        snapshot_.status=L"播放原画";snapshot_.applying=desired_!=options.snapshot();
                        snapshot_.captureEnhancementLoading=false;
                    }
                }
                if(!captureStarting){
                    if(capturePreparation.pending())(void)capturePreparation.takeReady();
                    // Keep the retired renderer alive until the first enhanced
                    // frame has reached Present. No destruction on the cutover.
                    if(retiredCapturePreview&&(rawSurfaceRevealed||
                       (!retiredCapturePreview->presenter&&(!firstEnhancedRevision||(!captureSwitch&&Clock::now()>=retireCaptureAt)))))
                        capturePreparation.discard(std::move(retiredCapturePreview));
                }
                if(vramRecoverStep&&!captureStarting&&!capturePreparation.pending()){
                    // Video memory watchdog (see watchVram): rebuild between frames, measure later.
                    const int step=vramRecoverStep;vramRecoverStep=0;
                    if(graph->areaFgActive()&&hasOutput)areaRestart=std::max(0.0,areaShownMs()/1000);
                    drainLivePresentation();if(!ring.drainQueue()){status(L"显存回收时排空失败",true);break;}
                    recentGraphCache.evict("memory-recovery");
                    uint64_t budget=0;ctx.videoMemoryInfo(budget,vramRecoverBefore);
                    veyra::log::warn("vram-watch",std::format("rebuilding the {} to release video memory (usage {} MiB)",step==1?"presentation swapchain":"processing graph and swapchain",vramRecoverBefore>>20));
                    presenter->close();
                    if(step==2){graph->shutdown();graph=std::make_unique<pipeline::EnhanceGraph>(ctx,ring,&coreCache);graphBytes=0;out={};hasOutput=false;}
                    if(step==1&&testLeakReleases)testLeak.clear();
                    {
                        EngineWatchdog::ScopedGrace vramGrace(watchdog_.get(), 35000, "graph-vram-recover");
                        if((step==2&&!graph->initialize(gd,&stop_))||!openPreparedPresenter(options,step==2)){if(!stop_)status(L"显存回收后重建失败，请重新打开片源",true);break;}
                    }
                    reset=true;pendingResetCause=pipeline::ResetReason::Resize;
                    vramRecoverDone=step;vramRecoverCheckAt=Clock::now()+std::chrono::seconds(3);
                }
                const bool rereadCached=transaction&&frame==cachedFrame;
                if(testReplayAsCard&&testReplayDropEvery>1&&!rereadCached){
                    if(pkt.sequence%testReplayDropEvery==0){
                        testReplayDropPending=true;
                        veyra::log::info("capture-replay-drop",std::format("source={} (test-only missed mailbox input)",pkt.sequence));
                        continue;
                    }
                    if(testReplayDropPending){pkt.flags|=static_cast<pipeline::FrameFlags>(pipeline::FrameFlagBits::Drop);testReplayDropPending=false;}
                }
                if(!isImage&&!isCapture&&seekSeconds_>=0){
                    traceSourceSkip(pkt,"SeekPending",options.settings.revision);
                    continue;
                }
                const auto contentRate=options.settings.content;
                const bool halfRateRequested=isCaptureHalfRate(contentRate);
                const bool halfRate=isCapture&&halfRateRequested&&CaptureHalfRate::supported(activeSource->info().averageFps);
                const bool skipHalfRateRepeats=contentRate==ContentRate::Capture60To30;
                const auto halfRateMode=!halfRateRequested?"off":skipHalfRateRepeats?"compatible":"original";
                if(halfRate&&captureSampler.setSkipRepeats(skipHalfRateRepeats))
                    veyra::log::info("capture-rate",std::format("revision={} mode={} samplerReset=1",
                        options.settings.revision,halfRateMode));
                const bool dedupActive=isCapture&&!isImage&&!legacyCadence&&dedupContent(options.settings.content);
                const bool captureCadenceRepair=cardTiming&&dedupActive&&contentRate==ContentRate::Auto&&
                    CaptureHalfRate::supported(activeSource->info().averageFps)&&options.fg&&
                    !presentSinkFrameGeneration(options.settings.frameGenerationBackend)&&!legacyAutoCaptureTiming&&
                    !legacyLivePacing&&adaptiveCapturePhase&&!options.settings.pacingRepair;
                // The callback compares whole pictures only while dedup or the 60->30 phase needs them.
                // Also retain first unread copy for 60->30 compatible mode (#401) so repeats don't overwrite the new frame.
                if(physicalCapture)captureSource.setPictureCompare(dedupActive||halfRate,captureCadenceRepair||(halfRate&&skipHalfRateRepeats));
                const bool hasDriverPts=!pkt.pts.isUnknown();
                const int64_t driverPts100ns=hasDriverPts?pkt.pts.to100ns():0;
                const auto capturePeriod=liveSourceInterval100ns(pipeline::Rational::unknown(),activeSource->info().averageFps);
                bool captureClockCorrected=false;
                // Preview clock correction began/ended on a continuous
                // timeline: re-lock cadence without an NR/FG history reset.
                bool captureClockRetimed=false;
                bool halfRatePhaseMoved=false;
                bool dedupBlind=false;
                int64_t dedupHoldInterval100ns=0,dedupLateSampleLag=0;
                if(physicalCapture&&!nativeCapture&&!captureSource.compressedVideo()&&!rereadCached&&
                   CaptureHalfRate::supported(activeSource->info().averageFps)&&!pkt.pts.isUnknown()&&pkt.arrivalHost100ns>0){
                    const bool wasCorrecting=capturePreviewClock.correcting();
                    const auto flagsWithoutDrop=pkt.flags&~static_cast<pipeline::FrameFlags>(pipeline::FrameFlagBits::Drop);
                    const auto clock=capturePreviewClock.observe(pkt.sequence,driverPts100ns,pkt.arrivalHost100ns,capturePeriod,
                        pipeline::breaksHistory(flagsWithoutDrop)||pipeline::hasFrameFlag(pkt.flags,pipeline::FrameFlagBits::Open));
                    captureClockCorrected=clock.corrected;
                    captureClockRetimed=clock.retimed;
                    if(clock.discontinuity)pkt.flags|=static_cast<pipeline::FrameFlags>(pipeline::FrameFlagBits::Discontinuity);
                    if(wasCorrecting!=clock.corrected)
                        veyra::log::info("capture-preview-clock",std::format("source={} corrected={} historyReset={} driverPts100ns={} previewPts100ns={} nominalPeriod100ns={} (video scheduling only)",pkt.sequence,clock.corrected,clock.discontinuity,driverPts100ns,clock.pts,capturePeriod));
                    if(clock.corrected){
                        pkt.pts={clock.pts,10000000};
                        pkt.duration={capturePeriod,10000000};
                    }
                }
                // Drop is a late capacity-one mailbox reader, not a source clock
                // boundary. Resetting the half-rate sampler here accepted each
                // dropped packet as a new first frame, defeating 60->30 under load.
                const bool cadenceBoundary=(!rereadCached&&liveDisplayHistoryResetPending)||
                    presentationGenerationResetRequired(reset,pkt.flags)||captureClockRetimed;
                if(cadenceBoundary){captureSampler.reset();resetDisplayLock();}
                const int64_t samplePts100ns=captureClockCorrected?pkt.pts.to100ns():driverPts100ns;
                if(dedupActive&&!rereadCached&&!pkt.pts.isUnknown()){
                    const auto interval=capturePeriod;
                    pipeline::PictureReference::Result picture;
                    const auto compareStart=Clock::now();
                    const bool pictured=pipeline::captureFramePicture(frame,enginePictures,gd.packedInput==6||gd.packedInput==7,picture);
                    dedupBlind=!pictured;
                    if(pictured&&picture.repeat){dedupRepeatMax8=std::max(dedupRepeatMax8,picture.max8);dedupRepeatMaxOver=std::max(dedupRepeatMaxOver,picture.over);}
                    else if(pictured&&picture.over)dedupNewMinOver=std::min(dedupNewMinOver,picture.over);
                    const bool boundary=cadenceBoundary||dedupRevision!=options.settings.revision;
                    dedupRevision=options.settings.revision;
                    const auto content=options.settings.content;
                    const int64_t hint=content==ContentRate::Fps30?333333:content==ContentRate::Fps50?200000:content==ContentRate::Fps60?166667:0;
                    const auto* capturedPicture=pipeline::captureUploadFrame(frame);
                    const auto pictureSequence=capturedPicture&&capturedPicture->pictureValid?pkt.sequence:0;
                    const bool smallChange=!dedupKeepOverlays&&pictured&&!picture.repeat&&picture.over>0&&picture.over<pipeline::PictureReference::kDecidedOver&&
                        options.fg&&!presentSinkFrameGeneration(options.settings.frameGenerationBackend);
                    const auto decision=contentDedup.observe(pictured?&picture.id:nullptr,pkt.pts.to100ns(),interval,boundary,
                        hint,pictureSequence,captureCadenceRepair,smallChange);
                    const double dedupUs=elapsedMs(compareStart)*1000;
                    if(veyra::log::verboseFrameLogs())veyra::log::info("content-dedup-frame",std::format("source={} pts100ns={} keep={} reason={} picture={:x} withinBand={} over={} maxDiff={} contentPts100ns={} intervalMs={:.3f} cpuUs={:.1f}",
                        pkt.sequence,pkt.pts.to100ns(),decision.keep,decision.reason,pictured?picture.id:0,picture.repeat,picture.over,picture.max8,decision.contentPts,decision.interval/1e4,dedupUs));
                    if(!decision.keep){
                        traceSourceSkip(pkt,"ContentDedup",options.settings.revision);
                        std::lock_guard lock(mutex_);++snapshot_.captureRateSkipped;continue;
                    }
                    dedupHoldInterval100ns=decision.holdInterval;
                    dedupLateSampleLag=decision.lateSampleLag;
                    int64_t contentPts=decision.contentPts,contentInterval=decision.interval;
                    // Frame pacing repair: frame generation shows a real frame one content
                    // interval after it arrives, which is the room the repair uses; without
                    // frame generation there is none, so it only runs with it.
                    if(options.settings.pacingRepair&&options.fg&&!presentSinkFrameGeneration(options.settings.frameGenerationBackend)){
                        const bool restart=boundary||decision.holdInterval>0;
                        const auto repaired=pacingRepair.apply(pkt.pts.to100ns(),contentPts,capturePeriod,restart);
                        contentPts=repaired.pts;
                        if(pacingHaveLast&&!restart&&contentPts>pacingLastPts)contentInterval=contentPts-pacingLastPts;
                        const auto now100=host100ns();
                        if(now100>=nextPacingLog){nextPacingLog=now100+50000000;const auto& st=pacingRepair.stats();
                            veyra::log::info("pacing-repair",std::format("revision={} frames={} repaired={} restarts={} variable={} maxLateMs={:.2f} maxEarlyMs={:.2f} contentFps={:.2f}",
                                options.settings.revision,st.frames,st.repaired,st.restarts,st.variable,st.maxLate/1e4,st.maxEarly/1e4,contentDedup.contentFps()));}
                        {std::lock_guard lock(mutex_);snapshot_.pacingFrames=pacingRepair.stats().frames;snapshot_.pacingRepaired=pacingRepair.stats().repaired;}
                    }else pacingRepair.reset();
                    pacingLastPts=contentPts;pacingHaveLast=true;
                    pkt.pts={contentPts,10000000};
                    if(contentInterval>0)pkt.duration={contentInterval,10000000};
                }else if(halfRate&&!rereadCached){
                    const auto interval=capturePeriod;
                    const auto* upload=pipeline::captureUploadFrame(frame);
                    const uint64_t* picture=upload&&upload->pictureValid?&upload->pictureId:nullptr;
                    // Fallback to engine-side picture comparison whenever the source
                    // didn't attach a callback picture ID (e.g. compressed MJPEG/H.264,
                    // screen capture, or test replay) (#401).
                    pipeline::PictureReference::Result replayPicture;
                    if(!picture&&pipeline::captureFramePicture(frame,enginePictures,gd.packedInput==6||gd.packedInput==7,replayPicture))
                        picture=&replayPicture.id;
                    const auto shifts=captureSampler.shifts();
                    static const bool traceRepeatSkips=GetEnvironmentVariableW(L"VEYRA_TEST_HALF_RATE_REPEAT_TRACE",nullptr,0)>0;
                    const bool verbose=veyra::log::verboseFrameLogs();
                    const auto skippedRepeats=captureSampler.repeatsSkipped();
                    const bool keep=pkt.pts.isUnknown()||captureSampler.accept(pkt.pts.to100ns(),interval,false,picture,pkt.sequence);
                    const bool skippedRepeat=captureSampler.repeatsSkipped()!=skippedRepeats;
                    const bool callbackPicture=upload&&upload->pictureValid;
                    const auto maxDelta=callbackPicture?upload->pictureMaxDelta:replayPicture.maxDelta;
                    if(traceRepeatSkips&&keep){
                        // For driver samples, a new picture becomes the reference.
                        // A retained repeat must match every compared component.
                        const bool exact=!pkt.pts.isUnknown()&&callbackPicture&&(!upload->pictureRepeat||maxDelta==0);
                        halfRateRetainedExactReferenceSource=exact?pkt.sequence:0;
                        halfRateRetainedExactPicture=exact?upload->pictureId:0;
                    }
                    if(verbose||(traceRepeatSkips&&skippedRepeat)){
                        const auto exactRetainedSource=skippedRepeat&&callbackPicture&&upload->pictureRepeat&&
                            maxDelta==0&&upload->pictureId==halfRateRetainedExactPicture?halfRateRetainedExactReferenceSource:0;
                        veyra::log::info("capture-rate-sample",std::format("mode={} source={} pts100ns={} keep={} pictureValid={} picture={} repeatSkip={} compareOver={} compareMax8={} compareMaxDelta={} exactRetainedSource={}",
                            halfRateMode,pkt.sequence,pkt.pts.isUnknown()?0:pkt.pts.to100ns(),keep,picture!=nullptr,picture?*picture:0,
                            skippedRepeat,callbackPicture?upload->pictureOver:replayPicture.over,
                            callbackPicture?upload->pictureMax8:replayPicture.max8,maxDelta,exactRetainedSource));
                    }
                    if(!keep){
                        traceSourceSkip(pkt,"CaptureHalfRate",options.settings.revision);
                        std::lock_guard lock(mutex_);++snapshot_.captureRateSkipped;continue;
                    }
                    halfRatePhaseMoved=captureSampler.shifts()!=shifts;
                    if(halfRatePhaseMoved||(picture&&captureSampler.gridKept()%600==0))
                        veyra::log::info("capture-rate",std::format("60->30 phase: mode={} shifts={} keptOnGrid={} secondCopiesKept={} repeatsSkipped={} repeatsHeld={}",
                            halfRateMode,captureSampler.shifts(),captureSampler.gridKept(),captureSampler.secondCopiesKept(),captureSampler.repeatsSkipped(),captureSampler.repeatsHeld()));
                    pkt.duration={interval*2,10000000};
                }
                if(!halfRate)captureSampler.reset();
                if(isCapture&&!rereadCached&&veyra::log::verboseFrameLogs())
                    veyra::log::info("cadence-input",std::format("source={} driverPts100ns={} samplePts100ns={} pts100ns={} clockCorrected={} dedup={} halfRate={}",pkt.sequence,driverPts100ns,samplePts100ns,pkt.pts.isUnknown()?0:pkt.pts.to100ns(),captureClockCorrected,dedupActive,halfRate));
                if(isImage)pkt.sequence=1;
#ifdef VEYRA_ENABLE_XBOX
                if(xb&&!rereadCached)xboxReconnectBudget.decoded(monotonic100ns());
#endif
                if(!rereadCached&&!areaTailPicture)++sourceFrames;
                auto decodeDone=Clock::now();
                const double decodeMs=std::chrono::duration<double,std::milli>(decodeDone-decodeStart).count();
                decodeTimes.add(decodeMs);
                loopTrace.mark("read");
                double pts=isImage?0:pkt.pts.toDouble()*1000;
                if(isCapture&&frames==0){anchor=Clock::now();anchorMs=pts;}
                if(seekPreviewPending)++seekDecoded;
                if(pts+0.1<discardBefore){traceSourceSkip(pkt,"SeekDiscard",options.settings.revision);continue;}
                auto retainCandidate=[&](){
                    if(frame==cachedFrame)return true;
                    AVFrame* owned=av_frame_clone(frame);
                    if(!owned)return false;
                    av_frame_free(&cachedFrame);cachedFrame=owned;cachedPacket=pkt;
                    // The enhancement layer is a borrowed pointer whose owner
                    // (MediaFileSource::elFrame_) frees it on the next pairing or on
                    // open failure; a cached packet can outlive that. A replay of the
                    // cached candidate renders the base layer for one frame instead
                    // of dereferencing a freed frame.
                    cachedPacket.doviEl=nullptr;
                    frame=cachedFrame;
                    return true;
                };
                // Realtime preview candidates: decode stays ordered and
                // reference-lossless; an expired candidate loses only its
                // enhancement/display opportunity (plan §4.3). The open/seek
                // anchor, paused seek preview and settings replay never drop.
                if(!isCapture&&!isImage&&!transaction&&!fileAwaitingVideo&&!seekPreviewPending){
                    const double previewIntervalMs=double(liveSourceInterval100ns(pkt.duration,activeSource->info().averageFps))/10000.0;
                    bool previewSourceFailed=false;
                    // Area frame generation: this picture comes out much later, and a gap costs it the
                    // rhythm. Its late pictures go out without the ones between; only far behind, one of two.
                    unsigned areaSkips=0;
                    const auto expired=[&]{
                        if(!graph->areaFgActive()||graph->areaComparing())return previewCandidateExpired(nowMs(),pts,previewIntervalMs);
                        return !areaTailPicture&&areaSkips++==0&&previewCandidateExpired(nowMs(),graph->areaNextPtsMs(pts),previewIntervalMs*3);
                    };
                    while(!stop_&&expired()){
                        // read() can clear the decoder's borrowed AVFrame even
                        // on EOS/EAGAIN. Own this candidate before looking ahead.
                        if(!retainCandidate()){previewSourceFailed=true;break;}
                        pipeline::FramePacket next;const AVFrame* raw=nullptr;
                        const auto rs=activeSource->read(next,&raw);
                        if(rs==source::SourceReadStatus::Eos)break; // final decoded candidate is kept
                        if(rs==source::SourceReadStatus::Waiting)break; // network buffering: nothing newer yet, keep this candidate
                        if(rs!=source::SourceReadStatus::Frame||next.pts.isUnknown()){previewSourceFailed=true;break;}
                        areaSteady(next);
                        const double nextPts=next.pts.toDouble()*1000;
                        if(nextPts+0.1<discardBefore){
                            traceSourceSkip(next,"SeekDiscard",options.settings.revision);
                            continue;
                        }
                        traceSourceSkip(pkt,"PreviewExpired",options.settings.revision);
                        pkt=next;frame=raw;
                        if(privateTrace)decodeDone=Clock::now();
                        pts=nextPts;
                        ++previewSkippedTotal;++previewSkippedSinceSubmit;previewSkipSinceProcess=true;
                    }
                    if(previewSourceFailed){status(source.errorMessage().empty()?L"视频读取或候选帧保存失败":source.errorMessage(),true);break;}
                }
                if(!retainCandidate()){status(L"无法保存解码帧，已停止播放",true);break;}
                if(testReplayAsCard||(testArrivalJitterMs>0&&isScreen)){
                    double sum=0;for(int i=0;i<12;++i){testArrivalSeed=testArrivalSeed*1664525u+1013904223u;sum+=double(testArrivalSeed>>8)/double(1u<<24);}
                    // Recreate callback arrivals from the sampling clock, even
                    // when dedup has already moved this picture's content PTS.
                    if(testReplayAsCard&&!testCardStart){
                        testCardStart=host100ns();
                        testCardFirstSample=samplePts100ns;
                    }
                    const auto line=testReplayAsCard?testCardStart+int64_t((samplePts100ns-testCardFirstSample)*1.0008):pkt.arrivalHost100ns;
                    const auto until=line+int64_t(std::max(0.0,sum-3)*testArrivalJitterMs*10000);
                    while(host100ns()<until){advanceLive();std::this_thread::yield();}
                    pkt.arrivalHost100ns=host100ns();
                }
                const auto processStart=Clock::now();
                const auto captureArrival=pkt.arrivalHost100ns?pkt.arrivalHost100ns:host100ns();
                // A PS5 callback is a compressed AU, not a decoded video frame.
                // Its decode baseline must not consume the entire FG lookahead
                // budget. Still measure full ingress latency from captureArrival.
                const auto liveInputReady=isStream&&pkt.decodedHost100ns>0?pkt.decodedHost100ns:captureArrival;
                const auto sourceArrival=pkt.arrivalHost100ns?pkt.arrivalHost100ns:std::chrono::duration_cast<std::chrono::nanoseconds>(decodeStart.time_since_epoch()).count()/100;
                // A skipped preview candidate breaks the temporal span the
                // motion/NR/FG history was built on: the next processed frame
                // is an explicit history reset (plan §4.4). It is a SOFT
                // break: metrics windows, completion predictions and reset
                // lifecycle records continue (only hard resets — open/seek/
                // pause/discontinuity/settings — reopen them).
                const bool hardFrameReset=reset||pipeline::breaksHistory(pkt.flags&~static_cast<pipeline::FrameFlags>(pipeline::FrameFlagBits::Drop));
                // A bounded preview skip (at most two dropped candidates, no
                // source discontinuity) keeps NR/FG/XeSS history: the graph's
                // A is still the last PROCESSED frame with its real PTS, so
                // motion, generated-frame PTS and temporal blending stay on
                // the true timeline, merely spanning 2-3 source periods.
                // Clearing history here made 25% of presented real frames
                // reset frames under load (review 2026-09-22): XeSS skipped
                // generation, NR reseeded, DLSS lost the whole group. Larger
                // skips still reset. VEYRA_TEST_PREVIEW_SKIP_RESET restores
                // the unconditional reset for A/B runs.
                static const bool skipAlwaysResets=GetEnvironmentVariableW(L"VEYRA_TEST_PREVIEW_SKIP_RESET",nullptr,0)>0;
                // Retain temporal history across a skip when the gap to the
                // last processed frame is short enough that optical flow can
                // still track it. Two earlier criteria were wrong:
                //   - the count bound (<=2) used previewSkippedSinceSubmit,
                //     which is cleared on SUBMIT, not on process, so skips
                //     accumulated across frames that were processed but not
                //     submitted and tripped the bound spuriously;
                //   - a count says nothing about the actual temporal gap.
                // Measured 2026-09-22 on a user report of NR flicker under
                // load: when the scheduler falls behind it skips 4-10
                // candidates per second, so the bound never held, every burst
                // forced kReset=1 into the NR feature, and the denoiser
                // re-converged several times a second - visible as flicker at
                // exactly the drop rate. A gap this small is just a briefly
                // lower frame rate; it is not new content.
                // Capture drops land here too. Drop means the mailbox discarded
                // stale frames because WE were slow; the content is continuous
                // and the next frame is simply further along - the same
                // situation as a preview skip. It is already excluded from
                // hardFrameReset above and from the presentation reset policy,
                // but it still reached temporalBreak below, so every capture
                // drop reset NR and handed the XeSS/FSR provider reset=1. That
                // re-warm at the capture drop rate is the flicker reported for
                // live capture (2026-09-22). Real breaks still arrive as Seek,
                // Cut, Discontinuity, Resize, PauseResume or DeviceLost.
                constexpr double kRetainHistoryGapMs=250.0;
                const auto flagsWithoutDrop=pkt.flags&~static_cast<pipeline::FrameFlags>(pipeline::FrameFlagBits::Drop);
                const bool captureDropped=pipeline::hasFrameFlag(pkt.flags,pipeline::FrameFlagBits::Drop);
                const bool gapCandidate=previewSkipSinceProcess||captureDropped;
                const double skipGapMs=gapCandidate&&std::isfinite(lastProcessedPtsMs)?pts-lastProcessedPtsMs:0.0;
                const bool recoveredDisplay=!rereadCached&&std::exchange(liveDisplayHistoryResetPending,false);
                const bool boundedSkip=gapCandidate&&!skipAlwaysResets&&!recoveredDisplay&&
                    std::isfinite(lastProcessedPtsMs)&&skipGapMs>0&&skipGapMs<=kRetainHistoryGapMs&&
                    !pipeline::breaksHistory(flagsWithoutDrop);
                if(boundedSkip){++previewSkipRetained;
                    if(host100ns()>=nextPreviewSkipLog){nextPreviewSkipLog=host100ns()+10000000;
                        veyra::log::info("preview-skip",std::format("retained history across a {:.1f} ms gap source={} retainedTotal={} skippedTotal={} (bounded skip; no NR/FG/XeSS reset)",skipGapMs,pkt.sequence,previewSkipRetained,previewSkippedTotal));}
                }
                const bool temporalBreak=recoveredDisplay||pipeline::breaksHistory(flagsWithoutDrop)||(gapCandidate&&!boundedSkip&&!graph->areaFgActive());
                const bool previewOnlyReset=!hardFrameReset&&temporalBreak;
                if(hardFrameReset)++metricsWindowEpoch;
                const bool historyReset=hardFrameReset||temporalBreak;
                if(historyReset){++historyResets;liveArrival.reset();resetDisplayLock();}
                if(presentationGenerationResetRequired(reset,pkt.flags)){
                    ++presentationGeneration;
                    if(frameFlow)frameFlow->update([](auto& m){m.fgPresented.reset();});
                }
                // A mailbox Drop must reset SR/NR/flow/FG history, but draining
                // the two-batch presenter here discarded completed real frames.
                if(liveScheduler&&presentationDrainRequired(reset,pkt.flags)){
                    // A break in the film: what is made up to there is still shown.
                    if(graph->areaFgActive()&&!fileAwaitingVideo)while(liveScheduler->occupancy()&&!stop_&&!paused_&&seekSeconds_<0&&!liveScheduler->failed()){advanceLive();if(liveScheduler->occupancy())waitLive();}
                    drainLivePresentation();
                }
                const bool injectedReject=transaction&&!options.nr&&GetEnvironmentVariableW(L"VEYRA_TEST_REJECT_NR_DISABLE",nullptr,0)>0;
                if(injectedReject)veyra::log::error("settings-test","test-only reject NR-disable transaction before graph process; no driver failure");
                pipeline::EnhanceGraph::FgAdmission admitFg;
                // This capture pair's FG decision, for LiveFgRejectionHold.
                std::optional<pipeline::EnhanceGraph::FgDecision> capturePairDecision;
                // B3: while held, an admissible pair is only a dry run (no FG); B1/B3: why it was skipped.
                bool capturePairDryFeasible=false,capturePairShort=false,capturePairSkipExcused=false,capturePairHeldProbe=false;
                const auto logAdmission=[&](const pipeline::FrameBatch& batch,int64_t now,int64_t deadline,double elapsed,double blit,bool admitted,bool warmingHistory,const char* timeline,int64_t firstDeadline=0,double queuedMs=0,unsigned mult=0){
                    if(admitted)++fgAdmittedPairs;else ++fgRejectedPairs;
                    // Keep the first rejection even if the periodic sample just
                    // logged a success. Both channels remain rate bounded.
                    if(now<nextFgAdmissionLog&&(admitted||now<nextFgRejectionLog))return;
                    nextFgAdmissionLog=now+10000000;if(!admitted)nextFgRejectionLog=now+10000000;
                    veyra::log::info("live-fg-admission",std::format("timeline={} revision={} source={} multiplier={} requestedMultiplier={} admitted={} admittedPairs={} rejectedPairs={} remainingDeadlineMs={:.3f} firstDeadlineMs={:.3f} queuedGpuMs={:.3f} predictedMs={:.3f} elapsedMs={:.3f} blitGpuP95Ms={:.3f} presentCpuP95Ms={:.3f} warmingHistory={} (CPU Present is backpressure, not added GPU cost; firstDeadlineMs=-1 when unused)",timeline,batch.identity.settingsRevision,batch.identity.sourceFrameId,mult?mult:previewFgMultiplier,options.fgMultiplier,admitted,fgAdmittedPairs,fgRejectedPairs,double(deadline-now)/10000,firstDeadline?double(firstDeadline-now)/10000:-1,queuedMs,fgBudget.predicted(now,warmingHistory).value_or(-1),elapsed,blit,livePresent.p95(),warmingHistory));
                };
                // G2 (2.2.3 plan): a capture clock break, a driver discontinuity or a seek moves
                // the time anchors, not the cost of the work. The cost model (budget samples,
                // probe backoff, full-tier cooldown, measured model times) is kept unless the
                // settings revision or the graph's work extent changed; before, every such
                // break rewarmed FG from scratch.
                const uint64_t fgCostExtent=graph?(uint64_t(graph->workWidth())<<32)|graph->workHeight():0;
                const bool fgCostReset=fgBudgetRevision!=options.settings.revision||(hardFrameReset&&(fgCostExtent!=fgBudgetExtent||legacyRejectionHold));
                if(fgCostReset||hardFrameReset){
                    pairBudgetClock.reset();
                    if(fgCostReset){fgBudget.reset();recentNominal.reset();phaseHysteresis.reset();vfgOverload.reset();vfgCostSettling.reset();vfgChosenFgMs=vfgFastFgMs=vfgMixedFgMs=0;vfgChosenAt=0;clearFullTierBackoff();clearFgStepState();++fgCostResets;}
                    else ++fgAnchorResets;
                    liveArrival.reset();pairLatency.reset();contentLagReserve.reset();lastContentLagReserve100ns=0;vblankNudge100ns=0;deadlineMargin.reset();fgRejectionHold.reset();resetDisplayLock();fgBudgetRevision=options.settings.revision;fgBudgetExtent=fgCostExtent;fileFgWarmGroups=0;displayFgGate.reset();
                }
                previewFgMultiplier=options.fgMultiplier;
                // An output cap used to only drop candidates at present time, so
                // the GPU still generated frames that were thrown away: at 6X on
                // a 100 Hz panel we generated ~360/s, submitted ~276/s, and the
                // panel could show at most 100 (measured 2026-09-22). Derive the
                // smallest multiplier whose output still reaches the cap and use
                // that instead. Only ever lowers, never raises, the multiplier the
                // user asked for; the present-time cap below stays as the residual
                // after this integer rounding.
                // The rate of new pictures, not the capture transport: a 30 FPS game in a 60 Hz
                // signal gives pairs 33 ms apart once duplicates are removed, and dividing the
                // cap by the 60 Hz transport ran a 120 FPS cap at 2X (60 FPS). Unknown while
                // duplicate removal is still measuring (0): no reduction until then. When dedup
                // is blind (MJPEG / D3D11 / D3D12 hardware decode without CPU pictures), fall
                // back to the measured/nominal stream rate instead of staying 0.0 forever.
                // (Fix ported from PushFPS 9d4e61a2.)
                const double fallbackContentFps=[&]{
                    const double avg=activeSource->info().averageFps;
                    if(std::isfinite(avg)&&avg>0.01)return avg*(halfRate?0.5:1.0);
                    if(!pkt.duration.isUnknown()&&pkt.duration.num>0&&pkt.duration.den>0){
                        const double durFps=double(pkt.duration.den)/double(pkt.duration.num);
                        if(std::isfinite(durFps)&&durFps>=1.0&&durFps<=1000.0)return durFps*(halfRate?0.5:1.0);
                    }
                    return 0.0;
                }();
                const bool dedupBlindSource=dedupActive&&(dedupBlind||pkt.pts.isUnknown()||(rereadCached&&contentDedup.stats().blind>0));
                const double dedupFps=contentDedup.contentFps();
                const double pairContentFps=isImage?0.0:
                    (dedupActive&&!dedupBlindSource)?dedupFps:
                    (dedupActive&&dedupFps>0.01)?dedupFps:fallbackContentFps;
                // Adaptive multiplier: the chosen multiplier becomes a ceiling and every pair uses
                // the one whose output lands closest to the target (the output cap when one is set,
                // otherwise the display refresh). Only the per-pair multiplier changes, never the
                // graph. Not for backends that pace their own frames (FSR, AMD FRC, XeSS).
                const bool adaptiveFg=options.fg&&options.settings.fgAdaptive&&!isImage&&options.fgMultiplier>2&&
                    !presentSinkFrameGeneration(options.settings.frameGenerationBackend);
                if(adaptiveFg!=adaptiveFgWas){adaptiveFgGate.reset();adaptiveFgWas=adaptiveFg;}
                if(adaptiveFg){
                    const double refresh=displayFgTestHz>0?displayFgTestHz:presenter->displayRefreshHz();
                    const double target=presentationEffective.outputRate==OutputRateMode::Custom&&std::isfinite(presentationEffective.customFps)&&
                        presentationEffective.customFps>0?presentationEffective.customFps:refresh;
                    if(pairContentFps>0.01&&target>0.01){
                        bool changed=false;
                        const auto now100=host100ns();
                        previewFgMultiplier=adaptiveFgGate.update(adaptiveFgMultiplier(options.settings.frameGenerationBackend,options.fgMultiplier,pairContentFps,target),now100,&changed);
                        if(changed||now100>=nextAdaptiveFgLog){nextAdaptiveFgLog=now100+50000000;
                            veyra::log::info("adaptive-fg",std::format("revision={} backend={} ceiling={}X chosen={}X contentFps={:.2f} targetFps={:.2f} outputFps={:.2f} changed={}",
                                options.settings.revision,frameGenerationBackendName(options.settings.frameGenerationBackend),options.fgMultiplier,previewFgMultiplier,pairContentFps,target,pairContentFps*previewFgMultiplier,changed));}
                    }else if(adaptiveFgGate.valid())previewFgMultiplier=adaptiveFgGate.applied();
                }
                if(!adaptiveFg&&options.fg&&previewFgMultiplier>2&&presentationEffective.outputRate==OutputRateMode::Custom&&
                   !presentSinkFrameGeneration(options.settings.frameGenerationBackend)){
                    const double sourceFps=pairContentFps;
                    const double cap=presentationEffective.customFps;
                    if(sourceFps>0.01&&std::isfinite(cap)&&cap>0.0){
                        // B7 (2.2.3 plan): 3% tolerance, so 59.94 Hz content (29.97 x 2 = 59.94)
                        // under a 60 fps cap stays 2X instead of running a 3X it cannot show.
                        const auto needed=unsigned(std::ceil(cap/sourceFps-0.03));
                        previewFgMultiplier=std::clamp(needed,2u,options.fgMultiplier);
                    }
                }
                if(previewFgMultiplier!=lastPreviewFgMultiplier){
                    lastPreviewFgMultiplier=previewFgMultiplier;
                    pairBudgetClock.reset();
                    fgBudget.reset();recentNominal.reset();phaseHysteresis.reset();vfgOverload.reset();vfgCostSettling.reset();
                    vfgChosenFgMs=vfgFastFgMs=vfgMixedFgMs=0;vfgChosenAt=0;
                    clearFullTierBackoff();clearFgStepState();resetDisplayLock();
                }
                // Live output hint: the panel cannot show more than one new picture
                // per refresh, so suggest a multiplier that fits (DisplayFgBudget.h).
                // The multiplier stays the user's choice (2026-10-14: hint, never
                // an automatic reduction). Tearing shows partial frames by choice.
                {
                    const bool hinted=isCapture&&!isImage&&options.fg&&options.fgMultiplier>1&&
                        presentationEffective.display!=DisplaySync::Tearing;
                    double contentFps=0,refreshHz=0;
                    // The monitor refresh is reported for EVERY source, not only
                    // capture ones: the automatic multiplier needs a target rate when
                    // the output cap is 关闭 (2026-10-24). It used to stay 0 for files
                    // because the hint below is capture-only.
                    if(!isImage)refreshHz=displayFgTestHz>0?displayFgTestHz:presenter->displayRefreshHz();
                    if(hinted){
                        // Content rate: 60->30 halves the transport; dedup uses its
                        // measured cadence (falling back when blind) and suggests nothing until it has one.
                        contentFps=pairContentFps;
                        if(contentFps>0&&refreshHz>0&&displayFgGate.update(displayFgSuggestion(options.settings.frameGenerationBackend,options.fgMultiplier,contentFps,refreshHz,presentationVsync(presentationEffective)),host100ns())){
                            const auto hint=displayFgGate.applied();
                            veyra::log::info("display-fg-hint",std::format("revision={} backend={} requested={}X suggestion={} outputFps={:.3f} contentFps={:.3f} refreshHz={:.3f}{} dedup={} halfRate={} display={} (hint only: the multiplier is never changed automatically)",
                                options.settings.revision,frameGenerationBackendName(options.settings.frameGenerationBackend),options.fgMultiplier,hint==0?std::string("none"):hint==1?std::string("off"):std::format("{}X",hint),contentFps*options.fgMultiplier,contentFps,refreshHz,displayFgTestHz>0?" (test override)":"",dedupActive,halfRate,unsigned(presentationEffective.display)));
                        }
                    }else displayFgGate.reset();
                    std::lock_guard lock(mutex_);
                    snapshot_.displayFgSuggestion=hinted&&displayFgGate.valid()?displayFgGate.applied():0u;
                    snapshot_.displayFgRefreshHz=refreshHz;snapshot_.displayFgContentFps=contentFps;
                }
                {std::lock_guard lock(mutex_);snapshot_.previewFgMultiplier=previewFgMultiplier;}
                // A deduplicated packet spans the last kept frame. After OUR
                // mailbox miss that duration includes missing inputs, so it must
                // not stretch the next pair's scheduling phase and cause another
                // miss. The A/B timestamps used by interpolation stay untouched.
                const auto phaseDuration=dedupHoldInterval100ns>0?
                    pipeline::Rational{dedupHoldInterval100ns,10000000}:gapCandidate&&dedupActive?
                    pipeline::Rational{contentDedup.intervalHint(capturePeriod),10000000}:pkt.duration;
                const auto liveInterval=cardTiming?
                    // A span across frames WE skipped is not the source cadence. Using it
                    // stretched the next pair's presentation over the gap, which made
                    // the mailbox drop again: one background hiccup locked live capture
                    // at ~10 pairs/s (field log 2026-10-04, 60 -> 22 fps until refocus).
                    capturePairInterval100ns(phaseDuration,activeSource->info().averageFps,lastProcessedPtsMs,pts,historyReset||gapCandidate||dedupHoldInterval100ns>0):
                    livePhaseInterval100ns(pkt.duration,activeSource->info().averageFps/(isScreen&&halfRate?2:1),isScreen);
                // Issue #401 & unstable 30fps dip immunity: anchor scheduling phase on the
                // steady nominal cadence (capturePeriod*2 for 60->30, smooth nominalPeriod
                // for Auto-Dedup) rather than a transient 3-slot/4-slot hitch span (50/66.7ms).
                // Actual A/B PTS timestamps stay untouched so motion interpolation stays exact.
                const auto nominalPhaseInterval=
                    (cardTiming&&halfRate)?capturePeriod*2:
                    (cardTiming&&dedupActive)?contentDedup.nominalPeriod(capturePeriod):
                    liveInterval;
                const bool stretchedPair=cardTiming&&(halfRate||dedupActive)&&liveInterval>nominalPhaseInterval*5/4;
                const bool fgSmoothSession=cardTiming&&halfRate&&
                    options.settings.content==ContentRate::Capture60To30&&
                    options.fg&&options.settings.fgSmooth&&
                    options.settings.frameGenerationBackend==FrameGenerationBackend::Vfg&&
                    previewFgMultiplier==2u&&
                    !presentSinkFrameGeneration(options.settings.frameGenerationBackend);
                const bool smoothPromoted3x=fgSmoothSession&&stretchedPair&&
                    !historyReset&&!gapCandidate&&dedupHoldInterval100ns==0&&!rereadCached&&
                    liveInterval<=nominalPhaseInterval*7/4;
                const unsigned pairFgMultiplier=smoothPromoted3x?3u:previewFgMultiplier;
                lastNominalPhaseInterval100ns=nominalPhaseInterval;
                if(isLiveStream&&!rereadCached){
                    const bool cadenceChanged=(dedupActive!=displayLockLastDedup)||(halfRate!=displayLockLastHalfRate)||
                        (displayLockLastNominal>0&&nominalPhaseInterval>0&&std::abs(nominalPhaseInterval-displayLockLastNominal)>displayLockLastNominal/6);
                    if(cadenceChanged)resetDisplayLock();
                    displayLockLastDedup=dedupActive;displayLockLastHalfRate=halfRate;
                    if(nominalPhaseInterval>0)displayLockLastNominal=nominalPhaseInterval;
                }
                // Only a learned beat: before ContentDedup fits one, nominalPeriod() is the
                // capture period (review P0).
                if(isCapture&&options.fg&&!rereadCached&&(!(cardTiming&&dedupActive)||contentDedup.cadenceLearned()))
                    recentNominal.observe(host100ns(),nominalPhaseInterval);
                const auto processingAllowance=isCapture&&options.fg&&!presentSinkFrameGeneration(options.settings.frameGenerationBackend)?
                    fgBudget.processingAllowance(host100ns(),liveInterval):0;
                // Present-sink providers own subframe pacing after receiving B.
                // Graph FG needs the A/B presentation phase; provider FG does not.
                // The pair's real span, as in 2.2.2: a stretched pair's generated frame is
                // shown span/2 before B and must be ready there. schedulerSafeCap (nominal)
                // still bounds the phase (#401).
                const auto legacyPairDelay=presentSinkFrameGeneration(options.settings.frameGenerationBackend)?0:liveInterval+processingAllowance;
                // Dedup corrects the content PTS, but the kept callbacks can still arrive
                // 17/33 ms apart for a 40 fps game. Map both times through the capture clock.
                const bool smoothAnchor=pairAnchoredLive&&options.fg&&!isStream&&!legacyLivePacing&&
                    !presentSinkFrameGeneration(options.settings.frameGenerationBackend);
                const bool smoothTransportAnchor=smoothAnchor&&!dedupActive;
                const bool smoothContentAnchor=smoothAnchor&&dedupActive&&cardTiming&&!pkt.pts.isUnknown();
                const auto transportInterval=smoothContentAnchor?
                    liveSourceInterval100ns(pipeline::Rational::unknown(),activeSource->info().averageFps):0;
                const bool marginPair=adaptiveCapturePhase&&options.fg&&!presentSinkFrameGeneration(options.settings.frameGenerationBackend);
                // Admission overwrites liveTimeline for the incoming pair.
                // Retain the preceding deadline for an isolated first-copy
                // correction on fixed half-rate VFG.
                std::optional<PresentationScheduler> precedingHalfRatePair;
                if(halfRatePhaseMoved&&std::abs(liveInterval-capturePeriod)<=capturePeriod/4&&
                   !skipHalfRateRepeats&&cardTiming&&marginPair&&smoothTransportAnchor&&
                   !historyReset&&!gapCandidate&&!transaction&&previewFgMultiplier==2&&
                   presentationEffective.outputRate!=OutputRateMode::Custom&&
                   options.settings.frameGenerationBackend==FrameGenerationBackend::Vfg)
                    precedingHalfRatePair=liveTimeline;
                const int64_t pairExtra=marginPair?deadlineMargin.extra():0;
                // Room for the generated frames' own interpolation past interval + base cost.
                // Deduplicated pairs keep only their content-clock allowance: it already
                // covered the FG cost (auto + VFG high/high+low, 2026-11-13: no GPU-late
                // generated frames before this change), so their bound stays as it was;
                // the FG allowance is for 60->30 and transport pairs. (2.2.3 overhaul had
                // extended it to dedup pairs, adding up to one FG cost of capture-to-display
                // latency without a measurement; restored in the stabilisation, U3.)
                // B5: VEYRA_TEST_PHASE_NO_HYSTERESIS=1 restores the 2.2.2 cliff (A/B).
                static const bool phaseNoHysteresis=GetEnvironmentVariableW(L"VEYRA_TEST_PHASE_NO_HYSTERESIS",nullptr,0)>0;
                const bool boundedVfgPair = marginPair && cardTiming && smoothTransportAnchor && !halfRate && !phaseNoHysteresis &&
                    !rereadCached && !historyReset && !gapCandidate && previewFgMultiplier == 2 && options.fgMultiplier == 2 &&
                    !presentationEffective.variableRefresh && !presenter->vrrSync() &&
                    presentationEffective.outputRate != OutputRateMode::Custom &&
                    graph && graph->amdVfgActive() && presentationEffective.latencyProfile != LatencyProfile::Smooth;
                if (!boundedVfgPair) pairBudgetClock.reset();
                const auto budgetInterval = boundedVfgPair ? pairBudgetClock.observe(liveInterval, capturePeriod) : nominalPhaseInterval;
                const int64_t learnedAllowance=!marginPair||smoothContentAnchor?0:phaseNoHysteresis?fgBudget.phaseAllowance(host100ns(),nominalPhaseInterval):
                    phaseHysteresis.apply(host100ns(),fgBudget.fullLoadRatio(host100ns(),budgetInterval),fgBudget.fgCost100ns(host100ns()));
                const int64_t fgPhaseAllowance=pairBudgetClock.limit2x(learnedAllowance,processingAllowance,pairExtra);
                const bool ultraLowLatency=presentationEffective.latencyProfile==LatencyProfile::UltraLow;
                // C1-C3 (2.2.3 plan): latency that buys smoothness only for the Smooth profile.
                const bool smoothLatency=presentationEffective.latencyProfile==LatencyProfile::Smooth;
                const unsigned lagProfile=unsigned(presentationEffective.latencyProfile);
                int64_t contentLag=0, reserve=0;
                bool slewCapturePhase=cardTiming&&halfRate&&smoothTransportAnchor&&!rereadCached;
                if(captureCadenceRepair&&smoothContentAnchor&&!rereadCached){
                    contentLag=std::max<int64_t>(0,samplePts100ns-pkt.pts.to100ns());
                    const bool held=dedupHoldInterval100ns>0||(pairContentFps>0.0&&pairContentFps<24.0);
                    const bool halfCadence=contentDedup.smoothHalfCadence(transportInterval);
                    // A still or slow menu cannot expose the next clock beat.
                    // Learn from moving 30 Hz content and exclude lost inputs.
                    if(held)contentLagReserve.hold(liveInputReady,lagProfile);
                    else contentLagReserve.observe(liveInputReady,!gapCandidate?dedupLateSampleLag:0,transportInterval,lagProfile);
                    const int64_t targetReserve=(held||halfCadence)?contentLagReserve.peak():0;
                    const int64_t decayStep=std::max<int64_t>(5000,transportInterval/16);
                    lastContentLagReserve100ns=targetReserve>=lastContentLagReserve100ns?
                        targetReserve:std::max(targetReserve,lastContentLagReserve100ns-decayStep);
                    reserve=lastContentLagReserve100ns;
                    slewCapturePhase=true;
                }
                const auto phaseAllowance=std::max({transportInterval/2,fgPhaseAllowance,reserve});
                // Little's Law anti-starvation ceiling for LiveGpuScheduler (capacity=2):
                // prevents phase from ever drifting past ~1.67x nominalInterval (fixes #401
                // where phase drifted 42 -> 57 -> 79 ms and starved read() permanently).
                const int64_t baseSafeCap=(cardTiming&&(halfRate||dedupActive))?
                    std::max(legacyPairDelay+60000,nominalPhaseInterval*2-std::clamp(nominalPhaseInterval/3,int64_t(60000),int64_t(120000))):
                    INT64_MAX;
                const int64_t smoothPhaseOffset=fgSmoothSession?(nominalPhaseInterval/2):0;
                const int64_t schedulerSafeCap=fgSmoothSession?
                    std::max(legacyPairDelay+60000,nominalPhaseInterval*2-std::clamp(nominalPhaseInterval/8,int64_t(30000),int64_t(50000))):
                    baseSafeCap;
                const int64_t baseCappedAllowance=std::min(phaseAllowance,std::max<int64_t>(0,baseSafeCap-legacyPairDelay));
                // Keep the normal content phase through a one-slot correction or hitch dip.
                // While LiveFgRejectionHold is active, do not overwrite selected_ with
                // slewed-down pre-hold phases so recovery retains full legacyPairDelay headroom (#481).
                const int64_t basePairDelay=marginPair?
                    std::min(pairLatency.select(host100ns(),legacyPairDelay,nominalPhaseInterval,previewFgMultiplier,baseCappedAllowance,
                        slewCapturePhase,!precedingHalfRatePair&&!fgRejectionHold.held()&&!smoothPromoted3x,ultraLowLatency),baseSafeCap):
                    legacyPairDelay;
                auto pairDelay=marginPair?
                    std::min(basePairDelay+smoothPhaseOffset,schedulerSafeCap)+pairExtra:
                    (fgSmoothSession?std::min(legacyPairDelay+smoothPhaseOffset,schedulerSafeCap):legacyPairDelay);
                // Keep any phase above the new cap while it is slewing down.
                const auto basePhaseLimit=std::min(slewCapturePhase?std::max(legacyPairDelay+baseCappedAllowance,basePairDelay):
                    legacyPairDelay+baseCappedAllowance,baseSafeCap);
                const auto phaseLimit=std::min(basePhaseLimit+smoothPhaseOffset,schedulerSafeCap);
                std::optional<int64_t> pairPresentAnchor;
                const auto presentAnchorFor=[&](int64_t source){
                    if(!pairPresentAnchor){
                        if(smoothContentAnchor)
                            pairPresentAnchor=liveArrival.contentAnchor(source,samplePts100ns,liveInputReady,transportInterval);
                        else
                            pairPresentAnchor=smoothTransportAnchor?liveArrival.anchor(source,liveInputReady,nominalPhaseInterval,LiveArrivalSmoother::kPairLead100ns):liveInputReady;
                    }
                    return *pairPresentAnchor;
                };
                // DLSS can reseed after a skipped pair. XeSS
                // owns generation inside its presenter and has no graph admission.
                double captureQueuedGpuMs=0;
                if(isCapture&&!rereadCached&&!presentSinkFrameGeneration(options.settings.frameGenerationBackend)){
                    if(!pendingCompletions.empty()){
                        const auto start=std::chrono::duration_cast<std::chrono::nanoseconds>(processStart.time_since_epoch()).count()/100;
                        int64_t finish=0;
                        for(const auto& previous:pendingCompletions){
                            if(previous->output.gpuComplete())continue;
                            const auto began=std::chrono::duration_cast<std::chrono::nanoseconds>(previous->processStart.time_since_epoch()).count()/100;
                            std::optional<double> cost;
                            if(previous->output.fgEvaluated){
                                const double b=fgBudget.baseCost(start).value_or(0.0);
                                if(previous->smoothPromoted3x&&!previous->output.fgReduced){
                                    if(previous->output.fgMixedFallback){
                                        const double singleHigh=vfgChosenFgMs>0.0?vfgChosenFgMs:std::max(0.0,fgBudget.predicted(start,false).value_or(b)-b);
                                        const double singleMed=vfgFastFgMs>0.0?vfgFastFgMs:singleHigh*0.35;
                                        cost=b+singleHigh+singleMed;
                                    }else if(previous->output.fgFast){
                                        const double singleFast=vfgFastFgMs>0.0?vfgFastFgMs:std::max(0.0,fgBudget.predicted(start,false).value_or(b)-b)*0.40;
                                        cost=b+2.0*singleFast;
                                    }else{
                                        const auto pred=fgBudget.predicted(start,previous->output.historyReset||previous->output.fgRecovery);
                                        const double singleFg=vfgChosenFgMs>0.0?vfgChosenFgMs:std::max(0.0,pred.value_or(b)-b);
                                        cost=(pred||vfgChosenFgMs>0.0)?std::optional<double>{b+2.0*singleFg}:pred;
                                    }
                                }else if(previous->output.fgMixedFallback&&!previous->output.fgReduced&&vfgMixedFgMs>0.0){
                                    cost=b+vfgMixedFgMs;
                                }else if(previous->output.fgFast&&!previous->output.fgReduced&&vfgFastFgMs>0.0){
                                    cost=b+vfgFastFgMs;
                                }else if(previous->output.fgReduced){
                                    const double single=previous->output.fgFast?(vfgFastFgMs>0.0?vfgFastFgMs/double(std::max(1u,previewFgMultiplier-1)):4.5):
                                        (frameFlow?frameFlow->snapshot(start,false).gpuTiming[size_t(diagnostics::GpuStage::Fg1)].p95.value_or(0.0):0.0);
                                    cost=single>0.0?std::optional<double>{b+single}:fgBudget.predicted(start,previous->output.historyReset||previous->output.fgRecovery);
                                }else{
                                    cost=fgBudget.predicted(start,previous->output.historyReset||previous->output.fgRecovery);
                                }
                            }else{
                                cost=fgBudget.baseCost(start);
                            }
                            finish=std::max({finish,began,previous->predictedGpuStart100ns})+int64_t(cost.value_or(0)*10000);
                        }
                        captureQueuedGpuMs=double(std::max<int64_t>(0,finish-start))/10000.0;
                    }
                    const auto presentP95=livePresentGpu.p95();
                    admitFg=[&,presentP95,captureQueuedGpuMs](const pipeline::FrameBatch& batch,bool warmingHistory){
                        // Physical capture and PS5 delivery clocks are not
                        // guaranteed to match the host clock. Anchor each new
                        // input pair before enhancement, so a 59.94-vs-60Hz
                        // mismatch cannot accumulate into a stale deadline.
                        // Never extend it based on processing/ready completion.
                        // Under Auto-Dedup (smoothContentAnchor), pollCompletions trains
                        // pairLatency relative to presentAnchorFor(b100ns) (+transportInterval/2
                        // ahead of liveInputReady), and late callbacks receive liveGeneratedGrace
                        // relative to liveInputReady; align the admission anchor to
                        // max(presentAnchor, liveInputReady) so admission and observation share
                        // the exact same reference clock (#481).
                        const int64_t admissionAnchor=smoothContentAnchor?
                            std::max(presentAnchorFor(batch.b100ns),liveInputReady):liveInputReady;
                        if(pairAnchoredLive)liveTimeline.resetPair(batch.identity.epoch,batch.b100ns,admissionAnchor,pairDelay);
                        else if(!liveTimeline.anchored(batch.identity.epoch))liveTimeline.reset(batch.identity.epoch,batch.b100ns,liveInputReady,liveSourceInterval100ns(pkt.duration,activeSource->info().averageFps));
                        const auto interval=nominalPhaseInterval;
                        const auto a=(historyReset||batch.b100ns<=batch.a100ns||batch.b100ns-batch.a100ns>10000000)?batch.b100ns-interval:batch.a100ns;
                        const auto lastGenerated=pipeline::FrameBatch::interpolate(a,batch.b100ns,pairFgMultiplier-1,pairFgMultiplier);
                        // A warmingHistory (SceneCut / history-reseed) evaluation outputs ZERO
                        // generated frames; it only needs to finish before real frame B is due (#481).
                        const auto targetPts=warmingHistory?batch.b100ns:lastGenerated;
                        const auto now=host100ns();
                        const double elapsed=elapsedMs(processStart);
                        const auto earliest=now+fgBudget.requiredDeadlineLead(now,elapsed,presentP95,warmingHistory,captureQueuedGpuMs);
                        const bool held=vfgCostSettling.holding(now);
                        // The first refresh of a still (A1) pairs the last new picture with its own
                        // hold 2.5-3 beats later: no motion to generate, and its midpoint is long
                        // past, so it would only push the learned phase up (review P2). Only that
                        // pair: later refreshes span one hold interval and keep their FG (a still
                        // is never "zero compute"; comparing with the nominal beat instead skipped
                        // every refresh of a still that had no learned beat).
                        const bool stretchedHold=dedupHoldInterval100ns>0&&batch.b100ns-batch.a100ns>dedupHoldInterval100ns*5/4;
                        // Allow enforceAdmissionFloor during warmingHistory too (bounded by phaseLimit)
                        // so a low learned phase cannot permanently reject history reseeds (#481),
                        // while keeping steady-state pairLatency.observe restricted to !warmingHistory.
                        const bool adjustFloor=!smoothPromoted3x&&marginPair&&pairAnchoredLive&&!historyReset&&!held&&!stretchedHold&&!fgRejectionHold.held();
                        const bool observePhase=adjustFloor&&!warmingHistory;
                        const auto neededPhase=earliest-admissionAnchor+batch.b100ns-targetPts-pairExtra;
                        if(adjustFloor){
                            const auto transient=precedingHalfRatePair?std::optional{std::max<int64_t>(0,pairDelay-pairExtra-smoothPhaseOffset)}:std::nullopt;
                            const auto limit2x=std::max<int64_t>(0,phaseLimit-smoothPhaseOffset);
                            const auto floor2x=pairLatency.enforceAdmissionFloor(neededPhase-smoothPhaseOffset,limit2x,transient);
                            pairDelay=std::min(floor2x+smoothPhaseOffset,schedulerSafeCap)+pairExtra;
                            liveTimeline.resetPair(batch.identity.epoch,batch.b100ns,admissionAnchor,pairDelay);
                        }else if(!smoothPromoted3x&&fgRejectionHold.held()&&marginPair&&pairAnchoredLive&&!historyReset&&!held&&!stretchedHold){
                            // While held, evaluate resumption against the reachable phase ceiling
                            // without mutating pairLatency.selected_, preventing a 2X deadlock when
                            // the workload fits within phaseLimit but needs fgPhaseAllowance.
                            const auto limit2x=std::max<int64_t>(0,phaseLimit-smoothPhaseOffset);
                            const auto dryFloor2x=pairLatency.enforceAdmissionFloor(neededPhase-smoothPhaseOffset,limit2x,std::max<int64_t>(0,pairDelay-pairExtra-smoothPhaseOffset));
                            const auto dryDelay=std::min(dryFloor2x+smoothPhaseOffset,schedulerSafeCap)+pairExtra;
                            liveTimeline.resetPair(batch.identity.epoch,batch.b100ns,admissionAnchor,dryDelay);
                        }
                        const auto deadline=liveTimeline.deadline(targetPts);
                        const double nomMs=double(std::max<int64_t>(1,nominalPhaseInterval))/10000.0;
                        const double base=fgBudget.baseCost(now).value_or(0),progress=std::clamp(elapsed,0.0,captureQueuedGpuMs+base),blit=std::max(0.0,presentP95);
                        // 2X has no lower FG tier: "stepping it down" turns frame generation off for
                        // the whole session. Keep 2.2.2's per-pair admission there; the whole-tier
                        // sustainability gate and the full-tier cooldown only choose between 3X/4X
                        // and a reduced 2X. Never let 2X rejections pollute fullTierBackoffShift (#496).
                        const bool lowerTier=previewFgMultiplier>=3;
                        if(lowerTier&&(fullTierProbeDisabled||fullTierBackoffShift>0)&&fullTierDisabledAtNomMs>0.0&&nomMs>fullTierDisabledAtNomMs*1.15){
                            const double prevNomMs=fullTierDisabledAtNomMs;
                            clearFullTierBackoff();
                            veyra::log::info("fg-probe",std::format("backend={} revision={} fullTierNomGrew=1 prevNomMs={:.2f} nomMs={:.2f} (budget widened; clearing full-tier probe backoff)",
                                frameGenerationBackendName(options.settings.frameGenerationBackend),options.settings.revision,prevNomMs,nomMs));
                        }
                        // Smart probe suppression: only skip a scheduled probe when a very fresh
                        // (<10 s) measurement is still clearly over budget (>1.05x); otherwise let
                        // the probe run so transient spikes never lock out recovery.
                        const double fullTierNomMs=double(std::max<int64_t>(1,fullTierInterval(nominalPhaseInterval)))/10000.0;
                        if(lowerTier&&!warmingHistory&&!historyReset&&fullTierBackoffShift>0&&now>=fullTierCooldownUntil&&
                           vfgChosenFgMs>0.0&&(base+vfgChosenFgMs+blit)>fullTierNomMs*1.05&&(now-vfgChosenAt)<100000000LL){
                            fullTierCooldownUntil=now+(int64_t(80000000)<<std::min(fullTierBackoffShift,2u));
                            fullTierBackoffShift=std::min(fullTierBackoffShift+1u,2u);
                            fullTierDisabledAtNomMs=fullTierNomMs;
                        }
                        const bool fullTierCooling=lowerTier&&!warmingHistory&&!historyReset&&(now<fullTierCooldownUntil||fullTierProbeDisabled);
                        const bool sustainable=!lowerTier||warmingHistory||fgBudget.sustainableForInterval(now,fullTierInterval(nominalPhaseInterval),presentP95,captureQueuedGpuMs);
                        // B3 (2.2.3 plan, revised after review): while LiveFgRejectionHold holds, the
                        // pair is still judged by the regular rules below (full tier, reduced tier,
                        // faster model). If that would run FG and the FG cost estimate is fresh, the
                        // pair is a dry-run admission for the hold and is not run (its generated
                        // frames would only expire). If the estimate went stale while held (no FG
                        // sample for 2 s), a full-tier pair runs for real as a measuring probe (frames
                        // expire, the cost model updates), so a transient overload cannot pin the hold;
                        // a reduced or faster-model pair never updates that estimate, so it runs and
                        // counts toward resuming, like a 2.2.2 held probe. VEYRA_TEST_LEGACY_REJECTION_HOLD=1:
                        // the 2.2.2 rule.
                        const bool dryRun=!legacyRejectionHold&&marginPair&&fgRejectionHold.held()&&!historyReset;
                        const int64_t g1Deadline=smoothPromoted3x&&!warmingHistory?
                            liveTimeline.deadline(pipeline::FrameBatch::interpolate(a,batch.b100ns,1,3)):0;
                        const double liveIntervalMs=double(std::max<int64_t>(1,liveInterval))/10000.0;
                        const double budgetIntervalMs=smoothPromoted3x?liveIntervalMs:nomMs;
                        bool admitted=false;
                        if(smoothPromoted3x){
                            if(!stretchedHold&&!held){
                                if(warmingHistory){
                                    admitted=deadline>=earliest;
                                }else{
                                    const double singleFg=vfgChosenFgMs>0.0?vfgChosenFgMs:std::max(0.0,fgBudget.predicted(now,false).value_or(base)-base);
                                    const double costG1Ms=std::max(0.0,captureQueuedGpuMs+base+singleFg-progress)+blit;
                                    const double costG2Ms=std::max(0.0,captureQueuedGpuMs+base+2.0*singleFg-progress)+blit;
                                    const bool g1Fits=double(g1Deadline-now)/10000.0+10.0>=costG1Ms;
                                    const bool g2Fits=double(deadline-now)/10000.0+10.0>=costG2Ms;
                                    const bool smooth3xSustainable=(base+2.0*singleFg+blit)<=liveIntervalMs*1.04;
                                    const bool smoothQueueOk=captureQueuedGpuMs<=liveIntervalMs*0.35;
                                    admitted=g1Fits&&g2Fits&&smooth3xSustainable&&smoothQueueOk;
                                }
                            }
                        }else{
                            admitted=!stretchedHold&&!held&&!fullTierCooling&&sustainable&&fgBudget.admitBy(deadline,earliest);
                        }
                        if(observePhase&&!admitted&&!dryRun&&!fullTierCooling&&!precedingHalfRatePair)pairLatency.observe(now,neededPhase);
                        if(admitted&&!warmingHistory&&!historyReset){
                            fullTierStepDownStreak=0;
                            if(lowerTier&&fullTierBackoffShift>0){
                                if(!fullTierProbeActive)fileFgWarmGroups=0;
                                fullTierProbeActive=true;fullTierProbeOverStreak=0;
                            }
                        }
                        logAdmission(batch,now,deadline,elapsed,presentP95,admitted,warmingHistory,pairAnchoredLive?(isStream?"decoded-pair":"capture-pair"):"continuous",g1Deadline,captureQueuedGpuMs,pairFgMultiplier);
                        auto decision=admitted?pipeline::EnhanceGraph::FgDecision::Evaluate:pipeline::EnhanceGraph::FgDecision::Skip;
                        // Step A0: For VFG High 3X/4X over budget, step down to High+Medium mixed 3X/4X
                        // (middle subframe High, side subframes Medium) BEFORE slashing multiplier to 2X.
                        if(!admitted&&!held&&!historyReset&&!stretchedHold&&!warmingHistory&&
                           options.settings.frameGenerationBackend==FrameGenerationBackend::Vfg&&
                           options.settings.vfgQuality==2&&pairFgMultiplier>=3&&graph->vfgFastReady()){
                            const double chosenEst=std::max(0.0,fgBudget.predicted(now,false).value_or(base)-base);
                            const double singleHigh=smoothPromoted3x&&vfgChosenFgMs>0.0?vfgChosenFgMs:chosenEst/double(std::max(1u,previewFgMultiplier-1));
                            const double singleMed=smoothPromoted3x&&vfgFastFgMs>0.0?vfgFastFgMs:singleHigh*0.35;
                            const double mixedEst=(!smoothPromoted3x&&vfgMixedFgMs>0.0)?vfgMixedFgMs:(singleHigh+double(pairFgMultiplier-2)*singleMed);
                            const bool mixedFitsG1=!smoothPromoted3x||(double(g1Deadline-now)/10000.0+10.0>=std::max(0.0,captureQueuedGpuMs+base+singleMed-progress)+blit);
                            const bool mixedFitsDeadline=mixedFitsG1&&double(deadline-now)/10000+10>=std::max(0.0,captureQueuedGpuMs+base+mixedEst-progress)+blit;
                            const bool mixedSustainable=(base+mixedEst+blit)<=budgetIntervalMs*1.04;
                            if(mixedEst>0.0&&mixedFitsDeadline&&mixedSustainable){
                                decision=pipeline::EnhanceGraph::FgDecision::MixedForBudget;
                                ++vfgMixedBudgetPairs;
                                if(now>=nextVfgFastLog){
                                    nextVfgFastLog=now+10000000;
                                    veyra::log::info("vfg-mixed-fallback",std::format("revision={} mixedPairs={} chosenFgMs={:.2f} mixedFgMs={:.2f} mult={}X (High+Medium mixed keeps full target FPS instead of dropping to 2X)",options.settings.revision,vfgMixedBudgetPairs,vfgChosenFgMs,vfgMixedFgMs,pairFgMultiplier));
                                }
                            }
                        }
                        // Step A: Prefer VFG Auto-Regulate (FastForBudget = all-Medium 2X/3X/4X)
                        // BEFORE stepping down to Reduced 2X, so 3X/4X stays at full output FPS when Medium fits!
                        if(decision!=pipeline::EnhanceGraph::FgDecision::MixedForBudget&&smoothAnchor&&options.settings.vfgAutoRegulate&&previewFgMultiplier>=2&&!warmingHistory&&graph->vfgFastReady()){
                            if(!admitted&&!held&&!historyReset&&!stretchedHold){
                                const double chosenEst=std::max(0.0,fgBudget.predicted(now,false).value_or(base)-base);
                                const double fastSingleEst=vfgFastFgMs>0?vfgFastFgMs:chosenEst*0.40;
                                const double fastModelEst=smoothPromoted3x?(fastSingleEst*2.0):fastSingleEst;
                                const bool fastFitsG1=!smoothPromoted3x||(double(g1Deadline-now)/10000.0+10.0>=std::max(0.0,captureQueuedGpuMs+base+fastSingleEst-progress)+blit);
                                const bool fastFitsDeadline=fastFitsG1&&double(deadline-now)/10000+10>=std::max(0.0,captureQueuedGpuMs+base+fastModelEst-progress)+blit;
                                const bool fastSustainable=(base+fastModelEst+blit)<=budgetIntervalMs*1.04;
                                if(fastFitsDeadline&&fastSustainable)decision=pipeline::EnhanceGraph::FgDecision::FastForBudget;
                            }else if(admitted&&!displayLockActive&&pairFgMultiplier==2&&vfgChosenFgMs>0&&presentationEffective.display!=DisplaySync::Tearing&&!presenter->vrrSync()){
                                const auto grid=presenter->refreshGrid();
                                const double chosen=now-vfgChosenAt>=40000000?vfgChosenFgMs*.7:vfgChosenFgMs;
                                const auto ready=now+int64_t((std::max(0.0,captureQueuedGpuMs+base+chosen-progress)+blit+1)*10000);
                                if(now-grid.lastVblank100ns<10000000&&liveFramesShareRefresh(ready,presentAnchorFor(batch.b100ns)+pairDelay,grid.lastVblank100ns,grid.period100ns,grid.latch100ns))decision=pipeline::EnhanceGraph::FgDecision::Fast;
                            }
                            if(decision==pipeline::EnhanceGraph::FgDecision::Fast)++vfgFastPairs;
                            else if(decision==pipeline::EnhanceGraph::FgDecision::FastForBudget)++vfgFastBudgetPairs;
                            if(now>=nextVfgFastLog&&(vfgFastPairs||vfgFastBudgetPairs)){
                                nextVfgFastLog=now+10000000;
                                veyra::log::info("vfg-fast",std::format("revision={} refreshPairs={} budgetPairs={} chosenPairs={} chosenFgMs={:.2f} fastFgMs={:.2f} latchMs={:.2f} (session totals: pairs run with the next faster model because the chosen one would miss the refresh or the budget, and pairs run with the chosen one)",options.settings.revision,vfgFastPairs,vfgFastBudgetPairs,vfgChosenPairs,vfgChosenFgMs,vfgFastFgMs,presenter->refreshGrid().latch100ns/10000));
                            }
                        }
                        // Step B: Over-budget 3X/4X fallback to Reduced 2X (or ReducedFast 2X Medium for VFG)
                        // when FastForBudget is unavailable or also exceeds the nominal interval budget.
                        if(decision==pipeline::EnhanceGraph::FgDecision::Skip&&!admitted&&!held&&!warmingHistory&&!historyReset&&!stretchedHold&&reducedGroups&&pairFgMultiplier>=3&&
                           (options.settings.frameGenerationBackend==FrameGenerationBackend::Rife||
                            options.settings.frameGenerationBackend==FrameGenerationBackend::Vfg||
                            options.settings.frameGenerationBackend==FrameGenerationBackend::AmdVfg||
                            options.settings.frameGenerationBackend==FrameGenerationBackend::Dlss)){
                            std::optional<double> first=options.settings.frameGenerationBackend==FrameGenerationBackend::Rife?
                                fgBudget.singleInterpolationCost(now):
                                (frameFlow?frameFlow->snapshot(now,false).gpuTiming[size_t(diagnostics::GpuStage::Fg1)].p95:std::optional<double>{});
                            if(!first&&options.settings.frameGenerationBackend!=FrameGenerationBackend::Rife){
                                const double chosenEst=smoothPromoted3x&&vfgChosenFgMs>0.0?vfgChosenFgMs:std::max(0.0,fgBudget.predicted(now,false).value_or(base)-base);
                                if(chosenEst>0)first=chosenEst/double(std::max(1u,previewFgMultiplier-1));
                            }
                            const auto midpoint=liveTimeline.deadline(pipeline::FrameBatch::interpolate(a,batch.b100ns,1,2));
                            const auto reducedOutputInterval=smoothPromoted3x?(liveInterval/pairFgMultiplier):(interval/previewFgMultiplier);
                            const bool rifeQueueOk=options.settings.frameGenerationBackend!=FrameGenerationBackend::Rife||
                                std::all_of(pendingCompletions.begin(),pendingCompletions.end(),[](const auto& group){return group->output.gpuComplete();});
                            const bool reducedSustainable=first&&(base+*first+blit)<=budgetIntervalMs*1.04;
                            if(first&&reducedSustainable&&rifeQueueOk&&
                               fgBudget.canAdmitReduced(now,midpoint,reducedOutputInterval,elapsed,presentP95,first,captureQueuedGpuMs)){
                                decision=pipeline::EnhanceGraph::FgDecision::Reduced;
                                ++fgReducedPairs;
                            }else if(options.settings.frameGenerationBackend==FrameGenerationBackend::Vfg&&options.settings.vfgAutoRegulate&&graph->vfgFastReady()){
                                const double fastSingle=vfgFastFgMs>0.0?vfgFastFgMs/double(std::max(1u,previewFgMultiplier-1)):(first?*first*0.40:0.0);
                                if(fastSingle>0.0&&(base+fastSingle+blit)<=budgetIntervalMs*1.04&&
                                   fgBudget.canAdmitReduced(now,midpoint,reducedOutputInterval,elapsed,presentP95,fastSingle,captureQueuedGpuMs)){
                                    decision=pipeline::EnhanceGraph::FgDecision::ReducedFast;
                                    ++fgReducedPairs;
                                    ++vfgFastBudgetPairs;
                                }
                            }
                            if((decision==pipeline::EnhanceGraph::FgDecision::Reduced||decision==pipeline::EnhanceGraph::FgDecision::ReducedFast)&&now>=nextFgReducedLog){
                                nextFgReducedLog=now+10000000;
                                veyra::log::info("live-fg-admission",std::format("timeline={} revision={} source={} backend={} reduced={} requestedMultiplier={} reducedPairs={} remainingMidpointMs={:.3f} singleGpuP95Ms={:.3f} predictedFullMs={:.3f}",
                                    pairAnchoredLive?(isStream?"decoded-pair":"capture-pair"):"continuous",batch.identity.settingsRevision,batch.identity.sourceFrameId,frameGenerationBackendName(options.settings.frameGenerationBackend),decision==pipeline::EnhanceGraph::FgDecision::ReducedFast?"2X-fast":"2X",pairFgMultiplier,fgReducedPairs,double(midpoint-now)/10000,first.value_or(-1),fgBudget.predictedFull(now).value_or(-1)));
                            }
                        }
                        // Engage exponential full-tier cooldown (8 -> 16 -> 32 s) only after 3
                        // consecutive 3X/4X+ step-downs so a single cold-start JIT or transient
                        // jitter pair never locks the session into 2X for 8+ seconds (#496).
                        if(lowerTier&&!admitted&&!fullTierCooling&&!held&&!warmingHistory&&!historyReset&&
                           (decision==pipeline::EnhanceGraph::FgDecision::FastForBudget||
                            decision==pipeline::EnhanceGraph::FgDecision::MixedForBudget||
                            decision==pipeline::EnhanceGraph::FgDecision::Reduced||
                            decision==pipeline::EnhanceGraph::FgDecision::ReducedFast)){
                            if(++fullTierStepDownStreak>=3u){
                                fullTierCooldownUntil=now+(int64_t(80000000)<<std::min(fullTierBackoffShift,2u));
                                fullTierBackoffShift=std::min(fullTierBackoffShift+1u,2u);
                                fullTierStepDownStreak=0;
                                fullTierProbeActive=false;fullTierProbeCleanSince=0;fullTierProbeOverStreak=0;
                                fullTierDisabledAtNomMs=nomMs;
                                fgBudget.noteStepDown(now);
                            }
                        }
                        // B6 (2.2.3 plan): DLSS, FSR, ANR and AMF FRC lose their history on a skip, so
                        // the next pair only reseeds and shows no generated frame: one rejection cost
                        // two groups. As on the file path, a rejected pair that can afford a warmup
                        // evaluation seeds the history instead (VFG keeps history across skips; RIFE
                        // has none). Not while held by the probe backoff or the rejection hold.
                        bool heldProbe=false;
                        if(dryRun&&decision!=pipeline::EnhanceGraph::FgDecision::Skip){
                            if(fgBudget.fgEstimateFresh(now)){capturePairDryFeasible=true;decision=pipeline::EnhanceGraph::FgDecision::Skip;}
                            else heldProbe=true;
                        }
                        bool seeded=false;
                        if(decision==pipeline::EnhanceGraph::FgDecision::Skip&&!admitted&&!dryRun&&!stretchedHold&&!held&&!warmingHistory&&!historyReset&&
                           options.settings.frameGenerationBackend!=FrameGenerationBackend::Vfg&&options.settings.frameGenerationBackend!=FrameGenerationBackend::AmdVfg&&options.settings.frameGenerationBackend!=FrameGenerationBackend::Rife&&
                           !legacyRejectionHold&&fgBudget.canAdmit(now,deadline,elapsed,presentP95,true,captureQueuedGpuMs)){
                            decision=pipeline::EnhanceGraph::FgDecision::Seed;seeded=true;
                        }
                        {
                            const auto span=batch.b100ns-batch.a100ns;
                            const bool shortPair=!historyReset&&span>0&&nominalPhaseInterval>0&&span*4<nominalPhaseInterval*3;
                            fgShortPairs+=shortPair;
                            using D=pipeline::EnhanceGraph::FgDecision;
                            const FgReason reason=decision==D::Evaluate?(warmingHistory?FgWarmup:FgAdmitted):
                                (decision==D::Fast||decision==D::FastForBudget||decision==D::MixedForBudget)?FgFaster:
                                (decision==D::Reduced||decision==D::ReducedFast)?FgReduced:
                                capturePairDryFeasible?FgDryRun:stretchedHold?FgLateShort:held?FgSettling:fullTierCooling?FgCooling:!sustainable?FgUnsustainable:shortPair?FgLateShort:FgLate;
                            ++fgReasons[reason];
                            fgSeeded+=seeded;
                            capturePairShort=reason==FgLateShort||stretchedHold;
                            capturePairSkipExcused=reason==FgLateShort||reason==FgDryRun||stretchedHold;
                            capturePairHeldProbe=heldProbe&&decision==pipeline::EnhanceGraph::FgDecision::Evaluate;
                        }
                        capturePairDecision=decision;
                        return decision;
                    };
                }
                // File playback checks both the first output and whole-group
                // deadlines against the audio clock, including older queued
                // GPU work. The real frame retains its original media PTS.
                double queuedGpuMs=0;
                if(!isCapture&&!isImage&&!rereadCached&&!transaction&&options.fg&&!presentSinkFrameGeneration(options.settings.frameGenerationBackend)){
                    {
                        const auto start=std::chrono::duration_cast<std::chrono::nanoseconds>(processStart.time_since_epoch()).count()/100;
                        int64_t finish=0;
                        for(const auto& previous:pendingCompletions){
                            if(previous->output.gpuComplete())continue;
                            const auto began=std::chrono::duration_cast<std::chrono::nanoseconds>(previous->processStart.time_since_epoch()).count()/100;
                            auto cost=previous->output.fgEvaluated?fgBudget.predicted(start,previous->output.historyReset||previous->output.fgRecovery):fgBudget.baseCost(start);
                            if(vfgMeasuredReducedQueue&&options.settings.frameGenerationBackend==FrameGenerationBackend::Vfg&&previous->output.fgReduced){
                                const auto first=frameFlow->snapshot(start,false).gpuTiming[size_t(diagnostics::GpuStage::Fg1)].p95;
                                const auto measured=vfgQueuedGroupCost(cost,fgBudget.baseCost(start),first,true,previous->output.fgEvaluated,previous->output.historyReset||previous->output.fgRecovery);
                                if(cost&&measured&&*measured<*cost&&start>=nextVfgQueueLog){nextVfgQueueLog=start+10000000;
                                    veyra::log::info("vfg-queue-budget",std::format("source={} queuedReduced=2X requested={} fullEstimateMs={:.3f} singleEstimateMs={:.3f} (base plus measured first interpolation; deadlines unchanged)",previous->output.batch.identity.sourceFrameId,options.fgMultiplier,*cost,*measured));}
                                cost=measured;
                            }
                            finish=std::max({finish,began,previous->predictedGpuStart100ns})+int64_t(cost.value_or(0)*10000);
                        }
                        queuedGpuMs=double(std::max<int64_t>(0,finish-start))/10000;
                    }
                    admitFg=[&,historyReset,queuedGpuMs](const pipeline::FrameBatch& batch,bool warmingHistory){
                        if(fileAwaitingVideo)return pipeline::EnhanceGraph::FgDecision::Evaluate; // Bounded startup lookahead; audio has not started.
                        const auto interval=liveSourceInterval100ns(pkt.duration,activeSource->info().averageFps);
                        const auto a=(historyReset||batch.b100ns<=batch.a100ns||batch.b100ns-batch.a100ns>10000000)?batch.b100ns-interval:batch.a100ns;
                        const auto lastGenerated=pipeline::FrameBatch::interpolate(a,batch.b100ns,previewFgMultiplier-1,previewFgMultiplier);
                        const auto now=host100ns();
                        const auto media=int64_t(nowMs()*10000.0);
                        const auto firstPts=pipeline::FrameBatch::interpolate(a,batch.b100ns,1,previewFgMultiplier);
                        const auto firstDeadline=now+int64_t((firstPts-media)/playbackRate),deadline=now+int64_t((lastGenerated-media)/playbackRate);
                        // Preserve file admission's RIFE group estimate. The
                        // independently timed prefix is used by live 3X pairs.
                        const auto firstStage=options.settings.frameGenerationBackend==FrameGenerationBackend::Rife?diagnostics::GpuStage::FgBatch:diagnostics::GpuStage::Fg1;
                        const auto first=frameFlow->snapshot(now,false).gpuTiming[size_t(firstStage)].p95;
                        const auto elapsed=elapsedMs(processStart),blit=livePresentGpu.p95();
                        const auto nominalInterval=int64_t(interval/playbackRate);
                        const double nomMs=double(std::max<int64_t>(1,nominalInterval))/10000.0;
                        const double base=fgBudget.baseCost(now).value_or(0.0);
                        const double progress=std::clamp(elapsed,0.0,queuedGpuMs+base);
                        const auto outputInterval=nominalInterval/previewFgMultiplier;
                        bool retainedFits=true;
                        if(vfgRetainOverload&&!warmingHistory){
                            const auto baseOpt=fgBudget.baseCost(now),whole=fgBudget.predicted(now,false);
                            // Only replace the missing FG component; a fresh full
                            // sample still uses the original shared admission.
                            if(baseOpt&&whole&&*whole<=*baseOpt+0.000001){
                                const auto retained=vfgOverload.severeTotal(baseOpt,first,nomMs);
                                if(retained){
                                    retainedFits=VfgOverloadEstimate::fits(*retained,*baseOpt,double(deadline-now)/10000,double(outputInterval)/10000,elapsed,queuedGpuMs,blit);
                                    if(!retainedFits&&now>=nextVfgOverloadLog){nextVfgOverloadLog=now+10000000;
                                        veyra::log::info("fg-overload-budget",std::format("backend={} source={} requested={} fullCostExpired=1 retainedTotalEstimateMs={:.3f} currentFirstGpuP95Ms={:.3f} (retained estimate, not new GPU sample; deadlines unchanged)",frameGenerationBackendName(options.settings.frameGenerationBackend),batch.identity.sourceFrameId,options.fgMultiplier,*retained,*first));}
                                }
                            }
                        }
                        // As on the capture path: only 3X/4X have a lower tier to step down to (#496).
                        const bool lowerTier=previewFgMultiplier>=3;
                        if(lowerTier&&(fullTierProbeDisabled||fullTierBackoffShift>0)&&fullTierDisabledAtNomMs>0.0&&nomMs>fullTierDisabledAtNomMs*1.15){
                            const double prevNomMs=fullTierDisabledAtNomMs;
                            clearFullTierBackoff();
                            veyra::log::info("fg-probe",std::format("backend={} revision={} fullTierNomGrew=1 prevNomMs={:.2f} nomMs={:.2f} (budget widened; clearing full-tier probe backoff)",
                                frameGenerationBackendName(options.settings.frameGenerationBackend),options.settings.revision,prevNomMs,nomMs));
                        }
                        // Smart probe suppression + proactive sustainability on file playback:
                        // Audio lookahead (~50 ms) is much larger than a 33.3 ms frame period, so
                        // checking only the audio deadline allowed unsustainable 4K VFG 3X (>33.3 ms)
                        // to saturate the GPU at 100% forever instead of stepping down cleanly.
                        if(lowerTier&&!warmingHistory&&!historyReset&&fullTierBackoffShift>0&&now>=fullTierCooldownUntil&&
                           vfgChosenFgMs>0.0&&(base+vfgChosenFgMs+blit)>nomMs*1.05&&(now-vfgChosenAt)<100000000LL){
                            fullTierCooldownUntil=now+(int64_t(80000000)<<std::min(fullTierBackoffShift,2u));
                            fullTierBackoffShift=std::min(fullTierBackoffShift+1u,2u);
                            fullTierDisabledAtNomMs=nomMs;
                        }
                        const bool fullTierCooling=lowerTier&&!warmingHistory&&!historyReset&&(now<fullTierCooldownUntil||fullTierProbeDisabled);
                        const bool fileSustainable=!lowerTier||warmingHistory||fgBudget.sustainableForInterval(now,nominalInterval,blit,queuedGpuMs);
                        const auto originalAdmission=fgBudget.admitFile(now,firstDeadline,deadline,outputInterval,elapsed,blit,first,warmingHistory,queuedGpuMs,options.settings.fgStrictAdmission);
                        const bool overloadProbe=originalAdmission&&!retainedFits&&!fullTierCooling&&fileSustainable&&vfgOverload.allowProbe(now);
                        if(overloadProbe)veyra::log::info("vfg-overload-probe",std::format("source={} requested={} probeIntervalMs=30000 (one full group using original admission; no deadline extension)",batch.identity.sourceFrameId,options.fgMultiplier));
                        const auto admitted=!fullTierCooling&&fileSustainable&&originalAdmission&&(retainedFits||overloadProbe);
                        if(admitted&&!warmingHistory&&!historyReset){
                            fullTierStepDownStreak=0;
                            if(lowerTier&&fullTierBackoffShift>0){
                                if(!fullTierProbeActive)fileFgWarmGroups=0;
                                fullTierProbeActive=true;fullTierProbeOverStreak=0;
                            }
                        }
                        logAdmission(batch,now,deadline,elapsed,blit,admitted,warmingHistory,"file-audio",firstDeadline,queuedGpuMs);
                        if(admitted)return pipeline::EnhanceGraph::FgDecision::Evaluate;
                        auto engageFileCooldown=[&]{
                            if(lowerTier&&!fullTierCooling&&!warmingHistory&&!historyReset){
                                if(++fullTierStepDownStreak>=3u){
                                    fullTierCooldownUntil=now+(int64_t(80000000)<<std::min(fullTierBackoffShift,2u));
                                    fullTierBackoffShift=std::min(fullTierBackoffShift+1u,2u);
                                    fullTierStepDownStreak=0;
                                    fullTierProbeActive=false;fullTierProbeCleanSince=0;fullTierProbeOverStreak=0;
                                    fullTierDisabledAtNomMs=nomMs;
                                    fgBudget.noteStepDown(now);
                                }
                            }
                        };
                        // Step A0: For VFG High 3X/4X over budget, step down to High+Medium mixed 3X/4X
                        // (middle subframe High, side subframes Medium) BEFORE dropping multiplier to 2X.
                        if(options.settings.frameGenerationBackend==FrameGenerationBackend::Vfg&&
                           options.settings.vfgQuality==2&&previewFgMultiplier>=3&&!warmingHistory&&!historyReset&&graph->vfgFastReady()){
                            const double chosenEst=std::max(0.0,fgBudget.predicted(now,false).value_or(base)-base);
                            const double singleHigh=chosenEst/double(previewFgMultiplier-1);
                            const double mixedEst=vfgMixedFgMs>0.0?vfgMixedFgMs:(singleHigh+double(previewFgMultiplier-2)*(singleHigh*0.35));
                            const bool mixedFitsDeadline=double(deadline-now)/10000+double(outputInterval)/10000>=std::max(0.0,queuedGpuMs+base+mixedEst-progress)+blit;
                            const bool mixedSustainable=(base+mixedEst+blit)<=nomMs*0.99;
                            if(mixedEst>0.0&&mixedFitsDeadline&&mixedSustainable){
                                ++vfgMixedBudgetPairs;
                                engageFileCooldown();
                                if(now>=nextVfgFastLog){
                                    nextVfgFastLog=now+10000000;
                                    veyra::log::info("vfg-mixed-fallback",std::format("timeline=file-audio revision={} mixedPairs={} chosenFgMs={:.2f} mixedFgMs={:.2f} mult={}X (file playback stepped down to High+Medium mixed for budget)",options.settings.revision,vfgMixedBudgetPairs,vfgChosenFgMs,vfgMixedFgMs,previewFgMultiplier));
                                }
                                return pipeline::EnhanceGraph::FgDecision::MixedForBudget;
                            }
                        }
                        // Step A: Prefer VFG Auto-Regulate (FastForBudget = Medium 2X/3X/4X) when
                        // enabled and sustainable before dropping multiplier to Reduced 2X.
                        if(options.settings.vfgAutoRegulate&&previewFgMultiplier>=2&&!warmingHistory&&!historyReset&&graph->vfgFastReady()){
                            const double chosenEst=std::max(0.0,fgBudget.predicted(now,false).value_or(base)-base);
                            const double fastModelEst=vfgFastFgMs>0.0?vfgFastFgMs:chosenEst*0.40;
                            const bool fastFitsDeadline=double(deadline-now)/10000+double(outputInterval)/10000>=std::max(0.0,queuedGpuMs+base+fastModelEst-progress)+blit;
                            const bool fastSustainable=(base+fastModelEst+blit)<=nomMs*0.99;
                            if(fastFitsDeadline&&fastSustainable){
                                ++vfgFastBudgetPairs;
                                engageFileCooldown();
                                if(now>=nextVfgFastLog){
                                    nextVfgFastLog=now+10000000;
                                    veyra::log::info("vfg-fast",std::format("timeline=file-audio revision={} budgetPairs={} chosenPairs={} chosenFgMs={:.2f} fastFgMs={:.2f} (file playback stepped down to faster VFG model for budget)",options.settings.revision,vfgFastBudgetPairs,vfgChosenPairs,vfgChosenFgMs,vfgFastFgMs));
                                }
                                return pipeline::EnhanceGraph::FgDecision::FastForBudget;
                            }
                        }
                        // Step B: Over budget for the full group: emit a presentable 2X
                        // midpoint instead of a whole-group hole (and stay cooled down so
                        // the GPU stays responsive and the UI reports 补帧调度降档).
                        if(reducedGroups&&!warmingHistory&&previewFgMultiplier>2){
                            std::optional<double> singleEst=first;
                            if(!singleEst){
                                const double chosenEst=std::max(0.0,fgBudget.predicted(now,false).value_or(base)-base);
                                if(chosenEst>0.0)singleEst=chosenEst/double(previewFgMultiplier-1);
                            }
                            const auto midpoint=now+int64_t((pipeline::FrameBatch::interpolate(a,batch.b100ns,1,2)-media)/playbackRate);
                            const bool reducedSustainable=singleEst&&(base+*singleEst+blit)<=nomMs*0.99;
                            if(singleEst&&reducedSustainable&&fgBudget.canAdmitReduced(now,midpoint,nominalInterval/2,elapsed,blit,singleEst,queuedGpuMs)){
                                ++fgReducedPairs;
                                engageFileCooldown();
                                if(now>=nextFgReducedLog){nextFgReducedLog=now+10000000;
                                    veyra::log::info("live-fg-admission",std::format("timeline=file-audio revision={} source={} reduced=2X requestedMultiplier={} reducedPairs={} remainingMidpointMs={:.3f} predictedFullMs={:.3f} (history kept; stepped down for GPU budget)",batch.identity.settingsRevision,batch.identity.sourceFrameId,options.fgMultiplier,fgReducedPairs,double(midpoint-now)/10000,fgBudget.predictedFull(now).value_or(-1)));}
                                return pipeline::EnhanceGraph::FgDecision::Reduced;
                            }
                            if(options.settings.frameGenerationBackend==FrameGenerationBackend::Vfg&&options.settings.vfgAutoRegulate&&graph->vfgFastReady()){
                                const double fastSingle=vfgFastFgMs>0.0?vfgFastFgMs/double(previewFgMultiplier-1):(singleEst?*singleEst*0.40:0.0);
                                if(fastSingle>0.0&&(base+fastSingle+blit)<=nomMs*0.99&&
                                   fgBudget.canAdmitReduced(now,midpoint,nominalInterval/2,elapsed,blit,fastSingle,queuedGpuMs)){
                                    ++fgReducedPairs;++vfgFastBudgetPairs;
                                    engageFileCooldown();
                                    return pipeline::EnhanceGraph::FgDecision::ReducedFast;
                                }
                            }
                        }
                        engageFileCooldown();
                        if(!warmingHistory&&fgBudget.canAdmit(now,deadline,elapsed,blit,true,queuedGpuMs))
                            return pipeline::EnhanceGraph::FgDecision::Seed;
                        return pipeline::EnhanceGraph::FgDecision::Skip;
                    };
                }
                if(graph->areaFgActive())admitFg=[&,queuedGpuMs](const pipeline::FrameBatch& batch,bool first){
                    if(areaLoad.every()!=graph->areaEvery())areaLoad={};    // another graph
                    if(first)areaLoad.restart();
                    // Once the picture itself would be late, it goes out alone.
                    if(fileAwaitingVideo||seekPreviewPending)return pipeline::EnhanceGraph::FgDecision::Evaluate;
                    const double interval=1000.0/gd.fgAreaSourceFps,aheadMs=double(batch.b100ns)/10000-nowMs()-queuedGpuMs*playbackRate;
                    const auto rate=gd.fgAreaRate();const auto every=graph->areaEvery();
                    graph->setAreaEvery(areaLoad.next(aheadMs/interval,double(areaDepth()),double(host100ns())/1e7,uint32_t(rate.outputFps()/rate.sourceFps)));
                    if(every!=graph->areaEvery())veyra::log::info("area-fg",std::format("every {} of the outputs is made: {:.1f} fps, {:.1f} pictures ahead",graph->areaEvery(),rate.outputFps()/graph->areaEvery(),aheadMs/interval));
                    return aheadMs<0?pipeline::EnhanceGraph::FgDecision::Skip:pipeline::EnhanceGraph::FgDecision::Evaluate;
                };
                uint64_t processWaitBase=0,processSubmitBase=0;double processWaitMsBase=0,processSlotWaitMs=0;
                if(resetRecord&&resetRecord->epoch==0)resetStageStart=Clock::now();
                // Bounded integration-test delay on the owner thread. It
                // exercises missed deadlines and recovery without changing
                // settings/history or inventing GPU execution timestamps.
                static const bool testVideoWorkEnabled=GetEnvironmentVariableW(L"VEYRA_TEST_VIDEO_WORK_MS",nullptr,0)!=0;
                if(deferReflexToArrival&&!paused_&&!isImage){
                    if(!presenter->beginSourceInput(reflexStallUs)){status(L"XeSS input timing failed",true);break;}
                }
                const auto currentReflexFrame=(!paused_&&!isImage)?presenter->beginReflex():0;
                if(testVideoWorkEnabled&&!isImage){
                    wchar_t testWork[16]{};
                    const auto length=GetEnvironmentVariableW(L"VEYRA_TEST_VIDEO_WORK_MS",testWork,16);
                    const int delay=length>0&&length<16?std::clamp(_wtoi(testWork),0,150):0;
                    if(delay>0)std::this_thread::sleep_for(std::chrono::milliseconds(delay));
                }
                loopTrace.mark("prepare");
                if(!presenter->beginSourceProcessing()){status(L"XeSS processing timing failed",true);break;}
                const auto sourceInterval=isCapture?nominalPhaseInterval:liveSourceInterval100ns(pkt.duration,activeSource->info().averageFps);
                if(!isCapture)fileGpuHeadroom=fileSchedulingHeadroom(sourceInterval);
                const uint64_t jobGeneration=presentationGeneration.load();
                const bool areaMode=graph->areaFgActive();
                pipeline::EnhanceGraph::FrameOutputs areaOut;
                bool processed=false;{
                    processWaitBase=ring.cpuWaitCount();processWaitMsBase=ring.cpuWaitMilliseconds();processSubmitBase=ring.submitCount();
                    processingGraph=true;
                    bool preblitOrderOk=true;
                    {OnExit processingDone{[&]{processingGraph=false;}};
                    // The first checkpoint: a frame due before the graph's first one.
                    const bool orderCaptureBlits=isCapture&&ctx.adapter().isNvidia&&graph->hdrOutput()&&
                        pairFgMultiplier>=3&&graph->amdVfgActive();
                    // A checkpoint can release the older group's last generated
                    // frame and submit the following original's blit mid-process.
                    // Put a GPU dependency ahead of subsequent graph submissions
                    // as soon as that older blit has a fence.
                    const auto checkpoint=[&]{
                        presentDuringProcess();
                        if(orderCaptureBlits&&displayLockActive&&preblitOrderOk)
                            preblitOrderOk=presenter->orderGraphAfterPreblit(ring.queue());
                    };
                    if(!historyReset)checkpoint();
                    processed=preblitOrderOk&&!injectedReject&&graph->process(frame,pts,historyReset,areaMode?areaOut:out,pkt.sequence,&pkt.colorInfo,&pkt.hardwareSurface,comparisonMode_!=0,admitFg,pairFgMultiplier,(paused_||isImage)&&transaction,checkpoint,pkt.doviEl,&pkt.doviP7,isCapture||fileGpuHeadroom);}
                    presenter->endReflex(currentReflexFrame);
                    if(!preblitOrderOk){status(L"GPU 送显队列等待失败，已停止。详见日志",true);break;}
                    processSlotWaitMs=ring.cpuWaitMilliseconds()-processWaitMsBase;
                }
                loopTrace.mark("graphSubmit");
                previewSkipSinceProcess=false;
                if(processed){
                    lastProcessedPtsMs=pts;
                    if(captureSwitch&&captureSwitch->attempted)captureSwitch.reset();
                }
                if(!processed){
                    if(captureSwitch&&captureSwitch->attempted&&retiredCapturePreview&&
                       !retiredCapturePreview->presenter&&SUCCEEDED(ctx.device()->GetDeviceRemovedReason())){
                        // The synthetic warmup does not commit the settings.
                        // If the first real input fails, resume the raw graph
                        // and restore the last working effect configuration.
                        drainLivePresentation();
                        if(!ring.drainQueue()||!ring.discardRecording()||!presenter->prepareGraphChange()){
                            status(L"设置恢复呈现排空失败，已停止",true);break;
                        }
                        std::swap(graph,retiredCapturePreview->graph);
                        capturePreparation.discard(std::move(retiredCapturePreview));
                        const auto attempted=*captureSwitch->attempted;
                        captureSwitch->attempted.reset();
                        options=captureSwitch->raw;gd=captureSwitch->rawDesc;graphBytes=0;
                        out={};hasOutput=false;
                        if(!openPreparedPresenter(options,false)){
                            if(!stop_)status(L"参数回滚失败，已停止",true);
                            break;
                        }
                        publishFrameGenerationCapabilities();
                        captureStarting=restoreCaptureSettings(attempted);
                        reset=true;pendingResetCause=pipeline::ResetReason::Settings;
                        rawFirstPresent=lastRawPresent=0;firstEnhancedRevision=0;
                        finishReset(diagnostics::ResetOutcome::RolledBack);
                        log::warn("capture-startup",std::format("event=first-input-failed revision={} restoring={}",attempted.revision,captureStarting));
                        if(!captureStarting){
                            captureSwitch.reset();
                            std::lock_guard lock(mutex_);
                            if(desired_.revision==attempted.revision)desiredNodeOrder_=options.nodeOrder;
                            desired_.rejectVideoRequest(attempted,options.snapshot());
                            snapshot_.applied=options.snapshot();snapshot_.desired=desired_;
                            snapshot_.rejectedRevision=attempted.revision;snapshot_.applying=desired_!=snapshot_.applied;
                            snapshot_.captureEnhancementLoading=false;snapshot_.backendWarning=startupFailedText;
                        }
                        continue;
                    }
                    const auto failedComponent=graph->failedBackend();
                    const bool retryVfgLow=failedComponent==FailedBackend::Fg&&usesVfgMedium(options.snapshot(),isImage)&&graph->vfgAdaMediumMemoryFault();
                    if(retryVfgLow)rememberVfg();
                    if(!transaction){
                        auto reduced=options.snapshot();
                        const bool retryStock=graph->nrModelLabFailed()&&reduced.nrModelLab.enabledModels!=0;
                        if(retryStock)reduced.nrModelLab.enabledModels=0;
                        if(retryVfgLow)lowerVfg(reduced);
                        auto goBack=std::exchange(areaPrevious,std::nullopt);
                        if(retryStock||retryVfgLow)goBack.reset();
                        if(goBack)reduced=goBack->settings;
                        const bool areaBefore=graph->areaFgActive();const double shownMs=areaShownMs();
                        const bool areaOff=!goBack&&!retryStock&&areaBefore&&failedComponent==FailedBackend::Fg;
                        if(areaOff)reduced.fgAreas=false;
                        if(SUCCEEDED(ctx.device()->GetDeviceRemovedReason())&&(goBack||areaOff||retryStock||retryVfgLow||disableFailedBackend(reduced,failedComponent))){
                            const auto attempted=options.snapshot();
                            drainLivePresentation();
                            if(!ring.drainQueue()||!ring.discardRecording()){status(L"增强故障恢复排空失败",true);break;}
                            if(!presenter->prepareGraphChange()){status(L"增强故障恢复排空失败",true);break;}
                            out={};hasOutput=false;graph->shutdown();
                            const bool cudaPoisoned=pipeline::VfgBackend::cudaProcessPoisoned();
                            if(cudaPoisoned&&reduced.frameGenerationBackend==FrameGenerationBackend::Vfg&&reduced.multiplier>1)
                                reduced.multiplier=1;
                            {std::lock_guard lock(mutex_);reduced.revision=++nextRevision_;}
                            options=PlayerOptions::from(reduced,goBack?goBack->order:options.nodeOrder,&options);
                            if(goBack)gd=goBack->desc;
                            describeStages(stageRequest(options),options.snapshot(),gd);
                            {
                                EngineWatchdog::ScopedGrace recoveryGrace(watchdog_.get(), 35000, "graph-recovery");
                                if(!initializePreview(gd,options)){if(!stop_)status(L"增强故障后的基础图重建失败",true);break;}
                            }
                            publishFrameGenerationCapabilities();
                            const bool mlToFsr3=failedComponent==FailedBackend::Fg&&attempted.frameGenerationBackend==FrameGenerationBackend::Fsr4&&
                                options.settings.frameGenerationBackend==FrameGenerationBackend::Fsr;
                            const bool mlSrToFsr3=failedComponent==FailedBackend::Sr&&attempted.fsrSrVersion==FsrSrVersion::Fsr4&&
                                attempted.usesFsrSr()&&options.settings.fsrSrVersion==FsrSrVersion::Fsr31;
                            const bool poisonedNow=cudaPoisoned||pipeline::VfgBackend::cudaProcessPoisoned();
                            backendRecoveryWarning=(goBack?std::wstring(L"参数执行失败，已整套回滚"):
                                areaOff?std::wstring(L"分区补帧运行失败，已改用普通补帧（原因见日志）"):
                                retryStock?std::wstring(L"NR 模型权重运行失败，已使用原权重；详见诊断日志"):
                                retryVfgLow?vfgFaultWarningText(attempted.vfgQuality==2,poisonedNow):
                                mlToFsr3?std::wstring(L"FSR 4 ML 运行失败，已改用 FSR 3.1；错误码见日志"):
                                mlSrToFsr3?std::wstring(L"FSR 4 ML 超分运行失败，已改用 FSR 3.1；错误码见日志"):
                                (std::wstring(backendFailureName(failedComponent))+L"运行失败，已关闭对应效果；错误码见日志"+
                                 (failedComponent==FailedBackend::Fg&&attempted.frameGenerationBackend==FrameGenerationBackend::Vfg&&poisonedNow?std::wstring(vfgCudaPoisonSuffix):std::wstring())))+
                                (backendRecoveryWarning.empty()?L"":L"；"+backendRecoveryWarning);
                            {std::lock_guard lock(mutex_);desired_.rejectVideoRequest(attempted,options.snapshot());snapshot_.desired=desired_;snapshot_.applied=options.snapshot();snapshot_.rejectedRevision=attempted.revision;snapshot_.applying=desired_!=snapshot_.applied;snapshot_.backendWarning=backendRecoveryWarning;}
                            veyra::log::warn("backend-recovery",std::format("runtime component={} disabled; rebuilt revision={} nr={} sr={} multiplier={}; retry next source frame",unsigned(failedComponent),options.settings.revision,options.nr,options.sr,options.snapshot().multiplier));
                            finishReset(diagnostics::ResetOutcome::Failed);reset=true;pendingResetCause=pipeline::ResetReason::Settings;
                            if(areaBefore)areaRestart=std::max(0.0,shownMs/1000);
                            holdFileAudio();fileAudioAlignPending=true;
                            continue;
                        }
                    }
                    if(transaction){
                        if(!ring.drainQueue()||!presenter->prepareGraphChange()){status(L"设置恢复呈现排空失败，已停止",true);break;}
                        out={};graph->shutdown();recentGraphCache.evict("process-rollback");
                        graph=std::make_unique<pipeline::EnhanceGraph>(ctx,ring,&coreCache);graphBytes=0;options=PlayerOptions::from(previous,previousOrder);
                        gd=previousDesc;
                        bool rolledBack=false;
                        {
                            EngineWatchdog::ScopedGrace rollbackGrace(watchdog_.get(), 35000, "graph-rollback");
                            rolledBack=graph->initialize(gd,&stop_)&&openPreparedPresenter(options)&&graph->process(frame,pts,true,out,pkt.sequence,&pkt.colorInfo,&pkt.hardwareSurface,comparisonMode_!=0,{},0,false,{},pkt.doviEl,&pkt.doviP7);
                        }
                        if(rolledBack){
                            publishFrameGenerationCapabilities();
                            finishReset(diagnostics::ResetOutcome::RolledBack);
                            std::lock_guard lock(mutex_);if(desired_.revision==requested.revision)desiredNodeOrder_=previousOrder;desired_.rejectVideoRequest(requested,previous);snapshot_.desired=desired_;snapshot_.rejectedRevision=requested.revision;snapshot_.applying=desired_!=previous;snapshot_.status=L"参数执行失败，已整套回滚";transaction=false;
                        }else{if(!stop_)status(L"参数回滚失败，已停止",true);break;}
                    }else{
                        // Custom: a bare "failed; see the log" leaves the user with
                        // nothing to do. Name the likely cause and the action that
                        // actually recovers it, per backend.
                        std::wstring advice;
                        switch(failedComponent){
                        case FailedBackend::Infrastructure:
                            advice=L"。常见原因是硬件解码器分配内存失败（4K 片源居多）：关闭后重开播放器可恢复；"
                                   L"若反复出现，可在 设置→播放 把解码改成「软件」";
                            break;
                        case FailedBackend::VideoHdr:
                            advice=L"。RTX Video HDR 未能启动：可在设置里关闭该效果，或更新 NVIDIA 驱动";
                            break;
                        case FailedBackend::OpticalFlow:
                            advice=L"。光流后端不可用：可在设置里改用 AMD FidelityFX 或关闭相关效果";
                            break;
                        default:
                            advice=L"；详细原因见日志";
                            break;
                        }
                        status(std::wstring(backendFailureName(failedComponent))+L"执行失败"+advice,true);
                        break;
                    }
                }
                if(veyra::log::verboseFrameLogs())veyra::log::info("source-identity",std::format("source={} totalRead={} graphProcessed={} cached={} revision={} nvofStandalone={}",pkt.sequence,sourceFrames,frames+1,rereadCached,options.settings.revision,gd.enableNvofStandalone));
                if(areaMode){
                    if(historyReset)areaPackets.clear();
                    areaPackets.push_back(pkt);
                    areaPackets.back().hardwareSurface={};areaPackets.back().doviEl=nullptr;
                    if(!areaOut.batch.count){reset=false;advanceLive();continue;}   // still filling
                    // From here on it is about the picture that came out, not the one that went in.
                    out=std::move(areaOut);
                    while(areaPackets.size()>1&&areaPackets.front().sequence!=out.batch.identity.sourceFrameId)areaPackets.pop_front();
                    pkt=std::move(areaPackets.front());areaPackets.pop_front();
                    pts=out.ptsMs;
                }
                // Custom: hand this source frame's Dolby Vision level 1 to the
                // presenter, which will show this batch next. The value only
                // moves the highlight curve, and only when the follow switch is
                // on; an invalid value leaves the static curve untouched.
                presenter->setFrameDovi(pkt.dovi);
                presenter->sourceProcessed(out.batch.identity);
                if(out.fgReduced||previewFgMultiplier!=options.fgMultiplier){std::lock_guard lock(mutex_);snapshot_.previewFgMultiplier=out.fgReduced?2u:previewFgMultiplier;}
                reset=false;hasOutput=true;
                const auto processDone=Clock::now();
                if(physicalCapture&&veyra::log::verboseFrameLogs())veyra::log::info("capture-graph-sample",std::format("source={} epoch={} revision={} arrival={} start={} submitted={} slotWaitMs={:.6f}",pkt.sequence,out.batch.identity.epoch,out.batch.identity.settingsRevision,captureArrival,std::chrono::duration_cast<std::chrono::nanoseconds>(processStart.time_since_epoch()).count()/100,std::chrono::duration_cast<std::chrono::nanoseconds>(processDone.time_since_epoch()).count()/100,processSlotWaitMs));
                // The restored graph's first frame has empty temporal history.
                // It is the failed transaction's rollback warmup, not another
                // successful user reset that may overwrite the failure record.
                const bool restoredWarmup=rollbackWarmupPending&&
                    (pendingResetCause==pipeline::ResetReason::None||pendingResetCause==pipeline::ResetReason::Settings);
                rollbackWarmupPending=false;
                if(!resetRecord&&out.historyReset&&!previewOnlyReset&&!restoredWarmup){
                    resetStart=processStart;resetStageStart=processStart;
                    resetRecord=diagnostics::FrameFlowMetrics::ResetRecord{};resetRecord->sessionId=runSessionId;resetRecord->settingsRevision=out.batch.identity.settingsRevision;resetRecord->epoch=out.batch.identity.epoch;resetRecord->sourceFrameId=out.batch.identity.sourceFrameId;resetRecord->reason=static_cast<uint8_t>(diagnostics::resetCause(pkt.flags,pendingResetCause,out.detectedReset));
                    resetRecord->stageMs[size_t(diagnostics::ResetStage::Drain)]=0.0;resetRecord->stageMs[size_t(diagnostics::ResetStage::Destroy)]=0.0;resetRecord->stageMs[size_t(diagnostics::ResetStage::Create)]=0.0;
                    resetRecord->rebuilt=false;markResetStage(diagnostics::ResetStage::Warmup);
                    if(frameFlow)frameFlow->resetLifecycle(*resetRecord);
                }
                if(resetRecord&&resetRecord->epoch==0){
                    resetRecord->epoch=out.batch.identity.epoch;resetRecord->sourceFrameId=out.batch.identity.sourceFrameId;
                    markResetStage(diagnostics::ResetStage::Warmup);
                }
                pendingResetCause=pipeline::ResetReason::None;
                if(!frameFlow||metricsRevision!=options.settings.revision||metricsEpoch!=metricsWindowEpoch){
                    const bool settingsChanged=metricsRevision!=options.settings.revision;
                    metricsRevision=options.settings.revision;metricsEpoch=metricsWindowEpoch;statsStart=Clock::now();statsSourceBase=sourceFrames-uint64_t(!rereadCached);
                    slotWaitBase=processWaitBase;slotWaitMsBase=processWaitMsBase;submitBase=processSubmitBase;
                    captureAges.clear();scheduleWaits.clear();processTimes.clear();presentTimes.clear();decodeTimes.clear();gpuReadyTimes.clear();for(auto& window:gpuStageTimes)window.clear();lastGpuSampleEnd={};presentEntryDeviation.clear();presentReturnDeviation.clear();submissionTimes.clear();submitted=expired=0;
                    // Admission predictions and the XeSS gate must not carry
                    // samples across a settings revision (new backend/dimensions);
                    // soft preview-skip history breaks do NOT reopen them.
                    if(settingsChanged)xessSubmissions.reset(presenter->generation(),presenter->xessPresentedCount(),presenter->xessGeneratedCount());
                    playbackSpeedLastWall={};
                    if(liveScheduler){liveStats={};liveSubmissions.clear();liveAges.clear();liveWaits.clear();livePresent.clear();livePresentGpu.clear();liveReady.clear();}
                    if(settingsChanged||!completionRates)completionRates=std::make_shared<FrameCompletionRates>(host100ns());
                    frameFlow=std::shared_ptr<FrameFlowWindow>(new FrameFlowWindow(runSessionId,out.batch.identity,host100ns(),completionRates),[](FrameFlowWindow* window){logFrameFlow(window->snapshot(monotonic100ns()),"closed");delete window;});
                    if(resetRecord)frameFlow->resetLifecycle(*resetRecord);else if(lastResetRecord)frameFlow->resetLifecycle(*lastResetRecord);
                    frameFlow->update([&](auto& m){m.counters.settingsResets+=uint64_t(settingsChanged);});
                    captureFlowBase=captureFlowLast;
                    // The published totals belong to the window that counted them. A UI poll between
                    // this switch and the next publish must not pair the new window with the previous
                    // revision's counts ("disabled revision cannot retain prior generated-frame count").
                    {std::lock_guard lock(mutex_);rateSkippedBase=snapshot_.captureRateSkipped;activeFlow_=frameFlow;snapshot_.metrics.sourceFrames=snapshot_.metrics.validGenerated=snapshot_.metrics.submitted=snapshot_.metrics.expired=0;snapshot_.fgStepDownActive=false;}
                    veyra::log::info("metrics",std::format("reset session={} appliedRevision={} epoch={} sourceBase={}",runSessionId,metricsRevision,metricsEpoch,statsSourceBase));
                }
                // Published after the metrics window switch above: a snapshot that already reports
                // the new revision never carries the previous revision's totals. The publish of
                // this frame's metrics can be a while later.
                if(transaction||pendingSettingsAck){std::lock_guard lock(mutex_);snapshot_.applied=options.snapshot();snapshot_.applying=desired_!=snapshot_.applied;pendingSettingsAck=false;snapshot_.status=std::format(L"输入 {}×{} / 底图 {}×{} / NR {}×{} / 光流 {}×{} / FG与输出 {}×{} | {}",width,height,gd.workWidth,gd.workHeight,gd.nrWidth,gd.nrHeight,graph->flowWidth(),graph->flowHeight(),gd.workWidth,gd.workHeight,gd.nrBeforeSr?L"低延迟 · NR先行后超分":gd.nrWidth<gd.workWidth?L"实时内部处理并回填":L"原生NR（性能成本较高）");veyra::log::info("display-color",std::format("hdrInput={} hdrOutput={} forceSdrPreview={}",gd.hdrInput,gd.hdrOutput,options.settings.forceSdrPreview));veyra::log::info("settings",std::format("Applied revision={} sourcePtsMs={} fgBackend={} flowBackend={} multiplier={} (source kept open)",options.settings.revision,pts,frameGenerationBackendName(options.settings.frameGenerationBackend),opticalFlowBackendName(options.settings.opticalFlowBackend),options.snapshot().multiplier));}
                const double processMs=std::chrono::duration<double,std::milli>(processDone-processStart).count();
                frameFlow->advanceHistory(out.batch.identity);
                frameFlow->update([&](auto& m){m.counters.historyResets+=uint64_t(out.historyReset);m.counters.captureDropResets+=uint64_t(pipeline::hasFrameFlag(pkt.flags,pipeline::FrameFlagBits::Drop));});
                const auto lineage=lineageTracker.observe(out.batch,sourceArrival,pkt.arrivalHost100ns>0,rereadCached||isImage);
                if(lineage&&out.hasGenerated){
                    frameFlow->pairArrived(*lineage);
                    if(veyra::log::verboseFrameLogs())veyra::log::info("frame-lineage",std::format("batch={} epoch={} revision={} sourceA={} sourceB={} ptsA={} ptsB={} arrivalA={} arrivalB={} captureCallbacks={}",out.batch.batchId,out.batch.identity.epoch,out.batch.identity.settingsRevision,lineage->a.identity.sourceFrameId,lineage->b.identity.sourceFrameId,lineage->a.pts100ns,lineage->b.pts100ns,lineage->a.host100ns,lineage->b.host100ns,lineage->a.captureCallback&&lineage->b.captureCallback));
                }
                processTimes.add(processMs);
                if(privateTrace&&diagnostics::privateFrameTraceActive()){
                    diagnostics::FrameTraceEvent event{host100ns(decodeDone),runSessionId,out.batch.identity,
                        out.batch.batchId,0,out.batch.b100ns,diagnostics::TraceKind::Source,pkt.flags,unsigned(rereadCached),decodeMs};
                    event.stage=isImage?"Image":pipeline::sourceKindName(pkt.sourceKind);event.frameKind="real";
                    event.arrivalHost=pkt.arrivalHost100ns;event.decodedHost=pkt.decodedHost100ns;
                    event.processHost=host100ns(processStart);
                    if(lineage){event.sourceA=lineage->a.identity.sourceFrameId;event.sourceAHost=lineage->a.host100ns;}
                    diagnostics::recordPrivateFrame(event);
                    traceCpu("Decode",out.batch,event.host100ns,decodeMs);
                    traceCpu("SlotWait",out.batch,host100ns(processDone),processSlotWaitMs);
                }
                traceFrame(diagnostics::TraceKind::Submitted,out.batch.identity,out.batch.batchId,std::max(out.videoFenceValue,out.genFenceValue),out.batch.b100ns,out.fgSkippedBeforeEval,out.fgEvaluated,processMs);
                frameFlow->cpu(diagnostics::CpuStage::Decode,decodeMs,host100ns());
                if(isStream&&pkt.decodedHost100ns>0&&!rereadCached)frameFlow->cpu(diagnostics::CpuStage::DecodedQueue,std::max(0.0,double(std::chrono::duration_cast<std::chrono::nanoseconds>(decodeStart.time_since_epoch()).count()/100-pkt.decodedHost100ns)/10000),host100ns());
                frameFlow->update([&](auto& m){m.lastSubmit100ns=host100ns();});
                frameFlow->cpu(diagnostics::CpuStage::Submit,processMs,host100ns());
                frameFlow->cpu(diagnostics::CpuStage::SlotWait,processSlotWaitMs,host100ns());
                const bool smoothFallback2x=smoothPromoted3x&&out.fgReduced;
                const bool excusedCaptureSkip=isCapture&&capturePairSkipExcused&&!out.fgReduced&&!out.fgFastForBudget&&!out.fgMixedFallback;
                frameFlow->update([&](auto& m){m.latest.frame=out.batch.identity;m.latest.batchId=out.batch.batchId;m.latest.readyFence=std::max(out.videoFenceValue,out.genFenceValue);m.counters.sourceAccepted+=!rereadCached;++m.counters.realSubmitted;m.counters.previewSkippedBeforeGraph+=previewSkippedSinceSubmit;m.counters.fgCandidate+=out.fgCandidates;m.counters.fgEvaluated+=out.fgEvaluated;m.counters.fgSkippedForReset+=out.fgSkippedForReset;m.counters.fgSkippedBeforeEval+=out.fgSkippedBeforeEval;m.counters.fgReduced+=uint64_t(out.fgReduced);if(!smoothFallback2x&&((out.fgSkippedBeforeEval&&!excusedCaptureSkip)||out.fgBudgetSeed||out.fgFastForBudget))m.lastFgRejected100ns=host100ns();if(!out.hasGenerated)m.counters.fgWarmup+=out.fgEvaluated;});
                if(fgSmoothSession){
                    if(smoothPromoted3x){
                        if(out.fgEvaluated==2u)++fgSmoothPromoted3x;
                        else if(out.fgReduced||out.fgEvaluated==1u)++fgSmoothFallback2x;
                    }
                    const auto smoothNow=host100ns();
                    if(smoothNow>=nextFgSmoothLog){
                        nextFgSmoothLog=smoothNow+100000000;
                        veyra::log::info("fg-smooth",std::format("promoted3x={} fallback2x={} phaseOffsetMs={:.2f} safeCapMs={:.2f}",
                            fgSmoothPromoted3x,fgSmoothFallback2x,double(smoothPhaseOffset)/10000.0,double(schedulerSafeCap)/10000.0));
                    }
                }
                if(options.fg&&out.fgCandidates>0){
                    // Did the latest FG decision step down, switch to a faster/mixed VFG model,
                    // or skip for budget? Feeds the overload guard and the scheduling
                    // explanation. Actual output is recorded by the presenter below.
                    const auto stepNow=host100ns();
                    const bool skipped=!smoothFallback2x&&((out.fgSkippedBeforeEval>0&&!excusedCaptureSkip)||out.fgBudgetSeed);
                    const bool budgetStepped=!smoothFallback2x&&(skipped||out.fgFastForBudget||out.fgReduced);
                    const bool modelStepped=(!smoothFallback2x&&out.fgMixedFallback)||out.fgFast;
                    if(budgetStepped||modelStepped){
                        fgFullPairsStreak=0;
                        if(!fgStepSince100ns||(fgLastStep100ns>0&&stepNow-fgLastStep100ns>5000000)){
                            fgStepSince100ns=stepNow;
                            fgStepPairsInStreak=0;
                        }
                        ++fgStepPairsInStreak;
                        fgLastStep100ns=stepNow;
                        if(budgetStepped)fgLastBudgetStep100ns=stepNow;
                        // A reduced 3X/4X group also counts its dropped subframes as skipped.
                        fgStepEffective=out.fgReduced?2u:skipped?1u:std::max(2u,previewFgMultiplier);
                        fgStepMixed=out.fgMixedFallback&&!out.fgReduced;
                        fgStepFaster=(out.fgFastForBudget&&!fgStepMixed)||out.fgFast||(out.fgReduced&&out.fgFast);
                        fgStepAutoRegOnly=!budgetStepped&&out.fgFast;
                    }else if(out.fgEvaluated>0){
                        // Require 4 consecutive full-rate pairs before clearing step-down state
                        // so a single successful 3X/4X probe pair never causes UI flicker.
                        if(++fgFullPairsStreak>=4){
                            fgLastFull100ns=stepNow;fgStepSince100ns=0;fgStepPairsInStreak=0;
                            fgStepMixed=false;fgStepFaster=false;fgStepAutoRegOnly=false;
                        }
                    }
                }
                previewSkippedSinceSubmit=0;
                if(transaction||frames==0){
                    std::lock_guard lock(mutex_);snapshot_.captureHalfRate=halfRate;
                    veyra::log::info("capture-rate",std::format("revision={} requested60To30={} mode={} active={} transportFps={} originalPtsPreserved={}",options.settings.revision,halfRateRequested,halfRateMode,halfRate,isCapture?activeSource->info().averageFps:0,!captureClockCorrected));
                }
                const bool pairPacing=pairAnchoredLive&&options.fg;
                // A regular raw capture clock can absorb delivery jitter before
                // the real frame is presented. The job still uses the original
                // media PTS and the existing two-batch scheduler.
                const bool smoothCapture=cardTiming&&!options.fg&&!dedupActive&&!legacyLivePacing&&
                    !ultraLowLatency&&
                    !captureClockCorrected&&!pkt.pts.isUnknown()&&pkt.arrivalHost100ns>0&&
                    (!physicalCapture||(!nativeCapture&&!captureSource.compressedVideo()));
                if(!smoothCapture||historyReset||captureDropped)capturePacer.reset();
                const auto captureDue=smoothCapture&&!rereadCached?
                    capturePacer.deadline(samplePts100ns,captureArrival,halfRate?2*capturePeriod:capturePeriod):0;
                if(!rereadCached&&bool(captureDue)!=capturePacerActive){
                    capturePacerActive=bool(captureDue);
                    veyra::log::info("capture-pacing",std::format("active={} revision={} source={} jitterMs={:.3f} holdMs={:.3f}",
                        capturePacerActive,options.settings.revision,pkt.sequence,capturePacer.jitterMs(),
                        capturePacerActive?double(captureDue-captureArrival)/10000:0));
                }
                // File playback replay without a simulated card clock still
                // needs its continuous PTS anchor.
                const bool paceSourcePts=livePacesSourcePts(options.fg,cardTiming,isScreen);
                bool paceRephasedReal=false;
                bool pairFgHeld=false;
                if(captureDue){
                    liveTimeline.resetPair(out.batch.identity.epoch,out.batch.b100ns,captureDue,0);
                }else if(isCapture&&!rereadCached&&(isStream||pairPacing||!liveTimeline.anchored(out.batch.identity.epoch,paceSourcePts))){
                    const auto duration100ns=liveSourceInterval100ns(pkt.duration,activeSource->info().averageFps);
                    if(!liveTimeline.anchored(out.batch.identity.epoch,paceSourcePts)||(pairPacing&&frames==0))veyra::log::info("capture-timeline",std::format("interval100ns={} packetDurationKnown={} packetDurationPositive={} nominalFps={} FG={} pacing={}",duration100ns,!pkt.duration.isUnknown(),pkt.duration.num>0,activeSource->info().averageFps,options.fg,pairPacing?(isRemote?"decoded-pair":"capture-pair"):paceSourcePts?"source-pts":"capture-ready"));
                    if(pairPacing||isStream){
                        // LiveFgRejectionHold: after a second of FG rejections the real frame goes
                        // out when ready. Admission above still used the FG phase.
                        bool fgHeld=false;
                        if(marginPair&&capturePairDecision){
                            const bool wasHeld=fgRejectionHold.held();
                            // A measuring probe while held is no admission (its dry run did not fit).
                            const bool admittedPair=(*capturePairDecision!=pipeline::EnhanceGraph::FgDecision::Skip&&
                                *capturePairDecision!=pipeline::EnhanceGraph::FgDecision::Seed&&!capturePairHeldProbe)||capturePairDryFeasible;
                            fgHeld=fgRejectionHold.observe(host100ns(),admittedPair,ultraLowLatency,capturePairShort);
                            fgHeldPairs+=fgHeld;fgHeldProbes+=fgHeld&&admittedPair;
                            if(wasHeld!=fgRejectionHold.held()){
                                // Entering hold already shows real frames immediately without the FG phase;
                                // reset pairLatency so a frozen too-low pre-hold phase can never lock FG at 1X (#481).
                                if(fgRejectionHold.held())pairLatency.reset();
                                veyra::log::info("live-fg-hold",std::format("revision={} held={} source={} heldPairs={} heldProbes={} (FG rejected for {:.0f} s: real frames shown when ready instead of on the FG phase; pairs admitted while held expire their generated frames; {} admitted pairs in a row resume)",
                                    options.settings.revision,fgRejectionHold.held(),out.batch.identity.sourceFrameId,fgHeldPairs,fgHeldProbes,double(LiveFgRejectionHold::kHold100ns)/1e7,LiveFgRejectionHold::kResumePairs));
                            }
                        }
                        pairFgHeld=fgHeld;
                        // Keep the smoother learning while held.
                        const auto smoothedAnchor=presentAnchorFor(out.batch.b100ns);
                        // Smooth VBlank safe-window phase nudge under fixed-refresh VSync:
                        // slews +/-0.2 ms/frame (max +2.2 ms) when B's deadline sits inside
                        // the 1.8 ms latch danger zone before VBlank, preventing periodic drops.
                        if(!fgHeld&&options.fg&&!presentSinkFrameGeneration(options.settings.frameGenerationBackend)&&
                           presentationEffective.display==DisplaySync::Vsync&&!presenter->vrrSync()&&smoothLatency){
                            const auto grid=presenter->refreshGrid();
                            const auto nowVb=host100ns();
                            if(grid.period100ns>40000&&grid.lastVblank100ns>0&&nowVb-grid.lastVblank100ns<10000000){
                                const double bDue=double(smoothedAnchor+pairDelay);
                                const double period=grid.period100ns;
                                const double phaseInRefresh=std::fmod(std::fmod(bDue-double(grid.lastVblank100ns),period)+period,period);
                                const double distToLatch=period-phaseInRefresh-grid.latch100ns;
                                if(distToLatch>=0.0&&distToLatch<18000.0)vblankNudge100ns=std::min<int64_t>(22000,vblankNudge100ns+2000);
                                else if(distToLatch>35000.0||distToLatch<-10000.0)vblankNudge100ns=std::max<int64_t>(0,vblankNudge100ns-2000);
                            }else vblankNudge100ns=std::max<int64_t>(0,vblankNudge100ns-2000);
                        }else vblankNudge100ns=0;
                        const auto presentAnchor=fgHeld?liveInputReady:(smoothedAnchor+vblankNudge100ns);
                        liveGeneratedGrace=liveGeneratedGrace100ns(liveInputReady,presentAnchor);
                        liveTimeline.resetPair(out.batch.identity.epoch,out.batch.b100ns,presentAnchor,options.fg&&!fgHeld?pairDelay:0,paceSourcePts);
                        paceRephasedReal=!fgHeld&&precedingHalfRatePair&&precedingHalfRatePair->anchored(out.batch.identity.epoch)&&
                            (capturePairDecision==pipeline::EnhanceGraph::FgDecision::Skip||capturePairDecision==pipeline::EnhanceGraph::FgDecision::Seed)&&out.batch.count==1;
                        const bool smoothedCapacity=smoothTransportAnchor||smoothContentAnchor;
                        if(smoothedCapacity&&host100ns()>=nextLiveAnchorLog){
                            nextLiveAnchorLog=host100ns()+10000000;
                            veyra::log::info("live-anchor",std::format("revision={} contentClock={} callbackJitterMs={:.3f} clockDriftPpm={:.0f} snaps={} callbackMinusAnchorMs={:.3f} phaseMs={:.3f} deadlineExtraMs={:.3f} fgPhaseAllowanceMs={:.3f} contentLagReserveMs={:.3f} fgHeld={} capacityWaitMs={:.2f} (presentation anchor: source or deduplicated content PTS on the tracked capture clock; fgHeld: real frame shown when ready, phase unused; capacity wait applies under explicit VSync)",options.settings.revision,smoothContentAnchor,liveArrival.jitterMs(),liveArrival.driftPpm(smoothContentAnchor?transportInterval:nominalPhaseInterval),liveArrival.snaps(),double(liveInputReady-presentAnchor)/10000,double(pairDelay)/10000,double(pairExtra)/10000,double(fgPhaseAllowance)/10000,double(reserve)/10000,fgHeld,liveSmoothedCapacityWaitMs(double(nominalPhaseInterval)/10000/std::max(1u,previewFgMultiplier),fixedCapacityWait?0:liveArrival.jitterMs())));
                        }
                    }
                    else if(!liveTimeline.anchored(out.batch.identity.epoch,paceSourcePts))liveTimeline.reset(out.batch.identity.epoch,out.batch.b100ns,liveInputReady,options.fg?duration100ns:0,paceSourcePts);
                }
                if(!isImage&&!isCapture&&frames==0){anchor=Clock::now();anchorMs=lastAudioClockMs=pts;}
                double frameWaitMs=0,framePresentMs=0;
                double gpuWaitMs=0;
                if(liveScheduler){
                    auto timeline=liveTimeline;
                    if(paceRephasedReal){
                        const auto oldDue=timeline.deadline(out.batch.b100ns);
                        const auto previousDue=precedingHalfRatePair->deadline(out.batch.a100ns);
                        const auto due=fixedHalfRateRephaseDeadline(oldDue,previousDue,capturePeriod);
                        if(due!=oldDue){
                            timeline.resetPair(out.batch.identity.epoch,out.batch.b100ns,due,0);
                            veyra::log::info("capture-rate",std::format("source={} realDeadlineShiftMs={:.3f} originalSpacingMs={:.3f} pacedSpacingMs={:.3f}",
                                pkt.sequence,double(due-oldDue)/10000,double(oldDue-previousDue)/10000,double(due-previousDue)/10000));
                        }
                    }
                    auto watch=std::make_shared<CompletionWatch>();watch->output=out;watch->flow=frameFlow;watch->processStart=processStart;watch->real=!rereadCached;
                    watch->submittedAt=Clock::now();
                    const double effectiveQueuedGpuMs=isCapture?captureQueuedGpuMs:queuedGpuMs;
                    watch->predictedGpuStart100ns=std::chrono::duration_cast<std::chrono::nanoseconds>(processStart.time_since_epoch()).count()/100+int64_t(effectiveQueuedGpuMs*10000);
                    watch->captureArrival=captureArrival;watch->presentationGeneration=jobGeneration;
                    // Learn enough phase for early content-clock deadlines on late capture slots.
                    // Never feed stretched hitch pairs into steady-state pairLatency (#401).
                    watch->phaseAnchor=precedingHalfRatePair?0:smoothContentAnchor?presentAnchorFor(out.batch.b100ns):captureArrival;
                    watch->nominalInterval=nominalPhaseInterval;
                    watch->stretchedPair=stretchedPair;
                    watch->smoothPromoted3x=smoothPromoted3x;
                    watch->fgSkipExcused=capturePairSkipExcused;
                    // Readiness is already late by contentLag on the beat itself.
                    // Train for that late pair even when the current B arrived on time.
                    watch->phaseReserve=std::max<int64_t>(0,reserve-contentLag);
                    watch->reflexFrame=currentReflexFrame;
                    pendingCompletions.push_back(watch);
                    if((isCapture||(fileReadyEvent&&fileGpuHeadroom))&&gpuReadyEvent.handle)for(unsigned i=0;i<out.batch.count;++i){
                        const auto& lease=out.batch.frames[i].lease;
                        if(lease&&lease->readyFenceObject&&lease->readyFence)lease->readyFenceObject->SetEventOnCompletion(lease->readyFence,gpuReadyEvent.handle);
                    }
                    struct LiveStepState {
                        unsigned next=0,handled=0,remaining=0;bool readyReported=false,readyWarned=false;
                        // A frame this step found still in the GPU: its readiness is then seen
                        // when the fence completes (the loop waits on it), not when we look.
                        std::array<bool,pipeline::FrameBatch::Capacity> seenUnfinished{};
                        Clock::time_point readyStart=Clock::now();std::optional<Clock::time_point> deadlineStart,capacityStart,realCapacityStart;
                        Clock::time_point nextRealCapacityProbe{};
                        double capacityWaitMs=0;
                        double readyMs=0,waitMs=0,presentMs=0,ageMs=0;uint64_t count=0,dropped=0;
                        diagnostics::GpuSample blit;
                        unsigned prepared=0;   // P1: index+1 of the frame whose blit was tried ahead
                        unsigned sliceHoldFor=0,sliceHolds=0; // CudaSliceGuard holds of frame index+1
                    };
                    auto step=std::make_shared<LiveStepState>();
                    watch->jobStart=step->readyStart;
                    const bool submitThenPresent=(isCapture&&presenter->xessActive()&&!xessPresentAfterReady)||
                        (isCapture&&!options.fg&&presenter->independentQueue()&&!capturePresentAfterReady);
                    for(unsigned i=0;i<out.batch.count;++i)if(out.batch.frames[i].kind!=pipeline::FrameKind::Generated||out.batch.frames[i].validity==pipeline::GenerationValidity::Valid)++step->remaining;
                    const double sourceIntervalMs=double(sourceInterval)/10000;
                    overloadGuardIntervalMs=isCapture?sourceIntervalMs:sourceIntervalMs/std::max(0.01,double(playbackRate));
                    const double loadRatioNow=(isCapture&&nominalPhaseInterval>0)?
                        fgBudget.predicted(host100ns(),false).value_or(0.0)/(double(nominalPhaseInterval)/10000.0):0.0;
                    const auto baselineReady=pkt.decodedHost100ns>0?pkt.decodedHost100ns:captureArrival;
                    const bool delayEnhanced=options.nr||options.sr||options.fg;
                    // Captures are explicit on purpose (sweep 2026-09-22 B1): this step runs
                    // from the scheduler queue for up to two source frames, so every
                    // by-reference capture below must outlive the scheduler. The guard
                    // that destroys the scheduler is declared immediately before the run
                    // loop, so all of these are declared above it. Adding a reference to a
                    // local declared after that guard is now a compile error instead of a
                    // silent dangling reference.
                    if(!liveScheduler->push([this,&anchor,&anchorMs,&captureSource,&xessSubmissions,&lastFilePresentLateness,&lastFilePresentedMs,&liveSubmissions,&presentationCompletedReal,
#ifdef VEYRA_ENABLE_REMOTEPLAY
                        &remote,
#endif
#ifdef VEYRA_ENABLE_MOONLIGHT
                        &moon,
#endif
#ifdef VEYRA_ENABLE_XBOX
                        &xb,
#endif
                        appFg=options.fg&&!presentSinkFrameGeneration(options.settings.frameGenerationBackend),
                        areaStep100ns=areaMode?int64_t(1e7*graph->areaEvery()/gd.fgAreaRate().outputFps()):0,
                        vfgQuality=options.settings.frameGenerationBackend==FrameGenerationBackend::Vfg?int(options.settings.vfgQuality):-1,
                        areaLong100ns=areaMode?int64_t(2.5e7/gd.fgAreaSourceFps):0,
                        &areaOnScreenMs,&areaResumedAt,&seekDecoded,&seekStarted,&seekDemuxDone,&audio,&audioPipe,&audioStarted,&cadence,&ctx,&fileAudioAlignPending,&fileAwaitingVideo,&fileInputEnded,&generatedDropCap,&generatedDropCapacity,&generatedDropDeadline,&playbackRate,&frameFlow,&graph,&host100ns,&isCapture,&isImage,isLiveStream,&liveArrival,&livePresent,&liveScheduler,&nextFgDeadlineLog,&nowMs,&options,&pauseReached,&pendingCompletions,&physicalCapture,&processingGraph,&presentEntryDeviation,&presentReturnDeviation,&presentationEffective,&presentationGeneration,&presentationPaced,&liveDisplayCapacityStalled,&liveDisplayHistoryResetPending,cardCapacityRecovery,liveDisplayCapacityTimeout,&presentationSkippedGenerated,&presenter,&ring,&runSessionId,&seekPreviewPending,&observeFrameReady,&traceSubframe,&traceCpu,&captureStarting,&rawFirstPresent,&lastRawPresent,&firstEnhancedRevision,&retiredCapturePreview,&capturePreviewWindow,&rawSurfaceRevealed,privateTrace,traceSubframes,watch,step,timeline,captureArrival,sourceArrivalHost=pkt.arrivalHost100ns,baselineReady,delayEnhanced,activeSeekId,lineage,jobGeneration,rereadCached,recoveredDisplay,sourceIntervalMs,fileGpuHeadroom,submitThenPresent,generatedGrace=liveGeneratedGrace,smoothedCapacity=smoothTransportAnchor||smoothContentAnchor,halfRate,dedupActive,pairFgHeld,loadRatioNow,ultraLowLatency,smoothLatency,legacyLateGenerated,captureClockCorrected,hasDriverPts,driverPts100ns,flow=frameFlow,&deadlineMargin,learnDeadlineMargin=marginPair&&!precedingHalfRatePair,pairExtra,vrrFrameInterval=nominalPhaseInterval/std::max(1u,previewFgMultiplier),&displayLock,&displayLockAllowance,&displayLockStats,&displayLockActive,&nextDisplayLockLog,&setDisplayLockActive,&resetDisplayLock,sliceGuard,&sliceHoldCount,&slicePrepareSkips,&nextSliceLog](int64_t now)->LiveGpuScheduler::Step{

                        using State=LiveGpuScheduler::State;auto& batch=watch->output;auto& s=*step;
                        // It waited in the queue during a pause: that was no waiting for its time.
                        if(s.deadlineStart&&*s.deadlineStart<areaResumedAt){s.deadlineStart.reset();s.capacityStart.reset();s.realCapacityStart.reset();}
                        // The graph may have started this capture frame before an older batch
                        // timed out at a presentation checkpoint. Keep its GPU completion watch.
                        if(liveDisplayCapacityStalled)return {State::DiscardQueued};
                        // P1 (deep-perf 2026-11-30): a frame that is GPU-ready and only waits for its
                        // deadline gets its present blit now, once; at the deadline present() then only
                        // flips (VideoPresenter::prepareAhead lists what is excluded). Only mark
                        // prepared when prepareAhead() actually succeeds so VSync capacity waits retry.
                        // HAGS CUDA slice guard (CudaSliceGuard.h): a graphics packet that reaches the
                        // GPU ~2 ms into a native VFG CUDA run can wait for the whole VFG batch.
                        auto prepareAhead=[&](const pipeline::BatchFrame& item,bool generated){
                            if((!isCapture&&!fileGpuHeadroom)||s.prepared==s.next+1||!item.lease)return false;
                            // Its blit would land in the slice window: leave it to a later step or the present.
                            if(sliceGuard.holdUntil(graph->vfgCudaRunStartHost100ns(),host100ns())>0){++slicePrepareSkips;return false;}
                            presenter->reflexFrame(watch->reflexFrame);
                            presenter->observeHdrCoverage(hdrCoverageObserved_.load());
                            if(presenter->prepareAhead(ctx,ring,*graph,item.lease->slot,generated,item.lease->referencesValid,comparisonMode_,comparisonBase_,comparisonSplit_,item.identity,previewView(),item.pts100ns)){
                                s.prepared=s.next+1;
                                return true;
                            }
                            return false;
                        };
                        auto updatePending=[&](LiveStepState*){
                            unsigned left=0;for(unsigned i=s.next;i<batch.batch.count;++i)if(batch.batch.frames[i].kind!=pipeline::FrameKind::Generated||batch.batch.frames[i].validity==pipeline::GenerationValidity::Valid)++left;
                            flow->update([&](auto& m){if(left>s.remaining)m.pendingOutputFrames+=left-s.remaining;else m.pendingOutputFrames-=std::min(m.pendingOutputFrames,s.remaining-left);});s.remaining=left;
                        };std::unique_ptr<LiveStepState,decltype(updatePending)> pendingUpdate(&s,updatePending);
                        if(watch->ready&&!s.readyReported){
                            s.readyMs=std::max(0.0,std::chrono::duration<double,std::milli>(watch->readyObserved-s.readyStart).count());
                            s.readyReported=true;flow->cpu(diagnostics::CpuStage::ReadyWait,s.readyMs,host100ns());
                            if(privateTrace)traceCpu("ReadyWait",batch.batch,host100ns(watch->readyObserved),s.readyMs);
                        }
                        if(!isCapture&&fileAwaitingVideo&&!seekPreviewPending&&!fileInputEnded&&
                           (liveScheduler->occupancy()<2||(!pendingCompletions.empty()&&(!areaStep100ns||liveScheduler->occupancy()<kAreaFew))))return {State::Pending,now+2000};
                        if(!isCapture&&audioStarted&&fileAudioAlignPending){
                            if(audioPipe.endpointRecovering())return {State::Pending,now+10000};
                            const double ptsMs=double(batch.batch.b100ns)/10000,media=audio.mediaTimeMs();
                            const double lagMs=std::isfinite(media)?(ptsMs-media):0.0;
                            if(std::isfinite(media)&&lagMs>1.0){
                                const bool primingOffset=(media<0.0&&ptsMs<=50.0&&lagMs<=120.0);
                                const bool networkAudio=audioPipe.networkTarget()||audioPipe.sharedSession();
                                if(primingOffset||(networkAudio&&lagMs<=80.0)){
                                    // Micro offset (e.g. Opus -7ms / AAC priming or tiny container skew):
                                    // never issue a remote HTTP seek; let the audio clock glide naturally into video PTS.
                                    veyra::log::info("audio",std::format(
                                        "initial align skipped micro offset mediaMs={:.1f} videoPtsMs={:.1f} lagMs={:.1f}",
                                        media,ptsMs,lagMs));
                                }else if(networkAudio&&lagMs<=150.0){
                                    // Moderate network offset (80..150ms): align in memory if buffered; never issue a slow remote HTTP seek.
                                    if(!audioPipe.discardUntil(ptsMs)){
                                        veyra::log::info("audio",std::format(
                                            "initial align deferred minor network lag mediaMs={:.1f} videoPtsMs={:.1f} lagMs={:.1f}",
                                            media,ptsMs,lagMs));
                                    }
                                }else if(!std::isfinite(audioPipe.requestSeek(ptsMs))){
                                    return {State::Failed};
                                }
                            }
                            fileAudioAlignPending=false;
                        }
                        while(s.next<batch.batch.count){auto& item=batch.batch.frames[s.next];const bool generated=item.kind==pipeline::FrameKind::Generated;
                            const bool halt=pauseReached()&&!seekPreviewPending;
                            if(stop_||(halt&&!areaStep100ns)||seekSeconds_>=0)return {State::Complete};
                            if(halt)return {State::Pending};      // goes on after the pause
                            const double itemPtsMs=double(item.pts100ns)/10000;
                            const auto decisionTime=host100ns();
                            // Smart VFG expiry guard: under 80-90% load or hitch pairs, do NOT
                            // discard a generated frame just because it passed itemDeadline + 10ms
                            // if the NEXT frame in the same batch is still > 2.5 ms away (unless
                            // fgHeld is intentionally expiring held probe frames).
                            bool generationExpired=false;
                            if(generated){
                                if(isCapture){
                                    if(timeline.paced()&&!pairFgHeld){
                                        const auto itemDeadline=timeline.deadline(item.pts100ns);
                                        const auto nextDeadline=(s.next+1<batch.batch.count)?
                                            timeline.deadline(batch.batch.frames[s.next+1].pts100ns):
                                            timeline.deadline(batch.batch.b100ns);
                                        // B8 (2.2.3 plan): beyond its grace a late generated frame is shown only
                                        // while it keeps 40% of its slot (at least 2.5 ms) before the next frame,
                                        // and, under fixed-refresh VSync, only if it reaches a refresh of its own.
                                        // Never stricter than the grace itself: admission lets a group finish up
                                        // to that grace after its deadline, and a tighter expiry (round-2 review)
                                        // expired on-time frames above ~240 fps output and every frame of
                                        // admitted pairs near budget.
                                        const auto slot=std::max<int64_t>(0,nextDeadline-itemDeadline);
                                        const auto effectiveExpiry=legacyLateGenerated?std::max(itemDeadline+generatedGrace,nextDeadline-25000):
                                            std::max(itemDeadline+generatedGrace,nextDeadline-std::max<int64_t>(25000,slot*2/5));
                                        generationExpired=decisionTime>effectiveExpiry;
                                        if(!generationExpired&&!legacyLateGenerated&&decisionTime>itemDeadline+generatedGrace&&
                                           presentationEffective.display==DisplaySync::Vsync&&!presenter->vrrSync()){
                                            const auto grid=presenter->refreshGrid();
                                            if(grid.period100ns>0&&decisionTime-grid.lastVblank100ns<10000000)
                                                generationExpired=liveFramesShareRefresh(decisionTime,nextDeadline,grid.lastVblank100ns,grid.period100ns,grid.latch100ns);
                                        }
                                    }else{
                                        generationExpired=timeline.expired(item.pts100ns,decisionTime,generatedGrace);
                                    }
                                }else{
                                    generationExpired=!fileAwaitingVideo&&previewGeneratedExpired(nowMs(),itemPtsMs);
                                }
                            }
                            // XeSS shares the producer queue; native no-FG capture has an explicit GPU-side fence wait.
                            const bool early=submitThenPresent&&!generated&&!watch->ready;
                            observeFrameReady(*watch,s.next);
                            // Reserve the recovery allowance for the first fresh real frame.
                            const auto readiness=previewFrameReadiness(item,recoveredDisplay||comparisonMode_!=0||!generatedPresentationCurrent(jobGeneration,presentationGeneration.load()),generationExpired,[&]{return early||graph->resolveFrame(batch,s.next);});
                            if(early&&readiness==PreviewFrameReadiness::Ready&&!s.readyReported){watch->presentedBeforeReady=true;s.readyReported=true;}
                            if((traceSubframes||privateTrace)&&generated&&
                               (readiness==PreviewFrameReadiness::Expired||readiness==PreviewFrameReadiness::Suppressed)){
                                const auto reason=readiness==PreviewFrameReadiness::Expired?"Deadline":"Suppressed";
                                traceSubframe(diagnostics::TraceKind::Discarded,batch.batch,item,decisionTime,unsigned(readiness),
                                    isCapture?double(decisionTime-timeline.deadline(item.pts100ns))/10000:nowMs()-itemPtsMs,reason,true);
                            }
                            if(readiness==PreviewFrameReadiness::Pending){
                                const double pendingMs=elapsedMs(s.readyStart);
                                if(pendingMs>1200&&!s.readyWarned){
                                    s.readyWarned=true;
                                    veyra::log::warn("capture-present",std::format("GPU frame ready slow wait={:.0f}ms source={} subframe={} (deferring timeout to preview completion recovery)",pendingMs,item.identity.sourceFrameId,item.subframe));
                                }
                                uint32_t removedReason=0;
                                if(!ctx.checkDeviceAlive(removedReason)){
                                    ctx.reportDeviceFailure("GPU-frame-ready-device-lost",item.lease?item.lease->readyFence:0);
                                    veyra::log::error("capture-present",std::format("GPU device removed while waiting for frame ready reason=0x{:X} nr={} nrRuntime={} source={} epoch={} revision={} subframe={} dimensions={}x{} nrDimensions={}x{} flowBackend={}",
                                        removedReason,graph->nrEnabled(),nrRuntimeName(options.settings.nrRuntime),item.identity.sourceFrameId,item.identity.epoch,item.identity.settingsRevision,item.subframe,graph->workWidth(),graph->workHeight(),graph->nrWidth(),graph->nrHeight(),opticalFlowBackendName(options.settings.opticalFlowBackend)));
                                    return {State::Failed};
                                }
                                s.seenUnfinished[s.next]=true;
                                return {State::Pending,host100ns()+2000};
                            }
                            if(readiness==PreviewFrameReadiness::Invalid){
                                if(privateTrace)traceSubframe(diagnostics::TraceKind::Discarded,batch.batch,item,decisionTime,unsigned(readiness),0,"Invalid",false);
                                ++s.handled;++s.next;s.deadlineStart.reset();s.realCapacityStart.reset();continue;
                            }
                            if(readiness==PreviewFrameReadiness::Suppressed){++presentationSkippedGenerated;++s.next;s.deadlineStart.reset();s.realCapacityStart.reset();continue;}
                            if(isCapture&&readiness==PreviewFrameReadiness::Ready&&!s.readyReported){
                                s.readyMs=elapsedMs(s.readyStart);s.readyReported=true;flow->cpu(diagnostics::CpuStage::ReadyWait,s.readyMs,host100ns());
                                if(privateTrace)traceCpu("ReadyWait",batch.batch,decisionTime,s.readyMs);
                            }
                            if(generated&&isCapture&&decisionTime>=nextFgDeadlineLog){
                                nextFgDeadlineLog=decisionTime+10000000;
                                const auto ready=watch->frameReadyObserved[s.next];
                                veyra::log::info("fg-deadline",std::format("revision={} batch={} subframe={} expired={} readyObservedLateMs={:.3f} decisionLateMs={:.3f} observedReadyToDecisionMs={:.3f} batchReady={} (CPU fence observations, not scanout; -1 means readiness unknown)",item.identity.settingsRevision,batch.batch.batchId,item.subframe,generationExpired,ready?double(ready-timeline.deadline(item.pts100ns))/10000:-1,double(decisionTime-timeline.deadline(item.pts100ns))/10000,ready?double(decisionTime-ready)/10000:-1,watch->ready.load()));
                                veyra::log::info("fg-drops",std::format("revision={} deadline={} capacity={} cap={} graceMs={:.1f} (session totals of frames dropped before Present, by reason)",item.identity.settingsRevision,generatedDropDeadline,generatedDropCapacity,generatedDropCap,double(generatedGrace)/10000));
                            }
                            if(readiness==PreviewFrameReadiness::Expired){++generatedDropDeadline;++s.dropped;++s.handled;++s.next;s.deadlineStart.reset();s.capacityStart.reset();continue;}
                            if(!s.deadlineStart)s.deadlineStart=Clock::now();
                            // File presents wake on the high-resolution timer with the 0.2 ms
                            // spin tail once due within 1 ms, as capture presents do. Measured
                            // 2026-11-30: the median entry deviation halves (0.27 -> 0.13 ms), but
                            // the 0-0.5 ms spread stays: the media clock (WASAPI position) itself
                            // advances in steps of about that size (docs/PERF_DEEP_2026-11-30.md).
                            static const bool filePreciseEnabled=GetEnvironmentVariableW(L"VEYRA_TEST_FILE_PRESENT_COARSE",nullptr,0)==0;
                            const bool filePreciseWake=filePreciseEnabled&&fileGpuHeadroom;
                            // A file pair's frames between A and B are spaced by that pair's own
                            // span, not by B's duration (B→C): a long sample after B must not push
                            // the A→B frames late (variable frame rate recordings, 2026-11-30).
                            static const bool legacyFileCadence=GetEnvironmentVariableW(L"VEYRA_TEST_FILE_CADENCE_PACKET",nullptr,0)!=0;
                            const auto& pairFrames=batch.batch;
                            const int64_t fileSpan100ns=!legacyFileCadence&&pairFrames.a100ns>=0&&pairFrames.b100ns>pairFrames.a100ns&&
                                pairFrames.b100ns-pairFrames.a100ns<10000000?pairFrames.b100ns-pairFrames.a100ns:int64_t(sourceIntervalMs*10000);
                            // The time between two pictures of this batch. The outputs of area frame
                            // generation lie on their own even grid, not evenly in every batch.
                            const auto fileInterval=[&]{
                                const auto even=int64_t(double(fileSpan100ns)/playbackRate)/std::max(1u,batch.batch.count);
                                return std::max<int64_t>(1,areaStep100ns?std::min(even,int64_t(double(areaStep100ns)/playbackRate)):even);
                            };
                            // Fixed-refresh display-locked pacing (DisplayLockedPacing.h):
                            // PERMANENT INVARIANT (AGENTS.md — 60/120 Hz fixed-refresh frame pacing & 1% low):
                            // Strict scope enforced by DisplayLockedPacing::eligible(): live FG streams in
                            // Automatic sync without VRR, custom cap, provider-owned presentation, held FG
                            // fallback, or single-frame skip. Preserve prepareAhead(item, generated) before
                            // release so flips complete in kPreparedFlip100ns instead of inline blit latency.
                            std::optional<DisplayLockedPacing::Decision> lockDecision;
                            int64_t graphReserve=0;
                            DisplayLockedPacing::Grid lockGrid;
                            bool lockVirtual=false;
                            bool lockEligible=false;
                            if(appFg&&isLiveStream&&timeline.paced()&&!pairFgHeld&&!displayLockDisabled&&item.lease&&
                               batch.batch.count>1&&presentationEffective.display==DisplaySync::Automatic&&
                               presentationEffective.outputRate!=OutputRateMode::Custom&&
                               !presenter->providerOwnedPresentation()&&!presenter->vrrSync()){
                                const auto lockNow=host100ns();
                                const auto grid=presenter->refreshGrid();
                                const auto vrr=presenter->displayVrr();
                                const int64_t rawPairSpan=(batch.batch.a100ns>=0&&batch.batch.b100ns>batch.batch.a100ns&&
                                    batch.batch.b100ns-batch.batch.a100ns<10000000)?(batch.batch.b100ns-batch.batch.a100ns):0;
                                const bool smooth3xBatch=watch->smoothPromoted3x&&batch.batch.count==3u&&rawPairSpan>0;
                                const double lockSourceIntervalMs=smooth3xBatch?(double(rawPairSpan)/10000.0):sourceIntervalMs;
                                const unsigned lockCadenceBatchCount=smooth3xBatch?2u:batch.batch.count;
                                DisplayLockedPacing::EligibilityInput lockIn;
                                lockIn.appFg=appFg;
                                lockIn.liveStream=isLiveStream;
                                lockIn.timelinePaced=timeline.paced();
                                lockIn.pairFgHeld=pairFgHeld;
                                lockIn.disabled=displayLockDisabled;
                                lockIn.hasLease=bool(item.lease);
                                lockIn.batchCount=batch.batch.count;
                                lockIn.automaticSync=(presentationEffective.display==DisplaySync::Automatic);
                                lockIn.customOutputRate=(presentationEffective.outputRate==OutputRateMode::Custom);
                                lockIn.providerOwnedPresentation=presenter->providerOwnedPresentation();
                                lockIn.vrrSync=presenter->vrrSync();
                                lockIn.driverVrr=!grid.virtualGrid&&(vrr.enabled||vrr.inVrrMode);
                                lockIn.virtualGrid=grid.virtualGrid;
                                lockIn.gridMeasured=grid.measured;
                                lockIn.now100ns=lockNow;
                                lockIn.lastVblank100ns=grid.lastVblank100ns;
                                lockIn.period100ns=grid.period100ns;
                                lockIn.nominalPeriod100ns=grid.nominalPeriod100ns;
                                lockIn.latch100ns=grid.latch100ns;
                                lockIn.sourceIntervalMs=lockSourceIntervalMs;
                                if(DisplayLockedPacing::eligible(lockIn)){
                                    lockEligible=true;
                                    lockVirtual=grid.virtualGrid;
                                    lockGrid={grid.lastVblank100ns,grid.period100ns,grid.latch100ns};
                                    if(displayLockStats.epoch!=item.identity.epoch||displayLockStats.revision!=item.identity.settingsRevision||
                                       displayLockStats.batchCount!=lockCadenceBatchCount){
                                        displayLock.reset();displayLockAllowance.reset();
                                        displayLockStats.epoch=item.identity.epoch;
                                        displayLockStats.revision=item.identity.settingsRevision;
                                        displayLockStats.batchCount=lockCadenceBatchCount;
                                    }
                                    setDisplayLockActive(true);
                                    const auto deadline=timeline.deadline(item.pts100ns);
                                    int64_t lockNextDeadline=0;
                                    if(generated){
                                        lockNextDeadline=timeline.deadline(batch.batch.b100ns);
                                        for(unsigned j=s.next+1;j<batch.batch.count;++j){
                                            const auto& nextItem=batch.batch.frames[j];
                                            if(nextItem.kind!=pipeline::FrameKind::Generated||nextItem.validity==pipeline::GenerationValidity::Valid){
                                                lockNextDeadline=timeline.deadline(nextItem.pts100ns);
                                                break;
                                            }
                                        }
                                    }
                                    const double nominalSlotStep=lockSourceIntervalMs*10000.0/
                                        (double(batch.batch.count)*lockGrid.period);
                                    const bool confirmPhysical60=!lockVirtual&&
                                        std::abs(grid.nominalPeriod100ns-1e7/60.0)<=1e7/60.0*.02&&
                                        std::abs(nominalSlotStep-1.0)<DisplayLockedPacing::kIntegerRatioTolerance;
                                    if(confirmPhysical60&&displayLock.awaitingScanoutConfirmation()){
                                        const auto shown=presenter->confirmedOrderedPresentVblank();
                                        if(displayLock.confirmPreviousVblank(shown,lockGrid)&&privateTrace)
                                            log::info("display-lock-confirmed",std::format("nextSource={} shownVblank={}",
                                                item.identity.sourceFrameId,shown));
                                    }
                                    // On one-output-per-refresh DirectML capture, use more
                                    // of the assigned slot for the flip, so the next original's
                                    // blit can enter the queue before a new pair's NR and VFG.
                                    const bool denseDmlCapture=isCapture&&ctx.adapter().isNvidia&&
                                        graph->hdrOutput()&&graph->amdVfgActive()&&batch.batch.count>=3&&
                                        std::abs(nominalSlotStep-1.0)<DisplayLockedPacing::kIntegerRatioTolerance;
                                    // Let DXGI submit its flip work earlier in the same guarded
                                    // refresh slot, before the next native VFG batch takes the GPU.
                                    const bool nativeVfgHdr120=physicalCapture&&ctx.adapter().isNvidia&&vfgQuality==2&&
                                        graph->nrEnabled()&&graph->hdrOutput()&&!graph->amdVfgActive()&&
                                        lockCadenceBatchCount==2u&&!lockVirtual&&
                                        std::abs(grid.nominalPeriod100ns-1e7/120.0)<=1e7/120.0*.02&&
                                        std::abs(nominalSlotStep-2.0)<DisplayLockedPacing::kIntegerRatioTolerance;
                                    graphReserve=(denseDmlCapture||nativeVfgHdr120)?DisplayLockedPacing::kGraphOverlapReserve100ns:0;
                                    bool alreadyPrepared=(s.prepared==s.next+1);
                                    auto d=displayLock.decide(lockGrid,deadline,lockNow,generated,
                                        alreadyPrepared?DisplayLockedPacing::kPreparedFlip100ns:DisplayLockedPacing::kUnpreparedFlip100ns,
                                        displayLockAllowance.value(),lockNextDeadline,nominalSlotStep,graphReserve);
                                    // Permanent 60/120 Hz pacing invariant: pre-blit ahead of dPrep.release
                                    // so the subsequent flip meets kPreparedFlip100ns instead of blocking behind CUDA.
                                    if(!alreadyPrepared&&!d.drop){
                                        const auto dPrep=displayLock.decide(lockGrid,deadline,lockNow,generated,
                                            DisplayLockedPacing::kPreparedFlip100ns,displayLockAllowance.value(),lockNextDeadline,nominalSlotStep,graphReserve);
                                        if(!dPrep.drop&&lockNow<dPrep.release&&prepareAhead(item,generated)){
                                            alreadyPrepared=true;
                                            d=dPrep;
                                        }
                                    }
                                    if(d.drop){
                                        ++displayLockStats.dropped;
                                        if(d.kind==DisplayLockedPacing::Kind::Behind)++displayLockStats.behind;
                                        else ++displayLockStats.tooLate;
                                        if(privateTrace)traceSubframe(diagnostics::TraceKind::Discarded,batch.batch,item,lockNow,0,double(lockNow-deadline)/10000,"DisplayLock",false);
                                        ++generatedDropDeadline;++s.dropped;++s.handled;++s.next;s.deadlineStart.reset();s.capacityStart.reset();continue;
                                    }
                                    if(lockNow<d.release){
                                        if(!alreadyPrepared)prepareAhead(item,generated);
                                        const auto review=confirmPhysical60?displayLock.scanoutReviewTime():0;
                                        const auto wake=review>lockNow?std::min(review,d.release):d.release;
                                        return {State::Pending,wake,true};
                                    }
                                    lockDecision=d;
                                }
                            }
                            if(!lockEligible&&displayLockActive)resetDisplayLock();
                            if(isCapture){
                                auto due=timeline.deadline(item.pts100ns);
                                const auto vrr=presenter->displayVrr();
                                if(appFg&&timeline.paced()&&!pairFgHeld&&vrrFrameInterval>0&&presenter->vrrSync()&&
                                   !vrr.amd&&(vrr.enabled||vrr.inVrrMode)&&presentationEffective.outputRate!=OutputRateMode::Custom){
                                    // Short capture-phase corrections can leave two frames
                                    // ready together. Leave most of each nominal slot visible
                                    // and keep the capture clock as the absolute deadline.
                                    due=cadence.due(due,vrrFrameInterval,20);
                                }
                                if(!lockDecision&&host100ns()<due){
                                    prepareAhead(item,generated);
                                    return {State::Pending,due,timeline.paced()&&!presenter->providerOwnedPresentation()};
                                }
                            }else if(!fileAwaitingVideo){
                                if(audioStarted)audioPipe.videoReady(itemPtsMs);
                                if(nowMs()+.25<itemPtsMs){
                                    prepareAhead(item,generated);
                                    // Slices of at most 1 ms keep following the audio clock; only
                                    // the last one, which ends on the frame's time, spins.
                                    const auto remaining=int64_t((itemPtsMs-nowMs())*10000/playbackRate);
                                    return {State::Pending,now+std::min<int64_t>(10000,remaining),filePreciseWake&&remaining<=10000};
                                }
                            }
                            const auto optionalNow=host100ns();
                            if(!isCapture&&!fileAwaitingVideo&&options.fg&&!presentSinkFrameGeneration(options.settings.frameGenerationBackend)){
                                const auto interval=fileInterval();
                                const auto due=cadence.due(optionalNow+int64_t((itemPtsMs-nowMs())*10000/playbackRate),interval,20);
                                if(optionalNow<due){
                                    prepareAhead(item,generated);
                                    // A coarse sleep to 1.5 ms before the floor, then a precise one.
                                    if(filePreciseWake&&due-optionalNow>20000)return {State::Pending,due-15000};
                                    return {State::Pending,due,filePreciseWake};
                                }
                            }
                            int64_t capInterval=0;
                            // A display-locked frame goes out in its refresh; the low-queue media deadline below
                            // would otherwise hold it back until its deadline (near the latch).
                            if(!lockDecision&&(presentationEffective.enabled||presentationEffective.outputRate==OutputRateMode::Custom)){
                                const auto interval=std::max<int64_t>(1,isCapture?int64_t(sourceIntervalMs*10000/playbackRate)/std::max(1u,batch.batch.count):fileInterval());
                                const auto mediaDeadline=isCapture?timeline.cadenceDeadline(item.pts100ns,optionalNow):fileAwaitingVideo?optionalNow:optionalNow+int64_t((itemPtsMs-nowMs())*10000/playbackRate);
                                // Media time is the deadline. The old "even" mode
                                // added a spacing floor on top; it measured as a
                                // no-op because production already lands within
                                // 0.8 ms of media time (b13/pacing-ab).
                                auto due=mediaDeadline;
                                if(presentationEffective.outputRate==OutputRateMode::Custom){
                                    capInterval=std::max<int64_t>(1,int64_t(10000000.0/presentationEffective.customFps));
                                    due=std::max(due,cadence.rateDue(optionalNow,capInterval));
                                }
                                // The cap selects displayed candidates, never
                                // changes processing/FG history or media time.
                                // If the next candidate is due before this
                                // slot, discard this stale display opportunity
                                // instead of accumulating latency.
                                if(capInterval>0&&cadence.rateSkipsCandidate(optionalNow,mediaDeadline,interval,capInterval)){
                                    if(privateTrace)traceSubframe(diagnostics::TraceKind::Discarded,batch.batch,item,optionalNow,0,0,"OutputRateCap",false);
                                    ++generatedDropCap;++s.dropped;++s.handled;++s.next;s.deadlineStart.reset();s.realCapacityStart.reset();continue;
                                }
                                if(optionalNow<due){prepareAhead(item,generated);return {State::Pending,due};}
                            }
                            const bool liveRealCapacity=!generated&&cardCapacityRecovery&&presentationPaced&&!paused_&&!rereadCached;
                            const bool enforceDisplayCapacity=!legacyVsyncQueue||presentationEffective.enabled||presentationEffective.outputRate==OutputRateMode::Custom;
                            bool displayReady=false;
                            if(liveRealCapacity&&s.realCapacityStart){
                                const auto now=Clock::now();
                                if(now-*s.realCapacityStart>=liveDisplayCapacityTimeout){
                                    const auto waited=elapsedMs(*s.realCapacityStart);
                                    liveDisplayCapacityStalled=true;
                                    liveDisplayHistoryResetPending=true;
                                    ++presentationGeneration;
                                    log::warn("pacing",std::format("live DXGI capacity timed out source={} revision={} waitedMs={:.1f}; discarding queued frames",
                                        item.identity.sourceFrameId,item.identity.settingsRevision,waited));
                                    if(privateTrace)traceSubframe(diagnostics::TraceKind::Discarded,batch.batch,item,optionalNow,0,waited,"DisplayCapacityTimeout",false);
                                    return {State::DiscardQueued};
                                }
                                if(now>=s.nextRealCapacityProbe){
                                    displayReady=presenter->recoverPresentationCapacity();
                                    s.nextRealCapacityProbe=now+liveDisplayCapacityRetry;
                                }
                            }
                            // Explicit VSync: one present of display capacity per present, so a
                            // frame never waits in DXGI's queue (true when not paced). A generated
                            // frame waits for a bounded interval chosen at the first miss.
                            // A 60->30 / 2X pair can use spare refresh slots if one
                            // full refresh remains for its real frame.
                            if(!displayReady&&enforceDisplayCapacity&&!presenter->presentationReady()){
                                if(generated&&!legacyVsyncQueue){
                                    if(!s.capacityStart){
                                        s.capacityStart=Clock::now();
                                        const double interval=sourceIntervalMs/std::max(1u,batch.batch.count);
                                        const double base=smoothedCapacity?liveSmoothedCapacityWaitMs(interval,fixedCapacityWait?0:liveArrival.jitterMs()):2.0;
                                        s.capacityWaitMs=std::min(base,interval/2);
                                        if((halfRate||dedupActive)&&batch.batch.count==2&&presentationEffective.display==DisplaySync::Vsync&&
                                           !presenter->vrrSync()&&!capInterval&&!fixedCapacityWait){
                                            const auto grid=presenter->refreshGrid();
                                            const double refreshMs=grid.period100ns/10000.0;
                                            const double untilReal=double(timeline.deadline(batch.batch.b100ns)-optionalNow)/10000.0;
                                            s.capacityWaitMs=liveHalfRateCapacityWaitMs(base,interval,refreshMs,untilReal);
                                            // Also allow bounded slack on 60 Hz fixed-refresh VSync when
                                            // plenty of time remains before B's real deadline (prevents
                                            // premature DisplayCapacity drops under 80-90% load).
                                            if(refreshMs>=14.0&&untilReal>8.5)
                                                s.capacityWaitMs=std::max(s.capacityWaitMs,std::min({untilReal-6.0,5.0,interval*0.48}));
                                        }
                                    }
                                    const auto capacityWait=elapsedMs(*s.capacityStart);
                                    if(capacityWait>s.capacityWaitMs){
                                        if(privateTrace)traceSubframe(diagnostics::TraceKind::Discarded,batch.batch,item,optionalNow,0,capacityWait,"DisplayCapacity",false);
                                        ++generatedDropCapacity;++s.dropped;++s.handled;++s.next;s.deadlineStart.reset();s.capacityStart.reset();continue;
                                    }
                                }else if(liveRealCapacity&&!s.realCapacityStart){
                                    s.realCapacityStart=Clock::now();
                                    s.nextRealCapacityProbe=*s.realCapacityStart+liveDisplayCapacityRetry;
                                }
                                return {State::Pending,optionalNow+2000};
                            }
                            if(privateTrace&&s.capacityStart)traceCpu("DisplayCapacityWait",batch.batch,optionalNow,elapsedMs(*s.capacityStart),&item);
                            if(privateTrace&&s.realCapacityStart)traceCpu("DisplayCapacityWait",batch.batch,optionalNow,elapsedMs(*s.realCapacityStart),&item);
                            s.capacityStart.reset();
                            s.realCapacityStart.reset();
                            const auto waited=elapsedMs(*s.deadlineStart);s.deadlineStart.reset();s.waitMs+=waited;flow->cpu(diagnostics::CpuStage::DeadlineWait,waited,host100ns());
                            if(privateTrace)traceCpu("DeadlineWait",batch.batch,optionalNow,waited,&item);
                            const bool deviationValid=!isCapture&&!isImage&&!fileAwaitingVideo&&!paused_;
                            const double entryDeviation=deviationValid?nowMs()-itemPtsMs:0;
                            static const bool traceLockSlot=GetEnvironmentVariableW(L"VEYRA_TEST_DISPLAY_LOCK_TRACE",nullptr,0)!=0;
                            const bool sampleSlot=traceLockSlot&&lockDecision.has_value();
                            const bool preblitReady=sampleSlot&&presenter->preparedBlitComplete();
                            {
                                if(s.sliceHoldFor!=s.next+1){s.sliceHoldFor=s.next+1;s.sliceHolds=0;}
                                const auto sliceNow=host100ns();
                                const auto hold=sliceGuard.holdUntil(graph->vfgCudaRunStartHost100ns(),sliceNow);
                                const bool nativeCudaVfgActive=options.fg&&
                                    options.settings.frameGenerationBackend==FrameGenerationBackend::Vfg&&
                                    !graph->amdVfgActive();
                                if(nativeCudaVfgActive&&sliceNow>=nextSliceLog){
                                    nextSliceLog=sliceNow+100000000;
                                    veyra::log::info("cuda-slice-guard",std::format("enabled={} windowMs={:.2f}-{:.2f} probeMs={:.2f} holds={} prepareSkips={} (session totals; host time from the VFG CUDA run start)",
                                        sliceGuard.enabled,double(sliceGuard.lo100ns)/10000,double(sliceGuard.hi100ns)/10000,double(sliceGuard.probe100ns)/10000,
                                        sliceHoldCount,slicePrepareSkips));
                                }
                                // A held display-locked frame must still make its refresh.
                                if(hold>0&&s.sliceHolds<3&&(!lockDecision||hold+DisplayLockedPacing::kUnpreparedFlip100ns<=lockDecision->latest)){
                                    ++s.sliceHolds;++sliceHoldCount;
                                    if(privateTrace)traceCpu("CudaSliceHold",batch.batch,sliceNow,double(hold-sliceNow)/10000,&item);
                                    return {State::Pending,hold,true};
                                }
                            }
                            const auto presentBeginHost=host100ns();
                            diagnostics::PresentCallTrace callTrace(presentBeginHost,item.identity.sourceFrameId,batch.batch.batchId,generated);
                            const std::optional<int64_t> lockPacingOffset100ns=lockDecision
                                ?std::optional<int64_t>(std::max<int64_t>(0,lockDecision->target-presentBeginHost)):std::nullopt;
                            const auto begin=Clock::now();const auto before=presenter->submittedCount();
                            presenter->reflexFrame(watch->reflexFrame);
                            presenter->observeHdrCoverage(hdrCoverageObserved_.load());
                            diagnostics::PresentCallTrace::mark("Engine.preparePresenter");
                            const auto displayView=previewView();
                            diagnostics::PresentCallTrace::mark("Engine.previewView mutex");
                            const bool presentOk=presenter->present(ctx,ring,*graph,item.lease->slot,generated,item.lease->referencesValid,comparisonMode_,comparisonBase_,comparisonSplit_,item.identity,displayView,item.pts100ns,false,lockPacingOffset100ns);
                            const auto presentEndHost=host100ns();
                            diagnostics::PresentCallTrace::mark("Engine.presenter return");
                            callTrace.finish(presenter->lastPresentCallHost100ns(),presentEndHost,presentOk);
                            if(!presentOk)return {State::Failed};
                            const double returnDeviation=deviationValid?nowMs()-itemPtsMs:0;
                            item.lease->consumerFence=presenter->consumerFenceValue(ring.lastSignaledValue());const bool didPresent=presenter->submittedCount()>before;s.blit=presenter->blitTiming(ctx.fence());
                            const auto elapsed=elapsedMs(begin);s.presentMs+=elapsed;flow->cpu(diagnostics::CpuStage::Present,elapsed,host100ns());
                            // A soft history reset retains this metrics window. Older
                            // session/revision windows must not update its admission cost.
                            if(flow==frameFlow){
                                livePresent.add(elapsed);
                                // DXGI/driver blocking is backpressure, not GPU blit
                                // work. The bounded scheduler retains that pressure.
                            }
                            if(didPresent&&lockDecision){
                                const auto deadline=timeline.deadline(item.pts100ns);
                                const auto callHost=presenter->lastPresentCallHost100ns();
                                const int64_t presentCallHost=(callHost>=presentBeginHost&&callHost<=presentEndHost)?callHost:presentBeginHost;
                                // A frame is only flippable after Present() returns plus the GPU flip
                                // completion (~kPreparedFlip100ns). Passing pre-Present callHost hid
                                // sub-millisecond latch misses so the next frame overwrote this one unseen.
                                if(sampleSlot)
                                    log::info("display-lock-sample",std::format(
                                        "source={} subframe={} target={} release={} latest={} deadline={} call={} return={} prepared={} preblitReady={} kind={} graphLeadMs={:.2f}",
                                        item.identity.sourceFrameId,item.subframe,lockDecision->target,lockDecision->release,lockDecision->latest,
                                        deadline,presentCallHost,presentEndHost,s.prepared==s.next+1,preblitReady,unsigned(lockDecision->kind),double(graphReserve)/10000));
                                const int64_t flipCompleteHost=presentEndHost+DisplayLockedPacing::kPreparedFlip100ns;
                                displayLock.presented(*lockDecision,deadline,flipCompleteHost,lockGrid);
                                if(generated&&!watch->stretchedPair){
                                    const auto ready=watch->frameReadyObserved[s.next];
                                    const bool wasPrepared=(s.prepared==s.next+1);
                                    const int64_t flipReady=ready>0
                                        ?(wasPrepared?ready+DisplayLockedPacing::kPreparedFlip100ns:std::max(ready+DisplayLockedPacing::kUnpreparedFlip100ns,presentEndHost))
                                        :presentCallHost;
                                    displayLockAllowance.observe(deadline-flipReady);
                                }
                                ++displayLockStats.frames;
                                displayLockStats.advanceMs+=double(deadline-presentCallHost)/10000.0;
                                if(lockDecision->kind==DisplayLockedPacing::Kind::Held)++displayLockStats.held;
                                else if(lockDecision->kind==DisplayLockedPacing::Kind::Repeat)++displayLockStats.repeat;
                                else if(lockDecision->kind==DisplayLockedPacing::Kind::Behind)++displayLockStats.behind;
                                else if(lockDecision->kind==DisplayLockedPacing::Kind::TooLate)++displayLockStats.tooLate;
                                if(presentCallHost>lockDecision->latest)++displayLockStats.missed;
                                if(presentEndHost>=nextDisplayLockLog){
                                    nextDisplayLockLog=presentEndHost+10000000;
                                    veyra::log::info("display-lock",std::format(
                                        "revision={} refreshHz={:.3f} latchMs={:.3f} virtual={} nearInt={} anchored={} allowanceMs={:.2f} graphLeadMs={:.2f} frames={} meanAdvanceMs={:.2f} held={} repeat={} behind={} tooLate={} dropped={} missed={}",
                                        item.identity.settingsRevision,lockGrid.period>0?1e7/lockGrid.period:0.0,lockGrid.latch/10000.0,
                                        lockVirtual,lockDecision->nearIntegerRatio,displayLock.anchored(),
                                        double(displayLockAllowance.value())/10000.0,double(graphReserve)/10000.0,
                                        displayLockStats.frames,displayLockStats.frames?displayLockStats.advanceMs/double(displayLockStats.frames):0.0,
                                        displayLockStats.held,displayLockStats.repeat,displayLockStats.behind,displayLockStats.tooLate,
                                        displayLockStats.dropped,displayLockStats.missed));
                                }
                            }
                            if(didPresent){
                                if(!rawSurfaceRevealed&&retiredCapturePreview&&retiredCapturePreview->presenter){
                                    capturePreviewWindow.hide();
                                    rawSurfaceRevealed=true;
                                }
                                if(captureStarting&&!generated){
                                    lastRawPresent=presentEndHost;
                                    if(!rawFirstPresent){
                                        rawFirstPresent=presentEndHost;
                                        log::info("capture-startup",std::format("event=raw-first host={} revision={} source={}",
                                            rawFirstPresent,item.identity.settingsRevision,item.identity.sourceFrameId));
                                    }
                                }
                                if(firstEnhancedRevision&&!generated){
                                    if(item.identity.settingsRevision==firstEnhancedRevision)
                                        log::info("capture-startup",std::format("event=enhanced-first host={} revision={} source={} rawMs={:.3f} switchGapMs={:.3f}",
                                            presentEndHost,firstEnhancedRevision,item.identity.sourceFrameId,
                                            double(presentEndHost-rawFirstPresent)/10000,double(presentEndHost-lastRawPresent)/10000));
                                    firstEnhancedRevision=0;
                                    std::lock_guard lock(mutex_);
                                    if(snapshot_.sessionId==runSessionId)snapshot_.captureEnhancementLoading=false;
                                }
                                cadence.submitted(optionalNow);
                                cadence.rateSubmitted(optionalNow,capInterval);
                                if(physicalCapture&&veyra::log::verboseFrameLogs())veyra::log::info("capture-present-sample",std::format("source={} epoch={} revision={} batch={} subframe={} generated={} arrival={} arrivalA={} ready={} begin={} end={}",item.identity.sourceFrameId,item.identity.epoch,item.identity.settingsRevision,batch.batch.batchId,item.subframe,generated,captureArrival,lineage?lineage->a.host100ns:0,watch->frameReadyObserved[s.next],optionalNow,host100ns()));
                                if(veyra::log::verboseFrameLogs())veyra::log::info("pacing-sample",std::format("mode={} enabled={} sync={} pts={} begin={} end={} ready={} process={} generated={} queue={} lateMs={:.3f} arrival={} deadlinePaced={} duringProcess={}",unsigned(presentationEffective.mode),presentationEffective.enabled,unsigned(presentationEffective.display),item.pts100ns,optionalNow,host100ns(),watch->frameReadyObserved[s.next],std::chrono::duration_cast<std::chrono::nanoseconds>(watch->processStart.time_since_epoch()).count()/100,generated,liveScheduler->occupancy(),isCapture?(timeline.paced()?double(optionalNow-timeline.deadline(item.pts100ns))/10000:0):fileAwaitingVideo?0:nowMs()-itemPtsMs,captureArrival,!isCapture||timeline.paced(),processingGraph));
                                diagnostics::FrameTraceEvent event{presentEndHost,runSessionId,item.identity,batch.batch.batchId,item.lease->consumerFence,item.pts100ns,diagnostics::TraceKind::Present,item.subframe,1,elapsed};
                                event.decodedHost=baselineReady;event.processHost=std::chrono::duration_cast<std::chrono::nanoseconds>(watch->processStart.time_since_epoch()).count()/100;
                                event.readyHost=watch->frameReadyObserved[s.next];event.presentBeginHost=presentBeginHost;event.presentEndHost=presentEndHost;
                                event.entryDeviationMs=entryDeviation;event.returnDeviationMs=returnDeviation;event.queueDepth=unsigned(liveScheduler->occupancy());event.mediaDeviationValid=deviationValid;
                                if(privateTrace){
                                    event.frameKind=frameTraceKind(item.kind);event.arrivalHost=sourceArrivalHost;
                                    event.deadlineHost=isCapture&&timeline.paced()?timeline.deadline(item.pts100ns):0;
                                    const auto call=presenter->lastPresentCallHost100ns();
                                    if(call>=presentBeginHost&&call<=presentEndHost)event.presentCallHost=call;
                                    if(lineage){event.sourceA=lineage->a.identity.sourceFrameId;event.sourceAHost=lineage->a.host100ns;}
                                }
                                Logger::instance().recordFrame(event);
                                if(deviationValid){presentEntryDeviation.add(std::abs(entryDeviation));presentReturnDeviation.add(std::abs(returnDeviation));}
                                if(veyra::log::verboseFrameLogs())veyra::log::info("submit",std::format("batch={} epoch={} revision={} subframe={} pts100ns={} host100ns={} fence={} (submission, display unmeasured)",batch.batch.batchId,item.identity.epoch,item.identity.settingsRevision,item.subframe,item.pts100ns,host100ns(),item.lease->consumerFence));
                            }
                            // Cumulative alignment: feed whatever the providers reported
                            // since the last submission. The AMD provider publishes from
                            // its own thread, so a per-call delta can miss an update that
                            // lands just after the call and would then never be counted.
                            {
                                const auto xessPresentedTotal=presenter->xessPresentedCount(),xessGeneratedTotal=presenter->xessGeneratedCount();
                                const auto delta=xessSubmissions.observe(presenter->generation(),xessPresentedTotal,xessGeneratedTotal);
                                if(delta.restarted)veyra::log::info("provider-count-reset",std::format("generation={} presentedTotal={} generatedTotal={} new session baseline=0",presenter->generation(),xessPresentedTotal,xessGeneratedTotal));
                                if(delta.presented||delta.generated)flow->xessSubmitted(delta.presented,delta.generated,host100ns());

                            }
                            if(didPresent&&!isCapture){
                                lastFilePresentedMs=itemPtsMs;lastFilePresentLateness=returnDeviation;
                                areaOnScreenMs=!areaLong100ns?-1:item.pts100ns<batch.batch.b100ns&&batch.batch.b100ns-batch.batch.a100ns>areaLong100ns?batch.fromPtsMs:itemPtsMs;
                                {std::lock_guard lock(mutex_);if(snapshot_.sessionId==runSessionId&&snapshot_.applied.revision==item.identity.settingsRevision){
                                    // Split the wait so the log says where the time went:
                                    // drain+demux is the network re-position, the rest is
                                    // decoding from the keyframe up to the target plus the
                                    // first enhanced frame.
                                    if(activeSeekId&&snapshot_.seekPresented!=activeSeekId)veyra::log::info("seek-latency",std::format("request={} firstPresentMs={:.3f} decodedToTarget={} ptsMs={:.3f} afterDemuxMs={:.3f}",activeSeekId,elapsedMs(seekStarted),seekDecoded,itemPtsMs,elapsedMs(seekDemuxDone)));
                                    snapshot_.position=itemPtsMs/1000;snapshot_.lateMs=lastFilePresentLateness;snapshot_.seekPresented=activeSeekId;}}
                                double nextPts=itemPtsMs+sourceIntervalMs;
                                for(unsigned next=s.next+1;next<batch.batch.count;++next){const auto& candidate=batch.batch.frames[next];if(candidate.kind!=pipeline::FrameKind::Generated||(candidate.validity==pipeline::GenerationValidity::Valid&&comparisonMode_==0)){nextPts=double(candidate.pts100ns)/10000;break;}}
                                if(audioStarted){audioPipe.videoPresented(nextPts);audioPipe.setPaused(pauseReached());}
                                if(fileAwaitingVideo){
                                    veyra::log::info("audio-sync",std::format("file lookahead anchor ptsMs={:.3f} queued={} (continuous audio after bounded prefill)",itemPtsMs,liveScheduler->occupancy()));
                                    // Silent playback keeps one wall-clock origin between
                                    // transport changes; per-frame reanchoring hides lateness.
                                    anchor=Clock::now();anchorMs=itemPtsMs;
                                }
                                fileAwaitingVideo=false;seekPreviewPending=false;
                            }
                            // Real B owns captureArrival. Generated A/B frames and
                            // paused cached frames must not invent input anchors.
                            // Always pass driver PTS (when available) to DirectShow audio sync so
                            // dedup contentPts holds/shifts never cause audio drift or stutter (L1-B1).
                            if(didPresent&&physicalCapture&&!generated&&!rereadCached)captureSource.videoPresented(double(hasDriverPts?driverPts100ns:item.pts100ns)/10000,host100ns(),captureArrival);
#ifdef VEYRA_ENABLE_REMOTEPLAY
                            if(didPresent&&remote&&!generated&&!rereadCached)
                                remote->videoPresented(double(item.pts100ns)/10000,host100ns(),
                                    sourceArrivalHost>0?std::optional<int64_t>(sourceArrivalHost):std::nullopt);
#endif
#ifdef VEYRA_ENABLE_MOONLIGHT
                            if(didPresent&&moon)moon->videoPresented(double(item.pts100ns)/10000,host100ns());
#endif
#ifdef VEYRA_ENABLE_XBOX
                            if(didPresent&&xb)xb->videoPresented(double(item.pts100ns)/10000,host100ns(),!generated&&!rereadCached);
#endif
                            if(didPresent&&!generated&&!rereadCached){
                                const auto returned=host100ns();
                                flow->latency(captureArrival,returned);
                                const double age=double(returned-captureArrival)/10000;
                                if(physicalCapture&&age>=80.0)veyra::log::info("capture-age-stall",std::format("source={} epoch={} revision={} callbackToReturnMs={:.3f} readyObservedAgeMs={:.3f} gpuSpanMs={:.3f} deadlineAgeMs={:.3f} decisionLateMs={:.3f} deadlineWaitMs={:.3f} presentMs={:.3f} (CPU observation includes scheduling; not scanout; -1 means unknown or no paced deadline)",item.identity.sourceFrameId,item.identity.epoch,item.identity.settingsRevision,age,watch->frameReadyObserved[s.next]?double(watch->frameReadyObserved[s.next]-captureArrival)/10000:-1.0,watch->gpuExecutionMs.value_or(-1.0),timeline.paced()?double(timeline.deadline(item.pts100ns)-captureArrival)/10000:-1.0,timeline.paced()?double(optionalNow-timeline.deadline(item.pts100ns))/10000:-1.0,waited,elapsed));
                            }
                            if(didPresent&&!generated&&!rereadCached&&!paused_){
                                const auto stamp=host100ns();const auto stats=flow->snapshot(stamp,false);
                                const auto color=stats.gpuTiming[size_t(diagnostics::GpuStage::Color)].mean;
                                const auto blit=stats.gpuTiming[size_t(diagnostics::GpuStage::Blit)].mean;
                                std::optional<double> basic;
                                if(color&&blit)basic=*color+*blit+elapsed;
                                const auto estimate=enhancementDelayEstimate(delayEnhanced,isCapture,
                                    isCapture?double(stamp-baselineReady)/10000:lastFilePresentLateness,basic);
                                if(estimate)flow->cpu(diagnostics::CpuStage::EnhancementDelayEstimate,*estimate,stamp);
                            }
                            if(didPresent&&generated&&lineage)flow->generatedLatency(*lineage,host100ns());
                            // Deadline margin: what this generated frame would have had without
                            // the extra. Only readiness seen by the deadline, or a fence this step
                            // saw unfinished (so its completion was seen as it happened); a frame
                            // first looked at after its deadline (the thread was busy) says
                            // nothing about the GPU. Warmup and recovery pairs are not steady.
                            if(didPresent&&generated&&learnDeadlineMargin&&flow==frameFlow&&timeline.paced()&&!batch.historyReset&&!batch.fgRecovery){
                                const auto deadline=timeline.deadline(item.pts100ns),ready=watch->frameReadyObserved[s.next];
                                if(ready>0&&(ready<=deadline||s.seenUnfinished[s.next]))deadlineMargin.observe(host100ns(),deadline,ready,pairExtra,smoothLatency?loadRatioNow:0.0,ultraLowLatency);
                            }
                            if(didPresent){
                                ++s.handled;
                                ++s.count;
                                std::optional<diagnostics::FgPresentedGroup> fgGroup;
                                if(!generated){
                                    ++presentationCompletedReal;
                                    // The sole real frame ends the group. Earlier successful
                                    // presents in this batch are its generated frames.
                                    if(appFg&&batch.fgCandidates&&!rereadCached&&flow==frameFlow&&
                                       generatedPresentationCurrent(jobGeneration,presentationGeneration.load())){
                                        const unsigned planned=batch.fgReduced?1u:batch.fgCandidates;
                                        int quality=vfgQuality;
                                        if(quality>=0){
                                            if(batch.fgFast)quality=int(vfgFastFallbackQuality(unsigned(quality)));
                                            else if(planned==1)quality=int(vfgPrimaryMode(unsigned(quality)));
                                            else if(batch.fgMixedFallback)quality=3;
                                        }
                                        fgGroup=diagnostics::FgPresentedGroup{presentEndHost,planned,unsigned(s.count-1),quality};
                                    }
                                }
                                flow->presented(generated,item.lease->consumerFence,host100ns(),presenter->lastPresentCallHost100ns(),fgGroup);
                                s.ageMs=double(host100ns()-captureArrival)/10000;
                                if(flow==frameFlow){const auto time=host100ns();liveSubmissions.push_back(time);while(liveSubmissions.size()>1&&time-liveSubmissions.front()>10000000)liveSubmissions.pop_front();}
                            }
                            ++s.next;
                        }
                        return {State::Complete};
                    },[&,watch,step,flow=frameFlow]{
                        const auto& batch=watch->output;const auto& s=*step;
                        if(areaPausing&&s.count)areaShown=batch;
                        flow->update([&](auto& m){m.pendingOutputFrames-=std::min(m.pendingOutputFrames,s.remaining);});
                        if(s.handled<batch.batch.count)++presentationCancelledJobs;
                        if(s.handled<batch.batch.count)traceFrame(diagnostics::TraceKind::Cancelled,batch.batch.identity,batch.batch.batchId,0,batch.batch.b100ns,0,batch.batch.count-s.handled,0);
                        flow->update([&](auto& m){m.counters.cancelledBeforePresent+=batch.batch.count-s.handled;m.gpuReadyWaitMs=s.readyMs;m.deadlineWaitMs=s.waitMs;if(s.count)m.captureArrivalToPresentReturnMs=s.ageMs;m.counters.generatedExpiredAfterEval+=s.dropped;});
                        if(flow!=frameFlow)return;
                        liveStats.submitted+=s.count;liveStats.expired+=s.dropped;
                        if(s.count){liveStats.waitMs=s.waitMs;liveStats.presentMs=s.presentMs;liveStats.ageMs=s.ageMs;liveStats.blit=s.blit;
                            liveAges.add(s.ageMs);liveWaits.add(s.waitMs);liveStats.ageP95=liveAges.p95();liveStats.waitP95=liveWaits.p95();liveStats.presentP95=livePresent.p95();
                            // An early (B1) present learns its GPU-ready time in the completion poll.
                            if(!watch->presentedBeforeReady){liveStats.readyMs=s.readyMs;liveReady.add(s.readyMs);liveStats.readyP95=liveReady.p95();overloadGuard.observeReady(host100ns(),s.readyMs);}}
                        liveStats.fps=liveSubmissions.size()>1?double(liveSubmissions.size()-1)*1e7/(liveSubmissions.back()-liveSubmissions.front()):0;
                    })){status(L"视频呈现队列失败",true);break;}
                    frameFlow->update([&](auto& m){m.pendingOutputFrames+=step->remaining;});
                    advanceLive();
                    const auto occupancy=liveScheduler->occupancy();frameFlow->update([&](auto& m){m.counters.presentationBatchHighWater=std::max(m.counters.presentationBatchHighWater,occupancy);});
                    const auto completed=liveStats;
                    frameWaitMs=completed.waitMs;framePresentMs=completed.presentMs;gpuWaitMs=completed.readyMs;submitted=completed.submitted;expired=completed.expired;
                }else{
                    // Images have no media clock, audio or temporal batches.
                    const auto readyStart=Clock::now();
                    while(!stop_&&!graph->resolveGeneration(out)){
                        if(elapsedMs(readyStart)>2000){status(L"图片 GPU 就绪超时",true);stop_=true;break;}
                        deadlineWait.slice(.2);
                    }
                    if(stop_)break;
                    gpuWaitMs=elapsedMs(readyStart);gpuReadyTimes.add(gpuWaitMs);
                    frameFlow->cpu(diagnostics::CpuStage::ReadyWait,gpuWaitMs,host100ns());
                    if(privateTrace)traceCpu("ReadyWait",out.batch,host100ns(),gpuWaitMs);
                    frameFlow->ready(out.batch.batchId,false,0,0,host100ns());completeReset(out.batch.identity);
                    bool presentFailed=false;
                    for(auto& item:out.batch.frames){
                        if(!item.lease)continue;
                        const auto begin=Clock::now();const auto before=presenter->submittedCount();
                        if(!presenter->present(ctx,ring,*graph,item.lease->slot,false,item.lease->referencesValid,comparisonMode_,comparisonBase_,comparisonSplit_,item.identity,previewView(),item.pts100ns)){presentFailed=true;break;}
                        item.lease->consumerFence=presenter->consumerFenceValue(ring.lastSignaledValue());framePresentMs+=elapsedMs(begin);
                        frameFlow->cpu(diagnostics::CpuStage::Present,elapsedMs(begin),host100ns());
                        if(presenter->submittedCount()>before){
                            const auto endHost=host100ns();
                            ++submitted;frameFlow->presented(false,item.lease->consumerFence,endHost);
                            if(privateTrace&&diagnostics::privateFrameTraceActive()){
                                const auto beginHost=host100ns(begin);
                                diagnostics::FrameTraceEvent event{endHost,runSessionId,item.identity,out.batch.batchId,
                                    item.lease->consumerFence,item.pts100ns,diagnostics::TraceKind::Present,item.subframe,1,double(endHost-beginHost)/10000};
                                event.frameKind=frameTraceKind(item.kind);event.processHost=host100ns(processStart);
                                event.presentBeginHost=beginHost;event.presentEndHost=endHost;
                                const auto call=presenter->lastPresentCallHost100ns();
                                if(call>=beginHost&&call<=endHost)event.presentCallHost=call;
                                diagnostics::recordPrivateFrame(event);
                            }
                        }
                    }
                    if(presentFailed){status(L"图片呈现失败",true);break;}
                }
                if(!liveScheduler){scheduleWaits.add(frameWaitMs);presentTimes.add(framePresentMs);}
                loopTrace.mark("scheduleAndPresent");
                audioRebuffering=audioStarted&&audioPipe.waitingForVideo();
                const double lateness=isCapture?0:isImage?nowMs()-pts:lastFilePresentLateness;
                // Sample only actual presentations above, not each engine iteration.
                auto captureStats=physicalCapture?captureSource.metrics():source::CaptureMetrics{};
                if(isScreen){const auto screen=screenSource.metrics();captureStats.received=screen.received;captureStats.delivered=screen.delivered;captureStats.dropped=screen.dropped;captureStats.readAgeMs=screen.ageMs;captureStats.frameAgeMs=double(std::max<int64_t>(0,host100ns()-pkt.pts.to100ns()))/10000;}
#ifdef VEYRA_ENABLE_REMOTEPLAY
                if(remote){const auto rp=remote->sessionSnapshot();captureStats.received=rp.video.accessUnits;captureStats.dropped=remote->skipped();captureStats.delivered=sourceFrames;
                    captureStats.readAgeMs=double(std::max<int64_t>(0,host100ns()-pkt.arrivalHost100ns))/10000;
                }
#endif
#ifdef VEYRA_ENABLE_XBOX
                if(xb){captureStats.received=xb->unitsReceived();captureStats.dropped=xb->skipped();captureStats.delivered=sourceFrames;
                    captureStats.readAgeMs=double(std::max<int64_t>(0,host100ns()-pkt.arrivalHost100ns))/10000;
                }
#endif
#ifdef VEYRA_ENABLE_MOONLIGHT
                if(moon){captureStats.received=moon->unitsReceived();captureStats.dropped=moon->skipped();captureStats.delivered=sourceFrames;
                    captureStats.readAgeMs=double(std::max<int64_t>(0,host100ns()-pkt.arrivalHost100ns))/10000;
                }
#endif
                loopTrace.mark("captureStats");
                diagnostics::FrameMetrics measured;pipeline::EnhanceGraph::Metrics graphStats;uint64_t slotWaitCount=0,commandSubmits=0;double slotWaitMilliseconds=0;uint32_t slotsInFlight=0;
                {measured=graph->gpuMetrics();graphStats=graph->metrics();measured.gpu[size_t(diagnostics::GpuStage::Blit)]=presenter->blitTiming(ctx.fence(),options.settings.revision,out.batch.identity.epoch);
                 // Present-sink FG backends record their application-side work on
                 // the presenter's list; surface that sample instead of leaving
                 // the stage unmeasured. The in-graph DLSS FG keeps its own.
                 if(graph->xessEnabled())measured.gpu[size_t(diagnostics::GpuStage::FgBatch)]=presenter->fgTiming(ctx.fence(),options.settings.revision,out.batch.identity.epoch);
                 slotWaitCount=ring.cpuWaitCount()-slotWaitBase;slotWaitMilliseconds=ring.cpuWaitMilliseconds()-slotWaitMsBase;commandSubmits=ring.submitCount()-submitBase;slotsInFlight=ring.inFlightCount();
                    loopTrace.mark("gpuStats");
                    collectTimings();
                    loopTrace.mark("tailCollectTimings");
                }
                if(measured.identity.settingsRevision!=options.settings.revision||measured.identity.epoch!=out.batch.identity.epoch){measured={};measured.identity=out.batch.identity;for(auto& sample:measured.gpu)sample.state=diagnostics::SampleState::Pending;}
                if(graph->xessEnabled()){
                    graphStats.fgGeneratedFrames=presenter->xessGeneratedCount();
                }


                for(size_t stage=0;stage<measured.gpu.size();++stage){const auto& sample=measured.gpu[stage];if(sample.state==diagnostics::SampleState::Measured&&sample.milliseconds&&sample.end&&sample.end!=lastGpuSampleEnd[stage]){gpuStageTimes[stage].add(*sample.milliseconds);lastGpuSampleEnd[stage]=sample.end;}}
                const bool sourceSr=options.sr&&videoSrAvailableForSource(options.settings.videoSrQuality,isImage,isCapture);
                const auto srSizing=deblurVideoSr(options.settings.videoSrQuality)?
                    pipeline::SrSizing::Source:pipeline::SrSizing::ScaleToTarget;
                measured.resolution=pipeline::ResolutionPlan::make({width,height},sourceSr,options.snapshot().nrPolicy,
                    isImage,options.settings.revision,options.settings.srTarget,options.settings.lowLatency&&options.nr,0,
                    runningSrPrescale(options.settings,ctx.adapter().isNvidia,isImage,amdNrAdapter,isCapture),
                    runningSrOutput(options.settings,ctx.adapter().isNvidia),
                    dualSrRuns(options.settings,ctx.adapter().isNvidia,isImage,amdNrAdapter,isCapture),
                    options.settings.dualSrTarget,{},srSizing);
                measured.decodeCpuMs=decodeMs;measured.submitCpuMs=std::chrono::duration<double,std::milli>(processDone-processStart).count();measured.gpuWaitCpuMs=gpuWaitMs;measured.deadlineWaitCpuMs=frameWaitMs;measured.presentCpuMs=framePresentMs;measured.queueWatermark=out.batch.count;
                const auto scanoutTelemetry=presenter->scanoutTelemetry();
                const std::optional<double> scanoutFpsOpt=(scanoutTelemetry.supported&&scanoutTelemetry.fps>0.0)
                    ?std::optional<double>(scanoutTelemetry.fps):std::nullopt;
                if(scanoutFpsOpt)measured.displayFps=*scanoutFpsOpt;
                else if(const double dispFps=presenter->displayedFps();dispFps>0.0)measured.displayFps=dispFps;
                measured.resolution.flow={graph->flowWidth(),graph->flowHeight()};
                measured.resolution.base=measured.resolution.fg=measured.resolution.output={graph->workWidth(),graph->workHeight()};
                LiveStats completed;if(liveScheduler)completed=liveStats;
                uint64_t skipped=0;{std::lock_guard lock(mutex_);skipped=snapshot_.captureRateSkipped-rateSkippedBase;}
                frameFlow->update([&](auto& m){m.counters.captureReceived=captureStats.received-captureFlowBase.received;m.counters.mailboxOverwritten=captureStats.dropped-captureFlowBase.dropped;m.counters.sourceSkippedBeforeGraph=skipped;m.slotReuseWaitCount=slotWaitCount;m.slotReuseWaitMs=slotWaitMilliseconds;m.counters.commandSlotsInFlight=slotsInFlight;m.counters.commandSlotHighWater=std::max(m.counters.commandSlotHighWater,slotsInFlight);});
                frameFlow->update([&](auto& m){m.slotWaitPerFrameMs=processSlotWaitMs;});
                captureFlowLast=captureStats;
                loopTrace.mark("flowUpdate");
                const bool updateFrameStats=presenter->frameStatsNeedsUpdate();
                measured.flow=frameFlow->snapshot(host100ns(),updateFrameStats);
                if(updateFrameStats){
                    const bool xessPresenting=options.fg&&options.settings.frameGenerationBackend==FrameGenerationBackend::XeSS&&measured.flow.xessSdkSubmitFps>0.0;
                    const std::optional<double> osdSubmitFps=std::optional<double>(xessPresenting?measured.flow.xessSdkSubmitFps:measured.flow.presentSubmitFps);
                    // Fullscreen OSD shows SUB (submit), OUT (true DXGI scanout), and 1% LOW
                    // (strictly true DXGI 4-frame micro-window scanout 1% low, never submission 1% low).
                    const std::optional<double> osdLow1=scanoutTelemetry.supported?scanoutTelemetry.displayLow1Fps:std::nullopt;
                    presenter->updateFrameStats(osdSubmitFps,scanoutFpsOpt,osdLow1);
                }
                recorder_->setPresentRateHint(measured.flow.presentSubmitFps);
                replay_->setPresentRateHint(measured.flow.presentSubmitFps);
                loopTrace.mark("flowSnapshot");
                measured.sourceFrames=measured.flow.counters.sourceAccepted;measured.validGenerated=measured.flow.counters.fgReadyValid;measured.submitted=measured.flow.counters.realPresented+measured.flow.counters.generatedPresented;measured.expired=measured.flow.counters.generatedExpiredAfterEval;
                const double ageP95=liveScheduler?completed.ageP95:captureAges.p95(),waitP95=liveScheduler?completed.waitP95:scheduleWaits.p95(),presentP95=liveScheduler?completed.presentP95:presentTimes.p95();
                {// GPU priority state machine (2.2.4 redesign): AutoRealtimeGate & GpuOverloadGuard
                 // operate strictly under Automatic fullscreen Realtime; manual modes are hard user overrides.
                    const auto now=host100ns();
                    const bool revChanged=options.settings.revision!=overloadGuardRevision;
                    const bool fsChanged=presentationEffective.fullscreen!=overloadGuardFullscreen;
                    const auto curPresenterGen=presenter->generation();
                    const bool genChanged=curPresenterGen!=overloadGuardPresenterGen;
                    if(revChanged||fsChanged||genChanged){
                        overloadGuardRevision=options.settings.revision;
                        overloadGuardFullscreen=presentationEffective.fullscreen;
                        overloadGuardPresenterGen=curPresenterGen;
                        overloadGuardSteadyFrom=now+4*GpuOverloadGuard::kSecond100ns;
                        if(revChanged){
                            fgLastFull100ns=fgLastStep100ns=fgLastBudgetStep100ns=fgStepSince100ns=0;
                            fgFullPairsStreak=0;fgStepPairsInStreak=0;fgStepLogged=false;
                            fgStepFaster=fgStepMixed=fgStepAutoRegOnly=false;
                        }
                        if(revChanged||(fsChanged&&!presentationEffective.fullscreen)){
                            if(overloadGuard.engaged())gfx::setGpuPriorityOverloadCap(gfx::GpuPriority::Realtime);
                            overloadGuard.reset();
                            autoRealtimeGate.reset();
                            gfx::setGpuPriorityAutoRealtime(false);
                        }
                    }
                    const int compMode=presenter->displayCompositionMode();
                    {
                        const auto mapGateReason=[](AutoRealtimeGate::HoldReason r){
                            switch(r){
                                case AutoRealtimeGate::HoldReason::DwmComposition:return gfx::GpuPriorityHoldReason::DwmComposition;
                                case AutoRealtimeGate::HoldReason::Occluded:return gfx::GpuPriorityHoldReason::WindowOccluded;
                                case AutoRealtimeGate::HoldReason::ScanoutLatch:return gfx::GpuPriorityHoldReason::ScanoutWait;
                                case AutoRealtimeGate::HoldReason::Pending:return gfx::GpuPriorityHoldReason::AutoPending;
                                default:return gfx::GpuPriorityHoldReason::None;
                            }
                        };
                        const auto priority=gfx::gpuPriorityStatus();
                        if(priority.automatic&&priority.requested==gfx::GpuPriority::Realtime){
                            const bool occluded=!priorAutoPolicy&&presenter->videoWindowOccluded();
                            const bool changed=autoRealtimeGate.update(now,compMode,occluded);
                            const auto holdReason=mapGateReason(autoRealtimeGate.holdReason());
                            gfx::setGpuPriorityAutoRealtime(autoRealtimeGate.confirmed(),holdReason);
                            if(changed){
                                veyra::log::info("gpu-priority",std::format("auto realtime {} compositionMode={} videoWindowOccluded={} latchedHigh={} reason={}",
                                    autoRealtimeGate.confirmed()?"confirmed":"held at High",compMode,occluded,autoRealtimeGate.latchedHigh(),unsigned(holdReason)));
                            }
                        }else if(autoRealtimeGate.confirmed()||autoRealtimeGate.latchedHigh()||autoRealtimeGate.holdReason()!=AutoRealtimeGate::HoldReason::Pending){
                            autoRealtimeGate.reset();
                            gfx::setGpuPriorityAutoRealtime(false);
                        }
                    }
                    const auto guardPriority=gfx::gpuPriorityStatus();
                    const bool guardEligible=guardPriority.automatic&&
                        guardPriority.requested==gfx::GpuPriority::Realtime&&
                        (guardPriority.actual==int(gfx::GpuPriority::Realtime)||overloadGuard.engaged());
                    if(!guardEligible){
                        if(overloadGuard.engaged()){
                            gfx::setGpuPriorityOverloadCap(gfx::GpuPriority::Realtime);
                            veyra::log::info("gpu-priority","overload guard released: automatic Realtime is no longer active");
                        }
                        if(!guardPriority.automatic||guardPriority.requested!=gfx::GpuPriority::Realtime)overloadGuard.reset();
                        else overloadGuard.clearPending();
                    }else{
                        GpuOverloadGuard::Input in;
                        in.now=now;in.intervalMs=overloadGuardIntervalMs;
                        in.fgSteppedDown=options.fg&&fgLastBudgetStep100ns>fgLastFull100ns&&now-fgLastBudgetStep100ns<5000000;
                        in.gpuUtil=gpuUtilization_.load(std::memory_order_relaxed);
                        in.steady=!isImage&&!paused_&&seekSeconds_<0&&now>=overloadGuardSteadyFrom;
                        in.scanoutP95Ms=presenter->displayScanoutP95Ms();
                        {const double hz=presenter->displayRefreshHz();in.refreshMs=hz>=1.0?1000.0/hz:0.0;}
                        in.compositionMode=compMode;
                        const int change=overloadGuard.update(in);
                        if(change>0){
                            const auto mapGuardReason=[](GpuOverloadGuard::Reason r){
                                switch(r){
                                    case GpuOverloadGuard::Reason::ScanoutWait:return gfx::GpuPriorityHoldReason::ScanoutWait;
                                    case GpuOverloadGuard::Reason::DwmComposition:return gfx::GpuPriorityHoldReason::DwmComposition;
                                    default:return gfx::GpuPriorityHoldReason::GpuOverload;
                                }
                            };
                            const auto releaseSec=overloadGuard.releaseDuration100ns()>=0
                                ?overloadGuard.releaseDuration100ns()/GpuOverloadGuard::kSecond100ns:-1;
                            gfx::setGpuPriorityOverloadCap(gfx::GpuPriority::High,mapGuardReason(overloadGuard.reason()));
                            veyra::log::warn("gpu-priority",std::format("overload guard engaged reason={} trip={} releaseSec={} readyP95Ms={:.2f} intervalMs={:.2f} gpuUtil={:.1f} scanoutP95Ms={:.2f} refreshMs={:.2f} compositionMode={} fullscreen={}: automatic Realtime held at High (4)",
                                GpuOverloadGuard::reasonName(overloadGuard.reason()),overloadGuard.tripCount(),releaseSec,
                                overloadGuard.lastReadyP95Ms(),in.intervalMs,in.gpuUtil,in.scanoutP95Ms,in.refreshMs,
                                in.compositionMode,presentationEffective.fullscreen));
                        }else if(change<0){
                            gfx::setGpuPriorityOverloadCap(gfx::GpuPriority::Realtime);
                            veyra::log::info("gpu-priority",std::format("overload guard released trip={} readyP95Ms={:.2f} intervalMs={:.2f} gpuUtil={:.1f}",
                                overloadGuard.tripCount(),overloadGuard.lastReadyP95Ms(),in.intervalMs,in.gpuUtil));
                        }
                    }
                }
                // Refresh and VRR state (DisplayStateService, queried on events
                // only) are polled outside the snapshot lock; this never waits.
                presenter->displayRefreshHz();
                // Precompute strings & percentiles outside EngineController::mutex_
                // so the GUI thread never blocks behind sorting/formatting work.
                const auto sourceHdrLabel = [&]() -> std::wstring {
                    if (isImage || activeSource == nullptr) return {};
                    const auto& si = activeSource->info();
                    // Capture info carries the negotiated color after a
                    // device InfoFrame or explicit user override is applied.
                    if (isCapture && !gd.hdrInput) return L"SDR";
                    if (si.dolbyVision.present) {
                        if (si.dolbyVision.profile == 5) return L"Dolby Vision P5";
                        if (si.dolbyVision.profile == 7) return L"Dolby Vision P7";
                        // Profile 8 carries its base layer's signal in the
                        // compatibility id: 8.1 PQ, 8.2 SDR, 8.4 HLG.
                        if (si.dolbyVision.profile == 8) {
                            if (si.dolbyVision.compatibility == 4) return L"Dolby Vision P8.4";
                            if (si.dolbyVision.compatibility == 2) return L"Dolby Vision P8.2";
                            if (si.dolbyVision.compatibility == 1) return L"Dolby Vision P8.1";
                            return L"Dolby Vision P8";
                        }
                        return L"Dolby Vision";
                    }
                    if (si.hdrVivid.present) return L"HDR Vivid";
                    if (si.hdr10Plus.present) return L"HDR10+";
                    if (si.color.transfer == pipeline::TransferFunction::PQ) return L"HDR10";
                    if (si.color.transfer == pipeline::TransferFunction::HLG) return L"HLG";
                    if (si.color.scRgb) return L"scRGB";
                    return L"SDR";
                }();
                const std::wstring hdrSource = (gd.hdrInput && !sourceHdrLabel.empty()) ? sourceHdrLabel : L"HDR";
                std::wstring colorStatus = graph->videoHdrActive()?L"SDR → RTX Video HDR":options.settings.videoHdr.enabled&&!gd.hdrInput?L"SDR → SDR（HDR显示未启用）":gd.hdrOutput?(graph->hdr10Output()?hdrSource+L" → HDR10 / PQ":hdrSource+L" → scRGB / 浮点"):gd.hdrInput?hdrSource+L" → SDR色调映射":L"SDR → SDR";
                if(!graph->colorLutNotice().empty())colorStatus+=L"；"+graph->colorLutNotice();
                if(!graph->antiAliasNotice().empty())colorStatus+=L"；"+graph->antiAliasNotice();
                const double lateP95Ms = presentReturnDeviation.p95();
                const double processCpuP95Ms = processTimes.p95();
                const auto speedNow=Clock::now();
                double measuredPlaybackSpeed = -1.0;
                if(playbackSpeedLastWall==Clock::time_point()||pts+0.5<playbackSpeedLastPts){playbackSpeedLastPts=pts;playbackSpeedLastWall=speedNow;}
                else if(std::chrono::duration<double>(speedNow-playbackSpeedLastWall).count()>=0.9){
                    const double wallS=std::chrono::duration<double>(speedNow-playbackSpeedLastWall).count();
                    const double mediaS=(pts-playbackSpeedLastPts)/1000.0;
                    if(mediaS>=0)measuredPlaybackSpeed=mediaS/wallS;
                    playbackSpeedLastPts=pts;playbackSpeedLastWall=speedNow;
                }
                const auto now100Snapshot = host100ns();
                const bool fgStepActive=options.fg&&fgStepSince100ns>0&&fgStepPairsInStreak>=4&&fgLastStep100ns>fgLastFull100ns&&
                    now100Snapshot-fgStepSince100ns>=10000000&&now100Snapshot-fgLastStep100ns<15000000;
                const double fgStepFullMs=fgStepActive?fgBudget.predictedFull(now100Snapshot).value_or(-1):-1;
                if(fgStepActive!=fgStepLogged){
                    fgStepLogged=fgStepActive;
                    if(fgStepActive)veyra::log::warn("fg-step-down",std::format("revision={} backend={} requested={}X scheduled={} fasterModel={} fullGroupMs={:.3f} budgetMs={:.3f} (sustained scheduling downgrade; actual presents counted separately)",
                        options.settings.revision,frameGenerationBackendName(options.settings.frameGenerationBackend),options.fgMultiplier,
                        fgStepEffective<=1?std::string("skipped"):std::format("{}X",fgStepEffective),fgStepFaster,fgStepFullMs,overloadGuardIntervalMs));
                    else veyra::log::info("fg-step-down",std::format("revision={} scheduling downgrade cleared",options.settings.revision));
                }
                const auto& coverage=presenter->liveCurveCoverage();
                const auto vrrInfo=presenter->displayVrr();
                const auto autoExtent=graph->autoNrExtent();
                const auto smartExtent=graph->smartSrExtent();
                gfx::setGpuPriorityAreaFgCap(graph->areaFgActive());
                ++frames;{std::lock_guard lock(mutex_);snapshot_.metrics=measured;snapshot_.nrPreparing=graph->nrPreparing();
                    snapshot_.scanoutStatsSupported=scanoutTelemetry.supported;
                    snapshot_.scanoutComposed=scanoutTelemetry.composed;
                    snapshot_.scanoutSlotCountsKnown=scanoutTelemetry.fixedRefreshSlotCounters;
                    snapshot_.scanoutFps=scanoutFpsOpt;
                    snapshot_.scanoutLow1Fps=scanoutTelemetry.supported?scanoutTelemetry.low1Fps:std::nullopt;
                    snapshot_.scanoutDisplayLow1Fps=scanoutTelemetry.supported?scanoutTelemetry.displayLow1Fps:std::nullopt;
                    snapshot_.scanoutDisplayed=scanoutTelemetry.displayedTotal;
                    snapshot_.scanoutDrops=scanoutTelemetry.dropsTotal;
                    snapshot_.scanoutRepeats=scanoutTelemetry.repeatsTotal;
                    snapshot_.scanoutMultiRepeats=scanoutTelemetry.multiRepeatsTotal;
                    snapshot_.displayLockActive=displayLockActive;
                    snapshot_.sourceHdrLabel=sourceHdrLabel;
                    snapshot_.colorStatus=std::move(colorStatus);snapshot_.position=(isCapture||isImage?pts:lastFilePresentedMs)/1000;snapshot_.frames=sourceFrames;snapshot_.generated=graphStats.fgGeneratedFrames;snapshot_.lateMs=lateness;snapshot_.lateP95Ms=lateP95Ms;
                    snapshot_.videoHdrActive=graph->videoHdrActive();
                    if(!isCapture&&!isImage){
                        // The last complete second at presentation, independent of decode-ahead and playback speed.
                        const auto second=int64_t(snapshot_.position)-1;
                        snapshot_.inputVideoBps=source.videoBits(second);
                        snapshot_.inputAudioBps=audioStarted?audioPipe.audioBits(second):0;
                    }else if(physicalCapture){
                        // Count incoming samples, before decode, preview drops, enhancement and frame generation.
                        const auto& audioIn=snapshot_.captureAudio;
                        const bool resetRates=captureRateStart==Clock::time_point()||captureRateEpoch!=pkt.sourceEpoch||
                            captureStats.inputBytes<captureVideoBytes||audioIn.inputBytes<captureAudioBytes;
                        if(resetRates||speedNow-captureRateStart>=std::chrono::seconds(1)){
                            const double seconds=std::chrono::duration<double>(speedNow-captureRateStart).count();
                            snapshot_.inputVideoBps=resetRates?0:std::llround((captureStats.inputBytes-captureVideoBytes)*8.0/seconds);
                            // Decoded PCM byte counts cannot describe the encoded HDMI bitstream.
                            snapshot_.inputAudioBps=resetRates||!audioIn.inputBitstream.empty()?0:
                                std::llround((audioIn.inputBytes-captureAudioBytes)*8.0/seconds);
                            captureRateStart=speedNow;captureRateEpoch=pkt.sourceEpoch;
                            captureVideoBytes=captureStats.inputBytes;captureAudioBytes=audioIn.inputBytes;
                        }
                    }
                    snapshot_.hdrOutput=graph->hdrOutput()||graph->videoHdrActive();
                    snapshot_.beautyActive=graph->beautyNodesActive();snapshot_.beautyFaces=graph->beautyFaceCount();
                    snapshot_.beautyNotice=graph->beautyNotice();
                    snapshot_.videoHdrStatus=graph->videoHdrActive()?L"预览：SDR 转 HDR 已运行":
                        !options.settings.videoHdr.enabled?L"RTX Video HDR 已关闭":
                        gd.hdrInput?L"原生 HDR 输入，无需 SDR 转 HDR":
                        L"当前为 SDR 预览，HDR 转换未运行";
                    if(measuredPlaybackSpeed>=0.0)snapshot_.playbackSpeed=measuredPlaybackSpeed;
                    snapshot_.previewSkipped=measured.flow.counters.previewSkippedBeforeGraph;
                    snapshot_.fgBudgetLimited=measured.flow.lastFgRejected100ns>0&&now100Snapshot-measured.flow.lastFgRejected100ns<10000000;
                    // Keep the scheduler's planned tier for the budget explanation.
                    const int fgStepEffectiveVfg=(options.settings.frameGenerationBackend==FrameGenerationBackend::Vfg&&fgStepActive)
                        ?(fgStepMixed?3:(fgStepFaster?int(vfgFastFallbackQuality(options.settings.vfgQuality)):int(options.settings.vfgQuality)))
                        :-1;
                    snapshot_.fgStepDownActive=fgStepActive;snapshot_.fgStepDownRequested=options.fgMultiplier;
                    snapshot_.fgStepDownEffective=fgStepEffective;snapshot_.fgStepDownFasterModel=fgStepFaster;
                    snapshot_.fgStepDownMixed=fgStepActive&&fgStepMixed;
                    snapshot_.fgStepDownAutoRegulate=fgStepActive&&fgStepAutoRegOnly;
                    snapshot_.fgStepDownEffectiveVfgQuality=fgStepEffectiveVfg;
                    snapshot_.fgStepDownFullMs=fgStepActive?fgStepFullMs:-1;snapshot_.fgStepDownBudgetMs=fgStepActive?overloadGuardIntervalMs:-1;
                    snapshot_.xessGenerationSuppressed=graph->xessEnabled()&&presenter->xessGenerationSuppressed();
                    // Reuse the existing snapshot lock, rather than locking once
                    // more for every generated Present.
                    snapshot_.hdrCoverageValid=coverage.valid;
                    snapshot_.hdrAboveCeilingPercent=coverage.aboveCeilingPercent();
                    snapshot_.hdrInRollOffPercent=coverage.inRollOffPercent();
                    snapshot_.hdrInLiftPercent=coverage.inLiftPercent();
                    snapshot_.displayVrr=gfx::vrrLevel(vrrInfo);snapshot_.presentationVrrSync=presenter->vrrSync();
                    snapshot_.displayVrrMinimumHz=vrrInfo.minimumHz;
                    snapshot_.displayCompositionMode=presenter->displayCompositionMode();
                    snapshot_.tearingHint=presenter->tearingHint();
                    snapshot_.nrActive=graph->nrEnabled()&&graphStats.nrEvaluateCount>0;
                    snapshot_.nrModelLabModels=graph->nrModelLabModels();
                    snapshot_.activeNvidiaFlowGrid=graph->activeNvidiaFlowGrid();
                    snapshot_.nrAutoActive=graph->autoNrPoolReady();
                    snapshot_.nrAutoPercent=graph->autoNrPoolReady()?AutoNrController::percent(graph->autoNrLevel()):0;
                    snapshot_.nrAutoWidth=autoExtent.width;snapshot_.nrAutoHeight=autoExtent.height;
                    snapshot_.smartSrActive=graph->smartSrDetecting();snapshot_.smartSrSettled=graph->smartSrSettled();
                    snapshot_.smartSrWidth=smartExtent.width;snapshot_.smartSrHeight=smartExtent.height;snapshot_.smartSrBlocked=graph->smartSrBlocked();
                    snapshot_.nrAutoStatus=nrAutoStatus;
                    snapshot_.nrReuseActive=graph->nrReuseActive();snapshot_.nrReuseAutomatic=graph->nrReuseAutomatic();
                    snapshot_.nrReuseLevel=graph->nrReuseActive()?graph->nrReuseLevel():0;
                    snapshot_.nrReuseFrames=graphStats.nrReuseFrames;snapshot_.nrReuseUnavailable=graph->nrReuseUnavailable();
                    snapshot_.audioRebuffering=audioRebuffering;
                    snapshot_.audioVideoWaits=audioPipe.videoWaitCount();
                    snapshot_.srActive=gd.enableSr&&graphStats.srEvaluateCount>0;
                    snapshot_.fgAreaState=!options.fg||!options.settings.fgAreas||!fgAreasWith(options.settings.frameGenerationBackend)?0:
                        graph->areaFgActive()?1:graph->areaFgBlockedByCard()?5:!gd.fgAreas?2:graph->areaFgBlockedByProtection()?4:3;
                    snapshot_.fgAreaWantedFps=graph->areaFgActive()?gd.fgAreaRate().outputFps():0.0;snapshot_.fgAreaOutputFps=snapshot_.fgAreaWantedFps/graph->areaEvery();snapshot_.fgAreaReduced=graph->areaFgActive()&&graph->areaEvery()>1;
                    snapshot_.fgActive=options.fg&&(graph->xessEnabled()?presenter->xessActive()&&graphStats.fgGeneratedFrames>0:graph->fgEnabled()&&measured.flow.counters.fgReadyValid>0);
                    if((transaction||areaPrevious)&&backendRecoveryWarning.empty()&&nvidiaAdapter&&(!graph->xessEnabled()||presenter->xessActive()))snapshot_.backendWarning.clear();
                    areaPrevious.reset();
                    snapshot_.captureHalfRateSuggested=dedupActive&&contentDedup.suggestHalfRate();
                    snapshot_.flowPerf=graph->actualFlowPerf();snapshot_.contentFps=isCapture&&!legacyCadence&&dedupContent(options.settings.content)&&contentDedup.contentFps()>0?int(std::lround(contentDedup.contentFps())):out.measuredContentRate;
                    snapshot_.nrEvaluated=graphStats.nrEvaluateCount;snapshot_.nvofExecuted=graphStats.nvofExecuteCount;
                    snapshot_.captureReceived=captureStats.received;snapshot_.captureDropped=captureStats.dropped;snapshot_.captureFps=captureStats.callbackFps;snapshot_.captureReadAgeMs=captureStats.readAgeMs;snapshot_.captureAgeMs=liveScheduler?completed.ageMs:captureStats.frameAgeMs;snapshot_.captureAgeP95Ms=ageP95;
                    snapshot_.captureSampledBlack=captureStats.sampledBlack;
                    snapshot_.schedulingWaitP95Ms=waitP95;snapshot_.processCpuP95Ms=processCpuP95Ms;snapshot_.presentCpuP95Ms=presentP95;
                }
                loopTrace.mark("publishSnapshot");
                const auto gpuP95=[&](diagnostics::GpuStage stage){return gpuStageTimes[size_t(stage)].p95();};
                if(privateTrace&&diagnostics::privateFrameTraceActive()&&Clock::now()>=nextGpuClockPair){
                    // A GPU/host clock pair per queue once a second, so the analyzer can
                    // place GPU timestamps (chain ends, the present blit) on the host
                    // timeline. The host clock is steady_clock in 100 ns, as host100ns().
                    nextGpuClockPair=Clock::now()+std::chrono::seconds(1);
                    static const uint64_t qpf=[]{LARGE_INTEGER f{};QueryPerformanceFrequency(&f);return uint64_t(std::max<LONGLONG>(0,f.QuadPart));}();
                    const auto calibrate=[&](ID3D12CommandQueue* queue,const char* label){
                        uint64_t frequency=0,gpuStamp=0,cpuStamp=0;
                        if(!queue||!qpf||FAILED(queue->GetTimestampFrequency(&frequency))||!frequency||
                           FAILED(queue->GetClockCalibration(&gpuStamp,&cpuStamp)))return;
                        diagnostics::FrameTraceEvent event{};
                        event.host100ns=int64_t((cpuStamp/qpf)*10000000+(cpuStamp%qpf)*10000000/qpf);
                        event.session=runSessionId;event.kind=diagnostics::TraceKind::GpuClock;event.stage=label;
                        event.gpuBegin=gpuStamp;event.gpuEnd=gpuStamp;event.gpuFrequency=frequency;
                        diagnostics::recordPrivateFrame(event);
                    };
                    calibrate(ring.queue(),"graph");
                    calibrate(presenter?presenter->presentationQueue():nullptr,"present");
                }
                if(veyra::log::verboseFrameLogs()&&Clock::now()>=nextTimingLog){const auto [retained,overwritten]=Logger::instance().frameTraceSize();
                    veyra::log::info("frame-trace",std::format("retained={} capacity=8192 overwritten={} (records available in diagnostic preview)",retained,overwritten));}
                if(options.settings.multiplier>1&&Clock::now()>=nextTimingLog)
                    veyra::log::info("fg-validity",std::format("revision={} candidate={} valid={} invalid={} providerDisabled={} contentPolicy={} sourceTransportFps={} backend={} (invalid = disabled by the provider; no automatic content-rate/multiplier rewrite)",options.settings.revision,graphStats.fgSubmittedCandidates,graphStats.fgGeneratedFrames,graphStats.fgDisabledFrames,graphStats.fgProviderDisabled,int(options.settings.content),activeSource->info().averageFps,frameGenerationBackendName(options.settings.frameGenerationBackend)));
                if(!isCapture&&Clock::now()>=nextTimingLog){const double playbackSpeedNow=[&]{std::lock_guard lock(mutex_);return snapshot_.playbackSpeed;}();
                // present-deviation / output-queue are folded into the
                // player-timing line below (sweep E5); the separate lines stay
                // available under VEYRA_VERBOSE_FRAME_LOGS for old tooling.
                const auto dashboard=frameFlow->snapshot(host100ns(),false);
                if(veyra::log::verboseFrameLogs()){
                veyra::log::info("present-deviation",std::format("samples={} entryAbsP95Ms={:.3f} returnAbsP95Ms={:.3f} (one sample per actual submission; media-clock deviation, not scanout latency)",presentReturnDeviation.size(),presentEntryDeviation.p95(),presentReturnDeviation.p95()));
                veyra::log::info("output-queue",std::format("pendingFrames={} enhancementProcessingMs={:.3f} extraDelayEstimateMs={:.3f}",dashboard.pendingOutputFrames,dashboard.enhancementProcessing.mean.value_or(-1),dashboard.cpuTiming[size_t(diagnostics::CpuStage::EnhancementDelayEstimate)].mean.value_or(-1)));}
                uint64_t vramBudget=0,vramUsage=0;ctx.videoMemoryInfo(vramBudget,vramUsage);watchVram(vramUsage,vramBudget);
                veyra::log::info("player-timing",std::format("vramMiB={} budgetMiB={} revision={} decodeP95Ms={:.3f} graphSubmitP95Ms={:.3f} gpuReadyP95Ms={:.3f} presentP95Ms={:.3f} gpuColorP95Ms={:.3f} gpuSrP95Ms={:.3f} gpuFlowP95Ms={:.3f} gpuNrP95Ms={:.3f} gpuNrL1P95Ms={:.3f} gpuNrL2P95Ms={:.3f} gpuNrL3P95Ms={:.3f} gpuNrL4P95Ms={:.3f} gpuResidualP95Ms={:.3f} gpuFgBatchP95Ms={:.3f} gpuBlitP95Ms={:.3f} slotWaits={} slotWaitMs={:.3f} commandSubmits={} displaySubmits={} expiredGenerated={} previewSkipped={} playbackSpeed={:.3f} processed={} entryAbsP95Ms={:.3f} returnAbsP95Ms={:.3f} pendingFrames={} enhancementProcessingMs={:.3f}",vramUsage>>20,vramBudget>>20,options.settings.revision,decodeTimes.p95(),processCpuP95Ms,liveScheduler?completed.readyP95:gpuReadyTimes.p95(),presentP95,gpuP95(diagnostics::GpuStage::Color),gpuP95(diagnostics::GpuStage::Sr),gpuP95(diagnostics::GpuStage::Flow),gpuP95(diagnostics::GpuStage::Nr),gpuP95(diagnostics::GpuStage::NrLayer0),gpuP95(diagnostics::GpuStage::NrLayer1),gpuP95(diagnostics::GpuStage::NrLayer2),gpuP95(diagnostics::GpuStage::NrLayer3),gpuP95(diagnostics::GpuStage::Residual),gpuP95(diagnostics::GpuStage::FgBatch),gpuP95(diagnostics::GpuStage::Blit),slotWaitCount,slotWaitMilliseconds,commandSubmits,submitted,expired,measured.flow.counters.previewSkippedBeforeGraph,playbackSpeedNow,sourceFrames-statsSourceBase,presentEntryDeviation.p95(),lateP95Ms,dashboard.pendingOutputFrames,dashboard.enhancementProcessing.mean.value_or(-1)));nextTimingLog=Clock::now()+std::chrono::seconds(1);}
                if(isCapture&&Clock::now()>=nextTimingLog){
                    logFrameFlow(measured.flow,"active");
                    const auto rates=snapshot();
                    // Adapter memory every second: a long session that slowly runs out of video
                    // memory gets slower in every pass at once (field log 2026-10-01).
                    uint64_t vramBudget=0,vramUsage=0;ctx.videoMemoryInfo(vramBudget,vramUsage);watchVram(vramUsage,vramBudget);
                    veyra::log::info("frame-rate",std::format("revision={} gpuCompletedFps={:.2f} completedReal={} capture60To30={} rateSkipped={} presentSubmitFps={:.2f} windowMs=1000 vramMiB={} budgetMiB={} (not scanout FPS)",options.settings.revision,rates.fps,rates.processedCompleted,rates.captureHalfRate,rates.captureRateSkipped,rates.submissionFps.value_or(0),vramUsage>>20,vramBudget>>20));
                    if(isCapture&&dedupContent(options.settings.content)&&!legacyCadence){
                        const auto& st=contentDedup.stats();
                        veyra::log::info("content-dedup",std::format("revision={} mode={} observed={} kept={} repeats={} overlays={} held={} blind={} regular={} irregular={} contentFps={:.2f} maxShiftMs={:.2f} repeatMaxDiff={} repeatMaxOver={} newMinOver={} band={} (per second; a repeat has at most about 5 per million components of the whole picture beyond the band of the last new one, dropped before GPU work; overlays = off-beat small changes folded into the next game frame while FG is on; kept frames carry content timestamps)",
                            options.settings.revision,int(options.settings.content),st.observed-dedupLogged.observed,st.kept-dedupLogged.kept,st.repeats-dedupLogged.repeats,st.overlays-dedupLogged.overlays,st.held-dedupLogged.held,st.blind-dedupLogged.blind,
                            st.regular-dedupLogged.regular,st.irregular-dedupLogged.irregular,contentDedup.contentFps(),st.maxShiftMs,dedupRepeatMax8,dedupRepeatMaxOver,dedupNewMinOver==UINT64_MAX?0:dedupNewMinOver,pipeline::PictureReference::kBand8));
                        dedupLogged=st;dedupRepeatMax8=0;dedupRepeatMaxOver=0;dedupNewMinOver=UINT64_MAX;
                    }
                    if(liveScheduler&&options.fg&&host100ns()>=nextFgReasonLog){
                        nextFgReasonLog=host100ns()+10000000;
                        veyra::log::info("fg-reasons",std::format("revision={} admitted={} warmup={} fasterModel={} reduced={} settling={} cooling={} unsustainable={} lateShort={} late={} heldDryRun={} seeded={} shortPairs={} rejectionHold={} heldPairs={} costResets={} anchorResets={} (session totals; anchorResets = capture breaks that kept the FG cost model; seeded = rejected pairs that reseeded the history instead of skipping; short = pair < 3/4 of the content period; heldDryRun = pairs not run while real frames are shown without the FG phase)",
                            options.settings.revision,fgReasons[FgAdmitted],fgReasons[FgWarmup],fgReasons[FgFaster],fgReasons[FgReduced],fgReasons[FgSettling],fgReasons[FgCooling],
                            fgReasons[FgUnsustainable],fgReasons[FgLateShort],fgReasons[FgLate],fgReasons[FgDryRun],fgSeeded,fgShortPairs,fgRejectionHold.held(),fgHeldPairs,fgCostResets,fgAnchorResets));
                    }
                    // One source frame interval: NR or the whole frame above it means a dropped frame.
                    const double captureFrameBudgetMs=captureStats.callbackFps>1?1000.0/captureStats.callbackFps:1000.0/60.0;
                    veyra::log::info("capture-timing",std::format("revision={} received={} processed={} dropped={} callbackFps={:.2f} readAgeMs={:.3f} callbackToPresentReturnP95Ms={:.3f} processCpuP95Ms={:.3f} gpuReadyP95Ms={:.3f} schedulingWaitP95Ms={:.3f} presentCpuP95Ms={:.3f} gpuColorP95Ms={:.3f} gpuSrP95Ms={:.3f} gpuFlowP95Ms={:.3f} gpuNrP95Ms={:.3f} gpuNrL1P95Ms={:.3f} gpuNrL2P95Ms={:.3f} gpuNrL3P95Ms={:.3f} gpuNrL4P95Ms={:.3f} gpuNrMaxMs={:.3f} gpuReadyMaxMs={:.3f} gpuNrOverFrame={} gpuReadyOverFrame={} gpuResidualP95Ms={:.3f} gpuFgBatchP95Ms={:.3f} gpuBlitP95Ms={:.3f} slotWaits={} slotWaitMs={:.3f} commandSubmits={} displaySubmits={} expiredGenerated={} nr={} nvof={} generated={} historyResets={} presentationDrains={} presentationCompletedReal={} presentationSkippedGenerated={} presentationCancelledJobs={} singleGpuOwner=1 batchCapacity=2 (not HDMI-to-display latency)",options.settings.revision,captureStats.received,sourceFrames-statsSourceBase,captureStats.dropped,captureStats.callbackFps,captureStats.readAgeMs,ageP95,processCpuP95Ms,liveScheduler?completed.readyP95:gpuReadyTimes.p95(),waitP95,presentP95,gpuP95(diagnostics::GpuStage::Color),gpuP95(diagnostics::GpuStage::Sr),gpuP95(diagnostics::GpuStage::Flow),gpuP95(diagnostics::GpuStage::Nr),gpuP95(diagnostics::GpuStage::NrLayer0),gpuP95(diagnostics::GpuStage::NrLayer1),gpuP95(diagnostics::GpuStage::NrLayer2),gpuP95(diagnostics::GpuStage::NrLayer3),gpuStageTimes[size_t(diagnostics::GpuStage::Nr)].max(),liveScheduler?liveReady.max():gpuReadyTimes.max(),
                        gpuStageTimes[size_t(diagnostics::GpuStage::Nr)].countAbove(captureFrameBudgetMs),liveScheduler?liveReady.countAbove(captureFrameBudgetMs):gpuReadyTimes.countAbove(captureFrameBudgetMs),
                        gpuP95(diagnostics::GpuStage::Residual),gpuP95(diagnostics::GpuStage::FgBatch),gpuP95(diagnostics::GpuStage::Blit),slotWaitCount,slotWaitMilliseconds,commandSubmits,submitted,expired,graphStats.nrEvaluateCount,graphStats.nvofExecuteCount,graphStats.fgGeneratedFrames,historyResets.load(),presentationDrains.load(),presentationCompletedReal.load(),presentationSkippedGenerated.load(),presentationCancelledJobs.load()));
                    nextTimingLog=Clock::now()+std::chrono::seconds(1);
                }
                loopTrace.mark("periodicLogs");
                if(privateTrace)loopTrace.recordPrivate(runSessionId,out.batch);
            }
        }while(false);
    }catch(const std::exception& e){
        veyra::log::error("engine",std::format("{} (engine run loop)",e.what()));
        status(L"引擎异常，请查看诊断",true);failed=true;}
    (void)failed;
#ifdef VEYRA_ENABLE_REMOTEPLAY
    {std::lock_guard lock(mutex_);
        if(activeRemote_==remote){
            lastRemoteEndStatus_=remotePlayEndStatusLocked();lastRemoteEndStatus_.canEnd=false;lastRemoteEndStatus_.connected=false;
            if(lastRemoteEndStatus_.disconnected&&snapshot_.sessionId==activeRemoteSessionId_)snapshot_.transport=TransportState::Empty;
            activeRemote_.reset();
        }
    }
    if(remote)remote->close();
#endif
#ifdef VEYRA_ENABLE_MOONLIGHT
    {std::lock_guard lock(mutex_);activeMoonlight_.reset();}
    if(moon)moon->close();
#endif
#ifdef VEYRA_ENABLE_XBOX
    {std::lock_guard lock(mutex_);activeXbox_.reset();}
    if(xb)xb->close();
#endif
    // Each step is logged: a session that stopped responding after a remote
    // play failure left "graph shutdown complete" as its last line.
    capturePreparation.cancel();
    audioPipe.stopThread();audio.shutdown();veyra::log::info("engine","teardown: audio stopped");
    ring.drainQueue();presenter->close();
    if (auto result = liveScreenshot.finish()) publishScreenshot(*result);
    graph->shutdown();recentGraphCache.evict("session-close");
    veyra::log::info("engine","teardown: closing sources");
    if(captureDriver)captureDriver->close();
    screenSource.close();source.close();av_frame_free(&cachedFrame);av_frame_free(&imageFrame);
    veyra::log::info("engine",captureDriver?"teardown: capture detached; driver cleanup requested":"teardown: sources closed");
    capturePreparation.finish(capturePreviewWindow);
    pipeline::LmxxfNrBackend::releaseParked("session-close");
    (void)coreCache.close();
    if(gpuFailureAwaitingRemoval){
        // Usually the drain above already waited for the reset; allow it a little longer.
        uint32_t removed=0;bool alive=ctx.checkDeviceAlive(removed);
        for(int i=0;alive&&i<20&&!stop_;++i){Sleep(100);alive=ctx.checkDeviceAlive(removed);}
        if(!alive)ctx.reportDeviceFailure("live-presentation-failed-at-teardown");
        else veyra::log::warn("gpu-failure","device still not removed at teardown; no DRED report available");
    }
    gpu->shutdown();
    {std::lock_guard lock(mutex_);snapshot_.running=false;snapshot_.hdrOutput=false;snapshot_.audioEndpointRecovering=false;snapshot_.audioRebuffering=false;
        snapshot_.captureRecovering=false;snapshot_.captureReconnectAttempts=0;snapshot_.captureDriverWaitMs=0;}
    CoUninitialize();
}
}
