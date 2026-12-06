# capture delay fix - 2026-09-07

Status: The official source code and the native EXE have been updated, and the real card throughput short test and software joint regression have passed; the independent review has not yet been completed, and the controller somatosensory/audio/video synchronization/actual display frame interval is still confirmed by the user. Not a public release or new stage checkpoint.

## Root cause and repair

The old implementation runs capture first and then initializes NGX; the callback retains only RGB32 `IMediaSample`, occupying the producer's single buffer and backlog old frames. The player takes the first old frame to rebuild the timestamp clock, and then actively waits for subsequent new frames. Diagnostic isolation to no GPU/no DLSS is still reproducible: 29 frames/4 seconds, one wait 940.79ms; only removing the second layer of wait, 185 frames/4 seconds. The complete original record is at `logs/capture-diag-20260907/FINDINGS.md`, where the speculation of "regressing to YUY2/10" has been falsified by the actual negotiation log.

Implementation content:

- `src/source/CaptureCardSource.cpp` / Corresponding header file: configure/start separation, Run after the image and display are ready; the callback is copied to its own two AVFrames (one held by the reader, one with a capacity of 1 frame to be fetched), and the driver sample is immediately returned. When the consumer is slow, the frames to be fetched are overwritten without being backlogged; dropped frames and timestamp breakpoints trigger a history reset. Records the actual upstream subtype, true callback cadence and frame age.
- `src/engine/EngineController.cpp` / Corresponding header file / `LivePresentationTiming.h`: capture no longer waits for absolute source PTS. Without FG, the latest frame is submitted immediately; the generated frame of FG is submitted first, and the real frame waits for up to half the input interval (hard upper limit 33.33ms) for each pair of current host-time anchor points. File playback still uses the original audio master clock and PTS scheduling. Skip NGX creation when all enhancements are turned off.
- `src/engine/VideoPresenter.cpp`, `src/gfx/CommandSlotRing.cpp`, `src/pipeline/EnhanceGraph.cpp` / Corresponding header file: The command-slot cursor is shared between the image and the display, and the display slot is no longer fixed and multiplexed; the window resize is limited and the actual buffer extent is checked. Minimize no longer rebuilds the 1×1 swapchain repeatedly.
- `apps/veyra/main.cpp`: Capture status shows internal program latency returned by input/processing FPS, dropped frames, and callback→Present; no longer shows spurious near-zero capture lateness. The smoke test does not change the user Recent.
- `src/base/Log.cpp`: Allows reading of the running log, but excludes other writers.
- `tests/unit/LivePresentationTimingTests.cpp`, `tests/integration/CaptureSourceTests.cpp`, `CMakeLists.txt`: Pure time strategy regression, and validation of delayed start, consumer pauses, memory ownership, latest-frame/drop/reset on real devices.
- `scripts/gates/delivery.ps1`:Increase `-VisiblePlayer`, this round of player return is executed in the visible window; the successful submission of the hidden window is not regarded as visible display proof.

No changes to drivers, OBS, remote software, user settings or proprietary binaries. Deleted by user `validation/fixed_clips/test_h264_1080p.mp4` reserve. The real card test does not save the capture screen; the image/export regression uses the project's synthetic test media.

## Actual commands and results

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Root . -Preset x64-release
out/build/x64-release/veyra_live_timing_tests.exe
out/build/x64-release/veyra_capture_tests.exe capture:0:0:2
out/build/x64-release/veyra.exe capture:0:0:2 --no-nr --smoke-seconds 6
out/build/x64-release/veyra.exe capture:0:0:2 --smoke-seconds 6
out/build/x64-release/veyra.exe capture:0:0:2 --fg --smoke-seconds 6
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/gates/delivery.ps1 -Root . -VisiblePlayer
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/loop-gate.ps1 -Gate preflight
```

The capture test uses the same real card USB2 Video, MJPEG 1920×1080/50, and original audio index 2. The original setting of NR/SR/FG is 1/0/0, so the second/third application test is NR and NR+FG respectively. When reproducing the configuration of other users, they must check the actual switches and Evaluate counts in the log, not just the exit code.

| First round of real card short test | Actual Source Processing FPS | source frame/generated frame | capture dropped frames | callback→Present returns p95 |
|---|---:|---:|---:|---:|
| Enhance all levels | 49.82 | 276 / 0 | 0 | 3.672ms |
| NR | 49.83 | 181 / 0 | 0 | 4.770ms |
| NR + FG | 49.53 | 201 / 200 | 0 | 16.277ms |

These are the effective capture phases in each 6 second application window, NR mode has about 1–2 seconds to initialize, not counting the total 6 seconds to fake running FPS. Original log:`logs/capture-fix-20260907/{off,nr,nr-fg}.log`. NR181/NVOF180 and NR201/NVOF200 are executed on the actual RTX/runtime, not stubs or pure counters.

Final EXE SHA256:`4A9BA4B321DEEC17C5E3562AF03EF75A316856200A8708FA8E692475A05B59C9`. 

Final EXE real card re-test:`final-nr-fg.log`, exit0, 49.40 processed / 50.13 callback fps, 195 source frames / 193 generated frames, 0 capture dropped frames, NR195/NVOF193, callback→Present returns p95 16.395ms; the generated frames skipped by history reset are not counted as successful.

Time strategy single test 7/7; real card source test 8/8. The consumer still receives 16 callbacks and covers 14 frames when the read frame pauses for 300ms. The data held by the reader remains unchanged. When recovering, the latest frame (callback age 8.889ms) is read, instead of queuing to read old frames.

Closing status verification found `needs_review` Wrong placement into phase substate (this field only allows `gate_passed` etc.) and the stage name is inconsistent; it has been corrected to the top level according to the existing schema `needs_review`, Phase7 `gate_passed`, the access or control hash is not modified. Keep failure records `logs/capture-fix-20260907/preflight-final.log`;Retest later and save as `preflight-state-corrected.log`. 

Software union gate: exit0, 21 checks, 47.309 seconds,`logs/delivery/01b72df768524af9ab0aa8d2e3dbb59e/result.json`, the EXE hash is consistent with the final version. Including true NR/NVOF/GBV, 4K real-time file playback and audio synchronization, pause seek/resume, 4K picture saving, 4K H.264/HEVC 23 frames each output + audio track decoding, NVENC cancellation/partial. preflight71/71;`git diff --check` No whitespace errors. Didn't last 30 minutes.

## Limitations and next steps

- The callback→Present return is not the end-to-end latency of HDMI→Screen Photons, nor is it the GPU completion time. Untested how many generated frames the system compositor actually displays, does not claim screen 100Hz or proven FG uniform display; CPU pairing intervals do not guarantee physical display intervals when the GPU is over budget. Don't pretend that throughput improvements have resolved all image quality/latency issues.
- This is the current USB2 1080p50 real card evidence; the historical OBS USB3/YUY2/1080p60 records are retained and are not mixed into the same input mode. The 4K real card mode is still not tested.
- The original audio index 2 corresponds to the Realtek microphone and has not been changed to USB2 digital audio with index 0 without authorization. Users should select the USB digital audio of the capture card in the capture settings, and cannot guess the device by the old index.
- The independent read-only Reviewer attempt ended abnormally and did not return the final review conclusion; the previous version of REVIEW_F6 PASS does not cover this patch. reserve `needs_review`, no new stage checkpoint is created.
- Next item: The user operates the host to confirm the motion sensing and audio in the restarted NR preview; if it is still stuck, read the callbackFps, processedFps, drop and each period of time in the real-time log, and no longer doubt the driver or close irrelevant software.
