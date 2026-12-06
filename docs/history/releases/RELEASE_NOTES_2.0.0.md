# Veyra 2.0.0

Upgraded from 1.4.4: New QML interface, node handling, multi-layer NR, PC/Xbox streaming and new export workflow. The following are arranged by "News and Improvements → Fixes → Known Boundaries". English follows the Chinese section.

## Chinese

### New features and important improvements

**1. Brand new interface and operation**

- New home page, recently used/continue last, minimalist viewing, professional list, node canvas, independent color correction, export and settings page; unified dark appearance, icons, fonts, menus, confirmation boxes, scroll bars and animations.
- Brand new rounded gradient black background logo, EXE and Qt window/taskbar icons are unified. README Replace old animations with new version of professional mode screenshots and rewrite the operation tutorial.
- Simplified Chinese, Traditional Chinese, English, Japanese, support following the system; settings include interface scaling, startup size, shortcut keys, audio equipment and single graphics card GPU usage monitoring.
- The minimalist floating playback bar can be hidden; full-screen automatic hiding control, minimalist/professional switch at the top, Home quick adjustment and control lock. Click to pause the file screen, double-click to full screen, and use the left and right keys to jump.
- File ratio/rotation information, adapt/original/fill, original/enhanced split screen, hold V contrast, forced SDR preview, screenshots, subtitle/audio track entry and advanced subtitle settings are integrated into the new interface.

**2. Node mode and multi-layer enhancement**

- New real node processing chain: add, port drag/click to connect, drag to line to insert, drag to disconnect, right-click to delete/copy/reset, middle-click pan, wheel zoom, adapt view and automatic arrangement.
- NR has up to four layers, each layer has independent Feature instances, internal dimensions and parameters; the list master switch supports restoring the switch status of each layer. Color grading can be multi-instanced, and NR/color grading can be interspersed before and after super resolution in the allowed topology.
- The copied node retains parameters and is set aside as an unconnected copy; the editing draft is distinguished from the last valid running chain, the illegal/disconnected status is clearly prompted, and visible nodes are not pretended to be running nodes.
- List/node parameters, sessions and presets are saved independently; switching restores their respective states. Personal presets support content options, import/export, launch defaults, and cancel the imposition of built-in presets.
- Shared optical flow after input, single super resolution, Video HDR before frame generation, single end frame generation; not an arbitrary branch blend graph. **Node offline export is postponed. 2.0.0 only supports list offline export. **
- The list provides global NR protection areas (including shape parameters), excludes all NR layers in the area and retains non-NR processing; nodes do not provide protection areas.
- Color correction curve, eight-color mixer, color wheel, black and white/calibration, group bypass/reset, parameter-by-parameter reset, LUT file import, color presets and original image comparison.

**3. Enhanced backend, frame generation and diagnostics**

- NR provides Lecram / SF-v2 community running version selection and full-chain switching; new configurations are selected according to graphics card classification (RTX20/30/40 SF-v2, RTX50 Lecram), retaining experimental boundaries.
- The DLSS FG runtime library is upgraded to 310.9.1, and the Transfusion compatible path of the access record source is retained; the native path of the 50 series is retained, and the real card of the 30/40 series still needs to be verified. DLSS magnification is available in 2/3/4/6× by capacity.
- XeSS options are aligned with SDK capabilities and support 2/3/4× in the applicable environment; FSR 3.1 and FSR 4 ML are displayed separately, FSR is 2×, FSR 4 is limited to AMD and needs to actually match the provider, and the fallback 3.1 is not marked as 4.
- super resolution adds 5K/6K/7K size options and independent motion input settings; motion estimation quality, AMD half-resolution optical flow, content rhythm, sync/low queue/output ceiling are adjustable on the new page.
- Output stabilizer/anti-flicker control, layer-by-layer NR/node GPU last second average time, frame time curve, processing budget and queuing diagnostics. The FPS submitted by the software is not equal to the number of physical display frames.
- Crash dumps, device removal/DRED stop points, loading modules, capture driver frame age, memory reclamation diagnostics and staged rebuild watchdog; these diagnostics do not equate to a cure for TDR/memory growth.

**4. More sources and capture optimization**

- PC streaming: Moonlight/Sunshine protocol, discovery/hand-fill host, PIN pairing, application list, identity saving, keyboard/mouse/gamepad input and statistics. Host Sunshine installs itself.
- Xbox: Account device code login, host session and native WebRTC, homepage/pop-up window entrance; unofficial experimental function, not guaranteed to be available in all services/host environments.
- Streaming access hardware AV1/HEVC decoding, pairing maintenance and high bit rate default configuration; PS5, PC, Xbox share the existing enhancement chain, without building three additional sets of effects.
- Magewell Pro Capture SDK low-latency entry; ordinary capture path reserved. Native format capture upload reduces copying, MJPEG multiple decoders are parallelized and directly written to NV12; additional queuing is reduced under high load.
- In the static test of specific KUHAIMI 27P/RTX5070, the 2K60 NV12 capture callback to Present returns about 1.95→0.90 ms, and the 4K30 returns about 3.2→1.47 ms; ** only represents the internal interval of the software, not the inherent delay of the capture card or the end-to-end delay of the screen, and does not extrapolate to all devices. **

**5. New export workflow**

- Multiple files can be edited in sequence queue, each task can independently set snapshot, clipping range/thumbnail, MP4/MKV, direct input of code rate, estimated volume and single item remaining time.
- Multi-audio tracks and embedded subtitles retain all/specified tracks; when automatically retained, tracks that do not support encapsulation will be skipped and a prompt will appear. Manually selected incompatible tracks will clearly fail.
- Pause, cancel, retry, completion tone; default VBR 8 Mbps. By default, the current playback/capture/streaming will be closed when exporting starts to release the GPU. This option can be turned off.
- Offline export fully processes source frames; node mode is not exported, and FSR/XeSS real-time frame generation does not equal the new corresponding offline frame generation support.

**6. OBS game capture compatible**

- Settings → General and Appearance Added a persistence switch (off by default), and asked "Yes/No" to restart after saving. Yes, the player is released normally and then restarted, otherwise it takes effect next time; it prompts to wait when exporting.
- The software draws the UI to avoid competition between the UI and the video DXGI swap chain. Video/NR/SR/FG still follow the original GPU chain; some interface shadows and blurs are simplified.
- Game capture is for video, and the full UI uses Windows 10 (1903+) window capture. This switch is not RTSS/Game Plus compliant.

### Bug fix

- **Multiple layers and states**: Fixed stacked NR black frames/only one layer of time domain execution, layer parameter copy isolation, list/node configuration mutual contamination, preset recovery mixing, disconnected draft changes contaminating the run chain, illegal magnification write preset, parameter reset and slider external state out of sync.
- ** Frame generation and rendering **: FSR changed to independently generate textures and fixed the life cycle of hot-swapped resources in the same window; UI correctly rolled back after FSR 4 rejection; fixed XeSS temporary string iterator undefined behavior and magnification entry; low-latency queue no longer mistakenly changes NR/SR order; vertical synchronization maintains low-depth queuing. Comparison mode clearly shows "frame generation paused" to avoid false positives.
- **Window and UI**: Fixed screen cutting/DPI crash, video overlay control bar/menu/prompt, minimalist black border and play bar cropping, dragging the window by mistake, inability to select sources on empty pages, vertical screen adaptation, full-screen taskbar/mode switching, Alt causing input pauses, pop-ups no longer appearing, input frame rate interrupted by refresh, slider supports direct input and arrow keys.
- **Information display**: GPU usage no longer accumulates across multiple graphics cards; the stage time bar no longer flashes repeatedly during reconstruction; the list displays the NR time consumption of each layer; the load budget follows the half-speed rhythm; the homepage card stably updates the subtitle, reduces click loss during reconstruction and increases the navigation log (the unrecurred Xbox/PS5 mis-opening report is not declared as fully positioned).
- ** capture/streaming**: Magewell SDK mode stops parallel DirectShow video to avoid contention; ResizeBuffers fail backoff; fix capture color control boundaries, MJPEG dropped frames excessive reset history, audio device selection save, source switch residual picture; capture/streaming can be paused and resumed; save pairing, decoding path and Reflex unloading fixes.
- **Export**: Can be retried after cancellation, queue order/entry status, format incompatible subtitle processing, ETA continues when paused, repeated ETA, slow GPU frame is accidentally killed by a fixed two-second timeout. Now wait and record slow frames/faults according to device status, and do not regard real GPU stuck as export success.
- **OBS**: Recurring scaling crash and capturing UI instead of video under default GPU UI; new compatibility mode to avoid multi-swap chain conflicts. The previous Vulkan solution was abandoned and was not included in the results.
- **Icon**: EXE new icon and Qt window/taskbar icon are explicitly set to solve the taskbar default placeholder icon.

### Download, Verification and Known Boundaries

download `Veyra-2.0.0-win64-portable.zip`, completely decompress and run `veyra_qml_ui.exe`;Keep the old version and do not overwrite it with the old configuration directory. Please see the README for new version operations, node tutorials and architecture. Attached is the source code, dependent source code, running list and SHA256.

The local base has completed 19 sets of regressions and 10 export scenarios; the OBS candidate four enhancement combinations have passed 720 times of zooming and 8 rounds of maximization/reduction, and are confirmed to be valid by the user. The final switch restarts the three paths and the actual ZIP decompression playback short test passes. Evidence at different stages is recorded separately, which does not mean that the same binary has passed all hardware and long-term stress tests.

Still unsolved/unverified: some RTX40 NR TDR, root cause of continued memory growth, 5090 specific XeSS crashes/content rhythm duplicate frames, some GC573/4K Parameter reconstruction may pause briefly. RTSS/Game Plus adaptation cancelled, please avoid injecting Veyra.

The official application version number does not change the boundary of the experimental runtime library: community NR, FG optimized kernel, etc. are not manufacturer certified; it does not claim to be a complete official DLSS 5 integration. Allows user replacement of DLLs, but does not guarantee ABI/driver compatibility.

## English

### New features and major improvements

**1. Rebuilt interface.** New Home/recent/resume, Cinema, Professional List, Node canvas, Colour, Export and Settings; consistent dark design, icons, menus, confirmations and animations. New rounded gradient-black EXE/window/taskbar icon and updated screenshot/tutorial. Simplified/Traditional Chinese, English and Japanese; configurable UI scale, startup size, shortcuts, audio device and monitored GPU. Hideable cinema controls, fullscreen mode switching/quick controls/locking, click-to-pause, double-click fullscreen, seeking, aspect/rotation, original/enhanced comparison, SDR preview, screenshots and subtitle/audio controls.

**2. Executable node editing and layered processing.** Add/connect/insert/disconnect/delete/duplicate/reset nodes; middle-pan, wheel zoom, fit and auto-layout. Up to four independent NR instances with individual parameters/resolution; multiple colour instances and supported ordering around a single SR. Duplicates start disconnected. Draft edits and the last valid runtime chain are separate. List/Node sessions, presets and settings persist independently; personal preset content choices/import/export/startup default replace imposed built-ins. Flow is shared after input, Video HDR precedes final FG, one FG backend is selected. This is not arbitrary branching. **Offline export is List-only; node export is deferred.** Global NR protection is List-only. Curves, mixer, wheels, B&W/calibration, group bypass/reset, parameter reset, LUTs and colour presets are connected to real processing.

**3. Enhancement backends and diagnostics.** Lecram/SF-v2 NR selection across the chain; new configurations use SF-v2 on RTX20/30/40 and Lecram on RTX50, still experimental. DLSS FG 310.9.1 with attributed Transfusion compatibility; native RTX50 path retained, RTX30/40 hardware validation outstanding. DLSS 2/3/4/6× and XeSS 2/3/4× follow capability limits. Separate FSR3.1/FSR4 ML 2× entries; FSR4 is AMD-only and requires the actual matching provider. Added 5K/6K/7K SR choices, motion inputs, flow quality/AMD half-resolution, cadence/sync/queue/cap controls, output stabiliser, per-layer/node last-second GPU timings and frame-time/load displays. Crash dumps, device-removal/DRED, module inventory, capture frame age and staged VRAM recovery diagnostics improve investigation, not proof that hangs/leaks are fixed.

**4. Sources and capture.** Moonlight/Sunshine PC discovery/manual hosts, PIN pairing, apps, identity persistence, input and statistics; Sunshine is installed separately. Unofficial Xbox device-code login, session API/native WebRTC and UI. Streaming hardware AV1/HEVC, pairing retention and high-bitrate defaults; all sources reuse the enhancement engine. Magewell Pro Capture low-latency SDK option, reduced native capture upload copies, parallel MJPEG decode/direct NV12 and reduced extra queueing under overload. Specific KUHAIMI27P/RTX5070 static tests measured capture-callback-to-Present-return improvements (2K60 NV12 ~1.95→0.90 ms; 4K30 ~3.2→1.47 ms). **These are internal software intervals, not card latency or screen-to-screen latency and not a universal device result.**

**5. Export workflow.** Ordered editable multi-file queue, per-job snapshots, trim/thumbnails, MP4/MKV, typed bitrate, estimated size and one current-file ETA. Keep all/select audio and embedded subtitles; automatic retention skips incompatible tracks with a notice, explicit incompatible selections fail. Pause/cancel/retry/completion sound; default VBR8Mbps and closing playback/capture/streaming on export (optional). Offline export processes source frames fully; List-only and no implied new XeSS/FSR offline FG support.

**6. OBS compatibility.** Persistent default-off Settings switch asks Yes/No to restart; Yes shuts down normally and relaunches, No applies next launch; active exports defer restart. Software UI avoids competing UI/video DXGI chains, while native GPU video/NR/SR/FG remain unchanged; some shadows/blur simplify. Game Capture targets video; use Windows10(1903+) Window Capture for the full UI. Not an RTSS/GamePP adaptation.

### Bug fixes

- **Layers/state:** stacked NR black frames/only one temporal instance, copied parameter isolation, List/Node contamination, mixed preset restoration, drafts changing live state, invalid FG multipliers and reset/slider binding synchronisation.
- **FG/presentation:** independent FSR output textures and safer hot switching; rollback UI after rejected FSR4; XeSS temporary-iterator undefined behaviour/capability controls; low queue no longer changes NR/SR order; shallow vsync queue. Comparison explicitly reports FG paused.
- **Windows/UI:** display/DPI crashes, picture covering controls/menus/tooltips, cinema bars/clipping, seek dragging the window, empty-source selection, portrait layout, fullscreen/taskbar/mode transitions, bare Alt stalls, disappearing dialogs, typed frame-rate resets; editable sliders and arrow keys.
- **Readouts/navigation:** monitor one GPU instead of summing adapters; stable stage bars and per-layer NR timings; half-rate budget; stable Home cards and navigation logs. The un-reproduced Xbox/PS5 wrong-dialog report is not claimed conclusively diagnosed.
- **Capture/streaming:** stop competing DirectShow video in Magewell SDK mode; resize-failure backoff; colour-control boundaries, excessive history resets on MJPEG drops, remembered audio selection, stale source picture, live-source pause/resume, pairing/decoding and Reflex unload fixes.
- **Export:** cancellation retry, queue/job state, incompatible subtitle handling, paused/duplicate ETA and slow GPU frames incorrectly failing after two seconds. Device faults/timeouts remain explicit failures with diagnostics.
- **OBS/icons:** compatibility mode avoids reproduced multi-swapchain resize crashes/UI-only capture. The failed Vulkan experiment was discarded. Explicit Qt window icons replace generic taskbar placeholders.

### Download, validation and limitations

Extract `Veyra-2.0.0-win64-portable.zip` into a new folder and run `veyra_qml_ui.exe`; retain the old version and do not overwrite with old settings. See README for the new workflow, node guide and architecture. Source/dependency archives, manifests and SHA256 are provided.

The local base passed 19 regression groups and 10 export scenarios. The OBS candidate passed 720 resizes/eight maximise-restore cycles across four enhancement configurations and user validation. Final restart paths and an extracted-package playback smoke test passed. These are separately recorded stages, **not certification of all hardware or long-term stability for a single binary**.

Outstanding: some RTX40 NR TDRs, VRAM growth root causes, specific RTX5090 XeSS/cadence reports, GC573/4K X cases, long runs, HDR displays/end-to-end latency and cross-device streaming/controllers. RTX30/40 FG/SF-v2 and RX9000 FSR4 ML require their own hardware validation. Rebuilding processing may stall briefly. RTSS/GamePP adaptation was cancelled; avoid injecting them into Veyra.

The application version does not remove experimental runtime limits. Community NR/FG kernels are not vendor certification or a complete official DLSS5 integration. DLL replacement is allowed without an ABI/driver compatibility guarantee.

## Support & feedback / Support & feedback

<p align="center">
  <img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v1.4.0/docs/images/1.4.0/donate-wechat.jpg" alt="WeChat Sponsored" width="220">
  &nbsp;&nbsp;&nbsp;&nbsp;
  <img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v2.0.0/docs/images/2.0.0/community-group.png" alt="Veyra Communication Group 4" width="220">
</p>

Left: WeChat sponsorship (voluntary, does not affect functionality); right: communication group. The group code is marked in the picture and is valid before **2026-10-09**. Please check the warehouse for updates when it expires.

Left: optional donation; right: community group. QR valid before 2026-10-09.
