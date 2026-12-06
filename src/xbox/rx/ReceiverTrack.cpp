// SPDX-License-Identifier: GPL-3.0-only
// Decrypted RTP ingress, source tracking and RTCP NACK feedback.
#include "veyra/xbox/rx/ReceiverTrack.h"
#include "veyra/xbox/rx/CompoundNack.h"
#include "veyra/Log.h"
#include "RtpPayload.h"
#include <rtc/message.hpp>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <exception>
#include <format>
#include <optional>
#include <random>
#include <string>
#include <thread>
#include <utility>
#ifdef _WIN32
#include <windows.h>
#endif

namespace veyra::xbox::rx {
namespace {
using Clock = std::chrono::steady_clock;
using Micros = std::chrono::microseconds;
int64_t nowUs() { return std::chrono::duration_cast<Micros>(Clock::now().time_since_epoch()).count(); }
constexpr size_t ingressBytes = 1024 * 1024;
constexpr size_t ingressSlots = 1024;
uint16_t read16(const uint8_t* p) { return uint16_t(uint16_t(p[0]) << 8 | p[1]); }
uint32_t read32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

void addReceiverCounts(ReceiverStats& stats, const ReceiverStats& previous) {
    stats.filledAfterNack += previous.filledAfterNack;
    stats.picturesLost += previous.picturesLost;
    for (size_t i = 0; i < ReceiverEvent::reasonCount; ++i) {
        stats.loss[i] += previous.loss[i];
    }
}
} // namespace

struct ReceiverTrack::Impl {
    struct Item { rtc::message_ptr packet; int64_t time; };
    ReceiverConfig config;
    const Sink sink;
    std::bitset<128> payloads;
    const std::function<void(uint8_t, uint32_t)> sourceAccepted;
    std::atomic<bool> repair{true};
    std::unique_ptr<Receiver> receiver;
    uint8_t activePt{};
    uint32_t activeSsrc{}, pendingSsrc{};
    uint8_t pendingPt{};
    uint16_t pendingSeq{};
    int64_t lastActiveUs{};
    std::deque<Item> queue;
    size_t bytes{};
    bool overflow{}, stopped{};
    mutable std::mutex mutex;
    std::condition_variable wake;
    std::mutex sendMutex;
    rtc::message_callback sendControl;
    uint32_t localSsrc;
    std::string cname;
    TrackStats snapshot;   // guarded by mutex
    ReceiverStats lastReceiverStats;  // guarded by mutex, counts accumulated across receiver resets
    bool hasReceiverSnapshot = false; // guarded by mutex
    unsigned repairEventSamples = 0;  // worker only, one quota per session's repair track
    uint64_t nackSends = 0, nackSendFailures = 0;   // worker thread only; copied into the snapshot
    std::thread worker;
#ifdef _WIN32
    // Both handles are private to this receiver. Sub-frame packet timers must
    // not change the system-wide clock period of the player's PC.
    HANDLE arrived{}, timer{};
#endif

    Impl(ReceiverConfig cfg, Sink out, std::bitset<128> types, std::function<void(uint8_t, uint32_t)> onAccepted)
        : config(cfg), sink(std::move(out)), payloads(types), sourceAccepted(std::move(onAccepted)) {
        if (payloads.none()) payloads.set(config.payloadType);
        std::random_device random;
        localSsrc = random();
        static constexpr char hex[] = "0123456789abcdef";
        for (int i = 0; i < 32; ++i) cname.push_back(hex[random() & 15u]);
        worker = std::thread([this] { run(); });
    }
    void signal() {
#ifdef _WIN32
        if (arrived) SetEvent(arrived);
#endif
        wake.notify_one();
    }
    void push(rtc::message_ptr message, const rtc::message_callback& send) {
        if (message->size() < 12 || message->size() > 65535) return;
        const auto* p = reinterpret_cast<const uint8_t*>(message->data());
        if ((p[0] >> 6) != 2 || !payloads.test(p[1] & 127)) return;
        std::lock_guard lock(mutex);
        if (stopped) return;
        {
            std::lock_guard sendLock(sendMutex);
            // The callback holds a weak reference to the track and is copied for the worker.
            if (!sendControl) sendControl = send;
        }
        if (queue.size() >= ingressSlots || bytes + message->size() > ingressBytes) {
            queue.clear();
            bytes = 0;
            overflow = true;
        }
        bytes += message->size();
        queue.push_back({std::move(message), nowUs()});
        signal();
    }
    void forward(ReceiverEvent&& event) {
        using Kind = ReceiverEvent::Kind;
        if (repairEventSamples < 20 && (event.kind == Kind::Loss || event.kind == Kind::Rejected)) {
            ++repairEventSamples;
            log::trace("xbox-repair-event", std::format(
                "kind={} reason={} ssrc={} rtp_ts={}", event.kind == Kind::Loss ? "loss" : "rejected",
                reasonName(event.reason), event.ssrc,
                event.hasRtpTimestamp ? std::to_string(event.rtpTimestamp) : "-"));
        }
        sink(std::move(event));
    }
    void emit(std::vector<ReceiverEvent> events) {
        for (auto& event : events) {
            if (event.kind == ReceiverEvent::Kind::Nack) {
                // Serialize sending with stop(), which clears the callback.
                std::lock_guard lock(sendMutex);
                if (sendControl) {
                    if (!localSsrc || localSsrc == event.ssrc) localSsrc = event.ssrc == 1 ? 2 : 1;
                    if (auto wire = compoundNack(localSsrc, event.ssrc, cname, event.sequences)) {
                        ++nackSends;
                        try { sendControl(rtc::make_message(std::move(*wire), rtc::Message::Control)); }
                        catch (const std::exception&) { ++nackSendFailures; }   // closing transport
                    }
                }
            }
            forward(std::move(event));
        }
    }
    void loss(ReceiverEvent::Reason reason) {
        {
            std::lock_guard lock(mutex);
            if (receiver) {
                auto stats = receiver->stats();
                addReceiverCounts(stats, lastReceiverStats);
                lastReceiverStats = stats;
            }
            ++lastReceiverStats.loss[static_cast<size_t>(reason)];
            lastReceiverStats.repairBudgetUs = 0;
            lastReceiverStats.returnEstimateUs = 0;
            hasReceiverSnapshot = false;
        }
        receiver.reset();
        // These track discontinuities have no single picture or RTP timestamp.
        ReceiverEvent event{};
        event.kind = ReceiverEvent::Kind::Loss;
        event.reason = reason;
        event.ssrc = activeSsrc;
        forward(std::move(event));
        ReceiverEvent refresh{};
        refresh.kind = ReceiverEvent::Kind::Refresh;
        refresh.ssrc = activeSsrc;
        sink(std::move(refresh));
    }
    void ingest(const Item& item) {
        const auto* p = reinterpret_cast<const uint8_t*>(item.packet->data());
        const uint8_t pt = p[1] & 127;
        const uint32_t ssrc = read32(p + 8);
        if (!ssrc || (config.ssrc && config.ssrc != ssrc)) return;
        const std::span<const uint8_t> wire{p, item.packet->size()};
        const auto payload = rtpPayload(wire);
        if (!payload) return;
        if (payload->empty()) {
            // Padding cannot bind a source or keep an idle source alive.
            if (receiver && ssrc == activeSsrc && pt == activePt) emit(receiver->packet(wire, item.time, nowUs()));
            return;
        }
        const bool newSource = ssrc != activeSsrc || pt != activePt;
        if (activeSsrc && newSource) {
            // A late packet from an old epoch must not evict the live source.
            if (item.time - lastActiveUs < 500000) return;
            const uint16_t seq = read16(p + 2);
            const bool confirmed = ssrc == pendingSsrc && pt == pendingPt && seq == uint16_t(pendingSeq + 1);
            pendingSsrc = ssrc; pendingPt = pt; pendingSeq = seq;
            if (!confirmed) return;
            loss(ReceiverEvent::Reason::SourceChange);
        }
        pendingSsrc = 0;
        if (newSource) {
            activeSsrc = ssrc;
            activePt = pt;
            if (sourceAccepted) sourceAccepted(pt, ssrc);
        }
        lastActiveUs = item.time;
        if (!receiver) {
            auto selected = config;
            selected.ssrc = ssrc;
            selected.payloadType = pt;
            selected.requestRepair = config.requestRepair && repair.load();
            receiver = std::make_unique<Receiver>(selected);
        }
        // Arrival is when the packet reached the track; decisions use the time this worker gets to it.
        emit(receiver->packet(wire, item.time, nowUs()));
    }
    void run() {
        std::unique_lock lock(mutex);
#ifdef _WIN32
        arrived = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                       TIMER_MODIFY_STATE | SYNCHRONIZE);
#endif
        std::optional<int64_t> previousDeadline;
        for (;;) {
            const auto ready = [&] { return stopped || overflow || !queue.empty(); };
            if (!ready()) {
                const auto deadline = receiver ? receiver->nextDeadlineUs() : std::nullopt;
                int64_t delay = deadline ? *deadline - nowUs() : 0;
                // A deadline the last tick could not move would otherwise spin; wait 1 ms.
                if (deadline && delay <= 0 && previousDeadline == deadline) delay = 1000;
                previousDeadline = deadline;
#ifdef _WIN32
                if (arrived && timer) {
                    LARGE_INTEGER due{};
                    due.QuadPart = -std::max<int64_t>(1, delay * 10);
                    if (!deadline || (delay > 0 && SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE))) {
                        HANDLE handles[] = {arrived, timer};
                        lock.unlock();
                        WaitForMultipleObjects(deadline ? 2 : 1, handles, FALSE, INFINITE);
                        lock.lock();
                    } else if (delay > 0) {
                        wake.wait_for(lock, Micros(delay), ready);
                    }
                } else
#endif
                {
                    if (!deadline) wake.wait(lock, ready);
                    else if (delay > 0) wake.wait_for(lock, Micros(delay), ready);
                }
            }
            if (stopped) return;
            const bool reset = std::exchange(overflow, false);
            Item next{};
            if (!queue.empty()) {
                next = std::move(queue.front());
                queue.pop_front();
                bytes -= next.packet->size();
            }
            lock.unlock();
            if (reset) loss(ReceiverEvent::Reason::IngressOverflow);
            if (next.packet) ingest(next);
            else if (receiver) emit(receiver->tick(nowUs()));
            lock.lock();
            if (receiver) {
                snapshot.receiver = receiver->stats();
                hasReceiverSnapshot = true;
            }
            snapshot.nackSends = nackSends;
            snapshot.nackSendFailures = nackSendFailures;
        }
    }
};

ReceiverTrack::ReceiverTrack(ReceiverConfig config, Sink sink, std::bitset<128> payloads,
                             std::function<void(uint8_t, uint32_t)> sourceAccepted)
    : impl_(std::make_unique<Impl>(config, std::move(sink), payloads, std::move(sourceAccepted))) {}
ReceiverTrack::~ReceiverTrack() { stop(); }
void ReceiverTrack::setRepair(bool enabled) { impl_->repair.store(enabled); }
TrackStats ReceiverTrack::stats() const {
    std::lock_guard lock(impl_->mutex);
    auto snapshot = impl_->snapshot;
    if (impl_->hasReceiverSnapshot) addReceiverCounts(snapshot.receiver, impl_->lastReceiverStats);
    else snapshot.receiver = impl_->lastReceiverStats;
    return snapshot;
}
void ReceiverTrack::incoming(rtc::message_vector& messages, const rtc::message_callback& send) {
    std::erase_if(messages, [&](const rtc::message_ptr& m) {
        if (m->type == rtc::Message::Control) return false;
        impl_->push(m, send);
        return true;
    });
}
void ReceiverTrack::stop() {
    auto& p = *impl_;
    {
        std::lock_guard lock(p.mutex);
        p.stopped = true;
        std::lock_guard sendLock(p.sendMutex);
        p.sendControl = {};
        p.signal();
    }
    if (p.worker.joinable()) p.worker.join();
#ifdef _WIN32
    std::lock_guard lock(p.mutex);
    if (p.timer) { CloseHandle(p.timer); p.timer = nullptr; }
    if (p.arrived) { CloseHandle(p.arrived); p.arrived = nullptr; }
#endif
}

RtxNormalizer::RtxNormalizer(std::map<uint8_t, uint8_t> rtxToMedia) : rtxToMedia_(std::move(rtxToMedia)) {}

void RtxNormalizer::follow(uint8_t pt, uint32_t ssrc) {
    std::lock_guard lock(mutex_);
    // A source change makes RTX ownership ambiguous until a new session creates a fresh normalizer.
    if (acceptedSsrc_ && (acceptedPt_ != pt || *acceptedSsrc_ != ssrc)) ambiguous_ = true;
    acceptedPt_ = pt;
    acceptedSsrc_ = ssrc;
}

void RtxNormalizer::incoming(rtc::message_vector& messages, const rtc::message_callback&) {
    std::lock_guard lock(mutex_);
    rtc::message_vector result;
    result.reserve(messages.size());
    for (auto& message : messages) {
        const auto* p = reinterpret_cast<const uint8_t*>(message->data());
        const size_t size = message->size();
        if (message->type == rtc::Message::Control) {
            if (acceptedSsrc_ && size >= 8 && p[1] == 200 && read32(p + 4) != *acceptedSsrc_) {
                continue;
            }
            result.push_back(std::move(message));
            continue;
        }
        if (message->type != rtc::Message::Binary || size < 12 || (p[0] >> 6) != 2) { result.push_back(std::move(message)); continue; }
        const uint8_t pt = p[1] & 127;
        const auto apt = rtxToMedia_.find(pt);
        if (apt == rtxToMedia_.end()) {
            result.push_back(std::move(message));
            continue;
        }
        if (ambiguous_ || !acceptedSsrc_ || apt->second != acceptedPt_) continue;
        const auto payload = rtpPayload({p, size});
        if (!payload || payload->size() < 2) continue;
        const uint32_t ssrc = read32(p + 8);
        if (!rtxSsrc_) {
            // Only a repair with original payload bytes may establish the binding.
            if (payload->size() == 2) continue;
            rtxSsrc_ = ssrc;
        }
        if (ssrc != *rtxSsrc_) continue;
        const size_t header = size_t(payload->data() - p);
        rtc::binary bytes(header + payload->size() - 2);
        std::memcpy(bytes.data(), p, header);
        std::memcpy(bytes.data() + header, payload->data() + 2, payload->size() - 2);
        auto* h = reinterpret_cast<uint8_t*>(bytes.data());
        h[0] = uint8_t(h[0] & ~0x20);                       // the padding was removed
        h[1] = uint8_t((h[1] & 0x80) | apt->second);        // keep the marker
        h[2] = (*payload)[0];
        h[3] = (*payload)[1];                               // original sequence number
        const uint32_t original = *acceptedSsrc_;
        h[8] = uint8_t(original >> 24); h[9] = uint8_t(original >> 16); h[10] = uint8_t(original >> 8); h[11] = uint8_t(original);
        result.push_back(rtc::make_message(std::move(bytes), rtc::Message::Binary));
    }
    messages.swap(result);
}

} // namespace veyra::xbox::rx
