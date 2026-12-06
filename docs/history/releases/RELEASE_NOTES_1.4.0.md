# Veyra 1.4.0 - Complete changes from the publicly released 1.3.0

> Status: **Locally built test package** for manual acceptance before release. Not pushed, not released, not uploaded Release.
> Relative baseline: Publicly released **1.3.0** (tag `v1.3.0`); 1.3.1beta / 1.3.2beta1-4 for fans testing in the middle
> These are test packages and are not released to the public. This document summarizes 137 commits from 1.3.0 to the present by **ribbon**.

## 1. Color page (the biggest item in this round, brand new function)

A **full floating point, source side, single fusion pass** color chain, positioned before all effects (super resolution /NR/ frame generation):

- **Master switch**: When it is closed, this link **does not exist** (no table creation, no sampling, zero overhead). When it is opened but the parameters are all neutral, it will be the same as the old link.
  **Byte-by-byte consistency** (verified pixel-by-pixel by GPU contract testing);
- **Panel** (made according to the look and feel of Lightroom, UI reworked in five batches):
  - Brightness/Color: Exposure, Contrast, Highlights, Shadows, White, Black, Color Temperature (Blue↔Yellow Gradient Track), Hue (Green↔Magenta),
    Vibrance/Saturation (Blue→Green→Yellow→Red); Slider**Double-click to reset/Home to reset/Alt to drag for refinement**;
  - **Curve**: True editor - grid canvas + draggable control points (including **black/white points at both ends, x/y can be dragged**) + RGB/red/green/blue channel +
    "Flattening"; interpolation is **monotone cubic spline** (Fritsch–Carlson, through point, C1 continuous, no overshoot, no inversion),
    Preview and baking **same function**;
  - **Color Mixer**: 8-color color point bar, the **hue/saturation/brightness three sliders of the selected color system are displayed at the same time**; "Black and White" is a switch.
    After opening, the screen turns to monochrome and the "Black and White" slider of that color system appears. The color band matches the **display reference domain** (removes the "red hue and takes away the face":
    Linear light HSV will pull skin color from orange to red), half-width 32° + smoothstep transition;
  - **Color Grading**: Four color wheels (Shadows/Midtones/Highlights/Global, Hue-Saturation Wheel + Luminance Bar + H/S/L Readout),
    Double-click to reset the area; the partition title is **ceiling** and will not be cut in half when scrolling;
  - **Calibration**: Shadow Hue + Primary Color Hue/Saturation;
  - **LUT**: `.cube` 1D/3D import (copy to `runtime_local/luts`, write manifest including SHA-256),
    Strength, input space (Cineon Log / sRGB / PQ); **If the input space does not match the content domain, it will be rejected and prompted**,
    No more silence and chaos;
  - **Group "eyes"**: Each group can be temporarily disabled (processed as neutral during baking, **value retained**), used for A/B to determine what role a certain group plays;
  - **One-click restore/undo/redo** (32-step history), **copy/paste** color settings, **press and hold to see original image**
    (Achieved with neutral color grading, without rebuilding the pipeline);
- **Named Color Presets**: Save/Apply/Delete + `.vpcolor` Export/Import (schema v19; old files continue to be readable according to version number);
- **Output jitter**: Add TPDF jitter before 8-bit (1/255) and 10-bit (1/1023) to turn the quantization error into noise.
  Actual measurement:`contrast=-100` Pressed grayscale slope, the longest continuous same code value **16 px → 5 px**;
- **HDR**: Color correction in linear domain, tone mapping **before** (+1 EV error from independent BT.2390 reference PQ 0.0012 / HLG 1.0e-5);
  HDR export writes the MaxCLL/MaxFALL of the source as it is `clli`; **Explicit warning of "not recalculated"** when color grading is enabled (does not silently write wrong metadata);
- **Three entries are consistent**: screenshot vs exported frame PSNR **51.9 dB** (color correction on) / **50.3 dB** (off).

## 2. Problems fixed after 1.3.0 (one by one, listed by symptoms seen by users)

### 2.1 Playback/Media

1. **IMAX/HEVC MKV cannot be opened** → Added D3D11VA hardware decoding path (private D3D11 device decoding, NT handle shared to
   D3D12 diagram, GPU fence synchronization does not fall into the CPU). Actual machine:`IMAX…ZhiLuan.mkv` 3840×2024@60, 12 seconds smoke
   696 Frame 0 failed, track prefill OK.
2. 4K HEVC playback/link fluency and subtitles (including MKV encapsulated subtitles, automatic alignment of independent subtitle files) - multi-format subtitle engine,
   Dual language, style, offset and automatic alignment batch access (`79c1fa2`). 
3. **Failed to export the last frame/missing frame in the entire slot** → CFR frame generation (repeat the previous frame, no forged interpolation) + phase re-anchoring;
   >Still hard failed outside slot 2 or grid.
4. **Some machines fail to export directly** → `6c70eb2`: NVENC apiVersion fallback, CFR last frame adsorption,
   Export under present-sink frame generation path.
5. **PS5 Streaming "Unable to open video"** (first frame aborted) → `015f8a4` Fix broken else binding for audio entry insert statements.
6. **PS5 streaming "cannot connect", and the more you try again, the more unable to connect** → PS5 will take up the previous session for about 20 seconds (`RP_IN_USE`), 
   The old backoff of 1/2/4 seconds will inevitably hit the window → changed to 10/20/40 seconds and written on the interface as "releasing the previous streaming session".

### 2.2 capture card

7. **OBS/Tik Tok Live Companion "Cannot Recognize Veyra"** → Capture window title is overwritten by the connection string (regarded as a file name) → Fixed
    (`cd3e829`). 
8. **RGB24 capture image inversion/narrowing** → direct connection top-down negotiation + manual up and down flip switch (`87ad4cd`, `015f8a4`). 
9. **Native format (YUY2/NV12/RGB) capture only 2 frames before repeatedly reconnecting** (1.3.2beta1 regression) → Misused by frame pool modification
   Uncompressed path → fix back mailbox rotation (`3eae1e1` / `3eafae1`); 2 minutes of real machine retest for each of the four paths, 0 dropped frames.
10. **MPEG/MJPEG capture has high latency** → The compression format no longer uses the system decoder: direct device connection + own decoding worker
    (Bounded queue discards the old and keeps the new) + H.264/HEVC uses D3D12VA + Frame pool contract; each frame on the picture side CPU P95 1080p 1.99→0.36ms,
    4K 6.22→0.92ms. 
11. **Decode worker reuses frames still held by the caller** (will cause screen blur/crash)→ `35e5593` repair.
12. **N2 "Two copies merged" measured negative returns** → Overall rollback (`383e1b5`), do not leave negative optimization in the product.
13. ** The capture color A/B tool double plane crashes out of bounds ** → Fixed, both paths can produce comparison images.
14. **H.264/HEVC capture card cannot display the screen** → in-band parameter set and `MPEG2VIDEOINFO` four forms
    (Annex-B/avcC/hvcC/length prefix) All parsed.
15. capture link N1/N3/N4 (pixel-by-pixel conversion to GPU, format sorting and delay gear, video pin buffer negotiation);
    10bit compressed input is temporarily downgraded to 8bit and a warning is written (HDR compression capture is not implemented).

### 2.3 Audio

16. ** capture Dolby/DTS silent (5.1 cannot be used)** → Bit stream decoding: AC-3 / E-AC-3 / TrueHD / DTS / DTS-HD,
    Contains IEC 61937 decoding, decoding back to PCM into existing 5.1 pipelines.
17. ** The capture audio entrance cannot be selected** → Added "capture audio (change requires reconnection)" in the capture panel: automatic/forced linear PCM/bit stream priority.
18. **AVerMedia GC553G2/GC553PRO/GC575 5.1** → Armed non-PCM carrier pass-through + read-only IEC 61937 probe +
    **Identification by device tree** (no longer relies on DirectShow path). **Not passed the real card (this machine does not have these cards)**.

### 2.4 Frame generation / super resolution

19. **XeSS selects 2X silent failure** (determined as "no need to unlock" → the entire file returns to native rendering, which is equivalent to no frame generation) → 2X takes the Intel native path.
20. **XeSS >2X uneven rhythm** (one string crowded together + one empty section) → handed over to the provider's own scheduler;
    4K/30fps 4X measured same burst spacing mean 8.30ms (target 8.33).
21. **XeSS/FSR switching and exit crash, area does not follow zoom/pan** → `870358c`(view-aware area, provider teardown,
    Switch upper limit)+ `0d3c073`(Cumulative commit count vs. application side FG timing).
22. **RTX 30 (after unlocked)`FG.Available=false`** → NVAPI architecture camouflage, enabled by default in 30 series, automatic fallback if failed;
    Forcing CreateFeature on 3060 will hang → change to fail-closed (`298c306`). 
23. **40 series multi-frame limit** Clarification: After the patch, the reporting limit is 5 (6X), and "Blackwell only" is just a branch that is skipped.
24. **AMD FSR frame generation cannot switch back to DLSS** → **1.4.0 directly removes the entry from the interface** (the backend is retained, and the old settings automatically fall back to DLSS).

### 2.5 Color page (new features in this round, and problems fixed at the same time)

25. **Color correction parameters are not real-time** (NR must be turned on and off to take effect) → The engine adds the "real-time uniform update with the same revision" path.
26. **Adjustment is not visible during pause** → The pause path uses the cached source frame to re-pass the image (the color is blended in the ingest).
27. **Loading `.cube` Probability of crash** (`0xC0000409`) → out-of-bounds read of interval construction of two temporary objects → one conversion.
28. **Export (video + large image) without applying color correction at all** → Two export links are missing `color` field.
29. Color page **Preset/LUT two dropdowns are always empty** → Controls hang on the scroll panel but are addressed as subwindows of window.
30. **The selected items are cleared after saving the preset** → Fixed reset when refreshing the drop-down.
31. **`.cube` The upload line spacing does not meet D3D12's 256-byte alignment** (2/3/17/33 and other sizes are all centered).
32. **Change the shader but not recompile** (dxc dependency is missing `ColorGrade.hlsli`) → I almost misjudged the color logic error as a code problem.
33. **The point curve is a polyline, not a curve** → Change to a monotonic cubic spline (Fritsch–Carlson).
34. **The dark part of the curve has its own fake "angle"** → The starting point of the polyline is initialized to the lower left corner of the canvas.
35. **The end points at both ends of the curve cannot be dragged** → Release the end points x/y (only constrained by adjacent points).
36. **The color mixer adjusts the red hue and takes away the face** → The color band is changed to match the display reference area + half-width 45° → 32° + smoothstep.
37. **There is no response when clicking the "eye" of the group** → The control is built to the error page + the interval matching swallow notification of the branch is cancelled.
38. **bypass recursive stack overflow** → Forgot to clear the mask when baking.
39. **Color graded titles are cut in half by scrolling** → Grouped titles are changed to ceiling.
40. **The color page has a row of gray sliders, unlike professional tools** → Five batches of UI rework (gradient track, numerical text, four-color wheel, curve editor,
    Color dot bar, undo/redo/copy/paste/hold to see the original image, the panel is wider by default (320→392).
41. **Two settings memory bugs**(`ui-preferences.v1` v3 write 6 read 5; NR culling area inspector range 0..3→0..4).

### 2.6 Tools and Infrastructure

42. Tool layer watchdog and memory gate: prevent the verification layer from hanging and exploding the memory.
43. Hidden dangers of version number stamping:`VEYRA_DISPLAY_VERSION` It is a CMake cache variable. Changing the default value will not take effect →
    1.4.0 EXEs were covered `1.3.2beta4`; Now if the cache version is inconsistent with the project version, alignment will be forced.

### 2.7 Root cause comparison table of color page defects (details)

| question | root cause | Influence |
| --- | --- | --- |
| **Color adjustment parameters are not real-time**, NR must be turned on and off to take effect | The engine only applies settings when revision changes, and color parameters by design **never** change revision (pure uniform updates) → never seen by the rendering thread | The panel numbers are moving but the screen is not moving (the first acceptance feedback from the user) |
| **Adjustments invisible while paused** | Color correction is integrated in ingest dispatch. The pause path only re-presents and does not run process() → the new table is not uploaded to the GPU. | "You have to play it to see it." |
| **Loading `.cube` Probability of crash** | Log handle `lutNameString().begin()` with another temporary object `.end()` Composed interval, the length is a garbage value → out-of-bounds read (`0xC0000409`) | Any user selecting a LUT may crash |
| **Export (video + large image) without applying color correction at all** | Two export links were missed when building the map. `color` Field | There is color correction in the preview, but not in the export. |
| Color page preset/LUT **Both drop-downs are always empty** | The control is hanging on the scroll panel, but using `SendDlgItemMessageW(window,…)` | Clicking "Apply" always prompts you to select a preset first. |
| After saving the preset **selected items are cleared** | Fixed resetting to "(no preset selected)" when refreshing dropdown | If you use it immediately after saving, it will inevitably fail. |
| `.cube` Upload line spacing does not meet D3D12's 256-byte alignment | `rowPitch=size*16`(2/3/17/33 and other common sizes are all in) | The driver can read and write the staging buffer out of bounds |
| **Changed the shader without recompiling** | `cmake/VeyraShaders.cmake` The dxc dependency is not listed `ColorGrade.hlsli` | After changing the color core header file, the program continues to run the old shader (almost misjudged as a logic error) |
| A point curve is a polyline, not a curve** | `pointCurve` It is piecewise linear | The curve has hard angles, and the picture effect is also folded. |
| The dark part of the curve has its own "angle" | When drawing a polyline, the starting point is initialized to the lower left corner of the canvas, not the value of the curve at x=0 | Preview lies (actual processing is right) |
| There is no response after clicking the group "eye" | The control was built into the wrong inspector page + the new undo branch swallowed its notifications with range matching | Function not available |
| Color correction chain and parameter baking **Recursive stack overflow** | In the bypass branch `bake(masked)` Forgot to clear the mask | Unit tests crash directly |

## 3. Additional details: Export/Media Compatibility

- **CFR whole slot gap frame generation**: When the export encounters a missing frame that "falls on the grid and moves forward 1-2 slots", it will be filled with **repeat of the previous real frame**
  (repeated rather than spurious interpolation, PSNR 43.6 dB vs first frame after hole 20.5 dB proves to be a repeat), complete re-anchored phase;
  >2 slots or off-grid jitter still fails hard. Fixed feedback such as "Export failed at 99%/frames missing at the end";
- **IMAX/HEVC MKV cannot be opened**: Added **D3D11VA hardware decoding path** (private D3D11 device decoding, NT handle shared to D3D12 image,
  GPU fence synchronization does not affect the CPU). Real machine verification:`IMAX.Laser.Pre.Show.New.2160P.DDP5.1.Atmos-ZhiLuan.mkv`
  → HEVC 3840×2024@60 normal decoding, 12 seconds smoke `frames=696 failed=false processedFps=60.00`; 
- 4K HEVC playback links and subtitles (including MKV encapsulated subtitles and automatic alignment of independent subtitle files) have been modified/added in previous rounds.

## 4. Additional details: Audio

- **AVerMedia 5.1 Passthrough** for GC553G2/GC553PRO/GC575: Identify capture card by device tree (not DirectShow path),
  Arms non-PCM carriers to allow Dolby/DTS bitstreams to flow to the receiver intact; plus a **read-only IEC 61937 carrier probe** for diagnostics.
  **Note: This machine does not have these cards, only the unit test has passed, and it must be tested by the card user. **

## 5. Additional details: capture link and actual measurement

- N1 pixel-by-pixel conversion is moved to the GPU, N3 format sorting and delayed annotation, and N4 video pin buffer negotiation (the measured negative income of N2 has been fully rolled back);
- MPEG/compression chain: MJPEG device direct connection + self-decoding worker + D3D12VA backend + frame pool contract (both have 2 minutes of real machine retest);
- 1080p YUY2 actual measurement: 2 minutes each time the color correction link is turned on/off - **0.037 ms more GPU time per frame**, software side
  ingress→present-return latency **no measurable change**, both rounds are full 60 fps, zero dropped frames.

## 6. Additional details: frame generation / super resolution

- Capability-driven **2X–6X** multi-frame generation; XeSS MFG unlocked (OptiScaler XeFG port with provider identity and rollback);
- RTX 30 (Ampere) architecture camouflage path and 3060 real machine troubleshooting; 40 series MFG unlocking research;
- AMD FSR super resolution (3.1.x, N card available) accesses the SR stage;
- **1.4.0 Removed items**: **AMD FSR frame generation interface entrance has been deleted** (users reported that switching back to DLSS is easy to get stuck and the effect is average).
  Engine backend reserved (`--fg-fsr`, the probe is still available), if FSR is saved in the old settings, it will automatically switch back to DLSS when it is opened and write it in the log.

## 7. Known boundaries (do not assume they have been passed)

1. Glass-to-glass (capture card → screen) latency **not physically measured**; the 0.037 ms above is an in-process metric;
2. AVerMedia 5.1 pass-through has not passed the real card; 10-bit P010, AMD/Intel combination, full-length playback has not been tested;
3. The P2/P3 items of color page P1 (texture/sharpness/dehazing, point color, lens profile, etc.) are not done;
4. HDR exported MaxCLL/MaxFALL **not recalculated** (just brought as-is and marked).

## 8. How to inspect this package?

`docs/RELEASE_NOTES.md` In the same directory `README.md` There is a function index; the color page is in **Professional Mode → Color** tab;
The capture card format is selected in the capture panel (YUY2/NV12, etc.); exported in the export tab. If any of the items is incorrect, please directly report the specific file name/format/
capture card model and log (`logs/veyra-app.log`). 

## 9. Actual measurement comparison chart

**MJPEG/compression capture link (2 minutes real machine retest, native machine ¥30 UVC, no enhancement)**

![MJPEG capture before and after link optimization](../../images/1.4.0/mjpeg-latency.png)

**YUY2 and other native format capture links (same baseline, multiple samples each)**

![Native capture link before and after optimization](../../images/1.4.0/native-latency.png)

**Before and after the color grading link is turned on (capture card YUY2 1080p60, 2 minutes each)**

![Delay changes before and after color grading is turned on](../../images/1.4.0/colour-latency.png)

## 10. Support and feedback

If this project helps you, you can buy the author a cup of coffee (scan the QR code on WeChat, it is completely voluntary and will not affect any functions);
If you have any questions or want to get the beta version as soon as possible, please join the group.

![WeChat Sponsored](../../images/1.4.0/donate-wechat.jpg) ![Veyra communication group / bug feedback / beta](../../images/1.4.0/community-group.jpg)

