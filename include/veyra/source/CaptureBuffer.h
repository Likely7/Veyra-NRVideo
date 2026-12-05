#pragma once
#include <cstddef>
#include <string_view>

namespace veyra::source {
// Video-pin allocator policy for the DirectShow direct-connect capture paths.
// Persisted with the settings and applied on the next connect: the allocator is
// created while the capture graph is built, so this cannot be a live edit.
enum class CaptureBufferMode { Auto = 0, Minimum = 1, DriverDefault = 2 };

constexpr std::wstring_view captureBufferModeName(CaptureBufferMode mode) {
    switch (mode) {
    case CaptureBufferMode::Minimum: return L"Minimum (1-frame buffer)";
    case CaptureBufferMode::DriverDefault: return L"Driver default (no override)";
    case CaptureBufferMode::Auto: break;
    }
    return L"Auto (by resolution)";
}

// Narrow key for logs and CLI parsing.
constexpr const char* captureBufferModeKey(CaptureBufferMode mode) {
    switch (mode) {
    case CaptureBufferMode::Minimum: return "minimum";
    case CaptureBufferMode::DriverDefault: return "driver";
    case CaptureBufferMode::Auto: break;
    }
    return "auto";
}

// Auto keeps two buffers at 1080p and below, three above it: one slot is always
// being filled while the callback drains the other, and a >1080p frame takes
// longer over USB, so starving the device there costs dropped frames. Minimum
// asks for a single buffer; DriverDefault makes no suggestion (0).
constexpr long captureDesiredVideoBuffers(CaptureBufferMode mode, long width, long height) {
    switch (mode) {
    case CaptureBufferMode::Minimum: return 1;
    case CaptureBufferMode::Auto: return (width > 1920 || height > 1080) ? 3 : 2;
    case CaptureBufferMode::DriverDefault: break;
    }
    return 0;
}

// Pools the sink used to require even when the policy above asked for fewer.
// Uncompressed direct-connect required 3; compressed required 4.
constexpr long captureHistoricalVideoBuffers(bool compressed) { return compressed ? 4 : 3; }

// Sink allocator floor. A positive captureDesiredVideoBuffers result is both
// the upstream suggestion and this floor. DriverDefault, and any connect whose
// size is not known yet, keeps the historical floor so we do not shrink a pool
// the user asked us to leave alone or a frame whose extent we could not read.
constexpr long captureSinkVideoBuffers(CaptureBufferMode mode, long width, long height, bool compressed) {
    if (width <= 0 || height <= 0) return captureHistoricalVideoBuffers(compressed);
    const long desired = captureDesiredVideoBuffers(mode, width, height);
    return desired > 0 ? desired : captureHistoricalVideoBuffers(compressed);
}

// MJPEG pictures do not depend on each other, so the undecoded waiting line
// uses the same count as the pin pool. Inter-frame codecs stay at 3: emptying
// that line waits for a keyframe and can add latency.
constexpr long captureMjpegQueueLimit(CaptureBufferMode mode, long width, long height) {
    if (width <= 0 || height <= 0) return 3;
    const long desired = captureDesiredVideoBuffers(mode, width, height);
    return desired > 0 ? desired : 3;
}

// Waiting line of packets that are not decoded yet. MJPEG pictures do not
// depend on each other, so that line uses captureMjpegQueueLimit. H.264,
// HEVC and AV1 stay at 3: dropping the line waits for a keyframe.
constexpr unsigned captureCompressedQueueLimit(CaptureBufferMode mode, long width, long height, bool intraFrame) {
    if (!intraFrame) return 3;
    const long limit = captureMjpegQueueLimit(mode, width, height);
    return limit > 0 ? unsigned(limit) : 3u;
}

// What to do with packets already waiting when another one arrives.
// Intra-frame drops the oldest and keeps the newest within the limit.
// Inter-frame clears the line so the decoder can resync.
enum class CapturePacketOverflow { Keep, DropOldest, ResetChain };

constexpr CapturePacketOverflow capturePacketOverflow(size_t queued, size_t limit, bool intraFrame) {
    if (queued < limit) return CapturePacketOverflow::Keep;
    return intraFrame ? CapturePacketOverflow::DropOldest : CapturePacketOverflow::ResetChain;
}

// Advisory compressed allocator bytes. 512 KiB covers a typical 1080p MJPEG
// picture. A larger declared biSizeImage is kept so a high-bitrate frame is
// not why a smaller buffer count is rejected. 0 and other placeholders outside
// 32 KiB..8 MiB stay on the 512 KiB floor.
constexpr long captureCompressedBufferBytes(long declaredImageBytes) {
    constexpr long kFloor = 512 * 1024;
    constexpr long kMin = 32 * 1024;
    constexpr long kMax = 8 * 1024 * 1024;
    if (declaredImageBytes >= kMin && declaredImageBytes <= kMax && declaredImageBytes > kFloor)
        return declaredImageBytes;
    return kFloor;
}
}
