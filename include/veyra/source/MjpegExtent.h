// SPDX-License-Identifier: GPL-3.0-only
#pragma once

namespace veyra::source {
// DirectShow capture accepts even dimensions up to UHD. Each 4:2:2 JPEG
// MCU covers 16x8 pixels, including a possible partial right or bottom edge.
inline constexpr unsigned mjpegMaxWidth = 3840, mjpegMaxHeight = 2160;
inline constexpr bool mjpegExtent(unsigned width, unsigned height) {
    return width && height && !(width % 2) && !(height % 2) &&
           width <= mjpegMaxWidth && height <= mjpegMaxHeight;
}
} // namespace veyra::source
