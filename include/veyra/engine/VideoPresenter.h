#pragma once
#include "veyra/engine/PresentTearingDetector.h"
#include "veyra/diagnostics/GpuTimer.h"
#include "veyra/gfx/PresentSink.h"
#include <dxgi1_6.h> // DXGI_HDR_METADATA_HDR10 (custom: HDR static metadata)
#include "veyra/pipeline/GpuPassUtils.h"
#include "veyra/pipeline/FramePacket.h" // custom: pipeline::DoviFrameInfo
#include "veyra/engine/PreviewView.h"
#include "veyra/engine/HdrOutputTuning.h"
#include "veyra/pipeline/ContentPeakDetect.h" // content-peak detection (hdr-compute-peak)
#include "veyra/pipeline/DoviEnhancedCurve.h"
#include "veyra/gfx/CommandSlotRing.h"
#include "veyra/gfx/ReflexSession.h"
#include "veyra/gfx/NvidiaVrr.h"
#include "veyra/engine/PresentationSettings.h"
#include "veyra/engine/PresentCapture.h"
#include "veyra/engine/ConsoleAimReadback.h"
#include "veyra/engine/DisplayStateService.h"
#include "veyra/engine/FullscreenFrameStats.h"
#include "veyra/engine/GpuOverlayPass.h"
#include <chrono>
#include <array>
#include <optional>
namespace veyra::gfx { class D3D12DeviceContext; class CommandSlotRing; }
namespace veyra::pipeline { class EnhanceGraph; }
namespace veyra::sink { struct RgbaImage; }
namespace veyra::engine {
class VideoPresenter {
public:
    // Live recording hook; the object must outlive every present() call.
    void setCapture(PresentCapture* capture){capture_=capture;}
    // Shared refresh/VRR states (the engine's); must outlive the presenter.
    void setDisplayStates(DisplayStateService* states){displayStates_=states;}
    // Shared display overlay mailboxes (subtitles + GameSub HUD); must outlive the presenter.
    void setOverlays(OverlayStack* overlays){overlays_=overlays;}
    ~VideoPresenter(){close();}
    // mediaClockPaced: the owner already waits on a media clock before each
    // source (file playback). Retained for diagnostics; XeLL low latency must
    // stay enabled or the provider refuses generation (result -15).
    struct PreparedOpening {
        pipeline::GraphicsPass blit;
        pipeline::ComputePass motion;
        std::array<Microsoft::WRL::ComPtr<ID3D12Resource>,2> motionTextures;
        pipeline::ComputePass amdObjectDepth;
        std::array<Microsoft::WRL::ComPtr<ID3D12Resource>,2> amdObjectDepthTextures;
        std::unique_ptr<gfx::XessPresenter> xess;
    };
    // CPU/driver pipeline creation only. The rendering owner still opens and
    // attaches the swapchain to the window after the graph is ready.
    static bool prepareOpening(gfx::D3D12DeviceContext&,pipeline::EnhanceGraph&,PreparedOpening&);
    bool open(gfx::D3D12DeviceContext&, HWND, pipeline::EnhanceGraph&, bool captureCompatible=false,
              bool mediaClockPaced=false,std::unique_ptr<PreparedOpening> prepared={},HWND temporarySurface=nullptr);
    bool present(gfx::D3D12DeviceContext&,gfx::CommandSlotRing&,pipeline::EnhanceGraph&,unsigned slot,bool generated,bool referencesValid=true,int comparison=0,bool baseReference=false,float split=.5f,pipeline::FrameIdentity identity={},PreviewView view={},int64_t sourcePts100ns=-1,bool retainUnchanged=false,std::optional<int64_t> displaySlotOffset100ns=std::nullopt);
    // P1 (deep-perf 2026-11-30): record and submit a GPU-ready frame's present blit
    // into the current back buffer ahead of its deadline; the matching present() then
    // only flips. The blit used to start 1.7-2 ms after the deadline whenever a VFG
    // job held the GPU. Same commands, same buffer: only their time moves. Returns
    // false (nothing done) when not eligible: no independent presentation queue,
    // XeSS, comparison, a recording/camera tap, Dolby Vision or
    // HDR10+ dynamic metadata, a pending resize or move, or no DXGI capacity yet.
    // A prepared frame that is not presented next is simply re-blitted over (no
    // Present happened). VEYRA_TEST_NO_PREBLIT=1 turns it off.
    bool prepareAhead(gfx::D3D12DeviceContext&,gfx::CommandSlotRing&,pipeline::EnhanceGraph&,unsigned slot,bool generated,bool referencesValid,int comparison,bool baseReference,float split,pipeline::FrameIdentity identity,PreviewView view,int64_t sourcePts100ns);
    void dropPrepared(){prepared_.valid=false;}
    bool preparedBlitComplete() const;
    bool orderGraphAfterPreblit(ID3D12CommandQueue* nextGraphQueue);
    uint64_t preblitPrepared()const{return preblitPrepared_;}
    uint64_t preblitFlips()const{return preblitFlips_;}
    uint64_t preblitDiscards()const{return preblitDiscards_;}
    void close();
    // Owner-thread graph replacement boundary. Native DXGI remains attached to
    // its HWND; provider-owned presentation must be shut down before its graph.
    bool prepareGraphChange();
    // Explicit lifecycle regression: simulate an overlay retaining the chain.
    Microsoft::WRL::ComPtr<IDXGISwapChain3> swapChainForTest()const{return sink_.swapChain();}
    // Present-sink providers (XeSS) block inside Present while pacing
    // their generated frames. A helper-thread Present was tried on
    // 2026-09-22 (X3): the provider then estimated its period from the
    // longer hand-off intervals and the source rate fell 51 -> 24/s at 44%
    // GPU. The synchronous call stays; see FG_INDEPENDENT_REPAIR_EXECUTION.
    // stallUs > 0: a live source; a driver low-latency Sleep longer than this,
    // repeatedly, ends NVIDIA Low Latency for the session (ReflexSession).
    bool beginSourceInput(uint64_t stallUs=0);
    bool beginSourceProcessing();
    void sourceProcessed(pipeline::FrameIdentity);
    // Custom: Dolby Vision level-1 brightness of the source frame that is about
    // to be presented. The owner thread sets it after the frame leaves the
    // graph and before present(); an invalid value means "no RPU", which keeps
    // the follow path from changing anything.
    void setFrameDovi(const pipeline::DoviFrameInfo& d){latestDovi_=d;}
    const pipeline::DoviFrameInfo& frameDovi() const {return latestDovi_;}
    PresentationSettings configurePresentation(gfx::D3D12DeviceContext&,PresentationSettings,bool fg,std::wstring& status);
    bool presentationReady(){return sink_.presentationReady();}
    void markPresentationReady(){sink_.markPresentationReady();}
    bool occluded() const { return sink_.occluded(); }
    bool probeOccluded() { return sink_.probeOccluded(); }
    uint64_t presentationFenceTarget() const { return presentationQueue_ ? presentationRing_.lastSignaledValue() : 0; }
    uint64_t presentationFenceCompleted() const { return presentationFence_ ? presentationFence_->GetCompletedValue() : 0; }
    HANDLE latencyHandle()const{return sink_.latencyHandle();}
    gfx::PresentSink::RefreshGrid refreshGrid()const{return sink_.refreshGrid();}
    int64_t confirmedOrderedPresentVblank() const {return sink_.confirmedOrderedPresentVblank();}
    void setEarlyReleaseActive(bool active){sink_.setEarlyReleaseActive(active);}
    void resetScanoutPace(){sink_.resetScanoutPace();}
    gfx::ScanoutTelemetry scanoutTelemetry()const{return sink_.scanoutTelemetry();}
    double displayedFps()const{return displayedFps_;}
    uint64_t lastScanoutDrops()const{return lastScanoutDrops_;}
    uint64_t lastScanoutRepeats()const{return lastScanoutRepeats_;}
    bool waitPresentationReady(unsigned ms){return sink_.waitPresentationReady(ms);}
    bool recoverPresentationCapacity(){return sink_.recoverPresentationCapacity();}
    uint64_t beginReflex(){const auto id=reflexInputFrame_;reflexInputFrame_=0;reflex_.renderStart(id);return id;}
    void endReflex(uint64_t id){reflex_.renderEnd(id);}
    void cancelReflexInput(){if(reflexInputFrame_)reflex_.mark(reflexInputFrame_,1);reflexInputFrame_=0;}
    void reflexFrame(uint64_t id){reflexFrame_=id;}
    // True while XeSS owns Present: the low-latency queue and the output
    // cap cannot reach provider-generated frames, so the UI greys them out.
    bool providerOwnedPresentation()const{return providerOwnedPresentation_;}
    // Native presentation has its own command ring and a GPU-side producer
    // fence wait. XeSS shares the graph ring and must not re-enter it.
    bool independentQueue()const{return presentationQueue_!=nullptr;}
    ID3D12CommandQueue* presentationQueue()const{return presentationQueue_.Get();}

    bool reflexActive()const{return reflex_.active();}
    bool reflexDisablePending()const{return reflex_.disablePending();}
    bool reflexFailed()const{return reflex_.failed();}
    bool reflexStalled()const{return reflex_.stalled();}
    // Host time (steady clock, 100 ns) of the last swap-chain Present call, taken
    // just before it as RTSS and PresentMon do: the 1% low counts these, not
    // returns, whose spacing also carries the call's own 0.2-0.6 ms jitter.
    int64_t lastPresentCallHost100ns()const{return lastPresentCallHost100ns_;}
    bool pacingActive()const{return sink_.pacingActive();}
    uint64_t generation()const{return generation_;}
    // Explicit integration-test capture only; never called by playback/export.
    bool readPresentedFrameForTest(gfx::D3D12DeviceContext&,gfx::CommandSlotRing&,sink::RgbaImage&);
    // A visible HDR panel can request sparse GPU statistics. No pixel readback.
    void observeHdrCoverage(bool on){probeObserved_=on;if(!on)liveCoverage_={};}
    const HdrCurveCoverage& liveCurveCoverage() const { return liveCoverage_; }
    // Test-only buffer reference for lossless HDR readback. Drains the private
    // queue; caller drains the shared queue and releases before resize/close.
    Microsoft::WRL::ComPtr<ID3D12Resource> presentedResourceForTest();
    uint64_t submittedCount() const {return sink_.presentCount();}
    uint64_t consumerFenceValue(uint64_t sharedValue)const{return presentationQueue_?presentationRing_.lastSignaledValue():sharedValue;}
    double cpuWaitMilliseconds(const gfx::CommandSlotRing& shared)const{return presentationQueue_?presentationRing_.cpuWaitMilliseconds():shared.cpuWaitMilliseconds();}
    uint64_t xessGeneratedCount() const {return sink_.xess()?sink_.xess()->generatedCount():0;}
    uint64_t xessPresentedCount() const {return sink_.xess()?sink_.xess()->presentedCount():0;}
    bool xessActive() const {return sink_.xess()!=nullptr;}
    uint32_t xessMaxInterpolatedFrames() const {return sink_.xess()?sink_.xess()->maxInterpolatedFrames():0;}
    bool xessFailed() const {return xessFailed_;}
    // Sustained under-rate may suppress SDK-owned XeSS-FG generation over a
    // stable interval (xefgSwapChainSetEnabled); re-enabling goes through the
    // per-frame history reset, never a per-frame toggle.
    void setXessGenerationSuppressed(bool v){xessGenerationSuppressed_=v;}
    bool xessGenerationSuppressed() const {return xessGenerationSuppressed_;}
    // Monitor refresh for the live output budget and 跟随显示器, from the shared
    // DisplayStateService. It is read again only on events: a new presentation
    // chain, the window moving to another monitor, a display change or
    // 重新检测, and one VRR confirmation (vrrConfirmAt_); never on a timer.
    // This accessor never waits on QueryDisplayConfig or NVIDIA's driver calls.
    double displayRefreshHz();
    // Variable refresh state of that monitor (NVIDIA only), read with it.
    gfx::VrrState displayVrr()const{return vrr_;}
    // The driver can already be running G-SYNC without an in-app request.
    // Preserve application-generated frames in the one-deep VRR flip queue.
    static bool vrrSyncWanted(const PresentationSettings& requested,const gfx::VrrState& vrr,bool appFg){
        if(requested.display!=DisplaySync::Automatic)return false;
        const bool driverGsync=appFg&&!vrr.amd&&vrr.known&&(vrr.inVrrMode||vrr.enabled);
        const bool requestedVrr=requested.variableRefresh&&gfx::vrrPresentationAvailable(vrr)&&gfx::vrrLevel(vrr)>=3;
        return driverGsync||requestedVrr;
    }
    bool vrrSync()const{return vrrSync_;}
    TearingHint tearingHint()const { return tearingHint_; }
    int displayCompositionMode()const{return displayCompositionMode_;}
    bool videoWindowOccluded();
    // Present -> scanout P95 of the last ~1 s display sample (VSync and Automatic DXGI
    // presents, at least 10 samples), -1 unknown. For the GPU overload guard (D1).
    double displayScanoutP95Ms()const{return displayScanoutP95Ms_;}
    void setFullscreenFrameStats(int corner){
        if(frameStatsCorner_!=corner){frameStatsCorner_=corner;prepared_.valid=false;}
    }
    bool frameStatsNeedsUpdate() const {
        return frameStatsCorner_>=0&&frameStats_.needsUpdate();
    }
    void updateFrameStats(std::optional<double> fps,std::optional<double> low){
        if(frameStatsCorner_>=0)frameStats_.update(fps,low);
    }
    void updateFrameStats(std::optional<double> submitFps,std::optional<double> scanoutFps,std::optional<double> scanoutLow){
        if(frameStatsCorner_>=0)frameStats_.update(submitFps,scanoutFps,scanoutLow);
    }
    diagnostics::GpuSample blitTiming(ID3D12Fence* f,uint64_t revision=0,uint64_t epoch=0){gpuTimer_.collect(presentationFence_?presentationFence_.Get():f);if((revision&&gpuTimer_.last().identity.settingsRevision!=revision)||(epoch&&gpuTimer_.last().identity.epoch!=epoch)){diagnostics::GpuSample pending;pending.state=diagnostics::SampleState::Pending;return pending;}return gpuTimer_.last().gpu[size_t(diagnostics::GpuStage::Blit)];}
    // Application-side frame-generation timing for present-sink backends
    // (XeSS): the copies, barriers and provider prepare work recorded on
    // our list. collect() is idempotent, so this is safe alongside blitTiming.
    diagnostics::GpuSample fgTiming(ID3D12Fence* f,uint64_t revision=0,uint64_t epoch=0){gpuTimer_.collect(f);if((revision&&gpuTimer_.last().identity.settingsRevision!=revision)||(epoch&&gpuTimer_.last().identity.epoch!=epoch)){diagnostics::GpuSample pending;pending.state=diagnostics::SampleState::Pending;return pending;}return gpuTimer_.last().gpu[size_t(diagnostics::GpuStage::FgBatch)];}
std::vector<diagnostics::GpuFrameTiming> takeGpuTimings(ID3D12Fence* fence){gpuTimer_.collect(presentationFence_?presentationFence_.Get():fence);return gpuTimer_.takeCompleted();}
void recordGpuTimings(){gpuTimer_.recordCompleted();}
private:
    // Custom: HDR10 static metadata for the display (MaxCLL / MaxFALL / mastering
    // peak). Sent only when it changes, and cleared when the HDR10 path stops.
    void applyHdrMetadata(pipeline::EnhanceGraph& graph,const HdrMetadataSettings& metadata,const HdrCurveSettings& resolvedCurve,pipeline::FrameIdentity identity);
    bool metadataSent_=false,metadataDirty_=false;
    // The source's mastering/CLL values are absent on many frames; holding the last
    // real value keeps the reported metadata steady instead of flapping to the
    // fallback (which re-sent it on nearly every frame).
    HdrSourceMetadata sourceMetadata_{};
    gfx::PresentSink::DisplayPeakInfo hdrPeakInfo_{};
    std::chrono::steady_clock::time_point metadataAttempt_{};
    DXGI_HDR_METADATA_HDR10 lastMetadata_{};
    gfx::ReflexSession reflex_;
    uint64_t reflexFrame_=0,reflexInputFrame_=0,generation_=0;
    int64_t lastPresentCallHost100ns_=0;
    int displayCompositionMode_=-1;
    double displayScanoutP95Ms_=-1;
    double displayedFps_=-1.0;
    uint64_t lastScanoutDrops_=0,lastScanoutRepeats_=0;
    bool providerOwnedPresentation_=false;
    PresentCapture* capture_=nullptr;
    std::unique_ptr<ConsoleAimReadback> contentReadback_;
    Microsoft::WRL::ComPtr<ID3D12CommandQueue> presentationQueue_;
    Microsoft::WRL::ComPtr<ID3D12Fence> presentationFence_;
    HANDLE presentationEvent_=nullptr;
    gfx::CommandSlotRing presentationRing_;
    diagnostics::GpuTimer gpuTimer_;
    gfx::PresentSink sink_;
    bool ensureAdaptivePasses(gfx::D3D12DeviceContext&,pipeline::EnhanceGraph&);
    pipeline::GraphicsPass pass_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> adaptiveBlit_;
    pipeline::ComputePass adaptiveMotionPass_;
    bool adaptivePassesAttempted_=false;
    pipeline::ComputePass presentMotionPass_;
    std::array<Microsoft::WRL::ComPtr<ID3D12Resource>,2> presentMotion_;
    pipeline::ComputePass amdObjectDepthPass_;
    std::array<Microsoft::WRL::ComPtr<ID3D12Resource>,2> amdObjectDepth_;
    bool amdObjectDepthEnabled_=false;
    int amdObjectDepthView_=-1;
    PreviewView previousXessView_{};
    unsigned previousXessWidth_=0,previousXessHeight_=0;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtvs_;
    // One bounded GPU-only composition surface, shared by sequential lists on
    // the presentation queue. Recreated only after that queue has drained.
    Microsoft::WRL::ComPtr<ID3D12Resource> compositeTarget_;
    Microsoft::WRL::ComPtr<ID3D12Resource> exclusionUiTarget_,exclusionHudlessTarget_;
    bool exclusionUiEnabled_=false;
    bool copyBeforePresent_=false,copyEligible_=false;
    unsigned inc_=0;
    // 7 counters, not 5: the content-peak histogram needs its own sample count
    // (stats[6]) next to the coverage counters, and the DV whole-picture guard adds
    // an overflow tally (stats[5]). The shader writes all seven, so the readback
    // buffer has to cover them - a short buffer would be an out-of-range write.
    static constexpr unsigned kProbeWidth=64,kProbeHeight=36,kProbeStatsBytes=7*sizeof(uint32_t);
    // Content-peak histogram: one uint per PQ bucket, written by the same probe
    // dispatch that fills stats[]. 256 bins over the full PQ range; the sampler only
    // gathers 64x36 samples, so a coarser grid would make the percentile meaningless.
    static constexpr unsigned kPeakHistogramBins=256;
    static constexpr unsigned kPeakHistogramBytes=kPeakHistogramBins*sizeof(uint32_t);
    pipeline::ComputePass probePass_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> probeCpuViews_;
    Microsoft::WRL::ComPtr<ID3D12Resource> probeStats_,probeReadback_;
    uint64_t probeFenceValue_=0;
    bool probePending_=false,probeObserved_=false,probeFailed_=false;
    HdrCurveSettings probeCurve_{};
    pipeline::FrameIdentity probeIdentity_{};
    std::chrono::steady_clock::time_point probeNext_{};
    HdrCurveCoverage liveCoverage_{};
    // Custom: Dolby Vision level 1 for the frame being presented. Purely
    // additive: the blit uses it only when the follow switch is on.
    pipeline::DoviFrameInfo latestDovi_{};
    // Custom (2026-12-01): CB1's per-pixel highlight expansion.
    //
    // The plan is built per frame from the same smoothed L1 the knee uses, eased by
    // CB1's bounded transition, and uploaded as 257 floats just before the blit.
    pipeline::DoviExpansionPlan doviPlan_{}, doviPreviousPlan_{};
    bool doviPlanTemporal_ = false;
    std::chrono::steady_clock::time_point doviPlanStamp_{};
    // One small upload buffer per frame queued. The slot count must cover the
    // deepest command ring: presentationRing_ queues 3 lists, the XeSS sharedRing
    // queues 16. Four slots covered the first path only - on the XeSS path a frame
    // four back can still be in flight, so rewriting its slot changed the table a
    // GPU-side frame was about to read (wrong-scene gate, visible as flicker).
    // 17 = 16 + 1 so a slot is never rewritten while its previous user is running.
    static constexpr unsigned kDoviTableSlots = 17;
    // 1280 bytes: 257 expansion entries (1040 bytes) padded to a float4 multiple.
    // The slot stride must be a multiple of 256 because a root CBV's address is a
    // constant-buffer address and D3D12 requires
    // D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT (256) for it - a 1344 stride
    // left slots 1..3 misaligned, which NVIDIA tolerates but GCN/RDNA and Intel do
    // not (they drop the low address bits).
    static constexpr unsigned kDoviTableSlotBytes = 1536;  // 6 * 256
    static constexpr unsigned kDoviTableFloatsPerSlot = kDoviTableSlotBytes / sizeof(float);
    static_assert(kDoviTableSlotBytes % 256 == 0, "root CBV needs 256-byte placement alignment");
    Microsoft::WRL::ComPtr<ID3D12Resource> doviTable_;
    float* doviTableMapped_ = nullptr;
    unsigned doviTableSlot_ = 0, doviTableBound_ = 0;
    // True when the last present actually put the table on the GPU. Reported in the
    // trace so "expansion requested but never applied" stays diagnosable.
    bool doviExpansionLive_ = false;
    // CB1's whole-picture expansion guard. The coverage probe reports how many of
    // its samples exceed the envelope max(M,T); a non-zero count turns the
    // expansion off for the WHOLE frame, because CB1 forbids a per-pixel mixture of
    // expanded and unexpanded content ("There is no per-pixel mixture of expanded
    // and unexpanded content"). Reset to "allow" whenever the probe is not running,
    // so a missing probe never freezes the expansion off.
    uint32_t doviGuardOverflow_ = 0;
    uint32_t doviGuardSamples_ = 0;
    // Content peak detection (mpv's hdr-compute-peak).
    //
    // The display peak answers "how bright can this panel go" and is set once.
    // The content peak answers "how bright is this scene" and is measured per
    // probe; the engine takes the smaller of the two as the curve's reference, so
    // a dim film is no longer tone-mapped against a ceiling it never approaches.
    Microsoft::WRL::ComPtr<ID3D12Resource> peakHistogram_;
    Microsoft::WRL::ComPtr<ID3D12Resource> peakHistogramReadback_;
    pipeline::ContentPeakDetector contentPeak_{};
    // Last measured scene peak, nit. 0 = not measured / disabled.
    double contentPeakNits_ = 0.0;
    bool contentPeakKnown_ = false;
    // Last value that got a log line, so the probe log stays readable.
    double contentPeakLoggedNits_ = 0.0;
    // One-shot flag for the "dynamic metadata wins" verdict.
    bool contentPeakSkippedLogged_ = false;
    bool ensureDoviTable(ID3D12Device*);
    // Exponential smoothing for the follow inputs. A sliding window was used here
    // first and was wrong: halving a running sum and its integer count keeps the
    // ratio only when the count is even, so on odd counts the average gained a
    // fraction each time the window overflowed and drifted above every input it had
    // seen - a peak reading of 1.11 after inputs capped at 1.0. EMA has no such
    // accumulation and a reset path for scene cuts.
    double avgEma_=0.0; bool avgEmaSeeded_=false;
    double peakEma_=0.0; bool peakEmaSeeded_=false;
    // Custom: the knee also runs through clamp() and min(user); those flatten or
    // step, so a smoothed input can still reach the blit as a jump. The value that
    // actually ships is smoothed here too.
    float smoothedStartNits_=0.0f;
    bool ensureCoverageProbe(ID3D12Device*);
    void publishLiveCoverage(const HdrCurveSettings&,pipeline::FrameIdentity);
    unsigned lastBuffer_=0;bool hasPresented_=false;
    struct RetainedFrame {
        ID3D12Fence* producer=nullptr;
        uint64_t fence=0;
        unsigned slot=0,width=0,height=0;
        bool generated=false,referencesValid=false,baseReference=false,visible=false;
        int comparison=0;float split=.5f;
        PreviewView view{};
        pipeline::FrameIdentity identity{};
        HMONITOR monitor=nullptr;
        HdrCurveSettings displayCurve{};
        int frameStatsCorner=-1;
        uint64_t subtitleSerial=0,gameSubSerial=0,danmakuSerial=0;
        float hdrOverlayNits=203.0f;
        bool operator==(const RetainedFrame&)const=default;
    };
    std::optional<RetainedFrame> retainedFrame_;
    // P1: one frame whose blit is already submitted into backBuffer, waiting to flip.
    struct PreparedFrame {
        bool valid=false;
        unsigned slot=0;bool generated=false,referencesValid=false,baseReference=false;
        int comparison=0;float split=.5f;
        pipeline::FrameIdentity identity{};
        PreviewView view{};               // as requested, before pixel alignment
        int64_t pts=-1;
        unsigned width=0,height=0,sinkWidth=0,sinkHeight=0;
        uint32_t backBuffer=0;
        uint64_t generation=0,reflexFrame=0;
        HMONITOR monitor=nullptr;
        RetainedFrame retained{};
        uint64_t blitFence=0;
        bool observeContent=false;
    };
    PreparedFrame prepared_{};
    uint64_t lastPreblitFence_=0,orderedPreblitFence_=0;
    ID3D12CommandQueue* orderedPreblitQueue_=nullptr;
    uint64_t preblitPrepared_=0,preblitFlips_=0,preblitDiscards_=0;
    bool windowInMotion()const;
    std::chrono::steady_clock::time_point regionCheckedAt_{};
    bool windowOccluded_=false;
    bool presentImpl(gfx::D3D12DeviceContext&,gfx::CommandSlotRing&,pipeline::EnhanceGraph&,unsigned slot,bool generated,bool referencesValid,int comparison,bool baseReference,float split,pipeline::FrameIdentity identity,PreviewView view,int64_t sourcePts100ns,bool retainUnchanged,bool prepareOnly,std::optional<int64_t> displaySlotOffset100ns=std::nullopt);
    bool preparedStillCurrent();
    bool finishPresent(gfx::D3D12DeviceContext&,gfx::CommandSlotRing& ring,std::chrono::steady_clock::time_point presentStart,double slotWaitStart,
                       bool resized,std::chrono::steady_clock::time_point resizeEnd,std::chrono::steady_clock::time_point beginEnd,
                       uint64_t reflexFrame,bool generated,pipeline::FrameIdentity identity,bool observePresent,const RetainedFrame& retained,
                       unsigned backBufferIndex,bool prepared,bool retainDisplaySlot,bool observeContent);
    HWND window_=nullptr;
    HWND temporarySurface_=nullptr;
    ID3D12Device* presentationDevice_=nullptr;
    DXGI_FORMAT presentationFormat_=DXGI_FORMAT_UNKNOWN;
    bool captureCompatible_=false;
    std::chrono::steady_clock::time_point lastResize_{};
    unsigned viewWidth_=0,viewHeight_=0;
    HMONITOR bufferMonitor_=nullptr;
    unsigned monitorWidth_=0,monitorHeight_=0;
    std::chrono::steady_clock::time_point nextCostLog_{};
    std::chrono::steady_clock::time_point scanoutSampleAt_{};
    PresentTearingDetector tearingDetector_;
    TearingHint tearingHint_ = TearingHint::None;
    DisplaySync scanoutSync_ = DisplaySync::Automatic;
    bool scanoutFullscreen_ = false;
    std::chrono::steady_clock::time_point lastXessFrame_{};
    pipeline::FrameIdentity lastXessIdentity_{};
    int64_t lastXessPts100ns_=-1;
    bool xessWasEnabled_=false;
    bool xessFailed_=false;
    bool xessGenerationSuppressed_=false;
    HMONITOR refreshMonitor_=nullptr;double refreshHz_=0;gfx::VrrState vrr_{};bool refreshQueried_=false,vrrSync_=false;
    DisplayStateService* displayStates_=nullptr;
    uint64_t displayStateSerial_=0,displayGeneration_=0,observedDisplayGeneration_=0;
    // VRR presentation may start or stop after it is requested or when the
    // window enters/leaves fullscreen: one forced query 3 s after that settles.
    std::optional<std::chrono::steady_clock::time_point> vrrConfirmAt_;
    void startDisplayState();
    void applyDisplayState(const DisplayState&);
    bool currentVrrActive()const{return vrr_.enabled||vrr_.inVrrMode;}
    uint32_t xessInputId_=0;
    struct XessWork {pipeline::FrameIdentity identity{};uint32_t id=0;};
    std::array<XessWork,4> xessWork_{};
    size_t xessWorkPosition_=0;
    bool refresh(ID3D12Device*);
    bool ensureXessUiSurfaces(ID3D12Device*,D3D12_RESOURCE_DESC);
    OverlayStack* overlays_=nullptr;
    GpuOverlayCompositor overlayCompositor_;
    FullscreenFrameStats frameStats_;
    int frameStatsCorner_=-1;
    bool xessFrameStatsFailed_=false;
    bool highQualityScaling_=true;
    std::array<ID3D12Resource*,4> boundComparisonRefs_{};
};
}
