// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <cstdint>
#include <vector>

namespace mjpeg_fixture {
// Synthetic 4:2:2, one MCU per restart. Distinct Cb and Cr, both horizontal
// and vertical AC, and a long coefficient that forces byte stuffing.
struct Extent { int width, height; };
inline constexpr Extent testSizes[] = {
    {640, 480}, {720, 480}, {854, 480}, {1024, 768}, {1280, 720}, {1366, 768},
    {1448, 1086}, {1600, 900}, {1920, 1080}, {2560, 1440}, {3440, 1440}, {3840, 2160}
};
inline std::vector<uint8_t> detail(int width, int height, uint8_t yQuantizer = 8, bool swapDcCodes = false) {
    std::vector<uint8_t> b{255, 216};
    for (int c = 0; c < 2; ++c) {
        b.insert(b.end(), {255, 219, 0, 67, uint8_t(c)});
        b.insert(b.end(), 64, c ? 8 : yQuantizer);
        // Keep the stuffed 0xff AC magnitude within an 8-bit image's
        // transform range, even when the DC quantizer changes.
        if (!c)
            b[b.size() - 63] = 1;
    }
    b.insert(b.end(), {255, 192, 0, 17, 8, uint8_t(height >> 8), uint8_t(height),
                       uint8_t(width >> 8), uint8_t(width), 3, 1, 33, 0, 2, 17, 1, 3, 17, 1});
    for (int c = 0; c < 2; ++c) {
        // DC 10 = four bits. AC 0 = EOB, 10 = eight bits, 110 = four bits.
        b.insert(b.end(), {255, 196, 0, 21, uint8_t(c), 1, 1});
        b.insert(b.end(), 14, 0);
        if (swapDcCodes)
            b.insert(b.end(), {4, 0});
        else
            b.insert(b.end(), {0, 4});
        b.insert(b.end(), {255, 196, 0, 22, uint8_t(16 + c), 1, 1, 1});
        b.insert(b.end(), 13, 0);
        b.insert(b.end(), {0, 8, 4});
    }
    b.insert(b.end(), {255, 221, 0, 4, 0, 1, 255, 218, 0, 12, 3, 1, 0, 2, 17, 3, 17, 0, 63, 0});
    const unsigned mcus = ((width + 15) / 16) * ((height + 7) / 8);
    for (unsigned m = 0; m < mcus; ++m) {
        if (m)
            b.insert(b.end(), {255, uint8_t(208 + (m - 1) % 8)});
        uint8_t byte = 0;
        int used = 0;
        auto put = [&](int bits, unsigned value) {
            while (bits--) {
                byte = uint8_t((byte << 1) | ((value >> bits) & 1));
                if (++used == 8) {
                    b.push_back(byte);
                    if (byte == 255)
                        b.push_back(0);
                    used = byte = 0;
                }
            }
        };
        for (unsigned i = 0; i < 4; ++i) {
            if (swapDcCodes)
                put(1, 0);
            else
                put(2, 2);
            put(4, (m + i * 5) % 16);
            if (!i && m % 37 == 0) {
                put(2, 2);
                put(8, 255);
            } else {
                put(3, 6);
                put(4, (m * 7 + i * 3) % 16);
            }
            put(3, 6);
            put(4, (m * 3 + i * 7) % 16);
            put(1, 0);
        }
        if (used)
            put(8 - used, 255);
    }
    b.insert(b.end(), {255, 217});
    return b;
}
} // namespace mjpeg_fixture
