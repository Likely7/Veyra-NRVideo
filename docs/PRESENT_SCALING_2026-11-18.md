# Full screen blurry/pixelated: present zoom changed to high quality (2026-11-18/19)

Many users reported that "the full screen is very blurry and pixelated". User requirements: The highest specification screen must be output directly.

## reason

The last step of the screen consists of `PresentBlit.hlsl` Draw the processing result (working size) to the exchange chain (physical pixels in the window client area; full screen is the monitor resolution, and it is also physical pixels under high DPI, checked `syncVideoGeometry`/`GetClientRect`). 

Previously only PS5 remote play (`isRemote && reconstructChroma`) turns on "fine sampling", and all other sources (capture card, screen capture, files, pictures) use one hardware bilinear sampling:

- **Zoom-in** (such as 1080p capture in 1440p/4K full screen): Bilinear only sees 2×2 pixels, and the overall picture is soft.
- **Downsizing** (such as 4K capture or super resolution to 4K then full screen at 1440p/1080p, or placed in a window): Bilinear only takes 2×2 source pixels for each screen pixel, the remaining source pixels are skipped, details are jagged, flickering, and look "pixelated". The original PS5 fine path also falls back to bilinear when zoomed out.

## Revise

- `EngineController::run`: All sources `highQualityPresentation=true`;Large image preview(`runLargeImage`) is also opened. Environment variables for testing `VEYRA_TEST_PRESENT_BILINEAR=1` Restore old bilinearity for A/B comparison.
- `PresentBlit.hlsl` Fine path:
  - 1:1 and pixel-aligned: copy pixel-by-pixel as is (consistent with legacy, HDR/color checking relies on it).
  - Amplification: Catmull-Rom 4×4 maintaining original PS5 path, limited to adjacent 2×2 for anti-ringing.
  - Reduce (newly added): Catmull-Rom is widened according to the reduction factor (each axis is calculated separately, and the axis direction is interchanged during a quarter rotation), the weight is normalized, and is calculated in the working frame's own encoding (SDR output is sRGB code value, scRGB HDR is linear light, HDR10 is PQ code value; see the image output format `EnhanceGraph::outputFormat()`). 
    - ≤2:1: 4 paired samples per axis, 16 samples in total; each pair is only paired with two pixels in the same lobe, mixed by hardware bilinear once, and the result is consistent with pixel-by-pixel convolution (the error is only the hardware 8-bit interpolation fraction).
    - 2:1–4:1: Same pairing, 64 samples.
    - >4:1 (a large picture is put into a small window): The sampling point span is large and the cache hit is poor. Switch to 16 samples and the core width is capped at 2:1. The time consumption is bounded (there is still filtering, which is much better than the old bilinear).
    - HDR anti-ringing: When any sampling value is >1.0 (scRGB linear HDR, 1.0=80 nits), the result is limited to the value range of the positive lobe sample to avoid dark circles next to extremely bright highlights; SDR range images and PQ code values (≤1.0) maintain full Catmull-Rom sharpness.
- Kernel function selection: Comparing on the real GTA screen, the high frequency after Mitchell reduction is lower than the old bilinear (2.69 vs 3.03, more blurry), Catmull-Rom 3.12 is close to Lanczos-2/3 and the negative lobe is smaller, using Catmull-Rom.
- The virtual camera's transform shader follows the same flag: going from bilinear to the bounded cubic interpolation it already has (original PS5 behavior) without widening or shrinking when not 1:1.

## Verification (RTX 5070, native)

new test `veyra_present_scaling_tests` (`tests/integration/PresentScalingGpuTests.cpp`) run real off-screen `PresentBlit` Shader, pixel-by-pixel comparison with the CPU model:

| examine | result |
|---|---|
| 1:1 2560×1440 | Identical to source pixel-by-pixel (maximum difference 0) |
| Zoom in 1080p→1440p / 1080p→4K / 720p→1440p | The maximum difference from the Catmull-Rom model is ≤0.00077 |
| Downsize 4K→1440p / 4K→1080p / 4K→720p / 4K→360p / 1440p→1080p | The maximum difference is ≤0.0046 (the old bilinear model itself is also 0.0045, the same is the hardware interpolation accuracy) |
| Black border 1080p→2560×1600 | The black edges are strictly opaque black |
| quarter rotation | consistent with model |
| HDR highlights (100.0 on 0.2 background) | 4 sizes, minimum 0.1998, maximum 100.0, no dark circles (negative values will be reached when ringing is not prevented) |
| Root mean square error of zone plate to Lanczos-3 reference | Old 0.077–0.098 → New 0.030–0.043, nearly 2.1–2.5 times |
| Real GTA frames 1080p→1440p vs. native 1440p rendering | PSNR 44.62 → 46.91 dB; license plate text is significantly sharper |

GPU time consumption per present (old → new, ms): 4K 1:1 0.109 → 0.116; 1440p 1:1 0.059 → 0.037; 1080p → 1440p 0.060 → 0.095; 1080p → 4K 0.085 → 0.262; 1440p → 4K 0.109→0.270; 720p→1440p 0.041→0.131; 4K→1440p 0.044→0.295; 4K→1080p 0.040→0.154; 1440p→1080p 0.020→0.119; 4K→720p 0.086→0.338; 4K→360p 0.005→0.171. During frame generation, each output frame is counted once.

reality `VideoPresenter` return:`veyra_preview_geometry_tests` New `--fine`, 23 items such as adaptation, scaling, translation, comparison reference, 90/180/270 rotation, stretching, native, DAR, window resize retention buffer, etc., both old mode and fine mode are 23/23. Virtual Camera GPU 523/0.

## Not verified

- Real program window A/B (`reports/claude-present-scaling-20261118/app_check.py`) aborted at the pre-launch checkpoint because the user was running official 2.1.9 and OBS, no instances were launched.
- The real user capture card full-screen image quality, the time consumption and image quality of other graphics cards (AMD/Intel, weaker NVIDIA) have not been measured.
- Very small window (>4:1) core width is capped at 2:1, and there is still some aliasing.

## Location

working tree `worktrees/claude-present-scaling-20261118`(branch `claude/present-scaling-20261118`, based on main 20a75845, uncommitted); build `build/claude-present-scaling-20261118`(tag 2.1.9-sharp-present-test); test program `tests/claude-present-scaling-20261118/app`(Hard link from Codex PS5 stage, EXE and PresentBlit_ps replaced with new files); Entry `Start clear present test.cmd` and `Start clear present test-old algorithm comparison.cmd`(Shared manual-profile copied from user 2.1.9); Reports and Receipts `reports/claude-present-scaling-20261118/`. 
