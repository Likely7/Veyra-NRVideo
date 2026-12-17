# Low-latency 4K MJPEG capture on CPU

This opt-in path processes a single JPEG in horizontal strips using persistent FFmpeg workers. Standard capture remains the default. In **Capture card**, pick 3840 × 2160 and MJPEG, then choose **CPU Fast** under **MJPEG decoder**. Connect again to apply the setting. CPU Fast enables both options below. Select **Stock decoder** to disable them. See [the CUDA guide](MJPEG_CUDA.md) for GPU fallback behavior.

These environment variables still apply to older capture URLs without an explicit decoder setting.

| Variable | Value | Effect |
| --- | --- | --- |
| `VEYRA_MJPEG_BANDS` | `1` | Try parallel decoding for 3840 × 2160 MJPEG capture. Keep NV12 output unless explicitly changed. |
| `VEYRA_MJPEG_422` | `1` | Request packed YUY2 for 3840 × 2160 MJPEG capture. Retain the chroma rows on 4:2:2 inputs. Can also be used independently. |

For the parallel path the JPEG must be baseline 8-bit, interleaved 4:2:2, with embedded tables and a restart interval of one MCU. Only the verified marker layout is accelerated. Each row contains 240 MCUs, so a band at a row boundary always begins a fresh restart sequence. Every marker is checked. Unexpected layouts or decoder failure retry the original complete packet with the normal decoder and retire the affected worker pool for the rest of the session. YUY2 selection stays in effect during fallback. The normal decoder may reject corrupt input.

Two frame workers share a logical processor budget. Each splits the 270 MCU rows into equal bands, up to 15, including the calling thread. A system with fewer than four hardware threads uses whole-frame decoding. Enabling bands can limit other 4K MJPEG streams to two frame workers even if their frames subsequently fall back. More active cores can increase power use. YUY2 also needs one third more upload bandwidth than NV12.

## Validation

Build the `veyra_mjpeg_band_tests` target and run `ctest -R veyra_mjpeg_bands --output-on-failure` with FFmpeg on PATH. The test synthesizes its own DRI=1 bitstream, exercises the legal band counts, verifies row ordering, checks malformed restart markers and truncation, then compares decoded NV12 and YUY2 values and timestamps before and after same-packet fallback.

For performance comparisons use identical packets and output formats, record per-call median and p95 wall time, then check live CPU use, queue drops, display cadence and audio with the same effects. Decoder timing alone cannot measure HDMI-to-display latency.
