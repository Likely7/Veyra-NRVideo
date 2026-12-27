// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace veyra::xbox::rx {
// A valid empty view occupies an RTP sequence position. Invalid framing does not.
inline std::optional<std::span<const uint8_t>> rtpPayload(std::span<const uint8_t> packet) {
    if (packet.size() < 12 || (packet[0] >> 6) != 2) return std::nullopt;
    size_t start = 12 + 4 * (packet[0] & 15);
    if (start > packet.size()) return std::nullopt;
    if (packet[0] & 0x10) {
        if (packet.size() - start < 4) return std::nullopt;
        const size_t words = (size_t(packet[start + 2]) << 8) | packet[start + 3];
        start += 4 + 4 * words;
        if (start > packet.size()) return std::nullopt;
    }
    const size_t available = packet.size() - start;
    size_t padding = 0;
    if (packet[0] & 0x20) {
        padding = packet.back();
        if (!padding || padding > available) return std::nullopt;
    }
    return packet.subspan(start, available - padding);
}

} // namespace veyra::xbox::rx
