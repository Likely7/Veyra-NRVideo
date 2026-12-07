#pragma once
#include "veyra/engine/FrameRateWindow.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

namespace veyra::gfx {

struct ScanoutSampleInput {
    uint32_t presentCount = 0;
    uint32_t presentRefreshCount = 0;
    uint32_t syncRefreshCount = 0;
    int64_t syncQpc = 0;
    double periodQpc = 0.0;
    bool vrrActive = false;
    int64_t observedQpc = 0;
};

struct ScanoutTelemetry {
    bool supported = false;
    bool fixedRefreshSlotCounters = false; // drops and repeats are defined only for fixed refresh
    bool composed = false;
    int compositionMode = -1;
    double fps = 0.0;
    std::optional<double> low1Fps;        // raw single-frame DXGI 1% low (diagnostics / hard gates)
    std::optional<double> displayLow1Fps; // 200 ms DXGI micro-window 1% low (monitor-agnostic live UI/OSD)
    uint64_t displayedTotal = 0;
    uint64_t dropsTotal = 0;
    uint64_t repeatsTotal = 0;
    uint64_t multiRepeatsTotal = 0;
};

// Pure DXGI scanout telemetry tracker (header-only, no Win32/DXGI headers).
// Converts DXGI_FRAME_STATISTICS observations into true displayed FPS, 1% low,
// proven drops, and confirmed repeats without fabricating cross-gap intervals.
class ScanoutTelemetryTracker {
public:
    explicit ScanoutTelemetryTracker(double qpcFrequency = 10000000.0)
        : qpcFreq_(qpcFrequency) {}

    void setQpcFrequency(double qpcFrequency) {
        qpcFreq_ = qpcFrequency;
    }

    void reset(int64_t nowQpc = 0) {
        hasLast_ = false;
        lastPresentCount_ = 0;
        lastPresentRefresh_ = 0;
        lastSyncRefreshForPrev_ = 0;
        lastScanout100ns_ = 0;
        displayedTotal_ = 0;
        dropsTotal_ = 0;
        repeatsTotal_ = 0;
        multiRepeatsTotal_ = 0;
        pace_.reset();
        if (nowQpc > 0) {
            epochQpc_ = nowQpc;
            rate_.reset(qpcTo100ns(nowQpc));
        } else {
            epochQpc_ = 0;
            rate_.reset(0);
        }
    }

    void resetPace() {
        pace_.reset();
    }

    void observe(const ScanoutSampleInput& s) {
        if (qpcFreq_ <= 0.0) return;
        if (s.vrrActive ? (s.presentCount == 0 || s.observedQpc <= 0) : s.syncQpc <= 0) return;
        if (epochQpc_ == 0) epochQpc_ = s.vrrActive ? s.observedQpc : s.syncQpc;

        const bool modeChanged = s.vrrActive != lastVrr_;
        const bool samePresent = hasLast_ && s.presentCount == lastPresentCount_;
        if (samePresent && !modeChanged) {
            if (!s.vrrActive && s.syncRefreshCount > lastSyncRefreshForPrev_)
                lastSyncRefreshForPrev_ = s.syncRefreshCount;
            return;
        }

        // In VRR the driver sync timestamp can predate the present being
        // reported. Use the first observation of the displayed ID for rate
        // and 200 ms windows. It does not give a per-frame scanout timestamp.
        const bool exactSync = !s.vrrActive && s.syncRefreshCount == s.presentRefreshCount;
        const bool canBackdate = !s.vrrActive && s.periodQpc > 0.0 &&
            s.syncRefreshCount > s.presentRefreshCount &&
            (s.syncRefreshCount - s.presentRefreshCount) <= 16u;
        const bool dated = exactSync || canBackdate || s.vrrActive;
        const int64_t scanoutQpc = s.vrrActive ? s.observedQpc : exactSync
            ? s.syncQpc
            : (canBackdate
                ? s.syncQpc - int64_t(std::llround(double(s.syncRefreshCount - s.presentRefreshCount) * s.periodQpc))
                : s.syncQpc);
        const int64_t scanout100ns = qpcTo100ns(scanoutQpc);

        if (!hasLast_ || modeChanged || s.presentCount < lastPresentCount_ ||
            (!s.vrrActive && s.presentRefreshCount < lastPresentRefresh_)) {
            hasLast_ = true;
            if (modeChanged) pace_.reset();
            lastVrr_ = s.vrrActive;
            lastPresentCount_ = s.presentCount;
            lastPresentRefresh_ = s.presentRefreshCount;
            lastSyncRefreshForPrev_ = (std::max)(s.presentRefreshCount, s.syncRefreshCount);
            lastScanout100ns_ = scanout100ns;
            rate_.reset(scanout100ns);
            pace_.breakContinuity();
            if (dated && !samePresent) pace_.complete(scanout100ns);
            if (s.vrrActive && !samePresent) ++displayedTotal_;
            return;
        }

        if (lastScanout100ns_ > 0 && scanout100ns > lastScanout100ns_ && (scanout100ns - lastScanout100ns_) > 20000000LL) {
            rate_.reset(scanout100ns);
            pace_.reset();
            if (dated) pace_.complete(scanout100ns);
            if (s.vrrActive) ++displayedTotal_;
            lastPresentCount_ = s.presentCount;
            lastPresentRefresh_ = s.presentRefreshCount;
            lastSyncRefreshForPrev_ = (std::max)(s.presentRefreshCount, s.syncRefreshCount);
            lastScanout100ns_ = scanout100ns;
            return;
        }

        const uint32_t dp = s.presentCount - lastPresentCount_;
        // In VRR several displayed IDs can share a refresh counter. A jump in
        // PresentCount proves only the latest observed ID was displayed.
        const uint32_t dr = s.vrrActive ? 0u : s.presentRefreshCount - lastPresentRefresh_;
        const uint32_t confirmedRepeats = lastSyncRefreshForPrev_ > lastPresentRefresh_
            ? (std::min)(dr, lastSyncRefreshForPrev_ - lastPresentRefresh_) : 0u;
        const uint32_t availableRefreshes = dr - confirmedRepeats;
        const uint32_t provenDrops = !s.vrrActive && dp > availableRefreshes ? (dp - availableRefreshes) : 0u;
        const uint32_t displayedNow = s.vrrActive ? 1u : dp - provenDrops;
        const uint32_t repeatsNow = dr > displayedNow ? (dr - displayedNow) : 0u;

        displayedTotal_ += displayedNow;
        dropsTotal_ += provenDrops;
        repeatsTotal_ += repeatsNow;
        if (!s.vrrActive && dr >= 3u && dp >= 1u) {
            ++multiRepeatsTotal_;
        }

        if (displayedNow > 0) rate_.complete(scanout100ns, displayedNow);
        if (s.vrrActive && dp > 1u) pace_.breakContinuity();
        if (dated && displayedNow == 1 && scanout100ns > lastScanout100ns_) {
            pace_.complete(scanout100ns);
        } else if (!dated || displayedNow > 1) {
            pace_.breakContinuity();
        }

        lastPresentCount_ = s.presentCount;
        lastPresentRefresh_ = s.presentRefreshCount;
        lastSyncRefreshForPrev_ = (std::max)(s.presentRefreshCount, s.syncRefreshCount);
        if (scanout100ns > lastScanout100ns_) lastScanout100ns_ = scanout100ns;
    }

    void observeDisjoint(int64_t nowQpc = 0) {
        (void)nowQpc;
        hasLast_ = false;
        lastPresentCount_ = 0;
        lastPresentRefresh_ = 0;
        lastSyncRefreshForPrev_ = 0;
        pace_.breakContinuity();
    }

    ScanoutTelemetry snapshot(int64_t nowQpc, bool active, int compositionMode = -1) const {
        ScanoutTelemetry t;
        t.compositionMode = compositionMode;
        t.composed = (compositionMode == 0);
        t.displayedTotal = displayedTotal_;
        t.dropsTotal = dropsTotal_;
        t.repeatsTotal = repeatsTotal_;
        t.multiRepeatsTotal = multiRepeatsTotal_;
        if (!active || !hasLast_ || displayedTotal_ < 2 || qpcFreq_ <= 0.0 || epochQpc_ == 0) {
            t.supported = false;
            return t;
        }
        const int64_t now100ns = nowQpc > 0 ? qpcTo100ns(nowQpc) : lastScanout100ns_;
        t.supported = true;
        t.fixedRefreshSlotCounters = !lastVrr_;
        t.fps = rate_.rate(now100ns);
        if (!lastVrr_) t.low1Fps = pace_.lowFpsAvg(now100ns);
        t.displayLow1Fps = pace_.lowFpsTimeWindowAvg(now100ns);
        return t;
    }

private:
    int64_t qpcTo100ns(int64_t qpc) const {
        return int64_t(std::llround(double(qpc - epochQpc_) * 1e7 / qpcFreq_)) + 1000000000LL;
    }

    double qpcFreq_ = 10000000.0;
    int64_t epochQpc_ = 0;
    bool hasLast_ = false;
    bool lastVrr_ = false;
    uint32_t lastPresentCount_ = 0;
    uint32_t lastPresentRefresh_ = 0;
    uint32_t lastSyncRefreshForPrev_ = 0;
    int64_t lastScanout100ns_ = 0;
    uint64_t displayedTotal_ = 0;
    uint64_t dropsTotal_ = 0;
    uint64_t repeatsTotal_ = 0;
    uint64_t multiRepeatsTotal_ = 0;
    veyra::engine::CountedFrameRateWindow rate_;
    veyra::engine::FramePaceWindow pace_;
};

} // namespace veyra::gfx
