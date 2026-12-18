// SPDX-License-Identifier: GPL-3.0-only
// H.264 access-unit assembly and deadline-bound RTP repair.
#include "veyra/xbox/rx/Receiver.h"
#include "RtpPayload.h"
#include <algorithm>
#include <array>
#include <iterator>
#include <limits>
#include <map>
#include <set>
#include <tuple>
#include <utility>

namespace veyra::xbox::rx {
namespace {
using Bytes = std::span<const uint8_t>;
using Events = std::vector<ReceiverEvent>;
using Kind = ReceiverEvent::Kind;
using Reason = ReceiverEvent::Reason;
constexpr size_t maxAu = 4 * 1024 * 1024, maxPending = 6 * 1024 * 1024;
constexpr size_t maxCorePayload = 8 * 1024 * 1024, maxCachedSetup = 64 * 1024;
constexpr int64_t seqWindow = 4096;
// Backward sequence jumps require silence before the receiver accepts a restart.
constexpr int64_t restartSilenceUs = 250000;
constexpr size_t maxSetsBytes = 4096, maxNals = 2048, maxTimestamps = 32;
constexpr size_t maxHoles = 1000;            // tracked (requestable) missing positions
constexpr size_t maxNackPositions = 256;     // per feedback message
constexpr size_t maxVerdicts = 8;            // bypass candidate verdicts kept
constexpr int64_t nackSpacingUs = 2000;      // feedback rate bound
constexpr int64_t reorderGraceUs = 3000;     // wait before requesting a missing position
constexpr int64_t repairBudgetMaxUs = 300000; // adaptive age limit cap, raised by a higher floor
constexpr int64_t passiveOpenUs = 100000;    // open-picture limit without repair
constexpr unsigned ambiguousFillsForProbe = 8;
constexpr int64_t budgetPerReturn = 5;

uint16_t read16(Bytes p, size_t off) { return uint16_t((unsigned(p[off]) << 8) | p[off + 1]); }
uint32_t read32(Bytes p, size_t off) {
    return (uint32_t(read16(p, off)) << 16) | read16(p, off + 2);
}
struct WirePacket {
    uint32_t ssrc, ts;
    uint16_t seq;
    bool marker;
    Bytes payload;
};
std::optional<WirePacket> parseRtp(Bytes raw, uint8_t pt) {
    if (raw.size() > 65535) return {};
    const auto payload = rtpPayload(raw);
    if (!payload || (raw[1] & 127) != pt) return {};
    return WirePacket{read32(raw, 8), read32(raw, 4), read16(raw, 2), bool(raw[1] & 128),
                      *payload};
}

// Header fields only. The codec validates slice data; this reader identifies
// picture boundaries and the parameter-set chain for a progressive AVC picture.
class Bits {
public:
    explicit Bits(Bytes bytes) : bytes_(bytes) {}
    unsigned read(unsigned count) {
        unsigned result = 0;
        for (unsigned i = 0; i < count && ok_; ++i) {
            if (!left_) {
                if (offset_ >= bytes_.size()) { ok_ = false; break; }
                current_ = bytes_[offset_++];
                if (zeros_ == 2 && current_ == 3) {
                    if (offset_ >= bytes_.size() || bytes_[offset_] > 3) { ok_ = false; break; }
                    current_ = bytes_[offset_++];
                    zeros_ = 0;
                }
                zeros_ = current_ == 0 ? std::min(2u, zeros_ + 1) : 0;
                left_ = 8;
            }
            result = (result << 1) | ((current_ >> --left_) & 1);
        }
        return result;
    }
    unsigned ue() {
        unsigned prefix = 0;
        while (ok_ && !read(1)) {
            if (++prefix >= 31) { ok_ = false; return 0; }
        }
        return ok_ ? ((1u << prefix) - 1 + read(prefix)) : 0;
    }
    int se() {
        const auto n = ue();
        return n & 1 ? int(n / 2 + 1) : -int(n / 2);
    }
    bool ok() const { return ok_; }
private:
    Bytes bytes_;
    size_t offset_ = 0;
    unsigned current_ = 0, left_ = 0, zeros_ = 0;
    bool ok_ = true;
};
struct Sps {
    unsigned id, frameBits, pocType, pocBits, mbs;
    bool fixedDelta;
    std::vector<uint8_t> bytes;
};
struct Pps {
    unsigned id, sps;
    bool bottomPoc;
    std::vector<uint8_t> bytes;
};
std::optional<Sps> parseSps(Bytes nal) {
    if (nal.size() > maxSetsBytes) return {};
    Bits b(nal.subspan(1));
    const auto profile = b.read(8);
    b.read(16);
    Sps s{};
    s.id = b.ue();
    if (s.id >= 32) return {};
    if (profile == 100) {
        // Supported high-profile form: 8-bit 4:2:0, standard scaling lists.
        if (b.ue() != 1 || b.ue() != 0 || b.ue() != 0) return {};
        b.read(1);
        if (b.read(1)) return {};
    } else if (profile != 66 && profile != 77 && profile != 88) return {};
    const auto frameMinus4 = b.ue();
    if (frameMinus4 > 12) return {};
    s.frameBits = frameMinus4 + 4;
    s.pocType = b.ue();
    if (s.pocType == 0) {
        const auto pocMinus4 = b.ue();
        if (pocMinus4 > 12) return {};
        s.pocBits = pocMinus4 + 4;
    } else if (s.pocType == 1) {
        s.fixedDelta = b.read(1) != 0;
        b.se(); b.se();
        const auto n = b.ue();
        if (n > 255) return {};
        for (unsigned i = 0; i < n; ++i) b.se();
    } else if (s.pocType != 2) return {};
    if (b.ue() > 16) return {};
    b.read(1);
    const auto maxX = b.ue(), maxY = b.ue();
    if (!b.read(1) || maxX >= 256 || maxY >= 256 || !b.ok()) return {};
    s.mbs = (maxX + 1) * (maxY + 1);
    return s;
}
std::optional<Pps> parsePps(Bytes nal) {
    if (nal.size() > maxSetsBytes) return {};
    Bits b(nal.subspan(1));
    Pps p{};
    p.id = b.ue();
    p.sps = b.ue();
    if (p.id >= 256 || p.sps >= 32) return {};
    b.read(1);
    p.bottomPoc = b.read(1) != 0;
    if (b.ue() != 0) return {}; // Flexible macroblock ordering is unsupported.
    b.ue(); b.ue(); b.read(1); b.read(2); b.se(); b.se(); b.se(); b.read(1); b.read(1);
    if (b.read(1) || !b.ok()) return {}; // Redundant coded slices are unsupported.
    return p;
}
struct PictureKey {
    unsigned pps, frameNum, idrId, poc;
    int delta0, delta1;
    bool idr, reference;
    bool operator==(const PictureKey&) const = default;
};
struct Sets {
    std::array<std::optional<Sps>, 32> sps{};
    std::array<std::optional<Pps>, 256> pps{};
};
Reason slice(Bytes nal, const Sets& sets, PictureKey& k, unsigned& firstMb) {
    Bits b(nal.subspan(1));
    firstMb = b.ue();
    const auto sliceType = b.ue();
    k.pps = b.ue();
    if (!b.ok() || sliceType > 9 || k.pps >= sets.pps.size()) return Reason::SliceHeader;
    if (!sets.pps[k.pps]) return Reason::ParameterSet;
    const auto& p = *sets.pps[k.pps];
    if (!sets.sps[p.sps]) return Reason::ParameterSet;
    const auto& s = *sets.sps[p.sps];
    k.frameNum = b.read(s.frameBits);
    k.idr = (nal[0] & 31) == 5;
    k.reference = (nal[0] & 0x60) != 0;
    if (k.idr) {
        if (!k.reference || k.frameNum || (sliceType % 5 != 2 && sliceType % 5 != 4)) return Reason::SliceHeader;
        k.idrId = b.ue();
        if (k.idrId > 65535) return Reason::SliceHeader;
    }
    if (s.pocType == 0) {
        k.poc = b.read(s.pocBits);
        if (p.bottomPoc) k.delta1 = b.se();
    } else if (s.pocType == 1 && !s.fixedDelta) {
        k.delta0 = b.se();
        if (p.bottomPoc) k.delta1 = b.se();
    }
    return firstMb < s.mbs && b.ok() ? Reason::None : Reason::SliceHeader;
}

struct Unit {
    uint32_t ts;
    int64_t arrival;
    std::vector<uint8_t> data;
    std::vector<size_t> offsets;
    unsigned fragment = 0;
    bool limitHit = false;
    size_t allowance = maxAu;
    bool fit(size_t extra) {
        const size_t needed = data.size() + extra;
        const bool grow = needed > data.capacity();
        // During vector growth, both old and new allocations briefly contain
        // the old bytes. Capacity beyond data.size() has no encoded payload.
        const size_t peak = grow ? std::max(needed, data.size() * 2) : needed;
        if (needed > maxAu || peak > allowance) { limitHit = true; return false; }
        if (grow) {
            const size_t target = std::max(needed, data.capacity() * 2);
            data.reserve(target >= maxAu / 2 ? maxAu : target);
        }
        return true;
    }
    bool prependSetup(const Sps& s, const Pps& p) {
        const size_t prefix = s.bytes.size() + p.bytes.size() + 8;
        if (!fit(prefix)) return false;
        const auto old = data.size();
        data.resize(old + prefix);
        std::move_backward(data.begin(), data.begin() + old, data.end());
        auto pos = data.begin();
        constexpr uint8_t separator[] = {0,0,0,1};
        for (const auto* bytes : {&s.bytes, &p.bytes}) {
            pos = std::copy(std::begin(separator), std::end(separator), pos);
            pos = std::copy(bytes->begin(), bytes->end(), pos);
        }
        return true;
    }
    bool startNal(uint8_t header) {
        if ((header & 128) || !(header & 31) || (header & 31) >= 24) return false;
        if (offsets.size() >= maxNals) { limitHit = true; return false; }
        if (!fit(5)) return false;
        offsets.push_back(data.size() + 4);
        data.insert(data.end(), {0, 0, 0, 1, header});
        return true;
    }
    bool append(Bytes bytes) {
        if (!fit(bytes.size())) return false;
        data.insert(data.end(), bytes.begin(), bytes.end());
        return true;
    }
    bool single(Bytes nal) { return !nal.empty() && startNal(nal[0]) && append(nal.subspan(1)); }
    bool ingest(Bytes p) {
        if (p.empty()) return true;
        if (p[0] & 128) return false;
        const auto type = p[0] & 31;
        if (type == 28) {
            if (p.size() < 2) return false;
            const unsigned h = p[1], header = (p[0] & 0x60) | (h & 31);
            if (h & 128) {
                if ((h & 64) || fragment || !startNal(uint8_t(header))) return false;
                fragment = header;
            } else if (!fragment || fragment != header) return false;
            if (h & 64) fragment = 0;
            return append(p.subspan(2));
        }
        if (fragment) return false;
        if (type != 24) return single(p);
        size_t pos = 1;
        if (p.size() == pos) return false;
        while (pos < p.size()) {
            if (p.size() - pos < 2) return false;
            const size_t n = read16(p, pos);
            pos += 2;
            if (n > p.size() - pos || !single(p.subspan(pos, n))) return false;
            pos += n;
        }
        return true;
    }
    Bytes nal(size_t i) const {
        const auto end = i + 1 < offsets.size() ? offsets[i + 1] - 4 : data.size();
        return Bytes(data).subspan(offsets[i], end - offsets[i]);
    }
};

// A contiguous timestamp transition can delimit an AU if the next packet also
// starts a new picture or contains its leading setup. Inspect only the first
// NAL in an aggregate. A continuation fragment cannot establish a boundary.
enum class PacketLead { Other, Setup, FirstSlice, Continuation };
PacketLead packetLead(Bytes payload) {
    if (payload.empty() || (payload[0] & 128)) return PacketLead::Other;
    auto type = unsigned(payload[0] & 31);
    if (type == 24) {
        if (payload.size() < 4) return PacketLead::Other;
        const auto length = read16(payload, 1);
        if (!length || length > payload.size() - 3) return PacketLead::Other;
        payload = payload.subspan(3, length);
        if (payload[0] & 128) return PacketLead::Other;
        type = payload[0] & 31;
        if (type >= 24) return PacketLead::Other;
    }
    if (type == 28) {
        if (payload.size() < 2) return PacketLead::Other;
        if (!(payload[1] & 0x80)) return PacketLead::Continuation;
        if (payload.size() < 3 || (payload[1] & 0x40)) return PacketLead::Other;
        type = payload[1] & 31;
        payload = payload.subspan(1);
    }
    if (payload.size() < 2) return PacketLead::Other;
    if (type == 7 || type == 8 || type == 9) return PacketLead::Setup;
    // Exp-Golomb value zero is the single leading one bit.
    if (type == 1 || type == 5) return payload[1] & 128 ? PacketLead::FirstSlice : PacketLead::Continuation;
    return PacketLead::Other;
}
bool startsAccessUnit(Bytes payload, bool leadingSetupOnly = false) {
    const auto lead = packetLead(payload);
    return lead == PacketLead::Setup || (!leadingSetupOnly && lead == PacketLead::FirstSlice);
}
// Without touching receiver state: is this assembled AU a complete IDR picture that resolves its own
// SPS and PPS (an empty parameter-set cache), with slices starting at macroblock zero and increasing?
bool verifiedKeyframe(const Unit& u) {
    if (u.fragment || u.limitHit) return false;
    Sets local;
    std::optional<PictureKey> identity;
    unsigned lastMb = 0;
    size_t setupBytes = 0;   // finish() installs the sets into a cache limited to maxCachedSetup
    for (size_t i = 0; i < u.offsets.size(); ++i) {
        const Bytes nal = u.nal(i);
        switch (nal[0] & 31) {
        case 7: {
            if (identity) return false;
            auto parsed = parseSps(nal);
            if (!parsed || (setupBytes += nal.size()) > maxCachedSetup) return false;
            local.sps[parsed->id] = std::move(*parsed);
            break;
        }
        case 8: {
            if (identity) return false;
            auto parsed = parsePps(nal);
            if (!parsed || (setupBytes += nal.size()) > maxCachedSetup) return false;
            local.pps[parsed->id] = std::move(*parsed);
            break;
        }
        case 1: case 5: {
            PictureKey key{};
            unsigned firstMb;
            if (slice(nal, local, key, firstMb) != Reason::None) return false;
            if (identity ? (*identity != key || firstMb <= lastMb) : firstMb != 0) return false;
            lastMb = firstMb;
            identity = key;
            break;
        }
        case 6: case 9:
            if (identity) return false;
            break;
        case 10: case 11: case 12:
            break;
        default:
            return false;
        }
    }
    return identity && identity->idr;
}
} // namespace

const char* reasonName(ReceiverEvent::Reason reason) {
    static constexpr const char* names[] = {
        "None", "SequenceGap", "OpenTimeout", "Packetization", "PictureBoundary", "ParameterSet",
        "SliceHeader", "UnsupportedNal", "AwaitingIdr", "ResourceLimit", "ConflictingPacket",
        "SequenceRestart", "SourceChange", "IngressOverflow", "NewerKeyframe",
    };
    static_assert(std::size(names) == ReceiverEvent::reasonCount);
    const auto index = static_cast<size_t>(reason);
    return index < std::size(names) ? names[index] : "?";
}

struct Receiver::Impl {
    struct Packet {
        uint32_t ts;
        int64_t arrival;
        bool marker;
        std::vector<uint8_t> bytes;
    };
    struct Hole {
        int64_t seen;
        int64_t ownerStart;   // oldest waiting picture's start, refreshed when a gap reaches the head
        int64_t firstNack = 0, secondNack = 0, lastNack = 0;
        int nacks = 0;
        bool retired = false, probe = false;
    };
    struct Probe { int64_t seq, requested; };
    struct RestartCandidate { uint16_t seq; bool backward; };
    ReceiverConfig config;
    ReceiverStats counters;
    std::optional<uint32_t> source;
    std::optional<int64_t> expected, highest, gapSince, lastNack, lastAcceptedArrival;
    std::optional<RestartCandidate> restartCandidate;
    std::optional<Unit> unit;
    std::map<int64_t, Packet> pending;
    std::map<uint32_t, size_t> pendingTimestamps;
    std::map<int64_t, Hole> holes;
    size_t pendingBytes = 0, currentPacketBytes = 0, cacheBytes = 0, outgoingBytes = 0;
    Sets sets;
    int64_t fillEstimateUs = 0;   // smoothed time from a hole's first request to its fill
    unsigned ambiguousFills = 0;
    std::optional<Probe> probe;   // can outlive the gap that exposed it
    bool probeArmed = false;
    // Verdicts of complete bypass candidates (start, end, verdict): complete runs in `pending` never change.
    std::vector<std::tuple<int64_t, int64_t, bool>> candidateVerdicts;
    std::optional<uint32_t> lastPictureTs;   // timestamp of the last picture whose consumption began
    std::optional<uint32_t> rejectedTs;      // an open picture declared lost: it may not restart under that timestamp
    // Until a marked end, only a packet leading with SPS/PPS/AUD can start a picture (also at cold start).
    bool discardToMarker = true, playing = false, setupChanged = false;
    std::optional<unsigned> activePps;

    explicit Impl(ReceiverConfig cfg) : config(cfg) {
        config.repairBudgetUs = std::clamp<int64_t>(cfg.repairBudgetUs, reorderGraceUs + 1, 500000);
        config.retryAfterUs = std::clamp<int64_t>(cfg.retryAfterUs, 0, config.repairBudgetUs);
        config.maxRequests = std::clamp(cfg.maxRequests, 1, 16);
        if (cfg.ssrc) source = cfg.ssrc;
    }
    int64_t effectiveBudget() const {
        const auto cap = std::max(config.repairBudgetUs, repairBudgetMaxUs);
        return fillEstimateUs > cap / budgetPerReturn ? cap : std::max(config.repairBudgetUs, budgetPerReturn * fillEstimateUs);
    }
    int64_t openLimit() const { return config.requestRepair ? effectiveBudget() : passiveOpenUs; }
    int64_t gapDeadline() const {
        if (config.requestRepair) return due(*gapSince, effectiveBudget());
        const auto head = holes.find(*expected);
        return due(head == holes.end() ? *gapSince : head->second.seen, reorderGraceUs);
    }
    int64_t retryDelay() const {
        if (config.retryAfterUs) return config.retryAfterUs;
        if (fillEstimateUs) {
            const auto budget = effectiveBudget();
            return std::min(budget, std::max<int64_t>(4000, due(fillEstimateUs, fillEstimateUs / 4 + 2000)));
        }
        return std::clamp<int64_t>(config.repairBudgetUs / 2, 10000, 40000);
    }
    ReceiverEvent event(Kind kind, std::optional<uint32_t> ts) const {
        ReceiverEvent e{};
        e.kind = kind;
        e.rtpTimestamp = ts.value_or(0);
        e.hasRtpTimestamp = ts.has_value();
        e.ssrc = source.value_or(0);
        return e;
    }
    ReceiverEvent failure(Kind kind, std::optional<uint32_t> ts, Reason reason) {
        auto e = event(kind, ts);
        e.reason = reason;
        if (kind == Kind::Loss) ++counters.loss[static_cast<size_t>(reason)];
        if (kind == Kind::Loss && ts && reason != Reason::SequenceRestart) ++counters.picturesLost;
        return e;
    }
    size_t outsideUnit() const { return pendingBytes + currentPacketBytes + cacheBytes + outgoingBytes; }
    bool canCopy(size_t extra) const {
        return outsideUnit() + (unit ? unit->data.size() : 0) + extra <= maxCorePayload;
    }
    void budgetUnit() {
        unit->allowance = maxCorePayload - outsideUnit();
    }
    template<class T>
    bool install(std::optional<T>& dest, T parsed, Bytes nal, bool active) {
        if (dest && std::equal(nal.begin(), nal.end(), dest->bytes.begin(), dest->bytes.end())) return true;
        const size_t previous = dest ? dest->bytes.size() : 0;
        if (cacheBytes - previous + nal.size() > maxCachedSetup || !canCopy(nal.size())) return false;
        parsed.bytes.assign(nal.begin(), nal.end());
        if (dest && active) setupChanged = true;
        dest = std::move(parsed);
        cacheBytes = cacheBytes - previous + nal.size();
        return true;
    }
    // The session owns request spacing (one owner for keyframe requests).
    void refresh(Events& out, std::optional<uint32_t> ts) { out.push_back(event(Kind::Refresh, ts)); }
    void loss(Events& out, std::optional<uint32_t> ts, Reason reason, bool requestRefresh = true) {
        out.push_back(failure(Kind::Loss, ts, reason));
        playing = false;
        activePps.reset();
        setupChanged = false;
        sets = {};          // an unexplained loss can hide a changed parameter set with the same ID
        cacheBytes = 0;
        if (requestRefresh) refresh(out, ts);
    }
    // The open picture is being declared lost: a later packet of its timestamp (even a fresh SPS) may not
    // restart it, so the receiver never reports Loss(T) and then Picture(T).
    void rejectOpen() { if (unit) rejectedTs = unit->ts; }
    void endUnit() {
        unit.reset();
        gapSince.reset();
    }
    void shed(Events& out, std::optional<uint32_t> ts, int64_t seq, Reason reason) {
        loss(out, ts, reason);
        endUnit();
        pending.clear();
        pendingTimestamps.clear();
        holes.clear();
        clearProbe();
        probeArmed = false;
        candidateVerdicts.clear();
        pendingBytes = 0;
        expected = seq;
        highest = seq - 1;
        discardToMarker = true;
    }
    Reason awaitingIdr(Events& out, uint32_t ts) {
        out.push_back(failure(Kind::Rejected, ts, Reason::AwaitingIdr));
        refresh(out, ts);
        return Reason::None;
    }
    Reason finish(Events& out) {
        auto& u = *unit;
        if (u.fragment) return Reason::Packetization;
        std::optional<PictureKey> identity;
        std::array<bool, 32> inbandSps{};
        std::array<bool, 256> inbandPps{};
        unsigned lastMb = 0;
        for (size_t i = 0; i < u.offsets.size(); ++i) {
            const Bytes nal = u.nal(i);
            switch (nal[0] & 31) {
            case 7: {
                if (identity) return Reason::PictureBoundary;
                auto s = parseSps(nal);
                if (!s) return Reason::ParameterSet;
                const auto id = s->id;
                const bool active = playing && activePps && sets.pps[*activePps]->sps == id;
                if (!install(sets.sps[id], std::move(*s), nal, active)) return Reason::ResourceLimit;
                inbandSps[id] = true;
                break;
            }
            case 8: {
                if (identity) return Reason::PictureBoundary;
                auto p = parsePps(nal);
                if (!p) return Reason::ParameterSet;
                const auto id = p->id;
                if (!install(sets.pps[id], std::move(*p), nal, playing && activePps == id)) return Reason::ResourceLimit;
                inbandPps[id] = true;
                break;
            }
            case 1: case 5: {
                PictureKey key{};
                unsigned firstMb;
                if (auto reason = slice(nal, sets, key, firstMb); reason != Reason::None) {
                    // While waiting for a keyframe, a non-IDR picture whose sets were dropped is simply early.
                    if (reason == Reason::ParameterSet && !playing && (nal[0] & 31) == 1) return awaitingIdr(out, u.ts);
                    return reason;
                }
                if (identity ? (*identity != key || firstMb <= lastMb) : firstMb != 0) return Reason::PictureBoundary;
                lastMb = firstMb;
                identity = key;
                break;
            }
            case 6: case 9:
                if (identity) return Reason::PictureBoundary;
                break;
            case 10: case 11: case 12:
                break;
            default:
                return Reason::UnsupportedNal; // Data partitions, MVC/SVC and auxiliary pictures need separate support.
            }
        }
        if (!identity) return Reason::None; // Parameter-set-only AU or non-VCL packet.
        const auto& k = *identity;
        if (!k.idr && !playing) return awaitingIdr(out, u.ts);
        if (!k.idr && (setupChanged || activePps != k.pps)) {
            out.push_back(failure(Kind::Loss, u.ts, Reason::ParameterSet));
            playing = false;
            refresh(out, u.ts);
            return Reason::None;
        }
        auto e = event(Kind::Picture, u.ts);
        const auto& p = *sets.pps[k.pps];
        if (k.idr && !(inbandSps[p.sps] && inbandPps[p.id])) {
            // Independent IDR decoding after a decoder flush can need cached
            // parameter sets. Reissue both in dependency order at the start.
            const auto& s = *sets.sps[p.sps];
            budgetUnit();
            if (!u.prependSetup(s, p)) return Reason::ResourceLimit;
        }
        outgoingBytes += u.data.size();
        e.annexB = std::move(u.data);
        playing = true;
        setupChanged = false;
        activePps = k.pps;
        out.push_back(std::move(e));
        return Reason::None;
    }
    void consume(Events& out, const Packet& p, int64_t now) {
        // Ignore the timestamp and marker on an empty RTP packet. An empty position inside an open
        // picture cannot certify that nothing was there: inside a fragmented NAL RFC 6184 requires
        // consecutive packets, and between two slices a whole slice could be missing with the
        // remaining slice headers still in order. Between pictures it is harmless.
        if (p.bytes.empty()) {
            if (unit) {
                rejectOpen();
                loss(out, unit->ts, Reason::Packetization);
                endUnit();
                discardToMarker = true;
            }
            return;
        }
        if (rejectedTs && p.ts != *rejectedTs) rejectedTs.reset();
        if (discardToMarker) {
            // After an established stream loses a range, a fresh leading
            // AUD/SPS/PPS can delimit a new AU. All old setup was invalidated.
            // A lone first slice after the gap cannot re-establish setup, nor can the rejected picture.
            if (!startsAccessUnit(p.bytes, true) || (rejectedTs && p.ts == *rejectedTs)) {
                if (p.marker) discardToMarker = false;
                return;
            }
            discardToMarker = false;
        }
        if (unit && unit->ts != p.ts) {
            const auto reason = startsAccessUnit(p.bytes) ? finish(out) : Reason::PictureBoundary;
            if (reason != Reason::None) { rejectOpen(); loss(out, unit->ts, reason); }
            endUnit();
        }
        if (now >= due(p.arrival, openLimit())) {
            rejectedTs = p.ts;
            loss(out, p.ts, Reason::OpenTimeout);
            endUnit();
            discardToMarker = !p.marker;
            return;
        }
        if (!unit) {
            unit = Unit{p.ts, p.arrival, {}, {}, 0};
            lastPictureTs = p.ts;
        }
        unit->arrival = std::min(unit->arrival, p.arrival);
        budgetUnit();
        if (!unit->ingest(p.bytes)) {
            rejectOpen();
            loss(out, p.ts, unit->limitHit ? Reason::ResourceLimit : Reason::Packetization);
            endUnit();
            discardToMarker = !p.marker;
            return;
        }
        if (p.marker) {
            if (unit->fragment) { rejectOpen(); loss(out, p.ts, Reason::Packetization); }
            else if (auto reason = finish(out); reason != Reason::None) { rejectOpen(); loss(out, p.ts, reason); }
            endUnit();
        }
    }
    static int64_t due(int64_t since, int64_t delta) {
        return std::min(since, std::numeric_limits<int64_t>::max() - delta) + delta;
    }
    void clearProbe() {
        ambiguousFills = 0;
        probe.reset();
    }
    void ageProbe(int64_t at) {
        if (probe && at > due(probe->requested, repairBudgetMaxUs)) clearProbe();
    }
    void resolveProbe(int64_t seq, int64_t arrival) {
        if (!probe || probe->seq != seq) return;
        if (arrival >= probe->requested) {
            const auto sample = arrival - probe->requested;
            if (!fillEstimateUs || sample > fillEstimateUs) fillEstimateUs = sample;
            else fillEstimateUs += (sample - fillEstimateUs) / 8;
        }
        clearProbe();
    }
    std::optional<uint32_t> gapTimestamp() const {
        if (unit) return unit->ts;
        for (const auto& [seq, packet] : pending)
            if (!packet.bytes.empty()) return packet.ts;
        return std::nullopt;
    }
    void skipToKeyframe(Events& out, int64_t key) {
        // Count identifiable incomplete pictures once, even when several holes retire together.
        // Complete dependent pictures in the skipped range do not contribute to this counter.
        std::vector<uint32_t> incomplete;
        const auto record = [&](uint32_t ts) {
            if (std::ranges::find(incomplete, ts) == incomplete.end()) incomplete.push_back(ts);
        };
        auto previousTs = unit ? std::optional{unit->ts} : std::nullopt;
        if (previousTs) record(*previousTs);
        int64_t previousSeq = *expected - 1;
        bool gap = false;
        bool openFragment = unit && unit->fragment;
        for (auto it = pending.begin(); it != pending.end() && it->first < key;) {
            const auto& [seq, p] = *it;
            gap |= seq != previousSeq + 1;
            previousSeq = seq;
            if (!p.bytes.empty()) {
                const bool fragment = p.bytes.size() >= 2 && (p.bytes[0] & 31) == 28;
                if (openFragment && previousTs != p.ts) record(*previousTs);
                const bool interiorGap = previousTs == p.ts && gap;
                const bool missingStart = previousTs != p.ts && packetLead(p.bytes) == PacketLead::Continuation;
                if (interiorGap || missingStart) record(p.ts);
                previousTs = p.ts;
                gap = false;
                openFragment = fragment && !(p.bytes[1] & 0x40);
                pendingBytes -= p.bytes.size();
                auto count = pendingTimestamps.find(p.ts);
                if (!--count->second) pendingTimestamps.erase(count);
            }
            it = pending.erase(it);
        }
        if (openFragment) record(*previousTs);
        const auto first = incomplete.empty() ? std::nullopt : std::optional{incomplete.front()};
        loss(out, first, Reason::NewerKeyframe, false); // One loss event resets the decoder chain.
        if (first) counters.picturesLost += incomplete.size() - 1;
        endUnit();
        expected = key;
        holes.erase(holes.begin(), holes.lower_bound(key));
        discardToMarker = true;
    }
    // A complete, newer IDR access unit after the blocked head. Its first packet leads with SPS, PPS or
    // AUD; no packet of its timestamp (nor of the open picture) appears before it; its positions are
    // contiguous and non-empty to a marked end; and the assembled AU verifies as an IDR resolving its
    // own SPS and PPS. Only then may the stalled chain be dropped.
    std::optional<int64_t> completeKeyframeAfterGap() {
        std::set<uint32_t> before;
        if (unit) before.insert(unit->ts);
        // Newer than the open picture, or than the last picture begun when none is open.
        const std::optional<uint32_t> stalled = unit ? std::optional{unit->ts} : lastPictureTs;
        std::optional<int64_t> start;
        std::optional<uint32_t> ts;
        int64_t previous = std::numeric_limits<int64_t>::min();
        for (auto it = pending.begin(); it != pending.end(); ++it) {
            const auto& [seq, packet] = *it;
            if (seq != previous + 1) start.reset();
            previous = seq;
            if (packet.bytes.empty()) { start.reset(); continue; }   // no padding inside a candidate
            if (start && packet.ts != *ts) start.reset();
            if (!start) {
                // Newer than the open or last-begun picture and than every timestamp it would retire.
                bool newer = !stalled || int32_t(packet.ts - *stalled) > 0;
                for (const auto earlier : before) newer = newer && int32_t(packet.ts - earlier) > 0;
                if (newer && startsAccessUnit(packet.bytes, true)) {
                    start = seq;
                    ts = packet.ts;
                }
                before.insert(packet.ts);
                if (!start) continue;
            }
            if (!packet.marker) continue;
            const int64_t first = *start;
            start.reset();
            const auto known = std::find_if(candidateVerdicts.begin(), candidateVerdicts.end(), [&](const auto& v) {
                return std::get<0>(v) == first && std::get<1>(v) == seq;
            });
            if (known != candidateVerdicts.end()) {
                if (std::get<2>(*known)) return first;
                continue;
            }
            // The trial copy counts against the receiver's payload bound like any other copy.
            Unit trial{*ts, 0, {}, {}, 0};
            const size_t held = outsideUnit() + (unit ? unit->data.size() : 0);
            trial.allowance = held < maxCorePayload ? maxCorePayload - held : 0;
            bool ok = true;
            for (auto at = pending.find(first); ok && at != std::next(it); ++at) ok = trial.ingest(at->second.bytes);
            if (trial.limitHit) continue;   // no room now; not a verdict on the AU
            ok = ok && verifiedKeyframe(trial);
            if (candidateVerdicts.size() >= maxVerdicts) candidateVerdicts.erase(candidateVerdicts.begin());
            candidateVerdicts.emplace_back(first, seq, ok);
            if (ok) return first;
        }
        return std::nullopt;
    }
    void drain(Events& out, int64_t now) {
        for (;;) {
            if (unit && now >= due(unit->arrival, openLimit())) {
                rejectOpen();
                loss(out, unit->ts, Reason::OpenTimeout);
                endUnit();
                discardToMarker = true;
            }
            if (pending.empty()) break;
            auto it = pending.begin();
            const auto seq = it->first;
            if (seq != *expected) {
                if (!gapSince) {
                    // The absolute age counts from the earliest packet still waiting,
                    // including an open picture's consumed prefix.
                    auto first = unit ? unit->arrival : it->second.arrival;
                    for (const auto& entry : pending) first = std::min(first, entry.second.arrival);
                    gapSince = first;
                    // A picture being discarded keeps its repair cutoff. Refresh later holes
                    // when a gap reaches the head after the discard ends.
                    if (!discardToMarker) {
                        for (auto& [position, hole] : holes)
                            if (hole.ownerStart < first) { hole.ownerStart = first; hole.retired = false; }
                    }
                }
                // A newer complete keyframe ends a stalled chain at once (no refresh needed).
                if (config.requestRepair) {
                    const auto head = holes.find(*expected);
                    const bool stalled = head == holes.end() || now >= due(head->second.seen, reorderGraceUs);
                    if (stalled) {
                        if (const auto key = completeKeyframeAfterGap()) {
                            skipToKeyframe(out, *key);
                            continue;
                        }
                    }
                }
                // With repair, a gap waits even while discarding: it can hide the start of a fresh IDR.
                const bool wait = config.requestRepair || !discardToMarker;
                if (wait && now < gapDeadline()) break;
                if (!discardToMarker) {
                    // Leading setup can restart the stream after the gap. Only attribute loss to
                    // an open picture or to queued media that we are about to discard.
                    const auto& first = it->second;
                    std::optional<uint32_t> discarded;
                    if (unit) discarded = unit->ts;
                    else if (!first.bytes.empty() && !startsAccessUnit(first.bytes, true)) discarded = first.ts;
                    rejectOpen();
                    loss(out, discarded, Reason::SequenceGap);
                }
                endUnit();
                discardToMarker = true;
                expected = seq;
                const auto expired = holes.lower_bound(seq);
                if (!probe && std::any_of(holes.begin(), expired, [](const auto& entry) {
                        return entry.second.nacks != 0;
                    })) probeArmed = true;
                holes.erase(holes.begin(), expired);
            }
            auto packet = std::move(it->second);
            pending.erase(it);
            pendingBytes -= packet.bytes.size();
            currentPacketBytes = packet.bytes.size();
            if (!packet.bytes.empty()) {
                auto count = pendingTimestamps.find(packet.ts);
                if (!--count->second) pendingTimestamps.erase(count);
            }
            ++*expected;
            // A later gap recomputes its limit from the same earliest packet, so nothing is lost here,
            // and a resolved gap must never leave a past deadline behind (the worker would spin).
            gapSince.reset();
            consume(out, packet, now);
            currentPacketBytes = 0;
        }
        requestRepairs(out, now);
    }
    std::optional<int64_t> holeDue(const Hole& h) const {
        if (h.retired || h.probe || h.nacks >= config.maxRequests) return std::nullopt;
        if (h.nacks == 0) return due(h.seen, reorderGraceUs);
        const auto at = due(h.lastNack, retryDelay());
        // Retry only while a full expected return still lands before the oldest waiting picture's age limit.
        if (due(at, fillEstimateUs) < due(h.ownerStart, effectiveBudget())) return at;
        return std::nullopt;
    }
    void requestRepairs(Events& out, int64_t now) {
        if (!config.requestRepair || holes.empty()) return;
        if (lastNack && now < due(*lastNack, nackSpacingUs)) return;
        // One message carries every hole whose request falls due within the feedback spacing.
        const auto batch = due(now, nackSpacingUs);
        std::optional<int64_t> earliest;
        for (const auto& [seq, hole] : holes)
            if (const auto at = holeDue(hole); at && (!earliest || *at < *earliest)) earliest = at;
        if (!earliest || now < *earliest) return;
        auto e = event(Kind::Nack, gapTimestamp());
        for (const bool retry : {false, true}) {
            for (auto& [seq, hole] : holes) {
                // First requests take precedence, and a position can only appear once per message.
                if ((hole.nacks != 0) != retry || (retry && hole.lastNack == now)) continue;
                const auto at = holeDue(hole);
                if (!at || *at > batch) continue;
                if (retry && due(now, fillEstimateUs) >= due(hole.ownerStart, effectiveBudget())) {
                    hole.retired = true;   // a retry sent now could no longer return in time
                    continue;
                }
                if (retry) {
                    if (hole.nacks == 1) hole.secondNack = now;
                } else {
                    hole.firstNack = now;
                    if (probeArmed && !probe) {
                        probe = Probe{seq, now};
                        hole.probe = true;
                        probeArmed = false;
                    }
                }
                ++hole.nacks;
                hole.lastNack = now;
                e.sequences.push_back(uint16_t(seq));
                if (e.sequences.size() >= maxNackPositions) break;
            }
            if (e.sequences.size() >= maxNackPositions) break;
        }
        if (e.sequences.empty()) return;
        lastNack = now;
        out.push_back(std::move(e));
    }
    std::optional<int64_t> deadline() const {
        std::optional<int64_t> result;
        const auto earlier = [&](int64_t at) { if (!result || at < *result) result = at; };
        if (unit) earlier(due(unit->arrival, openLimit()));
        if (gapSince) earlier(gapDeadline());
        if (config.requestRepair) {
            std::optional<int64_t> nack;
            for (const auto& [seq, hole] : holes)
                if (const auto at = holeDue(hole); at && (!nack || *at < *nack)) nack = at;
            if (nack) earlier(lastNack ? std::max(*nack, due(*lastNack, nackSpacingUs)) : *nack);
        }
        return result;
    }
    void noteHoles(int64_t from, int64_t to, int64_t arrival) {
        // The later packet exposes the missing positions and starts their reorder grace.
        int64_t owner = unit ? std::min(unit->arrival, arrival) : arrival;
        for (const auto& entry : pending) owner = std::min(owner, entry.second.arrival);
        for (int64_t seq = from; seq <= to && holes.size() < maxHoles; ++seq) {
            holes.emplace(seq, Hole{arrival, owner});
        }
    }
    void fill(int64_t seq, int64_t arrival) {
        const auto hole = holes.find(seq);
        if (hole == holes.end()) return;
        if (hole->second.probe) resolveProbe(seq, arrival);
        // A fill queued before the first request cannot answer it or calibrate the return time.
        const bool afterNack = hole->second.nacks && arrival >= hole->second.firstNack;
        if (afterNack) {
            const int64_t since = arrival - hole->second.firstNack;
            const bool singleRequest = hole->second.nacks == 1 || arrival < hole->second.secondNack;
            ++counters.filledAfterNack;
            if (!hole->second.probe) {
                // A return below the floor divided by budgetPerReturn can't lift the budget above its floor.
                if (singleRequest || since < config.repairBudgetUs / budgetPerReturn) ambiguousFills = 0;
                else {
                    if (ambiguousFills < ambiguousFillsForProbe) ++ambiguousFills;
                    if (ambiguousFills >= ambiguousFillsForProbe && !probe) probeArmed = true;
                }
                // Bootstrap from the first request even after retries. Once calibrated, only
                // single-request fills have an unambiguous return time.
                if (!fillEstimateUs) fillEstimateUs = since;
                else if (singleRequest) fillEstimateUs += (since - fillEstimateUs) / 8;
            }
        }
        holes.erase(hole);
    }
    void insert(Events& out, const WirePacket& p, int64_t arrival, int64_t now) {
        if (source && *source != p.ssrc) return;
        if (p.payload.empty() && !expected) return;
        source = p.ssrc;
        if (!expected) { expected = p.seq; highest = int64_t(p.seq) - 1; }
        const auto mediaTime = p.payload.empty() ? std::nullopt : std::optional{p.ts};
        const auto distance = int32_t(uint16_t(p.seq - uint16_t(*expected)));
        auto seq = *expected + (distance >= 32768 ? distance - 65536 : distance);
        if (seq < *expected) resolveProbe(seq, arrival);
        if (seq - *expected >= seqWindow || seq - *expected < -seqWindow) {
            const bool backward = seq < *expected;
            // Require silence before reviving a retired range so a late burst cannot evict a live stream.
            if (!restartCandidate || restartCandidate->backward != backward ||
                p.seq != uint16_t(restartCandidate->seq + 1) ||
                (backward && (!lastAcceptedArrival || arrival < due(*lastAcceptedArrival, restartSilenceUs)))) {
                restartCandidate = RestartCandidate{p.seq, backward};
                return;
            }
            seq = p.seq;
            shed(out, mediaTime, seq, Reason::SequenceRestart);
        }
        restartCandidate.reset();
        if (seq < *expected) return;
        const auto duplicate = pending.find(seq);
        if (duplicate != pending.end()) {
            const auto& previous = duplicate->second;
            if (previous.ts != p.ts || previous.marker != p.marker ||
                !std::equal(previous.bytes.begin(), previous.bytes.end(), p.payload.begin(), p.payload.end())) {
                // A conflicting copy could contain a changed parameter set.
                shed(out, mediaTime, seq + 1, Reason::ConflictingPacket);
            }
            return;
        }
        const bool extraOpen = unit && !pendingTimestamps.contains(unit->ts);
        const bool newTimestamp = !p.payload.empty() && (!unit || unit->ts != p.ts) && !pendingTimestamps.contains(p.ts);
        if (p.payload.size() > maxPending - pendingBytes || !canCopy(p.payload.size()) ||
            (newTimestamp && pendingTimestamps.size() + size_t(extraOpen) >= maxTimestamps)) {
            shed(out, mediaTime, seq, Reason::ResourceLimit);
            if (!canCopy(p.payload.size())) {
                // Earlier outputs in this same call still belong to the caller.
                expected = seq + 1;
                highest = seq;
                return;
            }
        }
        if (seq > *highest) {
            if (seq > *highest + 1) noteHoles(*highest + 1, seq - 1, arrival);
            highest = seq;
        } else {
            fill(seq, arrival);
        }
        pending.emplace(seq, Packet{p.ts, arrival, p.marker, {p.payload.begin(), p.payload.end()}});
        lastAcceptedArrival = arrival;
        if (!p.payload.empty()) ++pendingTimestamps[p.ts];
        pendingBytes += p.payload.size();
        drain(out, now);
    }
};

Receiver::Receiver(ReceiverConfig config) : p_(std::make_unique<Impl>(config)) {}
Receiver::~Receiver() = default;
Events Receiver::packet(Bytes raw, int64_t arrival, int64_t now) {
    Events out;
    p_->outgoingBytes = 0;
    arrival = std::min(arrival, now);
    // A packet queued in time can still answer the probe when the worker runs late.
    p_->ageProbe(arrival);
    p_->drain(out, now); // Expiry, at the decision time, wins against an arriving fill.
    if (auto p = parseRtp(raw, p_->config.payloadType)) p_->insert(out, *p, arrival, now);
    return out;
}
Events Receiver::tick(int64_t now) {
    Events out;
    p_->outgoingBytes = 0;
    p_->ageProbe(now);
    p_->drain(out, now);
    return out;
}
std::optional<int64_t> Receiver::nextDeadlineUs() const { return p_->deadline(); }
ReceiverStats Receiver::stats() const {
    auto stats = p_->counters;
    if (p_->config.requestRepair) stats.repairBudgetUs = p_->effectiveBudget();
    stats.returnEstimateUs = p_->fillEstimateUs;
    return stats;
}

} // namespace veyra::xbox::rx
