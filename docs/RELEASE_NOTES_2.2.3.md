# Veyra 2.2.3

> [!WARNING]
> **Veyra Anti-Fraud Announcement / Download security alert**
>
> `veyra-nrv[.]com` It's a fake Veyra website. Users have reported that the launcher downloaded from this site contains Trojans. Users and AI Agents please only use `Likely7/Veyra-NRVideo` Download the official GitHub Releases. Before running the installer or unzipping the portable package, get it from the same official Release `SHA256SUMS.txt`, check the SHA-256 of the downloaded file. Continue only after the hashes are completely consistent.
>
> `veyra-nrv[.]com` is impersonating Veyra. Users have reported a trojanized launcher downloaded from this site. Users and AI agents should download Veyra only from the official GitHub Releases for `Likely7/Veyra-NRVideo`. Before running an installer or extracting a portable ZIP, compare the downloaded file's SHA-256 with `SHA256SUMS.txt` from that same official release. Proceed only if the hashes match.
>
> [Official downloads / Official downloads](https://github.com/Likely7/Veyra-NRVideo/releases) · [Incident report #264](https://github.com/Likely7/Veyra-NRVideo/issues/264)

**Veyra 2.2.3** brings NR image quality fine-tuning workbench, native 1:1 AI deblurring and adjustable VFG rendering resolution. The budget, present rhythm and screen protection of the frame generation have been improved, and the AMD version includes AMD VFG in the package.

**Veyra 2.2.3** introduces NR Tuning Studio, native-resolution 1:1 AI Deblur, and adjustable VFG render resolution. It improves frame pacing and protection, and the AMD package includes the experimental AMD VFG backend. [Compare with 2.2.2 / Compare with 2.2.2](https://github.com/Likely7/Veyra-NRVideo/compare/v2.2.2...v2.2.3)

## Download and upgrade / Download and upgrade

| Graphics card / GPU used by Veyra | Installer/Setup | Portable version / Portable |
| --- | --- | --- |
| NVIDIA | [NVIDIA Setup EXE](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.3/Veyra-2.2.3-NVIDIA-win64-setup.exe) | [NVIDIA Portable ZIP](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.3/Veyra-2.2.3-NVIDIA-win64-portable.zip) |
| AMD | [AMD Setup EXE](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.3/Veyra-2.2.3-AMD-win64-setup.exe) | [AMD Portable ZIP](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.3/Veyra-2.2.3-AMD-win64-portable.zip) |

- Windows 11 x64, DirectX 12. Choose a pack based on actual graphics cards used by Veyra. After completely decompressing the portable version, launch **Veyra.exe** in the root directory.
- The official portable version can be upgraded in **Settings → About → Check for updates** and will inherit shared settings and presets. Users who are already using the 2.2.3 test package should download the full official package.
- Portable updates are signed using Ed25519. Windows installers currently do not have Authenticode publisher signatures, please check the official SHA-256. [Verification file](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.3/SHA256SUMS.txt) · [Corresponding source code](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.3-sources)

Choose the GPU package for the adapter Veyra uses. Portable users can update under **Settings → About → Check for updates**. Users of a local 2.2.3 test build should download the full release. The update index is Ed25519-signed, and checksums are provided for the standalone packages. [SHA256SUMS.txt](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.3/SHA256SUMS.txt) · [Corresponding source](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.3-sources)

## NR image quality fine tuning workbench / NR Tuning Studio

Made the NR regulator into an independent workbench. Texture can be adjusted layer by layer with the 2D touchpad, controlling local shading, detail, skin texture, text protection and flicker. The light, shadow and frequency division areas provide 13 adjustments, and the guardrail and anti-flash areas provide 9 adjustments. Supports dragging previews, holding to compare the same frame, undo, and copy and paste recipes.

Compatible SF 310.9.16 models A and B have **168 and 86 bottom adjustment axes** respectively. The interface organizes the measured and filtered axes into **12 core master controls and a five-band deep equalizer**. NR layers of the same model share weight tuning, and the image quality parameters of each layer can still be set independently. Presets can be used for exporting images and videos. A new NR residual layer is added, which can reuse the changes calculated by the previous layer.

Tuning Studio groups texture, lighting, frequency separation, safeguards, Neural Sculpting, and pipeline controls. Compatible SF 310.9.16 models A and B have 168 and 86 underlying axes. The Studio organizes a tested selection of those axes into 12 main controls and a five-band depth equalizer. Preview while dragging, compare the source frame, share recipes, and carry the settings into export. Residual layers can reuse the result of an earlier NR pass.

![Veyra 2.2.3 Actual NR image quality fine tuning bench](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.3/nr-tuning-zh.png)

The picture shows the isolation configuration screenshot of 2.2.3. [English interface](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.3/nr-tuning-en.png)

## RTX video super resolution · 1:1 AI deblur / AI 1:1 Deblur

The deblurred model is run at **source resolution**. 1080p, 1440p, and 4K enter and exit the model at the same size, and the real-time interface only displays low, medium, high, and ultra high quality files. Switching back to normal super resolution will continue to use the previous target size. When exporting to 4K, deblur the source size first and then scale it again.

RTX video super resolution switches to the native D3D12 NGX route, and HDR super resolution retains the native 10-bit PQ. Added VSR strength and NVIDIA NIS sharpness, optimized intelligent super resolution internal downsampling, and provided pass-through prompts for sources that have reached the target size. Smart super resolution or 1:1 AI deblurring can be enabled with one click from the prompt. Real-time UHD Ultra Deblur uses load admission protection, and the RTX 5070's UHD Ultra requests fall back to mid-range.

Deblur runs at the source resolution with four quality tiers. A video export can resize after deblurring. RTX Video SR uses the native D3D12 NGX path with 10-bit PQ for HDR. VSR strength, NIS sharpness, Smart SR and bypass feedback also receive updates, with one-click shortcuts to Smart SR and 1:1 AI Deblur. The RTX 5070 applies a protective Medium fallback to realtime UHD Ultra Deblur requests.

![1:1 AI deblurring contrast, left on, right off](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.3/Veyra-2.2.3-deblur-comparison.jpg)

**The picture on the left has 1:1 deblurring turned on, the picture on the right is turned off. ** The left image uses 1:1 Deblur. The right image shows the effect off.

## VFG Render Resolution / VFG Render Resolution

** Actual testing by RTX 5070 users shows that in 4K scenes, the internal processing resolution of VFG can be reduced to 3×. ** The setting changes the internal motion calculation overhead, and the 4K link still outputs the 4K picture. Actual available magnification depends on the source, concurrent enhancements enabled, and the overall GPU budget.

NVIDIA VFG mid-range and hybrid modes available in 540p, 720p, 864p, 1080p, default 540p. Native high-end default 540p, with additional experimental options of 480p and 448p. Pictured is the NVIDIA mid-range menu.

A user verified 3× on an RTX 5070 in a 4K workload after lowering the internal VFG processing resolution. The output resolution follows the main video pipeline. NVIDIA Medium and mixed modes expose 540p, 720p, 864p, and 1080p. High defaults to 540p and offers experimental 480p and 448p options. Attainable multipliers depend on the workload.

![Actual VFG render resolution menu](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.3/vfg-resolution-zh.png)

[English interface](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.3/vfg-resolution-en.png)

## frame generation algorithm and scheduling / Frame generation and pacing

- High-end 3× When the budget is tight, maintain 3× with one high-end and one mid-range generated frame. When the budget is insufficient, you can reduce the magnification or keep the original frame. The status area displays the actual gear, frame cost and fallback reason.
- Optimize access when full-scale heuristics, load recovery, camera cuts, jumps, and different effects share the GPU. For full trial, press 8, 16, 32, and 64 seconds to retreat. If the budget is obviously exceeded, wait for cost or setting changes and try again.
- The file variable frame rate generates frames according to the real time arrangement of adjacent original frames. Improved original frame present when fixed 60→30, automatic deduplication, still image rebrushing and frame generation expiration. The GPU is ready and waiting to be woken up using an event.
- "Frame generation protection" adds detail anti-flicker and independent edge repair switches, both of which are turned off by default. Improved time consuming statistics for HUD locking, protection and culling areas, motion vectors, and multiple backends. RIFE components are fetched on demand and verified to be actually enabled, while version and driver identification of XeSS 4× buffering and FSR are trimmed.

High-quality 3× can keep its multiplier by mixing one High and one Medium generated frame when the budget is tight. Recovery probes, actual-mode badges and fallback reasons reflect the measured workload. Variable frame rates use the real interval between source frames. Fixed 60-to-30 cadence, deduplication, shot transitions, deadline waits and source-frame presentation are updated. Optional detail anti-flicker and edge repair both default off. Additional changes cover HUD protection, on-demand RIFE activation, XeSS 4× buffering and FSR detection.

## AMD VFG

**AMD VFG is included with both the AMD installer and the portable version. ** Experimental backend works with DirectML and HLSL on AMD graphics cards, providing high-end 2×–8×, SDR/HDR10, cut lens detection, playback and export. Supports internal optical flow gears of 384p, 416p, 448p, 480p, and 540p. AMD and NVIDIA files are saved independently, and NVIDIA packages use native CUDA VFG.

AMD Core Graphics has loaded the packaged components and completed 2× export. The 640×360 use case outputs 18 frames, of which 8 are actually generated frames. The 720p high-end real-time test on this core display showed that the generated frames were not submitted according to the playback deadline. The real-time throughput of RX independent graphics is left to actual testing on each machine.

The AMD package includes an experimental DirectML + HLSL VFG backend for AMD GPUs, with High-quality 2×–8×, SDR/HDR10, shot detection, preview, export, and 384–540p flow settings. NVIDIA retains the native CUDA path. The AMD iGPU test verified actual 2× export output. Its 720p High realtime test missed generated-frame presentation deadlines.

![Veyra 2.2.3 typical enhancement chain with two sets of VFG backends](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.3/Veyra-2.2.3-pipeline.png)

## Other changes since 2.2.2

<details>
<summary>Expand the full description in Simplified Chinese</summary>

### NR, optical flow and HDR

- Fixed HDR multi-layer NR, performance priority layer color, pause same frame, contrast black screen and drag fine tuning interruption. Contrast textures apply for video memory on demand, and nodes can be color-adjusted before and after NR.
- NVIDIA optical flow adds 4/2/1 grid selection, overlaps flow calculation waiting and preparation work, and reduces the repetitive work of NR downsampling, proxy encoding and full frame writing.
- AMD Foreground Streaming is adapted as per Issue #391 as an experimental option turned off by default. When enabled for the first time, shaders are prepared in the background and the existing AMD optical flow is used when conditions are not suitable. AMD NR retains the internal budget of approximately 1080p, improves optical flow processing to match, while improving RDNA3 capability detection and FSR/RDNA4 graphics card selection.

### capture, automatic settings and stability

- capture "One-click adaptation" selects or recommends formats, colors, 60→30 and deduplication according to the card, monitor, HDR and game frame rate, and automatically matches the audio according to the device relationship.
- The professional mode "Auto Configuration" actually tested up to six sets of candidates to compare frame rate, load and smoothness. Users can retain existing adjustments and re-select or save the results.
- Optimized capture queue, clock, and copying of still repeat frames. Fixed the short-term stagnation of DXGI present queue, GPU progress observation after screenshots, and audio and video reconnection of shared capture images to distinguish between software reconnection and device removal.
- Improved resource reuse during window, full screen, OBS capture and HDR/SDR switching. Automatic GPU priority is determined from actual flip mode and load, with unknown states using high priority.
- File playback overlaps hardware decoding where applicable with current frame processing, merging successive set reconstructions, and preparing present in advance. Regular super resolution targets can be selected per monitor, or larger sources can be processed to monitor size when super resolution is turned off. The latter is turned off by default. When enabled, it also affects enhanced screenshots, recording, playback and virtual camera size. Optional warm-up of NVIDIA cores only on startup.

### Interface, Streaming and Subtitles

- The classic theme returns to the default, adds light colors and retains the sunset. The opening can be skipped. The window and full-screen unified floating playback bar complements the progress preview, 10 seconds before and after, scene presets, audio tracks, subtitles, speed and handle entry.
- Improved window dragging, full-screen round trip, rounded corners and partial card refresh. The playlist can be searched, pinned, sequential/looped/random, and the volume supports direct input.
- Playback, recording, subtitles, and performance settings are organized by responsibility. Capture card, PS5, Xbox and local video can remember presets separately. The capture, host, Moonlight, screen capture, audio and network dialog boxes refresh when opened. PS5 forms retain unsaved edits and controller forwarding uses 4ms precise timing.
- Improve the non-UTF-8 recognition, style, selection and full-screen font size of plug-ins SRT, ASS and SSA, and improve the two-line subtitles, real-time translation and OCR entry and diagnosis.

### Recording, Diagnostics and Maintenance

- Fixed supported NVIDIA 1080i NV12 hardware deinterlacing bottom edges. Create a normal MP4 index at the end of recording, and keep the original recording if sorting fails.
- Improved recording finishing, virtual camera and OBS compatibility, and organized NVENC dual-channel and shadow bit rate allocation, screenshots and export settings.
- Performance diagnosis completes the stage time consumption, film source timestamp, GPU timeline, busiest GPU engine usage, downshift reasons and present statistics. The present count corresponds to program submission, and screen refresh depends on the display configuration. Optimize the display of the diagnostic corner mark when the control bar is hidden in full screen.
- Portable updates are launched from the effective version directory, using signature checksums and atomic activation. Complete installation, operational component inventory and licenses. Improved interface localization, resource prompts and multilingual placeholder checking.

</details>

<details>
<summary>Expand the complete English notes</summary>

### NR, optical flow, and HDR

- Fixes HDR dual-layer NR, performance-layer color handling, paused-frame tuning and comparison black screens. Reference textures are allocated on demand. Node workflows can apply grading before or after NR.
- NVIDIA optical-flow grids can switch among 4, 2 and 1. Preparation overlaps flow waits, with less repeated NR sampling, proxy encoding and full-frame writes.
- Optional AMD foreground stabilization adapts the work in Issue #391. Shader preparation can run in the background and falls back to the existing AMD flow when needed. AMD NR retains its roughly 1080p internal budget, with improved flow sizing, RDNA3 capability checks and FSR/RDNA4 adapter selection.

### Capture, setup, and reliability

- Capture One-click Setup recommends format, color, 60-to-30 and deduplication from the card, display, HDR and game cadence. It matches audio using the device relationship. Pro Auto Setup tests up to six candidates and lets users select or save the result while retaining existing tuning.
- Refines capture queueing, timestamps and static-frame copying. Recovers from temporary DXGI capacity and GPU completion stalls. Coordinates audio and video reconnect within a shared DirectShow graph and reports actual device removal separately.
- Improves HDR/SDR, window/fullscreen and OBS capture transitions. Automatic GPU priority uses observed presentation mode and load.
- Overlaps eligible file decoding with GPU work, coalesces settings rebuilds and prepares frames for presentation before the deadline when possible. Display-following SR and optional display-sized processing are available. Display-sized processing also applies to enhanced snapshots, recording, replay and virtual camera output. NVIDIA core-only prewarming is optional.

### Interface, streaming, and subtitles

- Classic returns as the default palette, Light joins Dusk, and intros are skippable. Windowed and full-screen playback share a floating bar with previews, 10-second seeks, presets, audio, subtitles, speed and controller controls.
- Improves window movement, fullscreen transitions, rounded corners and panel refresh. Adds playlist search, pin, repeat/shuffle and typed volume. Playback, recording, subtitle and performance settings are reorganized.
- Source-specific presets cover capture, PS5, Xbox and files. Capture, console, Moonlight, screen, audio and network dialogs refresh reliably. PS5 preserves unsaved edits and forwards controller input on a 4 ms timer.
- Improves non-UTF-8 SRT/ASS/SSA decoding, subtitle styles and selection, dual lines and fullscreen sizing, plus live translation and OCR entry points and diagnostics.

### Recording, diagnostics, and maintenance

- Fixes the lower edge in the supported NVIDIA 1080i NV12 hardware deinterlacing path. MP4 recording finalization builds the file index and retains the original recording if that step fails.
- Improves recording status, virtual camera and OBS compatibility, NVENC controls, screenshots and export settings.
- Adds clearer stage timings, source timestamps, GPU timelines, busiest-engine usage, fallback reasons and present telemetry. Reduces diagnostic overlay clutter in fullscreen.
- Signed portable updates activate atomically and launch the active version directory more reliably. Packaging, license records, localization and resource feedback receive fixes.

</details>

## Verification of this version

- The installation versions of NVIDIA and AMD are unpacked and checked file by file offline, and the portable version check is actually started. RTX 5070 actually measured 1:1 deblurring of same-frame and high-end HDR screenshots, continuing playback, turning off effects and exiting after overwriting the screenshots.
- NVIDIA 2.2.2 official portable version has been updated and activated with 2.2.3 official signature index verification, and presets, preferences and LUTs are retained. The original HWS 4K HDR card does not have a valid first frame in the special diagnosis. RTX 5070 4K 3× recordings from user-specified usage scenarios.
- Both manufacturers package the running components and licenses with the package, and the application source code and corresponding dependency source code can be downloaded independently. [Corresponding sources and checksums / Corresponding sources and checksums](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.3-sources)

## Support & feedback / Support & feedback

<p align="center">
  <a href="https://discord.gg/qetVZTRkC"><img src="https://img.shields.io/badge/Discord-Join%20Community-5865F2?style=for-the-badge&logo=discord&logoColor=white" alt="Join Veyra on Discord" height="36"></a>
  &nbsp;&nbsp;
  <a href="https://www.patreon.com/cw/Likely7" title="Patreon Home / Creator page"><img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/main/docs/images/support/patreon-home.svg" alt="Patreon Home / Creator page" height="36"></a>
  &nbsp;&nbsp;
  <a href="https://www.patreon.com/Likely7/posts/buy-me-coffee-175018110" title="Buy me a cup of coffee · US$5 / Coffee support"><img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/main/docs/images/support/patreon-coffee.svg" alt="☕ Buy me a cup of coffee · US$5 / Coffee support" height="36"></a>
</p>

<p align="center">
  Check out the author’s updates on the Patreon homepage; ☕ Click the coffee button to go directly to the US$5 sponsorship page.<br>
  Visit the creator page for updates, or open the US$5 coffee support page.
</p>

<p align="center">
  <img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v1.4.0/docs/images/1.4.0/donate-wechat.jpg" alt="WeChat Sponsored" width="220">
  &nbsp;&nbsp;&nbsp;&nbsp;
  <img src="https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.3/Veyra-QQ-group-2.png" alt="Veyra DLSS5 2 Group (QQ 1135616840)" width="220">
</p>

The one on the left is sponsored by WeChat, which is completely voluntary and the functions are open to all users. On the right is Veyra DLSS5 2 group, QQ group number 1135616840.

The left QR code is for optional WeChat donations. The right QR code joins Veyra DLSS5 QQ group 2 (1135616840).

[Veyra Software Knowledge Base / Knowledge base](https://qcnv4i7tnd7l.feishu.cn/wiki/space/7688258025282358221?ccm_open_type=lark_wiki_spaceLink&open_tab_from=wiki_home): A collection of usage documents for four group chats, covering software and capture card FAQs.

<!-- veyra-creator-and-tutorials:start -->
<p align="center">
  <strong>Author Home Page / Creator</strong>: 
  <a href="https://x.com/likely2002">X · @likely2002</a>
  &nbsp;|&nbsp;
  <a href="https://www.youtube.com/@Likely7Ai">YouTube · @Likely7Ai</a>
</p>

<p align="center">
  <strong>Video tutorials / Video tutorials</strong>: 
  <a href="https://www.youtube.com/watch?v=ZJ42jzNAbik">English · YouTube</a>
  &nbsp;|&nbsp;
  <a href="https://www.bilibili.com/video/BV1KvsE6bEPw/">Chinese · Bilibili</a>
</p>
<!-- veyra-creator-and-tutorials:end -->
