// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <cstdint>

namespace veyra::gfx {
constexpr bool isRtxSpark(uint32_t vendorId, uint32_t deviceId) {
    return vendorId == 0x10de && deviceId == 0x2e13;
}
}
