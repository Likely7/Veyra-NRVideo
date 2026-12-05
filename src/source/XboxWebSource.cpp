// SPDX-License-Identifier: GPL-3.0-only
// Xbox V2 session flow: provisioning through Microsoft's xHome service; the media
// plane is the reference Chromium player inside WebView2. The player exports
// complete Annex-B H.264 access units and Opus packets via RTCRtpScriptTransform
// (probe-verified on WebView2 142), so the decode and audio chains below need
// no bitstream conversion.
#include "veyra/source/XboxWebSource.h"
#include "veyra/xbox/DisconnectPolicy.h"
#include "veyra/xbox/ErrorDiagnostics.h"
#include "veyra/xbox/VideoDecodeRecovery.h"
#include "veyra/xbox/WebView2Host.h"

#include <windows.h>
#include <mmreg.h>

#include <opus/opus.h>

#include "veyra/remoteplay/MappedController.h"

extern "C" {
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
}

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <deque>
#include <format>
#include <utility>
#include <vector>

#include "veyra/Log.h"
#include "veyra/pipeline/ColorMetadata.h"
#include "veyra/sink/AudioFormat.h"
#include "veyra/source/CaptureCompressedDecoder.h"
#include "veyra/xbox/Account.h"
#include "veyra/xbox/Protocol.h"
#include "veyra/xbox/GamepadBridge.h"
#include "veyra/xbox/StreamApi.h"

namespace veyra::source {
namespace {

using Clock = std::chrono::steady_clock;
using json = nlohmann::json;

int64_t host100ns() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count() / 100;
}

std::wstring widen(const std::string& text) {
    if (text.empty()) return {};
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0);
    std::wstring out(size_t(std::max(size, 0)), L'\0');
    if (size > 0) MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), out.data(), size);
    return out;
}

pipeline::SourcePixelFormat pixelFormatOf(const AVFrame& frame) {
    if ((frame.format == AV_PIX_FMT_D3D12 || frame.format == AV_PIX_FMT_D3D11) && frame.hw_frames_ctx) {
        const auto* context = reinterpret_cast<const AVHWFramesContext*>(frame.hw_frames_ctx->data);
        return context->sw_format == AV_PIX_FMT_NV12 ? pipeline::SourcePixelFormat::NV12
             : context->sw_format == AV_PIX_FMT_P010 ? pipeline::SourcePixelFormat::P010 : pipeline::SourcePixelFormat::Unknown;
    }
    switch (frame.format) {
    case AV_PIX_FMT_NV12: return pipeline::SourcePixelFormat::NV12;
    case AV_PIX_FMT_YUV420P: return pipeline::SourcePixelFormat::Yuv420P;
    default: return pipeline::SourcePixelFormat::Unknown;
    }
}

// Console streams are 8-bit H.264 SDR: BT.709 limited range (v1 contract).
pipeline::ColorDescription fallbackColor() {
    pipeline::ColorDescription c;
    c.pixelFormat = pipeline::SourcePixelFormat::NV12;
    c.range = pipeline::ColorRange::Limited;
    c.rangeAssumed = true;
    c.matrixAssumed = c.transferAssumed = c.primariesAssumed = true;
    c.matrix = pipeline::YuvMatrix::BT709;
    c.transfer = pipeline::TransferFunction::BT709;
    c.primaries = pipeline::ColorPrimaries::BT709;
    c.preserveSdrCodeValues = true;
    return c;
}

AVFrame* allocNv12(unsigned width, unsigned height) {
    AVFrame* frame = av_frame_alloc();
    if (!frame) return nullptr;
    frame->format = AV_PIX_FMT_NV12;
    frame->width = int(width);
    frame->height = int(height);
    if (av_frame_get_buffer(frame, 32) < 0) { av_frame_free(&frame); return nullptr; }
    return frame;
}

double movingAverage(double current, double sample) { return current > 0 ? current * 0.95 + sample * 0.05 : sample; }

// True when the access unit carries an IDR slice or a sequence parameter set.
bool startsDecoding(const std::vector<uint8_t>& unit) {
    for (size_t i = 0; i + 3 < unit.size(); ++i) {
        if (unit[i] == 0 && unit[i + 1] == 0 && unit[i + 2] == 1) {
            const uint8_t type = unit[i + 3] & 0x1F;
            if (type == 5 || type == 7) return true;
            i += 2;
        }
    }
    return false;
}

} // namespace

struct XboxWebSource::Impl {
    XboxConnectDesc desc;
    std::shared_ptr<xbox::HttpsTransport> http;
    std::unique_ptr<xbox::StreamApi> api;
    std::string host, gsToken;
    std::string sessionId;
    xbox::WebView2Host web;
    std::atomic<bool> streaming{false}, ended{false}, connected{false}, inputReady{false};
    std::wstring endReason;
    std::string disconnectReason;
    std::mutex endMutex;
    bool firstExchange = true;           // guarded by signalTaskMutex
    // Signalling runs off the STA thread: the WebView2 callbacks only enqueue,
    // one worker performs the blocking REST exchanges in arrival order.
    struct SignalTask { bool offer = false; std::string sdp; std::vector<xbox::IceCandidate> ice; };
    std::mutex signalTaskMutex;
    std::condition_variable signalTaskCv;
    std::deque<SignalTask> signalTasks;
    bool stopSignal = false;
    std::thread signalThread;
    std::mutex stateMutex;
    std::condition_variable stateCv;
    std::string lastConnectionState;

    // Video: the WebView2 STA thread queues access units; the decode thread drains.
    struct Unit { std::vector<uint8_t> data; uint32_t rtp; int64_t arrival; bool keyframe = false; bool inputLoss = false; };
    std::mutex queueMutex;
    std::condition_variable queueCv;
    std::deque<Unit> queue;
    bool stopDecode = false;
    std::thread decodeThread, keepaliveThread;
    CaptureCompressedDecoder decoder;
    bool decoderOpen = false;
    std::atomic<bool> hardwareDecodeStatus{false};
    std::atomic<bool> softwareDecodeActive{false};
    AVFrame* dummyTarget = nullptr;
    unsigned width = 1920, height = 1080;
    int keepaliveSeconds = 30;
    Clock::time_point lastKeyframeRequest{};
    std::mutex keyframeMutex;
    std::atomic<uint64_t> keyframeRequests{0};

    struct Meta { int64_t pts, arrival, submitted = 0, decoded = 0; };
    std::deque<Meta> presented;
    std::mutex presentedMutex;

    // Audio
    OpusDecoder* opus = nullptr;
    std::vector<float> pcm;
    uint64_t audioSamples = 0;
    int64_t audioRtpTicks = 0;           // Opus RTP clock (48 kHz), unwrapped
    uint32_t lastAudioRtp = 0;
    bool haveAudioRtp = false;
    bool audioDiscontinuity = true;
    bool audioReady = false;

    // Input and feedback
    std::mutex inputMutex;
    std::weak_ptr<remoteplay::MappedController> mapped;
    bool native = false;
    std::string lastPadJson;
    Clock::time_point lastPadSent{};
    bool padSent = false;
    std::mutex feedbackMutex;
    remoteplay::ControllerFeedback feedback;
    bool feedbackPending = false;
    Clock::time_point rumbleUntil{};
    bool rumbling = false;

    std::atomic<uint64_t> units{0}, decoded{0}, ingressEvicted{0}, waitingKeyframeDropped{0}, interopSkipped{0}, errors{0}, videoBytes{0};
    std::atomic<unsigned> queueDepth{0}, queueHighWater{0};
    std::mutex statsMutex;
    double decodeMs = 0, decodeQueueMs = 0;
    mutable Clock::time_point rateStart = Clock::now();
    mutable uint64_t rateUnits = 0, rateDecoded = 0, rateBytes = 0;
    mutable double receivedFps = 0, decodedFps = 0, videoMbps = 0;

    void end(const std::string& reason, std::wstring text) {
        {
            std::lock_guard lock(endMutex);
            if (ended.load()) return;        // preserve the first, specific reason
            disconnectReason = reason;
            endReason = std::move(text);
            ended = true;
        }
        stateCv.notify_all();
    }

    ~Impl() {
        if (dummyTarget) av_frame_free(&dummyTarget);
        if (opus) opus_decoder_destroy(opus);
    }
};

XboxWebSource::XboxWebSource() : p_(std::make_shared<Impl>()) {
    frameEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
}

XboxWebSource::~XboxWebSource() {
    close();
    if (frameEvent_) { CloseHandle(frameEvent_); frameEvent_ = nullptr; }
}

void XboxWebSource::setState(XboxStats::State state, std::wstring message) {
    std::lock_guard lock(mutex_);
    stats_.state = state;
    stats_.message = std::move(message);
}

void XboxWebSource::requestKeyframe() {
    const auto session = p_.load();
    if (!session) return;
    auto& p = *session;
    {
        std::lock_guard lock(p.keyframeMutex);
        const auto now = Clock::now();
        if (now - p.lastKeyframeRequest < std::chrono::milliseconds(500)) return;
        p.lastKeyframeRequest = now;
    }
    ++p.keyframeRequests;
    // The player's Control channel also pulses every 5 s on its own; this is
    // the loss/decode-recovery request on top of that cadence.
    p.web.sendKeyframeRequest();
}

bool XboxWebSource::connect(XboxConnectDesc desc) {
    close();
    auto next = std::make_shared<Impl>();
    {
        std::lock_guard lock(mutex_);
        initialized_ = started_ = false;
        latest_.reset();
        if (frameEvent_) ResetEvent(frameEvent_);
        view_.reset();
        sequence_ = skipped_ = 0;
        openFlagPending_ = true;
        stats_ = {};
        stats_.state = XboxStats::State::Starting;
        stats_.controlOnly = desc.controlOnly;
        stats_.transportEngine = 2;
        info_ = {};
        next = p_.exchange(std::move(next));
    }
    next.reset();   // Retire the old decoder after releasing the snapshot lock.
    cancel_ = false;
    owner_ = std::jthread([this, request = std::move(desc)]() mutable { run(std::move(request)); });
    std::unique_lock lock(mutex_);
    ready_.wait(lock, [&] { return initialized_; });
    if (!started_) {
        lock.unlock();
        close();
        return false;
    }
    info_ = publishedInfo_;
    return true;
}

void XboxWebSource::run(XboxConnectDesc desc) {
    const auto session = p_.load();
    auto& p = *session;
    p.desc = std::move(desc);
    const auto fail = [&](std::wstring message, std::string reason = {}) {
        log::error("xbox-web", reason.empty() ? "connect failed" : "connect failed: " + reason);
        std::lock_guard lock(mutex_);
        stats_.state = XboxStats::State::Failed;
        stats_.message = std::move(message);
        if (!reason.empty()) stats_.disconnectReason = std::move(reason);
        initialized_ = true;
        started_ = false;
        ready_.notify_all();
    };
    const auto cancelled = [&] { return cancel_.load() || (p.desc.stopRequested && p.desc.stopRequested->load()); };

    try {
        if (!p.desc.account || !p.desc.account->signedIn()) { fail(L"请先登录 Xbox 账号。"); return; }
        setState(XboxStats::State::Starting, L"正在登录 Xbox 串流服务…");
        const xbox::StreamingAccess access = p.desc.account->streamingAccess();
        p.http = xbox::makeWinHttpTransport(&cancel_);
        p.api = std::make_unique<xbox::StreamApi>(p.http, access.host, access.gsToken);
        p.api->setProfile(p.desc.profile);
        p.api->setTokenRefresh([this, &p]() -> std::string {
            if (cancel_.load() || (p.desc.stopRequested && p.desc.stopRequested->load())) return {};
            auto renewed = p.desc.account->tryRenewStreamingAccess(p.gsToken, *p.http);
            if (!renewed) return {};
            p.gsToken = renewed->gsToken;
            return p.gsToken;
        });
        p.host = access.host;
        p.gsToken = access.gsToken;
        log::info("xbox-web", "streaming region " + access.regionName + " host " + access.host);

        setState(XboxStats::State::Starting, L"正在唤醒主机并准备串流…");
        if (p.desc.controlOnly) p.desc.profile.tier = xbox::QualityTier::P720;
        p.sessionId = p.desc.controlOnly
            ? p.api->play(p.desc.serverId, p.desc.locale, true, p.desc.resolution)
            : p.api->play(p.desc.serverId, p.desc.locale, p.desc.profile, p.desc.resolution);
        {
            std::lock_guard lock(mutex_);
            stats_.qualityTier = int(p.desc.profile.tier);
            stats_.transportEngine = 2;
        }
        p.softwareDecodeActive.store(p.desc.softwareDecode);
        log::info("xbox-web", std::format("profile tier={} controlOnly={} bitrateKbps={} fullTeredo={} softwareDecode={} d3d11Decode={}",
            int(p.desc.profile.tier), p.desc.controlOnly, p.desc.profile.videoBitrateKbps,
            p.desc.profile.fullTeredo, p.desc.softwareDecode,
            p.desc.d3d11Decode || p.desc.profile.decodeBackend == xbox::DecodeBackend::D3D11VA));
        log::info("xbox-web", "session " + p.sessionId);
        bool connectSent = false;
        const auto deadline = Clock::now() + std::chrono::seconds(120);
        for (;;) {
            if (cancelled()) { fail(L"已取消。"); return; }
            if (Clock::now() > deadline) { fail(L"主机长时间没有准备好串流。请确认主机开着并且网络正常。"); return; }
            const xbox::SessionState state = p.api->state(p.sessionId);
            log::info("xbox-web", "session state " + state.state);
            if (state.state == "Provisioned") break;
            if (state.state == "Failed") {
                log::error("xbox-web", "session failed code=" + (state.errorCode.empty() ? std::string("?") : state.errorCode) +
                                   " message=" + (state.errorMessage.empty() ? std::string("?") : state.errorMessage));
                fail(xbox::describeSessionFailure(state.errorCode, state.errorMessage));
                return;
            }
            if (state.state == "ReadyToConnect" && !connectSent) {
                p.api->connect(p.sessionId, p.desc.account->transferToken());
                connectSent = true;
                continue;
            }
            std::this_thread::sleep_for(std::chrono::seconds(1));
        }

        setState(XboxStats::State::Connecting, L"正在建立连接…");

        // Audio output: stereo float at 48 kHz (v1 plumbing). Skipped in lightweight controlOnly mode.
        if (!p.desc.controlOnly) {
            int opusError = 0;
            p.opus = opus_decoder_create(48000, 2, &opusError);
            if (p.opus && opusError == OPUS_OK) {
                p.pcm.assign(5760 * 2, 0.f);
                sink::AudioFormat layout;
                layout.channels = 2;
                layout.mask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
                const WAVEFORMATEXTENSIBLE wave = sink::floatWave(layout);
                p.audioReady = audio_.configure(wave.Format, sizeof(wave)) && audio_.start();
                if (!p.audioReady) log::warn("xbox-web-audio", "the audio output could not be started; the stream continues without sound");
            } else {
                log::error("xbox-web-audio", std::format("Opus decoder creation failed code={}", opusError));
            }
        }

        // The WebView2 media callbacks. Everything here runs on the host's STA
        // thread: queue and return, never block on the network or the decoder.
        xbox::WebView2HostCallbacks callbacks;
        if (p.desc.controlOnly) {
            callbacks.keepalive = [&p](uint32_t frames) {
                p.units.fetch_add(frames, std::memory_order_relaxed);
            };
        } else {
            callbacks.videoFrame = [&p](std::vector<uint8_t>&& unit, uint32_t rtp, int64_t /*timestampUs*/,
                                        bool keyframe, int64_t arrival) {
                p.units.fetch_add(1, std::memory_order_relaxed);
                p.videoBytes.fetch_add(unit.size(), std::memory_order_relaxed);
                std::lock_guard lock(p.queueMutex);
                // Latency first (v1): a decoder that falls behind drops the oldest.
                const auto lost = xbox::trimVideoInputs(p.queue, 8);
                if (lost) p.ingressEvicted.fetch_add(lost, std::memory_order_relaxed);
                p.queue.push_back({std::move(unit), rtp, arrival, keyframe, lost > 0 && p.queue.empty()});
                const unsigned depth = unsigned(p.queue.size());
                p.queueDepth.store(depth, std::memory_order_relaxed);
                if (depth > p.queueHighWater.load(std::memory_order_relaxed)) p.queueHighWater.store(depth, std::memory_order_relaxed);
                p.queueCv.notify_one();
            };
            callbacks.audioFrame = [this, &p](std::vector<uint8_t>&& packet, uint32_t rtp, int64_t /*timestampUs*/, int64_t /*arrival*/) {
                if (!p.audioReady || !p.opus) return;
                // Time comes from RTP, not from counting decoded samples: a loss
                // leaves a gap instead of pulling audio ahead (v1 contract).
                if (p.haveAudioRtp) {
                    const auto advance = int32_t(rtp - p.lastAudioRtp);
                    if (advance <= 0) return;
                    p.audioRtpTicks += advance;
                }
                p.lastAudioRtp = rtp;
                p.haveAudioRtp = true;
                const int frames = opus_decode_float(p.opus, packet.data(), opus_int32(packet.size()), p.pcm.data(), 5760, 0);
                if (frames <= 0) { p.audioDiscontinuity = true; return; }
                const double ptsMs = double(p.audioRtpTicks) / 48.0;
                const bool accepted = audio_.push(p.pcm.data(), size_t(frames) * 2 * sizeof(float), ptsMs, p.audioDiscontinuity);
                if (!p.audioSamples) log::info("xbox-web-audio", std::format("first Opus block samples={} accepted={}", frames, accepted));
                p.audioDiscontinuity = false;
                p.audioSamples += uint64_t(frames);
            };
        }
        callbacks.offer = [&p](std::string sdp) {
            std::lock_guard lock(p.signalTaskMutex);
            p.signalTasks.push_back({true, std::move(sdp), {}});
            p.signalTaskCv.notify_one();
        };
        callbacks.ice = [&p](std::vector<xbox::IceCandidate> local) {
            std::lock_guard lock(p.signalTaskMutex);
            p.signalTasks.push_back({false, {}, std::move(local)});
            p.signalTaskCv.notify_one();
        };
        callbacks.state = [&p](std::string state) {
            log::info("xbox-web", "connection state " + state);
            {
                std::lock_guard lock(p.stateMutex);
                p.lastConnectionState = state;
            }
            if (state == "connected") {
                p.connected = true;
                p.stateCv.notify_all();
            } else if (state == "failed" || state == "closed") {
                p.connected = false;
                p.inputReady = false;
                p.end("connection lost", p.streaming.load()
                    ? L"与主机的连接中断了。"
                    : xbox::describeIceOrConnectionFailure("WebRTC " + state, 2));
            } else {
                p.stateCv.notify_all();
            }
        };
        callbacks.inputReady = [&p] {
            log::info("xbox-web", "input and control channels ready");
            p.inputReady = true;
            p.connected = true;
            p.stateCv.notify_all();
        };
        callbacks.rumble = [&p](const xbox::WebRumble& r) {
            const auto level = [](double v) { return uint8_t(std::clamp(v, 0.0, 1.0) * 255.0); };
            std::lock_guard lock(p.feedbackMutex);
            p.feedback.rumble = true;
            p.feedback.left = level(r.high);     // high = strong (left) motor
            p.feedback.right = level(r.low);     // low  = weak (right) motor
            p.feedbackPending = true;
            p.rumbling = p.feedback.left || p.feedback.right;
            p.rumbleUntil = Clock::now() + std::chrono::milliseconds(r.durationMs > 0 ? r.durationMs : 1000);
        };
        callbacks.failed = [&p](std::string reason) {
            p.end("webview failed", L"WebView2 运行出错（" + widen(reason) + L"）。请确认已安装 WebView2 运行时。");
        };

        // The signalling worker: blocking REST exchanges run here, in arrival
        // order, never on the WebView2 STA thread.
        p.signalThread = std::thread([&p] {
            for (;;) {
                Impl::SignalTask task;
                {
                    std::unique_lock lock(p.signalTaskMutex);
                    p.signalTaskCv.wait(lock, [&] { return p.stopSignal || !p.signalTasks.empty(); });
                    if (p.stopSignal) return;
                    task = std::move(p.signalTasks.front());
                    p.signalTasks.pop_front();
                }
                if (task.offer) {
                    try {
                        const std::string answer = p.api->exchangeSdp(p.sessionId, task.sdp);
                        p.web.sendAnswer(answer);
                    } catch (const std::exception& e) {
                        log::error("xbox-web", std::string("SDP exchange: ") + e.what());
                        bool first;
                        { std::lock_guard lock(p.signalTaskMutex); first = p.firstExchange; }
                        // A chat renegotiation failure must not tear down a running stream.
                        if (first) p.end("sdp exchange failed", L"Xbox 连接失败：SDP 交换出错（" + widen(e.what()) + L"）。");
                    }
                } else {
                    try {
                        const std::vector<xbox::IceCandidate> remote = p.api->exchangeIce(p.sessionId, task.ice);
                        { std::lock_guard lock(p.signalTaskMutex); p.firstExchange = false; }
                        p.web.sendRemoteIce(remote);
                    } catch (const std::exception& e) {
                        log::error("xbox-web", std::string("ICE exchange: ") + e.what());
                        p.end("ice exchange failed", xbox::describeIceOrConnectionFailure(e.what(), 2));
                    }
                }
            }
        });

        if (!p.web.start(nullptr, std::move(callbacks), std::chrono::seconds(30))) {
            const std::string why = p.web.startFailureReason();
            fail(L"WebView2 启动失败" + (why.empty()
                ? std::wstring(L"（超时）。请确认已安装 Microsoft Edge WebView2 运行时。")
                : L"：" + widen(why)),
                "webview-init-failed");
            return;
        }
        if (cancelled()) { fail(L"已取消。"); return; }

        // Player config: force H264 (the decode chain is FFmpeg H264), carry
        // the profile's bitrate cap and the first TURN server, if configured.
        json config{
            {"codec", "video/H264"},
            {"codecProfiles", json::array({"4d", "42e", "420"})},
            {"pollingRate", 250},
            {"vibration", true},
            {"deadzone", 0.0},   // SDL already applies the user's deadzone
            {"controlOnly", p.desc.controlOnly},
        };
        if (p.desc.profile.videoBitrateKbps > 0) config["videoBitrate"] = p.desc.profile.videoBitrateKbps;
        if (p.desc.profile.audioBitrateKbps > 0) config["audioBitrate"] = p.desc.profile.audioBitrateKbps;
        for (const auto& server : p.desc.profile.iceServers) {
            if (server.url.rfind("turn:", 0) == 0 || server.url.rfind("turns:", 0) == 0) {
                config["turnServer"] = {{"url", server.url}, {"username", server.username}, {"credential", server.credential}};
                break;
            }
        }
        p.web.startSession(config.dump());

        // Wait for the WebRTC connection (and input-channel handshake in controlOnly mode).
        {
            std::unique_lock lock(p.stateMutex);
            const bool up = p.stateCv.wait_for(lock, std::chrono::seconds(60), [&] {
                const bool ready = p.desc.controlOnly ? p.inputReady.load() : p.connected.load();
                return ready || p.ended.load() || cancelled();
            });
            if (cancelled()) { fail(L"已取消。"); return; }
            if (p.ended.load()) {
                std::wstring reason;
                std::string code;
                { std::lock_guard endLock(p.endMutex); reason = p.endReason; code = p.disconnectReason; }
                fail(reason.empty() ? xbox::describeIceOrConnectionFailure({}, 2) : std::move(reason), std::move(code));
                return;
            }
            if (!up) {
                fail(p.connected.load() ? xbox::describeHandshakeTimeout(2)
                                        : xbox::describeIceOrConnectionFailure("timed out", 2),
                     "connection timeout");
                return;
            }
        }

        // The service's advisory pulse; keep the historical 30 s unless faster.
        try {
            const int pulse = p.api->keepAlivePulseInSeconds(p.sessionId);
            if (pulse > 0) p.keepaliveSeconds = std::min(30, std::max(1, pulse / 2));
        } catch (const std::exception& e) {
            log::warn("xbox-web", std::string("configuration: ") + e.what());
        }
        if (p.desc.controlOnly) {
            p.width = 1280;
            p.height = 720;
        } else if (p.desc.resolution != xbox::StreamResolution::Auto) {
            const auto [vw, vh] = xbox::streamExtent(p.desc.resolution);
            p.width = vw;
            p.height = vh;
        } else {
            int vw = 1920, vh = 1080;
            xbox::viewportForTier(p.desc.profile.tier, &vw, &vh);
            p.width = unsigned(vw);
            p.height = unsigned(vh);
        }
        // Hand token renewal to the keepalive worker so keepalive(id, renew) does not double-refresh.
        p.api->setTokenRefresh({});
        p.stopDecode = false;
        if (!p.desc.controlOnly) p.decodeThread = std::thread([this] { decodeLoop(); });
        else log::info("xbox-web-control", "ready; V2 lightweight controlOnly active (decode, audio and frame IPC disabled)");
        p.keepaliveThread = std::thread([&p, cancelled, expiresAt = access.expiresAt]() mutable {
            auto next = Clock::now() + std::chrono::seconds(p.keepaliveSeconds);
            auto nextRenewal = Clock::time_point::min();
            const auto nowUnix = [] {
                return std::chrono::duration_cast<std::chrono::seconds>(
                    std::chrono::system_clock::now().time_since_epoch()).count();
            };
            const xbox::StreamApi::RenewToken renew = [&]() -> std::string {
                const auto now = Clock::now();
                if (cancelled() || p.ended.load() || now < nextRenewal) return {};
                nextRenewal = now + std::chrono::minutes(2);
                try {
                    auto renewed = p.desc.account->tryRenewStreamingAccess(p.gsToken, *p.http);
                    if (!renewed) {
                        nextRenewal = now + std::chrono::seconds(30);
                        return {};
                    }
                    expiresAt = renewed->expiresAt;
                    p.gsToken = std::move(renewed->gsToken);
                    log::info("xbox-web", std::format("streaming lease refreshed; valid for {} s", expiresAt - nowUnix()));
                    return p.gsToken;
                } catch (const std::exception& e) {
                    if (!cancelled()) log::warn("xbox-web", std::string("streaming lease renewal failed: ") + e.what());
                    return {};
                }
            };
            while (!cancelled() && !p.ended.load()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
                if (cancelled() || p.ended.load()) break;
                if (Clock::now() < next) continue;
                next = Clock::now() + std::chrono::seconds(p.keepaliveSeconds);
                try {
                    if (expiresAt > 0 && nowUnix() >= expiresAt - 300) {
                        if (auto token = renew(); !token.empty()) p.api->setToken(std::move(token));
                    }
                    p.api->keepalive(p.sessionId, renew);
                } catch (const xbox::ServiceError& e) {
                    log::warn("xbox-web", std::format("keepalive HTTP {}", e.status));
                    if (e.status == 404) p.end("session expired", L"串流会话已在服务器端结束。");
                } catch (const std::exception& e) {
                    log::warn("xbox-web", std::string("keepalive: ") + e.what());
                }
            }
        });
        // The player's Control channel requests a keyframe every 5 s itself;
        // no C++ cadence thread is needed here (requestKeyframe covers recovery).
        {
            std::lock_guard lock(p.inputMutex);
            p.streaming = true;
        }
        {
            std::lock_guard lock(mutex_);
            if (stats_.state != XboxStats::State::Failed) {
                stats_.state = XboxStats::State::Streaming;
                stats_.message.clear();
            }
            publishedInfo_ = info_;
            publishedInfo_.opened = true;
            publishedInfo_.kind = pipeline::SourceKind::Xbox;
            publishedInfo_.averageFps = 60.0;
            publishedInfo_.nominalRateNum = 60;
            publishedInfo_.nominalRateDen = 1;
            publishedInfo_.timestampQuantum = 1.0 / 60.0;
            publishedInfo_.duration = pipeline::Rational::unknown();
            publishedInfo_.width = p.width;
            publishedInfo_.height = p.height;
            publishedInfo_.displayAspect = 16.0 / 9.0;
            publishedInfo_.videoCodecName = "H.264";
            publishedInfo_.color = fallbackColor();
            info_ = publishedInfo_;
            initialized_ = true;
            started_ = true;
        }
        ready_.notify_all();
        if (!p.ended.load()) log::info("xbox-web", "streaming");
        while (!cancelled() && !p.ended.load()) std::this_thread::sleep_for(std::chrono::milliseconds(50));
        if (p.ended.load()) {
            std::wstring reason;
            std::string code;
            { std::lock_guard lock(p.endMutex); reason = p.endReason; code = p.disconnectReason; }
            std::lock_guard lock(mutex_);
            if (stats_.state != XboxStats::State::Failed) {
                stats_.state = XboxStats::State::Ended;
                stats_.message = std::move(reason);
                stats_.disconnectReason = code;
                stats_.reconnectable = xbox::reconnectableDisconnect(code);
            }
        }
    } catch (const xbox::ServiceError& e) {
        log::error("xbox-web", std::format("service error {} {}", e.status, e.what()));
        std::wstring message = xbox::describeServiceBodyFailure(e.body);
        if (message.empty()) message = xbox::describeXboxError(e.body);
        if (message.empty()) {
            if (e.status == 401 || e.status == 403 || std::string(e.what()) == "sign-in expired") message = L"Xbox 登录已失效，请重新登录。";
            else message = std::format(L"Xbox 服务返回错误（HTTP {}）。", e.status);
        }
        if (!initialized_) fail(std::move(message));
        else setState(XboxStats::State::Failed, std::move(message));
    } catch (const xbox::NetworkError& e) {
        log::error("xbox-web", std::string("network: ") + e.what());
        std::wstring message = cancel_ ? L"已取消。" : L"连不上 Xbox 服务，请检查网络、Windows 代理或 Clash TUN / 加速器分流设置。（" + widen(e.what()) + L"）";
        if (!initialized_) fail(std::move(message));
        else setState(XboxStats::State::Failed, std::move(message));
        if (p.desc.controlOnly && !cancelled()) {
            std::lock_guard lock(mutex_);
            stats_.reconnectable = true;
            stats_.disconnectReason = "connection lost";
        }
    } catch (const std::exception& e) {
        log::error("xbox-web", std::string("session failed: ") + e.what());
        if (!initialized_) fail(L"Xbox 串流出错：" + widen(e.what()));
        else setState(XboxStats::State::Failed, L"Xbox 串流出错：" + widen(e.what()));
    }
}

void XboxWebSource::decodeLoop() {
    const auto session = p_.load();
    auto& p = *session;
    bool seenKeyframe = false, recovering = false, forceSoftware = p.desc.softwareDecode;
    bool pendingInteropDrop = false;
    p.softwareDecodeActive.store(forceSoftware);
    xbox::VideoDecodeRecovery recovery;
    int64_t lastPts = -1;
    uint32_t lastRtp = 0;
    int64_t rtpHigh = 0;
    bool haveRtp = false;
    std::deque<Impl::Meta> metas;
    const auto waitForKeyframe = [&] {
        if (!recovery.keyframeWaitExpired(Clock::now())) {
            requestKeyframe();
            return true;
        }
        setState(XboxStats::State::Failed, L"Xbox 串流持续未收到可用关键帧。请重新连接并保留日志。");
        p.ended = true;
        return false;
    };
    log::info("xbox-web", "decode thread started");
    for (;;) {
        Impl::Unit unit;
        {
            std::unique_lock lock(p.queueMutex);
            p.queueCv.wait(lock, [&] { return p.stopDecode || !p.queue.empty(); });
            if (p.stopDecode) break;
            unit = std::move(p.queue.front());
            p.queue.pop_front();
            p.queueDepth.store(unsigned(p.queue.size()), std::memory_order_relaxed);
        }
        if (unit.inputLoss) {
            // A missing AU invalidates H.264's reference chain; an IDR request
            // alone does not repair the decode context (v1 recovery contract).
            if (p.decoderOpen) p.decoder.recoverAtKeyframe();
            seenKeyframe = false;
            recovering = true;
            metas.clear();
            requestKeyframe();
            log::warn("xbox-web-decode-recovery", "input queue lost access units; history reset, waiting for keyframe");
        }
        // The transform marks keyframes (type key); the NAL scan is the
        // belt-and-braces check, identical to v1.
        if (!seenKeyframe && !unit.keyframe && !startsDecoding(unit.data)) {
            p.waitingKeyframeDropped.fetch_add(1, std::memory_order_relaxed);
            if (!waitForKeyframe()) break;
            continue;
        }
        if (!p.decoderOpen) {
            p.decoder.setStreamProfile(true);
            p.decoder.preserveSoftwareStreamExtent(true);
            const bool useD3D11 = p.desc.d3d11Decode || p.desc.profile.decodeBackend == xbox::DecodeBackend::D3D11VA;
            if (!p.decoder.open(CaptureCodec::H264, p.width, p.height, nullptr, 0,
                                forceSoftware ? nullptr : p.desc.decodeDevice.get(),
                                forceSoftware ? nullptr : p.desc.decodeQueue.get(),
                                useD3D11 ? CaptureCompressedDecoder::HardwareMode::D3D11Retained : CaptureCompressedDecoder::HardwareMode::Default)) {
                log::error("xbox-web", "no usable H.264 decoder");
                setState(XboxStats::State::Failed, L"没有可用的 H.264 解码器。");
                p.ended = true;
                break;
            }
            p.decoderOpen = true;
            p.hardwareDecodeStatus.store(p.decoder.hardwareActive(), std::memory_order_relaxed);
            p.softwareDecodeActive.store(!p.decoder.hardwareActive(), std::memory_order_relaxed);
            if (!p.dummyTarget) p.dummyTarget = allocNv12(16, 16);
            log::info("xbox-web", std::string("decoder ") + p.decoder.backendName());
        }
        // 90 kHz RTP timestamps, unwrapped, to 100 ns ticks (v1 media clock).
        if (haveRtp && unit.rtp < lastRtp && lastRtp - unit.rtp > 0x80000000u) rtpHigh += int64_t(1) << 32;
        lastRtp = unit.rtp;
        haveRtp = true;
        int64_t pts = (rtpHigh + int64_t(unit.rtp)) * 1000 / 9;
        if (pts <= lastPts) pts = lastPts + 166667;
        lastPts = pts;
        const auto submitted = host100ns();
        metas.push_back({pts, unit.arrival, submitted, 0});
        if (metas.size() > 64) metas.pop_front();

        const auto begin = Clock::now();
        const bool needsTarget = p.decoder.framesDecoded() == 0 || !p.decoder.hardwareActive();
        AVFrame* target = needsTarget ? allocNv12(p.width, p.height) : p.dummyTarget;
        AVFrame* out = nullptr;
        bool hardware = false;
        const bool produced = target && p.decoder.decode(unit.data.data(), unit.data.size(), pts, target, &out, hardware);
        p.hardwareDecodeStatus.store(p.decoder.hardwareActive(), std::memory_order_relaxed);
        p.softwareDecodeActive.store(!p.decoder.hardwareActive(), std::memory_order_relaxed);
        const double decodeMs = std::chrono::duration<double, std::milli>(Clock::now() - begin).count();
        if (!produced) {
            if (needsTarget && target) av_frame_free(&target);
            if (p.decoder.waitingForInput() && p.decoder.surfaceBusy()) {
                p.interopSkipped.fetch_add(1, std::memory_order_relaxed);
                pendingInteropDrop = true;
                seenKeyframe = true;
                recovery.picture();
                continue;
            }
            if (!p.decoder.waitingForInput()) {
                ++p.errors;
                seenKeyframe = false;
                recovering = true;
                metas.clear();
                const std::string error = p.decoder.lastError();
                const bool wasHardware = p.decoder.hardwareActive();
                const auto action = recovery.failed(wasHardware);
                const char* name = action == xbox::VideoDecodeRecoveryAction::ResetHistory ? "reset-history" :
                    action == xbox::VideoDecodeRecoveryAction::ReopenHardware ? "reopen-hardware" :
                    action == xbox::VideoDecodeRecoveryAction::UseSoftware ? "use-software" : "stop";
                log::warn("xbox-web-decode-recovery", std::format("action={} backend={} errors={} detail={}",
                    name, p.decoder.backendName(), p.errors.load(), error));
                if (action == xbox::VideoDecodeRecoveryAction::Stop) {
                    setState(XboxStats::State::Failed, L"Xbox 视频解码连续失败，恢复后仍无法出画。请重连，并保留日志。");
                    p.ended = true;
                    break;
                }
                if (action == xbox::VideoDecodeRecoveryAction::ResetHistory) p.decoder.recoverAtKeyframe();
                else {
                    p.hardwareDecodeStatus.store(false, std::memory_order_relaxed);
                    p.decoder.close();
                    p.decoderOpen = false;
                    if (action == xbox::VideoDecodeRecoveryAction::UseSoftware) {
                        forceSoftware = true;
                        p.softwareDecodeActive.store(true, std::memory_order_relaxed);
                    }
                }
                requestKeyframe();
            } else if (!seenKeyframe && !waitForKeyframe()) {
                break;
            }
            continue;
        }
        std::shared_ptr<AVFrame> frame;
        if (hardware) {
            AVFrame* cloned = av_frame_clone(out);
            if (cloned) frame.reset(cloned, [](AVFrame* f) { av_frame_free(&f); });
            if (needsTarget && target) av_frame_free(&target);
        } else {
            frame.reset(target, [](AVFrame* f) { av_frame_free(&f); });
        }
        if (!frame) { ++p.errors; continue; }
        recovery.picture();
        seenKeyframe = true;
        if (unsigned(frame->width) != p.width || unsigned(frame->height) != p.height) {
            log::info("xbox-web", std::format("decoded stream extent {}x{} replaces estimate {}x{} backend={}",
                frame->width, frame->height, p.width, p.height, p.decoder.backendName()));
            p.width = unsigned(frame->width);
            p.height = unsigned(frame->height);
        }

        Impl::Meta frameMeta{pts, unit.arrival, submitted, 0};
        int64_t arrival = unit.arrival;
        const int64_t framePts = frame->pts != AV_NOPTS_VALUE ? frame->pts : pts;
        bool haveFrameMeta = false;
        for (const auto& meta : metas) if (meta.pts == framePts) { frameMeta = meta; arrival = meta.arrival; haveFrameMeta = true; break; }
        frameMeta.pts = framePts;
        frameMeta.decoded = host100ns();

        pipeline::FramePacket packet{};
        packet.sourceKind = pipeline::SourceKind::Xbox;
        packet.pts = pipeline::Rational{framePts, 10000000};
        packet.duration = pipeline::Rational{166667, 10000000};
        packet.arrivalHost100ns = arrival;
        packet.decodedHost100ns = host100ns();
        if (recovering) {
            packet.flags |= static_cast<pipeline::FrameFlags>(pipeline::FrameFlagBits::Discontinuity);
            log::info("xbox-web-decode-recovery", std::format("picture restored backend={} pts100ns={} errors={}",
                p.decoder.backendName(), framePts, p.errors.load()));
            recovering = false;
        }
        auto fallback = fallbackColor();
        packet.colorInfo = pipeline::resolveFrameColor(*frame, fallback);
        packet.colorInfo.pixelFormat = pixelFormatOf(*frame);
        if (packet.colorInfo.pixelFormat == pipeline::SourcePixelFormat::Unknown) { ++p.errors; continue; }
        if (frame->format == AV_PIX_FMT_D3D11 && !p.decoder.hardwareSurface(packet.hardwareSurface)) {
            ++p.errors;
            continue;
        }

        SourceInfo info;
        {
            std::lock_guard lock(mutex_);
            info = info_;
            stats_.width = unsigned(frame->width);
            stats_.height = unsigned(frame->height);
        }
        info.color = packet.colorInfo;
        info.hardwareDecodeActive = hardware;
        info.videoDecodePath = hardware ? p.decoder.backendName() : "software";
        if (pendingInteropDrop) {
            packet.flags |= static_cast<pipeline::FrameFlags>(pipeline::FrameFlagBits::Drop);
            pendingInteropDrop = false;
        }
        if (info.width != unsigned(frame->width) || info.height != unsigned(frame->height)) {
            info.width = unsigned(frame->width);
            info.height = unsigned(frame->height);
            info.displayAspect = frame->height > 0 ? double(frame->width) / double(frame->height) : 0.0;
            packet.flags |= static_cast<pipeline::FrameFlags>(pipeline::FrameFlagBits::Resize);
        }
        {
            std::lock_guard lock(p.presentedMutex);
            p.presented.push_back(frameMeta);
            if (p.presented.size() > 64) p.presented.pop_front();
        }
        {
            std::lock_guard lock(p.statsMutex);
            p.decodeMs = movingAverage(p.decodeMs, decodeMs);
            if (haveFrameMeta) p.decodeQueueMs = movingAverage(p.decodeQueueMs, double(frameMeta.submitted - frameMeta.arrival) / 10000.0);
        }
        ++p.decoded;
        publish(std::move(frame), packet, info);
    }
    log::info("xbox-web", "decode thread stopped");
}

void XboxWebSource::publish(std::shared_ptr<AVFrame> frame, const pipeline::FramePacket& packet, const SourceInfo& info) {
    std::lock_guard lock(mutex_);
    Frame item{std::move(frame), packet, info};
    item.packet.sequence = ++sequence_;
    if (openFlagPending_) {
        item.packet.flags |= static_cast<pipeline::FrameFlags>(pipeline::FrameFlagBits::Open);
        openFlagPending_ = false;
    }
    if (latest_) {
        ++skipped_;
        item.packet.flags |= latest_->packet.flags;
        item.packet.flags |= static_cast<pipeline::FrameFlags>(pipeline::FrameFlagBits::Drop);
    }
    latest_ = std::move(item);
    if (frameEvent_) SetEvent(frameEvent_);
}

SourceReadStatus XboxWebSource::read(pipeline::FramePacket& packet, const AVFrame** frame) {
    if (frame) *frame = nullptr;
    std::lock_guard lock(mutex_);
    if (stats_.state == XboxStats::State::Failed || stats_.state == XboxStats::State::Ended) return SourceReadStatus::Error;
    if (!latest_) return started_ ? SourceReadStatus::Waiting : SourceReadStatus::Error;
    packet = latest_->packet;
    info_ = latest_->info;
    view_ = std::move(latest_->frame);
    latest_.reset();
    if (frameEvent_) ResetEvent(frameEvent_);
    if (frame) *frame = view_.get();
    return SourceReadStatus::Frame;
}

void XboxWebSource::videoPresented(double ptsMs, int64_t host, bool /*sourceFrame*/) {
    std::optional<int64_t> arrival;
    if (const auto session = p_.load()) {
        std::lock_guard lock(session->presentedMutex);
        const int64_t pts100 = int64_t(ptsMs * 10000.0);
        for (const auto& meta : session->presented) if (std::llabs(meta.pts - pts100) < 5) { arrival = meta.arrival; break; }
    }
    audio_.videoPresented(ptsMs, host, arrival);
}

void XboxWebSource::controller(const remoteplay::ControllerState& state) {
    const auto session = p_.load();
    if (!session) return;
    auto& p = *session;
    std::shared_ptr<remoteplay::MappedController> mapped;
    bool native = false;
    {
        std::lock_guard lock(p.inputMutex);
        if (!p.streaming.load() || !p.desc.gamepad) return;
        mapped = p.mapped.lock();
        native = p.native;
    }
    const auto now = Clock::now();
    const auto us = std::chrono::duration_cast<std::chrono::microseconds>(now.time_since_epoch()).count();
    std::optional<remoteplay::ControllerState> mappedSample;
    if (mapped) mappedSample = mapped->sample(us, state);
    // V2 does not implement native remote keyboard/mouse; never black out gamepad input when native is toggled.
    const remoteplay::ControllerState effective = xbox::resolveWebGamepadState(state, mappedSample, native);
    const std::string message = xbox::gamepadStateJson(effective).dump();
    std::lock_guard lock(p.inputMutex);
    if (!p.streaming.load() || !p.desc.gamepad) return;
    if (p.padSent && message == p.lastPadJson && now - p.lastPadSent < std::chrono::milliseconds(33)) return;
    p.web.sendGamepad(message);
    p.lastPadJson = message;
    p.lastPadSent = now;
    p.padSent = true;
}

void XboxWebSource::setMappedController(std::weak_ptr<remoteplay::MappedController> mapped, bool native) {
    const auto session = p_.load();
    if (!session) return;
    if (native)
        log::warn("xbox-web", "nativeXbox keyboard/mouse is not supported on V2 transport; keeping virtual gamepad input active");
    std::lock_guard lock(session->inputMutex);
    session->native = false;
    session->mapped = std::move(mapped);
}

void XboxWebSource::resyncGamepad() {
    const auto session = p_.load();
    if (!session) return;
    auto& p = *session;
    if (!p.streaming.load() || p.ended.load() || cancel_.load()) return;
    log::info("xbox-web", "resync gamepad 0 requested");
    p.web.resyncGamepad();
    std::lock_guard lock(p.inputMutex);
    p.padSent = false;
}

void XboxWebSource::nativeKey(xbox::KeyboardFrame) {}

void XboxWebSource::nativeMouse(xbox::MouseFrame) {}

remoteplay::ControllerFeedback XboxWebSource::takeFeedback() {
    remoteplay::ControllerFeedback out;
    const auto session = p_.load();
    if (!session) return out;
    auto& p = *session;
    std::lock_guard lock(p.feedbackMutex);
    if (p.feedbackPending) {
        out = p.feedback;
        p.feedbackPending = false;
    } else if (p.rumbling && Clock::now() >= p.rumbleUntil) {
        // The report carries a duration; stop when it runs out (v1 cadence).
        out.rumble = true;
        out.left = out.right = 0;
        p.rumbling = false;
    }
    return out;
}

XboxStats XboxWebSource::stats() const {
    XboxStats s;
    std::shared_ptr<Impl> session;
    {
        std::lock_guard lock(mutex_);
        s = stats_;
        s.mailboxOverwritten = skipped_;
        session = p_.load();
    }
    if (!session) return s;
    auto& p = *session;
    s.units = p.units.load();
    s.decoded = p.decoded.load();
    s.ingressEvicted = p.ingressEvicted.load(std::memory_order_relaxed);
    s.waitingKeyframeDropped = p.waitingKeyframeDropped.load(std::memory_order_relaxed);
    s.interopSkipped = p.interopSkipped.load(std::memory_order_relaxed);
    s.dropped = s.ingressEvicted + s.waitingKeyframeDropped + s.mailboxOverwritten + s.interopSkipped;
    s.decodeQueueDepth = p.queueDepth.load(std::memory_order_relaxed);
    s.decodeQueueHighWater = p.queueHighWater.load(std::memory_order_relaxed);
    s.decodeErrors = p.errors.load();
    s.hardwareDecode = p.hardwareDecodeStatus.load(std::memory_order_relaxed);
    s.softwareDecodeActive = p.softwareDecodeActive.load(std::memory_order_relaxed);
    s.transportEngine = 2;
    s.keyframeRequests = p.keyframeRequests.load();
    // Chromium owns NACK/reorder inside its receiver; those counters are not
    // exposed through the encoded transform. Zero, never fabricated.
    std::lock_guard lock(p.statsMutex);
    s.decodeMs = p.decodeMs;
    s.decodeQueueMs = p.decodeQueueMs;
    const auto now = Clock::now();
    const double seconds = std::chrono::duration<double>(now - p.rateStart).count();
    if (seconds >= 1.0 && s.units >= p.rateUnits && s.decoded >= p.rateDecoded) {
        const uint64_t bytes = p.videoBytes.load();
        if (bytes >= p.rateBytes) {
            p.receivedFps = double(s.units - p.rateUnits) / seconds;
            p.decodedFps = double(s.decoded - p.rateDecoded) / seconds;
            p.videoMbps = double(bytes - p.rateBytes) * 8.0 / seconds / 1e6;
            p.rateUnits = s.units;
            p.rateDecoded = s.decoded;
            p.rateBytes = bytes;
            p.rateStart = now;
        }
    }
    s.receivedFps = p.receivedFps;
    s.decodedFps = p.decodedFps;
    s.videoMbps = p.videoMbps;
    return s;
}

uint64_t XboxWebSource::unitsReceived() const {
    const auto session = p_.load();
    return session ? session->units.load() : 0;
}

bool XboxWebSource::inputReady() const {
    const auto session = p_.load();
    return session && session->streaming && !session->ended && session->desc.gamepad && !cancel_;
}

uint64_t XboxWebSource::skipped() const {
    std::lock_guard lock(mutex_);
    return skipped_;
}

void XboxWebSource::close() noexcept {
    cancel_ = true;
    if (owner_.joinable()) owner_.join();
    if (const auto session = p_.load()) {
        auto& p = *session;
        {
            std::lock_guard lock(p.inputMutex);
            if (p.streaming.exchange(false) && p.padSent)
                p.web.sendGamepad(xbox::gamepadStateJson(remoteplay::ControllerState{}).dump());   // release everything
        }
        {
            std::lock_guard lock(p.queueMutex);
            p.stopDecode = true;
        }
        p.queueCv.notify_all();
        p.stateCv.notify_all();
        {
            std::lock_guard lock(p.signalTaskMutex);
            p.stopSignal = true;
        }
        p.signalTaskCv.notify_all();
        if (p.decodeThread.joinable()) p.decodeThread.join();
        if (p.keepaliveThread.joinable()) p.keepaliveThread.join();
        if (p.signalThread.joinable()) p.signalThread.join();
        p.web.stop();
        p.hardwareDecodeStatus.store(false, std::memory_order_relaxed);
        if (p.decoderOpen) { p.decoder.close(); p.decoderOpen = false; }
        // End the console session. Capture-side controlOnly waits for this
        // bounded DELETE before handing the console's one slot to full streaming.
        if (p.api && !p.sessionId.empty()) {
            const auto endSession = [host = p.host, token = p.gsToken, id = std::exchange(p.sessionId, {})] {
                try {
                    xbox::StreamApi(xbox::makeWinHttpTransport(), host, token).stop(id);
                    log::info("xbox-web", "session " + id + " stopped");
                } catch (const std::exception& e) {
                    log::warn("xbox-web", std::string("session stop: ") + e.what());
                }
            };
            if (p.desc.controlOnly) endSession();
            else std::thread(endSession).detach();
        }
    }
    audio_.stop();
    std::lock_guard lock(mutex_);
    latest_.reset();
    view_.reset();
    info_ = {};
    started_ = false;
    if (stats_.state == XboxStats::State::Streaming || stats_.state == XboxStats::State::Connecting || stats_.state == XboxStats::State::Starting)
        stats_.state = XboxStats::State::Idle;
}

} // namespace veyra::source
