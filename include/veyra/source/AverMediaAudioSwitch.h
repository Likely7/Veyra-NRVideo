#pragma once

// AVerMedia multichannel-audio switch (GC553G2 / GC553PRO / GC575).
//
// Those cards forward HDMI audio as 2.0 PCM until something tells the internal
// audio path to pass the compressed (non-PCM) stream through. That "something"
// is AVerMedia's own component: the user installs it for OBS ("AVerMedia
// Multichannel Audio"), and OBS then gets the Dolby stream as 6 PCM channels.
// Nothing is redistributed here - this module loads the copy that already sits
// on the machine, calls the same entry points the OBS plugin calls, and leaves
// capture/decoding to Veyra's existing audio graph.
//
// Behaviour measured from avt_device_opener.dll 1.0.2 (see
// docs/AVERMEDIA_5P1_CAPTURE_FEASIBILITY_2026-09-17.md):
//   * VendorSdk forwards 1:1 to RTICE_SDK_x64!initialize / uninitialize /
//     setDevice / setPort / closePort and to AT_Audio_Get_HdmiRX_AudioFormat,
//     AT_Audio_CSR_Get_Send_Non_Pcm_Data_On_off, AT_Audio_Send_Non_Pcm_Data.
//     Each call is wrapped in the global mutex "Global\RTK_SDK_LOCK_NAME", so
//     only one process drives the card at a time (OBS and Veyra can therefore
//     not both hold it).
//   * AT_Audio_Get_HdmiRX_AudioFormat returns 20 (0x14) while the HDMI source
//     sends non-PCM; the enable path refuses to switch for any other value.
//   * DeviceOpener::StartChecking runs the vendor thread that re-applies the
//     switch when the console toggles between PCM and bitstream.
//
// The two helper DLLs are prebuilt and carry no source; they are only ever
// loaded from the user's own installation, by absolute path.

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace veyra::source {

enum class AverMediaSwitchState { Unavailable, Ready, Switched, Failed };

// One AVerMedia USB function as Windows sees it in the device tree.
//
// This exists because the DirectShow audio moniker of these cards does not
// always carry a DevicePath: on the machine that produced the 2026-09-17 field
// log the stored path was the class-manager display name
// ("@device:cm:{...}\wave:{...}"), which contains no vid_/pid_ at all, while
// the vendor component parses exactly those out of the path. The device tree
// still knows the truth.
struct AverMediaUsbFunction {
    std::wstring instanceId;     // USB\VID_07CA&PID_2553&MI_02\5&2f0a1c4&0&0002
    std::wstring friendlyName;   // driver friendly name, may be empty
    std::wstring interfacePath;  // \\?\usb#vid_07ca&pid_2553&mi_02#...#{guid}
};

struct AverMediaSwitchStatus {
    AverMediaSwitchState state = AverMediaSwitchState::Unavailable;
    bool componentFound = false;
    bool dllsLoaded = false;
    bool sdkReady = false;
    bool nonPcmActive = false;   // what the chip reports *now* (source format)
    bool passthroughEnabled = false;  // VendorSdk::getNonPcmOnOff (the armed mode)
    bool passthroughKnown = false;    // missing/failed query is not "off"
    int chipAudioFormat = -1;    // raw AT_Audio_Get_HdmiRX_AudioFormat value
    std::wstring componentRoot;  // folder that owns obs-plugins\64bit
    std::string detail;          // last result/error, for the log
};

class AverMediaAudioSwitch {
public:
    AverMediaAudioSwitch() = default;
    static std::wstring locateComponentRoot() { return {}; }
    static bool isAverMediaDevicePath(std::wstring_view) { return false; }
    static std::vector<AverMediaUsbFunction> findUsbFunctions(std::wstring_view) { return {}; }
    static const AverMediaUsbFunction* pickAudioFunction(const std::vector<AverMediaUsbFunction>&) { return nullptr; }
    bool apply(const std::wstring&, const std::wstring&, bool = true) { return false; }
    void startMonitoring() {}
    void stop() noexcept {}
    bool active() const { return false; }
    bool refreshChipState() { return false; }
    bool sourceIsBitstream() { return false; }
    bool passthroughEnabled() const { return false; }
    bool setPassthrough(bool) { return false; }
    void alignPassthroughOnce() {}
    const AverMediaSwitchStatus& status() const { return status_; }
private:
    AverMediaSwitchStatus status_{};
};

} // namespace veyra::source
