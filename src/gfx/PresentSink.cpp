#include "veyra/gfx/PresentSink.h"
#include "veyra/gfx/PresentationHooks.h"
#include "veyra/gfx/EdidPeak.h"
#include "veyra/gfx/EdidSource.h"

#include <windows.h>
#include <d3d12sdklayers.h>
#include <dxgi1_6.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <mutex>
#include <share.h>
#include <thread>
#include <vector>

#include "veyra/Log.h"
#include "veyra/diagnostics/CpuStallTrace.h"
#include "veyra/engine/PresentLatency.h"
#include "veyra/diagnostics/PresentCallTrace.h"

namespace veyra::gfx {

namespace {

const wchar_t* kWindowClassName = L"VeyraPresentSink";


} // namespace

bool PresentSink::hdrDisplayActive(HWND window){
    return queryHdrDisplayActive(window).value_or(false);
}

namespace {
PresentSink::DisplayPeakInfo peakOf(const DXGI_OUTPUT_DESC1& desc){
    PresentSink::DisplayPeakInfo info{};
    if(!std::isfinite(desc.MaxLuminance)||desc.MaxLuminance<100.0f||desc.MaxLuminance>10000.0f)return info;
    info.peakNits=unsigned(std::lround(desc.MaxLuminance));
    info.fullFrameNits=std::isfinite(desc.MaxFullFrameLuminance)&&desc.MaxFullFrameLuminance>0
        ?unsigned(std::lround(std::min(desc.MaxFullFrameLuminance,10000.0f))):0;
    info.minNits=std::isfinite(desc.MinLuminance)&&desc.MinLuminance>=0?desc.MinLuminance:0;
    info.valid=info.peakNits>0;
    // A full-scale peak paired with an idealised black is a ceiling declaration, not a
    // measurement (see DisplayPeakInfo::plausible). Kept from the custom branch; the
    // upstream refactor moved the parsing into this helper and the field would otherwise
    // stay false forever.
    info.plausible=info.valid&&!(info.peakNits>=4000&&info.minNits<0.01);
    return info;
}

// 2026-12-01: prefer the panel's own EDID declaration over DXGI.
//
// DXGI's MaxLuminance is unusable while HDR is on: the driver ignores the EDID and
// fills full scale. Measured on this machine - XGIMI TV and LG TV (HDR on) both
// answered 10000/10000 with a 0.0000 black, while the one HDR-off display answered
// 270/270/0.5, i.e. its real capabilities. WinRT's
// DisplayMonitor.MaxLuminanceInNits() is no help either: all three displays returned
// 0. The CTA-861 "Desired Content Max Lum" field is then the only truthful number,
// and for the XGIMI it is 446 nit.
//
// Order: EDID declaration → DXGI when it looks real (< 4000) → nothing, so the
// caller's own default applies.
void applyEdidPeak(HMONITOR monitor, PresentSink::DisplayPeakInfo& info){
    const auto edid = readMonitorEdid(monitor);
    if(edid.empty())return;
    const auto parsed = parseEdidPeak(edid.data(), edid.size());
    std::copy(std::begin(parsed.manufacturer), std::end(parsed.manufacturer), info.edidManufacturer);
    std::copy(std::begin(parsed.modelName), std::end(parsed.modelName), info.edidModel);
    // The code word can encode up to ~12 k nit; clamp to what a curve can use.
    if(parsed.hasDesiredContentMax&&parsed.peakNits>=100&&parsed.peakNits<=10000){
        info.peakNits=parsed.peakNits;
        info.peakSource=PresentSink::DisplayPeakInfo::PeakSource::EdidDeclared;
        info.valid=true;
        // An EDID declaration is a real statement about the panel, so it is not the
        // "full-scale placeholder" case `plausible` exists to reject.
        info.plausible=true;
        // 2026-12-01: the sustained full-frame level stays 0, on purpose.
        //
        // DXGI's MaxFullFrameLuminance is the same 10000 fill as MaxLuminance while
        // HDR is on, so it carries no information. The HDR Static Metadata block can
        // declare its own "Desired Content Max Frame-Average Lum", but only when SMD
        // bit1 is set - and none of the displays on this machine set it:
        //   XGIMI  `06 07 01 65 00 35`  SMD=0x01 -> peak only, the trailing `00 35`
        //                                are outside what SMD declares and decode to
        //                                50 nit, i.e. not filled in;
        //   LG     `06 0D 01`           SMD=0x01 -> claims a peak but the block ends
        //                                before the byte, so there is no value at all.
        // Reporting 0 is therefore the honest answer, and the UI labels it as such.
        // Do NOT invent a ratio here: an earlier attempt used 0.8x the peak, which
        // would have shown a number the panel never claimed.
        info.fullFrameNits=0;
        return;
    }
    // No declaration: fall back to DXGI only when it does not look like a fill.
    if(info.valid&&info.plausible&&info.peakNits<4000){
        info.peakSource=PresentSink::DisplayPeakInfo::PeakSource::DxgiReported;
        return;
    }
    // Full-scale fill (10000) or nothing usable: report no peak so the caller's
    // default (1000 nits, the HDR10 mastering reference) applies.
    info.peakNits=0;
    info.fullFrameNits=0;
    info.valid=false;
    info.plausible=false;
    info.peakSource=PresentSink::DisplayPeakInfo::PeakSource::None;
}
}

std::optional<bool> PresentSink::queryHdrDisplayActive(HWND window,HMONITOR* queriedMonitor,DisplayPeakInfo* peak){
    const auto monitor=MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST);
    if(queriedMonitor)*queriedMonitor=monitor;
    if(!monitor)return std::nullopt;
    static ComPtr<IDXGIFactory1> cachedFactory;static std::mutex factoryMutex;
    ComPtr<IDXGIFactory1> factory;
    {
        std::lock_guard lock(factoryMutex);
        if(cachedFactory&&!cachedFactory->IsCurrent())cachedFactory.Reset();
        if(!cachedFactory){
            const auto hr=CreateDXGIFactory1(IID_PPV_ARGS(&cachedFactory));
            if(FAILED(hr)){log::warn("display-color",std::format("CreateDXGIFactory1 query failed hr=0x{:X}",unsigned(hr)));cachedFactory.Reset();return std::nullopt;}
        }
        factory=cachedFactory;
    }
    HRESULT hr=S_OK;
    for(UINT a=0;;++a){
        ComPtr<IDXGIAdapter1> adapter;hr=factory->EnumAdapters1(a,&adapter);
        if(hr==DXGI_ERROR_NOT_FOUND)break;
        if(FAILED(hr)){log::warn("display-color",std::format("EnumAdapters1 query failed hr=0x{:X}",unsigned(hr)));return std::nullopt;}
        for(UINT i=0;;++i){
            ComPtr<IDXGIOutput> output;hr=adapter->EnumOutputs(i,&output);
            if(hr==DXGI_ERROR_NOT_FOUND)break;
            if(FAILED(hr)){log::warn("display-color",std::format("EnumOutputs query failed hr=0x{:X}",unsigned(hr)));return std::nullopt;}
            DXGI_OUTPUT_DESC basic{};hr=output->GetDesc(&basic);
            if(FAILED(hr)){log::warn("display-color",std::format("GetDesc query failed hr=0x{:X}",unsigned(hr)));continue;}
            if(basic.Monitor!=monitor)continue;
            ComPtr<IDXGIOutput6> advanced;hr=output.As(&advanced);
            // An older output interface cannot expose HDR. Other failures
            // leave the previously established output contract untouched.
            if(hr==E_NOINTERFACE)return false;
            if(FAILED(hr)){log::warn("display-color",std::format("IDXGIOutput6 query failed hr=0x{:X}",unsigned(hr)));return std::nullopt;}
            DXGI_OUTPUT_DESC1 desc{};hr=advanced->GetDesc1(&desc);
            if(FAILED(hr)){log::warn("display-color",std::format("GetDesc1 query failed hr=0x{:X}",unsigned(hr)));return std::nullopt;}
            if(desc.Monitor!=monitor)return std::nullopt;
            if(peak){
                *peak=peakOf(desc);
                // The EDID read is independent of what DXGI reported: it must run
                // even when peakOf() rejected MaxLuminance outright (below 100 or
                // not finite), because that is exactly when the declaration matters.
                applyEdidPeak(monitor,*peak);
            }
            return desc.ColorSpace==DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
        }
    }
    return std::nullopt;
}

double PresentSink::displayRefreshFps(HWND window){
    MONITORINFOEXW mi{};mi.cbSize=sizeof(mi);
    const auto monitor=MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST);
    if(!monitor||!GetMonitorInfoW(monitor,&mi))return 0;
    UINT32 pathCount=0,modeCount=0;
    if(GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS,&pathCount,&modeCount)==ERROR_SUCCESS){
        std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
        std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
        if(QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS,&pathCount,paths.data(),&modeCount,modes.data(),nullptr)==ERROR_SUCCESS){
            for(UINT32 i=0;i<pathCount;++i){const auto& path=paths[i];
                DISPLAYCONFIG_SOURCE_DEVICE_NAME name{};name.header.type=DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;name.header.size=sizeof(name);name.header.adapterId=path.sourceInfo.adapterId;name.header.id=path.sourceInfo.id;
                if(DisplayConfigGetDeviceInfo(&name.header)==ERROR_SUCCESS&&wcscmp(name.viewGdiDeviceName,mi.szDevice)==0&&path.targetInfo.refreshRate.Denominator&&path.targetInfo.refreshRate.Numerator)
                    return double(path.targetInfo.refreshRate.Numerator)/path.targetInfo.refreshRate.Denominator;
            }
        }
    }
    DEVMODEW mode{};mode.dmSize=sizeof(mode);
    if(!EnumDisplaySettingsExW(mi.szDevice,ENUM_CURRENT_SETTINGS,&mode,0)||mode.dmDisplayFrequency==0)return 0;
    // Older/remote drivers may expose only the integer fallback.
    return double(mode.dmDisplayFrequency);
}

namespace {
bool findActiveDisplayPath(HMONITOR monitor,DISPLAYCONFIG_PATH_INFO& matchedPath){
    if(!monitor)return false;
    MONITORINFOEXW mi{};mi.cbSize=sizeof(mi);
    if(!GetMonitorInfoW(monitor,&mi))return false;
    UINT32 pathCount=0,modeCount=0;
    if(GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS,&pathCount,&modeCount)!=ERROR_SUCCESS)return false;
    std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
    if(QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS,&pathCount,paths.data(),&modeCount,modes.data(),nullptr)!=ERROR_SUCCESS)return false;
    for(UINT32 i=0;i<pathCount;++i){
        const auto& path=paths[i];
        DISPLAYCONFIG_SOURCE_DEVICE_NAME name{};
        name.header.type=DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        name.header.size=sizeof(name);
        name.header.adapterId=path.sourceInfo.adapterId;
        name.header.id=path.sourceInfo.id;
        if(DisplayConfigGetDeviceInfo(&name.header)==ERROR_SUCCESS&&wcscmp(name.viewGdiDeviceName,mi.szDevice)==0){
            matchedPath=path;
            return true;
        }
    }
    return false;
}
}

std::optional<bool> PresentSink::queryMonitorHdrEnabled(HMONITOR monitor){
    DISPLAYCONFIG_PATH_INFO path{};
    if(!findActiveDisplayPath(monitor,path))return std::nullopt;
    DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO info{};
    info.header.type=DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO;
    info.header.size=sizeof(info);
    info.header.adapterId=path.targetInfo.adapterId;
    info.header.id=path.targetInfo.id;
    if(DisplayConfigGetDeviceInfo(&info.header)!=ERROR_SUCCESS)return std::nullopt;
    if(!info.advancedColorSupported)return std::nullopt;
    return info.advancedColorEnabled!=0;
}

bool PresentSink::setMonitorHdrEnabled(HMONITOR monitor,bool enable){
    DISPLAYCONFIG_PATH_INFO path{};
    if(!findActiveDisplayPath(monitor,path))return false;
    DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO info{};
    info.header.type=DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO;
    info.header.size=sizeof(info);
    info.header.adapterId=path.targetInfo.adapterId;
    info.header.id=path.targetInfo.id;
    if(DisplayConfigGetDeviceInfo(&info.header)!=ERROR_SUCCESS||!info.advancedColorSupported)return false;
    if((info.advancedColorEnabled!=0)==enable)return true;
    DISPLAYCONFIG_SET_ADVANCED_COLOR_STATE req{};
    req.header.type=DISPLAYCONFIG_DEVICE_INFO_SET_ADVANCED_COLOR_STATE;
    req.header.size=sizeof(req);
    req.header.adapterId=path.targetInfo.adapterId;
    req.header.id=path.targetInfo.id;
    req.enableAdvancedColor=enable?TRUE:FALSE;
    const LONG rc=DisplayConfigSetDeviceInfo(&req.header);
    if(rc!=ERROR_SUCCESS){
        log::warn("display-color",std::format("DisplayConfigSetDeviceInfo(enable={}) failed rc={}",enable,rc));
        return false;
    }
    return true;
}

// Lightweight DXGI scanout polling monitor. Polls IDXGISwapChain::GetFrameStatistics
// into ScanoutTelemetryTracker whenever display latency stats are active (non-XeSS,
// non-tearing). When VEYRA_TEST_SCANOUT_LOG=<file> is set, also records every Present()
// ("P,id,qpcBefore,qpcAfter") and newly shown present ("S,presentCount,presentRefreshCount,
// syncRefreshCount,syncQpc") at 500 us / THREAD_PRIORITY_HIGHEST. Stopped cleanly before
// ResizeBuffers, Tearing switches, and shutdown so no swapchain reference or race ever leaks.
struct PresentSink::ScanoutMonitor {
    explicit ScanoutMonitor(double qpcFrequency)
        : qpcFreq_(qpcFrequency), tracker_(qpcFrequency) {}
    ~ScanoutMonitor() { close(); }
    bool openLog(const std::wstring& path) {
        closeLog();
        if (path.empty()) return false;
        static std::mutex openedMutex;
        static std::wstring lastOpenedPath;
        bool append = false;
        {
            std::lock_guard openedLock(openedMutex);
            append = (lastOpenedPath == path);
            if (!append) lastOpenedPath = path;
        }
        file_ = _wfsopen(path.c_str(), append ? L"a" : L"w", _SH_DENYNO);
        if (!file_) {
            hasFile_.store(false, std::memory_order_relaxed);
            return false;
        }
        if (!append) {
            LARGE_INTEGER f{};
            QueryPerformanceFrequency(&f);
            std::fprintf(file_, "# qpcFrequency=%lld\n", f.QuadPart);
            std::fflush(file_);
        }
        try {
            pendingLog_.reserve(kRawLogLimit);
            writerBatch_.reserve(kRawLogLimit);
            logWriter_ = std::thread([this] { writeLog(); });
        } catch (...) {
            closeLog();
            log::warn("present", "failed to start raw scanout log writer");
            return false;
        }
        hasFile_.store(true, std::memory_order_release);
        return true;
    }
    bool hasLogFile() const { return hasFile_.load(std::memory_order_acquire); }
    bool isRunning() const { return running_.load(std::memory_order_acquire); }
    void setPeriodQpc(double periodQpc) {
        periodQpc_.store(periodQpc > 0.0 ? periodQpc : 0.0, std::memory_order_relaxed);
    }
    void setVrrActive(bool active) {
        vrrActive_.store(active, std::memory_order_relaxed);
    }
    void reset(int64_t nowQpc = 0) {
        std::lock_guard lock(mutex_);
        tracker_.reset(nowQpc);
        latestFixed_ = {};
    }
    void resetPace() {
        std::lock_guard lock(mutex_);
        tracker_.resetPace();
    }
    void observeDisjoint(int64_t nowQpc = 0) {
        std::lock_guard lock(mutex_);
        tracker_.observeDisjoint(nowQpc);
        latestFixed_ = {};
    }
    int64_t confirmedVblank(UINT id, int64_t submitQpc) const {
        if (!id || !isRunning() || vrrActive_.load(std::memory_order_relaxed)) return 0;
        const std::unique_lock lock(mutex_, std::try_to_lock);
        if (!lock || latestFixed_.PresentCount != id || !latestFixed_.PresentRefreshCount ||
            !latestFixed_.SyncQPCTime.QuadPart ||
            latestFixed_.SyncRefreshCount < latestFixed_.PresentRefreshCount) return 0;
        const auto refreshes = latestFixed_.SyncRefreshCount - latestFixed_.PresentRefreshCount;
        const double period = periodQpc_.load(std::memory_order_relaxed);
        if (period <= 0 || refreshes > 2) return 0;
        const auto scanout = latestFixed_.SyncQPCTime.QuadPart - std::llround(refreshes * period);
        return scanout >= submitQpc ? std::llround(double(scanout) * 1e7 / qpcFreq_) : 0;
    }
    ScanoutTelemetry snapshot(int64_t nowQpc, bool active, int compositionMode) const {
        std::lock_guard lock(mutex_);
        return tracker_.snapshot(nowQpc, active, compositionMode);
    }
    void start(IDXGISwapChain* chain) {
        stop();
        if (!chain) return;
        {
            std::lock_guard lock(mutex_);
            latestFixed_ = {};
        }
        chain_ = chain;
        running_.store(true, std::memory_order_release);
        thread_ = std::thread([this] { run(); });
    }
    void stop() {
        running_.store(false, std::memory_order_release);
        if (thread_.joinable()) thread_.join();
        chain_.Reset();
    }
    void close() {
        stop();
        closeLog();
    }
    void present(UINT id, LONGLONG before, LONGLONG after) {
        enqueueLog({'P', id, 0, 0, before, after});
    }
private:
    struct RawRecord {
        char type;
        UINT id, presentRefresh, syncRefresh;
        LONGLONG qpc, afterQpc;
        LONGLONG longestPollGap = 0;
    };
    static constexpr size_t kRawLogLimit = 8192;

    void enqueueLog(RawRecord record) {
        // Both the Present owner and the sub-refresh polling thread must be
        // independent of a disk or CRT flush on the raw diagnostics file.
        {
            std::lock_guard lock(logMutex_);
            if (closingLog_) return;
            if (pendingLog_.size() == kRawLogLimit) {
                ++droppedLogRecords_;
                return;
            }
            pendingLog_.push_back(record);
        }
        logReady_.notify_one();
    }

    void writeLog() {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        char pauseSetting[16]{};
        const DWORD pauseLength = GetEnvironmentVariableA("VEYRA_TEST_SCANOUT_WRITER_PAUSE", pauseSetting,
                                                          DWORD(sizeof(pauseSetting)));
        size_t pauseAfter = pauseLength && pauseLength < sizeof(pauseSetting)
            ? std::strtoul(pauseSetting, nullptr, 10) : 0;
        size_t written = 0;
        for (;;) {
            {
                std::unique_lock lock(logMutex_);
                logReady_.wait(lock, [&] { return closingLog_ || !pendingLog_.empty(); });
                if (pendingLog_.empty()) break;
                writerBatch_.swap(pendingLog_);
            }
            if (pauseAfter && written >= pauseAfter) {
                pauseAfter = 0;
                LARGE_INTEGER before{}, after{};
                QueryPerformanceCounter(&before);
                Sleep(350);
                QueryPerformanceCounter(&after);
                std::fprintf(file_, "# writerPauseBegin=%lld\n# writerPauseEnd=%lld\n",
                             before.QuadPart, after.QuadPart);
            }
            for (const auto& record : writerBatch_) {
                if (record.type == 'P')
                    std::fprintf(file_, "P,%u,%lld,%lld\n", record.id, record.qpc, record.afterQpc);
                else if (record.type == 'S')
                    std::fprintf(file_, "S,%u,%u,%u,%lld\n", record.id, record.presentRefresh,
                                 record.syncRefresh, record.qpc);
                else if (record.type == 'D')
                    std::fprintf(file_, "D,%u,%u,%u,%lld,%lld,%lld\n", record.id, record.presentRefresh,
                                 record.syncRefresh, record.qpc, record.afterQpc, record.longestPollGap);
                else
                    std::fprintf(file_, "O,%u,%u,%u,%lld,%lld\n", record.id, record.presentRefresh,
                                 record.syncRefresh, record.qpc, record.afterQpc);
            }
            written += writerBatch_.size();
            writerBatch_.clear();
        }
        if (droppedLogRecords_)
            std::fprintf(file_, "# droppedScanoutRows=%llu\n", static_cast<unsigned long long>(droppedLogRecords_));
        std::fflush(file_);
    }

    void closeLog() {
        hasFile_.store(false, std::memory_order_release);
        {
            std::lock_guard lock(logMutex_);
            closingLog_ = true;
        }
        logReady_.notify_one();
        if (logWriter_.joinable()) logWriter_.join();
        if (file_) std::fclose(file_);
        file_ = nullptr;
        std::lock_guard lock(logMutex_);
        closingLog_ = false;
        droppedLogRecords_ = 0;
    }

    void run() {
        const bool fileMode = hasFile_.load(std::memory_order_relaxed);
        const bool tracePollBounds = fileMode && GetEnvironmentVariableW(L"VEYRA_TEST_SCANOUT_POLL_BOUNDS", nullptr, 0) > 0;
        SetThreadPriority(GetCurrentThread(), fileMode ? THREAD_PRIORITY_HIGHEST : THREAD_PRIORITY_ABOVE_NORMAL);
        HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        UINT lastLoggedPresent = 0;
        UINT lastLoggedRefresh = 0;
        LONGLONG lastSuccessfulPoll = 0, longestPollGap = 0;
        while (running_.load(std::memory_order_acquire)) {
            DXGI_FRAME_STATISTICS stats{};
            const HRESULT hr = chain_->GetFrameStatistics(&stats);
            if (FAILED(hr)) {
                if (hr == DXGI_ERROR_FRAME_STATISTICS_DISJOINT) {
                    LARGE_INTEGER nowQpc{};
                    QueryPerformanceCounter(&nowQpc);
                    std::lock_guard lock(mutex_);
                    tracker_.observeDisjoint(nowQpc.QuadPart);
                    latestFixed_ = {};
                    lastLoggedPresent = 0;
                    lastLoggedRefresh = 0;
                    lastSuccessfulPoll = longestPollGap = 0;
                }
            } else if (stats.SyncQPCTime.QuadPart) {
                const double periodQpc = periodQpc_.load(std::memory_order_relaxed);
                const bool vrrActive = vrrActive_.load(std::memory_order_relaxed);
                LARGE_INTEGER polled{};
                if(vrrActive||fileMode)QueryPerformanceCounter(&polled);
                if (tracePollBounds && lastSuccessfulPoll)
                    longestPollGap = std::max(longestPollGap, polled.QuadPart - lastSuccessfulPoll);
                {
                    std::lock_guard lock(mutex_);
                    latestFixed_ = vrrActive ? DXGI_FRAME_STATISTICS{} : stats;
                    tracker_.observe({stats.PresentCount, stats.PresentRefreshCount,
                                      stats.SyncRefreshCount, stats.SyncQPCTime.QuadPart,
                                      periodQpc, vrrActive, polled.QuadPart});
                }
                if (fileMode && stats.PresentCount != lastLoggedPresent) {
                    lastLoggedPresent = stats.PresentCount;
                    enqueueLog({'S', stats.PresentCount, stats.PresentRefreshCount, stats.SyncRefreshCount,
                                stats.SyncQPCTime.QuadPart, 0});
                    // Keep the last successful poll even when no refresh or present ID changed.
                    if (tracePollBounds) {
                        enqueueLog({'D', stats.PresentCount, stats.PresentRefreshCount, stats.SyncRefreshCount,
                                    polled.QuadPart, lastSuccessfulPoll, longestPollGap});
                        longestPollGap = 0;
                    }
                }
                if (tracePollBounds) lastSuccessfulPoll = polled.QuadPart;
                if (fileMode && stats.SyncRefreshCount != lastLoggedRefresh) {
                    lastLoggedRefresh = stats.SyncRefreshCount;
                    enqueueLog({'O', stats.PresentCount, stats.PresentRefreshCount, stats.SyncRefreshCount,
                                stats.SyncQPCTime.QuadPart, polled.QuadPart});
                }
            }
            LARGE_INTEGER due{};
            DWORD waitMs = 5;
            DWORD sleepFallbackMs = 1;
            if (fileMode) {
                due.QuadPart = -5000;
            } else {
                const double periodQpc = periodQpc_.load(std::memory_order_relaxed);
                const double periodMs = (periodQpc > 0.0 && qpcFreq_ > 0.0)
                    ? (periodQpc * 1000.0 / qpcFreq_) : 10.0;
                const double pollMs = std::clamp(periodMs / 2.5, 1.0, 4.0);
                due.QuadPart = -LONGLONG(std::llround(pollMs * 10000.0));
                waitMs = 10;
                sleepFallbackMs = DWORD((std::max)(1L, std::lround(pollMs)));
            }
            if (timer && SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(timer, waitMs);
            else Sleep(sleepFallbackMs);
        }
        if (timer) CloseHandle(timer);
    }
    double qpcFreq_ = 10000000.0;
    std::FILE* file_ = nullptr;
    std::atomic<bool> hasFile_{false};
    std::mutex logMutex_;
    std::condition_variable logReady_;
    std::vector<RawRecord> pendingLog_, writerBatch_;
    bool closingLog_ = false;
    size_t droppedLogRecords_ = 0;
    std::thread logWriter_;
    mutable std::mutex mutex_;
    DXGI_FRAME_STATISTICS latestFixed_{};
    ScanoutTelemetryTracker tracker_;
    std::atomic<double> periodQpc_{0.0};
    std::atomic<bool> vrrActive_{false};
    std::thread thread_;
    std::atomic<bool> running_{false};
    ComPtr<IDXGISwapChain> chain_;
};

PresentSink::PresentSink() = default;

PresentSink::~PresentSink()
{
    shutdown();
}

void PresentSink::resetRefreshPeriodWindow()
{
    refreshPeriodWindow_ = {};
    refreshPeriodNext_ = 0;
    refreshPeriodCount_ = 0;
    refreshQpc_ = 0;
    lastSyncQpc_ = 0;
    lastSyncRefresh_ = 0;
    syncScanoutMonitorPeriod();
}

void PresentSink::resetScanoutState()
{
    lastOrderedPresentId_ = 0;
    lastOrderedPresentQpc_ = 0;
    frameStatisticsBaseValid_ = false;
    pendingPresents_ = {};
    pendingPresentNext_ = 0;
    lastDisplayedPresent_ = 0;
    lastPresentRefresh_ = 0;
    lastSyncRefreshForPrev_ = 0;
    replacedPresents_ = 0;
    scanoutDisplayed_ = 0;
    scanoutDrops_ = 0;
    scanoutRepeats_ = 0;
    scanoutFirstQpc_ = 0;
    scanoutLastQpc_ = 0;
    resetRefreshPeriodWindow();
    latchMs_ = 1.5;
    displayLatencyMs_.clear();
    lastCompositionMode_.store(-1, std::memory_order_relaxed);
    if (scanoutMonitor_) {
        LARGE_INTEGER nowQpc{};
        QueryPerformanceCounter(&nowQpc);
        scanoutMonitor_->reset(nowQpc.QuadPart);
    }
}

bool PresentSink::scanoutMonitorEligible() const
{
    return displayLatencyEnabled_ && !xess_ && swapChain_ &&
        !(desc_.tearing && !desc_.vsync && tearingSupported_);
}

bool PresentSink::shouldRunScanoutMonitor() const
{
    if (!scanoutMonitor_ || xess_ || !swapChain_) return false;
    const bool tearingActive = desc_.tearing && !desc_.vsync && tearingSupported_;
    if (tearingActive) return false;
    return displayLatencyEnabled_ || scanoutMonitor_->hasLogFile();
}

void PresentSink::syncScanoutMonitorPeriod()
{
    if (!scanoutMonitor_) return;
    static const double frequency = [] { LARGE_INTEGER f{}; QueryPerformanceFrequency(&f); return double(f.QuadPart); }();
    const double period = refreshQpc_ > 0.0
        ? refreshQpc_
        : (displayRefreshHz_ >= 1.0 ? frequency / displayRefreshHz_ : 0.0);
    scanoutMonitor_->setPeriodQpc(period);
}

void PresentSink::setVrrActive(bool active)
{
    vrrActive_ = active;
    if (scanoutMonitor_) scanoutMonitor_->setVrrActive(active);
}

void PresentSink::resetScanoutPace()
{
    if (scanoutMonitor_) scanoutMonitor_->resetPace();
}

ScanoutTelemetry PresentSink::scanoutTelemetry() const
{
    const int compMode = lastCompositionMode_.load(std::memory_order_relaxed);
    if (!scanoutMonitor_ || !scanoutMonitorEligible()) {
        ScanoutTelemetry t;
        t.compositionMode = compMode;
        t.composed = (compMode == 0);
        t.supported = false;
        return t;
    }
    LARGE_INTEGER nowQpc{};
    QueryPerformanceCounter(&nowQpc);
    return scanoutMonitor_->snapshot(nowQpc.QuadPart, scanoutMonitor_->isRunning(), compMode);
}

void PresentSink::setDisplayRefreshHz(double hz)
{
    if (hz < 1.0) return;
    if (std::abs(hz - displayRefreshHz_) > 0.5) {
        resetRefreshPeriodWindow();
        latchMs_ = 1.5;
    }
    displayRefreshHz_ = hz;
    syncScanoutMonitorPeriod();
}

bool PresentSink::applyColorSpace()
{
    if (!swapChain_) return false;
    const auto space = desc_.hdr10 ? DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020
        : desc_.hdr ? DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709
        : DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
    UINT support = 0;
    const HRESULT check = swapChain_->CheckColorSpaceSupport(space, &support);
    if (FAILED(check) || !(support & DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT)) {
        log::error("present", std::format("Requested output color space {} is unavailable hr=0x{:X} support=0x{:X}",
            unsigned(space), unsigned(check), support));
        return false;
    }
    const HRESULT hr = swapChain_->SetColorSpace1(space);
    if (FAILED(hr)) {
        log::error("present", std::format("SetColorSpace1({}) failed hr=0x{:X}", unsigned(space), unsigned(hr)));
        return false;
    }
    return true;
}

LRESULT CALLBACK PresentSink::wndProcThunk(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    case WM_SIZE:
        // Buffer recreation is driven by the engine loop (resize()).
        return DefWindowProcW(hwnd, msg, wp, lp);
    default:
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

bool PresentSink::initialize(ID3D12Device* device, ID3D12CommandQueue* queue,
                             const Desc& desc, Status& status,std::unique_ptr<XessPresenter> preparedXess)
{
    scanoutMonitor_.reset();
    lastCompositionMode_.store(-1, std::memory_order_relaxed);
    vrrActive_ = false;
    occluded_ = false;
    device_ = device;
    // These are borrowed until shutdown. Bind the current queue before any
    // fallible creation: a failed reopen must never signal the previous queue.
    queue_ = queue;
    shutdownCalled_ = false;
    testCapacityHold_=GetEnvironmentVariableW(L"VEYRA_TEST_DXGI_CAPACITY_STALL",nullptr,0)>0;
    testCapacityHoldUntil_=0;
    desc_ = desc;
    presentContractDirty_=true;
    width_ = desc.width;
    height_ = desc.height;
    if (!device_ || !queue_ || (desc.targetWindow && !IsWindow(desc.targetWindow))) {
        log::warn("present", "sink initialization refused invalid device, queue or target window");
        status = Status::WindowFailure;
        return false;
    }

    // Register a window class once per process.
    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_OWNDC;
    wc.lpfnWndProc = &PresentSink::wndProcThunk;
    wc.hInstance = instance;
    wc.lpszClassName = kWindowClassName;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClassRegistered_ = RegisterClassExW(&wc) != 0;
    if (!windowClassRegistered_) {
        const DWORD err = GetLastError();
        if (err != ERROR_CLASS_ALREADY_EXISTS) {
            log::error("present", std::format("RegisterClassExW failed err={}", err));
            status = Status::WindowFailure;
            return false;
        }
    }

    const DWORD style = WS_OVERLAPPEDWINDOW;
    RECT rect{0, 0, static_cast<LONG>(width_), static_cast<LONG>(height_)};
    AdjustWindowRect(&rect, style, FALSE);
    hwnd_ = desc.targetWindow ? desc.targetWindow : CreateWindowExW(WS_EX_OVERLAPPEDWINDOW, kWindowClassName, desc_.title.c_str(),
        style, CW_USEDEFAULT, CW_USEDEFAULT,
        rect.right - rect.left, rect.bottom - rect.top,
        nullptr, nullptr, instance, nullptr);
    if (hwnd_ == nullptr) {
        log::error("present", std::format("CreateWindowExW failed err={}", GetLastError()));
        status = Status::WindowFailure;
        return false;
    }
    if (!desc.targetWindow) {
        ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
        UpdateWindow(hwnd_);
    }

    // Factory with tearing awareness.
    UINT factoryFlags = 0;
    ComPtr<IDXGIFactory2> factory;
    if (FAILED(CreateDXGIFactory2(factoryFlags, IID_PPV_ARGS(&factory)))) {
        log::error("present", "CreateDXGIFactory2 failed");
        status = Status::WindowFailure;
        return false;
    }
    factory_ = factory;
    ComPtr<IDXGIFactory5> factory5;
    if (SUCCEEDED(factory_.As(&factory5))) {
        BOOL allowTearing = FALSE;
        if (SUCCEEDED(factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING,
                &allowTearing, sizeof(allowTearing)))) {
            tearingSupported_ = allowTearing != FALSE;
        }
    }

    DXGI_SWAP_CHAIN_DESC1 scd{};
    scd.Width = width_;
    scd.Height = height_;
    scd.Format = desc.hdr10?DXGI_FORMAT_R10G10B10A2_UNORM:desc.hdr?DXGI_FORMAT_R16G16B16A16_FLOAT:DXGI_FORMAT_R8G8B8A8_UNORM;
    scd.SampleDesc.Count = 1;
    scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    // XeSS 4X+ bursts 3 generated frames per source frame; 4 swapchain buffers
    // prevent buffer-starvation stalls (Veyra-AMD #391). Env override supported.
    bufferCount_ = (desc.xess && desc.fgMultiplier >= 4) ? 4u : 3u;
    if (desc.xess) {
        wchar_t v[4]{};
        if (GetEnvironmentVariableW(L"VEYRA_AMD_XESS_BUFFERS", v, 4) > 0 && v[0] >= L'2' && v[0] <= L'4')
            bufferCount_ = UINT(v[0] - L'0');
    }
    if (bufferCount_ != 3) log::info("present", std::format("XeSS swapchain buffers={} (fgMultiplier={})", bufferCount_, desc.fgMultiplier));
    scd.BufferCount = bufferCount_;
    // Opt-in capture experiment; actual capture support depends on the
    // external capture API. Neither mode changes the pixel format.
    scd.SwapEffect = desc.captureCompatible ? DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL : DXGI_SWAP_EFFECT_FLIP_DISCARD;
    scd.Flags = tearingSupported_ ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;
    if(desc.waitable&&!desc.xess)scd.Flags|=DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;

    ComPtr<IDXGISwapChain1> swapChain1;
    // XeSS is the only provider that owns a swapchain. FSR is now a graph
    // effect producing application-owned textures, so it never retains an HWND.
    if(desc.xess){
        // The XeSS initializer writes through the pointer: release any
        // existing reference first so the previous swapchain (native or a
        // proxy that was kept) is actually released instead of leaked.
        if(xess_){
            // Re-initializing the same backend (a settings change): the old
            // wrapper owns the window's swapchain slot until it is destroyed.
            waitForQueueIdle();
            for(auto& b:backBuffers_)b.Reset();
            swapChain_.Reset();swapChain4_.Reset();
            xess_.reset();
        }
        for(auto& b:backBuffers_)b.Reset();
        swapChain_.Reset();swapChain4_.Reset();
        const bool prepared=bool(preparedXess);
        xess_=prepared?std::move(preparedXess):std::make_unique<XessPresenter>();
        const bool opened=prepared?xess_->bindSwapChain(queue,factory_.Get(),hwnd_,scd,swapChain_.GetAddressOf()):
            xess_->initialize(device,queue,factory_.Get(),hwnd_,scd,swapChain_.GetAddressOf(),desc.fgMultiplier,desc.xessLowLatencySleep,desc.adapterVendorId);
        if(!opened){
            // XeSS is an optional experimental presenter. A missing or
            // incompatible local runtime must not prevent basic playback.
            log::warn("present", "XeSS FG initialization failed; falling back to native presentation");
            swapChain_.Reset();swapChain4_.Reset();
            xess_.reset();
        }
    }
    if (!swapChain_) {
    const auto createNative=[&](){
        HRESULT result=E_FAIL;
        // E_ACCESSDENIED: the window still has the previous swapchain. That is normally gone
        // within a frame or two, but an overlay that hooks presentation (GamePP in the field
        // log 2026-10-01) can hold it longer; wait up to ~1.3 s before failing the rebuild.
        constexpr unsigned attempts=8;
        for(unsigned attempt=0;attempt<attempts;++attempt){
            swapChain1.Reset();
            result=factory_->CreateSwapChainForHwnd(queue,hwnd_,&scd,nullptr,nullptr,&swapChain1);
            if(result!=E_ACCESSDENIED||!IsWindow(hwnd_)||attempt+1==attempts)break;
            log::warn("present",std::format("swapchain transient access denied attempt={}; bounded owner-thread retry",attempt+1));
            Sleep(std::min(50u*(attempt+1),300u));
        }
        return result;
    };
    HRESULT created=createNative();
    if(FAILED(created)&&created!=E_ACCESSDENIED&&(scd.Flags&DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT)){
        log::warn("pacing",std::format("waitable swapchain unavailable hr=0x{:X}; retrying baseline",unsigned(created)));
        scd.Flags&=~DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
        swapChain1.Reset();
        created=createNative();
    }
    if (FAILED(created)) {
        log::error("present",std::format("CreateSwapChainForHwnd failed hr=0x{:X}",unsigned(created)));
        status = Status::WindowFailure;
        return false;
    }
    if (FAILED(swapChain1.As(&swapChain_))) {
        log::error("present", "QI IDXGISwapChain3 failed");
        status = Status::WindowFailure;
        return false;
    }
    }
    if (!applyColorSpace()) { status = Status::WindowFailure; return false; }
    log::info("present",desc.hdr10?"output=HDR10 RGB10 PQ/BT2020":desc.hdr?"output=scRGB FP16 (1=80 nits)":"output=SDR RGB G22");
    // Block ALT+ENTER; the engine owns mode changes.
    (void)factory_->MakeWindowAssociation(hwnd_, DXGI_MWA_NO_WINDOW_CHANGES | DXGI_MWA_NO_ALT_ENTER);
    if (!refetchBackBuffers()) {
        status = Status::WindowFailure;
        return false;
    }
    scBufferWidth_ = width_;
    scBufferHeight_ = height_;
    bufferExtentW_ = width_;
    bufferExtentH_ = height_;

    DXGI_SWAP_CHAIN_DESC1 actual{};
    const HRESULT descResult=swapChain_->GetDesc1(&actual);
    const bool flip=actual.SwapEffect==DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL||actual.SwapEffect==DXGI_SWAP_EFFECT_FLIP_DISCARD;
    if(FAILED(descResult)||!flip||actual.Format!=scd.Format||actual.BufferCount!=bufferCount_||
       actual.Width!=scd.Width||actual.Height!=scd.Height||actual.SampleDesc.Count!=1||actual.SampleDesc.Quality!=0){
        log::error("present",std::format("swapchain contract rejected hr=0x{:X} requestedMode={} actualMode={} format={} buffers={} extent={}x{} samples={}/{}",unsigned(descResult),unsigned(scd.SwapEffect),unsigned(actual.SwapEffect),unsigned(actual.Format),actual.BufferCount,actual.Width,actual.Height,actual.SampleDesc.Count,actual.SampleDesc.Quality));
        status=Status::WindowFailure;return false;
    }
    if(actual.SwapEffect!=scd.SwapEffect)log::warn("present",std::format("swapchain mode negotiated requested={} actual={} (compatible flip model)",unsigned(scd.SwapEffect),unsigned(actual.SwapEffect)));
    swapChainFlags_=actual.Flags;
    if(actual.Flags&DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT){
        latencyHandle_=swapChain_->GetFrameLatencyWaitableObject();
        if(!configurePacing(false,desc.vsync,desc.tearing))log::warn("pacing","baseline latency configuration failed; playback remains available");
    }
    tearingSupported_=tearingSupported_&&(actual.Flags&DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING)!=0;
    displayRefreshHz_=displayRefreshFps(hwnd_);
    // New swap chain: present ids restart; VEYRA_TEST_NO_DISPLAY_STATS=1 disables the samples.
    displayLatencyEnabled_=GetEnvironmentVariableW(L"VEYRA_TEST_NO_DISPLAY_STATS",nullptr,0)==0;
    earlyReleaseActive_=false;
    resetScanoutState();
    testVirtualRefreshHz_=[]{wchar_t v[16]{};return GetEnvironmentVariableW(L"VEYRA_TEST_VIRTUAL_REFRESH_HZ",v,16)?std::clamp(_wtof(v),0.0,1000.0):0.0;}();
    testVirtualPhaseMs_=[]{wchar_t v[16]{};return GetEnvironmentVariableW(L"VEYRA_TEST_VIRTUAL_REFRESH_PHASE_MS",v,16)?std::clamp(_wtof(v),0.0,1000.0):0.0;}();
    if(testVirtualRefreshHz_>=1.0){
        LARGE_INTEGER nowQpc{},freq{};QueryPerformanceCounter(&nowQpc);QueryPerformanceFrequency(&freq);
        const int64_t now100ns=int64_t(double(nowQpc.QuadPart)*1e7/double(freq.QuadPart));
        virtualGridEpoch100ns_=now100ns+int64_t(testVirtualPhaseMs_*10000.0);
        log::info("display-lock",std::format("virtualGrid epoch={} hz={:.4f} phaseMs={:.3f} latchMs=0.5 (PresentSink virtual fixed refresh grid)",
            virtualGridEpoch100ns_,testVirtualRefreshHz_,testVirtualPhaseMs_));
    }else{
        virtualGridEpoch100ns_=0;
    }
    if(!xess_){
        LARGE_INTEGER f{};
        QueryPerformanceFrequency(&f);
        auto monitor=std::make_unique<ScanoutMonitor>(double(f.QuadPart));
        wchar_t scanoutPath[512]{};
        if(GetEnvironmentVariableW(L"VEYRA_TEST_SCANOUT_LOG",scanoutPath,512)>0){
            monitor->openLog(scanoutPath);
        }
        monitor->setVrrActive(vrrActive_);
        scanoutMonitor_=std::move(monitor);
        syncScanoutMonitorPeriod();
        if(shouldRunScanoutMonitor()){
            scanoutMonitor_->start(swapChain_.Get());
        }
    }
    log::info("display-refresh",std::format("monitor refresh={:.3f} Hz at swapchain creation (0 = unknown); submissions above this rate cannot all be scanned out",displayRefreshHz_));
    log::info("present", std::format("present-sink: window {}x{} swapEffect={} buffers={} vsync={} tearing={} captureCompatible={} (capture not verified)",
        width_, height_, actual.SwapEffect==DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL?"flip-sequential":"flip-discard", bufferCount_, desc_.vsync ? 1 : 0, (desc_.tearing && tearingSupported_) ? 1 : 0, desc.captureCompatible));
    return true;
}

bool PresentSink::refetchBackBuffers()
{
    for (auto& b : backBuffers_) b.Reset();
    for (UINT i = 0; i < bufferCount_; ++i) {
        if (FAILED(swapChain_->GetBuffer(i, IID_PPV_ARGS(&backBuffers_[i])))) {
            log::error("present", std::format("GetBuffer({}) failed", i));
            return false;
        }
    }
    return true;
}

IDXGISwapChain4* PresentSink::swapChain4(){
    if(!swapChain_){swapChain4_.Reset();return nullptr;}
    if(!swapChain4_&&FAILED(swapChain_.As(&swapChain4_)))swapChain4_.Reset();
    return swapChain4_.Get();
}

void PresentSink::recreateSwapChain(UINT flags)
{
    (void)flags;
    // Not used anymore: ResizeBuffers failure is a hard error surfaced to
    // the engine (P0.6). Kept as a no-op stub for link compatibility.
}

bool PresentSink::processMessages(bool& windowClosed)
{
    windowClosed = false;
    MSG msg{};
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) {
            windowClosed = true;
            closed_ = true;
            return false;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return true;
}

ID3D12Resource* PresentSink::currentBackBuffer(uint32_t* acquiredIndex)
{
    if(!swapChain_)return nullptr;
    // Provider proxy swapchains own their buffer rotation. Acquire once for
    // both the resource barriers and the matching render-target descriptor.
    const UINT index = swapChain_->GetCurrentBackBufferIndex();
    diagnostics::PresentCallTrace::mark("DXGI.GetCurrentBackBufferIndex");
    if (index >= bufferCount_) return nullptr;
    if (acquiredIndex) *acquiredIndex = index;
    return backBuffers_[index].Get();
}

bool PresentSink::present(Status& status, bool retainDisplaySlot)
{
    using Clock=std::chrono::steady_clock;
    auto begin=Clock::now();
    const auto split=[&]{const auto end=Clock::now();const double ms=std::chrono::duration<double,std::milli>(end-begin).count();begin=end;return ms;};
    presentTiming_={};
    capacityAcquired_=false;
    xessFailed_=false;
    const auto contract = engine::swapchainPresent(desc_.vsync, desc_.tearing, tearingSupported_);
    // Software already assigns every locked frame a refresh. Keep it eligible
    // for its first refresh even when the next frame is queued close behind it.
    const bool keepSlot = retainDisplaySlot && !desc_.tearing && !xess_;
    lastOrderedPresentId_ = 0;
    const UINT syncInterval = (contract.syncInterval || keepSlot) ? 1 : 0;
    const UINT flags = contract.allowTearing ? DXGI_PRESENT_ALLOW_TEARING : 0;
    ++attemptedPresentCount_;
    const bool beforeOk=!xess_||xess_->beforePresent();
    presentTiming_.beforeMs=split();
    if(!beforeOk){xessFailed_=true;status=Status::WindowFailure;return false;}
    // Vsync and Automatic Present(0,0) frames are shown at a vblank; a torn
    // frame has no single vblank to date it by.
    const bool trackScanout=displayLatencyEnabled_&&!xess_&&!(flags&DXGI_PRESENT_ALLOW_TEARING);
    LARGE_INTEGER presentQpc{};QueryPerformanceCounter(&presentQpc);
    diagnostics::PresentCallTrace::mark("PresentSink.before DXGI");
    const HRESULT hr = swapChain_->Present(syncInterval, flags);
    diagnostics::PresentCallTrace::mark("DXGI.Present");
    const bool wasOccluded = occluded_;
    occluded_ = (hr == DXGI_STATUS_OCCLUDED);
    if (wasOccluded && hr == S_OK) {
        if (scanoutMonitor_) {
            LARGE_INTEGER nowQpc{};
            QueryPerformanceCounter(&nowQpc);
            scanoutMonitor_->observeDisjoint(nowQpc.QuadPart);
        }
        resetScanoutPace();
    }
    presentTiming_.callMs=split();presentTiming_.result=hr;
    UINT presentId=0;
    if(SUCCEEDED(hr)&&trackScanout&&!occluded_){
        if(SUCCEEDED(swapChain_->GetLastPresentCount(&presentId))){
            pendingPresents_[pendingPresentNext_++%pendingPresents_.size()]={presentId,presentQpc.QuadPart,syncInterval==0};
            if(hr==S_OK&&keepSlot&&presentId){
                lastOrderedPresentId_=presentId;
                lastOrderedPresentQpc_=presentQpc.QuadPart;
            }
        }
        // Query GetFrameStatistics AFTER Present() so synchronous DXGI stats
        // overhead never adds to capture-to-display latency.
        sampleDisplayLatency();
    }
    if(SUCCEEDED(hr)&&!xess_&&scanoutMonitor_&&scanoutMonitor_->hasLogFile()){
        LARGE_INTEGER after{};QueryPerformanceCounter(&after);
        UINT id=presentId;
        if(!id)swapChain_->GetLastPresentCount(&id);
        scanoutMonitor_->present(id,presentQpc.QuadPart,after.QuadPart);
    }
    if(presentContractDirty_||attemptedPresentCount_<=3||attemptedPresentCount_%120==0){
        log::info("present-contract",std::format("backend={} sync={} flags=0x{:X} hr=0x{:X}",xess_?"XeSS":"DXGI",syncInterval,flags,unsigned(hr)));
        presentContractDirty_=false;
    }
    if (SUCCEEDED(hr)) {
        ++presentCount_;
        if(testCapacityHold_){
            // Hide only this frame's notification. After the next successful
            // Present, DXGI supplies the subsequent notifications normally.
            testCapacityHoldUntil_=0;
            if(pacing_&&presentCount_==480){
                testCapacityHoldUntil_=GetTickCount64()+3565;
                const auto host=std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count()/100;
                log::info("pacing-test",std::format("holding DXGI capacity notification for up to 3565 ms host={}",host));
            }
        }
        presentTiming_.bufferMs=split();
        const bool afterOk=!xess_||xess_->afterPresent();
        presentTiming_.afterMs=split();
        if(!afterOk){xessFailed_=true;status=Status::WindowFailure;return false;}
        return true;
    }
    ++failedPresentCount_;
    const HRESULT removed = device_ != nullptr ? device_->GetDeviceRemovedReason() : S_OK;
    log::error("present", std::format(
        "Present FAILED hr=0x{:X} sync={} flags=0x{:X} attempted={} failed={} removedReason=0x{:X}",
        static_cast<unsigned>(hr), syncInterval, flags,
        static_cast<unsigned long long>(attemptedPresentCount_),
        static_cast<unsigned long long>(failedPresentCount_),
        static_cast<unsigned>(removed)));
    // Device-lost class failures: dump DRED evidence (breadcrumbs + page
    // fault) before reporting the failure to the engine.
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET ||
        removed != S_OK) {
        ComPtr<ID3D12DeviceRemovedExtendedData> dred;
        if (device_ != nullptr && SUCCEEDED(device_->QueryInterface(IID_PPV_ARGS(&dred)))) {
            D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT crumbs{};
            if (SUCCEEDED(dred->GetAutoBreadcrumbsOutput(&crumbs))) {
                UINT count = 0;
                for (const D3D12_AUTO_BREADCRUMB_NODE* n = crumbs.pHeadAutoBreadcrumbNode;
                     n != nullptr && count < 8; n = n->pNext, ++count) {
                    log::error("present", std::format(
                        "DRED breadcrumb #{}: lastOp={} of {} on cmdList={} cmdQueue={}",
                        count, n->pLastBreadcrumbValue ? static_cast<int>(*n->pLastBreadcrumbValue) : -1,
                        n->BreadcrumbCount, n->pCommandList != nullptr ? "ptr" : "null",
                        n->pCommandQueue != nullptr ? "ptr" : "null"));
                }
                if (crumbs.pHeadAutoBreadcrumbNode == nullptr) {
                    log::error("present", "DRED breadcrumbs: none (CPU-side removal)");
                }
            }
            D3D12_DRED_PAGE_FAULT_OUTPUT fault{};
            if (SUCCEEDED(dred->GetPageFaultAllocationOutput(&fault))) {
                log::error("present", std::format("DRED pageFaultVA=0x{:X}",
                    static_cast<unsigned long long>(fault.PageFaultVA)));
            }
        }
        status = Status::DeviceFailure;
        return false;
    }
    status = Status::WindowFailure;
    return false;
}

PresentSink::FrameStatisticsDelta PresentSink::sampleFrameStatistics(){
    FrameStatisticsDelta delta;
    if(!swapChain_)return delta;
    DXGI_FRAME_STATISTICS stats{};
    delta.result=swapChain_->GetFrameStatistics(&stats);
    // DXGI_ERROR_FRAME_STATISTICS_DISJOINT: mode change or first frames; a
    // proxy swapchain may also refuse the query. Restart the baseline.
    if(FAILED(delta.result)){frameStatisticsBaseValid_=false;return delta;}
    if(frameStatisticsBaseValid_){
        delta.supported=true;
        delta.presents=presentCount_-frameStatisticsBasePresents_;
        // PresentCount is the one that counts frames the display actually
        // showed. PresentRefreshCount is a vblank index: its delta is just the
        // refresh count, so using it as "displayed" made every configuration
        // look like it displayed exactly refreshHz frames and made
        // refreshes-displayed structurally zero (bug found 2026-09-22).
        delta.displayed=uint64_t(stats.PresentCount-frameStatisticsBaseDisplayed_);
        delta.displayedRefresh=uint64_t(stats.PresentRefreshCount-frameStatisticsBasePresentRefresh_);
        delta.refreshes=uint64_t(stats.SyncRefreshCount-frameStatisticsBaseSyncRefresh_);
    }
    UINT lastPresent=0;
    if(SUCCEEDED(swapChain_->GetLastPresentCount(&lastPresent)))delta.ahead=int64_t(lastPresent)-int64_t(stats.PresentCount);
    frameStatisticsBaseValid_=true;
    frameStatisticsBasePresents_=presentCount_;
    frameStatisticsBaseDisplayed_=stats.PresentCount;
    frameStatisticsBasePresentRefresh_=stats.PresentRefreshCount;
    frameStatisticsBaseSyncRefresh_=stats.SyncRefreshCount;
    return delta;
}

void PresentSink::sampleDisplayLatency(){
    static const double frequency=[]{LARGE_INTEGER f{};QueryPerformanceFrequency(&f);return double(f.QuadPart);}();
    if(!swapChain_)return;
    DXGI_FRAME_STATISTICS stats{};
    if(FAILED(swapChain_->GetFrameStatistics(&stats))||!stats.SyncQPCTime.QuadPart){
        // Mode switch / DXGI_ERROR_FRAME_STATISTICS_DISJOINT: drop stale refresh window
        // and present baseline immediately so the next observation cannot fabricate deltas.
        resetRefreshPeriodWindow();
        lastDisplayedPresent_=0;
        lastPresentRefresh_=0;
        lastSyncRefreshForPrev_=0;
        return;
    }
    // Smooth measured vblank period with an 11-sample sliding window median of
    // dSyncQpc / dSyncRefresh (accepting only 1 <= dSyncRefresh <= 8 and dSyncQpc > 0).
    if(lastSyncQpc_&&stats.SyncRefreshCount>lastSyncRefresh_&&stats.SyncQPCTime.QuadPart>lastSyncQpc_){
        const UINT dr=stats.SyncRefreshCount-lastSyncRefresh_;
        if(dr>=1&&dr<=8){
            const double sampleQpc=double(stats.SyncQPCTime.QuadPart-lastSyncQpc_)/double(dr);
            refreshPeriodWindow_[refreshPeriodNext_]=sampleQpc;
            refreshPeriodNext_=(refreshPeriodNext_+1)%kRefreshPeriodWindow;
            if(refreshPeriodCount_<kRefreshPeriodWindow)++refreshPeriodCount_;
            std::array<double,kRefreshPeriodWindow> sorted{};
            std::copy_n(refreshPeriodWindow_.begin(),refreshPeriodCount_,sorted.begin());
            std::sort(sorted.begin(),sorted.begin()+std::ptrdiff_t(refreshPeriodCount_));
            refreshQpc_=(refreshPeriodCount_%2)
                ?sorted[refreshPeriodCount_/2]
                :0.5*(sorted[refreshPeriodCount_/2-1]+sorted[refreshPeriodCount_/2]);
            syncScanoutMonitorPeriod();
        }
    }
    lastSyncQpc_=stats.SyncQPCTime.QuadPart;lastSyncRefresh_=stats.SyncRefreshCount;
    if(stats.PresentCount==lastDisplayedPresent_){
        if(lastDisplayedPresent_&&stats.SyncRefreshCount>lastSyncRefreshForPrev_)
            lastSyncRefreshForPrev_=stats.SyncRefreshCount;
        return;
    }
    const UINT previous=lastDisplayedPresent_;
    lastDisplayedPresent_=stats.PresentCount;
    const double period=refreshQpc_>0?refreshQpc_:displayRefreshHz_>=1?frequency/displayRefreshHz_:0;
    const bool scanoutDated=!vrrActive_&&period>0&&stats.SyncRefreshCount>=stats.PresentRefreshCount&&stats.SyncRefreshCount-stats.PresentRefreshCount<=16;
    const double scanout=scanoutDated
        ?double(stats.SyncQPCTime.QuadPart)-double(stats.SyncRefreshCount-stats.PresentRefreshCount)*period
        :double(stats.SyncQPCTime.QuadPart);
    const int64_t scanoutQpc=int64_t(std::llround(scanout));
    // Track true scanout displayed/drops/repeats between consecutive PresentCount observations.
    // Because synchronous Present()-time polling can observe dp > 1 when multiple vblanks elapse
    // between presents (e.g. early-released 60 fps on 144 Hz yields dp=2, dr=4..5 with 0 real drops),
    // track `lastSyncRefreshForPrev_` whenever an intermediate poll still sees `previous` on screen:
    // those refreshes are proven repeats of `previous`, leaving `availableRefreshes = dr - confirmedRepeats`
    // for the `dp` presents. Any `dp > availableRefreshes` is mathematically guaranteed dropped unseen
    // (catching both direct dp > dr and 60/120 Hz repeat-1 + drop-1 dp=2, dr=2 with zero false positives).
    if(scanoutLastQpc_>0&&scanoutQpc>scanoutLastQpc_&&double(scanoutQpc-scanoutLastQpc_)>2.0*frequency){
        // Long idle/pause gap: restart scanout rate anchor so pause time does not skew displayedFps.
        scanoutFirstQpc_=scanoutQpc;scanoutLastQpc_=scanoutQpc;
        scanoutDisplayed_=0;scanoutDrops_=0;scanoutRepeats_=0;
    }else if(!previous||scanoutFirstQpc_==0){
        scanoutFirstQpc_=scanoutQpc;scanoutLastQpc_=scanoutQpc;
    }else if(stats.PresentCount>previous&&stats.PresentRefreshCount>=lastPresentRefresh_){
        const UINT dp=stats.PresentCount-previous;
        const UINT dr=stats.PresentRefreshCount-lastPresentRefresh_;
        const UINT confirmedRepeats=lastSyncRefreshForPrev_>lastPresentRefresh_
            ?std::min(dr,lastSyncRefreshForPrev_-lastPresentRefresh_):0u;
        const UINT availableRefreshes=dr-confirmedRepeats;
        const UINT provenDrops=dp>availableRefreshes?dp-availableRefreshes:0u;
        const UINT displayedNow=dp-provenDrops;
        scanoutDisplayed_+=displayedNow;
        if(provenDrops){scanoutDrops_+=provenDrops;replacedPresents_+=provenDrops;}
        if(dr>displayedNow)scanoutRepeats_+=dr-displayedNow;
        if(scanoutQpc>scanoutLastQpc_)scanoutLastQpc_=scanoutQpc;
    }
    lastPresentRefresh_=stats.PresentRefreshCount;
    lastSyncRefreshForPrev_=std::max(stats.PresentRefreshCount,stats.SyncRefreshCount);
    if(!scanoutDated)return;
    // Presents shown since the previous sample are only dated through the
    // newest one: under VSync each holds at least one vblank, so present p was
    // on screen no later than (PresentCount - p) vblanks earlier. Counting them
    // with that bound keeps bursts of late frames in the sample instead of
    // keeping only the newest (and least delayed) one of each burst. The
    // bound is only tight for a burst: presents issued at most about one
    // refresh apart. After an idle gap the older present's vblank is unknown
    // and it is skipped; dating it through the bound reported a 60 fps frame
    // on a 320 Hz panel, shown ~5 ms after its Present, as ~19 ms (31 ms) when
    // the statistics trailed by one (two) presents (2026-10-14).
    double newestQpc=0;
    for(const auto& pending:pendingPresents_)if(pending.qpc&&pending.id==stats.PresentCount)newestQpc=double(pending.qpc);
    for(const auto& pending:pendingPresents_){
        if(!pending.qpc||pending.id>stats.PresentCount||(previous&&pending.id<=previous)||stats.PresentCount-pending.id>=pendingPresents_.size())continue;
        if(pending.replaceable&&pending.id!=stats.PresentCount)continue;
        if(pending.id!=stats.PresentCount&&(!newestQpc||newestQpc-double(pending.qpc)>double(stats.PresentCount-pending.id)*period*1.25))continue;
        const double ms=(scanout-double(stats.PresentCount-pending.id)*period-double(pending.qpc))*1000.0/frequency;
        // PERMANENT INVARIANT (AGENTS.md — 60/120 Hz fixed-refresh frame pacing & 1% low):
        // Downward-only non-ratcheting latch refinement. NEVER add a +0.001/frame upward ratchet
        // (which ratcheted latchMs_ upward under early-released presents and silently killed
        // DisplayLockedPacing after ~20-27 s). Refining downward only from genuine [0.5, 2.0] ms
        // scanouts is monotonically safe even while display lock is active because a frame cannot
        // physically scan out faster than the hardware latch.
        if(pending.id==stats.PresentCount&&ms>=0.5&&ms<=2.0)
            latchMs_=std::clamp(std::min(latchMs_,ms),0.5,2.0);
        if(ms>=0&&ms<1000&&displayLatencyMs_.size()<4096)displayLatencyMs_.push_back(ms);
    }
}
int64_t PresentSink::confirmedOrderedPresentVblank() const {
    return scanoutMonitor_&&lastOrderedPresentId_
        ?scanoutMonitor_->confirmedVblank(lastOrderedPresentId_,lastOrderedPresentQpc_):0;
}

PresentSink::RefreshGrid PresentSink::refreshGrid()const{
    static const double frequency=[]{LARGE_INTEGER f{};QueryPerformanceFrequency(&f);return double(f.QuadPart);}();
    RefreshGrid grid;
    if(testVirtualRefreshHz_>=1.0&&virtualGridEpoch100ns_>0){
        LARGE_INTEGER nowQpc{};QueryPerformanceCounter(&nowQpc);
        const int64_t now100ns=int64_t(double(nowQpc.QuadPart)*1e7/frequency);
        const double period100ns=1e7/testVirtualRefreshHz_;
        grid.lastVblank100ns=virtualGridEpoch100ns_+int64_t(std::floor(double(now100ns-virtualGridEpoch100ns_)/period100ns)*period100ns);
        grid.period100ns=period100ns;
        grid.nominalPeriod100ns=period100ns;
        grid.latch100ns=std::min(5000.0,period100ns*0.30);
        grid.measured=true;
        grid.virtualGrid=true;
        return grid;
    }
    grid.nominalPeriod100ns=displayRefreshHz_>=1.0?1e7/displayRefreshHz_:0.0;
    grid.measured=(refreshPeriodCount_>=3&&refreshQpc_>0);
    const double period=grid.measured?refreshQpc_:(displayRefreshHz_>=1.0?frequency/displayRefreshHz_:refreshQpc_);
    if(!lastSyncQpc_||period<=0)return grid;
    grid.lastVblank100ns=int64_t(double(lastSyncQpc_)*1e7/frequency);
    grid.period100ns=period*1e7/frequency;
    const double periodMs=period*1000.0/frequency;
    grid.latch100ns=std::min(latchMs_,periodMs*0.30)*10000.0;
    grid.virtualGrid=false;
    return grid;
}
PresentSink::DisplayLatencySummary PresentSink::takeDisplayLatency(){
    static const double frequency=[]{LARGE_INTEGER f{};QueryPerformanceFrequency(&f);return double(f.QuadPart);}();
    DisplayLatencySummary summary;
    summary.replacedAtLeast=replacedPresents_;replacedPresents_=0;
    summary.scanoutDisplayed=scanoutDisplayed_;
    summary.scanoutDrops=scanoutDrops_;
    summary.scanoutRepeats=scanoutRepeats_;
    summary.scanoutElapsedMs=(scanoutFirstQpc_>0&&scanoutLastQpc_>scanoutFirstQpc_)
        ?double(scanoutLastQpc_-scanoutFirstQpc_)*1000.0/frequency:0.0;
    const bool hadScanout=scanoutDisplayed_>0;
    scanoutDisplayed_=0;scanoutDrops_=0;scanoutRepeats_=0;
    if(hadScanout)scanoutFirstQpc_=scanoutLastQpc_;
    else{scanoutFirstQpc_=0;scanoutLastQpc_=0;}
    auto& values=displayLatencyMs_;
    if(!values.empty()){
        std::sort(values.begin(),values.end());
        summary.samples=values.size();summary.p50Ms=values[(values.size()-1)/2];
        summary.p95Ms=values[std::min(values.size()-1,(values.size()*95+99)/100-1)];summary.maxMs=values.back();
        values.clear();
    }
    ComPtr<IDXGISwapChainMedia> media;
    DXGI_FRAME_STATISTICS_MEDIA statistics{};
    if(displayLatencyEnabled_&&!xess_&&swapChain_&&SUCCEEDED(swapChain_.As(&media))&&SUCCEEDED(media->GetFrameStatisticsMedia(&statistics)))
        summary.compositionMode=int(statistics.CompositionMode);
    lastCompositionMode_.store(summary.compositionMode,std::memory_order_relaxed);
    return summary;
}

bool PresentSink::configurePacing(bool enabled,bool vsync,bool tearing){
    verifyRecoveredSignal_=false;
    if(desc_.vsync!=vsync||desc_.tearing!=tearing)presentContractDirty_=true;
    // XeSS owns pacing, but its proxy accepts DXGI VSync independently.
    // Do not install another latency waiter on the provider swap chain.
    if(xess_){pacing_=false;capacityAcquired_=false;desc_.vsync=xess_&&vsync;desc_.tearing=tearing;log::info("pacing",std::format("provider={} applicationWait=0 vsync={} tearing={}","XeSS",desc_.vsync,desc_.tearing));return !enabled;}
    const unsigned latency=engine::dxgiMaximumFrameLatency(enabled);
    const HRESULT hr=latencyHandle_?swapChain_->SetMaximumFrameLatency(latency):enabled?E_NOTIMPL:S_OK;
    pacing_=enabled&&SUCCEEDED(hr);desc_.vsync=vsync;desc_.tearing=tearing;capacityAcquired_=false;
    unsigned stale=0;
    if(pacing_){
        // Re-arm. The latency object keeps the counts released while nobody
        // waited (latency 3 outside VSync), and one wait per present only holds
        // whatever queue depth existed at the switch. Probe 2026-10-14
        // (tmp/claude-latency-min-20261013/dxgi_semaphore_probe.cpp, 320 Hz):
        // after 600 unwaited Automatic presents the waits never blocked and
        // 7 presents stayed queued; with the stale counts dropped the depth
        // matched a fresh chain. Let queued presents retire (bounded), drop the
        // counts, then allow exactly one present before the first wait, so an
        // empty queue (paused, first frame) cannot stall on a count that never comes.
        const auto until=GetTickCount64()+100;
        // Sleep(1) rounds to the system tick (~15.6 ms: the app does not raise
        // the global timer resolution), so the queue could have retired a whole
        // tick before this noticed. Poll every 0.5 ms on a high-resolution timer.
        HANDLE retireTimer=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);
        for(;;){
            UINT last=0;DXGI_FRAME_STATISTICS stats{};
            if(FAILED(swapChain_->GetLastPresentCount(&last))||FAILED(swapChain_->GetFrameStatistics(&stats))||last==stats.PresentCount||GetTickCount64()>until)break;
            LARGE_INTEGER due{};due.QuadPart=-5000; // 0.5 ms relative
            if(!retireTimer||!SetWaitableTimer(retireTimer,&due,0,nullptr,nullptr,FALSE)||WaitForSingleObject(retireTimer,2)==WAIT_FAILED)Sleep(1);
        }
        if(retireTimer)CloseHandle(retireTimer);
        while(stale<4096&&WaitForSingleObject(latencyHandle_,0)==WAIT_OBJECT_0)++stale;
        capacityAcquired_=true;
    }
    if (scanoutMonitor_) {
        const bool wantMonitor = shouldRunScanoutMonitor();
        if (!wantMonitor && scanoutMonitor_->isRunning()) {
            scanoutMonitor_->stop();
            LARGE_INTEGER nowQpc{};
            QueryPerformanceCounter(&nowQpc);
            scanoutMonitor_->reset(nowQpc.QuadPart);
        } else if (wantMonitor && !scanoutMonitor_->isRunning()) {
            LARGE_INTEGER nowQpc{};
            QueryPerformanceCounter(&nowQpc);
            scanoutMonitor_->reset(nowQpc.QuadPart);
            syncScanoutMonitorPeriod();
            scanoutMonitor_->start(swapChain_.Get());
        }
    }
    log::info("pacing",std::format("DXGI enabled={} maximumLatency={} vsync={} tearing={} hr=0x{:X} staleLatencyCounts={}",enabled,enabled?1:3,vsync,tearing,unsigned(hr),stale));
    return SUCCEEDED(hr);
}
bool PresentSink::waitPresentationReady(unsigned ms){
    if(!pacing_||!latencyHandle_||capacityAcquired_)return true;
    const auto handle=latencyHandle();
    if(!handle){if(ms)Sleep(ms);return false;} // injected timeout
    const auto result=WaitForSingleObject(handle,ms);
    if(result==WAIT_OBJECT_0)markPresentationReady();
    if(result==WAIT_FAILED){log::warn("pacing",std::format("DXGI capacity wait failed error={}",GetLastError()));configurePacing(false,desc_.vsync,desc_.tearing);return true;}
    return capacityAcquired_;
}

std::optional<UINT> PresentSink::retiredPresentCount()const{
    UINT submitted=0;
    DXGI_FRAME_STATISTICS stats{};
    if(!swapChain_||swapChain_->GetLastPresentCount(&submitted)!=S_OK||
       swapChain_->GetFrameStatistics(&stats)!=S_OK||submitted==0||submitted!=stats.PresentCount)return std::nullopt;
    return submitted;
}

bool PresentSink::probeOccluded(){
    if(!occluded_||!swapChain_)return occluded_;
    const HRESULT hr=swapChain_->Present(0,DXGI_PRESENT_TEST);
    if(hr==S_OK){
        occluded_=false;
        if(scanoutMonitor_){
            LARGE_INTEGER nowQpc{};
            QueryPerformanceCounter(&nowQpc);
            scanoutMonitor_->observeDisjoint(nowQpc.QuadPart);
        }
        resetScanoutPace();
    }else if(hr==DXGI_STATUS_OCCLUDED){
        occluded_=true;
    }
    return occluded_;
}

bool PresentSink::recoverPresentationCapacity(){
    if(waitPresentationReady(0))return true;
    if(!swapChain_)return false;
    UINT submitted=0;
    DXGI_FRAME_STATISTICS stats{};
    const HRESULT lastHr=swapChain_->GetLastPresentCount(&submitted);
    const HRESULT statsHr=swapChain_->GetFrameStatistics(&stats);
    const bool disjoint=(statsHr==DXGI_ERROR_FRAME_STATISTICS_DISJOINT);
    const std::optional<UINT> retired=(lastHr==S_OK&&statsHr==S_OK&&submitted!=0&&submitted==stats.PresentCount)
        ? std::optional<UINT>(submitted) : std::nullopt;
    if(occluded_||disjoint||!retired){
        const HRESULT testHr=swapChain_->Present(0,DXGI_PRESENT_TEST);
        if(testHr==DXGI_STATUS_OCCLUDED){
            if(!occluded_)log::info("pacing","swapchain occluded during DXGI capacity stall; holding recovery until visible");
            occluded_=true;
            return false;
        }
        if((occluded_||disjoint)&&testHr==S_OK){
            const bool wasOccluded=occluded_;
            occluded_=false;
            const auto signal=WaitForSingleObject(latencyHandle_,0);
            if(signal!=WAIT_OBJECT_0&&signal!=WAIT_TIMEOUT)return false;
            verifyRecoveredSignal_=signal==WAIT_TIMEOUT;
            capacityAcquired_=true;
            if(scanoutMonitor_){
                LARGE_INTEGER nowQpc{};
                QueryPerformanceCounter(&nowQpc);
                scanoutMonitor_->observeDisjoint(nowQpc.QuadPart);
            }
            resetScanoutPace();
            log::info("pacing",std::format("recovered live DXGI capacity after {} (testHr=0x{:X} statsHr=0x{:X} submitted={})",
                wasOccluded?"occlusion":"disjoint",unsigned(testHr),unsigned(statsHr),submitted));
            return true;
        }
        if(!retired)return false;
    }
    // A present retired without a usable notification. Consume any count that
    // arrived during the queries so this one allowance does not duplicate it.
    const auto signal=WaitForSingleObject(latencyHandle_,0);
    if(signal!=WAIT_OBJECT_0&&signal!=WAIT_TIMEOUT)return false;
    // If a notification arrives after this check, it can belong to the already
    // retired present. Confirm retirement before using it to grant capacity again.
    verifyRecoveredSignal_=signal==WAIT_TIMEOUT;
    capacityAcquired_=true;
    log::info("pacing",std::format("recovered live DXGI capacity submitted={} retired={} notification={}",
        *retired,*retired,signal==WAIT_OBJECT_0));
    return true;
}

bool PresentSink::waitForQueueIdle()
{
    if (queue_ == nullptr || device_ == nullptr) return true;
    if (!idleFence_ && FAILED(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&idleFence_)))) return false;
    if (!idleEvent_) {
        idleEvent_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (idleEvent_ == nullptr) return false;
    }
    bool completed = false;
    const uint64_t target = ++idleFenceValue_;
    const HRESULT signal = queue_->Signal(idleFence_.Get(), target);
    const HRESULT wait = SUCCEEDED(signal) ? idleFence_->SetEventOnCompletion(target, idleEvent_) : signal;
    if (SUCCEEDED(wait)) {
        const DWORD result = WaitForSingleObject(idleEvent_, 5000);
        completed = result == WAIT_OBJECT_0;
        if (result != WAIT_OBJECT_0) log::warn("present", std::format("queue idle wait result={}", result));
    } else {
        log::warn("present", std::format("queue idle setup failed hr=0x{:X}", static_cast<unsigned>(wait)));
    }
    return completed;
}

bool PresentSink::resizeDue() const
{
    // After a failure, wait 0.2, 0.4 ... up to 3.2 s before the next attempt; the old
    // buffers keep presenting (stretched) meanwhile.
    return resizeFailures_ == 0 ||
        GetTickCount64() - lastResizeFailureMs_ >= (100ull << std::min<uint32_t>(resizeFailures_, 5));
}

void PresentSink::resize(uint32_t width, uint32_t height)
{
    if (width == 0 || height == 0) return;
    if (width == width_ && height == height_) return;
    if (!resizeDue()) return;
    diagnostics::CpuStallTrace trace("resize-stall");
    const UINT flags = swapChainFlags_;
    // DXGI spec compliance before ResizeBuffers: wait for outstanding GPU
    // work on the presenting queue, pause scanout polling, then release ALL back-buffer references.
    if (!waitForQueueIdle()) return;
    trace.mark("queueIdle");
    const bool hadMonitor = scanoutMonitor_ != nullptr && scanoutMonitor_->isRunning();
    if (hadMonitor) scanoutMonitor_->stop();
    for (auto& b : backBuffers_) b.Reset();
    trace.mark("releaseBuffers");
    HRESULT hr = swapChain_->ResizeBuffers(bufferCount_, width, height,
        desc_.hdr10?DXGI_FORMAT_R10G10B10A2_UNORM:desc_.hdr?DXGI_FORMAT_R16G16B16A16_FLOAT:DXGI_FORMAT_R8G8B8A8_UNORM, flags);
    trace.mark("resizeBuffers");
    if (FAILED(hr)) {
        ++resizeFailures_;
        lastResizeFailureMs_ = GetTickCount64();
        // DXGI_ERROR_INVALID_CALL with our own references released means another module
        // still holds a back buffer: an overlay or capture hook in this process.
        if (resizeFailures_ <= 3 || (resizeFailures_ & (resizeFailures_ - 1)) == 0)
            log::error("present", std::format("ResizeBuffers FAILED hr=0x{:X} (queue idle, buffers released; failures in a row={}; "
                "an injected overlay/capture hook can hold the buffers)", static_cast<unsigned>(hr), resizeFailures_));
        refetchBackBuffers();
        if (hadMonitor && shouldRunScanoutMonitor()) {
            LARGE_INTEGER nowQpc{};
            QueryPerformanceCounter(&nowQpc);
            scanoutMonitor_->observeDisjoint(nowQpc.QuadPart);
            scanoutMonitor_->start(swapChain_.Get());
        }
        return;
    }
    if (resizeFailures_ > 0) log::info("present", std::format("ResizeBuffers recovered after {} failures", resizeFailures_));
    resizeFailures_ = 0;
    // #524: ResizeBuffers can reset swapchain color space on some drivers/HDR transitions;
    // re-apply the configured HDR10 / scRGB / SDR color space after resize succeeds.
    if (!applyColorSpace()) {
        log::warn("present", "SetColorSpace1 after ResizeBuffers failed; continuing with resized buffers");
    }
    if (!refetchBackBuffers()) return;
    trace.mark("refetchBuffers");
    width_ = width;
    height_ = height;
    scBufferWidth_ = width_;
    scBufferHeight_ = height_;
    bufferExtentW_ = width_;
    bufferExtentH_ = height_;
    pendingResize_ = true;
    resetScanoutState();
    syncScanoutMonitorPeriod();
    if (shouldRunScanoutMonitor()) scanoutMonitor_->start(swapChain_.Get());
    log::info("present", std::format("present-sink: resized to {}x{}", width_, height_));
}

void PresentSink::shutdown()
{
    if(latencyHandle_){CloseHandle(latencyHandle_);latencyHandle_=nullptr;}
    pacing_=false;capacityAcquired_=false;verifyRecoveredSignal_=false;occluded_=false;
    // Dependency order (s10, proven by the 0x87D matrix): backbuffers ->
    // swapchain -> window -> factory. The window must OUTLIVE the swapchain:
    // with the D3D12 debug layer active, releasing a flip swapchain whose
    // target HWND is already destroyed raises exception 0x87D in
    // KERNELBASE (WER event 1000, observed t10-L1 2026-09-04). The swapchain
    // must also be released BEFORE the D3D12 queue it presents on.
    if (shutdownCalled_) return; // second call (destructor) has nothing left
    shutdownCalled_ = true;
    // Stop and release the scanout monitor before touching backbuffers/swapchain
    // so the polling thread never holds an extra IDXGISwapChain ref during teardown.
    scanoutMonitor_.reset();
    // XeSS owns a proxy swapchain and may have copied tagged inputs on the
    // presenting queue. Its shutdown contract requires that work to finish.
    waitForQueueIdle();
    idleFence_.Reset();
    if (idleEvent_) { CloseHandle(idleEvent_); idleEvent_ = nullptr; }
    idleFenceValue_ = 0;
    log::info("present", "sink-shutdown: sub-step backbuffers-release");
    for (auto& b : backBuffers_) b.Reset();
    log::info("present", "sink-shutdown: sub-step swapchain-release");
    if (swapChain_ != nullptr) {
        swapChain_->AddRef();
        const ULONG rc = swapChain_->Release();
        log::info("present", std::format("sink-shutdown: swapchain pre-release refcount={} (2 = only our ComPtr + probe)", rc));
    }
    swapChain_.Reset();swapChain4_.Reset();
    xess_.reset();
    log::info("present", "sink-shutdown: sub-step window-destroy-last");
    if (hwnd_ != nullptr && !desc_.targetWindow) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) break;
        }
    }
    log::info("present", "sink-shutdown: sub-step factory-release");
    factory_.Reset();

    hwnd_ = nullptr; // borrowed HWNDs are cleared too, never destroyed here
    queue_ = nullptr; // owner may release its queue immediately after shutdown
    device_ = nullptr;
    log::info("present", "sink-shutdown: complete");
}

} // namespace veyra::gfx
