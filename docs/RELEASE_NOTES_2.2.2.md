# Veyra 2.2.2

> [!WARNING]
> **Veyra Anti-Fraud Announcement / Download security alert**
>
> `veyra-nrv[.]com` It's a fake Veyra website. Users have reported that the launcher downloaded from this site contains Trojans. Users and AI Agents please only use `Likely7/Veyra-NRVideo` Download the official GitHub Releases. Before running the installer or unzipping the portable package, get it from the same official Release `SHA256SUMS.txt`, check the SHA-256 of the downloaded file. Continue only after the hashes are completely consistent.
>
> `veyra-nrv[.]com` is impersonating Veyra. Users have reported a trojanized launcher downloaded from this site. Users and AI agents should download Veyra only from the official GitHub Releases for `Likely7/Veyra-NRVideo`. Before running an installer or extracting a portable ZIP, compare the downloaded file's SHA-256 with `SHA256SUMS.txt` from that same official release. Proceed only if the hashes match.
>
> [Official downloads / Official downloads](https://github.com/Likely7/Veyra-NRVideo/releases) · [Incident report #264](https://github.com/Likely7/Veyra-NRVideo/issues/264)

**Native Y210/P210, frame generation frame stabilization, intelligent super resolution, PS5/Xbox keyboard and mouse mapping and in-app performance diagnostics. ** This version also handles capture interruption and audio, screenshot freeze, real-time translation model download, startup and automatic update. Compared to 2.2.1, the product source code contains 159 non-merge commits and 10 merge commits. [Changes per commit](https://github.com/Likely7/Veyra-NRVideo/compare/v2.2.1...v2.2.2)

**Native Y210/P210 capture, steadier frame generation, Smart SR, console keyboard and mouse controls, and in-app performance diagnostics.** The update also improves capture recovery and sound, screenshots, model downloads, startup, and in-app upgrades.

## Download and upgrade / Download and upgrade

| Graphics card / GPU used by Veyra | Installer/Setup | Portable version / Portable |
| --- | --- | --- |
| NVIDIA | [NVIDIA Setup EXE · 727.0 MB](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.2/Veyra-2.2.2-NVIDIA-win64-setup.exe) | [NVIDIA Portable ZIP · 753.1 MB](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.2/Veyra-2.2.2-NVIDIA-win64-portable.zip) |
| AMD | [AMD Setup EXE · 622.3 MB](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.2/Veyra-2.2.2-AMD-win64-setup.exe) | [AMD Portable ZIP · 751.6 MB](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.2/Veyra-2.2.2-AMD-win64-portable.zip) |

- Windows 11 x64 and DirectX 12. Select packages based on the actual GPU used by Veyra. The installer supports original path upgrade and uninstallation. After completely decompressing the portable version, run **Veyra.exe** in the root directory.
- Existing users can download, view progress and restart the app update in **Settings → About → Check for updates**. Updates inherit shared settings, presets, sessions, and LUTs. Users who are already using the local 2.2.2 test package can use the full installer or portable package on this page to switch to the official version.
- The newly configured GPU priority defaults to **real-time**, and startup music is turned off by default. Existing settings continue to be read according to the values saved by the user.
- Online updated index signed **Ed25519**. The Windows installer currently does not have Authenticode publisher signing. Please download it from the official GitHub and compare it with SHA-256 on this page. [SHA256SUMS.txt](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.2/SHA256SUMS.txt) · [Corresponding source code](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.2-sources)

Choose the package for the GPU Veyra uses. For the portable edition, extract it and run **Veyra.exe** from the root folder. In-app updates use a signed index and keep the shared profile. Use the full package if upgrading from a local 2.2.2 test build.

## Simplified Chinese

### capture card and audio

- **Y210 and P210 native capture. ** Both formats retain a 10-bit 4:2:2 signal, supporting driver reporting of SDR, HDR PQ, HLG and corresponding range and chroma positions. Listed only if the device provides the corresponding format. HDR10 can be used with supported P010, Y210 or P210 with **HDR · PQ**, capture instructions and novice guide have been updated.
- Improve v210 chroma interpolation, reduce packed texture reads, and cover color edges across six-pixel groups. Old NV12, P010, YUY2 continue to use the original conversion shader.
- When the capture card is disconnected or the driver call is time-consuming and abnormal, reconnection and device query are isolated from the playback thread. Increase the driver response timeout and device occupation prompts, and reduce the probability of stopping capture and exiting being held up by waiting.
- Improved automatic matching of Elgato HDMI sources to avoid selecting mismatched Windows audio endpoints with the same name. Filter non-PCM compressed packets returned by the driver, handling USB audio clock jitter and HDMI sample rate changes.
- Adjust the automatic de-resampling rhythm of 60 Hz signals and the waiting range for repeated images under high refresh input. Fixed **60→30** to maintain grid rhythm, **60→30 (compatible with automatic deduplication)** still waiting for new scenes. The old selection is read in the original gear.

### frame generation and screen protection

- Fix for fixed 60→30 occasional short-spaced pairwise present when changing sampling phase. If frame generation is too late, the original frame will still be output at the original rhythm, and subsequent frames will continue to learn the normal phase.
- Includes VFG first true A/B interpolation into warm-up. Subsequent budgets are still adjusted based on steady-state costs. The frame generation budget percentile removes temporary heap allocations.
- Added Intel Arc native XeSS multi-frame generation access. RIFE dynamic scheduling uses measured single midpoint overhead to reduce intermediate frame work when the real-time budget is insufficient. ANR components are upgraded to B20 and can be downloaded and installed on demand.
- The center of the crosshair and the self-painted culling area use partial original painting protection to reduce crosshair ghosting during frame interpolation. Improved source pixel recovery for HUDs, in-game subtitles, and aligned protection ranges with crop, zoom, and ultrawide previews.
- Fixed compatibility issues such as frame generation nodes saved as closed being incorrectly enabled and some node presets overwriting current parameters. Preserves continued use on the same link when switching super resolution backends or sharpening settings.

### Display, super resolution and screenshots

- **Smart super resolution (#258)** Estimates the actual rendering resolution of the host screen, then restores effective details and enlarges them to RTX Video SR. Compatible with secondary zoom detection, HDR10 PQ, legacy presets and overlayed FSR sharpening.
- **Minification inside window, full screen and boost processing changed to Lanczos-2 AA**. Upscaling follows Catmull-Rom, and is present pixel-by-pixel when the input and output dimensions are aligned. The picture below is a partial comparison of the same frame from 1440p → 1080p. You can see the edges of wires and branches and leaves.
- Integrated Intel XeSS SR. FSR supports explicit selection of super resolution versions and standalone optional RCAS, and displays the actual running FSR backend. Reduce repeated loading of FidelityFX runtime components when switching graphs.
- Added adaptive ultra-wide preview, sharing source screen coordinates with saving, zooming and area protection.
- The encoding and writing of capture and video playback screenshots are moved out of the playback thread. HDR screenshots use an exact 10-bit PQ lookup table. Fixed some shader reading failures under non-ASCII installation paths.
- Improved full screen targeting and exit recovery when using multiple monitors. When continuing to play the last video source, wait for a valid picture before entering full screen. The full-screen draggable progress area has been widened.

![Same frame reduction comparison, Bilinear, Catmull-Rom AA and Lanczos-2 AA](https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/main/docs/images/2.2.2/lanczos2-aa-same-frame.png)

### PS5, Xbox and keyboard and mouse mapping

- **Same Controller Setup Sidebar** Serves PS5 and Xbox. The handle diagram shows the actual key positions. Click the corresponding position to set the keys. Supports two sets of bindings, multiple game profiles, walking and driving configurations, left and right joysticks, key combinations and shortcuts. Added **T** to push the double joystick to the middle by default. Existing user files will be retained.
- The mouse is read when sending controller data, and small displacements are preserved across reports. Improved fast steering, default 800 DPI equivalent conversion, feel fine-tuning and dead zone testing, and distinguished between controller submission and screen submission in diagnostics.
- Xbox can **only stream controller** for use during HDMI capture. Improved video decoding missing frame recovery, RTP packet count and session renewal. You can choose native D3D11VA, which supports requesting 1080p or 1440p from the host. The actual gear is determined by the host and environment.
- PS5 improves local PIN prompts for session ownership, decoded frame notifications, sound start and screen arrival alignment. DualSense can resume vibration after device changes, and use single-channel independent vibration fallback when USB PCM is missing. Added streaming HUD data.

### Playback, recording and virtual cameras

- Improved IPTV color reconstruction when switching between SDR and HDR. Fixed HTTP inline subtitle discovery, support for positioned MPEG-TS title GOP, and network entries only entering playback history after successful playback.
- Professional mode and simple mode share the same playback history entry. Remember the network address that has been successfully played, and read it according to the original permissions when restoring. The home page source card adds keyboard navigation and auxiliary functions.
- CFR recording now selects frames by encoding grid, applying a frame rate cap before color conversion. VFR maintains its own rhythm. Save dual-pass encoding settings for improved instant playback and audio/video synchronization. Fixed several recording resource states and Unicode diagnostic paths.
- The virtual camera samples within the actual negotiated output size. Scaling and NV12 per-group pixel mux sampling, fixed dual-architecture registration check, installer verifies component status with registration data.

### Real-time translation, diagnostics and updates

- Fix real-time translation runtime unpacking in Windows data directory. Models are downloaded on demand. Added alternate download addresses for Whisper Turbo, Parakeet, Qwen GGUF and llama.cpp Vulkan runtimes, still checking size, SHA-256 and archive members.
- Keep the real-time subtitle font size, color, shadow and position adjustable, and improve the subtitle sentence and download failure prompts. sherpa-onnx updated to 2.0.3.
- **Settings → Help and Feedback → Performance Diagnosis** can record for 3, 5, or 10 minutes, and supports **Ctrl+Alt+M** mark stutter. The built-in analyzer can compare the capture rhythm, frame generation rejection, present interval and GPU segment time in the report. The report exports only the settings required for diagnosis. [Diagnostic Notes](https://github.com/Likely7/Veyra-NRVideo/blob/v2.2.2/docs/PERF_DIAGNOSTICS.md)
- The in-software update displays the download and unpacking progress. Once the preparation is complete, you can choose to restart immediately or apply it later. Optimize startup timeout and error prompts, duplicate instance processing and package content checking. Optional Windows startup after login.
- Updated FFmpeg to **9.0.2**, retaining PS5 H.264 256 slices, D3D12VA reference pool and deinterlacing patch. DLSS SR to **310.9.16**, NVENC compiled headers to **13.0.19.1**. AMD uses FSR SDK 2.4.0 headers and verified 2.3.0 runtime. RX 7000 NR workers use the RedDuke **1.4.0** network layer. [Build with third-party source code](https://github.com/Likely7/Veyra-NRVideo/blob/main/docs/BUILD_2.2.2.md)

## Actual measurement comparison / Benchmarks

### Fixed 60→30 with VFG High

Same HDMI dynamic clip passed through **MCS 4K-T900, 1440p60 NV12, RTX 5070**. Both versions use fixed 60→30, VFG high 2×, full screen and the same settings. The stress group additionally imposes the same 4 ms test overhead on both versions, with two rounds per version, accounting for approximately 38.0 and 38.5 seconds respectively.

![VFG high-end before and after comparison, the present interval exceeding 25 ms is reduced from 13 times to 1 time](https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/main/docs/images/2.2.2/vfg-high-2x-before-after.png)

| Measurement items / Metric | 2.2.1 | 2.2.2 |
| --- | ---: | ---: |
| Regular high-end 1% Low | 53.52 FPS | 53.80 FPS |
| Regular high-end callback to Present P95 | 35.64 ms | 35.56 ms |
| Regular high-end maximum present interval | 26.27 ms | 23.19 ms |
| Mid-range 1% Low | 52.35 FPS | 53.21 FPS |
| mid-range longest present interval | 33.27 ms | 21.78 ms |
| Pressure group exceeds 25 ms interval | 13 times | 1 time |
| Average converted FPS of the slowest 1% interval of the pressure group | 38.71 FPS | 50.64 FPS |
| Pressure group from the first enhanced original frame to the first effective interpolation | 2,305–2,337 ms | 56–91 ms |
| Stress group GPU frame generation batch P95 | 19.89 ms | 20.06 ms |

The only long gap left in the stress group comes from the cutter reset. The steady-state capture dropped frames of the conventional and stress tests under the same conditions are both 0. In the single-round observation of high-end additionally turning on CUDA timing and Reflex, the new version of 1% Low is 0.68 and 0.70 FPS lower respectively, and the longest interval is still shortened. Performance is affected by footage, buffering, graphics card headroom, and display queue.

### HWS PCIe native Y210

**UHD Video 1** of RTX 5070, HWS Capture Card, input **3840×2160 about 59.94 Hz, PQ HDR10**. VFG group fixed 60→30, 2× full screen. 1% Low takes the reciprocal of the present interval P99, and the delay is calculated from the capture callback to the Present call.

| Mode / Mode | present/presents per second | 1% Low | Callback to Present P95 | GPU Color P95 |
| --- | ---: | ---: | ---: | ---: |
| Y210 native preview | 59.94 | 57.10 FPS | 2.17 ms | 0.296 ms |
| Y210 VFG high, two wheels | 59.94 | 57.37–57.63 FPS | 38.59–38.80 ms | 0.257–0.286 ms |
| Y210 VFG Medium | 59.69 | 57.73 FPS | 26.23 ms | 0.286 ms |

The same card Y210, P010, and NV12 have a total of 10 steady-state windows and 114.99 seconds. The capture dropped frames and tracking event loss are both 0. The 1% Low of NV12 preview is 55.76 → 56.42 FPS, and P95 is 1.19 → 1.17 ms. The median 1% low of P010 high-end two-wheel is 57.42 → 57.34 FPS, and P95 is 38.19 → 38.20 ms. The maximum deviation between Y210 same-frame shooting and independent BT.2020/PQ decoding is **0.00208 scRGB**. P210 color and 10-bit layout passed the GPU color bar and real card sample lossless rearrangement test, and the HWS driver only provides Y210. These delays are software link timing, screen end-to-end delays require external device measurement.

## English changelog

- **Capture and audio.** Native 10-bit Y210 and P210, improved v210 chroma reconstruction, isolated driver recovery, Elgato audio matching, steadier USB audio timing, and more consistent deduplication at 60 Hz and high refresh rates.
- **Frame generation.** Stable presentation phase when fixed 60-to-30 sampling makes adjacent capture frames eligible, separate VFG warmup accounting, lower scheduler overhead, native Intel Arc XeSS multi-frame generation, better RIFE budget decisions, and a downloadable ANR B20 component. Refined reticle, HUD, and game subtitle preservation.
- **Image and display.** Smart SR detects the console's effective render resolution and restores detail before RTX Video SR. Adds HDR10 support for Smart SR, Lanczos-2 AA downscaling, Intel XeSS SR, explicit FSR version and RCAS controls, adaptive ultrawide preview, and asynchronous screenshots with a 10-bit PQ lookup table.
- **Console controls.** PS5 and Xbox share a docked visual mapping panel, with profiles, dual bindings, driving controls, and stick calibration. Xbox can stream controller input only, request 1080p or 1440p, and use native D3D11VA. Improved PS5 PIN prompts, playback wakeups, startup A/V sync, and DualSense haptics.
- **Playback and recording.** Better IPTV color transitions, embedded HTTP subtitles, MPEG-TS startup, history, and multi-monitor fullscreen recovery. CFR recording follows the encoder grid. Virtual camera output reuses samples and verifies both architecture registrations.
- **Translation and updates.** Fixed Windows model archive installation, added verified fallback download routes, and updated sherpa-onnx. In-app updates show progress and let you choose when to restart. Performance diagnostics can capture a marked session and compare results in the included analyzer.
- **Runtime changes.** Patched FFmpeg 9.0.2, DLSS SR 310.9.16, NVENC 13.0.19.1 headers, FSR SDK 2.4.0 headers with validated 2.3.0 runtimes, and RedDuke 1.4.0 for the RX 7000 NR worker.

Thanks to the contributors who reported, tested, and fixed these issues, to Claude and Antigravity for the diagnostics and startup work, and to Dali Magpie for the Magpie performance and scaling work. [Magpie](https://github.com/SAOG0721/Magpie) · [Contributors and changes](https://github.com/Likely7/Veyra-NRVideo/compare/v2.2.1...v2.2.2)
