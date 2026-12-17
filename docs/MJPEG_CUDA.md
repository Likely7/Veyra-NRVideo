# Experimental CUDA MJPEG capture

This path targets 3840×2160 baseline 8-bit MJPEG with 4:2:2 sampling, one MCU per restart interval and the header layout in `tests/unit/MjpegFixture.h`. It keeps the decoded YUY2 picture on the rendering GPU. Capture card firmware, USB bandwidth and the card's JPEG quality remain unchanged.

## Build and run

1. Use the normal Windows x64 FFmpeg build with a CUDA toolkit supporting C++20. Add `-DVEYRA_CUDA_MJPEG=ON` at CMake configure time. The default build has no CUDA requirement for this feature.
2. Open **Capture card**, select 3840 × 2160 and choose MJPEG under **Pixel format**. Use **MJPEG decoder** directly below it, then **Connect and start**. The setting takes effect when the connection opens. The choice is saved across sessions and carried through automatic reconnects.
3. **Stock decoder** is the default. **CPU Fast** enables parallel band decoding and packed YUY2. **GPU (CUDA)** selects the resident decoder with CPU Fast and then whole-frame software decoding as fallbacks. The GPU choice is disabled in builds without CUDA. Both accelerated choices preserve the input's vertical 4:2:2 chroma when available.
4. The rendering adapter must match a CUDA device by LUID and support compute capability 8.0 or higher. Check the capture log for `CUDA-MJPEG-resident` to confirm which backend actually ran. Select Stock and reconnect to return to the standard path.

Older capture URLs without a decoder choice still honor `VEYRA_MJPEG_CUDA=1` and the [CPU flags](MJPEG_CPU_BANDS.md). An explicit selection in the dialog takes priority over all three legacy flags.

## Reading decoder time

During MJPEG capture the Pro stage panel shows **Decoder** in milliseconds. Hover over its value for the latest successful backend and the mean and P95 over the last second. The expanded fullscreen timing panel also shows both readings. All decoder workers contribute, including successful pictures later superseded in the mailbox.

The timer covers the decoder call, including output conversion, CUDA completion and any same-packet fallback. It excludes capture hardware, USB transfer, queue residence, graph input, frame generation and display. Workers can overlap other stages, so adding the numbers does not give end-to-end latency. The separate CPU **Frame read** reading tracks time spent retrieving a frame.

## Ownership and fallback

The CPU checks the header and indexes restart markers. CUDA decodes independent MCUs, performs the inverse transform, writes a shared D3D12 DEFAULT buffer and compares against the last distinct picture. Only the 64×36 proxy, comparison counters and error flag return to the host. One ordered worker synchronizes its CUDA stream before publication. The existing D3D12 read fence protects reuse. The graph copies the packed buffer into its input texture on the GPU.

While `residentReady` is true, the AVFrame CPU plane points at reserved fallback memory and contains no current image. Consumers must use the shared resource or an explicit readback. The graph rejects an incompatible resident frame. An unsupported packet, unavailable surface, incompatible device or decode failure disables CUDA for that decoder and retries the packet on the CPU. The capture session retains its single outer worker until reopened.

## Verification

Build `veyra_mjpeg_band_tests` and `veyra_mjpeg_cuda_tests` and run `ctest --test-dir <build> -R veyra_mjpeg --output-on-failure`. The CUDA test skips when no eligible adapter is available. Its test-only texture readback checks each packed byte against software within one code value. It also checks repeats, changed pictures, the proxy, timestamps, color metadata and fallback on an extra JPEG comment.

Before enabling this by default, verify live frame pacing, GPU contention with frame generation, capture restarts and any consumers that read CPU pixels directly. Measure end-to-end delay separately from decoder execution.
