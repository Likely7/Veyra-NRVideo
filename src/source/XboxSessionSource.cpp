// SPDX-License-Identifier: GPL-3.0-only
// Session flow after Greenlight's streammanager.ts / stream page (unknownskl/greenlight, MIT).
#include "veyra/source/XboxSessionSource.h"
#include "veyra/xbox/ArrivalGapTracker.h"
#include "veyra/xbox/DisconnectPolicy.h"
#include "veyra/xbox/ErrorDiagnostics.h"
#include "veyra/xbox/VideoDecodeRecovery.h"

#include <windows.h>
#include <mmreg.h>

#include <opus/opus.h>
#include <variant>
#include "veyra/remoteplay/MappedController.h"

extern "C" {
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
}

#include <algorithm>
#include <chrono>
#include <format>
#include <vector>

#include "veyra/Log.h"
#include "veyra/pipeline/ColorMetadata.h"
#include "veyra/sink/AudioFormat.h"
#include "veyra/source/CaptureCompressedDecoder.h"
#include "veyra/xbox/Account.h"
#include "veyra/xbox/StreamApi.h"
#include "veyra/xbox/WebRtcSession.h"

namespace veyra::source {
namespace {

using Clock = std::chrono::steady_clock;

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

// Console streams are 8-bit H.264 SDR: BT.709 limited range, shown with the same code values as a capture card.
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

// True when the access unit carries an IDR slice or a sequence parameter set (a point to start decoding).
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

class ApiSignaling final : public xbox::Signaling {
public:
    ApiSignaling(xbox::StreamApi& api, std::string session) : api_(api), session_(std::move(session)) {}
    std::string exchangeSdp(const std::string& offer) override { return api_.exchangeSdp(session_, offer); }
    std::vector<xbox::IceCandidate> exchangeIce(const std::vector<xbox::IceCandidate>& local) override { return api_.exchangeIce(session_, local); }
private:
    xbox::StreamApi& api_;
    std::string session_;
};

void logVideoReceive(const XboxStats& stats, const char* sample) {
    const auto& rtp = stats.videoRtp;
    log::info("xbox-video", std::format(
        "sample={} rtp_received={} rtp_pending_missing={} rtp_expired_missing={} rtp_recovered_reorder={} "
        "rtp_duplicate={} rtp_outside_window={} rtp_sequence_resets={} au_received={} au_queue_evicted={} "
        "au_waiting_keyframe={} pictures_decoded={} pictures_mailbox_overwritten={} pictures_interop_skipped={} decode_errors={} "
        "keyframe_requests={} decode_queue={}/{} au_to_decode_ms={:.3f}",
        sample, rtp.received, rtp.pendingMissing, rtp.expiredMissing, rtp.recoveredReorder, rtp.duplicate,
        rtp.outsideWindow, rtp.sequenceResets, stats.units, stats.ingressEvicted, stats.waitingKeyframeDropped,
        stats.decoded, stats.mailboxOverwritten, stats.interopSkipped, stats.decodeErrors, stats.keyframeRequests, stats.decodeQueueDepth,
        stats.decodeQueueHighWater, stats.decodeQueueMs));
}

} // namespace

struct XboxSessionSource::Impl {
    XboxConnectDesc desc;
    std::shared_ptr<xbox::HttpsTransport> http;
    std::unique_ptr<xbox::StreamApi> api;
    std::string host, gsToken;
    std::string sessionId;
    xbox::WebRtcSession rtc;
    std::atomic<bool> streaming{false}, ended{false};
    std::wstring endReason;
    std::string disconnectReason;
    std::mutex endMutex;

    // Video: the WebRTC thread queues access units; the decode thread drains them.
    struct Unit { std::vector<uint8_t> data; uint32_t rtp; int64_t arrival; bool inputLoss=false; };
    std::mutex queueMutex;
    std::condition_variable queueCv;
    std::deque<Unit> queue;
    bool stopDecode = false;
    std::thread decodeThread, keepaliveThread, inputThread;
    CaptureCompressedDecoder decoder;
    bool decoderOpen = false;
    std::atomic<bool> hardwareDecodeStatus{false}; // stats never inspect the worker-owned decoder
    std::atomic<bool> softwareDecodeActive{false};
    AVFrame* dummyTarget = nullptr;
    unsigned width = 1920, height = 1080;
    int keepaliveSeconds = 30;
    Clock::time_point lastKeyframeRequest{};

    struct Meta { int64_t pts,arrival; uint32_t rtp=0; int64_t submitted=0,decoded=0; };
    std::deque<Meta> presented;
    std::mutex presentedMutex;

    // Audio
    OpusDecoder* opus = nullptr;
    std::vector<float> pcm;
    uint64_t audioSamples = 0;
    // Opus RTP clock (48 kHz, RFC 7587) since the first packet, unwrapped.
    int64_t audioRtpTicks = 0;
    uint32_t lastAudioRtp = 0;
    bool haveAudioRtp = false;
    bool audioDiscontinuity = true;
    bool audioReady = false;

    // Input and feedback
    std::mutex inputMutex;
    using Native = std::variant<xbox::MouseFrame, xbox::KeyboardFrame>;
    std::deque<Native> nativeEdges;
    std::array<bool, 256> sentKeys{};
    bool native = false;
    uint8_t sentMouseButtons = 0;
    std::deque<remoteplay::ControllerState> padEdges;
    remoteplay::ControllerState physical;
    Clock::time_point physicalAt{};
    std::weak_ptr<remoteplay::MappedController> mapped;
    xbox::GamepadFrame lastPad;
    Clock::time_point lastPadSent{};
    bool padSent = false;
    std::mutex feedbackMutex;
    remoteplay::ControllerFeedback feedback;
    bool feedbackPending = false;
    Clock::time_point rumbleUntil{};
    bool rumbling = false;

    std::atomic<uint64_t> units{0}, decoded{0}, ingressEvicted{0}, waitingKeyframeDropped{0}, errors{0};
    std::atomic<uint64_t> interopSkipped{0};
    std::atomic<unsigned> queueDepth{0}, queueHighWater{0};
    std::atomic<uint64_t> audioDiscarded{0};
    xbox::ArrivalGapTracker arrivalGaps;        // video access unit spacing for the minute line
    std::mutex statsMutex;
    double decodeMs = 0, decodeQueueMs = 0;
    mutable Clock::time_point rateStart = Clock::now();
    mutable uint64_t rateUnits = 0, rateDecoded = 0, rateBytes = 0;
    mutable double receivedFps = 0, decodedFps = 0, videoMbps = 0;

    void releaseNative() {
        nativeEdges.clear();
        if (sentMouseButtons) nativeEdges.emplace_back(xbox::MouseFrame{});
        for (size_t i = 1; i < sentKeys.size(); ++i)
            if (sentKeys[i]) nativeEdges.emplace_back(xbox::KeyboardFrame{uint8_t(i), false});
    }

    ~Impl() {
        if (dummyTarget) av_frame_free(&dummyTarget);
        if (opus) opus_decoder_destroy(opus);
    }
};

XboxSessionSource::XboxSessionSource() : p_(std::make_shared<Impl>()) {
    frameEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
}

XboxSessionSource::~XboxSessionSource() {
    close();
    if (frameEvent_) { CloseHandle(frameEvent_); frameEvent_ = nullptr; }
}

void XboxSessionSource::setState(XboxStats::State state, std::wstring message) {
    std::lock_guard lock(mutex_);
    stats_.state = state;
    stats_.message = std::move(message);
}

bool XboxSessionSource::connect(XboxConnectDesc desc) {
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

void XboxSessionSource::start(XboxConnectDesc desc) {
    close();
    auto next = std::make_shared<Impl>();
    {
        std::lock_guard lock(mutex_);
        latest_.reset();
        view_.reset();
        sequence_ = skipped_ = 0;
        openFlagPending_ = true;
        stats_ = {};
        stats_.state = XboxStats::State::Starting;
        stats_.controlOnly = desc.controlOnly;
        info_ = {};
        next = p_.exchange(std::move(next));
    }
    next.reset();   // Retire the old decoder after releasing the snapshot lock.
    cancel_ = false;
    owner_ = std::jthread([this, request = std::move(desc)]() mutable { run(std::move(request)); });
}

void XboxSessionSource::run(XboxConnectDesc desc) {
    const auto session = p_.load();
    auto& p = *session;
    p.desc = std::move(desc);
    if (p.desc.controlOnly) {
        p.rtc.preferVideoSize(1280, 720);
    } else if (p.desc.resolution != xbox::StreamResolution::Auto) {
        const auto [width, height] = xbox::streamExtent(p.desc.resolution);
        p.rtc.preferVideoSize(width, height, true);
        log::info("xbox", std::format("requested stream resolution {}x{}", width, height));
    }
    const auto fail = [&](std::wstring message) {
        log::error("xbox", "connect failed");
        std::lock_guard lock(mutex_);
        stats_.state = XboxStats::State::Failed;
        stats_.message = std::move(message);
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
        log::info("xbox", "streaming region " + access.regionName + " host " + access.host);

        setState(XboxStats::State::Starting, L"正在唤醒主机并准备串流…");
        if (p.desc.controlOnly) p.desc.profile.tier = xbox::QualityTier::P720;
        p.sessionId = p.desc.controlOnly
            ? p.api->play(p.desc.serverId, p.desc.locale, true, p.desc.resolution)
            : p.api->play(p.desc.serverId, p.desc.locale, p.desc.profile, p.desc.resolution);
        {
            std::lock_guard lock(mutex_);
            stats_.qualityTier = int(p.desc.profile.tier);
            stats_.transportEngine = 1;
        }
        p.softwareDecodeActive.store(p.desc.softwareDecode);
        log::info("xbox", std::format("profile tier={} bitrateKbps={} stun={} fullTeredo={} softwareDecode={} d3d11Decode={}",
            int(p.desc.profile.tier), p.desc.profile.videoBitrateKbps, p.desc.profile.useStun,
            p.desc.profile.fullTeredo, p.desc.softwareDecode,
            p.desc.d3d11Decode || p.desc.profile.decodeBackend == xbox::DecodeBackend::D3D11VA));
        log::info("xbox", "session " + p.sessionId);
        bool connectSent = false;
        const auto deadline = Clock::now() + std::chrono::seconds(120);
        for (;;) {
            if (cancelled()) { fail(L"已取消。"); return; }
            if (Clock::now() > deadline) { fail(L"主机长时间没有准备好串流。请确认主机开着并且网络正常。"); return; }
            const xbox::SessionState state = p.api->state(p.sessionId);
            log::info("xbox", "session state " + state.state);
            if (state.state == "Provisioned") break;
            if (state.state == "Failed") {
                log::error("xbox", "session failed code=" + (state.errorCode.empty() ? std::string("?") : state.errorCode) +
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
        xbox::WebRtcCallbacks callbacks;
        if (p.desc.controlOnly) {
            callbacks.videoKeepalive = [&p](uint32_t rtp, int64_t arrival) {
                p.units.fetch_add(1, std::memory_order_relaxed);
                p.rtc.videoPresented(rtp, arrival, arrival, arrival, arrival);
            };
        } else {
            callbacks.video = [&p](std::vector<uint8_t>&& unit, uint32_t rtp, int64_t arrival) {
                p.units.fetch_add(1, std::memory_order_relaxed);
                p.arrivalGaps.observe(Clock::now());
                std::lock_guard lock(p.queueMutex);
                // Latency first: keep only a short backlog; a decoder that falls behind drops the oldest.
                const auto lost = xbox::trimVideoInputs(p.queue, 8);
                if (lost) p.ingressEvicted.fetch_add(lost, std::memory_order_relaxed);
                p.queue.push_back({std::move(unit), rtp, arrival, lost > 0 && p.queue.empty()});
                const unsigned depth = unsigned(p.queue.size());
                p.queueDepth.store(depth, std::memory_order_relaxed);
                if (depth > p.queueHighWater.load(std::memory_order_relaxed)) p.queueHighWater.store(depth, std::memory_order_relaxed);
                p.queueCv.notify_one();
            };
        }
        callbacks.audio = [this, &p](const uint8_t* data, size_t size, uint32_t rtp) {
            auto& q = p;
            if (q.desc.controlOnly) { q.audioDiscarded.fetch_add(1, std::memory_order_relaxed); return; }
            if (!q.audioReady || !q.opus) return;
            // Lost packets never reach this callback: time comes from RTP, not from
            // counting decoded samples, so a loss leaves a gap instead of pulling audio ahead.
            if (q.haveAudioRtp) {
                const auto advance = int32_t(rtp - q.lastAudioRtp);
                if (advance <= 0) return; // late or repeated Opus packet
                q.audioRtpTicks += advance;
            }
            q.lastAudioRtp = rtp;
            q.haveAudioRtp = true;
            const int frames = opus_decode_float(q.opus, data, opus_int32(size), q.pcm.data(), 5760, 0);
            if (frames <= 0) { q.audioDiscontinuity = true; return; }
            const double ptsMs = double(q.audioRtpTicks) / 48.0;
            const bool accepted = audio_.push(q.pcm.data(), size_t(frames) * 2 * sizeof(float), ptsMs, q.audioDiscontinuity);
            if (!q.audioSamples) log::info("xbox-audio", std::format("first Opus block samples={} accepted={}", frames, accepted));
            q.audioDiscontinuity = false;
            q.audioSamples += uint64_t(frames);
        };
        callbacks.vibration = [&p](const xbox::Vibration& v) {
            if (v.gamepad != 0) return;
            auto& q = p;
            std::lock_guard lock(q.feedbackMutex);
            q.feedback.rumble = true;
            q.feedback.left = uint8_t(std::min(100, int(v.leftMotor)) * 255 / 100);
            q.feedback.right = uint8_t(std::min(100, int(v.rightMotor)) * 255 / 100);
            q.feedbackPending = true;
            q.rumbling = q.feedback.left || q.feedback.right;
            q.rumbleUntil = Clock::now() + std::chrono::milliseconds(v.durationMs ? v.durationMs : 1000);
        };
        callbacks.serverVideoSize = [this](uint32_t w, uint32_t h) {
            std::lock_guard lock(mutex_);
            stats_.width = w;
            stats_.height = h;
        };
        callbacks.ended = [&p](const std::string& reason) {
            auto& q = p;
            std::lock_guard lock(q.endMutex);
            if (q.ended.load()) return; // preserve the server's first, specific reason
            q.disconnectReason = reason;
            q.endReason = reason == "connection lost" ? L"与主机的连接中断了。"
                : L"Xbox 服务结束了串流（" + widen(reason) + L"）。";
            log::warn("xbox-disconnect", std::format("reason={} reconnectable={}", reason, xbox::reconnectableDisconnect(reason)));
            q.ended = true;
        };
        p.rtc.setCallbacks(std::move(callbacks));

        // Controller-only sessions keep the WebRTC receive tracks but create
        // no Opus decoder, video decode thread, or audio playback session.
        int opusError = 0;
        if (!p.desc.controlOnly) p.opus = opus_decoder_create(48000, 2, &opusError);
        if (!p.desc.controlOnly && p.opus && opusError == OPUS_OK) {
            p.pcm.assign(5760 * 2, 0.f);
            sink::AudioFormat layout;
            layout.channels = 2;
            layout.mask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
            const WAVEFORMATEXTENSIBLE wave = sink::floatWave(layout);
            p.audioReady = audio_.configure(wave.Format, sizeof(wave)) && audio_.start();
            if (!p.audioReady) log::warn("xbox-audio", "the audio output could not be started; the stream continues without sound");
            else log::info("xbox-audio", "Opus stereo 48000 Hz: output worker started");
        } else if (!p.desc.controlOnly) {
            log::error("xbox-audio", std::format("Opus decoder creation failed code={}", opusError));
        }

        ApiSignaling signaling(*p.api, p.sessionId);
        std::string error;
        if (!p.rtc.start(signaling, &error, std::chrono::seconds(20), p.desc.profile)) {
            // SDP/service failures happen before an ICE/UDP connection is attempted.
            // Keep the actual stage instead of diagnosing every failure as a firewall.
            fail(xbox::isIceOrTimeoutError(error)
                ? xbox::describeIceOrConnectionFailure(error, 1)
                : L"Xbox 连接失败：" + widen(error));
            return;
        }
        if (!p.rtc.waitReady(std::chrono::seconds(10))) { fail(xbox::describeHandshakeTimeout(1)); return; }

        // The service's advisory pulse; keep the historical 30 s unless it asks for faster.
        try {
            const int pulse = p.api->keepAlivePulseInSeconds(p.sessionId);
            if (pulse > 0) p.keepaliveSeconds = std::min(30, std::max(1, pulse / 2));
        } catch (const std::exception& e) {
            log::warn("xbox", std::string("configuration: ") + e.what());
        }
        if (!p.desc.controlOnly) {
            if (p.desc.resolution != xbox::StreamResolution::Auto) {
                const auto [vw, vh] = xbox::streamExtent(p.desc.resolution);
                p.width = vw;
                p.height = vh;
            } else {
                int vw = 1920, vh = 1080;
                xbox::viewportForTier(p.desc.profile.tier, &vw, &vh);
                p.width = unsigned(vw);
                p.height = unsigned(vh);
            }
        }
        // Hand token renewal to the keepalive worker so keepalive(id, renew) does not double-refresh.
        p.api->setTokenRefresh({});

        // Decode and keepalive.
        p.stopDecode = false;
        if (!p.desc.controlOnly) p.decodeThread = std::thread([this] { decodeLoop(); });
        p.keepaliveThread = std::thread([this, &p, cancelled, expiresAt = access.expiresAt]() mutable {
            auto& q = p;
            auto next = Clock::now() + std::chrono::seconds(q.keepaliveSeconds);
            auto nextRenewal = Clock::time_point::min();
            const auto nowUnix = [] {
                return std::chrono::duration_cast<std::chrono::seconds>(
                    std::chrono::system_clock::now().time_since_epoch()).count();
            };
            const xbox::StreamApi::RenewToken renew = [&]() -> std::string {
                const auto now = Clock::now();
                if (cancelled() || q.ended.load() || now < nextRenewal) return {};
                nextRenewal = now + std::chrono::minutes(2);
                try {
                    auto renewed = q.desc.account->tryRenewStreamingAccess(q.gsToken, *q.http);
                    if (!renewed) {
                        nextRenewal = now + std::chrono::seconds(30);
                        return {};
                    }
                    expiresAt = renewed->expiresAt;
                    q.gsToken = std::move(renewed->gsToken);
                    log::info("xbox", std::format("streaming lease refreshed; valid for {} s", expiresAt - nowUnix()));
                    return q.gsToken;
                } catch (const std::exception& e) {
                    if (!cancelled()) log::warn("xbox", std::string("streaming lease renewal failed: ") + e.what());
                    return {};
                }
            };
            // One line a minute so a long session leaves a record of what the console delivered.
            // Own counters: the UI's one-second window in stats() is left alone.
            auto healthAt = Clock::now();
            uint64_t healthUnits = q.units.load(), healthDecoded = q.decoded.load(), healthDropped = q.ingressEvicted.load(),
                     healthErrors = q.errors.load();
            xbox::WebRtcStats healthRtc = q.rtc.stats();
            while (!cancelled() && !q.ended.load()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
                if (cancelled() || q.ended.load()) break;
                if (const auto now = Clock::now(); now - healthAt >= std::chrono::seconds(60)) {
                    const double seconds = std::chrono::duration<double>(now - healthAt).count();
                    const uint64_t units = q.units.load(), decoded = q.decoded.load(), dropped = q.ingressEvicted.load(),
                                   errors = q.errors.load();
                    const xbox::WebRtcStats rtc = q.rtc.stats();
                    double decodeMs = 0;
                    { std::lock_guard lock(q.statsMutex); decodeMs = q.decodeMs; }
                    uint32_t width = 0, height = 0;
                    { std::lock_guard lock(mutex_); width = stats_.width; height = stats_.height; }
                    const xbox::ArrivalGapTracker::Window gaps = q.arrivalGaps.takeWindow();
                    log::info("xbox-stats", std::format(
                        "received={:.1f}fps decoded={:.1f}fps video={:.1f}Mbps dropped={} decodeErrors={} keyframeRequests={} "
                        "rttMs={:.1f} decodeMs={:.2f} size={}x{} hardware={} maxGapMs={:.1f} lateUnits={}",
                        double(units - healthUnits) / seconds, double(decoded - healthDecoded) / seconds,
                        double(rtc.videoBytes - healthRtc.videoBytes) * 8.0 / seconds / 1e6, dropped - healthDropped,
                        errors - healthErrors, rtc.keyframeRequests - healthRtc.keyframeRequests, rtc.rttMs, decodeMs,
                        width, height, q.hardwareDecodeStatus.load(std::memory_order_relaxed), gaps.maxGapMs, gaps.lateUnits));
                    healthAt = now; healthUnits = units; healthDecoded = decoded; healthDropped = dropped;
                    healthErrors = errors; healthRtc = rtc;
                }
                if (Clock::now() < next) continue;
                next = Clock::now() + std::chrono::seconds(q.keepaliveSeconds);
                try {
                    if (expiresAt > 0 && nowUnix() >= expiresAt - 300) {
                        if (auto token = renew(); !token.empty()) q.api->setToken(std::move(token));
                    }
                    q.api->keepalive(q.sessionId, renew);
                } catch (const xbox::ServiceError& e) {
                    log::warn("xbox", std::format("keepalive HTTP {}", e.status));
                    if (e.status == 404) {
                        std::lock_guard lock(q.endMutex);
                        if(!q.ended.load()){
                            q.endReason = L"串流会话已在服务器端结束。";
                            q.disconnectReason = "session expired"; q.ended = true;
                        }
                    }
                } catch (const std::exception& e) {
                    log::warn("xbox", std::string("keepalive: ") + e.what());
                }
            }
        });
        {
            std::lock_guard lock(p.inputMutex);
            p.streaming = true;
        }
        if (p.desc.gamepad) p.inputThread = std::thread([this] { sendInput(); });
        if (p.desc.controlOnly) log::info("xbox-control", "ready; keepalive media discarded; decode and audio workers disabled");
        {
            std::lock_guard lock(mutex_);
            // A decoder startup failure can race this session-ready update.
            // Preserve the failure and its reason instead of reviving it.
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
        if (!p.ended.load()) log::info("xbox", "streaming");
        auto nextVideoStats = Clock::now() + std::chrono::seconds(5);
        while (!cancelled() && !p.ended.load()) {
            const auto now = Clock::now();
            if (now >= nextVideoStats) {
                logVideoReceive(stats(), "interval");
                nextVideoStats = now + std::chrono::seconds(5);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        logVideoReceive(stats(), "end");
        if (p.ended.load()) {
            std::wstring reason;
            std::string code;
            { std::lock_guard lock(p.endMutex); reason = p.endReason; code = p.disconnectReason; }
            { std::lock_guard lock(mutex_);
              // Decode recovery can explicitly fail while the transport is
              // still connected. Do not erase that error with an empty end.
              if (stats_.state != XboxStats::State::Failed) {
                  stats_.state = XboxStats::State::Ended;
                  stats_.message = std::move(reason); stats_.disconnectReason = code;
                  stats_.reconnectable = xbox::reconnectableDisconnect(code);
              } }
        }
    } catch (const xbox::ServiceError& e) {
        log::error("xbox", std::format("service error {} {}", e.status, e.what()));
        std::wstring message = xbox::describeServiceBodyFailure(e.body);
        if (message.empty()) message = xbox::describeXboxError(e.body);
        if (message.empty()) {
            if (e.status == 401 || e.status == 403 || std::string(e.what()) == "sign-in expired") message = L"Xbox 登录已失效，请重新登录。";
            else message = std::format(L"Xbox 服务返回错误（HTTP {}）。", e.status);
        }
        if (!initialized_) fail(std::move(message));
        else setState(XboxStats::State::Failed, std::move(message));
    } catch (const xbox::NetworkError& e) {
        log::error("xbox", std::string("network: ") + e.what());
        std::wstring message = cancel_ ? L"已取消。" : L"连不上 Xbox 服务，请检查网络、Windows 代理或 Clash TUN / 加速器分流设置。（" + widen(e.what()) + L"）";
        if (!initialized_) fail(std::move(message));
        else setState(XboxStats::State::Failed, std::move(message));
        if (p.desc.controlOnly && !cancelled()) {
            std::lock_guard lock(mutex_);
            stats_.reconnectable = true;
            stats_.disconnectReason = "connection lost";
        }
    } catch (const std::exception& e) {
        log::error("xbox", std::string("session failed: ") + e.what());
        if (!initialized_) fail(L"Xbox 串流出错：" + widen(e.what()));
        else setState(XboxStats::State::Failed, L"Xbox 串流出错：" + widen(e.what()));
    }
}

void XboxSessionSource::decodeLoop() {
    const auto session = p_.load();
    auto& p = *session;
    bool seenKeyframe = false, recovering = false, forceSoftware = p.desc.softwareDecode;
    p.softwareDecodeActive.store(forceSoftware);
    bool pendingInteropDrop = false;
    xbox::VideoDecodeRecovery recovery;
    int64_t lastPts = -1;
    uint32_t lastRtp = 0;
    int64_t rtpHigh = 0;
    bool haveRtp = false;
    std::deque<Impl::Meta> metas;
    const auto requestKeyframe = [&] {
        const auto now = Clock::now();
        if (now - p.lastKeyframeRequest < std::chrono::milliseconds(500)) return;
        p.lastKeyframeRequest = now;
        p.rtc.requestKeyframe();
    };
    const auto waitForKeyframe = [&] {
        if (!recovery.keyframeWaitExpired(Clock::now())) {
            requestKeyframe();
            return true;
        }
        logVideoReceive(stats(), "keyframe-timeout");
        setState(XboxStats::State::Failed, L"Xbox 串流持续未收到可用关键帧。请重新连接并保留日志。");
        p.ended = true;
        return false;
    };
    log::info("xbox", "decode thread started");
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
            // A missing compressed AU invalidates H.264's reference chain.
            // An IDR request alone does not repair an already broken decode
            // context. The field log shows sustained errors after FG rebuilds.
            if (p.decoderOpen) p.decoder.recoverAtKeyframe();
            seenKeyframe = false;
            recovering = true;
            metas.clear();
            requestKeyframe();
            log::warn("xbox-decode-recovery", "input queue lost access units; history reset, waiting for keyframe");
        }
        if (!seenKeyframe && !startsDecoding(unit.data)) {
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
                log::error("xbox", "no usable H.264 decoder");
                setState(XboxStats::State::Failed, L"没有可用的 H.264 解码器。");
                p.ended = true;
                break;
            }
            p.decoderOpen = true;
            p.hardwareDecodeStatus.store(p.decoder.hardwareActive(), std::memory_order_relaxed);
            p.softwareDecodeActive.store(!p.decoder.hardwareActive(), std::memory_order_relaxed);
            if (!p.dummyTarget) p.dummyTarget = allocNv12(16, 16);
            log::info("xbox", std::string("decoder ") + p.decoder.backendName());
        }
        // 90 kHz RTP timestamps, unwrapped, to 100 ns ticks.
        if (haveRtp && unit.rtp < lastRtp && lastRtp - unit.rtp > 0x80000000u) rtpHigh += int64_t(1) << 32;
        lastRtp = unit.rtp;
        haveRtp = true;
        int64_t pts = (rtpHigh + int64_t(unit.rtp)) * 1000 / 9;
        if (pts <= lastPts) pts = lastPts + 166667;
        lastPts = pts;
        const auto submitted = host100ns();
        metas.push_back({pts,unit.arrival,unit.rtp,submitted,0});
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
                // Decoder references advanced with this valid picture. Display
                // pressure does not put the compressed stream back into IDR wait.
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
                log::warn("xbox-decode-recovery", std::format("action={} backend={} errors={} detail={}",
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
            log::info("xbox",std::format("decoded stream extent {}x{} replaces estimate {}x{} backend={}",
                frame->width,frame->height,p.width,p.height,p.decoder.backendName()));
            p.width = unsigned(frame->width);
            p.height = unsigned(frame->height);
        }

        Impl::Meta frameMeta{pts,unit.arrival,unit.rtp,submitted,0};
        int64_t arrival = unit.arrival;
        const int64_t framePts = frame->pts != AV_NOPTS_VALUE ? frame->pts : pts;
        bool haveFrameMeta = false;
        for (const auto& meta : metas) if (meta.pts == framePts) {
            frameMeta=meta;arrival=meta.arrival;haveFrameMeta=true;break;
        }
        frameMeta.pts=framePts;frameMeta.decoded=host100ns();

        pipeline::FramePacket packet{};
        packet.sourceKind = pipeline::SourceKind::Xbox;
        packet.pts = pipeline::Rational{framePts, 10000000};
        packet.duration = pipeline::Rational{166667, 10000000};
        packet.arrivalHost100ns = arrival;
        packet.decodedHost100ns = host100ns();
        if (recovering) {
            packet.flags |= static_cast<pipeline::FrameFlags>(pipeline::FrameFlagBits::Discontinuity);
            log::info("xbox-decode-recovery", std::format("picture restored backend={} pts100ns={} errors={}",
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
    log::info("xbox", "decode thread stopped");
}

void XboxSessionSource::publish(std::shared_ptr<AVFrame> frame, const pipeline::FramePacket& packet, const SourceInfo& info) {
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

SourceReadStatus XboxSessionSource::read(pipeline::FramePacket& packet, const AVFrame** frame) {
    if (frame) *frame = nullptr;
    std::lock_guard lock(mutex_);
    if (stats_.state == XboxStats::State::Failed || stats_.state == XboxStats::State::Ended) return SourceReadStatus::Error;
    if (stats_.state != XboxStats::State::Streaming || !latest_) {
        return stats_.state == XboxStats::State::Idle ? SourceReadStatus::Error : SourceReadStatus::Waiting;
    }
    packet = latest_->packet;
    info_ = latest_->info;
    view_ = std::move(latest_->frame);
    latest_.reset();
    if (frameEvent_) ResetEvent(frameEvent_);
    if (frame) *frame = view_.get();
    return SourceReadStatus::Frame;
}

void XboxSessionSource::videoPresented(double ptsMs, int64_t host, bool sourceFrame) {
    std::optional<int64_t> arrival;
    if (const auto session = p_.load()) {
        std::lock_guard lock(session->presentedMutex);
        const int64_t pts100 = int64_t(ptsMs * 10000.0);
        for (const auto& meta : session->presented) if (std::llabs(meta.pts - pts100) < 5) {
            arrival=meta.arrival;
            // A generated midpoint can coincide with a decoded-but-dropped
            // source PTS. Never acknowledge it as that original console frame.
            if(sourceFrame)session->rtc.videoPresented(meta.rtp,meta.arrival,meta.submitted,meta.decoded,host);
            break;
        }
    }
    audio_.videoPresented(ptsMs, host, arrival);
}

void XboxSessionSource::controller(const remoteplay::ControllerState& state) {
    const auto session = p_.load();
    auto& p = *session;
    std::lock_guard lock(p.inputMutex);
    if (!p.streaming.load() || !p.desc.gamepad) return;
    p.physicalAt = Clock::now();
    if (!state.inputActive) { p.physical = {}; p.padEdges.clear(); return; }
    const auto& previous = p.padEdges.empty() ? p.physical : p.padEdges.back();
    if (xbox::gamepadFromController(previous) == xbox::gamepadFromController(state)) return;
    if (p.padEdges.size() >= 16) { p.padEdges.clear(); p.padEdges.push_back({}); }
    p.padEdges.push_back(state);
}
void XboxSessionSource::setMappedController(std::weak_ptr<remoteplay::MappedController> mapped, bool native) {
    const auto p = p_.load();
    std::lock_guard lock(p->inputMutex);
    if (p->native) p->releaseNative();
    p->native = native;
    p->mapped = std::move(mapped);
}
void XboxSessionSource::resyncGamepad() {
    const auto session = p_.load();
    if (!session) return;
    auto& p = *session;
    if (!p.streaming.load() || p.ended.load() || cancel_.load()) return;
    if (p.rtc.resyncGamepad()) {
        std::lock_guard lock(p.inputMutex);
        p.padSent = false;
    }
}
void XboxSessionSource::nativeKey(xbox::KeyboardFrame frame) {
    const auto p = p_.load();
    std::lock_guard lock(p->inputMutex);
    if (!p->native || !p->streaming) return;
    if (p->nativeEdges.size() >= 320) p->releaseNative();
    p->nativeEdges.emplace_back(frame);
}
void XboxSessionSource::nativeMouse(xbox::MouseFrame frame) {
    const auto p = p_.load();
    std::lock_guard lock(p->inputMutex);
    if (!p->native || !p->streaming) return;
    if (!p->nativeEdges.empty()) {
        auto* last = std::get_if<xbox::MouseFrame>(&p->nativeEdges.back());
        if (last && last->buttons == frame.buttons && last->relative == frame.relative) {
            last->x += frame.x;
            last->y += frame.y;
            last->wheelX += frame.wheelX;
            last->wheelY += frame.wheelY;
            return;
        }
    }
    if (p->nativeEdges.size() >= 320) p->releaseNative();
    p->nativeEdges.emplace_back(frame);
}

void XboxSessionSource::sendInput() {
    auto& p = *p_.load();
    const auto timer = std::unique_ptr<void, decltype(&CloseHandle)>(
        CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS), &CloseHandle);
    auto due = Clock::now();
    const auto sendNative = [&p](const Impl::Native& event) {
        if (const auto* mouse = std::get_if<xbox::MouseFrame>(&event)) p.rtc.sendMouse(*mouse);
        else p.rtc.sendKeyboard(std::get<xbox::KeyboardFrame>(event));
    };
    while (!cancel_ && !p.ended) {
        p.rtc.tickControl();
        const auto now = Clock::now();
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(now.time_since_epoch()).count();
        remoteplay::ControllerState state;
        std::shared_ptr<remoteplay::MappedController> mapped;
        std::array<Impl::Native, 16> nativeEvents;
        size_t nativeCount = 0;
        bool native = false;
        {
            std::lock_guard lock(p.inputMutex);
            if (now - p.physicalAt > std::chrono::milliseconds(100)) { p.physical = {}; p.padEdges.clear(); }
            if (!p.padEdges.empty()) { p.physical = p.padEdges.front(); p.padEdges.pop_front(); }
            state = p.physical;
            mapped = p.mapped.lock();
            if (p.native && (!mapped || !mapped->hasFocus())) {
                p.native = false;
                p.releaseNative();
            }
            native = p.native;
            while (!p.nativeEdges.empty() && nativeCount < nativeEvents.size()) {
                const auto event = p.nativeEdges.front();
                p.nativeEdges.pop_front();
                if (const auto* key = std::get_if<xbox::KeyboardFrame>(&event)) p.sentKeys[key->key] = key->pressed;
                else p.sentMouseButtons = std::get<xbox::MouseFrame>(event).buttons;
                nativeEvents[nativeCount++] = event;
            }
        }
        const auto frame = xbox::gamepadFromController(native ? remoteplay::ControllerState{} :
            mapped ? mapped->sample(us, state) : state);
        if (!p.padSent || frame != p.lastPad || now - p.lastPadSent >= std::chrono::milliseconds(33)) {
            p.rtc.sendGamepad(frame);
            p.lastPad = frame;
            p.lastPadSent = now;
            p.padSent = true;
        }
        for (size_t i = 0; i < nativeCount; ++i) sendNative(nativeEvents[i]);
        const auto end = Clock::now();
        do { due += std::chrono::milliseconds(4); } while (due <= end);
        LARGE_INTEGER delay;
        delay.QuadPart = -std::max<int64_t>(10, std::chrono::duration_cast<std::chrono::nanoseconds>(due - end).count() / 100);
        if (timer && SetWaitableTimer(timer.get(), &delay, 0, nullptr, nullptr, FALSE))
            WaitForSingleObject(timer.get(), 10);
        else std::this_thread::sleep_until(due);
    }
    p.rtc.sendGamepad(xbox::GamepadFrame{});
    std::lock_guard lock(p.inputMutex);
    p.streaming = false;
    p.releaseNative();
    for (const auto& event : p.nativeEdges) sendNative(event);
}

remoteplay::ControllerFeedback XboxSessionSource::takeFeedback() {
    remoteplay::ControllerFeedback out;
    const auto session = p_.load();
    auto& p = *session;
    std::lock_guard lock(p.feedbackMutex);
    if (p.feedbackPending) {
        out = p.feedback;
        p.feedbackPending = false;
    } else if (p.rumbling && Clock::now() >= p.rumbleUntil) {
        // The report carries a duration; stop when it runs out (SDL would otherwise keep going for seconds).
        out.rumble = true;
        out.left = out.right = 0;
        p.rumbling = false;
    }
    return out;
}

XboxStats XboxSessionSource::stats() const {
    XboxStats s;
    std::shared_ptr<Impl> session;
    {
        std::lock_guard lock(mutex_);
        s = stats_;
        s.mailboxOverwritten = skipped_;
        session = p_.load();
    }
    auto& p = *session;
    s.units = p.units.load();
    s.decoded = p.decoded.load();
    s.ingressEvicted = p.ingressEvicted.load(std::memory_order_relaxed);
    s.waitingKeyframeDropped = p.waitingKeyframeDropped.load(std::memory_order_relaxed);
    s.interopSkipped = p.interopSkipped.load(std::memory_order_relaxed);
    s.dropped = s.ingressEvicted + s.waitingKeyframeDropped + s.mailboxOverwritten + s.interopSkipped;
    s.decodeQueueDepth = p.queueDepth.load(std::memory_order_relaxed);
    s.decodeQueueHighWater = p.queueHighWater.load(std::memory_order_relaxed);
    s.audioPacketsDiscarded = p.audioDiscarded.load(std::memory_order_relaxed);
    s.decodeErrors = p.errors.load();
    s.hardwareDecode = p.hardwareDecodeStatus.load(std::memory_order_relaxed);
    s.softwareDecodeActive = p.softwareDecodeActive.load(std::memory_order_relaxed);
    s.transportEngine = 1;
    const xbox::WebRtcStats r = p.rtc.stats();
    s.keyframeRequests = r.keyframeRequests;
    s.nacksSent = r.nacksSent;
    s.packetsRecovered = r.packetsRecovered;
    s.framesDroppedIncomplete = r.framesDroppedIncomplete;
    s.videoRtp = r.videoRtp;
    s.rttMs = r.rttMs;
    std::lock_guard lock(p.statsMutex);
    s.decodeMs = p.decodeMs;
    s.decodeQueueMs = p.decodeQueueMs;
    const auto now = Clock::now();
    const double seconds = std::chrono::duration<double>(now - p.rateStart).count();
    if (seconds >= 1.0 && s.units >= p.rateUnits && s.decoded >= p.rateDecoded && r.videoBytes >= p.rateBytes) {
        p.receivedFps = double(s.units - p.rateUnits) / seconds;
        p.decodedFps = double(s.decoded - p.rateDecoded) / seconds;
        p.videoMbps = double(r.videoBytes - p.rateBytes) * 8.0 / seconds / 1e6;
        p.rateUnits = s.units;
        p.rateDecoded = s.decoded;
        p.rateBytes = r.videoBytes;
        p.rateStart = now;
    }
    s.receivedFps = p.receivedFps;
    s.decodedFps = p.decodedFps;
    s.videoMbps = p.videoMbps;
    return s;
}

uint64_t XboxSessionSource::unitsReceived() const { return p_.load()->units.load(); }
bool XboxSessionSource::inputReady() const {
    const auto p = p_.load();
    return p->streaming && !p->ended && p->desc.gamepad && !cancel_;
}

uint64_t XboxSessionSource::skipped() const {
    std::lock_guard lock(mutex_);
    return skipped_;
}

void XboxSessionSource::close() noexcept {
    cancel_ = true;
    if (owner_.joinable()) owner_.join();
    if (const auto session = p_.load()) {
        auto& p = *session;
        if (p.inputThread.joinable()) p.inputThread.join();
        {
            std::lock_guard lock(p.inputMutex);
            if (p.streaming.exchange(false) && p.padSent) p.rtc.sendGamepad(xbox::GamepadFrame{});   // release everything on the console
        }
        {
            std::lock_guard lock(p.queueMutex);
            p.stopDecode = true;
        }
        p.queueCv.notify_all();
        if (p.decodeThread.joinable()) p.decodeThread.join();
        if (p.keepaliveThread.joinable()) p.keepaliveThread.join();
        p.rtc.close();
        p.hardwareDecodeStatus.store(false, std::memory_order_relaxed);
        if (p.decoderOpen) { p.decoder.close(); p.decoderOpen = false; }
        // Use a fresh transport because the session's own transport is cancelled.
        // The capture-side supervisor waits for this bounded DELETE before
        // handing the host's one session slot to complete Xbox streaming.
        if (p.api && !p.sessionId.empty()) {
            const auto endSession = [host = p.host, token = p.gsToken, id = std::exchange(p.sessionId, {})] {
                try {
                    xbox::StreamApi(xbox::makeWinHttpTransport(), host, token).stop(id);
                    log::info("xbox", "session " + id + " stopped");
                } catch (const std::exception& e) {
                    log::warn("xbox", std::string("session stop: ") + e.what());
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
