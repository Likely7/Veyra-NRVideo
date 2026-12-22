// SPDX-License-Identifier: GPL-3.0-only
#include "veyra/xbox/rx/CompoundNack.h"
#include "veyra/xbox/rx/Receiver.h"
#include "veyra/xbox/rx/ReceiverTrack.h"

#include <rtc/message.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <iterator>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

using namespace veyra::xbox::rx;
using Bytes = std::vector<uint8_t>;
using Kind = ReceiverEvent::Kind;
using Reason = ReceiverEvent::Reason;

constexpr uint32_t mediaSsrc = 0x1234;
constexpr uint32_t initial = 3000, n = 6000, next = 9000, following = 12000;
int checks = 0, failures = 0;

void check(bool ok, const char* what) {
    ++checks;
    if (!ok) {
        ++failures;
        std::printf("FAIL %s\n", what);
    }
}

class Bits {
public:
    void u(unsigned count, unsigned value) {
        while (count != 0) {
            if (used_ == 0) bytes_.push_back(0);
            const auto bit = (value >> --count) & 1u;
            bytes_.back() |= static_cast<uint8_t>(bit << (7 - used_));
            used_ = (used_ + 1) % 8;
        }
    }

    void ue(unsigned value) {
        const auto code = value + 1;
        const auto width = static_cast<unsigned>(std::bit_width(code));
        u(width - 1, 0);
        u(width, code);
    }

    void se(int value) {
        ue(value > 0 ? 2u * static_cast<unsigned>(value) - 1 : 2u * static_cast<unsigned>(-value));
    }

    void trailing() {
        u(1, 1);
        while (used_ != 0) u(1, 0);
    }

    Bytes nal(uint8_t header) const {
        Bytes result{header};
        unsigned zeros = 0;
        for (const auto byte : bytes_) {
            if (zeros == 2 && byte <= 3) {
                result.push_back(3);
                zeros = 0;
            }
            result.push_back(byte);
            zeros = byte == 0 ? zeros + 1 : 0;
        }
        return result;
    }

private:
    Bytes bytes_;
    unsigned used_ = 0;
};

Bytes sps(unsigned id = 0) {
    Bits bits;
    bits.u(8, 66);
    bits.u(8, 0xc0);
    bits.u(8, 30);
    bits.ue(id); // SPS ID
    bits.ue(0); // log2_max_frame_num_minus4
    bits.ue(2); // pic_order_cnt_type
    bits.ue(1); // max_num_ref_frames
    bits.u(1, 0);
    bits.ue(3);
    bits.ue(1);
    bits.u(1, 1); // frame_mbs_only_flag
    bits.u(3, 0); // direct inference, cropping, VUI
    bits.trailing();
    return bits.nal(0x67);
}

Bytes pps(bool entropy, unsigned id = 0) {
    Bits bits;
    bits.ue(id);
    bits.ue(0);
    bits.u(1, entropy);
    bits.u(1, 0);
    bits.ue(0); // slice groups
    bits.ue(0);
    bits.ue(0);
    bits.u(1, 0);
    bits.u(2, 0);
    bits.se(0);
    bits.se(0);
    bits.se(0);
    bits.u(1, 1);
    bits.u(1, 0);
    bits.u(1, 0); // redundant_pic_cnt_present_flag
    bits.trailing();
    return bits.nal(0x68);
}

Bytes slice(unsigned frame, unsigned firstMb = 0, unsigned idrId = 0, unsigned ppsId = 0) {
    const bool idr = frame == 0;
    Bits bits;
    bits.ue(firstMb);
    bits.ue(idr ? 7 : 5);
    bits.ue(ppsId);
    bits.u(4, frame);
    if (idr) bits.ue(idrId);
    bits.u(24, 0); // opaque slice data, including an emulation-prevention sequence
    bits.u(16, 0x55aa);
    bits.trailing();
    return bits.nal(idr ? 0x65 : 0x41);
}

void word(Bytes& bytes, unsigned value) {
    bytes.push_back(static_cast<uint8_t>(value >> 8));
    bytes.push_back(static_cast<uint8_t>(value));
}

Bytes setup(bool entropy = false) {
    Bytes result{0x78};
    for (const auto& member : {sps(), pps(entropy)}) {
        word(result, static_cast<unsigned>(member.size()));
        result.insert(result.end(), member.begin(), member.end());
    }
    return result;
}

std::array<Bytes, 3> fragments(const Bytes& nal) {
    const auto indicator = static_cast<uint8_t>((nal.front() & 0x60) | 28);
    const auto type = static_cast<uint8_t>(nal.front() & 31);
    std::array<Bytes, 3> result{{
        {indicator, static_cast<uint8_t>(type | 0x80)},
        {indicator, type},
        {indicator, static_cast<uint8_t>(type | 0x40)}
    }};
    result[0].insert(result[0].end(), nal.begin() + 1, nal.begin() + 3);
    result[1].insert(result[1].end(), nal.begin() + 3, nal.begin() + 5);
    result[2].insert(result[2].end(), nal.begin() + 5, nal.end());
    return result;
}

struct Packet {
    uint16_t seq;
    Bytes wire;
};
using Picture = std::vector<Packet>;

Packet rtp(uint16_t seq, uint32_t ts, bool marker, const Bytes& payload, bool padding = false) {
    Bytes bytes{static_cast<uint8_t>(padding ? 0xa0 : 0x80),
                static_cast<uint8_t>(102 | (marker ? 0x80 : 0))};
    word(bytes, seq);
    word(bytes, ts >> 16);
    word(bytes, ts & 0xffffu);
    word(bytes, mediaSsrc >> 16);
    word(bytes, mediaSsrc);
    bytes.insert(bytes.end(), payload.begin(), payload.end());
    if (padding) bytes.insert(bytes.end(), {0, 0, 0, 4});
    return {seq, std::move(bytes)};
}

class Stream {
public:
    explicit Stream(uint16_t first = 100) : seq_(first) {}

    Picture picture(uint32_t ts, std::initializer_list<Bytes> payloads) {
        Picture result;
        for (const auto& payload : payloads) {
            const bool marker = result.size() + 1 == payloads.size();
            result.push_back(rtp(takeSequence(), ts, marker, payload));
        }
        return result;
    }

    Picture idr(uint32_t ts, unsigned id = 0) {
        const auto fu = fragments(slice(0, 0, id));
        return picture(ts, {setup(), fu[0], fu[1], fu[2]});
    }

    Picture fragmentedP(uint32_t ts, unsigned frame = 1) {
        const auto fu = fragments(slice(frame));
        return picture(ts, {fu[0], fu[1], fu[2]});
    }

    Packet padding(uint32_t ts) { return rtp(takeSequence(), ts, true, {}, true); }

private:
    uint16_t takeSequence() { return static_cast<uint16_t>(seq_++); }

    unsigned seq_;
};

class Drive {
public:
    explicit Drive(ReceiverConfig config = {}) : receiver_(config) {}

    void advance(int64_t until) {
        while (const auto due = deadline()) {
            if (*due > until) break;
            append(receiver_.tick(*due));
            const auto after = deadline();
            if (after && *after <= *due) {
                check(false, "receiver deadline must advance after a tick");
                break;
            }
        }
    }

    void send(const Packet& packet, int64_t at) {
        advance(at);
        send(packet, at, at);
    }

    void send(const Packet& packet, int64_t arrival, int64_t now) {
        append(receiver_.packet(packet.wire, arrival, now));
    }

    void send(const Picture& picture, int64_t at) {
        for (const auto& packet : picture) {
            send(packet, at);
            at += 100;
        }
    }

    void start(Stream& stream) { send(stream.idr(initial), 1000); }
    std::optional<int64_t> deadline() const { return receiver_.nextDeadlineUs(); }
    ReceiverStats stats() const { return receiver_.stats(); }

    std::vector<const ReceiverEvent*> events(Kind kind) const {
        std::vector<const ReceiverEvent*> result;
        for (const auto& event : events_) {
            if (event.kind == kind) result.push_back(&event);
        }
        return result;
    }

    bool pictures(std::initializer_list<uint32_t> timestamps) const {
        return std::ranges::equal(events(Kind::Picture), timestamps, {}, &ReceiverEvent::rtpTimestamp);
    }

    const ReceiverEvent* find(Kind kind, uint32_t ts, Reason reason = Reason::None) const {
        const auto found = std::ranges::find_if(events_, [=](const ReceiverEvent& event) {
            return event.kind == kind && event.hasRtpTimestamp && event.rtpTimestamp == ts && event.reason == reason;
        });
        return found == events_.end() ? nullptr : &*found;
    }

private:
    void append(std::vector<ReceiverEvent> events) {
        std::move(events.begin(), events.end(), std::back_inserter(events_));
    }

    Receiver receiver_;
    std::vector<ReceiverEvent> events_;
};

bool positions(const ReceiverEvent& event, std::initializer_list<uint16_t> seqs) {
    return std::ranges::equal(event.sequences, seqs);
}

Bytes annexB(std::initializer_list<Bytes> nals) {
    Bytes result;
    for (const auto& nal : nals) {
        result.insert(result.end(), {0, 0, 0, 1});
        result.insert(result.end(), nal.begin(), nal.end());
    }
    return result;
}

void clean() {
    Drive drive;
    Stream stream;
    const auto idr = stream.idr(initial);
    for (size_t i = 0; i + 1 < idr.size(); ++i) drive.send(idr[i], 1000 + int64_t(i) * 100);
    check(drive.pictures({}), "an open IDR stays buffered");
    drive.send(idr.back(), 1300);
    const auto* picture = drive.find(Kind::Picture, initial);
    check(picture && picture->annexB == annexB({sps(), pps(false), slice(0)}),
          "the IDR marker releases complete Annex B");
    drive.send(stream.picture(n, {slice(1)}), 16700);
    check(drive.pictures({initial, n}) && drive.events(Kind::Loss).empty() &&
          drive.events(Kind::Nack).empty() && !drive.deadline(), "in-order pictures release without repair");
}

void reorder() {
    Drive drive;
    Stream stream;
    drive.start(stream);
    const auto p = stream.picture(n, {slice(1), slice(1, 2)});
    drive.send(p[1], 16700);
    check(drive.pictures({initial}) && drive.deadline() == 19700, "reorder waits for the missing packet");
    drive.send(p[0], 17700);
    check(drive.pictures({initial, n}) && drive.events(Kind::Nack).empty() &&
          drive.stats().filledAfterNack == 0 && drive.stats().returnEstimateUs == 0,
          "a fill during reorder grace releases the picture without a NACK");
}

void timelyRepair() {
    Drive drive;
    Stream stream;
    drive.start(stream);
    const auto p = stream.fragmentedP(n);
    drive.send(p[0], 16700);
    drive.send(p[2], 28000);
    drive.advance(30999);
    check(drive.events(Kind::Nack).empty() && drive.deadline() == 31000, "first NACK waits 3 ms");
    drive.advance(31000);
    const auto nacks = drive.events(Kind::Nack);
    check(nacks.size() == 1 && positions(*nacks[0], {p[1].seq}), "NACK requests the missing fragment");
    drive.send(stream.picture(next, {slice(2)}), 33400);
    check(drive.pictures({initial}), "a later picture waits behind the repair");
    drive.send(p[1], 51000);
    const auto stats = drive.stats();
    check(drive.pictures({initial, n, next}) && stats.filledAfterNack == 1 &&
          stats.returnEstimateUs == 20000 && !drive.deadline(),
          "a requested fill releases the repaired picture and the blocked successor");
}

void multiHole() {
    Drive drive;
    Stream stream;
    drive.start(stream);
    const auto p = stream.picture(n, {slice(1), slice(1, 2), slice(1, 4), slice(1, 6)});
    const auto q = stream.picture(next, {slice(2), slice(2, 2)});
    drive.send(p[1], 16700);
    drive.send(p[3], 17300);
    drive.send(q[1], 18100);
    drive.advance(19700);
    const auto nacks = drive.events(Kind::Nack);
    check(nacks.size() == 1 && positions(*nacks[0], {p[0].seq, p[2].seq, q[0].seq}),
          "one NACK batches holes across pictures");
    drive.send(p[0], 23000);
    drive.send(p[2], 23100);
    drive.send(q[0], 23200);
    check(drive.pictures({initial, n, next}) && drive.events(Kind::Loss).empty() &&
          drive.stats().filledAfterNack == 3, "all requested holes are filled in order");
}

void retryExhaustion() {
    for (const int limit : {1, ReceiverConfig{}.maxRequests}) {
        ReceiverConfig config;
        config.maxRequests = limit;
        config.retryAfterUs = 5000;
        Drive drive(config);
        Stream stream;
        drive.start(stream);
        const auto p = stream.picture(n, {slice(1), slice(1, 2)});
        drive.send(p[1], 16700);
        for (int i = 0; i < limit; ++i) {
            const int64_t at = 19700 + int64_t(i) * 5000;
            check(drive.deadline() == at, "each request is due at the configured retry interval");
            drive.advance(at);
            const auto nacks = drive.events(Kind::Nack);
            check(nacks.size() == static_cast<size_t>(i + 1) && positions(*nacks.back(), {p[0].seq}),
                  "requests target the same hole until the limit");
        }
        check(drive.deadline() == 116700, "exhausting requests leaves only expiry");
        drive.advance(116700);
        check(drive.events(Kind::Nack).size() == static_cast<size_t>(limit) &&
              drive.find(Kind::Loss, n, Reason::SequenceGap) && !drive.deadline(),
              "an exhausted hole expires without another request");
    }
}

void overlappingRepair() {
    ReceiverConfig config;
    config.retryAfterUs = 10000;
    config.maxRequests = 2;
    Drive drive(config);
    Stream stream;
    drive.start(stream);
    // Seed a 1 ms return estimate so A's late, retried fill leaves the budget at 100 ms.
    const auto seed = stream.picture(n, {slice(1), slice(1, 2)});
    drive.send(seed[1], 2000);
    drive.send(seed[0], 6000);

    const auto p = stream.fragmentedP(next, 2);
    const auto q = stream.fragmentedP(following, 3);
    drive.send(p[0], 10000);
    drive.send(p[2], 10000);
    drive.send(q[0], 99000);
    drive.send(q[2], 100000);
    drive.advance(103000);
    const auto first = drive.events(Kind::Nack);
    check(first.size() == 4 && positions(*first.back(), {q[1].seq}), "B is requested before A clears");
    drive.send(p[1], 104000);
    drive.advance(113000);
    const auto nacks = drive.events(Kind::Nack);
    check(drive.pictures({initial, n, next}) && nacks.size() == first.size() + 1 &&
          positions(*nacks.back(), {q[1].seq}), "B retries after A clears and past A's cutoff");
    drive.send(q[1], 115000);
    const auto* picture = drive.find(Kind::Picture, following);
    check(picture && picture->annexB == annexB({slice(3)}) &&
          drive.events(Kind::Loss).empty(), "B's retry delivers the intact picture without loss");
}

void noRetryAfterOpenTimeout() {
    Drive drive;
    Stream stream;
    drive.start(stream);
    const auto p = stream.fragmentedP(n);
    drive.send(p[0], 10000);
    drive.send(p[2], 28000);
    drive.advance(112000);
    check(drive.events(Kind::Nack).size() == 2, "an expired open picture gets no third NACK");
    check(drive.find(Kind::Loss, n, Reason::OpenTimeout), "the open picture is reported lost at timeout");
}

void expiry() {
    for (bool wholePicture : {false, true}) {
        Drive drive;
        Stream stream;
        drive.start(stream);
        const auto p = stream.picture(n, {slice(1), slice(1, 2)});
        if (wholePicture) drive.send(stream.picture(next, {slice(2)}), 16700);
        else drive.send(p[1], 16700);

        drive.advance(116699);
        check(drive.events(Kind::Loss).empty() && drive.events(Kind::Refresh).empty(), "gap holds until expiry");
        drive.advance(116700);
        const uint32_t gapTs = wholePicture ? next : n;
        check(drive.find(Kind::Loss, gapTs, Reason::SequenceGap) && drive.find(Kind::Refresh, gapTs) &&
              drive.stats().loss[static_cast<size_t>(Reason::SequenceGap)] == 1,
              "an expired gap records loss and requests a keyframe");
        drive.send(p[0], 116701);
        drive.send(stream.picture(following, {slice(3)}), 117000);
        check(drive.pictures({initial}) && drive.find(Kind::Rejected, following, Reason::AwaitingIdr) &&
              drive.stats().filledAfterNack == 0, "late packets and dependent pictures cannot recover the gap");
        drive.send(stream.idr(following + 3000, 1), 118000);
        check(drive.pictures({initial, following + 3000}), "a complete IDR resumes delivery after expiry");
    }
}

void idrPair() {
    for (bool repairBoth : {true, false}) {
        Drive drive;
        Stream stream;
        drive.start(stream);
        const auto a = stream.idr(n);
        const auto b = stream.idr(next, 1);
        drive.send(a[0], 16700);
        drive.send(a[1], 16800);
        drive.send(a[3], 16900);
        drive.send(b[0], 32700);
        drive.send(b[1], 32800);
        drive.send(b[3], 32900);
        check(drive.pictures({initial}) && drive.events(Kind::Loss).empty(), "an incomplete newer IDR cannot bypass");
        if (repairBoth) {
            drive.send(a[2], 56700);
            check(drive.pictures({initial, n}), "the first repaired IDR can release before the second");
        }
        drive.send(b[2], 56800);
        check(drive.stats().filledAfterNack == (repairBoth ? 2u : 1u) && drive.events(Kind::Refresh).empty() &&
              (repairBoth ? (drive.pictures({initial, n, next}) && drive.events(Kind::Loss).empty())
                          : (drive.pictures({initial, next}) && drive.find(Kind::Loss, n, Reason::NewerKeyframe))),
              "a complete newer IDR releases and skips the older IDR only if it is still damaged");
    }
}

void paddingLossBeforeKeyframe() {
    for (bool repair : {true, false}) {
        ReceiverConfig config;
        config.requestRepair = repair;
        Drive drive(config);
        Stream stream;
        drive.start(stream);
        stream.padding(n);   // lost
        drive.send(stream.idr(next, 1), 16700);
        drive.advance(60000);
        check(drive.pictures({initial, next}) && drive.stats().picturesLost == 0 &&
              drive.events(Kind::Refresh).size() == (repair ? 0u : 1u),
              "a lost padding packet before an intact IDR drops no picture");
    }
}

void keyframeCandidate() {
    {
        Drive drive;
        Stream stream;
        drive.start(stream);
        for (const auto ts : {n, next}) {
            const auto damaged = stream.fragmentedP(ts);
            drive.send(damaged[0], 16700 + ts);
            drive.send(damaged[2], 16800 + ts);
        }
        drive.send(stream.picture(following, {slice(3)}), 40000);
        const auto unfinished = stream.fragmentedP(following + 3000);
        drive.send(unfinished[0], 45000);
        const auto laterSlice = slice(4, 2);
        Bytes aggregate{0x78};
        word(aggregate, static_cast<unsigned>(laterSlice.size()));
        aggregate.insert(aggregate.end(), laterSlice.begin(), laterSlice.end());
        drive.send(stream.picture(following + 6000, {slice(4), laterSlice})[1], 49000);
        drive.send(stream.picture(following + 9000, {slice(4), aggregate})[1], 53000);
        drive.send(stream.idr(following + 12000), 57000);
        check(drive.pictures({initial, following + 12000}) && drive.stats().picturesLost == 5 &&
              drive.events(Kind::Loss).size() == 1 && drive.events(Kind::Refresh).empty(),
              "a bypass counts incomplete fragments and missing first slices, skipping a complete dependent picture");
    }
    for (const uint32_t candidate : {200u, 400u}) {
        Drive drive;
        Stream stream;
        drive.send(stream.idr(50), 1000);
        const auto p = stream.fragmentedP(100);
        drive.send(p[0], 16700);
        drive.send(p[2], 16900);
        drive.send(stream.picture(300, {slice(2)}), 25000);
        drive.send(stream.idr(candidate), 33400);
        if (candidate < 300) {
            check(drive.pictures({50}) && drive.events(Kind::Loss).empty(),
                  "an IDR older than a waiting picture cannot bypass it");
        } else {
            check(drive.pictures({50, 400}) && drive.find(Kind::Loss, 100, Reason::NewerKeyframe) &&
                  drive.events(Kind::Refresh).empty(), "an intact IDR newer than all pending media can bypass");
        }
    }

    for (const auto& candidate : {slice(2), slice(0, 0, 1, 1)}) {
        Drive drive;
        Stream stream;
        drive.start(stream);
        const auto p = stream.fragmentedP(n);
        drive.send(p[0], 16700);
        drive.send(p[2], 16900);
        drive.send(stream.picture(next, {setup(), candidate}), 33400);
        check(drive.pictures({initial}) && drive.events(Kind::Loss).empty(),
              "a non-IDR or an IDR with an unresolved PPS cannot skip a gap");
    }

    Drive drive;
    Stream stream;
    drive.start(stream);
    const auto p = stream.picture(n, {sps(), {0x06, 0x05, 0x01, 0x00, 0x80}, setup(), slice(0)});
    drive.send(p[0], 16700);
    drive.send(p[2], 16900);
    drive.send(p[3], 17000);
    drive.advance(19900);
    const auto nacks = drive.events(Kind::Nack);
    check(drive.pictures({initial}) && nacks.size() == 1 && positions(*nacks[0], {p[1].seq}),
          "a same-timestamp IDR suffix with its own setup must wait for its missing SEI");
    drive.send(p[1], 23000);
    check(drive.pictures({initial, n}) && drive.stats().filledAfterNack == 1 && drive.events(Kind::Loss).empty(),
          "the whole IDR releases when its SEI arrives");
}

void sequenceWrap() {
    Drive drive;
    Stream stream(65531);
    drive.start(stream);
    const auto p = stream.fragmentedP(n);
    drive.send(p[2], 16900);
    drive.advance(19900);
    const auto nacks = drive.events(Kind::Nack);
    check(nacks.size() == 1 && positions(*nacks[0], {65535, 0}), "one NACK spans the sequence wrap");
    drive.send(p[0], 25000);
    drive.send(p[1], 25100);
    check(drive.pictures({initial, n}) && drive.stats().filledAfterNack == 2 && drive.events(Kind::Loss).empty(),
          "sequence wrap preserves the repaired picture");

    const std::array<uint16_t, 5> missing{65534, 65535, 0, 1, 25};
    const auto wire = compoundNack(1, mediaSsrc, std::string(32, 'x'), missing);
    constexpr std::array<uint8_t, 20> feedback{
        0x81, 205, 0, 4, 0, 0, 0, 1, 0, 0, 0x12, 0x34, 0xff, 0xfe, 0, 7, 0, 25, 0, 0,
    };
    check(wire && wire->size() == 72 && (*wire)[1] == std::byte{201} && (*wire)[9] == std::byte{202} &&
          std::ranges::equal(std::span(*wire).subspan(52), feedback, {},
                             [](std::byte byte) { return std::to_integer<uint8_t>(byte); }),
          "compound RTCP encodes wrapped and distant sequences as two PID/BLP entries");
    check(!compoundNack(1, mediaSsrc, std::string(32, 'x'), {}) &&
          !compoundNack(mediaSsrc, mediaSsrc, std::string(32, 'x'), missing) &&
          !compoundNack(1, mediaSsrc, "short", missing), "compound NACK validates its sender, CNAME and positions");
}

void sequenceRestart() {
    constexpr uint16_t first = 10000, expected = first + 4;
    struct Restart { uint16_t seq; int64_t at; const char* name; };
    constexpr Restart restarts[] = {
        {expected + 8192, 16700, "forward sequence restart"},
        {expected - 8192, 251300, "backward sequence restart after 250 ms of silence"},
        {65535, 251300, "backward restart confirmation across 65535 to 0"},
    };
    for (const auto& [seq, at, name] : restarts) {
        Drive drive;
        Stream stream(first), restarted(seq);
        drive.start(stream);
        drive.send(restarted.picture(0, {{0x09, 0x10}}), at);
        check(drive.events(Kind::Loss).empty(), "a sequence outlier alone cannot restart");
        const auto idr = restarted.idr(n, 1);
        drive.send(idr[0], at + 100);
        check(drive.find(Kind::Loss, n, Reason::SequenceRestart) && drive.pictures({initial}), name);
        for (size_t i = 1; i < idr.size(); ++i) drive.send(idr[i], at + (int64_t(i) + 1) * 100);
        check(drive.events(Kind::Loss).size() == 1 && drive.pictures({initial, n}), "restart accepts the new IDR");
    }

    for (bool interrupted : {false, true}) {
        Drive drive;
        Stream stream(first), retired(expected - 8192);
        drive.start(stream);
        const auto old = retired.picture(n, {slice(1), slice(1, 2)});
        const int64_t at = interrupted ? 251300 : 251000;
        drive.send(old[0], at);
        if (interrupted) drive.send(rtp(expected + 8192, 0, true, {0x09, 0x10}), at + 100);
        drive.send(old[1], at + 200);
        drive.send(stream.picture(n, {slice(1)}), at + 300);
        check(drive.events(Kind::Loss).empty() && drive.pictures({initial, n}),
              interrupted ? "an intervening outlier breaks a restart pair" : "a live backward burst cannot restart");
    }
}

void padding() {
    for (bool fragmented : {false, true}) {
        Drive drive;
        Stream stream(65531);
        drive.start(stream);
        drive.send(stream.padding(0), 10000);
        drive.send(stream.padding(0), 10100);
        drive.send(stream.picture(n, {slice(1)}), 16700);
        check(drive.pictures({initial, n}) && drive.events(Kind::Loss).empty(),
              "padding between pictures consumes sequence positions across wrap");

        const auto p = fragmented ? stream.fragmentedP(next, 2)
                                  : stream.picture(next, {slice(2), slice(2, 2), slice(2, 4)});
        drive.send(p[0], 33400);
        drive.send(rtp(p[1].seq, next, false, {}, true), 33500);
        check(drive.find(Kind::Loss, next, Reason::Packetization), "padding inside an open picture causes loss");
        drive.send(p[2], 33600);
        check(drive.pictures({initial, n}) && drive.events(Kind::Nack).empty(),
              "padding in place of a slice or FU fragment cannot complete the picture");
    }

    Drive drive;
    Stream stream;
    const auto p = stream.picture(n, {{0x09, 0x10}, {}, setup(), slice(0)});
    drive.send(p[0], 1000);
    drive.send(rtp(p[1].seq, n, true, {}, true), 1100);
    drive.send(p[2], 1200);
    drive.send(p[3], 1300);
    check(drive.pictures({}) && drive.find(Kind::Loss, n, Reason::Packetization) &&
          drive.events(Kind::Refresh).size() == 1, "a lost timestamp cannot restart from a later setup packet");
    drive.send(stream.idr(next), 2000);
    check(drive.pictures({next}), "a new IDR can recover after padding loss");

    Drive blocked;
    Stream pending;
    blocked.start(pending);
    const auto older = pending.fragmentedP(n);
    blocked.send(older[0], 16700);
    blocked.send(older[2], 16900);
    const auto candidate = pending.picture(next, {setup(), slice(0, 0, 1), {}, slice(0, 2, 1)});
    blocked.send(candidate[0], 33400);
    blocked.send(candidate[1], 33500);
    blocked.send(rtp(candidate[2].seq, next, false, {}, true), 33600);
    blocked.send(candidate[3], 33700);
    check(blocked.pictures({initial}) && blocked.events(Kind::Loss).empty(),
          "a newer IDR containing interior padding cannot bypass");
}

void parameterSets() {
    Drive drive;
    Stream stream;
    drive.start(stream);
    drive.send(stream.picture(n, {slice(0, 0, 1)}), 16700);
    const auto* cached = drive.find(Kind::Picture, n);
    check(cached && cached->annexB == annexB({sps(), pps(false), slice(0, 0, 1)}),
          "a later IDR can prepend its cached parameter sets");
    drive.send(stream.picture(next, {setup(true), slice(1)}), 33400);
    check(drive.find(Kind::Loss, next, Reason::ParameterSet) && drive.find(Kind::Refresh, next) &&
          drive.pictures({initial, n}), "a P picture cannot activate changed parameter sets");

    Drive blocked;
    Stream pending;
    blocked.start(pending);
    const auto p = pending.picture(n, {setup(true), slice(0), slice(0, 2)});
    blocked.send(p[1], 16700);
    blocked.send(p[2], 16800);
    blocked.advance(116700);
    check(blocked.find(Kind::Loss, n, Reason::SequenceGap) && blocked.pictures({initial}),
          "an IDR missing its setup packet cannot use stale cached parameter sets");
}

void bounds() {
    {
        Drive drive;
        Stream stream;
        drive.start(stream);
        drive.send(rtp(1604, n, true, slice(1)), 16700);
        std::vector<uint16_t> requested;
        for (int64_t at = 19700; at <= 25700; at += 2000) {
            check(drive.deadline() == at, "feedback batches respect the spacing bound");
            drive.advance(at);
            const auto nacks = drive.events(Kind::Nack);
            if (!nacks.empty()) {
                const auto& batch = nacks.back()->sequences;
                check(!batch.empty() && batch.size() <= 256, "each feedback message is bounded");
                requested.insert(requested.end(), batch.begin(), batch.end());
            }
        }
        check(requested.size() == 1000 && requested.front() == 104 && requested.back() == 1103 &&
              std::adjacent_find(requested.begin(), requested.end(), [](uint16_t a, uint16_t b) {
                  return a + 1 != b;
              }) == requested.end(), "only the first 1000 missing positions are tracked");
    }
    {
        ReceiverConfig config;
        config.retryAfterUs = 4000;
        Drive drive(config);
        Stream stream;
        drive.start(stream);
        drive.send(rtp(404, n, true, slice(1)), 16700);
        drive.advance(21700);
        const auto nacks = drive.events(Kind::Nack);
        check(nacks.size() == 2 && nacks[1]->sequences.size() == 256 &&
              nacks[1]->sequences[0] == 360 && nacks[1]->sequences[43] == 403 && nacks[1]->sequences[44] == 104,
              "first requests precede retries when a feedback batch is full");
    }
    {
        Drive drive;
        Stream stream;
        drive.start(stream);
        for (uint16_t i = 0; i < 32; ++i) {
            drive.send(rtp(static_cast<uint16_t>(105 + i), n + i, true, slice(1)), 10000 + i);
        }
        check(drive.events(Kind::Loss).empty(), "the receiver can hold 32 blocked timestamps");
        drive.send(rtp(137, n + 32, true, slice(1)), 10100);
        check(drive.find(Kind::Loss, n + 32, Reason::ResourceLimit), "pending timestamps are bounded");
    }
}

void adaptiveRepairBudget() {
    struct Sample { int64_t returnUs, budgetUs; };
    constexpr Sample samples[] = {{10000, 100000}, {40000, 200000}, {96000, 300000}};
    for (const auto& [returnUs, budgetUs] : samples) {
        Drive drive;
        Stream stream;
        drive.start(stream);
        const auto p = stream.picture(n, {slice(1), slice(1, 2)});
        drive.send(p[1], 10000);
        drive.send(p[0], 13000 + returnUs);
        check(drive.pictures({initial, n}) && drive.stats().returnEstimateUs == returnUs &&
              drive.stats().repairBudgetUs == budgetUs, "adaptive budget follows measured returns within floor and cap");

        const auto q = stream.fragmentedP(next, 2);
        constexpr int64_t start = 120000;
        drive.send(q[0], start);
        // Expose the gap near expiry. The first NACK fits, but there is no time for a retry and a full return.
        const int64_t retryUs = returnUs + returnUs / 4 + 2000;
        const int64_t seen = start + budgetUs - retryUs - returnUs / 2 - 3000;
        drive.send(q[2], seen);
        const auto priorNacks = drive.events(Kind::Nack).size();
        drive.advance(start + budgetUs - 1);
        check(drive.events(Kind::Nack).size() == priorNacks + 1 && drive.events(Kind::Loss).empty() &&
              drive.deadline() == start + budgetUs, "retry must fit a full return within the oldest picture's budget");
        drive.advance(start + budgetUs);
        check(drive.find(Kind::Loss, next, Reason::OpenTimeout), "open picture expires at its adaptive age limit");
    }

    Drive drive;
    Stream stream;
    drive.start(stream);
    const auto p = stream.picture(n, {slice(1), slice(1, 1), slice(1, 2), slice(1, 3)});
    drive.send(p[1], 10000);
    drive.send(p[3], 10000);
    drive.send(p[2], 53000);
    drive.advance(110000);
    check(drive.stats().repairBudgetUs == 200000 && drive.events(Kind::Loss).empty(),
          "a later fill extends the deadline of an already-blocked picture");
    drive.send(p[0], 130000);
    check(drive.pictures({initial, n}) && !drive.deadline(), "the head gap can fill under the extended budget");
}

void calibrationProbe() {
    Drive drive;
    Stream stream;
    drive.start(stream);
    const auto seed = stream.picture(n, {slice(1), slice(1, 2)});
    drive.send(seed[1], 10000);
    drive.send(seed[0], 14000);
    for (unsigned i = 0; i < 8; ++i) {
        const auto p = stream.picture(next + i * 1500, {slice(i + 2), slice(i + 2, 2)});
        const int64_t seen = 30000 + i * 25000;
        drive.send(p[1], seen);
        drive.send(p[0], seen + 23000);
    }
    check(drive.stats().returnEstimateUs == 1000, "ambiguous retried fills preserve the estimate and arm a probe");

    constexpr uint32_t probeTs = next + 8 * 1500;
    constexpr int64_t seen = 230000, firstNack = seen + 3000;
    const auto p = stream.picture(probeTs, {slice(10), slice(10, 1), slice(10, 2), slice(10, 3), slice(10, 4)});
    drive.send(p[0], seen);
    drive.send(p[2], seen);
    drive.send(p[4], seen);
    drive.advance(firstNack);
    const auto first = drive.events(Kind::Nack);
    check(!first.empty() && positions(*first.back(), {p[1].seq, p[3].seq}), "both fresh holes are requested");
    drive.advance(firstNack + 4000);
    const auto retry = drive.events(Kind::Nack);
    check(retry.size() == first.size() + 1 && positions(*retry.back(), {p[3].seq}),
          "the calibration hole is requested once while the other hole retries");
    drive.send(p[3], firstNack + 10000);
    drive.send(p[1], firstNack + 60000);
    check(drive.stats().returnEstimateUs == 60000 && drive.stats().repairBudgetUs == 300000 &&
          drive.find(Kind::Picture, probeTs) && drive.events(Kind::Loss).empty(),
          "the single-request probe measures a slower return and raises the budget");
}

void duplicates() {
    for (bool conflict : {false, true}) {
        Drive drive;
        Stream stream;
        drive.start(stream);
        const auto p = stream.fragmentedP(n);
        drive.send(p[0], 16700);
        drive.send(p[2], 16900);
        auto copy = p[2];
        if (conflict) copy.wire.back() ^= 1;
        drive.send(copy, 17000);
        if (conflict) {
            check(drive.find(Kind::Loss, n, Reason::ConflictingPacket) && drive.pictures({initial}),
                  "a conflicting pending copy drops the picture");
        } else {
            drive.send(p[0], 17100);
            drive.send(p[1], 25000);
            drive.send(p[1], 25100);
            check(drive.pictures({initial, n}) && drive.stats().filledAfterNack == 1 &&
                  drive.events(Kind::Loss).empty(), "pending and consumed duplicates do not duplicate a repair or picture");
        }
    }
}

void stalledWorker() {
    struct Sample { int64_t arrival, now; };
    constexpr Sample samples[] = {{80000, 80000}, {80000, 150000}, {150000, 150000}};
    for (const auto& [arrival, now] : samples) {
        Drive drive;
        Stream stream;
        drive.start(stream);
        const auto p = stream.fragmentedP(n);
        drive.send(p[0], 10000);
        drive.send(p[2], 26700);
        drive.advance(69700);
        drive.send(p[1], arrival, now);
        const auto* picture = drive.find(Kind::Picture, n);
        if (arrival == 80000) {
            check(picture && drive.stats().filledAfterNack == 1 && drive.events(Kind::Loss).empty(),
                  "a fill that arrives before expiry repairs the picture");
        } else {
            check(!picture && drive.find(Kind::Loss, n, Reason::OpenTimeout) && drive.stats().filledAfterNack == 0,
                  "a fill that arrives after expiry cannot repair the picture");
        }
    }

    {
        Drive drive;
        Stream stream;
        drive.start(stream);
        const auto p = stream.fragmentedP(n);
        drive.send(p[0], 16700);
        drive.send(p[1], 16800, 200000);
        drive.send(p[2], 16900, 200000);
        const auto q = stream.fragmentedP(next, 2);
        drive.send(q[0], 33400, 200000);
        drive.send(q[1], 33500, 200000);
        drive.send(q[2], 33600, 200000);
        check(drive.pictures({initial, n, next}) && drive.events(Kind::Loss).empty() &&
              drive.events(Kind::Refresh).empty() && drive.events(Kind::Nack).empty(),
              "a stalled worker delivers intact pictures without loss or feedback");
    }
    {
        Drive drive;
        Stream stream;
        drive.start(stream);
        stream.padding(n);   // lost
        for (const auto& packet : stream.idr(next, 1)) drive.send(packet, 16700, 80000);
        check(drive.pictures({initial, next}) && drive.events(Kind::Refresh).empty(),
              "a late worker releases a complete keyframe behind a gap at once");
    }
    {
        Drive drive;
        Stream stream;
        drive.start(stream);
        drive.send(stream.fragmentedP(n)[2], 16700, 150000);
        check(drive.events(Kind::Nack).empty(), "a late worker does not request packets past their repair budget");
    }

    Drive drive;
    Stream stream;
    drive.start(stream);
    const auto p = stream.fragmentedP(n);
    drive.send(p[0], 16700);
    drive.send(p[2], 16900);
    drive.send(p[1], 18000, 25000);
    check(drive.pictures({initial, n}) && drive.events(Kind::Nack).size() == 1 &&
          drive.stats().filledAfterNack == 0 && drive.stats().returnEstimateUs == 0,
          "a queued fill that predates the NACK does not count as a repair");
}

void passive() {
    ReceiverConfig config;
    config.requestRepair = false;
    Drive drive(config);
    Stream stream;
    drive.start(stream);
    const auto p = stream.picture(n, {slice(1), slice(1, 2)});
    drive.send(p[1], 16700);
    check(drive.deadline() == 19700, "without negotiated repair only the reorder grace applies to gaps");
    drive.advance(19700);
    check(drive.find(Kind::Loss, n, Reason::SequenceGap) && drive.events(Kind::Nack).empty(),
          "passive reorder expires with no feedback");
}

void passiveReorderGrace() {
    ReceiverConfig config;
    config.requestRepair = false;
    Drive drive(config);
    Stream stream;
    drive.start(stream);
    const auto p = stream.fragmentedP(n);
    drive.send(p[0], 10000);
    drive.send(p[2], 16000);
    check(drive.deadline() == 19000, "passive grace starts when the gap is discovered");
    drive.send(p[1], 18000);
    const auto* picture = drive.find(Kind::Picture, n);
    check(picture && picture->annexB == annexB({slice(1)}) && drive.events(Kind::Loss).empty() &&
          drive.events(Kind::Nack).empty(), "passive reorder delivers the intact picture without loss or NACK");
}

void repairCountersAcrossSourceChange() {
    using namespace std::chrono_literals;
    ReceiverConfig config;
    config.maxRequests = 1;
    config.repairBudgetUs = 500000;
    std::mutex acceptedMutex;
    std::vector<std::pair<uint8_t, uint32_t>> accepted;
    ReceiverTrack track(config, [](ReceiverEvent&&) {}, {}, [&](uint8_t pt, uint32_t ssrc) {
        std::lock_guard lock(acceptedMutex);
        accepted.emplace_back(pt, ssrc);
    });
    const auto send = [&](const Packet& packet, uint8_t source) {
        auto wire = packet.wire;
        wire[11] = source;
        const auto* bytes = reinterpret_cast<const std::byte*>(wire.data());
        rtc::message_vector messages{rtc::make_message(bytes, bytes + wire.size())};
        track.incoming(messages, [](rtc::message_ptr) {});
    };
    const auto waitFor = [&](const auto& ready) {
        const auto deadline = std::chrono::steady_clock::now() + 1s;
        do {
            if (ready(track.stats())) return true;
            std::this_thread::sleep_for(1ms);
        } while (std::chrono::steady_clock::now() < deadline);
        return false;
    };
    const auto start = [&](Stream& stream, uint8_t source) {
        for (const auto& packet : stream.picture(0, {{0x09, 0x10}})) send(packet, source);
        for (const auto& packet : stream.idr(initial)) send(packet, source);
    };
    const auto fill = [&](Stream& stream, uint8_t source, uint64_t requests) {
        const auto picture = stream.fragmentedP(n);
        send(picture[0], source);
        send(picture[2], source);
        if (!waitFor([&](const TrackStats& stats) { return stats.nackSends == requests; })) return false;
        send(picture[1], source);
        return waitFor([&](const TrackStats& stats) {
            return stats.receiver.filledAfterNack == requests;
        });
    };

    Stream first;
    start(first, 1);
    const bool firstFilled = fill(first, 1, 1);
    std::this_thread::sleep_for(500ms);   // Source confirmation requires 500 ms of silence from the old source.
    Stream second;
    start(second, 2);
    const bool changed = waitFor([](const TrackStats& stats) {
        return stats.receiver.loss[static_cast<size_t>(Reason::SourceChange)] == 1;
    });
    const auto afterChange = track.stats();
    const bool secondFilled = fill(second, 2, 2);
    check(firstFilled && changed && afterChange.receiver.filledAfterNack == 1 &&
          afterChange.nackSends == 1 && afterChange.nackSendFailures == 0 && secondFilled,
          "one send and fill survive the source change, then both reach two");
    std::lock_guard lock(acceptedMutex);
    check(accepted == std::vector<std::pair<uint8_t, uint32_t>>{{102, 0x1201}, {102, 0x1202}},
          "source acceptance reports the initial bind and confirmed change in order");
}

void rtxSourceChange() {
    constexpr uint8_t mediaPt = 102, rtxPt = 103, otherMediaPt = 104, otherRtxPt = 105;
    constexpr uint8_t mediaA = 0x34, mediaB = 0x35, rtxA = 0x44, rtxB = 0x45;
    RtxNormalizer normalizer({{rtxPt, mediaPt}, {otherRtxPt, otherMediaPt}});
    const auto send = [&](Packet packet, uint8_t source, uint8_t pt) {
        packet.wire[1] = uint8_t((packet.wire[1] & 0x80) | pt);
        packet.wire[11] = source;
        const auto* bytes = reinterpret_cast<const std::byte*>(packet.wire.data());
        rtc::message_vector messages{rtc::make_message(bytes, bytes + packet.wire.size())};
        normalizer.incoming(messages, {});
        return messages;
    };
    const auto primary = rtp(0x0123, n, true, {0x65});
    const auto repair = rtp(500, n, true, {0x01, 0x23, 0x65});
    const auto rewritesTo = [&](uint8_t source, uint8_t media) {
        const auto messages = send(repair, source, rtxPt);
        auto expected = primary.wire;
        expected[11] = media;
        return messages.size() == 1 && std::ranges::equal(*messages.front(), expected, {},
            [](std::byte b) { return std::to_integer<uint8_t>(b); });
    };
    const auto sendReport = [&](uint8_t source) {
        rtc::binary report(28);
        report[0] = std::byte{0x80};
        report[1] = std::byte{200};
        report[3] = std::byte{6};
        report[6] = std::byte{0x12};
        report[7] = std::byte{source};
        rtc::message_vector reports{rtc::make_message(std::move(report), rtc::Message::Control)};
        normalizer.incoming(reports, {});
        return reports.size();
    };

    check(send(repair, rtxB, rtxPt).empty(),
          "RTX without an accepted media source is dropped");
    check(sendReport(rtxB) == 1,
          "sender report passes before media source acceptance");
    normalizer.follow(mediaPt, 0x1200 | mediaA);
    check(send(rtp(499, n, false, {}, true), rtxB, rtxPt).empty(),
          "RTX padding probe is ignored before binding");
    auto malformed = repair;
    malformed.wire[0] |= 0x10;   // The extension flag requires a four-byte header.
    check(send(malformed, rtxB, rtxPt).empty(),
          "malformed RTX is ignored before binding");
    check(send(repair, rtxB, otherRtxPt).empty(),
          "RTX for a different media payload type is dropped");
    check(send(rtp(500, n, true, {0x01, 0x23}), rtxB, rtxPt).empty(),
          "RTX carrying only the original sequence cannot establish the binding");
    check(rewritesTo(rtxA, mediaA), "RTX restores the accepted primary SSRC and sequence");
    check(send(repair, rtxB, rtxPt).empty(),
          "valid RTX from a different SSRC cannot replace the binding");
    check(send(primary, mediaB, mediaPt).size() == 1 && rewritesTo(rtxA, mediaA),
          "unconfirmed primary leaves RTX bound to the accepted source");

    normalizer.follow(mediaPt, 0x1200 | mediaB);
    check(send(repair, rtxA, rtxPt).empty(),
          "late RTX from the old source is dropped");
    check(send(repair, rtxB, rtxPt).empty(),
          "RTX from a new SSRC is dropped after source change");
    check(sendReport(mediaA) == 0,
          "sender report from the old primary is dropped");
    check(sendReport(mediaB) == 1,
          "sender report from the accepted primary passes");
}

} // namespace

int main() {
    clean();
    reorder();
    timelyRepair();
    multiHole();
    retryExhaustion();
    overlappingRepair();
    noRetryAfterOpenTimeout();
    expiry();
    idrPair();
    keyframeCandidate();
    paddingLossBeforeKeyframe();
    sequenceWrap();
    sequenceRestart();
    padding();
    parameterSets();
    bounds();
    adaptiveRepairBudget();
    calibrationProbe();
    duplicates();
    stalledWorker();
    passive();
    passiveReorderGrace();
    rtxSourceChange();
    repairCountersAcrossSourceChange();
    std::printf("Xbox receiver tests: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
