#pragma once

// Buffer gate: A common set of "should we wait together" judgments for audio/video.
//
// Background (2026-11-01 field): Bilibili's audio track is an independent CDN request, and the screen goes through a demux session.
// When the audio connection was disconnected, the queue on the demux side was always full, so the screen continued to run and the sound disappeared--
// What the user sees is "stuck + mute", and the log only contains the underrun count on the audio side.
// The video side originally has Phase::Buffering, but the audio side does not have any corresponding signal. This class supplements that half of the signal.
//
// Pure logic, does not touch threads, does not touch the network, and does not look at the clock: the engine feeds in two buffer levels and one millisecond time in each round.
// It answers "Should we keep it now?" and gives "reconnect" or "give up" if it is kept for too long.
// Pure logic: no threads, no network, no clock of its own. The engine feeds the two
// water levels and a millisecond timestamp once per loop turn; the gate answers
// "should we hold now", and - when the hold lasts too long - "reconnect" or "give up".
namespace veyra::engine {

struct BufferingGateLimits {
    // Audio buffer level (milliseconds). It enters the hold when it falls below enter, and is released when it returns to exit. There is no such hysteresis,
    // It will shake several times a second near the threshold and the sound will be intermittent.
    //
    // exit must be significantly lower than the **steady state** buffer level, otherwise it will never be solved: the capacity of the PCM ring is about 1 second,
    // The steady state has been shaking between 987...1019. Setting exit at 1000 means "always a little bit off".
    // 2026-11-01 field: pcmMs=0 triggers hold at the moment of opening, and then PCM stabilizes at 987 → the gate is stuck
    // 5 seconds → False triggering of reconnection → The sound is completely gone, and "Continue last playback" seems broken.
    // The exit thresholds must sit well below the *steady* level. The PCM ring holds
    // about one second and idles at 987..1019 ms, so an exit of 1000 never clears.
    double enterPcmMs = 300.0;
    double enterQueuedMs = 500.0;
    double exitPcmMs = 500.0;
    double exitQueuedMs = 1500.0;
    // Grace period after opening: During this period, PCM is still 0 (just opened, not prefilled yet),
    // Does not judge buffer level. Without it, every playback would be judged as "audio dry" at the beginning.
    // Grace period after opening: the PCM ring is still empty, so no water level is
    // judged. Without it every playback starts by declaring the sound dry.
    long long warmupMs = 2000;
    // If it persists for so long and it still hasn’t recovered: it’s because the connection is broken, not because it’s slow.
    long long reconnectAfterMs = 5000;
    // Allow several reconnections for one playback; give up when finished and return the choice to the user.
    int reconnectBudget = 2;
};

class BufferingGate {
public:
    enum class Action { None, Reconnect, GiveUp };

    explicit BufferingGate(BufferingGateLimits limits = BufferingGateLimits{}) : limits_(limits) {}

    // Called once per round. When audioAvailable=false (the local file does not have audio, or the audio track has been turned off), only the video side is viewed.
    // The gate itself remains "not maintained".
    Action update(bool audioAvailable, double pcmMs, double queuedMs, long long nowMs) {
        // The starting point is recorded for the first call and will not be kept during the grace period: the 0 at this time means "not started filling in yet", not "broken".
        // The first call records the start; nothing is held during the grace period,
        // because a zero here means "not filled yet", not "run dry".
        if (!armed_) {
            armed_ = true;
            armedAtMs_ = nowMs;
            holding_ = false;
            gaveUp_ = false;
            sinceMs_ = nowMs;
        }
        if (nowMs - armedAtMs_ < limits_.warmupMs) {
            holding_ = false;
            return Action::None;
        }
        if (!audioAvailable) {
            holding_ = false;
            gaveUp_ = false;
            sinceMs_ = nowMs;
            return Action::None;
        }
        const bool low = holding_ ? (pcmMs < limits_.exitPcmMs || queuedMs < limits_.exitQueuedMs)
                                  : (pcmMs < limits_.enterPcmMs || queuedMs < limits_.enterQueuedMs);
        if (low && !holding_) {
            holding_ = true;
            sinceMs_ = nowMs;
            gaveUp_ = false;
        } else if (!low && holding_) {
            holding_ = false;
            gaveUp_ = false;
        }
        if (!holding_ || gaveUp_) return Action::None;
        if (nowMs - sinceMs_ < limits_.reconnectAfterMs) return Action::None;
        if (reconnects_ < limits_.reconnectBudget) {
            ++reconnects_;
            sinceMs_ = nowMs;   // Give a new waiting window for reconnection
            return Action::Reconnect;
        }
        gaveUp_ = true;
        return Action::GiveUp;
    }

    // Called when reconnection fails: release the hold, keep "Abandoned", and let the engine notify the user once that the screen can continue.
    // (mute). Just keep clear and don't give up, in order not to push the gate back to the starting point of a new round.
    // Called when reopening failed as well: release the hold but keep "gave up", so the
    // engine can tell the user once and the picture is not frozen for good.
    void abandon() { holding_ = false; gaveUp_ = true; }

    // Called after jumping or changing tracks: the buffer will be cleared first and then refilled. This section should not be regarded as "broken".
    // Only the grace period and retention status are reset, and the reconnection count is left unchanged - otherwise a disconnection can be infinitely reconnected.
    // Called after a seek or a track change: the buffer empties before it refills and
    // that stretch must not read as a dead stream. The reconnect count is kept, so a
    // broken stream cannot buy itself an unlimited number of reconnects.
    void rearm(long long nowMs) {
        armed_ = true;
        armedAtMs_ = nowMs;
        holding_ = false;
        gaveUp_ = false;
        sinceMs_ = nowMs;
    }

    bool holding() const { return holding_; }
    bool gaveUp() const { return gaveUp_; }
    int reconnects() const { return reconnects_; }
    const BufferingGateLimits& limits() const { return limits_; }

private:
    BufferingGateLimits limits_{};
    bool armed_ = false;
    bool holding_ = false;
    bool gaveUp_ = false;
    int reconnects_ = 0;
    long long armedAtMs_ = 0;
    long long sinceMs_ = 0;
};

}  // namespace veyra::engine
