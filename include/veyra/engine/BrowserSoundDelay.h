#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace veyra::engine {
// A captured browser window reaches the screen later in Veyra than in the
// browser, whose own sound does not wait. The browser extension can play the
// tab's sound later; these two parts tell it by how much.

// How long after the compositor drew a picture the preview showed it: the
// median of the last pictures, so a single late Present does not move the sound.
// Generated pictures are not counted, they have no time of their own.
// Windows stamps a picture with the refresh it is meant for, so a picture that
// needs no work is presented some milliseconds before its own stamp: no delay.
class PictureDelay {
public:
    static constexpr size_t kPictures=9;
    static constexpr int64_t kLongest100ns=50000000; // later than 5 s: a stall, not a delay
    static constexpr int64_t kEarliest100ns=-1000000; // 100 ms early: another clock
    void observe(int64_t drawn100ns,int64_t shown100ns){
        const int64_t delay=shown100ns-drawn100ns;
        if(drawn100ns<=0||delay<kEarliest100ns||delay>kLongest100ns)return;
        delays_[seen_++%kPictures]=delay;
    }
    // Nothing until the window is full: the first pictures after a start are late.
    std::optional<double> ms()const{
        if(seen_<kPictures)return std::nullopt;
        auto sorted=delays_;
        std::nth_element(sorted.begin(),sorted.begin()+kPictures/2,sorted.end());
        return double(std::max<int64_t>(0,sorted[kPictures/2]))/10000;
    }
private:
    std::array<int64_t,kPictures> delays_{};
    size_t seen_=0;
};

struct BrowserSound {
    bool needed=false; // false: the browser's own sound fits as it is
    int delayMs=0;     // what the extension adds, besides its own capture time
    int soundMs=0;     // how late the sound is then in all
};
// Capturing a tab and playing it again makes the sound this much later by itself
// (85-103 ms in Chromium 153 on Windows 11).
inline constexpr double kTabCaptureMs=90;
// Sound ahead of the picture is noticed from 45 ms on (ITU-R BT.1359).
inline constexpr double kSoundAheadNoticedMs=45;
inline constexpr int kLongestBrowserSoundMs=1500;
inline constexpr int kBrowserSoundOffsetLimitMs=500;
// offsetMs is the user's correction, negative for a headphone that is late by
// itself. Nothing to add is a normal answer, not an error.
inline BrowserSound browserSound(double pictureDelayMs,int offsetMs){
    if(!std::isfinite(pictureDelayMs))return {};
    const double ahead=pictureDelayMs+std::clamp(offsetMs,-kBrowserSoundOffsetLimitMs,kBrowserSoundOffsetLimitMs);
    if(ahead<kSoundAheadNoticedMs)return {};
    const int delay=int(std::lround(std::clamp(ahead-kTabCaptureMs,0.0,double(kLongestBrowserSoundMs))));
    return {true,delay,delay+int(kTabCaptureMs)};
}
}
