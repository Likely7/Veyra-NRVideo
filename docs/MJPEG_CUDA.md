# CUDA MJPEG capture

Build on Windows x64 with `-DVEYRA_CUDA_MJPEG=ON` and a CUDA toolkit supporting C++20. The rendering GPU must support CUDA compute capability 8.0 or higher.

In **Capture card**, select MJPEG under **Pixel format**, choose **GPU (CUDA)** under **MJPEG decoder**, then reconnect. **Stock decoder** remains the default.

The GPU path handles baseline 8-bit 4:2:2 frames with the header layout in `tests/unit/MjpegDetail.h` and one MCU per restart interval. It supports even dimensions up to 3840×2160. Unsupported frames fall back to [CPU Fast](MJPEG_CPU_BANDS.md) or whole-frame decoding. The next compatible frame resumes CUDA with a fresh comparison after signal loss. A CUDA device or resource failure keeps capture on the CPU until reconnect.

**Decoder** shows the mean decode time over the last second. Hover for the active backend and 95th percentile. Timing includes format conversion and fallback, and excludes USB transfer, frame generation and display.

## Frame ownership

While `residentReady` is true, read the shared D3D12 resource. The CPU plane holds no current pixels. A cloned frame keeps the surface alive. If the previous GPU read is still pending, the CPU handles that packet and the next GPU frame starts a new comparison sequence.

## Tests

Run `ctest -R veyra_mjpeg --output-on-failure`. The CUDA test compares texture readback against software within one code value per channel. It also checks duplicate detection, retained frames, busy fences and fallback. It skips when no compatible adapter is available.
