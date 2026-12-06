### This is a custom fork. Not the official Veyra project.  

### **Do not download this version unless you know what you are doing.**

----------

It is recklessly optmized and extremely experimental, **can cause serious damage to your physical hardware**.

This fork is tailored to my specific hardware, may not work well in other setups


-----
-----
## Veyra - CodyKoInABox Edition (experimental)

Single-user fork of [Veyra](https://github.com/Likely7/Veyra-NRVideo). The warning above still applies. This is not an official Veyra release, and the download links in the upstream text further down point at Likely7/Veyra-NRVideo.

This file sits on `cursor/upstream-sync` ([#22](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/22)), which merges upstream **Veyra 2.2.4** and keeps the fork edits from merged pull requests [#8](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/8)–[#18](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/18) where 2.2.4 had not already replaced the same fix. [#12](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/12) reviewed [#8](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/8)–[#11](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/11) and added no separate behavior. [#22](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/22) is still open against `main`.

Rows below are what this branch's source does. A **code fact** is a count, a flag, or a byte size in the source. An **estimate** is arithmetic or a reason, and it was not timed on this PC. Nothing here is a measured HDMI-to-photon delay, a panel frame rate, or a VRAM reading from the RTX 4060 Ti.

### Target setup

One machine:

- Source: PlayStation 5, 1080p60, into a Razer Ripsaw (2016). Headphones stay on the PS5. This fork does not use PC audio.
- PC: Windows 10, Intel Core i9-9900K (8 cores, 16 threads), 32 GB DDR4-2400, NVIDIA GeForce RTX 4060 Ti 8 GB.
- Display: ASUS VG27AQ5A, 2560×1440, 200 Hz, variable refresh.

The features this setup uses are VFG frame generation, RTX Video Super Resolution, and color adjustments. The rest of the upstream feature list is still in this branch. Removing it is pending, in the open pull requests below.

### Priorities

1. Lowest delay first.
2. Performance headroom after that, so a higher-quality setting can be turned on with room left in the frame.

Other PCs are out of scope.

### Differences from original Veyra that are in this branch

**Capture buffer floor** ([#8](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/8)). When the frame size is known, the DirectShow allocator floor matches the buffer setting. At 1080p, Auto asks for 2 buffers and Minimum asks for 1. Unknown size and Driver Default keep the old floors (3 raw, 4 compressed, 512 KiB). The single-thread MJPEG waiting line uses that same count. H.264, HEVC, and AV1 stay at 3. Parallel MJPEG then raises that line to `max(3, workers)`, where `workers` is the live decode count. A declared `biSizeImage` between 32 KiB and 8 MiB can raise the compressed byte request above 512 KiB. **Estimate:** a smaller pool is shorter only when the driver was queueing ready samples at the old floor. The `capture-buffer` log records requested against actual.

**Capture pacing hold** ([#14](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/14)). The hold runs only for explicit VSync with variable refresh off. Automatic, tearing, and variable refresh submit when the frame is ready. Upstream ultra-low-latency mode also skips the hold. The pacer math is unchanged: after callback jitter passes 1 ms, the hold is at most half a frame and at most 8 ms. If jitter stays under 1 ms, the hold was already idle, so this change adds no wait.

**YUY2 chroma and SDR resample dither** ([#10](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/10)). 8-bit 4:2:2 (YUY2, UYVY, YVYU) follows DXVA chroma siting. Untagged, left, and top-left stay on the previous co-sited filter. Center, top, and bottom use the quarter-step blend. The SDR display blit dithers only pixels the scaler mixed (shader flag 1024). A 1:1 copy, the working frame, screenshots, and the virtual camera stay undithered. Untagged HD capture still assumes limited-range BT.709 and keeps those code values. Whether this Ripsaw tags range, matrix, or chroma siting is unknown. A PS5 output above 1080p is scaled inside the card. Prefer YUY2: MJPEG 4:2:2 is still averaged down to NV12.

**Present path** ([#11](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/11), [#16](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/16)). Live presentation uses two fixed slots, so that job is not a heap `std::function`. Upstream's discard-when-stalled path stays. Without frame generation, physical capture records the blit and `Present` before the CPU waits on the producer fence, and the one-slot mailbox is read after the queued frame has been presented. Streams, file playback, and frame generation keep their lookahead. Automatic stays `Present(0, 0)` with DXGI maximum frame latency 3. Explicit VSync stays `Present(1, 0)` with latency 1. The present spin tail is upstream 2.2.4's 0.20 ms.

**Live CPU threads** ([#17](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/17)). No thread is pinned. The graph owner (present and enhance submit) uses MMCSS `Playback`. The short DirectShow callback stays on `Pro Audio`. The VFG CUDA worker stays at normal Win32 priority, with no affinity, on this branch, and the 2.2.4 persistent CUDA context stays. [#40](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/40) moves that worker to MMCSS `Playback`. Hardware decode asks for 1 thread. On 8 physical cores the software-decode cap leaves 2 cores outside that pool (the header marks the size of that reserve as an estimate of how many roles stay busy). The resulting request at 1080p60 is 3 slice or tile threads for H.264, HEVC, and dav1d, and 2 MJPEG workers. 4K60 stops at 6. PS5 remote-play software decode uses the same live budget, slice-only, with `LOW_DELAY`.

**Live-path copies** ([#18](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/18)). A capture upload frame keeps a second buffer. While the GPU still reads the first, the next frame is written into the second, so the idle case skips the extra CPU-plane copy. Both slots busy still uses the CPU planes. The driver-to-upload copy stays, because the capture buffer has to be returned. **Code fact:** a 1080p YUY2 upload is 4,147,200 bytes. **Estimate:** a frame that used to take the CPU fallback skips two copies of that size when the second slot is free. How often the fallback runs was not measured. 1080p NV12 into the 2048-byte upload pitch is still copied row by row.

**RTX 4060 Ti 8 GB fresh profile** ([#15](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/15)). Applied when the adapter the engine will open is NVIDIA `0x2803` or `0x2805` and dedicated video memory is in `[7 GiB, 10 GiB)`. A 16 GB report stays on the product defaults. A saved chain replaces these picture settings. On a fresh session the seed turns NR, super resolution, and frame generation off, sets the frame-generation multiplier to 1, sets the video-SR tier to low (1) for when SR is later enabled, sets NR reuse to Auto, and leaves the SR target at 4K. The enhancement budget the product already uses is `800/fps` (13.333 ms at 60 fps). That is a constant in the source. Stage times in older notes were measured on other GPUs and are not results for this card. A 1440p target, tearing, and an ultra-low capture profile are pending in [#20](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/20).

**Settings performance panel** ([#13](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/13)). Settings shows counters the player already records (capture rate, decode, enhancement, present-return latency, drops, queue depth, command slots, GPU stage time) plus the existing low-latency controls. Unknown timings stay blank. Reset moves a UI baseline and leaves the engine counters alone. Home, About, and the window title mark the experimental fork. Opening the page does not write defaults.

### Compare this fork with original Veyra on this PC

**In the app:** Settings → **Compare with original** (also linked from Performance & Diagnostics).

1. **Browse…** to the original install's `veyra_qml_ui.exe`. PresentMon is found on PATH or next to the program, or pick it with **Browse…**. Without it, only CPU, memory and GPU load are compared.
2. **Open original**, stop the capture in this window, open the same input there, then **Measure**. The start delay (10 s by default) gives you time to bring the original's picture to the front.
3. Close the original, open the same input here, then **Measure this build**, and go back to the picture during the countdown.
4. The page shows both sides and the change (this build minus original) for the median, mean, P95 or P99. Green is better and red is worse. Clocks and the frame interval have no better side.

Each side is sampled for 60 s by default: per-process CPU and working set, a query-only `nvidia-smi` row each second, and PresentMon when it is available. Results go to `Documents\Veyra Compare\<date>_<time>\` (`original\`, `fork\`, `in-app-compare.md`). The page only reads. It starts the original exe and the samplers, and never closes Veyra or changes driver, clock, capture or picture settings. PresentMon display times are Windows estimates. They are not a camera or photodetector reading.

**From a terminal:** one command runs both sides and writes the full report:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools\measurement_harness\compare-veyra.ps1 `
  -OriginalExe 'C:\Program Files\Veyra\veyra_qml_ui.exe' -ForkExe 'D:\VeyraFork\veyra_qml_ui.exe'
```

`harness.py compare-hosts --work-dir <session folder>` turns a session folder from either route into `host-compare.md`, with every metric's definition. See [`tools/measurement_harness`](tools/measurement_harness/README.md). That folder also has the trace, log and image tools. `ingress_to_present_return` ends when `Present` returns. It is the software interval in the trace. Screen delay and HDMI delay are outside it.

```bash
python3 tools/measurement_harness/test_harness.py
python3 tools/measurement_harness/harness.py self-check --work-dir /tmp/veyra-measure-self-check
```

### Pending

Open pull requests, not the behavior of this branch until they merge. There is no pull request #25 or #28.

- **[#19](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/19) — decode packet reuse.** One `AVPacket` is kept and reused when the decoder has released the buffer. If the decoder still holds it, the next access unit allocates again, so those bytes are not overwritten. The payload copy stays. The compressed memcpy, the hardware-frame clone, and the free of a replaced unread clone run outside the source mutex. The clone is a reference to the decoder surface, not a pixel copy. The queue push and the decoded-frame `SetEvent` stay inside the mutex. Inter-frame queue depth stays 3. Uncompressed capture does not take this decoder. **Estimate:** allocator and memcpy time on the callback or the decode thread, not a queued frame. How long that was on the i9-9900K was not measured.
- **[#20](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/20) — 1440p / 200 Hz seed, fresh 4060 Ti 8 GB sessions only.** SR target becomes Qhd (2560×1440, scale 4/3 from 1920×1080). Frame generation stays off. The multiplier stored for when it is enabled becomes 2× (120 fps from 60). Presentation becomes explicit tearing, `Present(0, ALLOW_TEARING)`, latency cap still 3, output cap off, unused custom number 200. The capture latency profile becomes UltraLow (content-lag reserve capped at a quarter of the transport interval, faster frame-generation phase slew, heavy-load deadline margin capped at 1.2 ms, rejection hold starting at 0.4 s). UltraLow does not by itself change the DXGI present flags. `DisplayLockedPacing` is not extended to 200 Hz: tearing, variable refresh, and a 200 Hz period (50000 units of 100 ns) all fail `eligible()`. A fixed 180 Hz Automatic mode can still lock. The `(M-1)/M` hold is 1/2 at 2×. That fraction is the code. It is not a measured delay. A saved chain and a saved presentation map still replace the seed.
- **[#21](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/21) — latency export and host compare.** Per-stage export for capture, decode, enhance, and `present_return`, plus `tools/measurement_harness/collect-compare.ps1` for an original-versus-fork run. The declared 5 ms is `1000/200`. It is not a measured frame time. No C++ runtime change.
- **[#23](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/23) — skip the SDR VSR round trip before VFG.** When SDR RTX Video SR already wrote the RGBA8 image that will be presented, the graph skips the decode to linear FP16 and the second sRGB encode. PQ, HDR, a Lanczos resolve, and any post-SR linear consumer stay on the old path. The VFG worker is unchanged. **Estimate:** 88,473,600 bytes of texture traffic a frame at 2560×1440, and 199,065,600 bytes at 3840×2160. That is not a GPU time.
- **[#24](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/24) — Windows unit tests in CI.** The existing Windows player job also builds and runs the unit-test executables the player does not depend on, and it starts when Windows sources, QML, shaders, or tests change. Proprietary SDKs stay fetched at job time. This is a compile-and-test change. It is not a hardware result.
- **[#26](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/26) — unused live-graph textures.** With VFG plus standard RTX Video SR (tiers 1–4) and nothing else sampling motion, optical-flow fields, the YUY2 planar upload ring, and the work-sized zero-motion texture become 1×1. A consumer that is on still gets the full field. **Estimate, from the allocation sizes:** at 1080p YUY2 with a 4K SR target, about 28 MB of source flow fields, about 12 MB of NV12 ring, and about 33 MB of zero-motion. That is not a reading from the RTX 4060 Ti.
- **[#27](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/27) — Linux OBS filter, stacked on #26.** The filter, effect, and cube parser are deleted. Non-Windows configure exits without a target. The Windows player never loaded that module.
- **[#29](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/29) — audio, stacked on #27.** Capture is parsed as video-only. File and network playback do not start the WASAPI pipeline. The microphone thread does not start. Startup music, the sound menus, and SoundTouch go away. Some audio source files remain as shells until a later cleanup. They are not opened on the capture or playback path.
- **[#30](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/30) — recording, export, and the virtual camera, stacked on #29.** Deletes live recording, instant replay, screenshot readback, the video-export encoder, and the DirectShow virtual camera. `openPath` returns unless the path is `capture:`, `capture2:`, or `screen:`. The on-screen controls for those outputs are removed in #38. Remote Play, Moonlight, Xbox, DeckLink, and Magewell are pending in #35. The NR implementation is deleted in #36.
- **[#31](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/31) — English-only UI.** Simplified Chinese stops being the string key. The language selector and the translation-catalog loader go away. The window title, home page, About page, and fork notice say **Veyra - CodyKoInABox Edition (experimental)**. Upstream credits stay. The running UI has not been looked at on Windows.
- **[#32](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/32) — subtitles, speech recognition, and OCR, stacked on #30.** Deletes SRT/ASS/VTT parsing, embedded-track subtitles, on-screen OCR, live translation, ASR, and the radio/podcast GameSub worker. libass is no longer linked. `subtitleHold` is forced off, so the live graph does not create that pass. `SubtitleHold.cpp` is deleted in #36. Subtitle drawing in `SubtitleOverlay.cpp` is removed in #37; the file still creates the protection-outline window. Windows compile is not verified. VFG, color, dedup, HUD, Reflex, VRR, and fullscreen-stats config keys stay.
- **[#34](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/34) — keep NVIDIA VFG and standard RTX Video SR tiers 1–4, stacked on #32.** The graph description turns off every other frame-generation backend, every super-resolution quality outside 1–4, denoise, NR, anti-alias, and beauty. Saved settings are not rewritten, and the VFG backend id stays 4. DirectML VFG and the CUDA VFG backend stay. `VideoSrBackend::evaluate` accepts tiers 1–4 only. Replaced with refusals: DLSS-G, DLSS SR, XeSS frame generation and SR (including the multi-frame unlock and pacing patches), FSR and FSR4 frame generation and SR, AMF frame generation and SR, RIFE, ANR, both AMD NR backends, Video Effects SR (tiers 16–23), and the anti-alias pass. The implementations this pull request leaves compiled are deleted in #36. Windows compile is not verified.
- **[#35](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/35) — DeckLink, Magewell, Remote Play, Moonlight, and Xbox, stacked on #34.** Native DeckLink and Magewell lose their SDK implementations. `decklink::isPath` and `magewell::isProCaptureDevicePath` are false, so a Ripsaw stays on DirectShow. Remote Play, Moonlight, and Xbox session sources are deleted, and their three build switches are forced off so a cached ON does not compile the missing files. The engine `#ifdef` blocks for those sources are removed in #37.
- **[#36](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/36) — delete the unarmed model code, stacked on #35.** Removes the `.cpp` implementations of DLSS-G, DLSS SR, XeSS frame generation and SR (including the unlock and pacing patches), FSR and FSR4 frame generation and SR, AMF frame generation and SR, RIFE, ANR, both AMD NR backends, and Video Effects SR. Headers the graph still includes become empty inline refusals. Also removed: NVIDIA NR (`DlssNrRuntimeAdapter`, `NrInstance`, and the temporal, hold, and reuse passes), the SMAA lookup tables, beauty (the pass, face tracker, YuNet, Face Mesh, and the ONNX/TFLite helpers; `cmake/VeyraBeauty.cmake` is no longer included), `SubtitleHold.cpp`, and `shaders/VideoDenoise.hlsl`. VFG (CUDA and DirectML), standard RTX Video SR tiers 1–4, color, and DirectShow capture stay. Windows compile is not verified.
- **[#37](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/37) — streaming ifdefs, export queue, subtitle drawing, and the virtual-camera shader, stacked on #36.** Removes the Remote Play, Moonlight, and Xbox `#ifdef` blocks from the engine, the QML bridge, and the headers. The disabled `#else` paths stay, so capture still builds with those switches off. Deletes `ExportQueue.cpp`, `ExportStreams.cpp`, `ExportJobManager.cpp`, and `VideoExportJob.cpp`. The queue the QML model still holds does not probe or encode. `SubtitleOverlay.cpp` no longer draws subtitles; it only creates the layered window the protection outline uses. `shaders/VirtualCameraNv12.hlsl` is not built. Windows compile is not verified.
- **[#38](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/38) — last removal, the dead UI entries, stacked on #37.** Home cards and the source menus no longer list file open, a network address, PS5, PC streaming, or Xbox. Capture-card setup and screen capture stay. The top dock no longer has Export. The export shortcut does nothing, and navigation to export, subtitles, translation, audio, network, PS5, PC streaming, or Xbox is ignored. Saving a preset still opens. Settings no longer lists recording and the virtual camera, subtitles and translation, PS5 streaming, or Xbox streaming. The professional page hides screenshot, record, replay, and virtual-camera controls. The cinema bar hides the subtitle and audio buttons. Windows compile is not verified.

Small no-op shells stay compiled, because `CaptureCardSource.cpp`, `EngineController::run`, and `EnhanceGraph` still reference them and #38 does not rewrite those files: the WASAPI sink (bitstream and HDMI audio stay with it), `MediaFileSource` and the file branch, `ImageExportSink`, and the empty inline graph methods.

- **[#39](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/39) — real-frame wait after a generated frame.** The last generated frame's PTS is one output slot before the real frame. At 60 fps and 2× that slot is 8.333 ms. When the presenter has a nominal monitor period, the real frame's wait after the generated frame is capped at that period. A 200 Hz refresh is 5.000 ms, so the cap removes 3.333 ms of the slot. A 60 Hz period is longer than the slot, so that deadline does not move. Ultra-low latency with tearing, or with the variable-refresh switch on Automatic, sets the real frame due at the generated frame's deadline and removes the whole 8.333 ms slot. A batch with no generated frame is unchanged. Display-locked pacing is not rewritten. **Estimate:** the on-screen time moves by that deadline change only if the panel starts the real frame when `Present` returns. Ultra-low tearing can submit the generated frame and the real frame back to back, and the generated frame may be replaced before it scans. That was not checked on a panel. The fresh 4060 Ti seed in #20 turns UltraLow and tearing on, so both together take the zero-slot deadline. None of these times was measured on this PC.
- **[#40](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/40) — VFG worker on MMCSS Playback.** The worker joins `Playback` with a normal Win32 base and no affinity. The registration is dropped when the worker returns. If MMCSS does not start, the base stays normal. **Estimate:** on an idle i9-9900K a wait-wake already boosts the thread for the submit. The change matters when another normal-priority thread is runnable across that submit. It was not timed. It is not a frame of delay. The expected size is well under 1 ms when the machine is quiet, and a scheduling quantum when it is not.
- **[#41](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/41) — direct YUY2 reuse waits on the GPU queue.** A direct capture upload, the Ripsaw YUY2 path when the frame is already this device's upload buffer, does not memcpy into the mapped heap. If the previous same-parity fence is still open, including frame generation, the direct queue waits for it and the owner thread does not. A fence that is already complete adds no queue wait. A removed-device sentinel still fails the frame. A frame that fails the direct-upload probe keeps the CPU wait, then the memcpy. **Estimate:** at 60 fps the same parity returns about 33 ms later. If VSR plus VFG finishes inside that, the steady path only reads the fence and the change is 0 ms. How often the previous same-parity work is still running on this RTX 4060 Ti was not measured.
- **[#42](https://github.com/CodyKoInABox/Veyra-CodyKoInABox/pull/42) — next capture read overlaps VFG GPU work.** The input ring grows from two buffers to three. The next capture read is allowed once the real frame's fence has completed, while that pair's CUDA can still be running. One in-flight completion and scheduler occupancy below 2 stay the bounds, so a second extra frame cannot reuse a buffer the current pair is still reading. The worker still runs one `NvVFX_Run` at a time. If the previous pair's CUDA fence is still open, the GPU shot-change test does not transition that buffer and records "not a cut". When the group does not fit the source interval, a generated frame past its own deadline is dropped. Within budget, the older grace that can still show a slightly late generated frame stays. `vfgOverlapCapture` defaults on. A saved preference of that name, or `VEYRA_VFG_OVERLAP=0`, restores the wait for an A/B run. `VEYRA_VFG_OVERLAP=1` forces the overlap. The measurement harness does not write either one. **Estimate:** the 1.8–2.5 ms record bubble is from older logs on another GPU, not from this RTX 4060 Ti. Overlapping the next enhancement with CUDA can also slow the pair already on the GPU, and a late generated frame is then dropped. Neither effect was timed here.

The upstream Veyra 2.2.4 README follows. It describes the original project, including features the pending pull requests above propose to remove. The two QR codes at the bottom stay side by side at width 220. The creator homepage and the zero-start tutorial stay in the block under this section.

The upstream project this fork tracks is below. This tree is not that release.

<!-- veyra-creator-and-tutorials:start -->
<p align="center">
  <strong>作者主页 / Creator</strong>：
  <a href="https://x.com/likely2002">X · @likely2002</a>
  &nbsp;|&nbsp;
  <a href="https://www.youtube.com/@Likely7Ai">YouTube · @Likely7Ai</a>
</p>

<p align="center">
  <strong>视频教程 / Video tutorials</strong>：
  <a href="https://www.youtube.com/watch?v=ZJ42jzNAbik">English · YouTube</a>
  &nbsp;|&nbsp;
  <a href="https://www.bilibili.com/video/BV1KvsE6bEPw/">中文 · 哔哩哔哩</a>
</p>
<!-- veyra-creator-and-tutorials:end -->

<!-- veyra-main-pr-integration -->
**Veyra 2.2.4** · [Download and release notes](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.4)


### Real-time GPU Video Enhancement for Windows

**Super Resolution · Denoising · HDR · Frame Generation · Capture · PS5 / Xbox / PC Streaming**

Turn local video, capture cards and game streaming into one real-time GPU enhancement pipeline.

---

<br>

<p align="center">
  <a href="https://gitnova.dev/r/Likely7/Veyra-NRVideo">
    <img src="assets/veyra-trending-cpp.svg" alt="GitHub Trending C++ Daily #1 — November 13–15, 2026" width="385">
  </a>
  <a href="https://gitnova.dev/r/Likely7/Veyra-NRVideo">
    <img src="assets/veyra-trending-global.svg" alt="GitHub Trending Global Daily #11 — November 13–14, 2026" width="385">
  </a>
</p>

<br>

[![GitHub Stars](https://img.shields.io/github/stars/Likely7/Veyra-NRVideo?style=for-the-badge&logo=github&label=Stars)](https://github.com/Likely7/Veyra-NRVideo/stargazers)
[![GitHub Forks](https://img.shields.io/github/forks/Likely7/Veyra-NRVideo?style=for-the-badge&logo=github&label=Forks)](https://github.com/Likely7/Veyra-NRVideo/network/members)
[![Latest Release](https://img.shields.io/github/v/release/Likely7/Veyra-NRVideo?style=for-the-badge&logo=github&label=Release)](https://github.com/Likely7/Veyra-NRVideo/releases/latest)
[![Release Asset Downloads](https://img.shields.io/github/downloads/Likely7/Veyra-NRVideo/total?style=for-the-badge&logo=github&label=Release%20Downloads)](https://github.com/Likely7/Veyra-NRVideo/releases)
[![License](https://img.shields.io/github/license/Likely7/Veyra-NRVideo?style=for-the-badge&label=License)](LICENSE)

<br>

**178K+ Veyra portable-package downloads** (178,996, including historical `.7z` packages and virtual-camera builds) · **214K+ total GitHub Release asset downloads** (214,277 including source archives, checksums and images). [GitHub Releases](https://github.com/Likely7/Veyra-NRVideo/releases) · As of 2026-11-18 (Pacific Time). Download events, not unique users.

<br>

[**⬇ Download Latest Release**](https://github.com/Likely7/Veyra-NRVideo/releases/latest)
&nbsp;&nbsp;·&nbsp;&nbsp;
[**📖 User Guide / Wiki**](https://github.com/Likely7/Veyra-NRVideo/wiki)
&nbsp;&nbsp;·&nbsp;&nbsp;
[**🇨🇳 简体中文**](README_CN.md)
&nbsp;&nbsp;·&nbsp;&nbsp;
[**🐛 Report an Issue**](https://github.com/Likely7/Veyra-NRVideo/issues)

</div>

<br>

<p align="center">
  <a href="https://github.com/Likely7/Veyra-NRVideo/blob/main/assets/veyra-2.0.0-promo.mp4">
    <img src="assets/veyra-2.0.0-promo.webp" alt="Veyra 2.0 promo — click to play" width="100%">
  </a>
</p>

<p align="center"><i>One engine. Any source. Real-time enhancement.</i></p>

<br>

<p align="center">
  <img src="docs/images/2.0.0/professional-mode.png" alt="Veyra Professional Mode" width="100%">
</p>

<br>

<h2 align="center">⭐ Star History</h2>

<p align="center">
  <a href="https://gittrend.io/repo/Likely7/Veyra-NRVideo">
    <picture>
      <source media="(prefers-color-scheme: dark)" srcset="https://gittrend.io/api/badge/chart/Likely7/Veyra-NRVideo.svg?theme=dark" />
      <source media="(prefers-color-scheme: light)" srcset="https://gittrend.io/api/badge/chart/Likely7/Veyra-NRVideo.svg" />
      <img src="https://gittrend.io/api/badge/chart/Likely7/Veyra-NRVideo.svg" alt="Veyra Star History" width="900" />
    </picture>
  </a>
</p>

<p align="center">
  <sub>Open source · GPL-3.0 · Windows 11 · C++ · DirectX 12 · NVIDIA & AMD</sub>
</p>

---


**New-effect cost examples:** RTX5070 standard4K anti-aliasing fixtures: FXAA~0.15ms, SMAA/MLAA~0.30ms. Final single-face mesh beauty:1080p~0.93ms,4K~1.42ms. Costs vary with content/hardware; no local AMD speedup percentage was measured. [Conditions and limits](docs/history/releases/RELEASE_NOTES_2.1.0.md).

**📖 [English User Guide / GitHub Wiki](https://github.com/Likely7/Veyra-NRVideo/wiki)** — installation, software setup, capture card compatibility, troubleshooting, and community-tested solutions. [中文知识库（飞书）](https://qcnv4i7tnd7l.feishu.cn/wiki/space/7688258025282358221?ccm_open_type=lark_wiki_spaceLink&open_tab_from=wiki_home).

## Latest update · 2.2.4

- Rebuilt fixed-refresh frame pacing (`DisplayLockedPacing`) across 60/120/144/180 Hz displays, true DXGI scanout FPS + monitor-agnostic 200 ms 1% low, and eliminated false FG scheduling downgrades.
- Unified NVIDIA and AMD under default-on DirectML + HLSL Performance Optimized VFG with Flash-LDS fused `FGX_Medium` shaders.
- Upgrades for PS5/Xbox streaming & controllers (PS5 auto vehicle adaptive triggers, Xbox WebView2 V2 & capture control fixes), GameSub audio-fingerprint subtitles, Dolby Vision/HDR, Intel Arc FSR4, AMD NR, OBS virtual camera, CLI/IPC, and 10-language UI.

[Full 2.2.4 changes](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.4) · [2.2.3 release](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.3)

## Highlights

**NR controls:** each NR layer's **Enhancement delta → Total strength** now reaches 5. **Picture control** defaults off; enable it and select Automatic or Manual. Automatic values now adapt separately to styles 0/1/2, with an amount slider (0 retains raw strength, 1 applies full correction). The nine manual controls cover hue, chroma, neutral tint, source color retention, lightness retention, shadows, highlights, local compression and temporal stability. **Use this style’s automatic values** provides a manual starting point. Switching modes keeps manual values; turning control off preserves the original residual algorithm. Five extrapolates one inference's residual, and protection reduces the corresponding changes; it cannot promise full gain five with no artifacts on every video. Presets, List/Node sessions, PNGs and video exports share the settings. [Local validation and known limits](docs/history/reports/NR_STRENGTH_PROTECTION_EXECUTION_2026-10-05.md).

- **Rebuilt interface:** Home, Cinema, Professional List, Nodes, Colour, Export and Settings; Simplified/Traditional Chinese, English, Japanese and Korean.
- **Node editing and layered NR:** executable connections, independent NR/colour parameters, separate List/Node configurations, sessions and presets.
- **PC / Xbox streaming:** Moonlight/Sunshine-compatible PC streaming and unofficial experimental Xbox support, alongside PS5, capture cards and screen capture.
- **New export workflow:** editable ordered queue, trimming, MP4/MKV, multiple audio/embedded subtitle tracks, cancellation/retry and completion sound.
- **Enhancement and compatibility:** SF310.9.16 performance/legacy models, NVIDIA original for RTX50 and AMD lmxxf, DLSS/XeSS/FSR options, capture improvements and a persistent OBS Game Capture switch with restart confirmation. Full details are in the Release.

## Install and upgrade

Download the [Veyra 2.2.4 Setup EXE or portable ZIP](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.4) for Veyra's active GPU. Run Setup, or extract the portable ZIP with Windows or 7-Zip into a new writable folder and launch **Veyra.exe**. You need one GPU package to run the application; source assets are only for rebuilding. Windows 11 x64 and DirectX 12 are required; Qt and approved runtimes are included, while GPU/capture drivers are installed separately. Backend hardware requirements vary; most local tests used an RTX 5070.

Start with effects off, check picture/sound, then enable effects individually. High resolution, layered NR and frame generation increase GPU/VRAM requirements.

**The 1.4.4 UI guide is obsolete.** Version 2.0 uses separate settings. Retain the old version for rollback; do not overwrite the new package with old `veyra.ini`, an entire `runtime_local` folder or mixed DLLs.

**Keep your settings when upgrading.** Close Veyra and run the matching Setup to update an existing installation in place. For a new installation or portable folder, copy `runtime_local/user-data-2.0.0` and custom `runtime_local/luts` from the old copy. Settings → About shows the data location for custom paths.

## Using Veyra

For recorded radio shows and podcasts, Veyra can match [prepared subtitles against local audio fingerprints](docs/RADIO_PODCAST_SUBTITLES.md).

### Sources and pages

Home offers files, capture card, PS5, PC, Xbox and screen capture. Files/images can also be dropped into the window. Move to the bottom edge to reveal navigation between Home, Cinema, Professional, Colour, Export and Settings.

**Screen capture** is for viewing video from a window or display. Choose **Continue to capture** in the notice to select a source. Mouse click-through has been removed. For PC games, older titles and emulators, see [Magpie Experimental](https://github.com/SAOG0721/Magpie).

- Cinema prioritises the picture with a floating source/transport/audio/fullscreen bar, optionally hidden in settings.
- Professional List has Picture, Frame generation, Colour, Sound and Display tabs. The order strip locates effects; bottom panels report source/output, GPU stage time and load.
- Click a file's picture to pause/resume; left/right arrows seek five seconds. Double-click or use the fullscreen button. The fullscreen top-edge bar switches Cinema/Professional; **Home** opens quick controls in fullscreen List mode, **Ctrl+L** locks controls. Shortcuts are configurable.
- Use Screenshot and the preset menu to save pictures and personal settings. No imposed built-in quality presets.

### List mode

The NR version selector offers RTX20–50 · SF310.9.16, RTX50 · NVIDIA original and RX 7000 / 9000 · AMD NR (experimental; routed to RedDuke/lmxxf by GPU) in both List and Node mode. SF defaults to performance modelB; disable Use performance model for legacyA. The control is disabled for NVIDIA original; AMD0.44 selects Small when enabled(default) and Original when disabled. Model selection is saved per layer. Lecram/oldSF-v2 settings migrate to SF. Unsupported versions remain visible but gray; switching supported versions updates the entire NR chain. AMD NR requires driver HIP 7. Video export uses at most internal 1080p inference and composites to the original output size; this is not native 4K NR and image exports retain the native model pixel budget. Version2.1.1 processes AMD native-HDR NR through an SDR-linear proxy and reconstructs the result over the HDR base ([2.1.1 details](docs/RELEASE_NOTES_2.1.1.md)). See [current runtime identities](docs/history/releases/BUILD_2.1.0.md).

Select List at the top of Professional. Enable SR, NR or RTX Video HDR as needed. Up to four NR layers have independent internal resolution, strength and parameters. The master switch disables all layers and restores their previous enabled states.

List mode's global NR protection region excludes every NR layer inside it while retaining non-NR effects, useful for HUDs/subtitles. Colour controls include basic adjustments, curves, mixer, wheels, LUTs and colour presets.

Choose a supported FG backend/multiplier and check cadence, display sync, low-queue mode and output cap. Original/enhanced comparison temporarily pauses FG; leaving it resumes FG. Submitted FPS is not physical display FPS or end-to-end latency.

### Node mode — build a processing chain

Select Nodes at the top of Professional. This is an executable chain editor:

1. Keep a valid connected path from input to output. Right-click blank canvas or choose Add node.
2. Drag an output port to an input port, or click the two ports in order. Drop a node on a wire to insert; drag it away or release with **Alt** held to disconnect.
3. Edit parameters inside nodes. NR/colour nodes have independent settings and supported positions before/after SR. Right-click to delete, duplicate or reset. A duplicate is an independent **disconnected copy** until connected.
4. **Middle-drag to pan, wheel to zoom.** Fit/auto-layout organise the graph. “Draft not running” means invalid/disconnected edits, not that every visible node executes.
5. Optical flow is shared after input; SR is a single instance. RTX Video HDR stays before final FG; select one DLSS/XeSS/FSR backend. This is not an arbitrary branching/mixing graph.
6. List and Node settings, presets and sessions are separate. Returning to List restores its settings and retains the node graph. Switching rebuilds processing and may briefly pause the picture.

**Node mode does not support offline export or List mode's global NR protection region.** Switch to List and verify its effects before exporting; graphs are not silently converted.

### Capture and streaming

PS5 / PS4 Remote Play also supports **PSN remote streaming** (browser sign-in and first connection without LAN pairing); see [docs/PSN_REMOTE_STREAMING.md](docs/PSN_REMOTE_STREAMING.md).

| Source | Setup |
|---|---|
| Capture card | Select device, resolution, rate, then a supported pixel format and audio input. Close competing apps. Match PQ/HLG/709 and Limited/Full to the signal. Magewell Pro Capture has a dedicated low-latency option. |
| PS5 | Enable Remote Play and discover/enter the console IP. Click **Get Account ID** to open the [Account ID guide](docs/PSN_ACCOUNT_ID.md) (Sony's own sign-in via [chiaki-ng](https://github.com/chiaki-ng/chiaki-ng); never paste your NPSSO cookie into a third-party site), copy the numeric or Base64 Account ID into Veyra, then enter the console’s eight-digit pairing code. Saved consoles reconnect directly. |
| PC | Install/configure Sunshine yourself; discover/add the host, PIN-pair, select app/desktop and connect. Sunshine is not bundled. |
| Xbox | Follow device-code sign-in and select a console with remote features enabled. Unofficial/experimental; account, service and console restrictions apply. |
| Screen | Select a window/display; avoid recursively capturing Veyra itself. |

For **Capture card → PS5 controller control**, pair the console first. Third-party streaming software can relay this PC's enhanced picture and forward remote input. Enable background controller forwarding and audio monitoring as needed. See the 2.0.8 update for setup and hardware limits.

Pausing capture/streaming freezes the preview while keeping the session, not the host game. Physical hardware, networks, HDR and controllers need individual validation.

### Export

Use **List mode**, confirm effects, then open Export. Add/reorder files, edit individual jobs, trim, select MP4/MKV and encoding quality, and keep all or selected audio/subtitle tracks.

Keep all skips unsupported tracks with a notice; explicitly choosing an incompatible track is an error. Pause/cancel/retry and completion sound are available. Defaults are VBR 8 Mbps and closing playback on export to free GPU resources, both adjustable. Live FG does not imply every backend supports offline FG; follow accepted export settings.

### OBS and settings

For OBS Game Capture, enable **Settings → General & appearance → OBS Game Capture compatibility**. Saved immediately: Yes restarts now; No applies next launch. Finish exports before restarting. Software UI rendering simplifies some shadows/blur; video enhancement stays on GPU. Game Capture targets **video**; use Windows 10 (1903+) Window Capture for the whole UI.

**Settings → General & appearance → Resume last source at startup** is opt-in. It restores the movie position or saved capture device, format, rate and audio selection. Startup page is configurable. Use the playback-speed button in Cinema or Professional for 1× / 1.5× / 2× / 3×; this does not speed up live capture/streams or offline exports.

**Monitoring compatibility** defaults to Auto: when RTSS (MSI Afterburner OSD) is running at launch, the interface uses software rendering and its OSD appears on the video only. If RTSS starts later, restart Veyra when prompted. Using RTSS with OBS Game Capture requires RTSS’s “Use Microsoft Detours API hooking” option for Veyra, or use OBS Window Capture.

**Settings:** select a compute GPU, optionally enable RTX50 DLSS performance mode or variable refresh, and check update status. Startup checks show a temporary banner only for a newer release. Douyin Live Companion detection uses a software interface at launch and temporarily caps requested realtime GPU priority at High while it is running, restoring the requested value afterwards.

Settings include language/scale, shortcuts, monitoring GPU, audio devices and component info. Report GPU/driver, media, effects, time and `logs/veyra-qml.log`; include a crash `.dmp` if available. Review private data before sharing.

## Limitations

RTSS compatibility was verified locally with RTSS 7.3.7 on an RTX 5070; GamePP and other overlay/hardware combinations remain unverified. Real-console Xbox long runs and console/VRR capture still need field retesting. RTX 30/40 community NR/FG, FSR 4 ML hardware, some NR TDR/VRAM-growth reports and cross-device streaming retain unresolved/unverified cases. See the Release. Community runtimes are not vendor certification or a complete official DLSS 5 integration.

## Architecture

```mermaid
flowchart TD
    UI[Qt Quick / QML pages] --> Bridge[Shared Bridge / settings / sessions / presets]
    Sources[Files / capture / PS5 / PC / Xbox / screen] --> Source[FrameSource: frames, timestamps, colour]
    Bridge --> Graph[Shared EnhanceGraph: valid chain]
    Source --> Graph
    Graph --> Effects[Multiple NR / single SR / colour / Video HDR]
    Effects --> Live[Live preview: optional final FG]
    Live --> Present[Native D3D12 video window]
    Effects --> Export[List offline export / screenshots]
    Export --> Sink[Encoding and muxing / image files]
    Bridge --> Queue[Export queue: per-job settings snapshot]
    Queue --> Export
```

QML renders UI; native D3D12 renders video. List/Nodes share the engine, disconnected drafts do not execute, and export does not record the preview window.

## Source and build

ANR host source is traceable; beta runtime files are excluded under upstream restrictions.

Developer entry: [current documentation](docs/README.md), [build and validation](docs/DEVELOPMENT.md), [UI code responsibilities](docs/ARCHITECTURE.md). Historical task notes are indexed separately.

Original code: GPL-3.0. The combined Chiaki streaming application is also subject to AGPL-3.0 and its OpenSSL exception (licenses/remoteplay). [Third-party notices](THIRD_PARTY_NOTICES.md), [2.2.4 corresponding source](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.4-sources). Source Git excludes proprietary runtimes/models. Release manifests audit publisher files, not hash-lock user DLL replacements.

## Support

<p align="center">
  <a href="https://discord.gg/qetVZTRkC"><img src="https://img.shields.io/badge/Discord-Join%20Community-5865F2?style=for-the-badge&logo=discord&logoColor=white" alt="Join Veyra on Discord" height="36"></a>
  &nbsp;&nbsp;
  <a href="https://www.patreon.com/cw/Likely7" title="Patreon 主页 / Creator page"><img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/main/docs/images/support/patreon-home.svg" alt="Patreon 主页 / Creator page" height="36"></a>
  &nbsp;&nbsp;
  <a href="https://www.patreon.com/Likely7/posts/buy-me-coffee-175018110" title="请我喝杯咖啡 · US$5 / Coffee support"><img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/main/docs/images/support/patreon-coffee.svg" alt="☕ 请我喝杯咖啡 · US$5 / Coffee support" height="36"></a>
</p>

<p align="center">
  Patreon 主页查看作者动态；☕ 咖啡按钮直达 US$5 赞助页面。<br>
  Visit the creator page for updates, or open the US$5 coffee support page.
</p>

<p align="center">
  <img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v1.4.0/docs/images/1.4.0/donate-wechat.jpg" alt="WeChat donation" width="220">
  &nbsp;&nbsp;&nbsp;&nbsp;
  <img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/main/docs/images/community/qq-group-2-20261202.png" alt="Veyra DLSS5 QQ group 2 (1135616840)" width="220">
</p>

The left QR code is for optional WeChat donations. The right QR code joins Veyra DLSS5 QQ group 2 (1135616840).
