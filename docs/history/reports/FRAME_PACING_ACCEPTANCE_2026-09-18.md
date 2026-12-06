# Frame synchronization can be turned off: native acceptance and delay reporting

Date: 2026-09-18. Native implementation, construction, and short software testing are completed; complete hardware acceptance and Reflex+FG native integration are not yet complete. Long-term frame rate fluctuations that have not proven to be consistent with user feedback have been cured.

## Delivery and entry

- Start of construction archive:`6e69eeb`, tag `checkpoint/pre-frame-pacing-20260918`, including previous HDR, FSR4 rollback and beta changes.
- Isolate branch:`codex/frame-pacing-20260918`;Source code `E:/项目/Veyra/worktrees/frame-pacing-20260918`. 
- Native program:`E:/项目/Veyra/build/frame-pacing-20260918/veyra.exe`, still marked `1.4.2beta`, is a development build, relies on the local runtime directory, and is not a new portable package.
- Pro Mode → **Sports** → Scroll down to **Frame Sync**. It is turned off by default; after it is turned off, the mode and display synchronization preferences are remembered and will still be turned off next time it is started.
- Main, push, publish, repackage are not merged. The existing 1.4.2beta ZIP does not contain this round of changes.

| choose | actual behavior |
| --- | --- |
| closure | No new capacity waiting, even rhythm or Reflex period calls are called, and the baseline queue upper limit is restored; normal audio/video synchronization and frame generation dependencies still exist |
| low queuing | When there is no frame generation, the advance enhancement queue is reduced to one batch, and the maximum queue of the swap chain is set to 1; FG reserves two batches of resource windows. |
| Uniform presentation · Front-end synchronization | Based on low queuing, the minimum interval is arranged according to the media time before Present; limited catch-up is possible, and expired frames are skipped and counted. |
| NVIDIA Reflex · Experiment | Native NVAPI Sleep/markers when there is no frame generation; when FG is turned on, the status clearly prompts to use low queuing, retaining 2X/4X/6X |

Display sync independent selectable "Allow tearing/vertical sync/auto". Automatically currently uses VSync, status notes VRR unknown, and does not detect or modify G-SYNC settings. The XeSS/FSR external exchange chain maintains provider scheduling, and the new options are clearly shown to be temporarily ineffective; the measured XeSS 2X is normal, and the FSR UI has not been restored.

"Completely closed" refers to closing the current round of new strategies. There are logs and UI prompts for the return status after waiting and shutdown failure; GPU resource security, media clock, frame generation dependency or system/external speed limit cannot be turned off. The existing "low latency mode" of the NR/SR sequence is independent of this.

## Environment and measurement caliber

RTX 5070, driver 616.56, 2560×1440, 100Hz, SDR. The main control material is a 17.124 second MKV of real 1920×1080, 24fps, E-AC3 audio track, path `E:/项目/Veyra/tests/1.4.2beta/visible-scene.mkv`. Most steady-state controls are sampled for 10 seconds, with statistics log exclusion starting at 2 seconds; frame rate variants and combined effects are 6 second short tests. Not long term stability proven, actual audio/video excursions were not measured.

`ready→return` Is the software residence time from when the CPU first observes enhanced frame readiness to when Present returns**, including media timing and queue waits. It's not GPU execution time, nor HDMI input, mouse input, or screen glow latency. Files can be decoded ahead of time, and reducing this metric does not mean the movie is on screen ahead of time by the same amount of time.

PresentMon 2.5.1 actually tries to start ETW, and fails:`failed to start trace session: access denied`, requires administrators or Performance Log Users. System groups/permissions are not modified; the evidence is in `tests/frame-pacing-20260918/low-initial/presentmon.stderr`. **Actual display events, scanning rhythm and screen end-to-end latency are not measured**, and the FPS submitted by the software does not represent the physical refresh rate of the screen.

## No frame generation: Actual measurement of each option software

The unit is ms; P50 is the median and P95 is the 95th percentile. All steady-state tests below are submitted at 24.00 fps, with passive preview frame skipping.

| Mode/display sync | ready→return P50 / P95 | Commit interval P95 | Evidence directory name |
| --- | ---: | ---: | --- |
| closure | 81.548 / 82.543 | 42.371 | off-final |
| Close, old non-waitable swap chain comparison | 81.602 / 82.618 | 42.470 | off-legacy |
| Low queuing/allowing tearing | 40.871 / 41.430 | 42.303 | low-final |
| Low queuing/VSync | 40.901 / 41.427 | 42.273 | low-vsync |
| Low queuing / automatic | 40.952 / 41.454 | 42.335 | low-auto |
| Renders evenly/allows tearing | 40.937 / 41.542 | 42.363 | even-final2 |
| Uniform rendering/VSync | 40.838 / 41.464 | 42.297 | even-vsync |
| Uniform rendering / automatic | 40.855 / 41.537 | 42.368 | even-auto-final |
| Reflex / allow tearing | 40.886 / 41.446 | 42.346 | reflex-final |
| Reflex / VSync | 40.842 / 41.447 | 42.345 | reflex-vsync |
| Reflex / automatic | 40.871 / 41.450 | 42.322 | reflex-auto |

Explanation: Two batches of enhancements are made in advance when it is turned off, and one batch is added when it is turned on, which reduces the advance dwell of one 24fps source frame. Close readings for old swap chain paths from the same build; not a performance comparison of two complete sets of historical binaries. Reflex showed no additional benefit over low queuing, nor did uniform mode prove to significantly improve the submission jitter of normal footage.

Reflex real log:`enable status=0 intervalUs=0 boost=0`; `disable status=0 successfulSleeps=252 successfulMarkers=1509`. No per-subframe error calls to source frame Sleep; no frame generation flags around enhancement submission and rendering, not interpreted as game input or emulation latency.

## DLSS frame generation and refresh rate

| mode, 24fps input | submit fps | ready→return P50 / P95 ms | Interval P95 / P99 ms | Evidence directory name |
| --- | ---: | ---: | ---: | --- |
| Close, 6X | 144.00 | 58.908 / 80.401 | 7.423 / 7.573 | off6 |
| Low queue, 6X | 144.01 | 58.679 / 80.201 | 7.356 / 7.471 | low6 |
| Uniform presentation, 6X | 144.00 | 60.689 / 80.205 | 7.348 / 7.494 | even6-final |
| Reflex option, actual low queuing, 6X | 144.00 | 58.498 / 80.213 | 7.356 / 7.458 | reflex6-final |
| Uniform presentation, 2X | 48.00 | 77.549 / 81.394 | 21.389 / 21.502 | even2 |
| Uniform presentation, 4X | 96.00 | 59.051 / 80.522 | 10.861 / 11.011 | even4 |
| Uniform rendering, 6X + VSync | 100.00 | 53.971 / 77.182 | 11.558 / 11.965 | even6-vsync |

Tearing is allowed except for the last row. The necessary pre- and post-frame dependencies and bounded two-batch resource window preservation of 6X cannot be deduced from low GPU usage to no wait. The differences between several modes are small, and it is not claimed that 6X significantly reduces latency.

100Hz VSync maintains 6X generation settings and doubles the media speed. The actual submission is about 100fps. The latest timing log cumulative record is **445 expired generation frames** and the source preview skips 0 frames. This is a preview selection when there is a refresh rate mismatch and is not disguised as a 144Hz actual display. Ordinary even4/even6-final/effects6 logs each have 1 expired generated frame, which cannot be called absolutely zero dropped frames. The above expiration count is the cumulative value of the latest cycle log, not the precise count within the warm-up statistics window.

Rational number/other frame rate short test: 23.976×6 → 143.85 submitted fps, 25×2 → 50.00, 30×4 → 120.00, 60×2 → 120.00, media rate about 1. See rate23976/rate25/rate30/rate60 respectively; it does not prove that the drift for several hours has been accepted.

NR + DLSS SR (1080p→1440p) +6X+ Uniform rendering: 143.98 submitted fps, media rate 1.001, NR/SR/FG true enabled.`effects6/engine.log` Medium Feature18, DLSS SR, DLSSG Create all `result=0x1 seh=0`, SR/FG Evaluate is also successful, DLSSG `generatedCount=5`. This combination is a running regression, not image quality or HDR acceptance.

## Functional regression and discovered defects

- Setup and single testing: 18 persistence combinations, v1–5 migration turned off by default, corrupted file protection, cadence reset;`preferences-final-result.txt` PASS. 
- Actual UI: three real starts, opening saving, closing saving, restarting recovery, 1280×900/800×600, help expansion and scrolling,`ui-verified/result.json` PASS. I have visually checked the screenshots of the large/small window of this directory. The screen is not black and the new status text wraps normally; the small window control needs to be scrolled to view. An occluded screenshot is skipped and does not count as visual evidence.
- Life cycle: None FG and 6X respectively complete shutdown during pause, pause seek, resume, three-mode field switching, resize, continue playing after closing and stop, see lifecycle/lifecycle6.
- Overload: Injects 80ms CPU processing per frame, no FG/6X reports frame skipping and maintains media rate; shutdown takes effect within 1 second, recovers after removing injection. No FG rate 0.970, skipping 33 frames; 6X rate about 0.922, skipping 32 frames. See overload-final/overload6. Don't take the entire segment, including overload and switching, as steady-state performance data.
- No audio track return: chain-playback maintains wall clock playback speed, pauses/seeks/restores to normal.
- NVENC regression: chain-export canceled at source frame 1/3/5, retained `.partial`;Then export 12 source frames/12 encoded frames normally, CreateInstance `status=0`. No modifications to the export strategy or adding back the end of frame-by-frame scanning.
- XeSS 2X: Real provider is generated, new option valid status is closed, provider continues to schedule, see xess2. The application's 24fps Present count is not treated as the provider's final display frame rate.
- capture scheduling branch simulation: replay-off6-fixed/replay-low-fixed/replay-even6-fixed passed. Low queue no FG queue cap reduced from actual 2 to 1; this is not a physical capture latency test.

The failure and correction of this round retain the original evidence:

1. Initially setting the minimum interval to a full output cycle, system wake-up errors accumulated and 6X dropped from 144 to 136.67fps (even6-fixed). Changed to a limited catch-up recovery of 144 with the media absolute clock plus 90% of the minimum interval; instead of modifying the FPS count.
2. The control status ID 1240 falls within the range of the existing color control and is changed to an independent ID 1150 to complete the UI acceptance.
3. capture branch `fileAwaitingVideo` It will not be cleared by the first frame path of the file, causing the low queuing upper limit to not take effect; change to explicit capture condition.
4. File playback simulation lacks the hardware to reach the cadence, but resets the real-time anchor point every batch. It also ran to about 1.895 times speed when turned off (replay-off6); only simulation playback was switched to continuous PTS, and the paired anchor points of the real hardware and remote streaming were retained, and the retest was normal.
5. PrintWindow screenshots have GPU black areas/residues, and are changed to screenshots after verifying the occlusion status of this application; the accidentally captured occlusion images have been deleted. Automatic assertions and visual screenshot evidence are recorded separately.

## Build, Reproduce and Document

The following commands have been executed in the isolated source code directory; the time limit for each item does not exceed 240 seconds.`B=E:/项目/Veyra/build/frame-pacing-20260918`, `T=E:/项目/Veyra/tests/frame-pacing-20260918`, `M=E:/项目/Veyra/tests/1.4.2beta/visible-scene.mkv` is the following abbreviation, which is replaced by the full path when running.

```powershell
./scripts/build-isolated.ps1 -Root. -BuildDirectory E:/项目/Veyra/build/frame-pacing-20260918 -DependencyCache E:/项目/Veyra/build/fsr41-nvidia-20260918/CMakeCache.txt -TempDirectory E:/项目/Veyra/tmp/frame-pacing-20260918 -DisplayVersion 1.4.2beta -Targets veyra,veyra_presentation_pacing_tests,veyra_scheduling_chain_tests
./scripts/test-frame-pacing.ps1 -Name even-final2 -Mode 1 -Seconds 10
./scripts/test-frame-pacing.ps1 -Name reflex6-final -Mode 2 -Multiplier 6 -Seconds 10
./scripts/test-frame-pacing.ps1 -Name effects6 -Mode 1 -Multiplier 6 -Seconds 6 -Scenario effects
./scripts/test-frame-pacing.ps1 -Name replay-even6-fixed -Mode 1 -Multiplier 6 -Seconds 6 -Scenario replay
./scripts/test-frame-pacing.ps1 -Name overload-final -Mode 1 -Seconds 3 -Scenario overload
python scripts/acceptance/analyze-frame-pacing.py E:/项目/Veyra/tests/frame-pacing-20260918
```

The remaining controls used the same runner `-Mode -1/0/1/2`, `-Sync 0/1/2`, `-Multiplier 1/2/4/6`, `-Scenario legacy/lifecycle/xess` Parameters corresponding to the directory; used for frame rate variants `-Media T/media/rate-*.mkv`. Actual UI command:`python scripts/acceptance/ui-frame-pacing.py B T/ui-verified M`. Single test:`B/veyra_ui_contract_tests.exe T/preferences-final`;Rerun must use a new directory, damaged configuration use cases will intentionally leave damaged files. Existing schedule regression:`B/veyra_scheduling_chain_tests.exe T/media/silent24.mkv T/chain-playback playback` and `T/chain-export export`. All passed.

Final product build log `E:/项目/Veyra/logs/frame-pacing-20260918/build-closeout.log`, add combined test target recompilation log `build-effects-test.log`, both exit 0. The original results are in each directory under T `result.txt`, `engine.log`, `snapshots.csv`; `summary.csv/json` For the purpose of analyzing script output and retaining intermediate scenarios and scenario tests, only valid steady-state controls that are explicitly listed are referenced in this report. Failed tests do not enter rollups; feature PASS does not automatically demonstrate performance gains.

Scope of modification: PresentationSettings/ReflexSession is added; EngineController/VideoPresenter/PresentSink access owns threads, capacity and life cycle; SettingsWindow/AppShell/UiPreferenceStore access settings and v6 persistence; CMake, unit/integration testing, three acceptance scripts and documents. The source of NVAPI minimum ABI is fixed to NVIDIA/nvapi `87dca625e83fd89a983e19b904e5f3a580da90d2`, MIT sources and changes are recorded in THIRD_PARTY_NOTICES; Streamline is not introduced.

All new builds, tests, downloads and logs are placed under AGENTS `E:/项目/Veyra/`. Source code Git does not come with DLLs, SDKs, models, media, screenshots or native preferences; no portable middleware/decompressed copy is generated in this round, tmp is empty, and build and necessary acceptance evidence are retained.

## Unfinished acceptance and next steps

No RTX30/40 real card, real capture device, PS5, VRR/G-SYNC, 60/120/144Hz multi-monitor switching, HDR/fullscreen/OBS combination, device-lost and driver failure fault injection, long playback or photon latency testing performed. Without the original user's frame-by-frame recording, we cannot declare that the root cause of the long-term jitter has been resolved. The out-of-band flag and actual gain of native Reflex+FG are not yet complete and cannot be replaced by a pass in fallback mode.

The only next task is for the feedback provider to conduct a close/low queuing/even presentation comparison of the same material, the same NR/SR, and the same magnification on the 30/40 machine, and obtain system display events and audio/video evidence; confirm the actual improvement and delay cost before deciding to merge and release.
