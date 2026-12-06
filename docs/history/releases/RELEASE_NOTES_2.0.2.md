# Veyra 2.0.2

## English

All major 2.0.0 updates are retained below, followed by the Chinese version. This patch combines the post-2.0.0 fixes and new playback options; it shares 2.0 settings.

**Download only `Veyra-2.0.2-win64-portable.zip`**, extract to a new writable folder and run `veyra_qml_ui.exe`. Keep the previous version for rollback. One portable asset contains the application, runtimes, licences and manifests. Source for rebuilding: [Application source](https://github.com/Likely7/Veyra-NRVideo/archive/refs/tags/v2.0.2.zip) · [Unchanged dependency sources](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.0.0/Veyra-2.0.0-dependency-source.zip) · [Build and licence details](https://github.com/Likely7/Veyra-NRVideo/blob/v2.0.2/docs/BUILD_2.0.2.md)

### New in 2.0.2 and cumulative fixes

- **Three NR versions:** restored the unmodified, NVIDIA-signed 310.8.0.0 original for RTX 50 alongside community Lecram 310.8.3 and SF-v2 310.8.2. List and Node selectors switch the whole NR chain. Existing defaults and saved selections are preserved.
- **RTSS / MSI Afterburner OSD compatibility:** Monitoring compatibility defaults to Auto. When RTSS is running at launch, software UI rendering avoids the competing UI/video swapchains that caused a reproduced device-loss/frozen-picture failure. The video still uses D3D12, and OSD draws on the video only. Starting RTSS later offers a restart. With compatibility off, the GPU interface remains active and RTSS OSD is suppressed in this process. **RTSS plus OBS Game Capture:** enable “Use Microsoft Detours API hooking” in RTSS for Veyra, or use OBS Window Capture. Some software-rendered UI shadows/blur are simplified.

- **An export survives a GPU reset**: some RTX 40 users encountered driver hangs/resets during 8K or long NR exports. Completed parts are kept, a fresh export process resumes, and parts are joined without re-encoding (up to three resets). Recovery was tested with injected device removal; the original driver's hang and the reporting user's 8K result remain unverified.
- **Optional fullscreen VRAM growth protection (off by default)**: when enabled in Settings, sustained growth makes Veyra return to windowed playback and restrict fullscreen re-entry for that source session, keeping the source, NR and frame generation settings. It avoids repeated rebuilds that do not reclaim memory. Retained memory may require restarting Veyra. **This is containment; the RTX 5060 Ti 4K fullscreen leak and its field outcome remain unconfirmed.** The same NVIDIA plug-in is present in stable local playback, so its presence alone does not establish the cause. OBS game capture compatibility in Settings provides another UI display path for testing.
- **Xbox nullable replies interrupted negotiation**: null error fields in successful responses are accepted; pending HTTP 200/202 wrappers are polled within a bounded budget; numeric service errors are preserved; nullable ICE metadata no longer aborts connection setup. Failures report their actual stage rather than always blaming blocked UDP. All 83 local protocol/WebRTC checks passed; the reporting user's real-console connection still needs confirmation.
- **Xbox disconnect safety and frame feedback**: transport send exceptions during shutdown are contained, callbacks cannot touch a closed session, and the reference client's video-frame feedback is now sent. Local-peer negotiation, packets and concurrent shutdown passed; real-console long-session stability needs retesting.
- **VRR capture frame generation**: variable frame intervals no longer repeatedly reset history merely for departing from the negotiated frame rate; presentation phase follows the real A/B interval. Actual stalls and backward clocks remain protected. Variable-timing regression passed; console/VRR capture hardware remains unverified.
- **Resume at startup**: optionally reopen the previous video and position, or the saved capture device/configuration; choose Minimal or Professional as the startup page.
- **Movie playback speed**: 1×, 1.5×, 2× and 3× controls on both pages, preserving audio pitch. Export and live capture rates are unchanged.
- Already in the refreshed 2.0.0 package and included here: the picture froze after turning the output stabiliser (anti-flicker) on and off; "Continue" on a capture card had no sound; the load gauge counted one of several NR layers; colour Texture / Clarity / Dehaze had no effect; clicking the taskbar button did not minimise; capture device-loss/crash reports include loaded-module diagnostics and actionable plug-in advice; RTSS advice now points to Monitoring compatibility.


### Major 2.0.0 updates included in this release

**1. Rebuilt interface.** New Home/recent/resume, Cinema, Professional List, Node canvas, Colour, Export and Settings; consistent dark design, icons, menus, confirmations and animations. New rounded gradient-black EXE/window/taskbar icon and updated screenshot/tutorial. Simplified/Traditional Chinese, English and Japanese; configurable UI scale, startup size, shortcuts, audio device and monitored GPU. Hideable cinema controls, fullscreen mode switching/quick controls/locking, click-to-pause, double-click fullscreen, seeking, aspect/rotation, original/enhanced comparison, SDR preview, screenshots and subtitle/audio controls.

**2. Executable node editing and layered processing.** Add/connect/insert/disconnect/delete/duplicate/reset nodes; middle-pan, wheel zoom, fit and auto-layout. Up to four independent NR instances with individual parameters/resolution; multiple colour instances and supported ordering around a single SR. Duplicates start disconnected. Draft edits and the last valid runtime chain are separate. List/Node sessions, presets and settings persist independently; personal preset content choices/import/export/startup default replace imposed built-ins. Flow is shared after input, Video HDR precedes final FG, one FG backend is selected. This is not arbitrary branching. **Offline export is List-only; node export is deferred.** Global NR protection is List-only. Curves, mixer, wheels, B&W/calibration, group bypass/reset, parameter reset, LUTs and colour presets are connected to real processing.

**3. Enhancement backends and diagnostics.** Lecram/SF-v2 NR selection across the chain; new configurations use SF-v2 on RTX20/30/40 and Lecram on RTX50, still experimental. DLSS FG 310.9.1 with attributed Transfusion compatibility; native RTX50 path retained, RTX30/40 hardware validation outstanding. DLSS 2/3/4/6× and XeSS 2/3/4× follow capability limits. Separate FSR3.1/FSR4 ML 2× entries; FSR4 is AMD-only and requires the actual matching provider. Added 5K/6K/7K SR choices, motion inputs, flow quality/AMD half-resolution, cadence/sync/queue/cap controls, output stabiliser, per-layer/node last-second GPU timings and frame-time/load displays. Crash dumps, device-removal/DRED, module inventory, capture frame age and staged VRAM recovery diagnostics improve investigation, not proof that hangs/leaks are fixed.

**4. Sources and capture.** Moonlight/Sunshine PC discovery/manual hosts, PIN pairing, apps, identity persistence, input and statistics; Sunshine is installed separately. Unofficial Xbox device-code login, session API/native WebRTC and UI. Streaming hardware AV1/HEVC, pairing retention and high-bitrate defaults; all sources reuse the enhancement engine. Magewell Pro Capture low-latency SDK option, reduced native capture upload copies, parallel MJPEG decode/direct NV12 and reduced extra queueing under overload. Specific KUHAIMI27P/RTX5070 static tests measured capture-callback-to-Present-return improvements (2K60 NV12 ~1.95→0.90 ms; 4K30 ~3.2→1.47 ms). **These are internal software intervals, not card latency or screen-to-screen latency and not a universal device result.**

**5. Export workflow.** Ordered editable multi-file queue, per-job snapshots, trim/thumbnails, MP4/MKV, typed bitrate, estimated size and one current-file ETA. Keep all/select audio and embedded subtitles; automatic retention skips incompatible tracks with a notice, explicit incompatible selections fail. Pause/cancel/retry/completion sound; default VBR8Mbps and closing playback/capture/streaming on export (optional). Offline export processes source frames fully; List-only and no implied new XeSS/FSR offline FG support.

**6. OBS compatibility.** Persistent default-off Settings switch asks Yes/No to restart; Yes shuts down normally and relaunches, No applies next launch; active exports defer restart. Software UI avoids competing UI/video DXGI chains, while native GPU video/NR/SR/FG remain unchanged; some shadows/blur simplify. Game Capture targets video; use Windows10(1903+) Window Capture for the full UI. The RTSS compatibility added in 2.0.2 is described above; GamePP remains unverified.

### Baseline 2.0.0 fixes

- **Layers/state:** stacked NR black frames/only one temporal instance, copied parameter isolation, List/Node contamination, mixed preset restoration, drafts changing live state, invalid FG multipliers and reset/slider binding synchronisation.
- **FG/presentation:** independent FSR output textures and safer hot switching; rollback UI after rejected FSR4; XeSS temporary-iterator undefined behaviour/capability controls; low queue no longer changes NR/SR order; shallow vsync queue. Comparison explicitly reports FG paused.
- **Windows/UI:** display/DPI crashes, picture covering controls/menus/tooltips, cinema bars/clipping, seek dragging the window, empty-source selection, portrait layout, fullscreen/taskbar/mode transitions, bare Alt stalls, disappearing dialogs, typed frame-rate resets; editable sliders and arrow keys.
- **Readouts/navigation:** monitor one GPU instead of summing adapters; stable stage bars and per-layer NR timings; half-rate budget; stable Home cards and navigation logs. The un-reproduced Xbox/PS5 wrong-dialog report is not claimed conclusively diagnosed.
- **Capture/streaming:** stop competing DirectShow video in Magewell SDK mode; resize-failure backoff; colour-control boundaries, excessive history resets on MJPEG drops, remembered audio selection, stale source picture, live-source pause/resume, pairing/decoding and Reflex unload fixes.
- **Export:** cancellation retry, queue/job state, incompatible subtitle handling, paused/duplicate ETA and slow GPU frames incorrectly failing after two seconds. Device faults/timeouts remain explicit failures with diagnostics.
- **OBS/icons:** compatibility mode avoids reproduced multi-swapchain resize crashes/UI-only capture. The failed Vulkan experiment was discarded. Explicit Qt window icons replace generic taskbar placeholders.


### Validation and remaining limits

The merged build passed 11 regression groups (including 83 Xbox checks and 32 Qt Quick checks), three NR variants in List/Node mode and restart persistence, plus measured 1.5×/2×/3× playback and startup resume. RTSS Auto/Off paths also passed NR/SR, DLSS/XeSS/FSR3 and fullscreen transitions with actual OSD content. Package verification is recorded in the 2.0.2 execution log. Tests on the local RTX 5070 do not replace RTX 20/30/40/other 50-series, real-console Xbox long runs or console/VRR capture-card validation. The RTX 5060 Ti 4K fullscreen VRAM-growth root cause remains unconfirmed; optional fallback is containment, not a cured leak. Some RTX 40 NR TDRs, specific RTX 5090 XeSS/cadence reports, GC573/4K X cases, HDR display quality/end-to-end latency and long runs remain unresolved or unverified. RTSS was tested locally with 7.3.7; GamePP and other overlay versions remain unverified.

The application version does not remove experimental runtime limits. Community NR/FG components are not vendor certification or complete official DLSS 5 support. The restored original DLL has a valid NVIDIA signature; its integration is still experimental. User DLL replacement remains possible without an ABI/driver guarantee.

---

## Chinese

Keep the major updates of 2.0.0 and integrate all subsequent fixes and new features; share settings with 2.0.0.

**Just download `Veyra-2.0.2-win64-portable.zip`**, completely unzip to a new writable directory and run `veyra_qml_ui.exe`, keep the old version for easy rollback. The software, runtime library, license and manifest are in the same package; obtain [application source code] when recompiling is required](https://github.com/Likely7/Veyra-NRVideo/archive/refs/tags/v2.0.2.zip)With [Unmodified dependency source code](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.0.0/Veyra-2.0.0-dependency-source.zip), see [Build Instructions](https://github.com/Likely7/Veyra-NRVideo/blob/v2.0.2/docs/BUILD_2.0.2.md). 

### 2.0.2 New additions and cumulative fixes

- **NR three version switching**: Restore NVIDIA valid signed 310.8.0.0 original version (RTX 50), retain Lecram 310.8.3 and SF-v2 310.8.2 community versions; list/node full NR chain synchronous switching, original default values and saved selections retained.
- **Small Aircraft RTSS / MSI Afterburner OSD Compatible**: "Monitoring Software Compatible" in the settings is automatic by default. RTSS is detected at startup, and the interface is drawn using software to avoid device loss and screen freezing caused by recurring interface/video dual swap chain conflicts; the video still uses D3D12, and the OSD is only displayed on the video. Starting after RTSS will prompt a restart; turning off compatibility will retain the GPU interface and suppress the RTSS OSD of this process. **Use simultaneously with OBS game capture**: Enable "Use Microsoft Detours API hooking" for Veyra in RTSS, or use OBS window capture instead. Partial shadow/blur simplification of compatible interface.

- **The graphics card is reset by the system when exporting, and the entire segment is no longer invalid**: When exporting 8K and long videos with NR enabled, some 40 series users encountered driver freezes and were reset by Windows. Now the exported part will be automatically saved, and a new export process will be opened to continue from the breakpoint, and finally spliced into one file losslessly without re-encoding; it can be continued up to 3 times. This is a recovery after reset, which does not mean that the root cause of the driver hang has been repaired; the simulated device has been removed and verified to continue, and the actual results of 8K feedback are to be confirmed.
- **Full-screen memory abnormal growth protection (off by default)**: Only detect continuous growth after turning it on in the settings, automatically exit full-screen and restrict re-entry during this playback, keep the film source, NR and frame generation settings, and continue playing in the window to avoid repeated reconstruction but continued growth. The allocated abnormal video memory is not guaranteed to be released, and the test can be retested by restarting the program. **This is an emergency protection. The root cause of the 5060 Ti's 4K full-screen leak has not yet been confirmed, and the field results need to be verified**; the machine can also play stably with the same NVIDIA plug-in loaded, and it cannot be determined to be the cause just by the appearance of the module. The OBS game capture compatibility in the settings can be used to switch the interface display path and retest.
- **Xbox null response causes negotiation to be interrupted**: in the successful response `null` The error field will no longer trigger a string exception; HTTP 200/202 outstanding responses continue to be polled in a limited manner, the numeric error code is retained, and empty ICE metadata will not interrupt the connection again. The actual stage is displayed when negotiation fails, and UDP is no longer intercepted. The local 83 protocol/local WebRTC test passed, and the feedback result of the real Xbox connection is to be confirmed.
- **Xbox Disconnect Crash with Video Feedback**: Input/Control Send exception during shutdown is caught, asynchronous callback does not access closed session; complete reference client's video frame feedback. The local double-ended handshake, messaging and concurrency shutdown have been verified, and the long-term stability of the real host needs to be retested.
- ** capture card VRR frame generation **: The variable frame interval no longer repeatedly resets the frame generation history just because it deviates from the nominal frame rate, showing that the phase follows the actual A/B time difference; retaining true interruption and time regression protection. The variable interval software regression has passed, and the host/VRR capture card combination is still to be tested.
- **Start to continue the last content**: Automatically resume video and playback progress can be turned on in the settings, or start directly according to the last capture configuration; the startup page can be minimalist/professional.
- **Video double speed**: 1×, 1.5×, 2×, 3× are available for both minimalist and professional playback bars, and the pitch is maintained; export and real-time capture do not change the speed.
- The following items have been fixed in the 2.0.0 update package and are included in 2.0.2:
  - Output stabilizer and anti-flicker turn the screen on and off;
  - There is no sound in the capture card of "Continue last time" on the home page;
  - When there are multiple layers of NR, the performance ball only counts as one layer;
  - Texture/Sharpness/Dehazing in the Color Correction "Effects" group has no effect;
  - Cannot be minimized by clicking on the taskbar icon;
  - When capture begins to experience device loss or crash, the loading module is recorded and NVIDIA App plug-in/overlay troubleshooting tips are given; RTSS recommendations have been updated to monitor software compatible settings.


### 2.0.0 major update (all retained in this version)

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
- Game capture is for video, and the full UI uses Windows 10 (1903+) window capture. See above for RTSS compatibility of 2.0.2; GamePlus has not verified it.

### 2.0.0 Basic fixes

- **Multiple layers and states**: Fixed stacked NR black frames/only one layer of time domain execution, layer parameter copy isolation, list/node configuration mutual contamination, preset recovery mixing, disconnected draft changes contaminating the run chain, illegal magnification write preset, parameter reset and slider external state out of sync.
- ** Frame generation and rendering **: FSR changed to independently generate textures and fixed the life cycle of hot-swapped resources in the same window; UI correctly rolled back after FSR 4 rejection; fixed XeSS temporary string iterator undefined behavior and magnification entry; low-latency queue no longer mistakenly changes NR/SR order; vertical synchronization maintains low-depth queuing. Comparison mode clearly shows "frame generation paused" to avoid false positives.
- **Window and UI**: Fixed screen cutting/DPI crash, video overlay control bar/menu/prompt, minimalist black border and play bar cropping, dragging the window by mistake, inability to select sources on empty pages, vertical screen adaptation, full-screen taskbar/mode switching, Alt causing input pauses, pop-ups no longer appearing, input frame rate interrupted by refresh, slider supports direct input and arrow keys.
- **Information display**: GPU usage no longer accumulates across multiple graphics cards; the stage time bar no longer flashes repeatedly during reconstruction; the list displays the NR time consumption of each layer; the load budget follows the half-speed rhythm; the homepage card stably updates the subtitle, reduces click loss during reconstruction and increases the navigation log (the unrecurred Xbox/PS5 mis-opening report is not declared as fully positioned).
- ** capture/streaming**: Magewell SDK mode stops parallel DirectShow video to avoid contention; ResizeBuffers fail backoff; fix capture color control boundaries, MJPEG dropped frames excessive reset history, audio device selection save, source switch residual picture; capture/streaming can be paused and resumed; save pairing, decoding path and Reflex unloading fixes.
- **Export**: Can be retried after cancellation, queue order/entry status, format incompatible subtitle processing, ETA continues when paused, repeated ETA, slow GPU frame is accidentally killed by a fixed two-second timeout. Now wait and record slow frames/faults according to device status, and do not regard real GPU stuck as export success.
- **OBS**: Recurring scaling crash and capturing UI instead of video under default GPU UI; new compatibility mode to avoid multi-swap chain conflicts. The previous Vulkan solution was abandoned and was not included in the results.
- **Icon**: EXE new icon and Qt window/taskbar icon are explicitly set to solve the taskbar default placeholder icon.


### Verification and Survival Boundaries

Merged build via 11 sets of regressions (83 Xbox, 32 Qt Quick), three versions of NR list/node switching and restart saving, and actual 1.5×/2×/3× playback and startup recovery; RTSS auto/off compatibility both paths via NR/SR, DLSS/XeSS/FSR3 and full screen switching when OSD content is turned on. Packaging verification is recorded in the 2.0.2 execution log. Native RTX 5070 testing cannot replace RTX 20/30/40/other 50 series, real Xbox long-term streaming and console VRR capture card actual testing. The reason for the increase in 4K full-screen memory of the 5060 Ti has not yet been confirmed, and the optional exit window is only an emergency protection. Some RTX 40 NR TDR, 5090 specific XeSS/Rhythm, GC573/4K X, HDR screen image quality/end-to-end latency and stability issues remain unresolved or unverified. The natively verified version of RTSS is 7.3.7, and Game Plus and other versions have not been verified.

The application version number does not change the experimental runtime boundary. Community NR/FG does not represent manufacturer certification or complete official DLSS 5 integration; adding a valid signature of the original DLL does not mean Veyra has obtained official certification. Users can still replace the DLL, but ABI/driver compatibility is not guaranteed.

## Support & feedback / support and feedback

<p align="center">
  <img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v1.4.0/docs/images/1.4.0/donate-wechat.jpg" alt="WeChat Sponsored" width="220">
  &nbsp;&nbsp;&nbsp;&nbsp;
  <img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v2.0.0/docs/images/2.0.0/community-group.png" alt="Veyra Communication Group 4" width="220">
</p>

Left: optional donation; right: community group. QR valid before 2026-10-09.

Left: WeChat sponsorship (voluntary, does not affect functionality); right: communication group. The group code is marked in the picture and is valid before **2026-10-09**. Please check the warehouse for updates when it expires.
