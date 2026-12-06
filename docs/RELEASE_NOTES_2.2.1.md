# Veyra 2.2.1

**Thanks to Dali Magpie ([SAOG0721/Magpie](https://github.com/SAOG0721/Magpie)) provides some performance optimization and analysis for 2.2.1. ** This release incorporates contributions from FSR optical flow resampling, frame-by-frame percentile statistics overhead reduction, VFG history maintenance paths, and frame-by-frame diagnostics.

**Thanks to Dali Magpie of [SAOG0721/Magpie](https://github.com/SAOG0721/Magpie) for contributing performance analysis and optimizations to 2.2.1.** This release incorporates work on FSR motion resampling, frame-time statistics, VFG history handling, and frame-by-frame diagnostics.

## Simplified Chinese

### capture, audio and recording

- **Cold start will broadcast the original painting first. ** Capture card and screen capture will display the original painting first, and the enhanced model will take over after preparation is completed in the background. Pausing or changing settings during loading are also handled accordingly. The professional mode source bar displays the progress. After the capture is completed, it enters professional mode.
- Improved pacing, close timestamps, and choppy frame handling for raw captures such as NV12, YUY2, etc. Fixed stutter false positives during frame generation capacity and phase waits, unexpected low frames, and pauses. Ending statistics include drained original and generated frames.
- **Three levels are provided for deduplication. ** "60→30" maintains a fixed sampling rhythm, and 30 FPS content is aligned with the first frame of each group. "60→30 (compatible with automatic deduplication)" can skip duplicate screens when the content is below 30 FPS. "Automatic removal" is detected by content. When upgrading, the 60→30 saved in 2.2.0 will continue to correspond to the compatible files.
- When the capture card fails to start, it can conditionally fall back to the screen only, limiting frameless restart and device re-enumeration. Record failed DirectShow clock calls and Windows error codes, detail resource usage, device arrival/removal and recovery prompts. The launcher can bring up an existing window, confirm that the old process has exited, and then resume capture.
- Capture cards such as Elgato support independent start and stop of local monitoring, and recording still reads the capture audio track. Default decodes PCM; optional HDMI compressed stream passthrough and AC-3 playback. NV12/P010 etc. complete chroma interpolation, MJPEG manual clipping/full frame preservation to GPU conversion. The interface shows the actual capture format and HDR signal.
- **Odd crops can be recorded and saved for instant playback. ** The encoding size of NV12/P010 is padded upward to an even number. During conversion, the last column or row of the edge is copied and the original painting is retained. Screen capture continues to provide window/monitor video viewing portals, removes gaming mouse penetration, and provides Magpie links at the portal.
- Improved AMD FreeSync recognition, fixed refresh present and persistent tearing diagnostics. Full screen can display frame rate statistics synthesized into the present picture, retaining the classic full screen output option.

### frame generation, super resolution and image quality

- **Sight and HUD protection. ** Supports automatic center sight, user frame selection and dynamic HUD, and the culling area can be set according to the effect range. After stable recognition, use dots, thin crosses or box shapes to partially synthesize to avoid freezing the entire background.
- **Video denoising. ** Adjust brightness grain and color noise separately, support SDR and P010 HDR, turned off by default. List mode handles at source size, node mode can be put into independent denoising nodes. For the source of the algorithm, see [Third Party License](../THIRD_PARTY_NOTICES.md). 
- ** super resolution adds NVIDIA Image Scaling and AMD VideoSR. ** AMD VideoSR uses the verified D3D12 path, and previously selected experimental files will be migrated to compatible files. FSR handles more HDR/BGRA formats, optical flow is resampled to the correct size and pixel units, and the two segments of dual super resolution deliver motion information at their respective sizes.
- **Reduce redundant GPU work. ** Texture and negative deblur skip low-resolution statistics and double blur. When the first segment of dual super resolution is bypassed with the same size, it is directly sent to downsampling, eliminating the need for an FP16 intermediate texture and full frame copying. Frame-by-frame statistics skip percentiles that do not need to be calculated. When VFG only maintains historical frames, it skips the shot detection of this frame pair.
- The frame generation or component page can download and install ANR FG official components on demand. RIFE provides SDR 2×/3× DirectML paths using [independent components and models](RIFE_DIRECTML.md). AMD FRC enables the SUPER profile on applicable discrete graphics and resolutions. Availability of FSR 3.1 and FSR 4 ML is shown by device capability.
- Ada VFG mid-range can use compatible quality recovery when initialization or evaluation failures occur, and backend switches and restarts retain valid configurations. RX 7000 NR background initialization and completion of HIP diagnostics. Fixed preset matching when frame generation is turned off, and new effects and deduplication gears are saved on demand to separate preset files that are compatible with older versions.

### Streaming, Subtitles and Interface

- **PS5 streaming. ** Takion uses a separate 4 MiB UDP receive buffer. Delayed reconnection after disconnection, FFmpeg decoding errors entered the application log; retain the H.264 256 slice patch and add D3D12VA reference frame pool repair. Account ID guide to use Sony login path instead. Xbox software decoding preserves true negotiated dimensions.
- **Live subtitles. ** Can do local speech recognition from Veyra audio, and can also read screen text OCR or Windows subtitles. In the fast speaking speed test of the same paragraph, the waiting time for finalization is shortened, and the sentence order is preserved during speech breakpoints and backlog. The subtitle font size, color, shadow and number of lines are adjustable, and local models and inference components are downloaded on demand.
- Fixed HTTP MKV/WebM inline subtitle loading, interlaced field frequency setting, and Ctrl+V focus of the network address window. The playlist history can be cleared with one click, and both sides of the hairtail screen support independent backgrounds, which are black by default.
- Interface animations and some statistics have been increased to approximately 60 Hz. Fixes for full-screen and minimalist playbar eye button out-of-bounds, performance halo clipping, NR settings narrow panel clipping, and node coloring slider rebounding when released.
- Fixed the lock re-entry crash caused by the Windows authorization pop-up window when installing the virtual camera component. The crash log records the return address and the module it belongs to. Fixed Windows CI dependencies, packaged dual-architecture virtual cameras, unified development and inspection into the Qt main program, and cleaned up retired Win32 UI and one-time scripts.

### Measured data

| project | result |
| --- | --- |
| capture comes out with the original painting first | RTX 5070 + T900 4K60 MJPEG first frame 0.940–0.965 seconds, commit interval at enhanced takeover 17.6–18.1 ms. |
| Odd crop recording and playback | A total of 648 frames decoded for 9 SDR/HDR MP4s in the WGC test window. Complemented edge brightness difference sample P95 is 0. |
| Color grading and dual super resolution | The 16 SDR/P010 FP16 samples are consistent byte-for-byte before and after optimization. Dual super resolution 31 groups passed, and the maximum linear pixel error of the first bypass was 0.000488. |
| video denoising | The denoising GPU P95 of the RTX 5070, 60 FPS test piece is 1080p 0.114 ms, 4K 1.516 ms. |
| Crosshair synthesis | VFG 2× Medium and High each for 1440p game recording checked 159 generated frames, and background lock frames dropped from 75 to 0 each. There are still some afterimages of individual crosshairs at the beginning of the film. |
| Live subtitles | In the fast-speaking mix, Parakeet English P50 2.510 → 1.808 seconds, Whisper English 2.487 → 1.997 seconds, Whisper Chinese 2.538 → 2.088 seconds. |
| Return of the whole package | 25 sets of general checks passed, including 257 Qt Quick checks. NVIDIA and AMD each verify 108 shaders. |

Data corresponds to equipment and test conditions listed. The capture time uses the first frame and submission interval on the application side.

## English

### Capture, audio and recording

- **Show the original picture while enhancement loads.** Capture-card and screen inputs begin with a raw preview and hand over when the enhanced pipeline is ready. The Professional source bar shows progress, and capture opens in Professional mode by default.
- Improved raw capture pacing, nearby or discontinuous timestamps, generation deadlines, and end-of-playback counts. The dedup selector offers fixed 60-to-30 cadence, 60-to-30 with repeat detection, and automatic detection. The fixed option aligns to the first copy of 30 FPS content. Existing 2.2.0 half-rate settings retain the compatible policy.
- Added video-only fallback for eligible capture startup failures, bounded no-frame recovery, device arrival/removal logs and precise DirectShow errors. The launcher can raise an existing instance and verifies that the old process has exited before capture recovery.
- Local capture monitoring is independent of recorded audio. Optional HDMI bitstream passthrough and AC-3 replay supplement the default PCM route. Improved NV12/P010 chroma interpolation, manual MJPEG range and capture HDR diagnostics.
- **Recording and instant replay support odd-sized crops.** The NV12/P010 conversion extends the final column or row to an even encoding size. Screen capture remains available for viewing windows and displays. The PC gaming notice links to Magpie, and the legacy mouse passthrough is removed.
- Improved AMD FreeSync detection, fixed-refresh presentation and sustained tearing diagnostics. Added fullscreen frame statistics to the presented picture.

### Frame generation, upscaling and picture quality

- Optional centre reticle, framed HUD and dynamic HUD protection use the detected shape for compositing. Effects can be excluded selectively inside marked regions.
- Added optional video denoise with separate luma and chroma controls for SDR and P010 HDR, at source resolution in List mode and as a dedicated Node stage.
- Added NVIDIA Image Scaling and AMD VideoSR. AMD VideoSR uses the validated D3D12 route and migrates the previous experimental option. FSR supports additional HDR/BGRA input formats and scales motion to the correct size and pixel units for each upscaling pass.
- Texture and negative dehaze skip unused block statistics and two blur passes. Same-size first-stage bypass in dual upscaling feeds reduction directly and saves a full-frame FP16 copy. Frame statistics and VFG history-only paths also avoid redundant work.
- ANR FG can fetch its official runtime in the app. RIFE provides SDR 2×/3× through separately installed DirectML components and models. AMD FRC uses SUPER on eligible devices and resolutions. FSR 3.1 and FSR 4 ML availability follows hardware capability.
- Improved Ada VFG quality recovery and RX 7000 NR background startup and HIP diagnostics. Fixed preset matching with frame generation disabled and retained older preset files when new effect formats require a sidecar.

### Remote Play, captions and interface

- PS5 uses a separate 4 MiB Takion UDP receive buffer, delayed reconnect and improved FFmpeg decode logs. The build retains PS5 H.264 slice handling and includes the D3D12VA reference-frame pool fix. Updated the Account ID guide to use Sony sign-in. Xbox software decode follows the negotiated size.
- Live translation can use local speech recognition from Veyra audio, on-screen OCR or Windows captions. Faster segmentation and ordered subtitle delivery handle rapid speech and brief breaks. Text size, colour, shadow and line count are adjustable. Models and inference components download on demand.
- Fixed network MKV/WebM subtitles, field-rate handling and paste focus. Added a clear-history action and independent ultrawide side backgrounds.
- UI animations and some statistics update at approximately 60 Hz. Fixed clipped performance glows, compact NR layout, the eye button in Cinema and fullscreen, and reset-after-drag behaviour in Node colour sliders.
- Fixed virtual-camera setup re-entrancy during Windows elevation. Added module-relative crash details, pinned Windows CI dependencies, x86/x64 camera packaging and developer workflow cleanup.

### Validation

- On an RTX 5070 and T900 4K60 MJPEG, raw capture started in 0.940–0.965 s and the handover interval was 17.6–18.1 ms in application measurements.
- Nine SDR/HDR cropped recordings and replays decoded 648 frames. Sixteen SDR/P010 colour samples remained byte-identical, and 31 dual upscaling cases passed.
- VFG 2× Medium and High each produced 159 generated frames for the 1440p reticle check. Background holds fell from 75 to zero per quality, with isolated reticle ghosts at the start.
- Denoise GPU P95 was 0.114 ms at 1080p60 and 1.516 ms at 4K60 on the RTX 5070 test clips. Median English caption latency in the fast-speech mix fell from 2.510 to 1.808 s for Parakeet and from 2.487 to 1.997 s for Whisper.
- 25 regression groups passed, including 257 Qt Quick checks. Both GPU packages were checked against 108 compiled shaders.

## Community contributions / Community contributions

Thanks to the users who submitted questions, provided logs and actual measurements, and the 17 community PRs included this time. Thanks to the users who reported, logged and tested these issues, and the contributors to the 17 PRs included in this release.

- capture, streaming and GPU compatibility · [#213](https://github.com/Likely7/Veyra-NRVideo/pull/213), [#219](https://github.com/Likely7/Veyra-NRVideo/pull/219), [#233](https://github.com/Likely7/Veyra-NRVideo/pull/233), [#244](https://github.com/Likely7/Veyra-NRVideo/pull/244), [#246](https://github.com/Likely7/Veyra-NRVideo/pull/246), [#251](https://github.com/Likely7/Veyra-NRVideo/pull/251), [#253](https://github.com/Likely7/Veyra-NRVideo/pull/253), [#254](https://github.com/Likely7/Veyra-NRVideo/pull/254)
- UI, subtitles and diagnostics · [#206](https://github.com/Likely7/Veyra-NRVideo/pull/206), [#215](https://github.com/Likely7/Veyra-NRVideo/pull/215), [#228](https://github.com/Likely7/Veyra-NRVideo/pull/228), [#242](https://github.com/Likely7/Veyra-NRVideo/pull/242)
- Build and project maintenance / Build and maintenance · [#176](https://github.com/Likely7/Veyra-NRVideo/pull/176), [#198](https://github.com/Likely7/Veyra-NRVideo/pull/198), [#199](https://github.com/Likely7/Veyra-NRVideo/pull/199), [#201](https://github.com/Likely7/Veyra-NRVideo/pull/201), [#202](https://github.com/Likely7/Veyra-NRVideo/pull/202)

[Full commit from 2.2.0 to 2.2.1 / Full commit comparison](https://github.com/Likely7/Veyra-NRVideo/compare/v2.2.0...v2.2.1)

## Support / Support

[Communication group, sponsorship and Chinese and English tutorials](RELEASE_SUPPORT.md) · [Construction and corresponding source code](BUILD_2.2.1.md)
