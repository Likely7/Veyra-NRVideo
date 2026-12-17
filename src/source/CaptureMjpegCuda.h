// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <cstddef>
#include <cstdint>
namespace veyra::pipeline {
struct CaptureUploadFrame;
}
namespace veyra::source {
void releaseMjpegCuda(void* state) noexcept;
bool decodeMjpegCuda(void*& state, pipeline::CaptureUploadFrame& frame, const uint8_t* data, size_t size,
                     bool consecutive, bool& packetRejected) noexcept;
} // namespace veyra::source
