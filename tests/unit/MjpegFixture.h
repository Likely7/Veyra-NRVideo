// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <cstdint>
#include <vector>

namespace mjpeg_fixture {
using Bytes = std::vector<uint8_t>;
inline Bytes frame() {
    Bytes b{255, 216};
    for (int i = 0; i < 2; ++i) {
        b.insert(b.end(), {255, 219, 0, 67, uint8_t(i)});
        b.insert(b.end(), 64, 8);
    }
    b.insert(b.end(), {255, 192, 0, 17, 8, 8, 112, 15, 0, 3, 1, 33, 0, 2, 17, 1, 3, 17, 1});
    for (int c = 0; c < 2; ++c) {
        // DC codes 0 = zero, 10 = four magnitude bits. AC code 0 = EOB.
        b.insert(b.end(), {255, 196, 0, 21, uint8_t(c), 1, 1});
        b.insert(b.end(), 14, 0);
        b.insert(b.end(), {0, 4});
        b.insert(b.end(), {255, 196, 0, 20, uint8_t(16 + c), 1});
        b.insert(b.end(), 15, 0);
        b.push_back(0);
    }
    b.insert(b.end(), {255, 221, 0, 4, 0, 1, 255, 218, 0, 12, 3, 1, 0, 2, 17, 3, 17, 0, 63, 0});
    for (unsigned m = 0; m < 64800; ++m) {
        if (m)
            b.insert(b.end(), {255, uint8_t(208 + (m - 1) % 8)});
        // Alternating luma per MCU row checks row ordering and DC prediction.
        if ((m / 240) % 2)
            b.insert(b.end(), {0xa0, 7});
        else
            b.push_back(0);
    }
    b.insert(b.end(), {255, 217});
    return b;
}
} // namespace mjpeg_fixture
