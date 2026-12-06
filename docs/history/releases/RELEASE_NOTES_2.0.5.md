# Veyra 2.0.5 · Stability, cross-vendor export and performance regression fixes

2026-10-07 · Windows 11 x64 · Official application version. Enhanced runtime components remain experimental/community in nature and do not represent NVIDIA, AMD or Intel certification, nor are they full official DLSS 5 integration.

This time includes OBS/AMD NR/multi-layer export fixes, PR #19/#20 adaptation after the release of 2.0.4, as well as frame generation selection, FSR export, display synchronization and statistics interface performance regression fixes. 2.0.4 functions such as NR intensity 5, automatic/manual picture control and unified list/node presets will continue to be retained.

## Download and upgrade

- NVIDIA: Veyra-2.0.5-NVIDIA-win64-portable.zip. 
- AMD: Veyra-2.0.5-AMD-win64-portable.zip; lmxxf NR is currently limited to RX9000 and requires the driver to provide HIP 7.
- Running only requires a complete package suitable for your current graphics card. After complete decompression in the writable new directory, start veyra_qml_ui.exe, first confirm the basic playback, and then enable the effects one by one. Keep the old version for easy rollback, and do not mix and install old DLLs or the entire runtime directory.
- Recompile and use the application source code and dependent source code of this Release; SHA256SUMS and the manifest in the package are used to check the publisher files, and users are not restricted from replacing compatible runtime libraries. [source/build](BUILD_2.0.5.md). 

## Fixed issues

**Statistics interface performance regression. ** High-frequency readings continuously restart numerical animations, resulting in about 320 UI submissions/second in the native 320Hz environment, competing with NR for the GPU. Changed to bounded 33ms update and pixel accuracy change judgment, maintaining reading advancement, interaction and animation; hiding, turning off animation and stopping invalid updates with zero duration. No reduction in NR work, switching software interfaces, or increasing GPU priority masked the gap. It has been confirmed that 2.0.3 defaults to normal priority, not high.

**AMD/Intel frame generation default and legacy configurations. ** The new configuration will give priority to available FSR, and then fall back to XeSS; DLSS/VFG that are not available in the old configuration will also be migrated accordingly, retaining the enabled status and independent list/node settings. Already available manual selections are not overwritten. The general "Add frame generation" is judged based on the actual capabilities of all backends to avoid disabling the entry because FSR/XeSS is available but DLSS is unavailable.

**FSR frame generation video export. ** Freezing, planning and working processes retain the selected backend and scaling, no longer secretly replacing them with DLSS and causing incorrect restrictions. FSR uses a shared graph to generate codable frames; FSR4 hardware/provider checks remain. The current interface of XeSS does not provide offline encodeable frame generation textures. The interface and work process will explicitly reject it and prompt alternative options. This version does not implement XeSS frame generation export.

**AMD NR black screen and video resolution limitations. ** Fix lmxxf output linear color contract and shared residual/temporal synthesis. The RX9000 preview has received feedback from users on the availability of real cards. The video is exported up to internal 1080p inference and then synthesized to the original working/output size to avoid rejecting 4K input directly as 4K model inference; this is not equivalent to native 4K NR. The budget limit of the original size model of the picture is maintained, and AMD's real HIP high-resolution export/hard coding is still to be retested on the actual card.

**Multi-layer NR export. ** Freeze each layer/global settings and execution plan, correct the inconsistency of offline native size and old summary fields, and avoid normal preview, export failure or missing parameters. The original double-layer NR and SR→NR→FSR→coding chains have been verified.

**OBS compatibility mode UI shadow. ** Fixed scrolling afterimage caused by software QML redraw/dirty area update, retaining existing compatibility mode and video GPU processing. Full UI capture is still recommended for Windows window capture; it is not claimed that GPU interface game capture limitations are gone.

** Window/full screen display synchronization. ** Auto explicitly uses Present(1,0), manually allows tearing to retain Present(0, ALLOW_TEARING), synchronizes low queuing depth 1 to retain, and adds actual parameter logs. 12 groups of window/full screen, queue and synchronization combinations have passed API/pixel verification; all tearing phenomena of user physical screen scanning/VRR are not directly reproduced, and tearing cannot be guaranteed to be eliminated by all sources/driver settings.

**GPU priority. ** Avoid repeatedly writing to the scheduling API when the requested gear is already in effect, and retain the user's saved selection. This item has not been independently measured as a speed increase and is not included in the performance gain.

## PR #19 / #20 Adaptation

- PR #19: HDR display output curve, tuning preset, intensity, display peak and HDR10 metadata life cycle, adaptation list/node, preset/session and QML interface. Tuning is turned off by default, turning off/strength 0 retains the original pixels; it belongs to display output processing, does not bake into offline export, and does not declare a new automatic HDR export algorithm.
- PR #20: MSVC UTF-8 log conversion and RemotePlay conditional compilation; retain the C compilation chain required by Moonlight/Xbox when turning off PS5 RemotePlay. Both standard and RemotePlay-off builds pass.
- HDR verification is the result of GPU pixel/software contract and metadata call. The brightness/color difference of the physical display is not measured, and it is not proven that Windows/display actually uses metadata. Suspended PR #13/#14 are not in this version.

## Optimize data and conditions

RTX5070/driver 616.56/320Hz; user GTA VI 4K30, NVIDIA original NR310.8.0.0, single-layer internal 1080p, total change 1/style 0, picture control/time domain and SR/FG/HDR turned off, actual GPU ordinary class2. Each round plays normally 35–40 seconds, no pressure/competition load. Values are median one-second average GPU readings, not frame-by-frame P95 or screen latency.

| control | Before fix/old version | After repair | result |
|---|---:|---:|---|
| Same as EXE, only the old statistics animation is restored, GTA NR interval | 6.964ms | 6.559ms | Reduced by 5.80% |
| The above same group UI submission | 320 times/second | 35 times/second | Reduced by 89.06% |
| Original 2.0.3 and after fix, GTA adjacent matching | 6.558881ms | 6.559476ms | +0.009%, no more gap of about 7% |
| Original 2.0.3 and after repair, another 4K60 material | 6.632515ms | 6.590205ms | −0.638% |

The above is the fix2 stage matching/reverse causality evidence, and this version retains the same product fix. The new 2.0.5 also uses user GTA video review. The median NR of 32 observations with normal priority is 6.295ms and the video submission is 30fps. This is an independent single-round check and is not spliced with the previous table to calculate additional speedup. Clocks/overlays and other activities are unlocked and results are limited to the listed environment/settings. A reduction in UI submissions does not equal a reduction in total GPU usage, end-to-end latency, or video memory. [Full Survey](../reports/STABILITY_EXPORT_PRIORITY_REPORT_2026-10-06.md). 

## 2.0.5 Actual acceptance

New production/related target build 13 items/513 steps passed; 7 CPU contract suites, 6/6 real statistics components, 10 examples of AMD shared graphs, 12 groups of display synchronization and real DLSS4X/6X/4X pixels/lifecycle checks passed. The AMD shared graph is an identity diagnostic provider, not a HIP real card inference.

FSR2X→H.264 and FSR SR→original NR→FSR2X→HEVC actually export 60 source frames→120 encoded frames, the latter is 2560×1440; the dual-layer original NR→HEVC is 60→60 frames. All 4 outputs have been decoded frame by frame and passed strict CFR PTS verification. Actual QML playback, pause resume, seek, full screen switching, list/node, FSR GUI export and restart resume passed. For AMD packages that lack NVIDIA runtime libraries, verify and select migration/entry on RTX without pretending to be an AMD real card.

The official package shares the same EXE/QML/shaders as the tested 2.0.5, and retains the original component identities of NVIDIA215/AMD694 respectively. The release only updates the document/package metadata, and re-runs the final ZIP file-by-file/CRC, PE dependency and isolation cold start verification; the actual results are shown in the release receipt. [2.0.5 Build Acceptance](RELEASE_2.0.5_ACCEPTANCE_2026-10-07.md). 

## Known issues and boundaries

**The continued growth of NVIDIA graphics memory has not yet been located/fixed, and will be left for in-depth investigation in the next version according to the user's decision. ** The short-term test of this machine does not prove that it will not grow in the long term, and the hypothesis of missing shutdown, driver or AMD memory pool cannot be written as the root cause. This version has no lifecycle changes based on these speculations.

AMD real HIP high-resolution export/hard coding, FSR4 ML real card, all RTX20/30/40 combinations, host/capture stability, physical tearing/VRR/HDR still have verification gaps. XeSS frame generation offline export, node offline export and node global NR protection zone are still not supported. Serious background frame drops/some NR TDR does not claim to be a cure. The runtime library/model is not upgraded or modified; the source code is isolated from proprietary components, and patched FFmpeg PS5 slice patches and static subtitle dependencies are retained.

## English

Veyra 2.0.5 integrates repairs after public 2.0.4: OBS software-UI repaint, AMD NR linear-output/compositing, frozen multi-NR exports, adapted PR #19/#20, cross-vendor FG defaults/export, Auto display sync and telemetry animation performance. Strength-5 controls and unified List/Node presets remain.

- Bounded 33ms telemetry updates avoid monitor-rate GPU contention while preserving animation and NR work. On RTX 5070/616.56/320Hz, GTA 4K30, original single-layer internal 1080p NR and actual Normal priority, reverting only the fix in the same EXE changed NR 6.559→6.964ms and UI 35→320 submissions/sec. The fix reduces these by 5.80%/89.06%. Adjacent matched 2.0.3/fixed results differed +0.009% on GTA and −0.638% on 4K60. Local interval measurements are not universal FPS, display-latency or VRAM gains. The fresh 2.0.5 single 6.295ms run is not a new matched speedup.
- AMD/Intel new settings prefer available FSR then XeSS. Unavailable saved DLSS/VFG choices migrate while enabled state and independent List/Node settings survive; supported manual selections remain. Add FG checks all providers.
- FSR offline exports retain backend/multiplier instead of being forced DLSS. Frozen settings/plans fix multi-NR export. AMD videoNR uses at most internal 1080p inference and composites to original output size; it is not native 4K NR, and image budget restrictions remain. XeSS offline FG is explicitly rejected: the integrated interface exposes no encodable generated texture.
- lmxxf linear-output/shared composition and OBS software-UI scroll trails are repaired. User RX9000 preview confirmation does not establish real AMD offline encoding or GPU-UI Game Capture support.
- Auto uses Present(1,0), manual tearing uses Present(0,ALLOW_TEARING), synchronized low-queue limit remains 1. Twelve window/fullscreen combinations passed API/pixel checks; physical tearing/VRR remains partially unverified. Redundant GPU-priority write avoidance has no separate claimed gain.
- PR #19 adds opt-in HDR display curves/presets/amount/peak/metadata lifecycle with session/preset adaptation; PR #20 fixes MSVC UTF-8 logging and RemotePlay-off compilation. HDR display tuning is not baked into exports; physical HDR/metadata adoption are unverified. PR #13/#14 remain deferred.

Fresh 2.0.5 build and targeted CPU/GPU/QML checks passed. Real FSR H.264/HEVC and stacked-original-NR outputs passed full decode and strict CFR PTS. AMD selection tests ran the AMD package on RTX with missing NVIDIA components; AMD graph checks used an identity provider, not HIP. Final formal ZIPs retain the tested EXE/QML/shaders and runtime bytes; publication audits/cold starts are recorded separately.

**NVIDIA VRAM growth remains unresolved and deferred to the next version.** Short runs do not establish long-term stability. RealAMD high-resolution HIP/encoding, FSR4 ML hardware, all GPU combinations, console/capture long runs and physical display tests remain incomplete. XeSS FG/Node offline export remain unavailable. Experimental/community runtimes are not vendor certification. Extract the matching complete ZIP into a new writable folder, retain the old version for rollback; application and unchanged dependency sources are supplied.
