#pragma once

// Annex B parameter sets for a muxer header (avcC / hvcC). Intel Quick Sync
// does not publish MF_MT_MPEG_SEQUENCE_HEADER at SetOutputType; the first
// encoded sample is still Annex B and carries VPS/SPS/PPS in front of the
// picture. This collects those NALs, start codes included, and leaves the
// access unit itself unchanged. Emulation-prevention bytes are not removed:
// a conforming Annex B NAL does not contain a raw start code.
#include <cstddef>
#include <cstdint>
#include <vector>

namespace veyra::sink {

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
