# Veyra dual-mode native interface delivery record

Date: 2026-09-08. User authorization first creates a local Git archive, completes the approved UI0–UI9 scheme, and shuts down the computer after completion. Baseline archive:`ddc515d`. This time, no user-rejected design skills are used, no proprietary runtime modifications are made, no capture video streams are used, and no projects are published or uploaded.

Status: UI0–UI9 limited local software construction and short testing completed, user visual/actual card acceptance is pending. The protected old delivery gate still failed to assert due to frame 23, the file was not changed or PASS was impersonated. The old Phase 0–7 fields retain their historical meaning, and no UI revision is required to announce the completion of the public launch.

## 1. Actual interface and interaction

- Default daily mode: dark blue gradient background, single cinema screen, orange thin progress bar, centered circular play button and vector volume/subtitle/full screen icons. Provides video, capture configuration, recent files, total enhancement and preset selection.
- Professional mode: black shell, narrow icon bar, rounded corner video and parameter cards, bottom playback/size information card, independent NR stage time-consuming meter. Enhancement, frame generation, presets, and export are concentrated on the right.
- Mode switching maintains the same video HWND and source session without reopening the media or loading another set of enhanced presets. The professional comparison status is remembered separately; return to daily to restore normal enhanced display.
- The parameter bar can be expanded in the 800×600 window, and the preview will be narrowed when expanded. The parameters and the screen each have independent areas. Right column scrollable, expected/applied version and error areas fixed. Window controls use native edit/selection semantics and uniform dark drawing.
- Full screen supports F11, Alt+Enter, video double-click, button and Esc recovery. Keep input with V and spaces in the edit box; professional V will not occupy the input box.
- The master switch truly bypasses NR/SR/frame generation, and uses configuration snapshots during recovery; failure restores the UI based on the source session and the exact rejected transaction, and does not misjudge any new version number as a failure.
- The independent subtitle layer is displayed in the desktop synthesis stage after FG, and the two lines of Chinese and English transparent subtitles have been verified in the actual window. In-app volume is effected via real PCM gain ramps.

This reproduction refers to the color matching, spatial relationship, card form, control strips and icon language of the reference image. It is an actual player interface; no reference pictures are pasted into the program to pretend to be implemented, nor are the drone instruments, film and television materials, and every pixel claimed to be the same as the reference pictures.

## 2. Completed engineering functions

| area | Realization and boundaries |
|---|---|
| UI organization | `main.cpp`Only the entrance is retained, and the shell, layout, theme, capture configuration, subtitles, and preferences are independent; continue to use the Win32/D3D12 shared engine |
| parameter | 7 models and 5 variation parameters, strict range/integer verification, 120ms slider debounce, complete application and rollback; hide/page change to cancel unsent submissions |
| Preference | UI preference for independent versioned files; confirmed successful enhanced snapshot save; bad files retained; normal restart always in daily mode |
| capture configuration | The device and format query is performed in an independent COM task, and the connection needs to be explicitly selected; this time only the configuration/enumeration is looked at, and capture has not been started. |
| volume | The file WASAPI floating point PCM has a gain gradient of about 5ms; capture uses its own DirectShow graphic volume capability and does not modify the total system volume. |
| Background export | Same as EXE interfaceless worker, anonymous mapping freezes complete settings, restricted inheritance handle list, Job Object is closed and cleaned up with the parent process; continue to call the shared VideoExportJob |
| export control | Pause/Resume, Cancel, View Priority, Encapsulation/Verification Status; Source Frame/Generate/Hold/Encoded Real Count and Job ID/Freeze Version; Cancel Hold Partial |
| schedule | Use the source PTS minus the video starting PTS; the encoding stage is up to 99%, the IPC is up to 99.9%, and 100% will be given after confirming that the child process exits successfully. |
| diagnosis | Display actual GPU/CPU/frame identity and failure information in the professional area; desensitize preview first and then copy, no automatic upload |

View Priority only allows time between complete exports of source frames, without losing source frames or implicitly degrading export quality. The two jobs still share the physical GPU, and there is no guarantee that any 4K/4X combination will be real-time at the same time. The NR meter shows single-stage GPU measurements, not overall image time or latency.

## 3. Files and Build

Major changes:

- `apps/veyra/main.cpp`, `apps/veyra/ui/*`, `SettingsWindow.*`, `TelemetryWindow.*`, `veyra.manifest`. 
- `include/veyra/engine/*`and`src/engine/*`EngineController, ExportJobManager, VideoExportJob in.
- `FFmpegVideoDecoder.*`, `MediaFileSource.cpp`, `EnhanceGraph.cpp`: Capped file decoding parallelism and upload copy optimization.
- `include/veyra/sink/AudioGain.h`, `WasapiAudioSink.*`, `CaptureCardSource.*`. 
- `CMakeLists.txt`, `tests/unit/UiContractTests.cpp`, `tests/integration/MediaFileSourceTests.cpp`, `scripts/acceptance/ui-dual-mode.ps1`and`ui-4k-regression.ps1`. 
- This report, usage guide, delivery status, WORKLOG and loop recovery records.

Build command:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Root . -Preset x64-release
```

Final application build log:`logs/ui-dual-mode/build-upload-direct.log`,exit0; then only add decoding integration check,`build-threaded-test.log`Build exit0, about 2.48 seconds, no changes to the application binary. EXE SHA256:`2DE33230CD3A6556BC8E1399DD93BB8959B8EF37B2BACEF23D1486590AA4D3C6`. The entry is still the project root directory`Veyra.cmd`, is not an installation package and the project path should not be moved.

Transparent child windows require a modern Windows compatibility statement; the manifest has been added, and the PARGB canvas is drawn directly, and the UpdateLayeredWindow results are recorded. Technical basis: [Microsoft Window Features](https://learn.microsoft.com/en-us/windows/win32/winmsg/window-features), [Application compatibility manifest](https://learn.microsoft.com/en-us/windows/win32/w8cookbook/application--executable--manifest). 

## 4. Actual measurements and evidence

Each test call lasts up to 300 seconds, and the build is timed separately; the historical accumulation is retained and is not used as the remaining quota for subsequent calls. All videos come from project composites or test audio and video generated by it; no user capture content is used.

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/acceptance/ui-dual-mode.ps1 -Root . -MaxRuntimeSeconds 300 -Case all
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/acceptance/repair-v2.ps1 -Root . -MaxRuntimeSeconds 300 -Case all
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/gates/delivery.ps1 -Root .
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/acceptance/ui-4k-regression.ps1 -Root . -MaxRuntimeSeconds 300
```

| call | real results |
|---|---|
| UI complete set `de337338b71e43618c4beaa488d54afb` | PASS, 15 sub-check exit0, 109.583 seconds; EXE is 2DE332 listed above... |
| Repair v2 `joint-91436d0b0f4145c2b6fe6794ff146c68` | All 18 items exit0; the total child process timing is 70.712 seconds (not the entire script wall clock); the entire call is limited to 300 seconds |
| protected delivery `39c5c9d100234c92beaf7eb5d5cab1c0` | **FAIL**, 34.736 seconds; 14 check passed first, old 23 frame assertion failed, subsequent HEVC/cancel was not executed on this gate |
| Current 4K contract supplementary testing `4k-f764b1a5ef894f46b050cbbf728103ec` | PASS, 23 checks, 14.178 seconds; both codec native 4K CFR, AAC, actual decoding, cancellation, and EOF/seek of 4K B-frame multi-thread input all passed; does not replace the protected gate |

Mode switching 40 times (20 round-trips): P95 **4.200ms**, maximum 13.591ms; interval 446 submissions, only epoch1, maximum submission interval 20.3844ms, no Feature creation/reset/source open. GDI13→13, handles718→718, private bytes does not increase during playback switching. 40 switches during pause to maintain PTS and source frame count. CPU command time and host submission interval are not physical display delays.

Background export: freeze revision3/intensity1, and successfully apply 0.65 in the frontend. The actual worker still uses the frozen value; the frontend accumulates 540 frames, and exports source120/generated0/hold0/encoded120. When the export is paused, the foreground position is 0.333→2.967 seconds and session1 remains unchanged. ffmpeg full stream decoding and ffprobe confirm H264/AAC. There are already active workers and source frames in the cancellation/parent process exit, no orphan PID or pseudo-success file is left, and the partial is retained.

Current RTX/NVIDIA runtime actual execution:`player.stdout.log`RecordFeature18 Create `0x1 / Success / handle=non-null / seh=0`, DLSSG Create `3840×2160`Same success; finally NR248, NVOF247, valid generated247, FG Evaluate returns`0x1`. 4K input/basemap/optical flow/FG/output remains at 3840×2160, internal NR1920×1080, source processing is 59.55fps, absolutely 1.77ms behind P95. 1080 diagnoses 60 times NR, 59 times NVOF, 2294 non-zero motion, D3D diagnosis 0 errors, normal path readback 0; native4K 12 times NR only proves that the clip runs correctly, but does not prove 4K NR real-time or high-quality motion (the 4K sample nonZeroMotionCount is 0). The diagnostic output PNG is actually not black when viewed.

The historical Repair timing ledger has accumulated 487.669 seconds. Failures and previous runs are retained; it is not cleared to bypass restrictions. This accumulation is not the upper limit for a single test in this round.

The 4K input check uses 24 real B-frame H264/HEVC composite materials: the first pass of reading and the seek0 re-reading after EOS, a total of two passes; the Adler32 and PTS of the effective YUV pixels of each frame match the 1-thread baseline. The script clearly asserts that there are actual 4 thread logs and 9 checks with zero failures. It also asserts that all sizes of exported images are native 4K, source/generated/hold/output sub-counts, and AAC encoding to avoid relying solely on process exit0 for release.

The UI kit covers the default state/384 combination of pure layout data and four DPI ratios, true PCM gain, preference and bad file protection; 40 mode switches each for play and pause; true enhanced shutdown/resume and UI recovery after fault injection; volume; export while watching/pause/continue/freeze settings; cancellation and active worker exit cleanup. Pure data DPI inspection does not equal multi-screen physical scaling acceptance.

A successful export will simultaneously check the saved complete frozen snapshot and the revision/intensity in the real worker log, and check the ffmpeg decoding and ffprobe audio and video streams. Cancellation and parent process shutdown checks for clear active flags, no orphan PIDs, no successful files, and partial reservations.

## 5. Screenshot of the actual window

Table of contents:`logs/ui-dual-mode/visual-candidate/`. 

| document | actual observation |
|---|---|
| `daily-current.jpg` | Current 2DE332... EXE’s everyday cinematic interface and transparent bilingual subtitles |
| `professional-current.jpg` | The current black four-zone workbench of 2DE332... EXE; retain the screen and recently processed samples after the end |
| `export.png` | Professional export page, output selection and mission control |
| `diagnostics.png` | Indicators/desensitization areas are covered correctly, and there is no penetration of underlying player controls. |
| `capture-setup.png` | Actual capture configuration window; no format selected, no device connected |
| `empty.png` | The blank home page prompt is visible, and the gray placeholder overlay has been removed. |
| `fullscreen.png` | Actual 2560×1440 window screen; Esc restores the original window |
| `small.png` / `small-drawer.png` | 800×600 window and fixed parameter bar layout |
| `keyboard.png` | Actual V/space input in the edit box does not trigger playback or comparison |

The remaining status screenshots are from earlier visual candidates in this round and are used to record the same main visual; the final EXE's daily/professional review also has the above-mentioned clear documents.`subtitles.png`and`professional-final.png`It is a subtitle check of the previous candidate DBAD5B..., not the current binary screenshot. Screenshots are not synthesized or beautified. early failure`small-drawer-before-fix.png`This is a defect record only, not a delivery screenshot.

## 6. Problems exposed and corrected in this round

1. The initial arrangement of common Win32 controls does not meet user references. Reimplemented overall shell, cinema control strip, vector icons, rounded corner cards, native control themes and gauges.
2. Delayed layout repeatedly registers the same HWND, resulting in missing buttons; correct the layout list.
3. GDI+ relies on the order of header files, causing a compilation failure; supplement the COM header files. One link failed because my visual test EXE was still running, waiting for the test to exit before building again.
4. The UI still displays the new status after the enhancement switch fails; the transaction ownership and exact rejection version are added, and the race condition of legal subsequent parameter adjustment/source change is corrected.
5. The 120ms timer for hidden pages may still be submitted; the timer is canceled for hiding/page changing. The idle stop state, active export exit prompt, and export final state copy are all corrected.
6. The diagnostic panel is covered by video/controls; corrected same-level cropping and z-ordering. The blank home page prompt is also restored above the video.
7. The mode takes about 23ms for P95, exceeding the 16ms target. The segmented timing is positioned at EndDeferWindowPos to trigger the repeated layout of the hidden panel; the hidden page is changed to retain its size, and batch invalidation is handled by the drawing message. Fixed single measured P95 3.754ms, maximum 14.208ms; maximum interval of 446 submissions 20.1665ms, epoch unchanged, no Create/reset/source open.
8. The 800×600 parameter drawer overlaps with the video/instrument; it is changed to an independent column, and the three groups of text sizes adapt to the column width, and there is no overlap in the real window review.
9. The first actual window check of subtitles is not visible; the compatibility manifest, explicit PARGB drawing and closed subtitle geometry initialization are fixed. final log`subtitle-run.log`The record is successfully 1112×108, and the screenshot shows transparent double lines of text.
10. Non-zero starting PTS may show 100% in advance; calculated relative to video time and limiting successful progress.
11. The initial test of real-time file of true 4K basemap/optical flow/FG/output is 45.95fps, which is about 895ms behind P95. The historical optical flow/FG/output of the log is actually 1080 and cannot be compared directly; the 4K resolution fix is already present in this round of baseline ddc515d. This time, only up to 4 threads are used for high-resolution file decoding, 8-bit YUV conversion is directly written into the fence-protected upload slot, and the capped FG ready polling interval is shortened. The final source fps was 59.55, 1.77ms behind the P95; maintaining 4K output and 1080 internal NR, not the native 4K NR real-time commitment.
12. The protected delivery script then asserts a stop at the old frame 23. This round of baseline has used 12 source + 11 generated + 1 tail hold = 24 frames, 120fps/0.2 seconds to maintain the original duration. The gate remains FAIL, and the file hash has not been changed; the current CFR contract is retested separately, and the two codec real decoding/audio track/cancellation passes. The old Phase gate cannot be announced as passed through the retest.

Failure logs were not deleted, and the threshold was not relaxed to allow failures to pass.

## 7. Independent review and untested range

Independent new context read-only Reviewer `review_dual_mode`Final conclusion: **The software implementation and short test range limited to UI0–UI9 passed review, and no code blocks that have not been closed were found. ** The code, actual window screenshots, UI15 items/Repair18 items/4K23 items of evidence of the same EXE have been verified, and the previous leak prevention assertion has been turned off. Reviewer did not write files or start test/GPU/capture; it is not an independent rerun proof. For the complete archive, see [Independent Review Records](REVIEW_UI_DUAL_MODE_2026-09-08.md). 

The seven protected files are consistent with the R0 baseline hash, the root directory/temporary NR and addon identities are consistent, the test video deleted by the user still does not exist, and the runtime/SDK/log and image are still ignored by Git. index:`logs/ui-dual-mode/evidence-index.json`; Protection check:`logs/ui-dual-mode/protected-final.json`. 

The current Phase is still a local candidate for historical Phase 7, and UI0–UI9 record the status separately. The existing NVOF+confidence route, DLSSNR experimental identity, and NR real-time file boundaries remain unchanged; unimplemented capabilities such as depth provider and native game input will not be marked as completed due to UI updates.

Not yet accepted: This version has real-card video/sound/disconnection recovery, multi-screen physical DPI traversal, actual scanning/photon delay, long-term stability, and real-time performance of all 4K SR+4X combinations. If the capture device driver is stuck in query for a long time, the compatibility of the underlying driver still needs to be judged by the actual card. This time, no device or only enumeration will be counted as capture end-to-end pass.

The next unique user acceptance task: use`Veyra.cmd`Launch the new interface and verify daily/professional switching, sound and motion latency on the actual capture card. Proprietary runtime distribution rights are still unresolved, only native R&D is delivered.
