# Native NR performance review and current round of fixes

Date: 2026-09-09. Status: Phase7 in_progress; timing fixes verified, overall performance issues unresolved. The user clearly no longer does real card color A/B, the capture card has not been opened this round, and the Magpie, runtime or remote release has not been modified.

## Conclusion and Evidence Boundaries

User feedback: Magpie is still smooth when SR/NR/FG is turned on at the same time, while Veyra's native NR stutter and GPU usage are high; users added that Magpie can be dragged to change the order, and the actual experience is not much different. You cannot use a single NR→SR log to attribute the overall gap to the sequence, let alone judge the user's actual experience as an error.

This round additionally ran Veyra native 2560×1440 NR: 90 Evaluate times, 89 NVOF times, 88 completed GPU NR timestamps, median **9.74784ms**, average **9.76670ms**, P95 **10.11734ms**. The average 120-frame window of native NR saved in Magpie is **9.718–10.095ms** of the same size. This supports that "a single execution of NR of the same size does not show a multiple-level difference", and does not prove that the two full pipelines, the same materials, GPU usage or actual display latency are equal. Veyra's test material is a fixed 4K video scaled to 1440p without SR/FG enabled at the same time.

The native 4K NR median 22.450ms and P95 24.268ms in the Veyra user running log are real GPU NR stage timings. We cannot claim based on this that the 5070 cannot run all 4K output combinations, nor can we promise to reduce 4K NR to 10ms just by fixing the timing.

## Natural running log

The frozen evidence is located at `logs/native-nr-performance-20260909/`, including `veyra-app.log`, `magpie.log`, `magpie.1.log`, `analyze.py`, `veyra-summary.json`. Veyra logs are in UTC, and Magpie logs are in local UTC+8. The stage summary is grouped by application revision intervals, and the boundaries may contain a small number of timestamps delayed by the previous revision; the median value is not a competitive product benchmark paired frame by frame.

| Run snippet (local time) | Actual link/observation |
| --- | --- |
| Magpie 21:47:13 | SR1535×971→2276×1440, then NR2276×1440, FG2276×1440; NR GPU window average 9.227/9.279ms |
| Magpie 21:52:14 | NR1535×971, SR→3840×2160, FG backbuffer2560×1440; NR GPU window is about 5ms |
| Magpie 19:55 | NR2560×1440; GPU window average 9.718–10.095ms |
| Veyra revision15 21:37:55 | Input 1080p60, SR4K, NR4K, FG4K; NR22.450ms; callback to Present returns P95 about 71ms, dropped frames continue to increase |
| Veyra revision16 | Restore real-time NR1080, NR is about 5.929ms; callback to Present returns P95 about 29.3ms |
| Veyra revision21 21:39:31 | FRUC2X; processing CPU P95 is about 335ms, screen age is about 346ms; worker is rebuilt about every 330ms, and the number of generations does not increase. |
| Veyra revision27 21:42:14 | NR is turned off, processing CPU is about 2ms, but the frame age is about 109ms; set the recalculation cache frame to add the old frame age of about 49ms to the new timeline |

Magpie source line:`magpie.1.log:2198/2351/2398/2409/1531/1575–1671`;Latest combination `magpie.log:390–393`. There is indeed a super resolution 4K intermediate texture, but it cannot be said that "4K is not turned on at all". However, no corresponding test of NR's actual 3840×2160 was found in these reserved clips, and the "4K" label on the screen cannot be used as a proof of size at each stage. The screenshot of 13.529ms is not the delay from HDMI to display; the 0.037ms of FG cannot be directly used as the full GPU interpolation cost. There are overlapping/nested timings in different stages and cannot be simply added.

## Changes implemented

- `FramePacket.h`: The frame packet carries the monotonic clock time of the capture callback.`CaptureCardSource.cpp` Pass the true arrival along with the corresponding frame for use by the timeline and frame age.
- `EngineController.cpp`: The running capture sets the transaction to read new frames; retain transaction and rollback information while waiting. The cache is recalculated only when it is paused; it can also be transferred back to the cache if it is paused while waiting. Cache recalculation does not create a new live timeline. The new epoch is anchored by the callback time, not by the processing start time.
- `CaptureTiming.h`, `CaptureCardSource.cpp`: Distinguish between clock exceptions and consumer missed reads between consecutive callbacks; driver discontinuity is retained across mailbox coverage. Drop still resets the entire history and does not delete the reset protocol.
- `EngineController.cpp`: Real-time rendering thread reuses session-level DeadlineWait and eliminates the creation/destination timer for each batch. Double batch capacity and FG causal lookahead are maintained.
- `LivePresentationTimingTests.cpp`, `LivePresentationTests.cpp`: Overrides callback breakpoint retention, new frame setting, pause cache preview and real engine transactions. No modifications have been made to the color formulas, NR parameters, processing order, default NR strategy, or export checks.

## FRUC not resolved, candidate withdrawn

Confirm that the old implementation rebuilds the worker every time it is reset, resulting in a "time-consuming → dropped frames → reset" cycle. Tried status update bSkipWarp, delayed rebuild/keep unseeded worker, in-process relative time base and first pair warm-up. If the pixel test fails, it cannot be delivered just because the API returns success.

Important supplementary evidence: After withdrawing all FRUC production changes, the original implemented post-reset pixel check still failed.`nrperf-baseline-fruc-reset.log` The MAE of the first pair in epoch 1/2 is equivalent to repeating the previous frame; the second pair in epoch 3/4 has a higher error, and the API returns 0 and repeated=false. The exception does not only exist in lightweight reset candidates; it cannot be arbitrarily blamed on the SDK. You need to continue to check the shared texture life cycle, synchronization, input first frame and time semantics.

reserve `veyra_fruc_tests.exe 2 <pan.nv12> --reset-pixels` Serves as an additional repro entry for explicit failure. Conventional existing short tests only verify that the initial translation pixel and static reset can be called, and this item has not been covered. This failure cannot be overridden with regular short tests or delivery passes.

Local candidate patch:`logs/native-nr-performance-20260909/fruc-recovery-candidate.diff`, including the context of the front wheel graph change, is for manual verification only, and blind application of the entire copy is prohibited. The failure logs are all in `logs/baseline-repair-20260909/nrperf-fruc*.log`. In the end, the FRUC Backend/Worker/Protocol and graph FRUC production sections maintain the behavior before this round, so the rebuild cycle still exists.

## This round of actual verification

The following commands are given by `python logs/baseline-repair-20260909/run.py <label> <command...>` Wrapped, each external timeout is 290 seconds. All are native RTX5070, serial between tests, and do not occupy the actual card.

1. `powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Root <project directory> -Preset x64-release`: exit0, `nrperf-final-build.log`. 
2. `out/build/x64-release/veyra_live_timing_tests.exe`: 22 items of PASS,`nrperf-timing.log`. 
3. `veyra_live_presentation_tests.exe loop/local/fixed_clips/test_av_1080p.mp4 logs/native-nr-performance-20260909/live-dlss`: 12 items of PASS, actual NR/DLSS2X/4X, settings/pause/resume/exit.
4. `veyra_live_presentation_tests.exe logs/video-sdk-trial-20260909/known-pan15.mp4 logs/native-nr-performance-20260909/live-fruc --fruc`: 12-item PASS, using existing FRUC; does not prove that all interpolated pixels are correct after reset.
5. `veyra_fruc_tests.exe 2 logs/video-sdk-trial-20260909/pan.nv12 --reset-pixels`: **exit1, unresolved**;`nrperf-baseline-fruc-reset.log`. 
6. `powershell.exe -NoProfile -ExecutionPolicy Bypass -File logs/baseline-repair-20260909/delivery-env.ps1 -Root <project directory>`: Original delivery 23-item PASS, 45.671 seconds,`logs/delivery/d3b2dd62224a4df986941a8a4a1cb8a6/result.json`. The packaging only imports the system Utility module without changing the gate; it is not preflight or real card acceptance.
7. `veyra_quality_probe.exe --input logs/native-nr-performance-20260909/native1440.mp4 --native --guidance motion --frames 90 --json-file logs/native-nr-performance-20260909/native1440.json`: exit0, 90NR/89NVOF, failure 0, normal path pixel readback 0; the real NR stage timestamp comes from`nrperf-native1440.log`. The probe is run for throughput, and the CPU fence count of 86 cannot be interpreted as the extra delay that the real card must wait for each frame.
8. `git diff --check`: PASS; NR fixed SHA consistent; no SDK/runtime, push or release submitted.

Runnable programs:`out/build/x64-release/veyra.exe`, SHA256 `8E1A694229257A66DA5F36DE439423632631B310E81258EA032C92CB5FFA159D`. root directory `Veyra.cmd` Point to the native build. Old GitHub packages are not updated.

## Next execution boundary

The next task: While maintaining the user's current order, create segment-by-segment CPU waiting/GPU execution/rendering rhythm evidence for a complete capture pipeline of the same size and magnification, and then repair the located hotspots. With the same source size, NR size, SR quality, FG output size, and actual input/display frame rate matching, source callback, mailbox reading, upload slot waiting, graph lock waiting, NVOF, SR, NR, FG, GPUready and Present submission are recorded respectively. Cannot be attributed solely with theoretical FPS or GPU usage percentage. Product routes are not automatically added or replaced without user approval for changing the order.

The FRUC branch must first reproduce the real pixels after reset, and then resume lightweight work; do not blindly skip historical reset or count repeated frames as valid generation. Graphics card load, natural movement, real card experience and long-term stability have yet to be accepted. The hash drift control has been retained, and the control plane has not been changed to self-release.
