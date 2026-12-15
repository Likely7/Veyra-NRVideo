#pragma once

#include <cstdint>

namespace veyra::engine {

// One manual recording, including all its file segments. The playback and
// replay clocks keep running. Only the recording loses the paused intervals.
class RecordingTimeline {
public:
    bool paused() const { return pausedAtUs_ != 0; }
    int64_t timeUs(int64_t wallUs) const {
        return (paused() ? pausedAtUs_ : wallUs) - removedUs_;
    }
    void setPaused(bool pause, int64_t wallUs) {
        if (pause == paused()) return;
        if (pause) {
            pausedAtUs_ = wallUs;
        } else {
            removedUs_ += wallUs - pausedAtUs_;
            resumedAtUs_ = wallUs;
            pausedAtUs_ = 0;
        }
    }
    // A late microphone packet can straddle resume. PCM in the pipeline is
    // always 48 kHz. Round up to the first sample at or after the boundary.
    static int64_t samplesBefore(int64_t atUs, int64_t boundaryUs) {
        return atUs >= boundaryUs ? 0 : ((boundaryUs - atUs) * 48000 + 999999) / 1000000;
    }
    int64_t resumeTrim(int64_t atUs) const { return samplesBefore(atUs, resumedAtUs_); }

private:
    int64_t pausedAtUs_ = 0, resumedAtUs_ = 0, removedUs_ = 0;
};

} // namespace veyra::engine
