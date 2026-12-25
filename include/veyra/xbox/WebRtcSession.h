// SPDX-License-Identifier: GPL-3.0-only
// The media side of an Xbox home stream, natively with libdatachannel (no browser): one Opus audio
// track, one H.264 video track (received as Annex-B access units for the shared hardware decoder) and the
// four data channels the console expects (chat, control, input, message). The signalling is an interface,
// so a test can connect two local peers; the real one goes through StreamApi.
#pragma once
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "veyra/xbox/Protocol.h"
#include "veyra/xbox/StreamApi.h"
#include "veyra/xbox/StreamProfile.h"
#include "veyra/xbox/VideoLossRecovery.h"
#include "veyra/xbox/VideoRtpReceive.h"

namespace rtc {
class PeerConnection;
class DataChannel;
class Track;
}

namespace veyra::xbox {

class VideoReceivingSession;
namespace rx { struct ReceiverEvent; class ReceiverTrack; }

class Signaling {
public:
    virtual ~Signaling() = default;
    virtual std::string exchangeSdp(const std::string& offerSdp) = 0;
    virtual std::vector<IceCandidate> exchangeIce(const std::vector<IceCandidate>& local) = 0;
};

// What a withheld picture means for the decoder in Repair mode.
enum class VideoWithheld {
    WaitingForKeyframe,
    Loss,
    SkippedToKeyframe, // a complete keyframe follows immediately
};

struct WebRtcCallbacks {
    // One access unit, Annex-B, with the RTP timestamp (90 kHz) and the local arrival time (100 ns ticks).
    std::function<void(std::vector<uint8_t>&& unit, uint32_t rtpTimestamp, int64_t arrival100ns)> video;
    // Controller-only sessions acknowledge complete frames without taking their payload.
    // When set, this receives the timing in place of the video data callback.
    std::function<void(uint32_t rtpTimestamp, int64_t arrival100ns)> videoKeepalive;
    // One Opus packet, 48 kHz timestamp.
    std::function<void(const uint8_t* data, size_t size, uint32_t rtpTimestamp)> audio;
    std::function<void(const Vibration&)> vibration;
    std::function<void(uint32_t width, uint32_t height)> serverVideoSize;
    // The console ended the stream (serverInitiatedDisconnect) or the connection dropped.
    std::function<void(const std::string& reason)> ended;
    // Repair recovery markers, ordered with access units delivered through video.
    std::function<void(VideoWithheld kind)> videoWithheld;
};

struct WebRtcStats {
    uint64_t bytesReceived = 0;      // data channels (libdatachannel's count)
    uint64_t videoBytes = 0;         // received access units, including controller-session keepalive
    uint64_t videoUnits = 0, audioPackets = 0, keyframeRequests = 0;
    uint64_t nacksSent = 0, packetsRecovered = 0, framesDroppedIncomplete = 0;
    double repairBudgetMs = 0, repairReturnMs = 0; // V1 Repair only, zero otherwise.
    VideoRtpStats videoRtp;
    double rttMs = 0;
    bool handshakeDone = false;
    bool repairActive = false;
};

class WebRtcSession {
public:
    WebRtcSession();
    ~WebRtcSession();
    WebRtcSession(const WebRtcSession&) = delete;
    WebRtcSession& operator=(const WebRtcSession&) = delete;

    void setCallbacks(WebRtcCallbacks callbacks) { callbacks_ = std::move(callbacks); }
    // Session setup only. A size hint can also request a specific profile from the console.
    void preferVideoSize(unsigned width, unsigned height, bool requestResolution = false) {
        videoWidth_ = width;
        videoHeight_ = height;
        requestResolution_ = requestResolution;
        customVideoSize_ = true;
    }
    // Tests: gather candidates on this address only (e.g. "127.0.0.1"). Empty: every interface.
    void setBindAddress(std::string address) { bindAddress_ = std::move(address); }

    // Offer, signalling, ICE; returns once connected, false (with `error`) on failure or timeout.
    // The profile selects the viewport report (unless overridden by preferVideoSize), b=AS hints,
    // ICE servers and video loss recovery mode.
    bool start(Signaling& signaling, std::string* error, std::chrono::milliseconds timeout = std::chrono::seconds(20),
               const StreamProfile& profile = {});
    // True once the console acknowledged the message-channel handshake (input is accepted from then on).
    bool ready() const { return handshakeDone_.load(); }
    bool waitReady(std::chrono::milliseconds timeout);

    void sendGamepad(const GamepadFrame& frame);   // sent when it changes, and at least every 33 ms by the caller
    void sendMouse(const MouseFrame&);
    void sendKeyboard(const KeyboardFrame&);
    // Re-registers virtual gamepad 0: immediately sends gamepadChanged(0, false)
    // on the control channel and schedules gamepadChanged(0, true) 500 ms later.
    bool resyncGamepad();
    // Flushes any due delayed control messages (e.g. gamepadChanged(0, true)).
    void tickControl(bool fromTimer = false);
    void requestKeyframe();
    void videoPresented(uint32_t rtpTimestamp,int64_t arrival,int64_t submitted,int64_t decoded,int64_t presented);
    void close();

    WebRtcStats stats() const;

    // The SDP offer this session would send (built without connecting), for tests and diagnostics.
    static std::string describeCodecs(const std::string& sdp);
    static bool videoNackAccepted(const std::string& answerSdp, const std::string& videoMid);

private:
    void setupLegacyVideo();
    void onReceiverEvent(rx::ReceiverEvent&& event);
    void onMessageChannel(const std::string& text);
    void onInputChannel(const uint8_t* data, size_t size);
    bool sendMessageJson(const std::string& text);
    bool sendClientConfig();
    bool sendBinary(const std::shared_ptr<rtc::DataChannel>& channel,const uint8_t* data,size_t size);
    bool scheduleGamepadResyncLocked();
    void armGamepadTimerLocked(std::chrono::steady_clock::duration delay);
    void flushPendingGamepadAddLocked(bool fromTimer);
    void sendFailure(const std::exception& error);
    double nowMs() const;

    WebRtcCallbacks callbacks_;
    // Shared with asynchronous callbacks so a queued callback can check the
    // gate after destruction without ever dereferencing its captured this.
    struct CallbackGate { std::recursive_mutex mutex; bool open=true; };
    std::shared_ptr<CallbackGate> gate_=std::make_shared<CallbackGate>();
    bool sendErrorLogged_=false,feedbackSent_=false;
    uint32_t lastFeedbackRtp_=0;
    std::shared_ptr<rtc::PeerConnection> pc_;
    std::shared_ptr<rtc::Track> audio_, video_;
    std::shared_ptr<VideoLossRecovery> lossRecovery_;
    std::shared_ptr<VideoReceivingSession> videoReceiver_;
    std::shared_ptr<rx::ReceiverTrack> receiverTrack_;
    std::optional<std::chrono::steady_clock::time_point> lastKeyframeRequest_; // guarded by gate_->mutex
    std::shared_ptr<rtc::DataChannel> chat_, control_, input_, message_;
    std::mutex mutex_;
    std::condition_variable changed_;
    std::atomic<bool> connected_{false}, failed_{false}, closed_{false}, handshakeDone_{false}, handshakeSent_{false};
    std::atomic<uint32_t> inputSequence_{0};
    std::atomic<uint64_t> videoUnits_{0}, audioPackets_{0}, keyframeRequests_{0}, videoBytes_{0};
    std::chrono::steady_clock::time_point origin_ = std::chrono::steady_clock::now();
    std::string failure_;
    std::string bindAddress_;
    unsigned videoWidth_ = 1920, videoHeight_ = 1080;
    bool requestResolution_ = false;
    bool customVideoSize_ = false;
    // Delayed gamepadChanged(0, true) registration (guarded by gate_->mutex).
    bool gamepadAddPending_ = false;
    std::chrono::steady_clock::time_point gamepadAddDue_{};
    static constexpr std::chrono::milliseconds kGamepadResyncDelay{500};
    void* gamepadTimer_ = nullptr; // owned Win32 PTP_TIMER; torn down cleanly in close()
};

} // namespace veyra::xbox
