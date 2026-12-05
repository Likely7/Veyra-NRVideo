---
cursor:
  subagentId: "bc-a288a1f9-0eee-5a85-aaa8-a24254f276bb"
---

# Decode path latency

Scope: capture packet to decoder to the frame handed to the enhancement graph. Branch `cursor/decode-path-latency` from `origin/main` at `6595215d` (after the merges of the present, thread, copy, and Ripsaw queue changes). This VM compiled Linux g++ tests only. Nothing here is a measurement on the i9-9900K, the RTX 4060 Ti, the Ripsaw, or a display.

## Findings

Fact, from the current sources:

- The live capture owner reads with `CaptureCardSource::tryRead` (`EngineController.cpp`, the `physicalCapture` arm of `readSource`). That wait is 0 ms. `read()` still passes 30 ms into `readWithWait`, and that 30 ms is the condition-variable timeout when no frame is pending. It is not a sleep added to every frame, and it is not the path the live owner uses.
- The decode worker has no sleep. It waits on `decodeWake` until a payload and a writable target exist, or until a drain receive is due.
- After each produced frame the worker does one receive-only `decode(nullptr, 0)` before taking the next packet. That is how a packet that yields more than one picture is drained. For a low-delay 1:1 decoder it returns immediately with no frame. Removing it would leave a buffered picture inside the decoder until a later packet. It stays.
- Capture software decode asks for one thread unless `setStreamProfile` is set. Capture cards do not set that profile. Stream software decode uses `liveDecodeThreads`. Those counts were not edited. `AV_CODEC_FLAG_LOW_DELAY` and slice-only threading for live software opens were already set.
- Inter-frame compressed queue limit is 3 (`captureCompressedQueueLimit` with `intraFrame == false`). MJPEG uses the buffer-policy limit (2 at 1080p auto). The limit is an overflow cap. The worker pops a packet as soon as it has a target, so a decoder that finishes inside one frame interval does not sit on a full line. `CaptureLatencyQueueTests` models a steady 60 fps MJPEG line as max depth 1 and zero drops. Overflow of an H.264/HEVC/AV1 line still clears the line and waits for a keyframe. Shrinking that 3 would make a short stall drop the reference chain. Not changed.
- DirectShow allocator floors are unchanged: 1080p auto is 2 buffers, minimum is 1, driver default is 3 uncompressed and 4 compressed. The connect log already says a driver that ignores the suggestion is not a measured queue delay.
- Hardware decode returns the decoder surface. The graph waits on that surface's fence on the GPU queue (`EnhanceGraph.cpp`, the D3D12/D3D11 import). There is no per-frame CPU wait on that fence in the decoder.
- Same-size 8-bit 4:2:0 to NV12 is not a hidden colorspace pass. FFmpeg 9.0.2 `libswscale/swscale_unscaled.c` (`planarToNv12Wrapper`, the `YUV420P` to `NV12` arm) copies luma and interleaves U then V. On this machine, FFmpeg 6.1.1 libswscale produced the same active bytes as that interleave for 1080p, 720p, 480p, 4K, and QVGA, including full-range to limited-range flags (`totalDiffPixels=0`). The project's patched FFmpeg DLL was not linked. Replacing `sws_scale` with a scalar interleave would not remove a matrix, and could be slower than swscale's SIMD interleave. Not changed. 4:2:2 and a size change still go through swscale, because those resample.
- The upload-slot and present-mailbox changes already on main were left alone.

What was on the critical path and is now different:

- `CaptureCompressedDecoder::decode` called `av_packet_alloc`, `av_new_packet`, and `av_packet_free` for every access unit. The payload was copied into that fresh buffer, then the packet object was freed after `sendPacket`. The copy has to stay: the caller's vector is returned to the payload pool as soon as `decode` returns, and the decoder may still hold the bitstream through the drain receive. The allocation does not. One `AVPacket` is kept on the decoder and grown to the largest access unit. It is reused only when `av_buffer_is_writable` says the decoder has released it. If the decoder still holds it, the next unit allocates again, so the held bytes are not overwritten.
- `SampleCB` copied the compressed payload while holding the source mutex. `Receive` already holds the pin mutex for the whole callback, so another callback cannot start and the bytes cannot be reordered with a second sample. The source mutex is what the decode worker needs to publish. The memcpy now happens after a short lock that only takes a pooled vector, and the queue push still happens under the source mutex. The bytes and the timestamps pushed are the same.
- A hardware frame was `av_frame_clone`d and the replaced unread clone was `av_frame_free`d while that same mutex was held. The clone is a reference to the decoder surface, not a pixel copy. Both calls now run outside the mutex. The pointer stored in `pendingHardware` is still that clone.

Estimate, not a measurement: each of these is allocator or memcpy time on the decode thread or on the callback, not a queued frame. A 60 Hz frame is 16.7 ms. An access-unit allocation and a compressed memcpy are much smaller than that on any machine this code is aimed at. How many microseconds they were on the 9900K was not measured. The queue limit of 3 was not a steady-state extra frame, so it was not where a whole frame could be removed without changing recovery.

## What changed

- `include/veyra/source/DecodePacketBuffer.h` — reuse decision for the retained packet buffer.
- `src/source/CaptureCompressedDecoder.cpp` — keep one packet; copy into it; do not free it after every send.
- `src/source/CaptureCardSource.cpp` — compressed payload copy outside the source mutex; hardware clone and the free of a replaced unread clone outside that mutex.
- `tests/unit/DecodePacketBufferTests.cpp` and the `veyra_decode_packet_buffer_tests` CMake target.
- This report.

Not changed: decoder thread-count defaults, `LiveGpuScheduler`, `PresentLatency`, capture upload buffers, the inter-frame queue limit, swscale for 4:2:0 packs, the drain receive.

## Commands and results

```text
g++ -std=c++20 -Wall -Wextra -Werror -I include tests/unit/DecodePacketBufferTests.cpp -o /tmp/decode-packet-buffer-tests
/tmp/decode-packet-buffer-tests
```

Printed `OK` (12 PASS). Sixty equal payloads allocate once when each buffer is released, and sixty times when the decoder keeps every buffer.

```text
g++ -std=c++20 -Wall -Wextra -Werror -I include tests/unit/CaptureLatencyQueueTests.cpp -o /tmp/capture-latency-queue-tests
/tmp/capture-latency-queue-tests
```

Printed `ok`. Existing queue and pacing checks, including inter-frame limit 3 and a steady 60 fps line with no drops.

```text
g++ -std=c++20 -Wall -Wextra -Werror /tmp/pkt_reuse_check.cpp -o /tmp/pkt_reuse_check $(pkg-config --cflags --libs libavcodec libavutil)
/tmp/pkt_reuse_check
```

FFmpeg 6.1.1. Printed `allocs_for_60=1 same_buffer=1 match=1 held_untouched=1`, exit 0. Sixty 40000-byte units reused one buffer and matched a fresh `av_new_packet` including the 64-byte padding and the timestamp fields. A held reference was not overwritten; the next larger unit allocated.

```text
g++ -std=c++20 -O2 /tmp/nv12_identity.cpp -o /tmp/nv12_identity $(pkg-config --cflags --libs libswscale libavutil)
/tmp/nv12_identity
```

FFmpeg 6.1.1 libswscale, `SWS_BILINEAR`, same size. Every listed case printed `IDENTICAL`. Last line: `totalDiffPixels=0`.

`pkg-config` reported libavcodec/libswscale 6.1.1 (`7:6.1.1-3ubuntu5`). The repo's overlay script names FFmpeg 9.0.2. The unscaled converter cited above was read from `https://raw.githubusercontent.com/FFmpeg/FFmpeg/n9.0.2/libswscale/swscale_unscaled.c`.

## Rebase onto cursor/upstream-sync

Fact. The commit was rebased onto `origin/cursor/upstream-sync` at `b92058a6` (PR #22, upstream Veyra 2.2.4). `git rebase --onto` applied it with no conflicts. The pull request base is that branch, stacked on PR #22.

Checked against the 2.2.3/2.2.4 capture code that is now underneath:

- The manual-reset `frameEvent`, `SetEvent` while the source mutex is held, and `ResetEvent` when `readWithWait` finds nothing pending are unchanged. The decoded-frame `SetEvent` is still inside that mutex. The hardware clone and the free of a replaced unread clone run outside it, after the signal.
- Native repeat-copy skipping (`canSkipRepeatCopy` / `skippedRepeatCopy`) is the 2.2.3 path that avoids a second upload of the same unread picture. This change does not touch it. The compressed payload copy uses the same idea: do the memcpy outside the source mutex, then publish the pointer under the lock.
- MJPEG no longer takes the drain receive (`draining` is set only when `codec != Mjpeg`). Parallel MJPEG still raises the queue to `max(3, 1+workers)` after the per-codec limit. Neither assignment was edited. Each MJPEG worker has its own `CaptureCompressedDecoder`, so each keeps its own packet buffer.
- `captureMjpegDriverBreak`, `pendingOrder`, and the single-thread `selectCaptureUploadTarget` before `decode` are still the upstream calls. Inter-frame overflow still clears the queue and waits for a keyframe.
- Engine `LatencyProfile::UltraLow` is not in these files. The decode change does not turn that profile on or off.

`.github/workflows/windows-build.yml` on `cursor/upstream-sync` starts a pull request only when the diff touches `.github/workflows/windows-build.yml` or `scripts/ci/**`. A pull request that only changes the capture and decoder sources does not start that job. PR #24 owns the trigger change. This branch does not edit the workflow. MSVC compilation of `CaptureCardSource.cpp` and `CaptureCompressedDecoder.cpp` is therefore not verified here.

## Unverified

- No capture card, no PS5, no RTX 4060 Ti, no i9-9900K. No frame time, no HDMI delay, no dropped-frame count from a device.
- MSVC, the Windows SDK, D3D12, Qt, and QML were not compiled for the final head. The Windows workflow's `pull_request` path filter is `.github/workflows/windows-build.yml` and `scripts/ci/**` only, so this pull request does not start it. The project's patched FFmpeg was not linked in the Linux packet and swscale checks; those used Ubuntu's FFmpeg 6.1.1.
- Whether a given Ripsaw mode delivers H.264, MJPEG, or uncompressed pixels was not observed. Uncompressed capture does not take this decoder. Hardware H.264 on a 4060 Ti does not take the software `sws_scale` path.
