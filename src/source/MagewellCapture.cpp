#include "veyra/source/MagewellCapture.h"
namespace veyra::source::magewell {
bool isProCaptureDevicePath(std::wstring_view) { return false; }
bool runtimeAvailable(std::wstring* detail) {
    if (detail) *detail = L"magewell capture removed";
    return false;
}
void setLowLatencyPreference(bool) {}
bool lowLatencyPreference() { return false; }
std::wstring statusText() { return {}; }
struct LowLatencyVideo::Impl {};
LowLatencyVideo::LowLatencyVideo() = default;
LowLatencyVideo::~LowLatencyVideo() = default;
bool LowLatencyVideo::start(const VideoRequest&, Deliver, std::wstring& error) {
    error = L"magewell capture removed";
    return false;
}
void LowLatencyVideo::stop() {}
bool LowLatencyVideo::running() const { return false; }
VideoStats LowLatencyVideo::stats() const { return {}; }
}
