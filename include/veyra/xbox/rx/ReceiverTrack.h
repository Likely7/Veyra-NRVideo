// SPDX-License-Identifier: GPL-3.0-only
// libdatachannel media handlers for the Xbox RTP repair receiver.
//
// Chain on the video track (incoming runs from the last chained handler to the first):
//   setMediaHandler(ReceiverTrack)       consumes decrypted RTP, assembles pictures, sends NACK
//   chainMediaHandler(stock receiver)    RTCP owner (RR, PLI) and the stock sequence window, unchanged
//   chainMediaHandler(RtxNormalizer)     only with RTX: repairs become primary packets before the above
#pragma once
#include "veyra/xbox/rx/Receiver.h"
#include <rtc/mediahandler.hpp>
#include <bitset>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>

namespace veyra::xbox::rx {

// Owns the packet worker for exactly one track generation. Install before the DTLS
// connection is active and stop from the session owner before releasing the peer.
class ReceiverTrack final : public rtc::MediaHandler {
public:
    using Sink = std::function<void(ReceiverEvent&&)>;
    // The worker calls sourceAccepted when it accepts a media source.
    ReceiverTrack(ReceiverConfig config, Sink sink, std::bitset<128> payloads,
                  std::function<void(uint8_t pt, uint32_t ssrc)> sourceAccepted = {});
    ~ReceiverTrack() override;
    void incoming(rtc::message_vector& messages, const rtc::message_callback& send) override;
    // Read when the worker creates its receiver (first media packet): off when the answer lacks "nack".
    void setRepair(bool enabled);
    TrackStats stats() const;
    void stop();
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// RFC 4588: an RTX packet on its own SSRC carries the original sequence number in its first two
// payload bytes. Restores the original packet (payload type, SSRC, sequence) so every later handler
// sees the repaired primary packets. Once a media source is accepted, only its sender reports
// reach the stock RTCP owner.
class RtxNormalizer final : public rtc::MediaHandler {
public:
    explicit RtxNormalizer(std::map<uint8_t, uint8_t> rtxToMedia);
    void incoming(rtc::message_vector& messages, const rtc::message_callback& send) override;
    void follow(uint8_t pt, uint32_t ssrc);
private:
    const std::map<uint8_t, uint8_t> rtxToMedia_;
    std::mutex mutex_;
    uint8_t acceptedPt_{};
    std::optional<uint32_t> acceptedSsrc_, rtxSsrc_;
    bool ambiguous_ = false;
};

} // namespace veyra::xbox::rx
