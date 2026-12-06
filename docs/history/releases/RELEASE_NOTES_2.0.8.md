# Veyra 2.0.8: Low-latency links, game mode and remote controllers

This update focuses on real-time game experience: **Reduce the extra wait for capture and frame generation links, allow the enhanced graphics to directly operate the game, and add variable refresh and the use of capture card graphics with remote controllers. ** Also incorporates Claude and Codex interface, capture, rendering, streaming control and stability fixes since the release of 2.0.7.

## Download and upgrade

- [NVIDIA Complete Carrying Case](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.0.8/Veyra-2.0.8-NVIDIA-win64-portable.zip)
- [AMD Complete Carrying Case](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.0.8/Veyra-2.0.8-AMD-win64-portable.zip)

Select a package according to the graphics card that Veyra actually operates on, completely unzip it to a new directory, and run `veyra_qml_ui.exe`. Don't just replace the EXE, and don't overwrite the entire runtime library of the old version.

**Directly promote two packages that have passed user testing, only changing the external download file name, without rebuilding or repackaging. ** ZIP, EXE, QML, shaders, runtime components are maintained byte by byte; within the package `2.0.8-test` The display name, folder name, and original test manifest tags are retained, and the Windows file version is 2.0.8.0.

## 1. First update: Delay link optimization

Reduce extra queuing and repeated waiting from taking input, submitting GPU work to rendering and sorting the wait sequence:

- **XeSS present immediately after submission**: Input, processing submission, and rendering are kept in the same XeLL cycle, reducing the gap and polling jitter of the CPU waiting for the GPU to complete before submitting the rendering.
- **Limit the backlog on the display side**: Optimize the capacity management of low-latency queues and explicit synchronization, move the required waiting as far as possible before reading real-time input, and avoid long waits after getting the picture; different backends are processed according to their own rendering contracts.
- **Magnification and screen refresh rate tips**: When the output target exceeds the screen capacity, suggestions will be given in the status bar and below the magnification to help choose the appropriate magnification. This prompt retains the magnification selected by the user and does not adjust the magnification automatically.
- **Improve latency diagnosis**: Record the display backlog, rendering completion, input callback and GPU segmentation time, and correct the time attribution of earlier renderings when statistical lags occur to reduce misreadings.
- **Full-screen operation is smoother**: You can hide the control bar and use Home to temporarily call out the adjustment panel to reduce interface interference during games.

Frame generation still requires the adjacent original frames that actually arrive, and NR/optical flow/model calculations still have costs. The income depends on the source frame rate, magnification, GPU, screen refresh rate and synchronization method, and cannot be guaranteed to be the same for all combinations.

### Already have measured data

The following table shows the same scene comparison or corresponding stage verification of the native RTX 5070. P95 in real-time logs are measured in stable windows; they describe the software stages separately, not the optical end-to-end delay from keypress to screen.

| Items and conditions | Compare results | How to understand |
|---|---|---|
| T911, 2560×1440 / 60, NV12, NR + XeSS 2X, 320Hz | callback → render call returns P95 about **10.0 → 3.0ms** | The submission phase is reduced by about **70%**; now the rendering submission can be completed earlier than the GPU, and the actual display of the picture is still constrained by factors such as about 8ms of GPU work. It cannot be said that the total delay has been reduced by 70%. |
| Screen capture, 30fps, XeSS 2X, no NR, 320Hz | Callback → Presentation call returns P95 **3.8 → 3.0ms**; test window period is misaligned **922/960 → 0/960** | The commit phase is reduced by about **21%** under light load, and XeLL cycles are aligned. |
| T911, 2K60 NV12+NR, DLSS 6X, Standard → New Performance Mode | frame generation GPU P95 **8.1 → 3.3ms**, expired frame generation **7.7 → 1.0 times/second** | The frame generation GPU work is reduced by approximately **59%**; this is an optional performance mode of RTX50, there are model trade-offs, and it cannot be extrapolated to other models or full-link acceleration with the same image quality. |
| Same device and input, DLSS 4X, Standard → Performance mode | frame generation GPU P95 **5.6 → 2.8ms** | This scenario is about **50%** reduced. |
| Six effects, no media, actual node/professional interface NR parameter modification | Original script about **65–80ms → about 5ms/time** | Parameter response time is reduced by approximately **92%–94%**; this is interface editing, not video processing speed-up. Structural updates for mobile nodes are still around 61–64ms. |

Theoretical extrapolation was not used in lieu of 60Hz/PBP optical retests. Original conditions and final package regression see [Release Acceptance Record](RELEASE_2.0.8_ACCEPTANCE_2026-10-15.md). 

## 2. Window/Monitor Capture: Game Mode

Enabled in **Screen Capture → Game → Game Mode**, start capturing after selecting a game window or monitor. Veyra displays an enhanced image in full screen on the corresponding screen, keyboard and mouse operations are transparently transmitted to the following program, and the controller is received by the actual game or remote software.

- **Home**: Call out the screen adjustment panel; list mode displays the adjuster, node mode displays the node canvas.
- Press **Home/Esc** again, or click on the screen next to the panel: close the panel and continue operating the game.
- **Ctrl+Alt+Home**: Exit full screen and passthrough and return to Veyra; capture continues.
- When the game window is closed or the capture fails, transparent transmission will be automatically exited and the reason will be prompted; if the safe exit hotkey cannot be registered, transparent transmission will be refused.
- The capture pointer no longer overlaps with a delayed cursor; game mode restores full-screen cropping to reduce click position offset.
- Remove the window/monitor capture yellow frame when the system allows it; fix the issue of the playback bar being captured into the screen and some window operations being interlocked.
- Added protection exit processing when the interface becomes unresponsive.

Borderless full screen gaming is recommended. Game windows that do not fill the screen will prompt that the click position may be inconsistent; this version does not include any zoomed mouse coordinate mapping, and exclusive full-screen and anti-cheating games are still verified according to the actual environment.

## 3. Variable refresh (VRR)

*The "Variable Refresh" switch is added to the *Display** page, and it displays whether it is taking effect, not taking effect and the reason. In conjunction with the G-SYNC / G-SYNC Compatible environment where the driver has been turned on, the presentation method is selected based on the monitor's capabilities to reduce the impact of refresh waiting.

- When the capability is not supported or cannot be confirmed, the entry will be grayed out or the specific status will be displayed.
- Veyra saves its own switches and does not modify the global driver settings; the corresponding functions need to be enabled in the graphics card driver and monitor first.
- Current capabilities query is provided by the NVIDIA driver; compatible FreeSync screens connected to NVIDIA graphics cards can be used as G-SYNC Compatible. This cannot be used to claim that the native VRR path of AMD graphics cards has completed real-card verification.
- Native screen driver reporting does not support VRR, real capability disabling, status prompts and simulated rendering rules have been checked, real variable refresh revenue still needs to support device verification.

## 4. capture card screen + remote controller, and remote computer games

### PS5: Separate graphics and controls

The capture card page has added **PS5 controller control**: the game screen enters Veyra through HDMI capture card, and the controller controls PS5 through remote play.

1. Complete console pairing on the PS5 streaming page.
2. Turn on "Control PS5 with Remote Play" in the capture card settings, select the console and connect.
3. If you want to stream the screen of this computer to a handheld device/another computer, use third-party remote software, and enable "background forwarding handle" and capture card "audio monitoring" as needed.

Supports "whoever presses the button uses it", current controller name, login PIN, failed reconnection and status prompts; reconnection in capture format does not require disconnecting controller control at the same time. Fixed issues such as the old timer closing the new controller when switching sources, and reconnecting after disconnection. Users have reported that the real machine works normally; different host/controller/network combinations are still verified separately.

The remote play connection still has a protocol keepalive media stream; Veyra does not use it as a playback screen, nor does it enable a second set of media decoding. Whether the gyroscope and touchpad can be forwarded depends on the virtual controller capabilities presented by third-party software.

### PC: Enhanced graphics and remote play

Veyra's game mode enhanced screen can be transmitted to a handheld device or another computer through third-party remote software and compatible clients such as Sunshine/Apollo, and the third-party software can transmit back the keyboard, mouse/controller. PC games receive return feeds, and Veyra is responsible for capture, enhancement, and native rendering; the PS5 capture card scene further forwards the virtual controller to the console. The remote server and client need to be configured by themselves and cannot be installed casually.

## 5. Other new additions and all fixes

### Performance and enhancements

- **DLSS frame generation performance mode**: The list/node page can be turned on and off, and it is turned off by default; the NVIDIA package comes with the verified 310.9.16.0 runtime library, which is only used by RTX50; RTX30/40 retains the original compatibility path, and the export is still in standard mode.
- **Dual-card computing selection**: In the settings, the graphics card selected by "GPU Occupancy Monitoring" can be responsible for enhancement/frame generation/export at the same time; the capability detection changes with the actual computing card, and unavailable backends are migrated when switching, and the parameters are retained. Switching back to the original card in list mode restores previously remembered frame generation selections.
- **Full-size RTX Video SR Optimization**: Video file, streaming, and compressed capture preserve compression artifact fixes; uncompressed capture/screen capture skips this extra processing when the input already reaches the target resolution. 1080p → 4K and other real magnification is maintained.
- **Settings and Statistics Alignment**: Wait for the corresponding indicator window after switching settings, clear old frame generation counts, and reduce instantaneous false alarms and rollback/half-frame status mismatches.

### capture is compatible with

- Fixed the issue where the capture page gets stuck when the driver reports about 15,000 formats: format list caching, filtering/deduplication and one-time reading to retain the actual available formats.
- The frame rate menu displays commonly used frame rates by default and retains corresponding values such as 59.94. It provides "Show all available frame rates" to view the complete list of drivers to avoid long lists affecting operations.
- **Compatible with built-in audio in capture cards such as GC550**: Adjust the picture clock selection; when there is only audio but no video, try another clock method to reconnect, and report loop disconnection/reconnection after audio monitoring.
- **BMD input selection**: Enumerate available HDMI/SDI and other actual connections by device, set and read back, and then filter the available modes by input; save clear port selection to avoid relying only on the driver default port. Corresponding failure/recovery path completion test, field black screen still needs to be confirmed by the affected device.
- **Douyin Live Companion Compatibility**: Identify the companion process and use the software interface when starting; when the companion is running, the real-time GPU priority requested by the user is temporarily limited to high, and the request value is restored after exiting. Supplementary parallel software/module diagnostics; actual companion parallel load remains to be retested by field.
- The interface icon is restored after the GPU device is reset; an automatic reconnection and more complete DRED diagnosis are added when capture fails. Resilience does not mean that all causes of GPU freezes have been identified.

### Interface and playback

- NR, RTX Video HDR, color correction, curves and protection parameters use local updates to reduce full page reconstruction when dragging sliders; settings are still saved.
- The component list is cached/refreshed on demand, reducing repeated scanning of the runtime list and rebuilding a large number of interface lines during playback.
- Fixed the issue where external settings binding is lost after the switch is clicked: when presets, cross-page modifications or settings are rejected, the display follows the true value.
- When the window capture is continuously resized, the old frame pool is retained. The size is stable for about 300ms before rebuilding, reducing continuous freezing; it may be cropped/leaved when dragging, and the final switch still takes an initialization time.
- Fixed the coordination of video direction metadata, vertical screen ratio, non-square pixels and presentation motion coordinates, and added 0/90/180/270 degree verification.
- Fixed the issue where the video area on the node page crosses the boundary and blocks the lower operation bar. The normal/software interface and different zoom ratios unify the boundaries of the video area.
- Full-screen Home can bring out professional adjustments from minimalism and canvas from node mode; restore the original page after exiting to avoid redundant page animations.
- **Check for updated official access**: Every time you start querying GitHub in the background, the new version will automatically disappear after a short prompt at the top; no updates will be silent, and the settings page will retain manual checking. Timeout/network failure does not block playback.
- Log rotation: Keep an old log when the existing log exceeds 16MB at startup, and rotate it when a single run exceeds 64MB to avoid unlimited accumulation.
- Supplement the Traditional Chinese, English, and Japanese prompts for the new entrance and related layout/export page/rollback/subtitles/life cycle regression.

Features released in 2.0.7 such as VFG mix files, content rhythm rework, XeSS Edge Shield, playlists and PGS/SUP will continue to be retained; this time there is no replacement of the VFG model or re-promotion of previous mix file benefits. [Previously updated](RELEASE_NOTES_2.0.7.md). 

## Verification, components and corresponding source code

- The final package has passed the user's local trial; the local 35 targets can be built, and a total of four GTA4K playbacks of the D3D12/software interfaces decompressed by the two manufacturers' ZIPs have passed. AMD package launch on NVIDIA machines does not represent AMD NR/FG real card verification.
- The VFG synthetic asynchronous verification once had 22 abnormalities; 2425 independent complete retests and actual 4X playback passed, and the reason is unknown. The five strict RGB threshold failures of HDR Desktop also exist in the original version of the baseline. Keep the original records and do not interpret passing the retest as having located the root cause.
- GC550/BMD, real live broadcast companion parallel load, AMD/Intel enhancement, real VRR and cross-device remote control are still verified according to the corresponding hardware. Software segment timing does not replace on-screen end-to-end testing.
- New DLSS performance mode original: 310.9.16.0, 7506544 bytes, SHA256 `CADEE1AA6DB3907BABDC3285DA2AEBC4553D92B89C38BA3EAE8ABD8BBA1BEA72`, NVIDIA valid signature; still experimental integration, does not represent manufacturer certification. Run the manifest for release auditing without locking out user-compatible replacements.
- [Corresponding source code archive](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.0.8-sources),[Build and source code instructions](BUILD_2.0.8.md), [Full change coverage index](RELEASE_2.0.8_CHANGE_INDEX.md),[acceptance record](RELEASE_2.0.8_ACCEPTANCE_2026-10-15.md). 

| publish file | SHA256 |
|---|---|
| NVIDIA ZIP | `e89972d234fc79167c08b2183b42347c9ace606663b9ac363e2d09a547afe0ba` |
| AMD ZIP | `1740d7dbc6c8307d0dd8deefb9aaafac4398ed0e40022b1e40e66a86092ecda9` |

## English

**Veyra 2.0.8 focuses on lower application latency, interactive enhanced gaming, variable refresh, and capture-card video with remote controller forwarding.** It combines Claude's and Codex's completed work since 2.0.7.

- **Latency:** align XeSS submission and presentation within one XeLL cycle, remove unnecessary CPU waits, constrain display backlog and improve diagnostic attribution. Refresh-budget hints keep the selected multiplier and suggest alternatives. In the T911/1440p60/NR/XeSS2X test, callback-to-Present-return P95 changed about10→3ms; this is early submission, not a70% reduction in optical latency.
- **Game mode:** enable it in Screen Capture for a window or monitor. Veyra shows the enhanced image fullscreen while input reaches the underlying application. Home opens adjustments, Home/Esc closes the panel, Ctrl+Alt+Home exits passthrough. Borderless games are recommended; arbitrary mouse-coordinate remapping is not implemented. Capture borders and accidentally captured controls are handled where Windows permits.
- **Variable refresh:** a saved Display switch with active/inactive explanations. Current capability detection uses NVIDIA's driver, including G-SYNC Compatible displays; genuine VRR benefit and native AMD behaviour need suitable hardware validation. Driver settings are user-managed.
- **Capture + controller:** PS5 control can run alongside HDMI capture without decoding a second playback stream. Pair the console, enable capture-card PS5 control and optionally allow background forwarding. Protocol keepalive media still exists. For remote PC gaming or relaying this enhanced picture to another device, configure third-party streaming software with controller/input forwarding yourself.
- **DLSS performance mode:** optional, default off, RTX50 only, audited310.9.16 runtime. T911/2K60/NR6X FG GPU P95 changed8.1→3.3ms;4X5.6→2.8ms. Quality can differ; these are stage measurements, not universal equal-quality gains. Export remains standard.
- **Other fixes:** compute-GPU selection, native-size VSR skipping for uncompressed sources, huge capture-format-list hangs, common/all-rate menus, GC550 embedded-audio clock compatibility, explicit remembered BMD inputs, Douyin process compatibility, one-shot capture recovery and GPU-reset icons, granular slider updates, cached components, controlled switches, debounced capture resizing, portrait/display geometry, fullscreen panels, asynchronous startup update banners, bounded logs and setting/metric alignment.

The two approved ZIPs are promoted unchanged under release filenames; their internal2.0.8-test labels and original manifests remain. Four final-ZIP playback checks passed. An intermittent VFG synthetic check and baseline HDR RGB threshold failures remain documented; no universal hardware or optical-latency claim is made. See the acceptance record and corresponding-source links above.
