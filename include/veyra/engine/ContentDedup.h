#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>

namespace veyra::engine {
// Repeated-picture removal and content cadence for live sources (2026-10-11,
// exact pictures 2026-10-12).
//
// A game locked to 30 or 40 fps behind a 60 Hz capture repeats pictures; frame
// generation then interpolates across a still pair, or across a doubled step
// where a blind sampler dropped a real picture. The content modes (auto /
// 30 / 50 / 60 fps) drop a sample here when its picture repeats the last kept
// one; "60->30" is CaptureHalfRate (every second sample), not this.
//
// A repeat is a sample with the same picture number as the last kept one: the
// capture callback (or the engine, for CPU frames) compares every component of
// the whole picture with the last new picture, and a sample within the
// capture-noise band but for a few isolated components keeps its number
// (PictureCompare.h). The first version
// judged 64x36 sampled points with an 8-level gate: a running HDR game seen
// from a still position lost most real pictures (6-16 kept of 60 per second,
// field log 2026-10-12). Numbers rather than pictures also keep a picture whose
// first sample the engine never read (mailbox overwrite).
//
// Kept frames get a content timestamp from a clamped phase-locked cadence: the
// picture changed after the previous sample and no later than this one, so the
// predicted time is clamped into that window. Regular content (30 in 58 Hz,
// 40 in 60 Hz) gets evenly spaced timestamps that are never later than the
// sample; hitches and variable rates keep their sample times.
//
// Repetition in a quiet menu is not a measurement of its rendering cadence.
// Keep refreshing stills after the ordinary duplicate slots, and train the
// content clock only on pictures that actually change. For graph FG on a
// 60 Hz card, a learned 30 Hz cadence also sets the still refresh interval.
class ContentDedup {
public:
    struct Decision {
        bool keep = true;
        int64_t contentPts = 0;   // 100 ns, kept frames
        int64_t interval = 0;     // 100 ns from the previous kept frame (0 = unknown)
        int64_t holdInterval = 0; // static refresh cadence, not the preceding hitch span
        int64_t lateSampleLag = 0; // extra sample slot on a fitted moving 30 Hz cadence
        const char* reason = "first";
    };
    struct Stats {
        uint64_t observed = 0, kept = 0, repeats = 0, held = 0, blind = 0, overlays = 0;
        uint64_t regular = 0, irregular = 0;
        double maxShiftMs = 0;    // largest sample-to-content correction
    };

    void reset() {
        haveKept_ = haveContent_ = skipSpan_ = holding_ = false; kept_ = 0; prevSample_ = 0; lastKeptSample_ = 0; lastContent_ = 0;
        timeCount_ = 0; timeHead_ = 0; period_ = 0; misses_ = 0;
        rateCount_ = rateHead_ = 0; observedPeriod_ = 0; nominalPeriod_ = 0; ratePictures_=rateLastPicture_=rateLastSequence_=0;
        halfRateSamples_.fill(0); halfRateRepeats_={}; halfRateSeen_=0; halfRateOrigin_=0;
        contentShift_ = 0; phaseReference_ = 0; carryingShift_ = false; resetPhaseEase();
        lastLarge_ = largeBeat_ = 0;
    }
    // picture: picture number of the sample, or nullptr (no CPU picture: keep everything).
    // hintPeriod: expected content period of the selected content rate, 0 = unknown.
    // captureSequence is supplied only with all-callback PictureReference ids:
    // their low 56 bits count new pictures even if the engine missed a sample.
    // Engine-only comparisons have no knowledge of skipped pictures, so pass 0.
    // smallChange: the picture differs from the last new one in only a few
    // thousand components (PictureReference::Result::over below its decided
    // bound) and frame generation pairs the kept frames (A2, see offBeatOverlay()).
    Decision observe(const uint64_t* picture, int64_t pts, int64_t transport, bool boundary,
                     int64_t hintPeriod = 0, uint64_t captureSequence = 0, bool preserveCaptureCadence = false,
                     bool smallChange = false) {
        Decision d;
        ++stats_.observed;
        if (transport <= 0) transport = 166667;
        const int64_t previous = prevSample_;
        const bool continuous = haveKept_ && !boundary && pts > previous && pts - previous <= transport * 6;
        prevSample_ = pts;
        if (!picture) {
            // No CPU picture (hardware-decoded streams): keep everything. A
            // boundary (open, seek, settings change) re-anchors the cadence.
            ++stats_.blind; haveKept_ = false;
            if (boundary) { reset(); prevSample_ = pts; }
            return keep(d, pts, previous, transport, nullptr, Timing::Sample, "no-picture");
        }
        if (!continuous) {
            reset(); prevSample_ = halfRateOrigin_ = pts;
            return keep(d, pts, previous, transport, picture, Timing::Sample, boundary ? "boundary" : "first",0,captureSequence);
        }
        // An off-beat sample that changed only a small area (A2, 2.2.3 plan): see smallOverlay().
        const bool changed=*picture!=kept_;
        if(changed&&!smallChange)noteLargeChange(pts,transport);
        const bool overlay=changed&&smallChange&&offBeatOverlay(pts,transport);
        const bool repeated=*picture==kept_||overlay;
        if(transport>=150000&&transport<=185200)learnHalfRate(pts,transport,captureSequence,repeated);
        if(overlay){
            // The folded picture is no content change: its number must not count in the
            // next kept frame's rate step (contentFps read 60 for a 30 fps game, review P1).
            rateLastPicture_=*picture;rateLastSequence_=captureSequence;
            ++stats_.repeats;++stats_.overlays;d.keep=false;d.reason="overlay";return d;
        }
        if(repeated){
            // Wait at least one 24 Hz content period before holding at high
            // transport rates, where an ordinary picture spans more samples.
            constexpr int64_t slowContentPeriod=416667;
            if(legacyHold_||transport>=250000){
                // 2.2.0-2.2.3 rule, kept for slow transports and for A/B
                // (VEYRA_TEST_DEDUP_HOLD_PER_SAMPLE=1): hold every sample after
                // the third slot, or every second one on a learned 30-in-60 beat.
                const bool halfCadence = preserveCaptureCadence && nearHalfCadence(transport);
                const auto transportWait = transport >= 250000 ? transport * 7 / 8 :
                    std::max(transport * 23 / 8, slowContentPeriod);
                const auto wait = halfCadence ? (holding_ ? 2 : 4) * transport - transport / 4 :
                    (holding_ ? 0 : transportWait);
                if(pts-lastKeptSample_<wait){
                    ++stats_.repeats;d.keep=false;d.reason="repeat";return d;
                }
                holding_=true;
                ++stats_.held;
                d.holdInterval = halfCadence ? transport * 2 : transport;
                return keep(d, pts, previous, transport, picture,
                            halfCadence ? Timing::Hold : Timing::Sample, "hold");
            }
            // 2.1.9 rule restored (A1, 2.2.3 performance plan). A picture is a
            // still only after 2.5 content periods (at least 3 slots and one
            // 24 Hz period), and a still refreshes on the content beat, not on
            // every sample. Holding from the third slot made a 4-slot game frame
            // (a 26-28 fps hitch) a hold plus a 16.7 ms pair carrying 67 ms of
            // motion, which VFG High could not fit; a still map, pause or "no
            // signal" screen fed frame generation 60 pairs a second, and the
            // rejections it drew started the probe backoff that kept FG off
            // after the still ended. The first refresh lands on the content
            // grid (a whole number of periods), so motion that resumes on the
            // game's beat pairs with a full period again.
            const int64_t cadence=holdCadence(transport,hintPeriod);
            const int64_t tolerance=transport/4;
            int64_t due=cadence-tolerance;
            if(!holding_){
                const int64_t window=std::max({cadence*5/2,transport*3,slowContentPeriod})-tolerance;
                due=(window+cadence-1)/cadence*cadence-tolerance;
            }
            if(pts-lastKeptSample_<due){
                ++stats_.repeats;d.keep=false;d.reason="repeat";return d;
            }
            holding_=true;
            ++stats_.held;
            d.holdInterval=cadence;
            const bool halfCadence=preserveCaptureCadence&&smoothHalfCadence(transport);
            return keep(d, pts, previous, transport, picture,
                        halfCadence ? Timing::Hold : Timing::Sample, "hold");
        }
        holding_ = false;
        return keep(d, pts, previous, transport, picture, Timing::Cadence, "new", hintPeriod,
                    captureSequence, preserveCaptureCadence);
    }
    // A failed constant-period fit is not an unknown content rate. Measure the
    // moving pictures separately, including genuinely varying game cadence.
    // Held static-screen refreshes do not manufacture new content observations.
    double contentFps() const { const auto period=measuredPeriod();return period > 0 ? 1e7 / double(period) : 0.0; }
    int64_t intervalHint(int64_t transport) const {
        return std::max(transport, measuredPeriod() > 0 ? measuredPeriod() : transport);
    }
    bool nearHalfCadence(int64_t transport) const {
        return transport > 0 && std::llabs(measuredPeriod() - transport * 2) <= transport / 8;
    }
    // Smooth nominal period for pair-phase scheduling: survives transient 2-frame
    // console drops (30 -> 24-28 fps) without slamming contentLagReserve to zero.
    int64_t nominalPeriod(int64_t transport) const {
        if (nominalPeriod_ > 0) return std::max(transport, nominalPeriod_);
        return intervalHint(transport);
    }
    bool smoothHalfCadence(int64_t transport) const {
        if (transport <= 0) return false;
        if (nearHalfCadence(transport)) return true;
        return nominalPeriod_ >= transport * 16 / 10 && nominalPeriod_ <= transport * 26 / 10;
    }
    const Stats& stats() const { return stats_; }
    // A content beat has been fitted (nominalPeriod() no longer falls back to the transport).
    bool cadenceLearned() const { return nominalPeriod_ > 0; }
    // true: the 2.2.0-2.2.3 still rule (hold every sample after the third slot).
    void setLegacyHold(bool legacy) { legacyHold_ = legacy; }
    // Refresh interval of a still picture: the content period in whole samples
    // (a 26-28 fps game in 60 Hz holds every second sample like a 30 fps one),
    // two samples when no period is known yet, at most 15 fps.
    int64_t holdCadence(int64_t transport, int64_t hintPeriod = 0) const {
        if (transport <= 0) return 0;
        int64_t period = nominalPeriod_ > 0 ? nominalPeriod_ : measuredPeriod() > 0 ? measuredPeriod() :
            hintPeriod > 0 ? hintPeriod : transport * 2;
        period = std::min<int64_t>(period, 666667);
        // Half a sample rounds up: a 40 fps still (1.5 samples) refreshes every second one.
        // (25 ms is 1.49999 samples of 16.6667 ms, hence the small bias.)
        return std::max<int64_t>(1, int64_t(std::floor(double(period) / double(transport) + 0.501))) * transport;
    }
    bool suggestHalfRate()const{
        const auto [lo,hi]=std::minmax(halfRateRepeats_[0],halfRateRepeats_[1]);
        return halfRateSeen_>=halfRateSamples_.size()&&hi>=12&&lo*6<=hi;
    }

private:
    // A2 (2.2.3 performance plan): a HUD clock, a blinking cursor or a few noisy
    // components change a sample between two game frames. Kept, that sample is a
    // one-slot frame generation pair carrying no game motion, which VFG High
    // cannot fit (a rejected or expired group each; the 2026-11-02 field log kept
    // up to 18 such samples a second). On a game beat of 1.75 samples or longer,
    // a small change within 1.25 samples of the last kept picture is taken as a
    // repeat: the element shows at the game's rate, as with 60->30. The next
    // on-beat sample differs from the kept picture and is kept as new.
    // The game beat is also measured from large changes alone: an element that
    // changes on every sample from the start makes every sample new, so the fitted
    // content period would read one sample and never let this fold anything.
    bool offBeatOverlay(int64_t pts, int64_t transport) const {
        const auto fitted = nominalPeriod_ > 0 ? nominalPeriod_ : measuredPeriod();
        const auto large = lastLarge_ > 0 && pts - lastLarge_ <= 10000000 ? largeBeat_ : 0;
        return haveContent_ && transport > 0 && transport < 250000 && std::max(fitted, large) >= transport * 7 / 4 &&
            pts - lastKeptSample_ <= transport * 5 / 4;
    }
    void noteLargeChange(int64_t pts, int64_t transport) {
        if (lastLarge_ > 0) {
            const auto gap = pts - lastLarge_;
            if (gap >= transport / 2 && gap <= transport * 5) largeBeat_ = largeBeat_ > 0 ? (largeBeat_ * 7 + gap) / 8 : gap;
            else if (gap > transport * 5) largeBeat_ = 0;
        }
        lastLarge_ = pts;
    }
    void learnHalfRate(int64_t pts,int64_t transport,uint64_t sequence,bool repeated){
        const auto slot=sequence?sequence:uint64_t((pts-halfRateOrigin_+transport/2)/transport);
        auto& sample=halfRateSamples_[halfRateSeen_%halfRateSamples_.size()];
        if(sample)--halfRateRepeats_[sample-1];
        sample=repeated?uint8_t((slot&1)+1):0;
        if(sample)++halfRateRepeats_[sample-1];
        ++halfRateSeen_;
    }

    enum class Timing { Sample, Hold, Cadence };
    void resetPhaseEase() { phaseSamples_ = 0; easingPhase_ = false; }
    int64_t easeStuckPhase(int64_t content, int64_t pts, int64_t transport) {
        const auto shift = pts - content;
        // 40-in-60 naturally alternates between different sampling offsets.
        // A whole-slot cadence should recover a stuck phase without shifting
        // steady clocks that are already gliding back after a capture beat.
        const auto wholePeriod = period_ < transport * 3 / 2 ? transport : transport * 2;
        if (std::llabs(period_ - wholePeriod) > transport / 8 ||
            shift <= (easingPhase_ ? transport / 8 : transport / 4)) {
            resetPhaseEase();
            return content;
        }
        if (!easingPhase_) {
            if (!phaseSamples_) phaseReference_ = shift;
            if (++phaseSamples_ == 8) {
                easingPhase_ = phaseReference_ - shift < transport / 100;
                phaseSamples_ = 0;
            }
        }
        return easingPhase_ ? std::min(pts, content + transport / 32) : content;
    }
    static constexpr unsigned kTimes = 48;
    int64_t measuredPeriod() const {
        // A stable fit removes transport-grid quantization from the rate
        // display, without overriding all-callback picture counts after a miss.
        if(period_>0&&misses_==0&&observedPeriod_>0&&std::llabs(period_-observedPeriod_)*100<=observedPeriod_*3)
            return period_;
        return observedPeriod_;
    }
    Decision& keep(Decision& d, int64_t pts, int64_t previous, int64_t transport, const uint64_t* picture, Timing timing,
                   const char* reason, int64_t hint = 0, uint64_t captureSequence = 0,
                   bool preserveCaptureCadence = false) {
        d.keep = true; d.reason = reason; ++stats_.kept;
        int64_t content = pts;
        bool fitted = false;
        if (!haveContent_&&picture) observeRate(pts, transport, false,*picture,captureSequence);
        if (timing == Timing::Cadence) {
            const auto lastChange=rateCount_?rateTimes_[(rateHead_+kTimes-1)%kTimes]:pts;
            const bool longStill=skipSpan_&&pts-lastChange>std::max<int64_t>(transport*6,2500000);
            observeRate(pts, transport, longStill,*picture,captureSequence);
            // A span that started at a held (still-screen) frame is not a content period.
            const bool resumeAfterHold = skipSpan_ && preserveCaptureCadence && carryingShift_;
            if (skipSpan_) { timeCount_ = 0; timeHead_ = 0; }
            // The synthetic hold may be on the other sample parity. Start
            // fitting again at the first moving picture after the hold.
            if (resumeAfterHold) { period_ = 0; misses_ = 0; }
            if (timeCount_ == 0 && !resumeAfterHold) push(lastKeptSample_);
            push(pts);
            if (timeCount_ >= 8) {
                // Least-squares slope of sample time over kept-frame index: the
                // sample grid quantizes each time by up to one slot, and the
                // slope over n frames is off by about slot/n^1.5 (0.05 ms at 58 Hz).
                const unsigned n = timeCount_, first = (timeHead_ + kTimes - n) % kTimes;
                const double origin = double(times_[first]), mean = (n - 1) / 2.0;
                double sxx = 0, sxt = 0, st = 0;
                for (unsigned i = 0; i < n; ++i) st += double(times_[(first + i) % kTimes]) - origin;
                for (unsigned i = 0; i < n; ++i) {
                    const double x = i - mean, t = double(times_[(first + i) % kTimes]) - origin - st / n;
                    sxx += x * x; sxt += x * t;
                }
                period_ = std::max<int64_t>(int64_t(std::llround(sxt / sxx)), transport - transport / 8);
                if (hint > 0 && std::llabs(period_ - hint) * 100 < hint * 3) period_ = hint;
                // Track resilient nominal period smoothly (never wiped by a brief 2-frame drop).
                nominalPeriod_ = nominalPeriod_ > 0
                    ? int64_t(std::llround(double(nominalPeriod_) * 0.85 + double(period_) * 0.15))
                    : period_;
            }
            // The picture changed after the previous sample and by this one.
            const int64_t lo = std::max(lastKeptSample_, previous), hi = pts;
            if (period_ > 0) {
                const int64_t predicted = lastContent_ + period_, tolerance = transport / 2;
                if (predicted >= lo - tolerance && predicted <= hi + tolerance) {
                    content = std::clamp(predicted, lo + 1, hi); misses_ = 0; ++stats_.regular;
                    fitted = true;
                    if (preserveCaptureCadence) content = easeStuckPhase(content, pts, transport);
                } else {
                    ++stats_.irregular;
                    // Two misses in a row: the rate changed; relearn it from here.
                    if (++misses_ >= 2) { timeCount_ = 0; timeHead_ = 0; period_ = 0; misses_ = 0; push(pts); }
                }
            }
            if (preserveCaptureCadence) {
                if (fitted) carryingShift_ = false;
                else {
                    resetPhaseEase();
                    // A held frame used the last capture-to-content offset.
                    // Keep it on resume and ease it away while the fit relearns.
                    if (carryingShift_) {
                        contentShift_ = std::max<int64_t>(0, contentShift_ - transport / 32);
                        content = std::clamp(pts - contentShift_, lo + 1, hi);
                    }
                }
            }
        }
        if (timing == Timing::Hold) {
            content = pts - contentShift_;
            carryingShift_ = true;
            resetPhaseEase();
        }
        if (haveContent_) {
            content = std::max(content, lastContent_ + 10000);
            d.interval = content - lastContent_;
            // Only learn from a late sample whose source cadence stayed on
            // time. Startup, stills, and slow/variable content can have
            // offsets without a sampling beat.
            if (preserveCaptureCadence && fitted && !skipSpan_ &&
                std::llabs(pts - lastKeptSample_ - 3 * transport) <= transport / 4 &&
                std::llabs(d.interval - 2 * transport) <= transport / 4 && pts - content >= transport / 2) {
                d.lateSampleLag = pts - content;
            }
        }
        if (preserveCaptureCadence || timing == Timing::Hold)
            contentShift_ = std::max<int64_t>(0, pts - content);
        skipSpan_ = timing != Timing::Cadence && haveContent_;
        haveContent_ = true;
        stats_.maxShiftMs = std::max(stats_.maxShiftMs, double(pts - content) / 1e4);
        d.contentPts = content;
        if (picture) { kept_ = *picture; haveKept_ = true; }
        lastKeptSample_ = pts; lastContent_ = content;
        return d;
    }

    void push(int64_t time) { times_[timeHead_] = time; timeHead_ = (timeHead_ + 1) % kTimes; timeCount_ = std::min(timeCount_ + 1, kTimes); }

    void observeRate(int64_t pts, int64_t transport, bool afterHold,uint64_t picture,uint64_t captureSequence) {
        // A still-screen refresh is not an input picture. Do not count the long
        // hold as a game-frame interval when motion resumes; retain the last
        // observed rate until the new moving window can replace it.
        if (afterHold) rateCount_ = rateHead_ = 0;
        uint64_t changes=1;
        if(captureSequence&&rateLastSequence_&&captureSequence>rateLastSequence_&&
           picture>rateLastPicture_&&(picture>>56)==(rateLastPicture_>>56)&&
           picture-rateLastPicture_<=captureSequence-rateLastSequence_)
            changes=picture-rateLastPicture_;
        rateLastPicture_=picture;rateLastSequence_=captureSequence;ratePictures_+=changes;
        rateTimes_[rateHead_] = pts;
        rateCounts_[rateHead_] = ratePictures_;
        rateHead_ = (rateHead_ + 1) % kTimes;
        rateCount_ = std::min(rateCount_ + 1, kTimes);
        auto first = (rateHead_ + kTimes - rateCount_) % kTimes;
        while (rateCount_ > 8 && pts - rateTimes_[first] > 7500000) {
            --rateCount_; first = (first + 1) % kTimes;
        }
        if (rateCount_ >= 8 && pts > rateTimes_[first]&&ratePictures_>rateCounts_[first])
            observedPeriod_ = std::max(transport, (pts - rateTimes_[first]) / int64_t(ratePictures_-rateCounts_[first]));
    }

    uint64_t kept_ = 0;
    std::array<int64_t, kTimes> times_{};
    std::array<int64_t, kTimes> rateTimes_{};
    std::array<uint64_t, kTimes> rateCounts_{};
    uint64_t ratePictures_=0,rateLastPicture_=0,rateLastSequence_=0;
    unsigned timeCount_ = 0, timeHead_ = 0, misses_ = 0;
    unsigned rateCount_ = 0, rateHead_ = 0;
    bool haveKept_ = false, haveContent_ = false, skipSpan_ = false, holding_ = false;
    int64_t prevSample_ = 0, lastKeptSample_ = 0, lastContent_ = 0, period_ = 0;
    std::array<uint8_t,64> halfRateSamples_{};
    std::array<unsigned,2> halfRateRepeats_{};
    uint64_t halfRateSeen_=0;
    int64_t halfRateOrigin_=0;
    int64_t observedPeriod_ = 0;
    int64_t nominalPeriod_ = 0;
    int64_t contentShift_ = 0, phaseReference_ = 0;
    unsigned phaseSamples_ = 0;
    bool carryingShift_ = false, easingPhase_ = false;
    bool legacyHold_ = false;
    int64_t lastLarge_ = 0, largeBeat_ = 0;
    Stats stats_;
};
}
