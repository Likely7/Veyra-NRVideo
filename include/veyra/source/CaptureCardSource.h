#pragma once
#include "veyra/source/CaptureDecodeTiming.h"
#include "veyra/source/IFrameSource.h"
#include "veyra/source/CaptureColorOverride.h"
#include "veyra/source/CaptureFormatSelection.h"
#include "veyra/source/CaptureDriverStage.h"
#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>
#include "veyra/sink/CaptureAudioSession.h"
#include "veyra/source/AudioInputRecovery.h"
namespace veyra::sink { class HdmiBitstreamOutput; }
namespace veyra::source {
constexpr int kCaptureAudioDisabled=-1;
constexpr int kCaptureAudioFromVideoDevice=-2;
constexpr int kCaptureAudioWasapi=-3; // capture2 only; requires explicit endpoint ID
constexpr int kCaptureAudioVirtualSpeaker=-5; // capture2 only; dedicated render endpoint
constexpr int kCaptureAudioGc573Lpcm=-6; // capture2 only; GC573 HDMI audio pin
inline bool captureAudioIsWasapi(int mode) {
    return mode == kCaptureAudioWasapi || mode == kCaptureAudioVirtualSpeaker;
}
inline bool captureAudioIsEmbedded(int mode) {
    return mode == kCaptureAudioFromVideoDevice || mode == kCaptureAudioGc573Lpcm;
}
bool isGc573CaptureDevice(std::wstring_view path);
struct CaptureDevice {
    std::wstring name;
    // DirectShow moniker DevicePath/display name. This is stable across a
    // fresh enumeration, unlike the ordinal exposed by ICreateDevEnum.
    std::wstring path;
    // Only populated for video devices: the selected video filter exposes an
    // audio output pin that can be used without a second audio filter.
    bool hasEmbeddedAudio=false;
    bool wasapi=false; // Audio only: path is a Windows endpoint ID.
    bool virtualSpeaker=false;
    unsigned pcmSurroundLayouts=0; // Bit 6 (5.1) and bit 8 (7.1) from DirectShow audio pins.
    int audioMode() const {
        return virtualSpeaker ? kCaptureAudioVirtualSpeaker : wasapi ? kCaptureAudioWasapi : 0;
    }
};
struct CaptureMetrics {
    uint64_t received=0, delivered=0, dropped=0;
    double callbackFps=0, readAgeMs=0, frameAgeMs=0;
    bool sampledBlack=false; // Sparse source pixels, not input signal detection.
    uint64_t inputBytes=0;
    CaptureDecodeTiming mjpegTiming;
};
struct CaptureFormatQueryInfo {
    long code=0;
    std::wstring stage;
    size_t advertised=0,rejected=0;
    bool partial=false,fallback=false;
};
std::wstring captureFailureAdvice(long code);
bool isCaptureDisconnect(long code);

class CaptureCardSource final:public IFrameSource {
public:
    CaptureCardSource();~CaptureCardSource()override;
    static std::vector<CaptureDevice> deviceDetails(bool audio=false, bool includePcmLayouts=false);
    // Lazily probes 5.1/7.1 surround PCM channel layouts for one selected DirectShow device.
    static std::vector<unsigned> probeSurroundPcmLayouts(std::wstring_view devicePath, bool audio);
    static std::vector<std::wstring> devices(bool audio=false);
    // Uses the existing enumeration. The result is an audio input index or
    // kCaptureAudioFromVideoDevice, and may be absent if the match is ambiguous.
    static std::optional<int> recommendElgatoCaptureAudio(std::wstring_view videoPath,
        std::span<const CaptureDevice> videoDevices, std::span<const CaptureDevice> audioDevices);
    // General audio matcher for all capture cards (Elgato, AVerMedia, Magewell, HWS,
    // Blackmagic, generic USB/PCIe cards): hardware instance -> embedded video audio -> unique name match.
    static std::optional<int> recommendCaptureAudio(std::wstring_view videoPath,
        std::span<const CaptureDevice> videoDevices, std::span<const CaptureDevice> audioDevices);
    static std::wstring makeCapturePath(unsigned videoIndex,const CaptureDevice& video,
        int format,int audioMode,const CaptureDevice* audio,unsigned colorOverride=0,double requestedFps=0,std::wstring_view formatKey={},unsigned audioChannels=0,
        MjpegDecoderMode decoder=MjpegDecoderMode::Legacy);
    static bool cudaMjpegBuilt();
    static std::vector<CaptureFormat> formats(unsigned device);
    static std::vector<CaptureFormat> formatsByPath(std::wstring_view devicePath,CaptureFormatQueryInfo* query=nullptr,
        std::wstring_view preferredKey={},std::wstring_view requestedResolution={});
    // Explicit user action on the UI COM apartment; no Run or auto-routing.
    static bool showDeviceProperties(std::wstring_view devicePath,uintptr_t owner,bool inputSelector,std::wstring& error,std::wstring* changedFormatKey=nullptr);
    bool open(const SourceOpenDesc&)override;
    // Negotiate/allocate before GPU initialization, but do not queue frames
    // or start audio until the presenter and enhancement graph are ready.
    bool configure(const SourceOpenDesc&);
    bool start();
    bool reconnect(float gain,unsigned syncMode,int offsetMs);
    void releaseForRetry();
    bool noVideoAfterRun() const { return noVideoAfterRun_; }
    void setDriverStageObserver(std::function<void(CaptureDriverStage)> observer);
    // Polling does not call the driver. Run the due recovery on the graph
    // owner while the frame consumer is parked.
    bool audioRecoveryNeeded();
    void recoverAudio(float gain,unsigned syncMode,int offsetMs,bool due=false);
    bool driverAudioGainNeeded(float gain) const;
    bool setAudioGain(float); // application gain, never system volume
    // 0 automatic, 1 PCM only, 2 bitstream preferred. Takes effect on the next
    // connect/reconnect because the audio media type is negotiated there.
    void setAudioIngress(unsigned mode);
    void setHdmiBitstream(std::shared_ptr<sink::HdmiBitstreamOutput> output);
    // 0 auto, 1 minimum, 2 driver default (see CaptureBuffer.h). Applied on the
    // next connect: the allocator is created while the graph is built.
    void setBufferMode(unsigned mode);
    // Manual ingest flip for devices whose declared DIB orientation does not
    // match the samples (RGB24 upside-down reports). Applies to the next
    // sample; works for RGB and YUV without touching the device.
    void setVerticalFlip(bool enabled);
    // Content dedup: compare every sample's whole picture with the last new one and
    // number the pictures (CaptureUploadFrame.h). Any thread; applies to the next sample.
    void setPictureCompare(bool enabled, bool retainFirstUnread = false);
    // N1 diagnostic: keep the legacy per-pixel CPU unpack (BGR0/YUY2 targets)
    // instead of the GPU unpack path. Applied on the next connect.
    void setCpuUnpack(bool enabled);
    CaptureMetrics metrics()const;
    void videoPresented(double ptsMs,int64_t host100ns,int64_t arrival100ns);
    void videoReset(bool resetAudio=true);
    void setAudioSync(unsigned mode,int offsetMs);
    sink::CaptureAudioState audioState()const;
    const SourceInfo& info()const override;
    const std::wstring& errorMessage()const{return error_;}
    long lastFailureCode()const{return lastFailureCode_;}
    bool deviceRemoved()const{return deviceRemoved_;}
    // The selected media type is compressed (MJPEG, H.264, ...) and decoded by Veyra.
    bool compressedVideo()const;
    SourceReadStatus read(pipeline::FramePacket&,const AVFrame**)override;
    bool videoFallbackNeeded() const;
    bool resumeDirectShowVideo();
    SourceReadStatus tryRead(pipeline::FramePacket&,const AVFrame**);
    // Auto-reset event signalled after each delivered sample; lets the graph
    // owner wait on "frame or deadline" instead of a fixed 1 ms timer slice.
    // Null until configure(); the handle stays valid until close().
    HANDLE frameEvent()const;
    bool seek(const pipeline::Rational&)override{return false;}
    void close()noexcept override;
private:
    class DriverCall;
    CaptureDriverStage driverStage_ = CaptureDriverStage::None;
    std::function<void(CaptureDriverStage)> driverStageObserver_;
    std::wstring error_;
    long lastFailureCode_ = 0;
    bool deviceRemoved_ = false;
    bool noVideoAfterRun_ = false;
    std::chrono::steady_clock::time_point nextCadenceReconnect_{};
    void clearFailure();
    void setFailure(const wchar_t* stage, long code);
    void closeGraph(bool stopped = false) noexcept;
    bool configureDevice(const SourceOpenDesc&);
    bool configureDeckLink(const SourceOpenDesc&);
    bool connectDirectShowAudio(const SourceOpenDesc&);
    // Starts AVerMedia's in-process audio graph; false means "use DirectShow".
    bool connectVendorAudio(const std::wstring& deviceName,const std::wstring& preferName=std::wstring(),const std::wstring& preferPath=std::wstring());
    // AVerMedia capture cards need their installed vendor component to arm
    // non-PCM (Dolby/DTS) passthrough before the audio pin is negotiated.
    bool applyVendorAudioSwitch(const std::wstring& audioName,const std::wstring& audioPath);
    SourceReadStatus readWithWait(pipeline::FramePacket&,const AVFrame**,unsigned milliseconds,bool allowDriverFallback);
    struct Impl;std::unique_ptr<Impl> p_;
    SourceOpenDesc reconnectDesc_;
    std::wstring reconnectFormat_;
    SourceInfo reconnectInfo_;
    uint64_t epoch_=1,receivedOffset_=0,deliveredOffset_=0,droppedOffset_=0;
    // Graph clock when the audio comes from the video filter's own pin: true leaves
    // it to DirectShow (the device's clock, as OBS does), false pins the system
    // clock. reconnect() flips it after a session that sent audio but no video.
    bool embeddedAudioDeviceClock_=true;
};
}
