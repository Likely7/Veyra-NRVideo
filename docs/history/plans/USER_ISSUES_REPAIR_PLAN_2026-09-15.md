# User centralized feedback repair plan (2026-09-15)

Status: The local candidate has been built and passed the software short test; hardware acceptance and limited functionality still see Section 8. branch `codex/user-issues-repair-20260915`, baseline `6206b5a`. 
Scope: video player, capture card, PS5 streaming, enhancement pipeline, video export and color management.  
This plan does not authorize the release of new versions, replacement of running components, or modification of graphics card drivers.

## 1. Goals and Principles

The goal of this round is to break down user feedback into reproducible, positionable, and regressable engineering tasks. Each fix must also have:

- Logs or test evidence corresponding to the phenomenon;
- Explicit status, queues, timestamps, and color contracts;
- Automated testing or manual acceptance steps that can be independently regressed;
- Keep the real error code when it fails, and don't use "rollback success" to cover up the backend failure;
- Do not consider one graphics card, one capture card, or one successful boot as proof of full device compatibility.

Players, capture cards and streams continue to be shared `FrameSource -> EnhanceGraph -> FrameSink`. This round does not replicate a second set of enhancement chains, nor does it mask performance issues with infinite queues or blocking UI.

## 2. Current known evidence

### There is evidence

- Capture audio automatic synchronization and startup backlog have independent fix candidates; their testing uses synthetic capture timing and real WASAPI mute output, and still requires user feedback for real capture card retesting.
- In the existing streaming exception log, the video has been received, D3D12VA has been decoded, and the NVOF, SR, and FG initializations have all returned successfully; then an error message appears `swapchain mode rejected requested=3 actual=4`, the session is cancelled. Currently it's more like showing a swap chain mode fallback handling error that can't be directly blamed on the pairing or network.
- There are historical repair documents for OBS capture compatibility mode and window resize, but after 1.2.0, you still need to check with 1.1.0 to confirm whether it is returning.
- HDR/SDR and HDR10/5.1 already have color contracts and construction records, but users have reported that they are all gray, and end-to-end grayscale and color block evidence must be added.

### not proven yet

- Dolby Vision native decoding, RPU preservation and native output; HDR10 cannot be used as a proxy for Dolby Vision.
- True overload boundaries for RTX 4060/4070/4070 Ti; RTX 5070 or RTX 50 cannot be substituted for 40 series acceptance.
- User export log `completed sample queue overflow` Full context with BT.2020 error; original export log and input media information required.
- The cause and effect relationship of "PS5 VRR causes audio delay of several seconds"; it needs to be compared with the same capture card VRR on/off.

## 3. Phased construction sequence

### Phase A: Unavailable state and recovery

Prioritize fixing error states that will prevent users from continuing to use.

#### A1. PS5 streaming enhanced initialization failed

Phenomenon: The pairing is successful and the video is received, but after clicking Enhance, it shows that the initialization failed or the session was closed.

Implementation:

1. Record the swap chain capability detection, request mode and actual effective mode separately.
2. SDR, HDR, live broadcast compatibility and window resize use explicit fallback order; rebind rendering resources when the actual mode changes and do not directly terminate the stream.
3. Use the existing transmission/decoding status and enhancement/rendering logs to locate the failure stages respectively; no additional five-layer connection state machine was built in this round.
4. If NGX/NVOF/XeSS fails, only the corresponding backend is disabled, and the basic video can still be displayed.
5. Log HRESULT, NGX/XeSS return values, swap chain format, color space, and window size for each stage.

Acceptance: After successful pairing, no enhancement, NR, SR, DLSS FG, XeSS FG, HDR/SDR, full screen/window will be started once each; any single failure cannot close the basic video.

#### A2. OBS resize return

Phenomenon: When using OBS game capture starting from 1.2.0, the error state will occur after zooming in and out of the window; this problem does not exist in 1.1.0.

Implementation: Check the actual resource ownership of resize, wait for relevant old resources to be fenced and rebuild the rendering buffer; only rebuild the corresponding graph and reset history when the enhancement input/working size changes, pure window scaling cannot rebuild all enhancements uniformly. Disables old backbuffers from being freed or reused during GPU use.

Acceptance: Continuously drag the window, maximize/restore, full-screen switching, DPI change, OBS simultaneous capture; check that there are no black frames, no error status, and no old size resource access.

#### A3. Capture card disconnects and automatically reconnects

Implementation: Detect DirectShow device failure events, video sample stops and WASAPI endpoint errors; retain UI/settings, cap back off by 1 to 5 seconds to continuously retry the original device, stop to interrupt the wait. After success, the original video format will be restored and the history will be reset. Changes to the device path or format contract require reselection. Independent WASAPI audio recovers on its own; video is retained when DirectShow audio startup fails, and independent audio pin hot rebuild is not implemented this time.

Acceptance: unplug/plug back, device occupied by OBS, device format changed, audio endpoint disconnected individually, continuous disconnection and reconnection; no switching to other devices, no loss of user selection.

#### A4. capture card select memory

Implementation: to stabilize `DevicePath` Main key, display name is for display only; saves video format, frame rate, pixel format and audio endpoint. When starting, the last device will be matched first. If the device does not exist, it will be displayed as not connected, and other devices will not be selected silently.

Acceptance: Restart the software, unplug and unplug devices, coexistence of devices with the same name, change of device order, and upgrade of old configurations; configuration files must not save temporary enumeration serial numbers as unique identifiers.

### Phase B: Color and Input Format

#### B1. HDR/SDR gray

Implementation: Explicit logging per frame or per source `matrix/range/transfer/format`, uniformly enter linear working color; SDR does not use HDR tone mapping, HDR selects HDR output or clear tone map to SDR according to the display capability; repeated conversion is prohibited.

Acceptable materials: SDR black and white gray scale, BT.709 color block, BT.2020/PQ, HLG, full/limited range. The acceptance log must be able to explain the input, workspace and output, and not use screenshots to the naked eye as the only evidence.

#### B2. Video export BT.2020 conversion failed

Implementation: Use the first actual decoded frame to determine the color contract before exporting, and reserve the first frame for export. SDR supports BT.601/709 and BT.2020 NCL conversion; HDR uses PQ/HLG to HEVC Main10 HDR10. There is currently no new HDR to SDR export selector; preview forcing SDR does not change the export contract. BT.2020 CL remains unequivocally rejected.

Acceptance: Export output frame number, PTS, color metadata and decoding backtest are consistent; HDR input must not trigger `BT.2020 input is not supported by BT.601/709 SDR conversion`. 

#### B3. Dolby Vision

Delivered in three tiers:

1. Identify whether Profile, base layer and RPU exist;
2. Provide base layer compatible playback first, or explicitly convert to HDR10/SDR;
3. Native Dolby Vision output is only evaluated after confirming RPU decoding, encoder, Windows display chain, and authorization.

The UI must be labeled "Compatible for playback/conversion" before completion and must not claim to be native Dolby Vision.

### Phase C: Player interaction and fluidity

#### C1. Seek, full screen progress and shortcut keys

Implementation: Inherit the mechanism of displaying the target position during dragging, releasing the commit and overwriting the old request with the latest request; cleaning up the first frame cache and expired seek results. Decoding and seek are executed in the existing EngineController worker thread, and the UI does not wait; no independent pre-decoding thread is added in this round. The progress bar, mouse wake-up and keyboard focus are retained in full screen; the left and right arrow keys default to 10 seconds before and after.

Acceptance: Continuous dragging of 4K files, dragging to the end, repeated forward and backward jumps, full screen/window switching, audio recovery; no visual rebound of first bouncing back to the old position and then jumping.

#### C2. Player fluency

Measure first, then optimize: log decode waits, boost waits, GPU fences, rendering deadlines, UI message delays, queue lengths, and drop reasons. Eliminate UI waits for decoding, per-frame CPU fence waits, old seek result submissions, and unbounded task queues.

Live preview can discard expired enhancement work, but it cannot change the export path to dropped frames, nor can it slow down the audio to create synchronization artifacts.

#### C3. UI flickering

Troubleshoot Win32 invalid areas, swap chain rebuild clear screen, DPI resize and control rebuild. Change to differential update control, the picture layer is separated from the UI layer, and the previous frame or explicit loading state is retained during swap chain reconstruction.

Acceptance: Mode switching, full screen, resize, error prompts, scrolling and parameter real-time modification screenshots return; check that there is no black screen flickering and control jumping.

### Phase D: Internal Processing Resolution and Performance

#### D1. NR internal processing resolution

Increase `480p / 720p / 900p / 1080p / 1440p` gear. They represent the NR/enhanced working size, which does not change the final output size; the actual extent is calculated according to the source aspect ratio, and the three sets of source/internal/output resolutions are displayed.

Each file records video memory, GPU time, actual processing FPS and dropped frames; the default settings remain compatible with existing settings and do not replace user-saved settings without authorization.

#### D2. 40 series overload

Let’s first differentiate between real GPU timeouts, queue backlogs, memory shortages, and error thresholds. Record GPU time, memory budget/occupancy, queue depth, backend and driver version for each stage. Continuous Overload continues to use bounded real-time preview scheduling, and prompts the user to select a lower internal size; the selected resolution or effect cannot be modified without authorization, and the target frame rate cannot be directly locked at 30 and pretended to be normal.

The acceptance test covers at least RTX 4060, 4070, and 4070 Ti; if the machine does not have a corresponding real card, only code and log verification will be performed, and the hardware will not be declared to have passed.

#### D3. FG/XeSS Timing and Redundancy

Unify the GPU timestamp/fence interface to display GPU execution, CPU submission, waiting and rendering times separately. When the backend does not provide hardware timestamps, "Not Provided" is displayed, and 0 or unknown cannot be added to the total delay. Audit whether NR, SR, optical flow, and FG are repeatedly waited or included in the total delay.

#### D4. FG backend failed

Mark the failure attribution according to NR/SR/FG/optical flow/NGX core/basic resources, and the original SDK/HRESULT/SEH is retained in the log. The UI displays backend and failure recovery prompts. You need to check the log for error codes. Disable the failed backend and its dependencies on healthy GPUs and retain basic playback; basic faults such as device loss will still report errors. XeSS rendering failure requires discarding uncommitted commands, rebuilding the scheduler and swap chain. You cannot just cancel and continue to use the failed scheduler.

### Stage E: Video Export Queue

#### E1. completed sample queue overflow

The source code confirms that the alarm comes from `include/veyra/diagnostics/GpuTimer.h` The GPU timing sample queue (maximum 64), not the video frame queue. First check the subscribers and consumption paths, fix the loss of subscription and timing samples when there are no consumers, and clearly distinguish telemetry and video frames in the log. In addition, the actual export frame queue and back pressure are independently audited, and this alarm cannot be used to assert export frame accumulation.`flow=0 fallback=single-image` It needs to be judged based on the actual source and whether there is history, and the attribution cannot be combined with sample overflow.

Acceptance: Export long video, 4K, FG switches, scene switches, and HDR; check queue spikes, final zero, framerate, PTS continuity, cancel cleanup, and output decodability.

## 4. Dependencies and delivery batches

### Batch 1: A1, A2, A3

Goal: No longer enter an unrecoverable state due to stream initialization, window change or capture card disconnection.

### Batch 2: B1, B2, C1

Goal: Unify the colors first, and then fix the seek/full-screen interaction; otherwise, there will be no credible images and timelines for subsequent performance comparisons.

### Batch 3: A4, C2, C3, D1

Goal: Improve repetitive operations, low-configuration usability, and daily smoothness.

### Batch 4: D2, D3, D4, E1

Goal: Handle backend failure, 40 series overload, incomplete timing and export queue issues.

### Lot 5: B3

Goal: Evaluate Dolby Vision after compatible playback and HDR conversion are stable, without stuffing unverified native output into the mainline.

## 5. Fixed acceptance contract for each batch

- The build is successful and the actual build command and dependency path are recorded;
- Relevant unit/integration tests pass and failure logs are retained;
- At least one short test of a real GUI;
- Document input, job, output resolution and color contracts;
- GPU/NGX/XeSS/NVOF return values and HRESULT are entered into the log;
- Do not submit source code for running components, SDKs, models, user configurations or test media to Git;
- When the user hardware is not connected, clearly write "not executed", and do not use synthetic tests to pretend to be full card acceptance;
- Versions will not be released automatically in this round, and release requires explicit authorization.

## 6. External evidence currently required

Priority collection before construction:

1. Desktop "Streaming exception.log" has been read: the presentation mode requested=3 actual=4 was mistakenly rejected. After repair, the device needs to be fed back for retest;
2. Complete log of video export failures, input file information and export settings;
3. 4070/4070 Ti overdrive log, including driver version, source resolution, internal processing resolution and all effects switches;
4. HDR/SDR gray each source media or capture card color log;
5. OBS resize regression 1.1.0 and 1.2.0 logs;
6. capture card disconnect, reinsertion and device enumeration logs.

Until this evidence is available, A4, C1, C3, and the log/status framework can be constructed; one cannot claim to have resolved B1, D2, E1, or A1 on the user's device.

The above text is the initial evidence collection sequence; as of this candidate, the repairs and inspections that can be performed on this machine have been advanced, and the following records are the actual delivery status.

## 7. Make it clear what not to do

- Don't solve stutter by increasing buffering; this will turn stutter into a higher latency.
- Don't use "system HDR is not turned on" to explain all graying; you must check the color contract first.
- HDR10, HLG or base layer playback is not claimed as Dolby Vision.
- Do not generalize the results of one RTX 50 to the entire RTX 40 series.
- Do not use 0, unknown or software submission time to fake XeSS/FG GPU time.
- Not combining export queue overflow, flow fallback, and color conversion errors into one general "performance shortcoming".

## 8. Item-by-item delivery status

**Color conclusion revised: **Users subsequently reported that the same video, without enhancement, was darker on Veyra. The old BT.1886 tests in Item 6 and Section 9 can only prove that the code executes as expected, but cannot prove that the colors played are correct. Overturned and fixed with software/hardware decoding of the same actual video, pixel-by-pixel and render buffer checks; latest evidence and candidate identification with `SDR_CODE_VALUE_ROUNDTRIP_REPAIR_2026-09-15.md` The old candidate hashes and colors are retained for retroactive purposes through record keeping.

| User serial number | This round of realization | Current evidence and remaining acceptance |
| --- | --- | --- |
| 1 capture card memory | Atomic save stabilizes video path, format semantic key, audio endpoint and color selection; prompts to reselect if missing | Unicode/configuration round-trip test passed; multiple cards with the same name, enumeration change order waiting for real cards |
| 2 player seek/fluency | Clear the expired first frame cache, skip the replaced target, record the time taken to decode to the first frame; retain the UI instant target | User 4K file passed 6 long-distance jumps and paused continuous jumps, 157 to 339ms; no comparison before modification, no claim to reach PotPlayer speed |
| 3 UI flashing | The video surface being played is no longer blackened by GDI WM_PAINT; window resize does not rebuild the entire enhancement map | UI contract and GUI short test passed; page-by-page visual acceptance has not yet been completed, and all flickering cannot be determined to be eliminated. |
| 4 capture disconnect and reconnect | DirectShow event/3 seconds frame break triggers reconnection to the same device, 1 to 5 seconds back off, restores original format/color contract and new epoch; WASAPI original endpoint continues to restore | WASAPI invalid endpoint exceeded the old 3 times limit and the abort backoff test passed; physical unplugging was not performed; DirectShow audio alone failed initialization without automatic pin reconstruction |
| 5 Full screen progress/fast forward | Continue to use the full-screen automatic hiding/awakening progress bar; add the left and right direction keys for 10 seconds, and do not occupy other value sliders or input boxes | Pause seek/resume and UI contract approved; direction key operation awaits user acceptance |
| 6 HDR/SDR gray | Corrected the suppression caused by non-reciprocity between BT.1886 working decoding and sRGB output; retain SDR code values for files and explicit BT.709 capture; retain HDR and wide color gamut contracts | The maximum deviation of real file soft/hardware decoding in the same frame dropped from 13.31 to 0.63, showing a new deviation of 0; HDR regression passed. Other player settings and user equipment still need to be retested |
| 7NR resolution | 480/720/900/1080/1440/native, maintain the aspect ratio, reduce the internal NR/flow, and the output and export size will not shrink with the gear. | The contract for setting round trip, aspect ratio and export size is passed; the performance curve of each hardware level has not been tested. |
| 8 OBS resize | Accept legal flip mode overrides; retain old buffers and delay retry on temporary ResizeBuffers failure, check device status | The same window 1920/2560/3840 is repeatedly resized, and the real GPU read back is consistent in normal/capture compatibility mode; OBS hook recurrence feedback device is not loaded |
| 9 Dolby Vision | Identify the configuration/RPU, P7 and clearly compatible P8/P10 go to the HDR10/HLG/SDR base layer; P5/unknown compatibility or color mismatch reject and explain | The routing contract passed; the real DV media was not accepted. No RPU/enhancement layer reconstruction or native DV output implemented |
| 10 FG backend failed | Initialization/running reduces the effect according to failed components, and the UI displays the actual application settings; XeSS continues to play after failure and reconstruction, and can be manually re-enabled. | Real NR/XeSS enablement, fault injection, recovery, and re-opening of the same session all pass; the fault injection is not a recurrence of the reporter's real hardware error |
| 11 XeSS Timing/Redundancy | The outer loop continuously collects GPU timing, and pauses/images are also consumed; XeSS internal timing is clearly unmeasured, so do not fill in false 0 | The contract and software short test passed; the SDK does not provide internal GPU timing and cannot claim to achieve accurate XeSS time-consuming |
| 12 Export issues | Confirm that the old overflow is the telemetry queue; correct subscription consumption and logs; export the HDR/bitdepth determined by the actual first frame, and completely retain the source frame | H.264/HEVC native 4K 2X frame number, audio track, cancellation check passed; PQ export 30 frames Main10/2020/PQ+5.1 passed; the original file/complete log of the feedback person is still missing |
| 13 40 series overload | Use the GPU execution interval of the same frame to estimate the recovery budget, eliminate CPU late polling, and deduct the FG cost of the same frame from the total cost of the same frame to avoid accidentally locking the frame generation | The native NR+2X injects 70ms of blocking and automatically recovers, about 13→46fps, generating about 19fps; it is not a stable 60fps or 40 series real card proof |
| 14 PS5 initialization failed | Repair requested=3 actual=4 legal flip swap chain was mistakenly rejected, backend failure can retain basic playback | Local swap chain/recovery test passed; actual test on user PS5 without reconnecting, no claim to have cured the network or pairing failure |

## 9. Actual verification and candidate entries

Final build directory:`out/build/audio-continuity-repair-20260915`. The dependency is still FFmpeg with PS5 slice patch and dav1d, RemotePlay ON, and the original running components have not been replaced.

The commands are executed in the project root directory, and the single limit does not exceed 300 seconds:

```powershell
cmd.exe /c out\build\veyra-build-x64-release.cmd
out/build/audio-continuity-repair-20260915/veyra_repair_contract_tests.exe
out/build/audio-continuity-repair-20260915/veyra_ui_contract_tests.exe out/user-issues-ui-unique
out/build/audio-continuity-repair-20260915/veyra_wasapi_input_tests.exe --invalid
out/build/audio-continuity-repair-20260915/veyra_source_fidelity_tests.exe
# The following integration tests are wrapped in scripts/run-short-test.ps1 and can last up to 180 seconds:
# veyra_live_presentation_tests.exe <User 4K file> <Independent log directory> --backend-recovery
# Same as above --seek-stress / --file-fg-recovery
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/gates/delivery.ps1 -Root . -BuildDirectory out/build/audio-continuity-repair-20260915
```

- final build `logs/user-issues-build-20260915-k.log` exit0. 
- Contract item 137 failed 0:`logs/user-issues-contract-i.log`; UI: `logs/user-issues-ui-j.log`; WASAPI: `logs/user-issues-wasapi-invalid-i.log`; Repeat resize:`logs/user-issues-resize-i.log`, both exit0.
- NR and XeSS complete recovery:`logs/user-issues-backend-recovery-k.stdout.log` directory with the same name `engine.log`, all 12 items passed, exit0. Actual NGX Init/CreateFeature18 returns 0x1 (Success), NVOF Create status is 0; fault injection is clearly marked `backend-test`. 
- seek: `logs/user-issues-seek-j/engine.log`, 344.930/643.709/12/450/28/700 seconds The first presentation of the target takes 266.533/157.017/284.033/339.187/236.143/288.996ms, decoded 96/48/112/150/92/106 frames; paused latest 61 second target 221.771ms. Keyframe-to-target decoding is still the main source of waits.
- Overload recovery:`logs/user-issues-fg-recovery-h.log`;Restore frame generation without restarting audio or modifying selected configuration.
- HDR GPU: `logs/user-issues-hdr-color-20260915.log`;SDR/capture color block and source fidelity see corresponding `user-issues-source-fidelity-20260915`, `user-issues-capture-color-20260915` log.
- Final delivery:`logs/delivery/23d9cf72ba7a463aacda42f56be591e3/result.json`, 47.98 seconds, the software short test passed, and the capture real card is clearly marked for acceptance. The previous j version also passed, but this time it was resumed due to the supplementary XeSS.
- HDR export:`scripts/run-short-test.ps1` use `pq-tagged-51.mp4 --no-nr --no-sr --no-fg --hevc --export-out logs/user-issues-hdr-export-k.mp4`, 60 seconds upper limit, exit0; external ffprobe complete decoding count obtains HEVC Main10/yuv420p10le/BT.2020 NCL/PQ/30 frames, AAC 6-channel 5.1.
- Failed midway: The ResetReason enumeration name and the lack of standard headers caused the build to fail. This has been fixed; backend-recovery-i exited 2 early due to the omission of the test parameter whitelist, and j/k passed after the whitelist was filled. Once ffprobe used a dependent bin path that did not exist, it succeeded after using the installed CLI instead; these failures are not counted as passes.

Local entrance:`out/start-user-issues-candidate.cmd`. root directory `Veyra.cmd` It still points to the original x64-release, so it cannot be concluded that the old desktop entry has been updated. Final candidate EXE SHA256:`9DC754D09BB3835E605D32A8825040DFD25A24669D81789B8924D47351EEBAD3`. Not pushed, not released, not upgraded, not shut down.

## 10. Actual machine acceptance sequence and rollback

1. Start from the candidate entrance, do not enable enhancement first, check capture card/format/audio memory, HDR/SDR color, and then unplug and plug in the same device. Also test audio endpoint recovery when WASAPI is selected.
2. Starting from 900p NR+2X, 4070/4070Ti records the actual processing rate/generation rate, error code and overload recovery of more than 30 seconds; then compared with 1080p, it cannot be predicted based on the graphics card model that it will definitely meet the standard.
3. OBS game capture candidates, continuous maximize/restore, full screen/window; check that playback does not enter an error state.
4. File full-screen direction keys, drag, pause and jump; export with the original problem media, retaining the corresponding logs and complete settings.
5. PS5 presses the saved console connection; if it fails, the reception/decoding/rendering are checked separately, and re-pairing is not required to cover up the display error.

code fallback baseline `6206b5a`;This round is submitted in an independent branch, and the original application directory is retained during verification. Don't reset the user's uncommitted changes and don't extend the rollback to remove running components/pairs/configurations.

The next step is the candidate acceptance of the above problematic equipment and tracking the remaining defects according to the original logs. Native Dolby Vision, XeSS internal timing, DirectShow audio pin independent hot reconstruction and PotPlayer-level seek pre-decoding have not yet been delivered. This round of reporting cannot be called the completion of all 14 real-machine fixes.

## 11. User acceptance and audit updates

2026-09-15 Follow-up construction see [Independent frame generation and restoration](../reports/FG_STANDALONE_AND_RECOVERY_REPAIR_2026-09-15.md): The UI root cause of FG missing to enable total enhancement has been fixed, DLSS/XeSS are all passed when NR is executed 0 times; audio branch recovery, GPU budget missing samples, non-NVIDIA actual settings and under-speed copywriting have been completed. The complete software gate is passed, and the boundaries of hardware and unimplemented functions continue to be retained.

User 2026-09-15 confirmed that items 1, 2, and 3 were successful; the full-screen interaction was revised again and confirmed that item 5 was tested normally. For the latest item-by-item determinations, overturned repair directions, undelivered items and current candidate status, please see [14 Reviews](../reports/USER_ISSUES_REPAIR_AUDIT_2026-09-15.md). The above old status/candidate hash is reserved for retrospection and does not cover the latest conclusion. The 9th item of native DV and the 11th item of XeSS internal precise timing have not been completed; the 4th and 6th items of HDR, 8, 10, 12, 13 and 14 do not have all the problem equipment acceptance certificates.
