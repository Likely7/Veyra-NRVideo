# Troubleshooting conflicts between limited frame generation and 180fps display

Users report limited frame generation but display 180fps on the right. This round of feedback will be prioritized and unsubmitted HDR to SDR fixes will be retained and not released.

## confirmed facts

Original log `logs/veyra-app.log`, 2026-09-15T10:56:57Z to 10:57:04Z (local 18:56 to 18:57), session=3/revision=556, actual DLSS capture link: source frame processing is about 60fps, effectively generating 120fps; Present submission during the same period is 141, 148, 160, 163, 165, 170fps. When closed, the cumulative effective generation was 2780, the generated frame submission was 2420, and the expired after generation was 360, about 12.95%. This is not "no frame generation at all", nor can 180 be regarded as the actual screen frame rate.

UI `AppShell.cpp` The right side originally reads outputCompletedFps, which is the total of the original frame and valid generated frames completed by the GPU, including frames that will expire later. DashboardHistory reads presentSubmitFps (XeSS reads SDK report submission), and the 250ms sampling is lower than the target 95% for 8 consecutive times. The display is limited, and is eliminated after recovery for 8 consecutive times. Different calibers plus status lag can produce contradictions seen by users.

`EngineController.cpp` The real-time rendering path checks each generated frame after completing the entire batch of generation. `timeline.expired(pts, now, 100000)`, that is, if it is 10ms later than the timeline, it will be discarded. 60fps 3X has an output opportunity every 5.56ms; stable average output does not guarantee that each frame will be ready in time. The logs have proven that expiration is discarded, but there is no frame-by-frame GPU readiness, scheduling wake-up, and expiration time difference of each subframe. It is impossible to further determine whether the graphics card computing power, batch waiting, or scheduling competition is solely responsible.

This machine had previously run another round of GPU testing at the same time, which may have affected the performance of one segment; the entire user problem cannot be attributed to parallel testing without comparison. You cannot pretend to fix it by relaxing the 10ms discard threshold, stacking the queue, or just changing the status color.

## Changes in this round

- Change the right side to "Show Submit" and read the same presentSubmitFps as the status determination; XeSS continues to clarify the SDK submission, non-physical scanning actual measurement.
- The detailed panel clearly states "Show submission (not screen measurement)" and increases the original frame/generated frame submission rate from all sources; GPU output is clearly marked with expiration.
- Does not modify the frame generation algorithm, scaling, expiration threshold, audio, or true count.

## Next step

The 180fps caliber error has been corrected. The capture 3X expiration problem still needs to be reproduced independently under the same settings, increase the subframe ready/deadline/expiration time difference of frequency-limited recording, and then decide to adjust subframe-by-subframe ready scheduling or actual budget. The frame generation limitation cannot be said to have been cured.

## This verification

`cmd.exe /c out\build\veyra-build-x64-release.cmd` exit0, log `logs/fg-rate-display-build-20260915.log`. `powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/gates/delivery.ps1 -Root . -BuildDirectory out/build/audio-continuity-repair-20260915` exit0, result `logs/delivery/6bade0b84d8449d89198cffa37453a2d/result.json`. User capture is not run at the same time this time, and NR/NVOF/4K, playback control, picture, video export and cancellation return pass; it does not mean that capture 3X has been accepted.`git diff --check` exit0 (CRLF prompt only).

Standard candidate `out/build/audio-continuity-repair-20260915/veyra.exe` Current SHA256 `02BBC51FF46A8DEBCCA9961BEC48500E2AA77FE62B238174172D4E238ACA6401`,Entrance `out/start-user-issues-candidate.cmd`. Contains retained HDR mapping changes; no running components have been released or uploaded.

## Subsequent real card positioning and frame-by-frame repair

The user explicitly requested that the repair be continued. First, only the frequency-limited fg-deadline record is added. The first CPU observation time, subframe deadline, decision time and batch ready status of each lease fence in each batch are added; at most one per second, no pixel readback is performed, and it is not called the precise GPU execution end point or screen time.

same physical capture `capture:0:0:0 --nr --video-sr 2 --fg-multiplier 3 --smoke-seconds 32`, corresponding to 1080p60 capture, 4K output, 1080p NR, SR quality 2, 3X DLSS. Use every time `scripts/run-short-test.ps1` Limit 55 seconds, executed alone, no parallel GPU tasks.

Pre-repair log `logs/fg-deadline-baseline-capture-20260915.log`, exit0 but repeated frame drops: valid generation 3480, actual generated frame submission 3060, expired 420; the final segment is 170fps. The first generated frame of batch442 was observed to be ready at 8.546ms after the deadline, but the actual decision was made at 10.588ms. After waiting for 2.043ms, it exceeded the existing 10ms tolerance and was discarded.

Root cause:`EnhanceGraph::resolveGeneration` / Play CompletionWatch with all fences in the batch as barriers. Each subframe of MFG has an independent lease and readyFence, but the real-time rendering is blocked by the last generated frame, causing the first completed frame to cross its own cutoff line. This is a reproducible software scheduling defect, which does not mean that the graphics card has no performance limitations at all.

Fix: Add new share `EnhanceGraph::resolveFrame`, only read its 4-byte SDK validity status after the corresponding lease fence is completed, and Pending to Valid/Disabled is only executed once; real-time capture/streaming presentation is checked one by one and output in PTS order. The original complete resolveGeneration reuses this function, and the file/export still waits for the entire batch to be completed and accurately counted. Retain the 2-batch capacity, resource lease and consumer fence, original timeline and 10ms expiration threshold; do not delay the source anchor point, do not increase the playback buffer, and do not copy/mix frame generation.

Post-repair log `logs/fg-progressive-capture-20260915.log`, the same 32 seconds exit0: effective generation 3478, generated frame submission 3478, expired 0, stable segment 180fps. The first generated frame of batch1226 has readyObservedLate=7.851ms, decisionLate=7.854ms, and batchReady=false, which directly proves that the first frame is no longer processed until the second frame is completed. The 180 here is a display submission rather than a monitor scan measurement; there is no guarantee that any effect, graphics card or 4X can achieve full frame.

Build `logs/fg-deadline-baseline-build-20260915.log` and `logs/fg-progressive-build-20260915.log` All exit0. When using WindowsPowerShell -File for the first time to pass an array across processes - nr was mistakenly used as a script parameter and the application was not started; it was changed to the current PowerShell parameter. `& scripts/run-short-test.ps1 -Arguments @(...)` After normal testing, parameter errors will not be regarded as product failure.

`veyra_presentation_worker_tests.exe`, `veyra_live_timing_tests.exe` exit0, log `logs/fg-progressive-worker-tests-20260915.log`, `logs/fg-progressive-timing-tests-20260915.log`. Final delivery exit0, result `logs/delivery/90feb52b7ed84cf19d92d64596d79f10/result.json`; Actual NR/NVOF, 4K, GUI play/pause seek, picture, H.264/HEVC export and cancel regression passed. The capture 3X long-term test has passed, but user acceptance of the actual machine still needs to be retained.

120 seconds real card log `logs/fg-progressive-capture-long-20260915.log`: Source frame 7062, effective generation 14050, generation frame submission 14050, expiration after generation 0, final display submission 180fps; there are 68 candidates that have not been executed during startup and budget recovery, and are not counted as valid generation. NR CreateFeature18 returns 0x1 Success, NVOF CreateInstanceD3D12 status 0. The above two unit tests are existing scheduling/timing regressions. The new frame-by-frame behavior in this round is verified by the real card logs, and no new independent unit coverage is claimed.

Without increasing buffering or modifying the delay target, it does not mean that the actual measured delay has been reduced: the original frame callback to Present return P95 is 44.606ms in 32 seconds before the correction, 50.328ms in 32 seconds after the correction, and 50.837ms in 120 seconds, including startup and more actual rendering work. The proof of passing this round is the elimination of recurring batch wait expirations, with no promise of reduced screen latency, perfect frame spacing, or full frames on all devices. Subsequent work in the GPU queue may still affect physical output; software submission times cannot replace actual scan measurements.
