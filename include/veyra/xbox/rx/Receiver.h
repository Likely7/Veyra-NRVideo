// SPDX-License-Identifier: GPL-3.0-only
// Assembles complete H.264 pictures for the Xbox RTP video track. A gap gets a
// short reorder grace before batched NACKs and bounded retries. The repair budget
// limits how long the oldest blocked picture can wait. After loss, a verified
// IDR with its own parameter sets restarts decoding.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace veyra::xbox::rx {

struct ReceiverConfig {
    uint8_t payloadType = 102;
    uint32_t ssrc = 0;                 // Zero binds to the first matching RTP source.
    bool requestRepair = true;         // false: passive reorder (holes expire after the grace)
    int64_t repairBudgetUs = 100000;   // floor for the age limit of a blocked picture, from its first packet
    int64_t retryAfterUs = 0;          // 0: measured NACK-to-fill time plus margin
    int maxRequests = 10;              // requests per hole, including the first (1 disables retries)
};

struct ReceiverEvent {
    enum class Kind { Picture, Loss, Rejected, Refresh, Nack };
    enum class Reason { None, SequenceGap, OpenTimeout, Packetization, PictureBoundary, ParameterSet,
                        SliceHeader, UnsupportedNal, AwaitingIdr, ResourceLimit, ConflictingPacket,
                        SequenceRestart, SourceChange, IngressOverflow, NewerKeyframe };
    static constexpr size_t reasonCount = static_cast<size_t>(Reason::NewerKeyframe) + 1;
    Kind kind;
    Reason reason = Reason::None;
    uint32_t rtpTimestamp = 0, ssrc = 0;
    bool hasRtpTimestamp = false;
    std::vector<uint16_t> sequences;   // Nack: requested positions
    std::vector<uint8_t> annexB;
};

const char* reasonName(ReceiverEvent::Reason reason);

struct ReceiverStats {
    uint64_t filledAfterNack = 0;
    uint64_t picturesLost = 0;   // losses of a picture with a known timestamp (excludes restarts and padding-only gaps)
    std::array<uint64_t, ReceiverEvent::reasonCount> loss{};
    int64_t repairBudgetUs = 0, returnEstimateUs = 0;       // current receiver gauges
};

// Track-level feedback counts and the latest receiver snapshot.
struct TrackStats {
    ReceiverStats receiver;
    uint64_t nackSends = 0, nackSendFailures = 0;
};

// One owner calls these methods in monotonic microseconds. Media and feedback leave as values.
class Receiver {
public:
    explicit Receiver(ReceiverConfig config = {});
    ~Receiver();
    Receiver(const Receiver&) = delete;
    Receiver& operator=(const Receiver&) = delete;
    // `arrivalUs`: when the packet reached the track (the clock for holes, picture age and fills);
    // `nowUs`: when this call decides (expiry, NACK). A worker that falls behind passes both.
    std::vector<ReceiverEvent> packet(std::span<const uint8_t> rtp, int64_t arrivalUs, int64_t nowUs);
    std::vector<ReceiverEvent> tick(int64_t nowUs);
    std::optional<int64_t> nextDeadlineUs() const;
    ReceiverStats stats() const;
private:
    struct Impl;
    std::unique_ptr<Impl> p_;
};

} // namespace veyra::xbox::rx
