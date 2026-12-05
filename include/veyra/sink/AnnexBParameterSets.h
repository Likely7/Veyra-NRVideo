#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

namespace veyra::sink {

namespace detail {

inline bool findAnnexBStartCode(const uint8_t* data, size_t size, size_t from, size_t& scPos, size_t& scLen) {
    for (size_t i = from; i + 3 <= size; ++i) {
        if (data[i] == 0 && data[i + 1] == 0) {
            if (i + 4 <= size && data[i + 2] == 0 && data[i + 3] == 1) {
                scPos = i;
                scLen = 4;
                return true;
            }
            if (data[i + 2] == 1) {
                scPos = i;
                scLen = 3;
                return true;
            }
        }
    }
    return false;
}

template <class Fn>
inline void forEachAnnexBNal(const uint8_t* data, size_t size, Fn&& fn) {
    if (!data || size < 4) return;
    size_t scPos = 0, scLen = 0;
    if (!findAnnexBStartCode(data, size, 0, scPos, scLen)) return;
    for (;;) {
        const size_t nalStart = scPos + scLen;
        size_t nextPos = 0, nextLen = 0;
        const bool hasNext = findAnnexBStartCode(data, size, nalStart, nextPos, nextLen);
        const size_t nalEnd = hasNext ? nextPos : size;
        if (nalEnd > nalStart) {
            if (!fn(data + nalStart, nalEnd - nalStart)) return;
        }
        if (!hasNext) break;
        scPos = nextPos;
        scLen = nextLen;
    }
}

} // namespace detail

// Extract in-band Annex-B parameter sets from an encoded access unit:
// - H.264 (!hevc): requires both SPS (7) and PPS (8).
// - HEVC (hevc):   requires VPS (32), SPS (33), and PPS (34).
// Re-emits unique parameter-set NAL units in stream order with 4-byte 00 00 00 01 prefixes.
// Returns an empty vector if any required parameter set is absent.
inline std::vector<uint8_t> extractAnnexBParameterSets(const uint8_t* data, size_t size, bool hevc) {
    bool hasVps = false;
    bool hasSps = false;
    bool hasPps = false;
    std::vector<std::pair<const uint8_t*, size_t>> nals;

    detail::forEachAnnexBNal(data, size, [&](const uint8_t* nal, size_t nalSize) {
        if (nalSize < (hevc ? size_t(2) : size_t(1))) return true;
        if ((nal[0] & 0x80u) != 0) return true;

        bool keep = false;
        if (hevc) {
            const uint8_t type = uint8_t((nal[0] >> 1) & 0x3Fu);
            if (type == 32) { hasVps = true; keep = true; }
            else if (type == 33) { hasSps = true; keep = true; }
            else if (type == 34) { hasPps = true; keep = true; }
        } else {
            const uint8_t type = uint8_t(nal[0] & 0x1Fu);
            if (type == 7) { hasSps = true; keep = true; }
            else if (type == 8) { hasPps = true; keep = true; }
        }

        if (keep) {
            bool duplicate = false;
            for (const auto& [existing, existingSize] : nals) {
                if (existingSize == nalSize && std::memcmp(existing, nal, nalSize) == 0) {
                    duplicate = true;
                    break;
                }
            }
            if (!duplicate) nals.emplace_back(nal, nalSize);
        }
        return true;
    });

    if (hevc ? !(hasVps && hasSps && hasPps) : !(hasSps && hasPps)) return {};

    size_t total = 0;
    for (const auto& [_, nalSize] : nals) total += 4 + nalSize;

    std::vector<uint8_t> out;
    out.reserve(total);
    for (const auto& [nal, nalSize] : nals) {
        out.push_back(0x00);
        out.push_back(0x00);
        out.push_back(0x00);
        out.push_back(0x01);
        out.insert(out.end(), nal, nal + nalSize);
    }
    return out;
}

// Detect an IDR slice in an Annex-B bitstream as a keyframe fallback when an MFT
// omits MFSampleExtension_CleanPoint:
// - H.264 (!hevc): NAL type 5 (IDR).
// - HEVC (hevc):   NAL type 19 (IDR_W_RADL) or 20 (IDR_N_LP).
inline bool containsAnnexBIdr(const uint8_t* data, size_t size, bool hevc) {
    bool found = false;
    detail::forEachAnnexBNal(data, size, [&](const uint8_t* nal, size_t nalSize) {
        if (nalSize < (hevc ? size_t(2) : size_t(1))) return true;
        if ((nal[0] & 0x80u) != 0) return true;
        if (hevc) {
            const uint8_t type = uint8_t((nal[0] >> 1) & 0x3Fu);
            if (type == 19 || type == 20) {
                found = true;
                return false;
            }
        } else {
            const uint8_t type = uint8_t(nal[0] & 0x1Fu);
            if (type == 5) {
                found = true;
                return false;
            }
        }
        return true;
    });
    return found;
}


// Name kept for the fork's Quick Sync header tests.
inline std::vector<uint8_t> annexBParameterSets(const uint8_t* data, size_t size, bool hevc) {
    std::vector<uint8_t> out;
    if (data == nullptr || size < 4) return out;

    std::vector<size_t> starts;
    std::vector<size_t> prefixes;
    for (size_t i = 0; i + 3 <= size;) {
        if (i + 4 <= size && data[i] == 0 && data[i + 1] == 0 && data[i + 2] == 0 && data[i + 3] == 1) {
            starts.push_back(i);
            prefixes.push_back(4);
            i += 4;
            continue;
        }
        if (data[i] == 0 && data[i + 1] == 0 && data[i + 2] == 1) {
            starts.push_back(i);
            prefixes.push_back(3);
            i += 3;
            continue;
        }
        ++i;
    }

    bool vps = false, sps = false, pps = false;
    for (size_t n = 0; n < starts.size(); ++n) {
        const size_t payload = starts[n] + prefixes[n];
        const size_t end = n + 1 < starts.size() ? starts[n + 1] : size;
        if (payload >= end) continue;
        const size_t nalSize = end - payload;
        if ((data[payload] & 0x80u) != 0) continue;

        unsigned type = 0;
        if (hevc) {
            if (nalSize < 2 || (data[payload + 1] & 0x07u) == 0) continue;
            type = (data[payload] >> 1) & 0x3fu;
            // VCL NALs are 0..31. Parameter sets sit in front of the picture.
            if (type <= 31) break;
            if (type != 32 && type != 33 && type != 34) continue;
            if (type == 32) vps = true;
            else if (type == 33) sps = true;
            else pps = true;
        } else {
            type = data[payload] & 0x1fu;
            if (type >= 1 && type <= 5) break;
            if (type != 7 && type != 8) continue;
            if (type == 7) sps = true;
            else pps = true;
        }
        out.insert(out.end(), data + starts[n], data + end);
    }
    if (!sps || !pps || (hevc && !vps)) return {};
    return out;
}

} // namespace veyra::sink
