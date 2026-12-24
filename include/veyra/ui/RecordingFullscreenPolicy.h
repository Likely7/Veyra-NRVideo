#pragma once

namespace veyra::ui {

// Decide whether Veyra's "auto Windows HDR on fullscreen" feature wants Windows
// HDR enabled right now. While manual live recording is active (and not during
// an immediate preference toggle or shutdown teardown), keep the current managed
// HDR state unchanged across fullscreen <-> windowed transitions so exiting or
// entering fullscreen never flips Windows HDR mid-recording and cuts the MP4.
inline bool autoWindowsHdrDesiredState(bool enabled,
                                       bool fullscreen,
                                       bool running,
                                       bool forceSdrPreview,
                                       bool hdrSignal,
                                       bool recording,
                                       bool currentlyManaged,
                                       bool immediate) noexcept {
    if (!enabled || !running || forceSdrPreview || !hdrSignal) return false;
    if (!immediate && recording) return currentlyManaged;
    return fullscreen;
}

// Multi-monitor "SR target follows display" must wait until live recording ends
// before changing the graph's work resolution, otherwise exiting fullscreen from
// a secondary display back to the main monitor cuts the recording file.
inline bool shouldDeferDisplaySrTarget(bool recording) noexcept {
    return recording;
}

} // namespace veyra::ui
