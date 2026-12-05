// Capture-stage queue bounds and the pacing gate. Header-only, so this
// binary builds with a C++20 compiler and the include tree; it does not
// open a capture device or a display.
#include "veyra/engine/PresentationSettings.h"
#include "veyra/source/CaptureBuffer.h"
#include <cstdio>
#include <cstddef>

int main() {
    using veyra::engine::DisplaySync;
    using veyra::engine::liveCapturePaceHolds;
    using veyra::engine::liveCaptureScheduleDeadline;
    using veyra::source::CaptureBufferMode;
    using veyra::source::CapturePacketOverflow;
    using veyra::source::captureCompressedQueueLimit;
    using veyra::source::captureMjpegQueueLimit;
    using veyra::source::capturePacketOverflow;
    using veyra::source::captureSinkVideoBuffers;
    int failed = 0;
    auto check = [&](bool ok, const char* label) {
        std::printf("%s %s\n", ok ? "PASS" : "FAIL", label);
        if (!ok) ++failed;
    };

    check(captureSinkVideoBuffers(CaptureBufferMode::Auto, 1920, 1080, false) == 2 &&
              captureSinkVideoBuffers(CaptureBufferMode::Auto, 1920, 1080, true) == 2 &&
              captureSinkVideoBuffers(CaptureBufferMode::Minimum, 1920, 1080, false) == 1 &&
              captureSinkVideoBuffers(CaptureBufferMode::DriverDefault, 1920, 1080, false) == 3 &&
              captureSinkVideoBuffers(CaptureBufferMode::DriverDefault, 1920, 1080, true) == 4 &&
              captureSinkVideoBuffers(CaptureBufferMode::Auto, 2560, 1440, false) == 3,
          "1080p auto allocator floor stays 2; minimum 1; driver default unchanged");

    check(captureCompressedQueueLimit(CaptureBufferMode::Auto, 1920, 1080, true) == 2 &&
              captureCompressedQueueLimit(CaptureBufferMode::Minimum, 1920, 1080, true) == 1 &&
              captureCompressedQueueLimit(CaptureBufferMode::Auto, 2560, 1440, true) == 3 &&
              captureCompressedQueueLimit(CaptureBufferMode::DriverDefault, 1920, 1080, true) == 3 &&
              captureCompressedQueueLimit(CaptureBufferMode::Auto, 1920, 1080, false) == 3 &&
              captureMjpegQueueLimit(CaptureBufferMode::Auto, 1920, 1080) == 2,
          "MJPEG 1080p queue stays 2; inter-frame codecs stay at 3");

    // Steady 60 fps: the decoder finishes the previous packet before the next
    // callback. The waiting line never reaches the limit, so nothing is dropped.
    {
        const size_t limit = captureCompressedQueueLimit(CaptureBufferMode::Auto, 1920, 1080, true);
        size_t queued = 0;
        unsigned drops = 0;
        size_t maxQueued = 0;
        for (int i = 0; i < 600; ++i) {
            if (queued) --queued;
            const auto action = capturePacketOverflow(queued, limit, true);
            if (action == CapturePacketOverflow::DropOldest) {
                --queued;
                ++drops;
            } else if (action == CapturePacketOverflow::ResetChain) {
                drops += unsigned(queued);
                queued = 0;
            }
            ++queued;
            if (queued > maxQueued) maxQueued = queued;
        }
        check(drops == 0 && maxQueued == 1 && queued == 1,
              "steady 60 fps MJPEG with decode inside one interval drops nothing");
    }

    // The line is already full. One more packet drops the oldest and the
    // depth stays on the limit. A stalled inter-frame line clears instead.
    {
        const size_t limit = 2;
        size_t queued = 0;
        unsigned drops = 0;
        unsigned newest = 0;
        unsigned oldestKept = 0;
        for (unsigned i = 1; i <= 10; ++i) {
            if (capturePacketOverflow(queued, limit, true) == CapturePacketOverflow::DropOldest) {
                ++drops;
                --queued;
                ++oldestKept;
            }
            ++queued;
            newest = i;
        }
        check(queued == limit && drops == 8 && newest == 10 && oldestKept == 8,
              "a full MJPEG line drops the oldest packet and keeps the limit");
        check(capturePacketOverflow(3, 3, false) == CapturePacketOverflow::ResetChain &&
                  capturePacketOverflow(2, 3, false) == CapturePacketOverflow::Keep &&
                  capturePacketOverflow(0, 2, true) == CapturePacketOverflow::Keep,
              "inter-frame overflow clears the line; a short line keeps the packet");
    }

    check(!liveCapturePaceHolds(DisplaySync::Automatic, false) &&
              !liveCapturePaceHolds(DisplaySync::Tearing, false) &&
              !liveCapturePaceHolds(DisplaySync::Vsync, true) &&
              liveCapturePaceHolds(DisplaySync::Vsync, false),
          "pacing hold is explicit VSync only");

    constexpr int64_t period = 166667;
    constexpr int64_t arrival = 100000000;
    constexpr int64_t hold = 55000; // inside the pacer's 8 ms cap
    check(liveCaptureScheduleDeadline(false, arrival + hold) == 0,
          "Automatic and tearing do not wait on a pacing deadline");
    check(liveCaptureScheduleDeadline(true, arrival + hold) == arrival + hold &&
              liveCaptureScheduleDeadline(true, 0) == 0,
          "explicit VSync keeps a positive pacing deadline");
    check(hold <= 80000 && hold < period / 2, "the sample hold is inside half a 60 fps interval");

    // Native callback rule: one unpublished frame. The reader taking it
    // before the next callback drops nothing. Two callbacks before the
    // reader replace the unread frame and still leave one slot.
    {
        bool pending = false;
        unsigned drops = 0;
        auto publish = [&] {
            if (pending) ++drops;
            pending = true;
        };
        for (int i = 0; i < 600; ++i) {
            pending = false;
            publish();
        }
        check(drops == 0 && pending, "steady 60 fps reader keeps the one-slot mailbox empty of drops");
        publish();
        check(drops == 1 && pending, "a second callback before the reader replaces the unread frame");
    }

    if (failed) {
        std::printf("%d failed\n", failed);
        return 1;
    }
    std::printf("ok\n");
    return 0;
}
