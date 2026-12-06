// SPDX-License-Identifier: GPL-3.0-only
// Compound RTCP generic NACK (RFC 4585 RTPFB PT 205, FMT 1): empty RR + SDES CNAME + NACK.
#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace veyra::xbox::rx {

// Pack missing sequence numbers into PID/BLP entries. Runs can cross the 16-bit
// sequence wrap, and the receiver can list first requests before retries.
inline std::optional<std::vector<std::byte>> compoundNack(uint32_t sender, uint32_t media, const std::string& cname,
                                                          std::span<const uint16_t> ordered) {
    if (!sender || sender == media || cname.size() != 32 || ordered.empty()) return std::nullopt;
    std::vector<std::byte> out;
    const auto byte = [&](unsigned v) { out.push_back(std::byte(v & 255)); };
    const auto word = [&](unsigned v) { byte(v >> 8); byte(v); };
    const auto dword = [&](uint32_t v) { word(v >> 16); word(v); };
    byte(0x80); byte(201); word(1); dword(sender);    // empty RR
    byte(0x81); byte(202); word(10); dword(sender);   // SDES with a session-only CNAME
    byte(1); byte(32);
    for (char c : cname) byte(static_cast<unsigned char>(c));
    byte(0); byte(0);
    const auto feedback = out.size();
    byte(0x81); byte(205); word(0); dword(sender); dword(media);
    for (size_t i = 0; i < ordered.size();) {
        const uint16_t pid = ordered[i];
        unsigned mask = 0;
        size_t j = i + 1;
        for (; j < ordered.size(); ++j) {
            const auto d = uint16_t(ordered[j] - pid);
            if (d == 0) continue;            // repeated entry
            if (d > 16) break;
            mask |= 1u << (d - 1);
        }
        word(pid); word(mask);
        i = j;
    }
    const auto length = (out.size() - feedback) / 4 - 1;
    out[feedback + 2] = std::byte(length >> 8);
    out[feedback + 3] = std::byte(length & 255);
    return out;
}

} // namespace veyra::xbox::rx
