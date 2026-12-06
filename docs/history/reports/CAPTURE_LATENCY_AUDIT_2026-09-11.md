# Capture preview delay troubleshooting and repair

Date: 2026-09-11. Source code baseline `4e2bd73`. This round is triggered by user feedback that Veyra capture preview is slower than OBS/PotPlayer. It is determined that the defects have been fixed, and the construction and related software regression have passed; the same-source physical display delay of the three software has not been tested.

## Confirmed facts

1. This machine only discovers OBS processes, no Veyra is running.`logs/veyra-app.log` It has been covered by the previous round of software acceptance and cannot be used as the feedback log for this capture. The OBS capture device is not preempted.
2. Native OBS 32.1.2 logs `C:/Users/123/AppData/Roaming/obs-studio/logs/2026-09-10 21-56-37.txt` Device segment records USB3 Video, 1920x1080, 60fps, YUY2,`buffering: disabled`, `hardware decode: disabled`. This is the last configuration of this machine, which does not prove that the respondent used the same configuration. YUY2 does not require compressed video decoding, and it cannot be inferred from this hardware decode field that the CPU is decoding H.264.
3. Check the corresponding submission of OBS 32.1.2 `fb4d98bf88fae5fc85cb11fc57f7c5e309282194`: `plugins/win-dshow/win-dshow.cpp` of `SetupBuffering` call `obs_source_set_async_unbuffered`; `libobs/obs-source.c` The non-buffered frame-fetching branch discards old frames and returns the latest frames directly. Here we only study the behavior and do not copy the source code.
4. Veyra currently YUY2/NV12/RGB32 passed `ConnectDirect` Connect your own receiver and copy the callback to the mailbox with capacity 1; the receiver does not wait for display according to the reference clock. Three allocator buffers are memory pool requests and are not equal to a fixed backlog of three frames. This cannot be directly described as a 50ms delay.
5. Git tags `v0.0.1` point to `181a047`, capture is still mandatory `RGB32` and use DirectShow `RenderStream` Automatically connect to the converter; the YUY2 original format GPU conversion of the current source code is not in this tag. The release of user packages and local development versions must be judged separately, and local fixes cannot be claimed to have been delivered to downloading users. The identity of the actual download package needs to be confirmed by the respondent.

## Determine the defect: turning off FG still waits for frames according to the source clock

`EngineController.cpp` Only anchor once in the same epoch `PresentationScheduler`: 

```text
deadline = first callback host time + current PTS - first PTS + FG active delay
```

When FG is turned off, only the last item is set to 0, and the source PTS will still be used to wait. When the first frame callback occasionally becomes late, or there is a drift between the device PTS and the host clock, the subsequent real GPU-ready images will continue to be withheld. Interactive previews without frame generation do not require this smooth playback clock.

Deterministic recurrence input: the first frame arrives 12ms later than the stable relationship; the second frame returns to normal and is processed for 3ms. The old strategy still waits 9ms after the second frame is processed. This 9ms is scheduling arithmetic under construction conditions, not a real card measurement or an actual gap to OBS.

This fix: When physical capture and FG is turned off, it is presented as GPU-ready, and the wait is no longer increased by the source PTS. The NR/SR switch does not affect this strategy. Source PTS retained for history, counting, and audio synchronization; file playback, test file playback without device beats, and continuous timeline of FG retained. Log added `pacing=capture-ready/source-pts`. There is no removal of resource fences or changing the order of graph processing.

Old test coverage gaps:`LivePresentationTimingTests` The assertion "no-FG never waits" in "no-FG never waits" tests `livePairHoldMs`, this function is no longer called by the product source code. it passes does not represent the current `PresentationScheduler` There is no waiting. This new regression directly covers the scheduler used by the product, including recurrence of old behavior, no buffering, clock drift and switching back to FG.

## The part that still needs to be verified

| Location | Current behavior and risks | Next step |
| --- | --- | --- |
| display side | 3-buffer flip-discard, vsync=false, tearing is allowed when supported; frame-latency waitable object is not explicitly used. The Present return is not equal to the actual scan, nor can it be reversed from the 3-buffer to fix the 3-frame delay. | Use PresentMon/ETW to distinguish actual display mode, Present blocking and submission to scan; then determine whether to access the maximum queue 1 and display slot back pressure. You cannot just change the buffer number. |
| MJPEG and other compression modes | Still converted to RGB32 via DirectShow compatible chain, automatically selected decoding/conversion filters may have additional costs; the current callback timing starting point is after them | The next round records the actual filter/allocator and frame time, and fixes the same resolution/frame rate/format comparison; the local YUY2 results must not be used to represent all capture cards |
| Normal preview conversion | YUY2 first copies the mailbox, then copies the upload, converts the GPU to linear, then converts to RGBA8, and finally blit; without enhancement, NR/SR/flow is not run, but there is still a shared graph conversion cost | Measure each pass and CPU copy, and add a non-enhanced fusion output pass to the shared graph if necessary; retain color correctness and contrast, and do not copy new players |
| GPU scheduling | Two batches of in-flight, bounded but not equal to zero wait; the output is pushed by the CPU after the fence is completed; about 0.2 to 1ms polling fragment may increase the completion observation delay; upload reuse is protected by the fence, and returns directly when completed | Let’s first look at the same frame trajectories of readyWait, slotWait, Present and expired frames. We cannot say that all fence calls are blocked in every frame. |
| FG | DLSS uses an active timeline offset of one source period and waits for subsequent frames to calculate frame interpolation; XeSS is still going through this timeline, there is another schedule within the SDK, and there is a risk of repeated waiting to be tested. | Check the submission/scan timing of DLSS/XeSS separately; do not cancel the frame interpolation spacing at will in this round of non-FG repair. |
| Audio | After the capture video is presented, it only updates the shared PTS/host; the audio thread follows the video to adjust PCM and does not actively request audio such as video. | After repair, it is up to the user to check the audio/video synchronization; the 500ms audio capacity cannot be regarded as a fixed video delay |

The internal implementation of PotPlayer has not been obtained, and the external delay A/B of the three software has not been performed, so it is not claimed to have proved the internal reason why PotPlayer is the fastest. The graphics card occupancy rate cannot be directly converted into latency.

## Verification and handover

Completion threshold: Scheduling defects to be reproducible, targeted repairs, complete construction and related software regression, and recording of physical acceptance gaps. There will be no Release, no push, and no reintroduction of FRUC or AMD NR in this round.

Actual execution command (project root directory):

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Root 'C:\Users\123\Desktop\Veyra DLSS Video Player' -Preset x64-release
./scripts/acceptance/scheduler-short-test.ps1 -Name capture-latency-contract -Exe out/build/x64-release/veyra_repair_contract_tests.exe
./scripts/acceptance/scheduler-short-test.ps1 -Name capture-latency-timing -Exe out/build/x64-release/veyra_live_timing_tests.exe
./scripts/acceptance/scheduler-short-test.ps1 -Name capture-latency-live -Exe out/build/x64-release/veyra_live_presentation_tests.exe -TestArgs @('loop/local/fixed_clips/test_av_1080p.mp4','logs/capture-latency-live-20260911')
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/gates/delivery.ps1 -Root 'C:\Users\123\Desktop\Veyra DLSS Video Player'
```

| examine | Results and logs |
| --- | --- |
| Release complete build | exit0, `logs/capture-latency-build-20260911.log` |
| Contract and new defect recurrence | 81 items PASS, 0.063 seconds;`logs/scheduler-repair-20260910/capture-latency-contract.result.json`and stdout with the same name |
| capture timing old contract | 41 items PASS, 0.152 seconds; same directory`capture-latency-timing.result.json`, do not treat old assertions without calling the helper as product verification |
| Actual RTX engine replay | 28 items PASS, 4.802 seconds; same directory`capture-latency-live.result.json`;Includes NR, DLSS2X/4X, settings, pause-resume and queue boundaries |
| delivery | 23 items PASS, 42.907 seconds;`logs/delivery/1be4f528d272465585c96ada5b9b88e3/result.json` |
| Git/identity | `git diff --check`Passed; NR DLL specifies SHA matching, Authenticode Valid; no SDK/runtime enters Git |

RTX real execution log `logs/capture-latency-live-20260911/engine.log`: Feature18 Create `0x1`, non-empty handle, SEH0; DLSSG Create/Evaluate `0x1`,SEH0. Delivery covers NR/NVOF, native4K correctness and NVENC, and does not represent actual card performance. No test failed; several guesses during the exploration process that the file path did not exist, passed`rg --files`Locating the actual file, not as a test result.

new application `out/build/x64-release/veyra.exe` SHA256: `CDCB2303402438FC208E00B6F9F88708B16249FEB32410FE6E5D484FBBB15747`. Modify file:`PresentationScheduler.h`, `EngineController.cpp`, `RepairContractTests.cpp`, this report,`WORKLOG.md`, README current progress entry. No release packages are produced or updated.

Verification boundary: The new real-time strategy returns deterministically through the scheduler; the actual engine test uses beat-controlled file playback, retaining its source PTS schedule, so it does not pretend that the physical capture real-time branch has been passed. Entity capture, OBS/PotPlayer origin A/B, actual scanning and audio/video listening acceptance are not performed. Just because the test material is in the history directory does not mean running old loops.

The next actual acceptance: Confirm the feedback version, NR/SR/FG are all turned off, the same capture format, compare Veyra, OBS non-buffering, and PotPlayer with screen timer/high-speed recording. Record software callback to Present return and externally visible delay respectively, and do not replace each other. Only then open NR/SR/FG item by item with the same input.

Reference source code:

- https://github.com/obsproject/obs-studio/blob/fb4d98bf88fae5fc85cb11fc57f7c5e309282194/plugins/win-dshow/win-dshow.cpp
- https://github.com/obsproject/obs-studio/blob/fb4d98bf88fae5fc85cb11fc57f7c5e309282194/libobs/obs-source.c
