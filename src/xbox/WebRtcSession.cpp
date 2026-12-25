// SPDX-License-Identifier: GPL-3.0-only
// Channel set-up, handshake and messages follow Greenlight's player (unknownskl/greenlight
// packages/player/src/client/lib, MIT): channel.ts, control.ts, message.ts, input.ts, sdp.ts.
#include "veyra/xbox/WebRtcSession.h"

#include <windows.h>

#include <rtc/rtc.hpp>

#include <nlohmann/json.hpp>
#include <algorithm>
#include <bitset>
#include <format>
#include <map>
#include <numeric>
#include <random>
#include <sstream>

#include "veyra/Log.h"
#include "veyra/xbox/rx/ReceiverTrack.h"

namespace veyra::xbox {

class VideoReceivingSession final : public rtc::RtcpReceivingSession {
public:
    void incoming(rtc::message_vector& messages, const rtc::message_callback& send) override {
        // The base class's sender SSRC is written here and read by PLI requests from other threads.
        std::lock_guard lock(rtcpMutex_);
        rtc::RtcpReceivingSession::incoming(messages, send);
        // The base handler processed RTCP and validated these RTP headers.
        // This runs on the same ingress lane, before H.264 depacketization.
        const VideoRtpStats* current = nullptr;
        for (const auto& message : messages) {
            const auto* header = reinterpret_cast<const rtc::RtpHeader*>(message->data());
            current = &window_.observe(header->ssrc(), header->seqNumber());
        }
        if (!current) return;
        reordered_.store(current->recoveredReorder, std::memory_order_relaxed);
        duplicates_.store(current->duplicate, std::memory_order_relaxed);
        expired_.store(current->expiredMissing, std::memory_order_relaxed);
        outside_.store(current->outsideWindow, std::memory_order_relaxed);
        resets_.store(current->sequenceResets, std::memory_order_relaxed);
        pending_.store(current->pendingMissing, std::memory_order_relaxed);
        received_.store(current->received, std::memory_order_release);
    }

    bool requestKeyframe(const rtc::message_callback& send) override {
        std::lock_guard lock(rtcpMutex_);
        return rtc::RtcpReceivingSession::requestKeyframe(send);
    }

    VideoRtpStats stats() const {
        return {
            .received = received_.load(std::memory_order_acquire),
            .recoveredReorder = reordered_.load(std::memory_order_relaxed),
            .duplicate = duplicates_.load(std::memory_order_relaxed),
            .expiredMissing = expired_.load(std::memory_order_relaxed),
            .outsideWindow = outside_.load(std::memory_order_relaxed),
            .sequenceResets = resets_.load(std::memory_order_relaxed),
            .pendingMissing = pending_.load(std::memory_order_relaxed),
        };
    }

private:
    std::mutex rtcpMutex_;
    VideoRtpReceiveWindow window_;
    std::atomic<uint64_t> received_{}, reordered_{}, duplicates_{}, expired_{}, outside_{}, resets_{};
    std::atomic<unsigned> pending_{};
};

namespace {

using json = nlohmann::json;
using Clock = std::chrono::steady_clock;

int64_t host100ns() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count() / 100;
}

std::string uuid4() {
    static thread_local std::mt19937_64 rng{std::random_device{}()};
    uint8_t b[16];
    for (int i = 0; i < 16; i += 8) {
        const uint64_t r = rng();
        std::memcpy(b + i, &r, 8);
    }
    b[6] = uint8_t((b[6] & 0x0F) | 0x40);
    b[8] = uint8_t((b[8] & 0x3F) | 0x80);
    static const char* hex = "0123456789abcdef";
    std::string s;
    for (int i = 0; i < 16; ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10) s += '-';
        s += hex[b[i] >> 4];
        s += hex[b[i] & 15];
    }
    return s;
}

std::string message(const std::string& target, const json& content) {
    return json{{"type", "Message"}, {"content", content.dump()}, {"id", uuid4()}, {"target", target}, {"cv", ""}}.dump();
}

void logOnce() {
    static std::once_flag once;
    std::call_once(once, [] {
        // VEYRA_XBOX_RTC_DEBUG=1 logs libdatachannel's ICE/DTLS/SCTP details (for field diagnosis).
        const bool debug = GetEnvironmentVariableA("VEYRA_XBOX_RTC_DEBUG", nullptr, 0) > 0;
        rtc::InitLogger(debug ? rtc::LogLevel::Verbose : rtc::LogLevel::Info, [](rtc::LogLevel level, std::string text) {
            if (level <= rtc::LogLevel::Error) log::warn("xbox-rtc", text);
            else log::info("xbox-rtc", text);
        });
    });
}

// Removes a=candidate / a=end-of-candidates lines: candidates go through the ICE exchange.
std::string withoutCandidates(const std::string& sdp) {
    std::istringstream in(sdp);
    std::string out, line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("a=candidate:", 0) == 0 || line == "a=end-of-candidates") continue;
        out += line;
        out += "\r\n";
    }
    return out;
}

VOID CALLBACK gamepadTimerCallback(PTP_CALLBACK_INSTANCE, PVOID context, PTP_TIMER) {
    static_cast<WebRtcSession*>(context)->tickControl(true);
}

} // namespace

WebRtcSession::WebRtcSession() { logOnce(); }

WebRtcSession::~WebRtcSession() { close(); }

double WebRtcSession::nowMs() const {
    return std::chrono::duration<double, std::milli>(Clock::now() - origin_).count();
}

std::string WebRtcSession::describeCodecs(const std::string& sdp) {
    std::istringstream in(sdp);
    std::string out, line;
    while (std::getline(in, line)) {
        if (line.rfind("a=rtpmap:", 0) == 0 || line.rfind("a=fmtp:", 0) == 0 || line.rfind("m=", 0) == 0) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            out += line + "\n";
        }
    }
    return out;
}

bool WebRtcSession::videoNackAccepted(const std::string& answerSdp, const std::string& videoMid) {
    rtc::Description remote(answerSdp, rtc::Description::Type::Answer);
    for (int i = 0; i < remote.mediaCount(); ++i) {
        auto entry = remote.media(i);
        const auto* media = std::get_if<rtc::Description::Media*>(&entry);
        if (!media || (*media)->type() != "video" || (*media)->mid() != videoMid) continue;

        bool foundH264 = false;
        for (const int pt : (*media)->payloadTypes()) {
            const auto* map = (*media)->rtpMap(pt);
            if (!map || _stricmp(map->format.c_str(), "H264") != 0) continue;
            foundH264 = true;
            if (std::none_of(map->rtcpFbs.begin(), map->rtcpFbs.end(), [](const auto& fb) {
                return _stricmp(fb.c_str(), "nack") == 0;
            })) return false;
        }
        return foundH264;
    }
    return false;
}

bool WebRtcSession::start(Signaling& signaling, std::string* error, std::chrono::milliseconds timeout, const StreamProfile& profile) {
    const auto fail = [&](const std::string& why) {
        if (error) *error = why;
        log::warn("xbox", "webrtc start failed: " + why);
        return false;
    };
    const bool repair = profile.lossRecovery == LossRecovery::Repair && !callbacks_.videoKeepalive;
    log::info("xbox", repair ? "video receiver: repair" :
        callbacks_.videoKeepalive ? "video receiver: legacy (control-only)" : "video receiver: legacy");
    rtc::Configuration config;
    config.disableAutoNegotiation = true;
    config.maxMessageSize = 256 * 1024;
    if (!bindAddress_.empty()) config.bindAddress = bindAddress_;
    if (!customVideoSize_) {
        int vw = 1920, vh = 1080;
        viewportForTier(profile.tier, &vw, &vh);
        videoWidth_ = unsigned(vw);
        videoHeight_ = unsigned(vh);
    }
    // ICE servers: the reference clients' public STUN list plus any user TURN. Without them
    // libjuice gathers host candidates only, which fails across some NATs.
    if (profile.useStun)
        for (const auto& s : defaultStunServers()) config.iceServers.emplace_back(s.url);
    for (const auto& s : profile.iceServers) {
        std::string host; uint16_t port = 3478; bool turn = false;
        if (!parseIceServerUrl(s.url, &host, &port, &turn)) {
            log::warn("xbox", "ignoring invalid ICE server URL: " + s.url);
            continue;
        }
        if (turn) config.iceServers.emplace_back(host, port, s.username, s.credential);
        else config.iceServers.emplace_back(host, port);
    }
    auto connection = std::make_shared<rtc::PeerConnection>(config);
    {
        std::lock_guard lock(gate_->mutex);
        pc_ = std::move(connection);
        gamepadAddPending_ = false;
        if (!gamepadTimer_) gamepadTimer_ = CreateThreadpoolTimer(&gamepadTimerCallback, this, nullptr);
    }

    pc_->onStateChange([this, gate=gate_](rtc::PeerConnection::State state) {
        std::lock_guard callbackLock(gate->mutex);if(!gate->open)return;
        log::info("xbox", std::string("peer connection state ") + std::to_string(int(state)));
        if (state == rtc::PeerConnection::State::Connected) connected_ = true;
        if (state == rtc::PeerConnection::State::Failed || state == rtc::PeerConnection::State::Closed ||
            state == rtc::PeerConnection::State::Disconnected) {
            const bool wasConnected = connected_.exchange(false);
            failed_ = true;
            if (wasConnected && !closed_ && callbacks_.ended) callbacks_.ended("connection lost");
        }
        changed_.notify_all();
    });
    pc_->onGatheringStateChange([this, gate=gate_](rtc::PeerConnection::GatheringState) { std::lock_guard lock(gate->mutex);if(gate->open)changed_.notify_all(); });
    pc_->onIceStateChange([](rtc::PeerConnection::IceState state){log::info("xbox","ICE state "+std::to_string(int(state)));});

    // Audio (send-receive, as the reference client; nothing is sent) and video (receive only, H.264
    // in the reference client's order: Main, Constrained Baseline, Baseline).
    rtc::Description::Audio audio("0", rtc::Description::Direction::SendRecv);
    audio.addOpusCodec(111, std::string("minptime=10;useinbandfec=1;stereo=1"));
    // b=AS hints are a native part of the media description (Description::Media::setBitrate);
    // the automatic offer then carries them. No hint keeps the historical offer byte for byte.
    if (profile.audioBitrateKbps > 0) audio.setBitrate(profile.audioBitrateKbps);
    audio_ = pc_->addTrack(audio);
    rtc::Description::Video video("1", rtc::Description::Direction::RecvOnly);
    video.addH264Codec(102, std::string("level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=4d001f"));
    video.addH264Codec(104, std::string("level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=42e01f"));
    video.addH264Codec(106, std::string("level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=42001f"));
    if (profile.videoBitrateKbps > 0) video.setBitrate(profile.videoBitrateKbps);
    static const std::map<uint8_t, uint8_t> rtxToMedia{{103, 102}, {105, 104}, {107, 106}};
    if (repair)
        for (const auto& [rtx, media] : rtxToMedia) video.addRtxCodec(rtx, media, 90000);
    video_ = pc_->addTrack(video);

    if (repair) {
        std::bitset<128> h264;
        for (const auto& [rtx, media] : rtxToMedia) h264.set(media);
        auto rtx = std::make_shared<rx::RtxNormalizer>(rtxToMedia);
        auto track = std::make_shared<rx::ReceiverTrack>(rx::ReceiverConfig{}, [this, gate = gate_](rx::ReceiverEvent&& event) {
            using Kind = rx::ReceiverEvent::Kind;
            if (event.kind != Kind::Picture && event.kind != Kind::Loss &&
                event.kind != Kind::Rejected && event.kind != Kind::Refresh) return;
            std::lock_guard callbackLock(gate->mutex);
            if (gate->open) onReceiverEvent(std::move(event));
        }, h264, [normalizer = std::weak_ptr{rtx}](uint8_t pt, uint32_t ssrc) {
            if (const auto handler = normalizer.lock()) handler->follow(pt, ssrc);
        });
        auto videoReceiver = std::make_shared<VideoReceivingSession>();
        video_->setMediaHandler(track);
        video_->chainMediaHandler(videoReceiver); // owns receiver reports and PLI
        video_->chainMediaHandler(rtx); // runs first so the other handlers see primary RTP
        std::lock_guard lock(gate_->mutex);
        videoReceiver_ = std::move(videoReceiver);
        receiverTrack_ = std::move(track);
    } else {
        setupLegacyVideo();
    }
    audio_->setMediaHandler(std::make_shared<rtc::OpusRtpDepacketizer>());
    audio_->chainMediaHandler(std::make_shared<rtc::RtcpReceivingSession>());
    audio_->onFrame([this, gate=gate_](rtc::binary data, rtc::FrameInfo info) {
        std::lock_guard callbackLock(gate->mutex);if(!gate->open)return;
        ++audioPackets_;
        if (callbacks_.audio) callbacks_.audio(reinterpret_cast<const uint8_t*>(data.data()), data.size(), info.timestamp);
    });

    // The channels, in the reference client's creation order.
    const auto channel = [&](const char* label, const char* protocol) {
        rtc::DataChannelInit init;
        init.protocol = protocol;
        return pc_->createDataChannel(label, init);
    };
    chat_ = channel("chat", "chatV1");
    control_ = channel("control", "controlV1");
    input_ = channel("input", "1.0");
    message_ = channel("message", "messageV1");

    // The handshake starts once every channel is open: its acknowledgement triggers sends on control and
    // input, which would be dropped by a channel still opening.
    const auto maybeHandshake = [this, gate=gate_] {
        std::lock_guard callbackLock(gate->mutex);if(!gate->open)return;
        if (!message_ || !control_ || !input_ || !chat_) return;
        if (!message_->isOpen() || !control_->isOpen() || !input_->isOpen() || !chat_->isOpen()) return;
        if (handshakeSent_.exchange(true)) return;
        log::info("xbox", "data channels open; sending handshake");
        sendMessageJson(json{{"type", "Handshake"}, {"version", "messageV1"}, {"id", "be0bfc6d-1e83-4c8a-90ed-fa8601c5a179"}, {"cv", "0"}}.dump());
    };
    for (const auto& dc : {chat_, control_, input_, message_}) dc->onOpen(maybeHandshake);
    message_->onMessage([this, gate=gate_](rtc::message_variant data) {
        std::lock_guard callbackLock(gate->mutex);if(!gate->open)return;
        if (const auto* text = std::get_if<std::string>(&data)) onMessageChannel(*text);
        else if (const auto* bin = std::get_if<rtc::binary>(&data))
            onMessageChannel(std::string(reinterpret_cast<const char*>(bin->data()), bin->size()));
    });
    input_->onMessage([this, gate=gate_](rtc::message_variant data) {
        std::lock_guard callbackLock(gate->mutex);if(!gate->open)return;
        if (const auto* bin = std::get_if<rtc::binary>(&data)) onInputChannel(reinterpret_cast<const uint8_t*>(bin->data()), bin->size());
    });
    control_->onMessage([](rtc::message_variant data) {
        if (const auto* text = std::get_if<std::string>(&data)) log::info("xbox-control", *text);
    });

    // Offer: gather every local candidate first (no trickle on this service).
    pc_->setLocalDescription(rtc::Description::Type::Offer);
    {
        std::unique_lock lock(mutex_);
        // Public STUN queries can outlast the old 5 s budget; gathering still proceeds with
        // whatever candidates exist when the budget runs out.
        const auto budget = config.iceServers.empty() ? std::chrono::seconds(5) : std::chrono::seconds(8);
        changed_.wait_for(lock, budget, [&] { return pc_->gatheringState() == rtc::PeerConnection::GatheringState::Complete; });
    }
    const auto local = pc_->localDescription();
    if (!local) return fail("no local description");
    const std::string offer = withoutCandidates(std::string(*local));
    std::vector<IceCandidate> candidates;
    for (const auto& c : local->candidates()) {
        std::string text = c.candidate();
        if (text.rfind("a=", 0) == 0) text = text.substr(2);
        candidates.push_back({text, c.mid(), c.mid() == "0" ? 0 : (c.mid() == "1" ? 1 : 2)});
        if (GetEnvironmentVariableA("VEYRA_XBOX_RTC_DEBUG", nullptr, 0) > 0) log::info("xbox", "local candidate [" + text + "] mid " + c.mid());
    }
    log::info("xbox", "offer codecs:\n" + describeCodecs(offer));
    // The whole offer (no candidates, no account data): a refused offer can then be compared
    // line by line with a client that connects (field report 2026-10-02).
    log::info("xbox", "offer sdp:\n" + offer);

    std::string answer;
    try {
        answer = signaling.exchangeSdp(offer);
    } catch (const std::exception& e) {
        return fail(std::string("SDP exchange: ") + e.what());
    }
    log::info("xbox", "answer codecs:\n" + describeCodecs(answer));
    log::info("xbox", "answer sdp:\n" + answer);
    try {
        if (receiverTrack_) {
            const bool nackNegotiated = videoNackAccepted(answer, video_->mid());
            receiverTrack_->setRepair(nackNegotiated);
            log::info("xbox", nackNegotiated ? "video repair: the console accepted generic NACK"
                                              : "video repair: the console did not accept NACK; passive reorder only");
        }
        pc_->setRemoteDescription(rtc::Description(answer, rtc::Description::Type::Answer));
    } catch (const std::exception& e) {
        return fail(std::string("the console's answer was not accepted: ") + e.what());
    }
    std::vector<IceCandidate> remote;
    try {
        remote = signaling.exchangeIce(candidates);
    } catch (const std::exception& e) {
        return fail(std::string("ICE exchange: ") + e.what());
    }
    int added = 0;
    for (const auto& c : remote) {
        std::string text = c.candidate;
        if (text.rfind("a=", 0) == 0) text = text.substr(2);
        while (!text.empty() && text.back() == ' ') text.pop_back();
        if (GetEnvironmentVariableA("VEYRA_XBOX_RTC_DEBUG", nullptr, 0) > 0) log::info("xbox", "remote candidate [" + text + "] mid " + c.sdpMid);
        try {
            pc_->addRemoteCandidate(rtc::Candidate(text, c.sdpMid.empty() ? "0" : c.sdpMid));
            ++added;
        } catch (const std::exception& e) {
            log::warn("xbox", std::string("remote candidate ignored: ") + e.what() + " [" + text + "]");
        }
    }
    log::info("xbox", "local candidates " + std::to_string(candidates.size()) + ", remote " + std::to_string(added));
    if (added == 0) return fail("the console sent no usable network candidates");

    std::unique_lock lock(mutex_);
    if (!changed_.wait_for(lock, timeout, [&] { return connected_.load() || failed_.load(); }) || !connected_)
        return fail(failed_ ? "the connection to the console failed (network or firewall)" : "timed out connecting to the console");
    return true;
}

bool WebRtcSession::waitReady(std::chrono::milliseconds timeout) {
    std::unique_lock lock(mutex_);
    return changed_.wait_for(lock, timeout, [&] { return handshakeDone_.load() || failed_.load(); }) && handshakeDone_;
}

void WebRtcSession::sendFailure(const std::exception& error) {
    if(!sendErrorLogged_){sendErrorLogged_=true;log::warn("xbox",std::string("transport send stopped: ")+error.what());}
}
bool WebRtcSession::sendBinary(const std::shared_ptr<rtc::DataChannel>& channel,const uint8_t* data,size_t size) {
    if(closed_||!channel||!channel->isOpen())return false;
    // isOpen() is only a snapshot. The transport may close before send().
    try {channel->send(reinterpret_cast<const std::byte*>(data),size);return true;}
    catch(const std::exception& error){sendFailure(error);return false;}
}
bool WebRtcSession::sendMessageJson(const std::string& text) {
    return sendBinary(message_,reinterpret_cast<const uint8_t*>(text.data()),text.size());
}

bool WebRtcSession::sendClientConfig() {
    bool sent=true;
    sent &= sendMessageJson(message("/streaming/systemUi/configuration", {{"version", {0, 2, 0}}, {"systemUis", json::array()}}));
    sent &= sendMessageJson(message("/streaming/properties/clientappinstallidchanged", {{"clientAppInstallId", "c97d7ee0-73b2-4239-bf1d-9d805a338429"}}));
    sent &= sendMessageJson(message("/streaming/characteristics/orientationchanged", {{"orientation", 0}}));
    sent &= sendMessageJson(message("/streaming/characteristics/touchinputenabledchanged", {{"touchInputEnabled", false}}));
    sent &= sendMessageJson(message("/streaming/characteristics/clientdevicecapabilities", json::object()));
    sent &= sendMessageJson(message("/streaming/characteristics/dimensionschanged", {
        {"horizontal", videoWidth_}, {"vertical", videoHeight_}, {"preferredWidth", videoWidth_}, {"preferredHeight", videoHeight_},
        {"safeAreaLeft", 0}, {"safeAreaTop", 0}, {"safeAreaRight", videoWidth_}, {"safeAreaBottom", videoHeight_}, {"supportsCustomResolution", true}}));
    return sent;
}

void WebRtcSession::onMessageChannel(const std::string& text) {
    json j;
    try { j = json::parse(text); } catch (const json::exception&) { log::warn("xbox", "message channel: not JSON"); return; }
    try {
    const std::string type = j.value("type", "");
    if (type == "HandshakeAck") {
        log::info("xbox", "handshake acknowledged");
        // Control: authorise, then remove pad 0 and schedule the add 500 ms later
        // (a 0 ms add/remove/add burst races the console's virtual pad registration).
        const auto sendControl = [this](const std::string& s) {
            return sendBinary(control_,reinterpret_cast<const uint8_t*>(s.data()),s.size());
        };
        bool initialized=sendControl(json{{"message", "authorizationRequest"}, {"accessKey", "4BDB3609-C1F1-4195-9B37-FEFF45DA8B8E"}}.dump());
        initialized &= scheduleGamepadResyncLocked();
        if (requestResolution_) {
            // Greenlight PR #1752 and Veyra PR #274 send both messages to request a home-stream profile.
            const json extent = {{"width", videoWidth_}, {"height", videoHeight_}};
            const bool sentPreference = sendControl(json{{"message", "VideoPreference"}, {"type", "VideoPreference"},
                {"resolution", extent}, {"dimensions", extent}, {"maxFPS", 60}}.dump());
            const bool sentAlias = sendControl(json{{"message", "userRequestedResolutionUpdate"},
                {"resolutionAlias", std::to_string(videoHeight_)}}.dump());
            if (!sentPreference || !sentAlias) log::warn("xbox", "could not send the requested stream resolution");
        }
        if (input_ && input_->isOpen()) {
            const auto report = clientMetadataReport(0, nowMs(), 0);
            initialized &= sendBinary(input_,report.data(),report.size());
        }
        initialized &= sendClientConfig();
        handshakeDone_ = initialized;
        changed_.notify_all();
        return;
    }
    if (type == "TransactionStart" || type == "Message") {
        const std::string target = j.value("target", "");
        const std::string id = j.value("id", "");
        log::info("xbox-message", target + " " + j.value("content", std::string()).substr(0, 300));
        if (target.rfind("/streaming/touchcontrols", 0) == 0) {
            // No touch input here: decline touch layouts so the title keeps reading the gamepad.
            if (type == "TransactionStart")
                sendMessageJson(json{{"type", "ReceiverCancel"}, {"id", id}, {"cv", ""}}.dump());
        } else if (target == "/streaming/sessionLifetimeManagement/serverInitiatedDisconnect") {
            sendMessageJson(json{{"type", "TransactionComplete"}, {"content", "\"\""}, {"id", id}, {"cv", ""}}.dump());
            const auto content = json::parse(j.value("content", std::string()), nullptr, false);
            const std::string reason = content.is_object() && content.contains("reason") && content["reason"].is_string()
                ? content["reason"].get<std::string>() : "unknown server disconnect";
            if (callbacks_.ended) callbacks_.ended(reason);
        } else if (target == "/streaming/systemUi/messages/ShowMessageDialog") {
            // A system dialog meant for the player; acknowledge it so the console does not wait.
            sendMessageJson(json{{"type", "TransactionComplete"}, {"content", json{{"Result", 0}}.dump()}, {"id", id}, {"cv", ""}}.dump());
        } else if (type == "TransactionStart") {
            sendMessageJson(json{{"type", "TransactionComplete"}, {"content", "\"\""}, {"id", id}, {"cv", ""}}.dump());
        }
        return;
    }
    log::info("xbox-message", "unhandled " + type);
    } catch(const json::exception&){log::warn("xbox","message channel: invalid field type");}
}

void WebRtcSession::onInputChannel(const uint8_t* data, size_t size) {
    if (size < 2) return;
    if (auto v = parseVibration(data, size)) {
        if (callbacks_.vibration) callbacks_.vibration(*v);
        return;
    }
    uint32_t w = 0, h = 0;
    if (parseServerMetadata(data, size, &w, &h)) {
        log::info("xbox", "server video " + std::to_string(w) + "x" + std::to_string(h));
        if (callbacks_.serverVideoSize) callbacks_.serverVideoSize(w, h);
    }
}

void WebRtcSession::armGamepadTimerLocked(std::chrono::steady_clock::duration delay) {
    if (!gamepadTimer_) return;
    const auto ticks100ns = std::chrono::duration_cast<std::chrono::nanoseconds>(delay).count() / 100;
    const int64_t relative = -std::max<int64_t>(10000, ticks100ns); // negative = relative 100 ns interval (>= 1 ms)
    ULARGE_INTEGER u{};
    u.QuadPart = static_cast<ULONGLONG>(relative);
    FILETIME due{};
    due.dwLowDateTime = u.LowPart;
    due.dwHighDateTime = u.HighPart;
    SetThreadpoolTimer(static_cast<PTP_TIMER>(gamepadTimer_), &due, 0, 0);
}

bool WebRtcSession::scheduleGamepadResyncLocked() {
    const std::string removed = json{{"message", "gamepadChanged"}, {"gamepadIndex", 0}, {"wasAdded", false}}.dump();
    if (!sendBinary(control_, reinterpret_cast<const uint8_t*>(removed.data()), removed.size())) return false;
    gamepadAddPending_ = true;
    gamepadAddDue_ = Clock::now() + kGamepadResyncDelay;
    armGamepadTimerLocked(kGamepadResyncDelay);
    log::info("xbox", std::format("gamepad 0 resync scheduled ({} ms)", kGamepadResyncDelay.count()));
    return true;
}

void WebRtcSession::flushPendingGamepadAddLocked(bool fromTimer) {
    if (!gamepadAddPending_ || !gate_->open || closed_ || !handshakeDone_) return;
    const auto now = Clock::now();
    if (now < gamepadAddDue_) {
        if (fromTimer) armGamepadTimerLocked(gamepadAddDue_ - now);
        return;
    }
    gamepadAddPending_ = false;
    const std::string added = json{{"message", "gamepadChanged"}, {"gamepadIndex", 0}, {"wasAdded", true}}.dump();
    if (sendBinary(control_, reinterpret_cast<const uint8_t*>(added.data()), added.size()))
        log::info("xbox", "gamepad 0 registered (delayed add)");
}

bool WebRtcSession::resyncGamepad() {
    std::lock_guard lock(gate_->mutex);
    if (!gate_->open || closed_ || !handshakeDone_) return false;
    return scheduleGamepadResyncLocked();
}

void WebRtcSession::tickControl(bool fromTimer) {
    std::lock_guard lock(gate_->mutex);
    flushPendingGamepadAddLocked(fromTimer);
}

void WebRtcSession::sendGamepad(const GamepadFrame& frame) {
    std::lock_guard lock(gate_->mutex);
    if(!gate_->open||!handshakeDone_)return;
    flushPendingGamepadAddLocked(false);
    const auto report=gamepadReport(++inputSequence_,nowMs(),{frame});
    sendBinary(input_,report.data(),report.size());
}
void WebRtcSession::sendMouse(const MouseFrame& frame) {
    std::lock_guard lock(gate_->mutex);
    if (!gate_->open || !handshakeDone_) return;
    flushPendingGamepadAddLocked(false);
    const auto report = mouseReport(++inputSequence_, nowMs(), frame);
    sendBinary(input_, report.data(), report.size());
}
void WebRtcSession::sendKeyboard(const KeyboardFrame& frame) {
    std::lock_guard lock(gate_->mutex);
    if (!gate_->open || !handshakeDone_) return;
    flushPendingGamepadAddLocked(false);
    const auto report = keyboardReport(++inputSequence_, nowMs(), frame);
    sendBinary(input_, report.data(), report.size());
}

void WebRtcSession::videoPresented(uint32_t rtp,int64_t arrival,int64_t submitted,int64_t decoded,int64_t presented) {
    std::lock_guard lock(gate_->mutex);
    if(!gate_->open||!handshakeDone_||(feedbackSent_&&rtp==lastFeedbackRtp_))return;
    const auto origin=std::chrono::duration_cast<std::chrono::nanoseconds>(origin_.time_since_epoch()).count()/100;
    const auto ms=[origin](int64_t stamp){return uint32_t(uint64_t(std::max<int64_t>(0,stamp-origin)/10000));};
    const auto report=videoFeedbackReport(++inputSequence_,nowMs(),{rtp,ms(arrival),ms(submitted),ms(decoded),ms(presented)});
    if(sendBinary(input_,report.data(),report.size())){
        if(!feedbackSent_)log::info("xbox","video presentation feedback started");
        feedbackSent_=true;lastFeedbackRtp_=rtp;
    }
}

void WebRtcSession::setupLegacyVideo() {
    // Receive chain order (last chained runs first): RTCP + raw RTP continuity window ->
    // loss recovery (reorder + NACK) -> depacketizer. Without the recovery stage a single lost
    // RTP packet tears an FU-A NAL and the decoder smears every following P frame.
    auto depacketizer = std::make_shared<rtc::H264RtpDepacketizer>(rtc::NalUnit::Separator::LongStartSequence);
    auto lossRecovery = std::make_shared<VideoLossRecovery>();
    auto videoReceiver = std::make_shared<VideoReceivingSession>();
    video_->setMediaHandler(depacketizer);
    video_->chainMediaHandler(lossRecovery);
    video_->chainMediaHandler(videoReceiver);
    { std::lock_guard lock(gate_->mutex); lossRecovery_ = std::move(lossRecovery); videoReceiver_ = std::move(videoReceiver); }
    video_->onFrame([this, gate=gate_](rtc::binary data, rtc::FrameInfo info) {
        std::lock_guard callbackLock(gate->mutex);if(!gate->open)return;
        ++videoUnits_;
        videoBytes_ += data.size();
        if (callbacks_.videoKeepalive) {
            callbacks_.videoKeepalive(info.timestamp, host100ns());
        } else if (callbacks_.video) {
            std::vector<uint8_t> unit(data.size());
            std::memcpy(unit.data(), data.data(), data.size());
            callbacks_.video(std::move(unit), info.timestamp, host100ns());
        }
    });
}

void WebRtcSession::onReceiverEvent(rx::ReceiverEvent&& event) {
    // Called with the callback gate held, on the receiver worker.
    using Kind = rx::ReceiverEvent::Kind;
    switch (event.kind) {
    case Kind::Picture:
        ++videoUnits_;
        videoBytes_ += event.annexB.size();
        if (callbacks_.video) callbacks_.video(std::move(event.annexB), event.rtpTimestamp, host100ns());
        break;
    case Kind::Loss:
        if (callbacks_.videoWithheld) {
            callbacks_.videoWithheld(event.reason == rx::ReceiverEvent::Reason::NewerKeyframe
                ? VideoWithheld::SkippedToKeyframe : VideoWithheld::Loss);
        }
        break;
    case Kind::Rejected:
        if (callbacks_.videoWithheld) callbacks_.videoWithheld(VideoWithheld::WaitingForKeyframe);
        break;
    case Kind::Refresh:
        requestKeyframe();
        break;
    default:
        break;
    }
}

void WebRtcSession::requestKeyframe() {
    std::lock_guard lock(gate_->mutex);
    if(!gate_->open||closed_)return;
    if (receiverTrack_) {
        // Receiver and decoder requests share the same 500 ms spacing.
        const auto now = Clock::now();
        if (lastKeyframeRequest_ && now - *lastKeyframeRequest_ < std::chrono::milliseconds(500)) return;
        lastKeyframeRequest_ = now;
    }
    ++keyframeRequests_;
    try{if(video_)video_->requestKeyframe();}catch(const std::exception& error){sendFailure(error);}
    if(handshakeDone_){
        const std::string s=json{{"message","videoKeyframeRequested"},{"ifrRequested",true}}.dump();
        sendBinary(control_,reinterpret_cast<const uint8_t*>(s.data()),s.size());
    }
}

void WebRtcSession::close() {
    if (closed_.exchange(true)) return;
    {
        std::lock_guard lock(gate_->mutex);
        gate_->open=false;
        handshakeDone_=false;
        connected_=false;
        gamepadAddPending_=false;
    }
    if (gamepadTimer_) {
        auto* timer = static_cast<PTP_TIMER>(gamepadTimer_);
        SetThreadpoolTimer(timer, nullptr, 0, 0);
        WaitForThreadpoolTimerCallbacks(timer, TRUE);
        CloseThreadpoolTimer(timer);
        gamepadTimer_ = nullptr;
    }
    // The worker can be waiting at the callback gate. Stop it outside the lock before closing the peer.
    if (receiverTrack_) receiverTrack_->stop();
    // Wait for current callbacks via the gate, then detach callbacks before
    // releasing channels. Do not hold the gate while library callbacks reset.
    for(const auto& dc:{chat_,control_,input_,message_})if(dc)dc->resetCallbacks();
    if(audio_)audio_->resetCallbacks();if(video_)video_->resetCallbacks();
    if(pc_)pc_->resetCallbacks();
    if (pc_) {
        try { pc_->close(); } catch (...) {}
    }
    changed_.notify_all();
    chat_.reset(); control_.reset(); input_.reset(); message_.reset();
    audio_.reset(); video_.reset();
    pc_.reset();
}

WebRtcStats WebRtcSession::stats() const {
    std::lock_guard lock(gate_->mutex);
    WebRtcStats s;
    s.videoUnits = videoUnits_.load();
    s.audioPackets = audioPackets_.load();
    s.keyframeRequests = keyframeRequests_.load();
    s.videoBytes = videoBytes_.load();
    if (videoReceiver_) s.videoRtp = videoReceiver_->stats();
    if (receiverTrack_) {
        s.repairActive = true;
        const auto track = receiverTrack_->stats();
        s.nacksSent = track.nackSends - track.nackSendFailures;
        s.repairBudgetMs = track.receiver.repairBudgetUs / 1000.0;
        s.repairReturnMs = track.receiver.returnEstimateUs / 1000.0;
        s.packetsRecovered = track.receiver.filledAfterNack;
        s.framesDroppedIncomplete = track.receiver.picturesLost;
    }
    if (lossRecovery_) {
        const auto loss = lossRecovery_->stats();
        s.nacksSent = loss.nacksSent;
        s.packetsRecovered = loss.packetsRecovered;
        s.framesDroppedIncomplete = loss.framesDropped;
    }
    s.handshakeDone = handshakeDone_.load();
    if (const auto pc = gate_->open?pc_:nullptr) {
        s.bytesReceived = pc->bytesReceived();
        if (const auto rtt = pc->rtt()) s.rttMs = double(rtt->count());
    }
    return s;
}

} // namespace veyra::xbox
