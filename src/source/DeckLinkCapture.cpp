#include "veyra/source/DeckLinkCapture.h"
namespace veyra::source::decklink {
size_t rowBytes(Pixel p, uint32_t width) {
    if (p == Pixel::V210) return ((size_t(width) + 5) / 6) * 16;
    return size_t(width) * (p == Pixel::Uyvy8 ? 2 : 4);
}
bool sameColor(const pipeline::ColorDescription& a, const pipeline::ColorDescription& b) {
    return a.pixelFormat == b.pixelFormat && a.range == b.range && a.matrix == b.matrix && a.transfer == b.transfer &&
        a.primaries == b.primaries && a.displayReferred709 == b.displayReferred709 && a.preserveSdrCodeValues == b.preserveSdrCodeValues &&
        a.hdrMaxCllNits == b.hdrMaxCllNits && a.hdrMaxFallNits == b.hdrMaxFallNits && a.hdrMasteringPeakNits == b.hdrMasteringPeakNits;
}
bool isPath(std::wstring_view) { return false; }
std::wstring modeKey(uint32_t) { return {}; }
std::vector<Device> devices() { return {}; }
std::vector<Mode> modes(std::wstring_view) { return {}; }
struct Capture::Impl {};
Capture::Capture(std::unique_ptr<Driver>) {}
Capture::~Capture() = default;
bool Capture::configure(std::wstring_view, std::wstring_view, bool, unsigned) { return false; }
bool Capture::start(std::function<void(const Frame&)>, std::function<void(const void*, size_t, int64_t)>) { return false; }
void Capture::stop() noexcept {}
bool Capture::needsReopen() const { return false; }
std::wstring Capture::error() const { return {}; }
Frame Capture::contract() const { return {}; }
Mode Capture::mode() const { return {}; }
void Capture::formatChanged(const Signal&) {}
void Capture::video(const Frame&) {}
void Capture::audio(const void*, size_t, int64_t) {}
void Capture::failure(std::wstring) {}
}
