#pragma once
// Opt-in 1 ms system timer resolution ("Precise system timer", Settings ->
// Performance). Veyra's own pacing waits use high-resolution waitable timers and
// never need it, so it stays off by default. When on, every remaining coarse
// wait in the process (Sleep/sleep_for fallbacks, demux back-off, driver and
// SDK internal sleeps, Qt timers) wakes within about 1 ms instead of rounding up
// to the ~15.6 ms default tick, at some cost in idle power.
//
// The request is balanced: one begin per enable, one end per disable, and the
// destructor releases a held request. The begin/end functions are injected so
// the bookkeeping is testable without winmm.
namespace veyra::base {
class TimerResolutionRequest {
public:
    using Call = unsigned (*)(unsigned periodMs);
    TimerResolutionRequest(Call begin, Call end, unsigned periodMs = 1) : begin_(begin), end_(end), period_(periodMs) {}
    TimerResolutionRequest(const TimerResolutionRequest&) = delete;
    TimerResolutionRequest& operator=(const TimerResolutionRequest&) = delete;
    ~TimerResolutionRequest() { set(false); }
    // Returns whether the request is held afterwards. A failed begin (non-zero
    // result, TIMERR_NOCANDO) leaves nothing to release.
    bool set(bool enabled) {
        if (enabled == held_) return held_;
        if (enabled) held_ = begin_ && begin_(period_) == 0;
        else { if (end_) end_(period_); held_ = false; }
        return held_;
    }
    bool held() const { return held_; }
    unsigned periodMs() const { return period_; }
private:
    Call begin_;
    Call end_;
    unsigned period_;
    bool held_ = false;
};
} // namespace veyra::base
