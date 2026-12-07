#pragma once
#include "RemotePlaySource.h"
#include "veyra/remoteplay/GyroToStick.h"
#include "veyra/sink/CaptureAudioSession.h"
#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <windows.h>

namespace veyra::remoteplay { class MappedController; }

namespace veyra::source {
// Network/decoder owner keeps consuming reference pictures while the GPU is
// busy. Only already-decoded presentation opportunities use the latest slot.
class RemotePlaySessionSource final : public IFrameSource {
public:
    explicit RemotePlaySessionSource(bool wakeOnFrame = false);
    ~RemotePlaySessionSource() override { close(); }
    // cancelFlag belongs to the caller and is observed only while connect waits.
    bool connect(RemotePlayConnectDesc desc,std::stop_token stop={},const std::atomic<bool>* cancelFlag=nullptr);
    // True while the owner loop, including its reconnect retries, still runs.
    bool alive() const { return alive_.load(); }
    bool failed() const { std::lock_guard lock(mutex_); return failed_; }
    bool open(const SourceOpenDesc&) override { return false; }
    const SourceInfo& info() const override { return info_; }
    SourceReadStatus read(pipeline::FramePacket&, const AVFrame**) override;
    HANDLE frameEvent() const { return frameEvent_.get(); }
    bool seek(const pipeline::Rational&) override { return false; }
    void close() noexcept override {}
    void controller(remoteplay::ControllerState state);
    void setMappedController(std::weak_ptr<remoteplay::MappedController>, bool touchpadPressOnly);
    void setTouchpadPressOnly(bool enabled);
    void setGyroToStick(const remoteplay::GyroToStick::Config&, const remoteplay::AimCurve& = {});
    bool loginPin(uint64_t requestId,std::string_view pin);
    // Any thread; the session owner mutes or unmutes the console microphone on its next pass.
    void microphoneMuted(bool muted) noexcept { microphoneMuted_.store(muted); }
    struct StopStatus {
        bool requested=false,finished=false,standby=false,commandSent=false,disconnected=false;
        int error=0;unsigned attempt=0;
    };
    // Enqueue a user choice. Standby failure leaves the connection alive.
    bool stopStreaming(bool standby);
    StopStatus stopStatus()const {std::lock_guard lock(mutex_);return stopStatus_;}
    remoteplay::ControllerFeedback takeFeedback();
    remoteplay::SessionInbox::Snapshot sessionSnapshot() const;
    uint64_t skipped() const;
    struct Rates {uint64_t received=0,decoded=0,ingressDropped=0;double receivedFps=0,decodedFps=0;bool ready=false;};
    Rates rates() const;
    struct RecoveryStatus {bool active=false;unsigned attempts=0;std::wstring message;};
    RecoveryStatus recoveryStatus()const {std::lock_guard lock(mutex_);return recovery_;}
    sink::CaptureAudioState audioState() const { return audio_.snapshot(); }
    void setAudioGain(float value) { audio_.setGain(value); }
    void setAudioSync(unsigned mode, int offset) { audio_.setSync(mode, offset); }
    void videoPresented(double pts, int64_t host, std::optional<int64_t> arrival) {
        audio_.videoPresented(pts, host, arrival);
    }
    void videoReset(bool resetAudio=true) { audio_.videoReset(resetAudio); }
private:
    friend struct RemotePlaySessionSourceTestAccess;
    void publishDecoded(const AVFrame*,pipeline::FramePacket,const SourceInfo&);
    void run(std::stop_token, RemotePlayConnectDesc);
    bool processStopRequest(RemotePlaySource&,std::stop_token);
    remoteplay::ControllerState takeControllerLocked(remoteplay::HostTime now);
    struct Frame { std::shared_ptr<AVFrame> frame; pipeline::FramePacket packet; SourceInfo info; };
    struct ControllerUpdate {
        remoteplay::HostTime stamp;
        remoteplay::ControllerState state;
    };
    mutable std::mutex mutex_;
    std::condition_variable ready_;
    std::unique_ptr<void, decltype(&CloseHandle)> frameEvent_{nullptr, &CloseHandle};
    std::jthread owner_;
    std::atomic<bool> alive_{false};
    std::atomic<bool> microphoneMuted_{false};
    bool initialized_=false, started_=false, failed_=false;
    std::optional<Frame> latest_;
    std::shared_ptr<AVFrame> view_;
    SourceInfo info_, publishedInfo_;
    remoteplay::SessionInbox::Snapshot snapshot_;
    std::shared_ptr<remoteplay::SessionInbox> sessionInbox_;
    remoteplay::ControllerState controller_;
    std::weak_ptr<remoteplay::MappedController> mappedController_;
    bool mappedPressOnly_ = false;
    remoteplay::GyroToStick gyroToStick_;
    remoteplay::AimCurve gyroAimCurve_;
    std::deque<ControllerUpdate> pendingControllers_;
    remoteplay::HostTime controllerStamp_=0;
    uint64_t skipped_=0;
    Rates rates_;
    RecoveryStatus recovery_;
    StopStatus stopStatus_;
    uint64_t publishedSequence_=0;
    remoteplay::ControllerFeedback feedback_;
    sink::CaptureAudioSession audio_;
};
}
