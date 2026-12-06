# Unified restoration plan execution record (2026-09-22)

branch `codex/fg-independent-repair-20260922`, implement submission `e11aa56`,Label
`checkpoint/plan-b1-pre-20260922`(start of construction) and `checkpoint/plan-b6-done-20260922`(Finish).
See the plan [Unified Restoration Plan](../plans/UNIFIED_REPAIR_PLAN_2026-09-22.md). Native RTX 5070, 100 Hz
Monitor; all figures are 30 s short test or unit/contract test, long test, real card, multiple monitors, HDR screen, naked eye image quality
Acceptance by the user. Run entry `E:/项目/Veyra/tests/fg-independent-repair-20260922/app/veyra.exe`
(delivered build SHA256 top 16 `1EB4288CBF1CF701`, staging, runtime library is junction, non-portable package).
product:`E:/项目/Veyra/tests/fg-independent-repair-20260922/{b12,b3456,b7,b8,b9}/`, build log
`E:/项目/Veyra/logs/fg-independent-repair-20260922/build-b*.log`. 

## 1. Item by item status

| serial number | state | Remark |
| --- | --- | --- |
| **Batch 1** | | |
| D1 | Fixed | `statusBar` Delete; subtitle shortcut keys/auto-align/turn off progress `showToast` Bottom bar `ColourStatus`(Restore setting message after 3 seconds); when there is no file or failure in daily mode `EmptyTitle/EmptyHint` Display and include the reason for failure |
| D3 | Fixed | status width `min(440,max(120,tw/3))`, the title width is subtracted accordingly |
| D4 | Modified (changed plan) | When narrower than 960 px, the screenshot button moves into the left vertical column y=372, and the drawer button remains `w-384`;The original "move drawer right" solution still overlaps with mode switching at 720 px |
| D5 | Fixed | `Master` branch check `requestSettings` Return value and restore |
| D7 | Fixed | `windowTimer` The first line is returned when the pop-up window opens |
| D11 | Fixed | Status sink goes `setText` Remove weight;`message()` Remember the previous text |
| D15a | Fixed | The maximize button is truly maximized; Ctrl+V no longer triggers |
| B12 | Fixed | Remove 4 empty "skipped" log lines |
| **Batch 2** | | |
| D2 | Fixed | The diagnostic panel will not be refreshed when it is not visible; the first row and selection will be restored before and after refreshing. |
| D6 | Fixed | `alignSubtitleToAudio` Increase `stop_token`;jthread lambda connects to token;`WM_DESTROY` `request_stop()` |
| D8 | Fixed | `WM_ENTERSIZEMOVE` Starting from 16 ms merge layout;`SetWindowRgn` Rebuild only when size/mode changes; go `RDW_UPDATENOW` |
| D9 | part | `seekPreview.tick` Reuse tick snapshots; the three getters of CapturePanel are only called when the panel is created, not every tick, and do not need to be modified. |
| D10 | Fixed | Volume slider judgment |
| D12 | Fixed | render settings saved 1 s merge(`PreferenceSaveTimer`), save immediately when closing the window; the folded status mask remains unchanged and is not written. |
| D13 | Fixed | `cachedChromeFont` Cache by (dpi,size,weight) |
| D14 | Fixed | Subtitle DIB thread local cache, only rebuilt when size changes |
| D15b | part | The unfinished enumeration future of CapturePanel is handed over to the detached thread when it is destroyed; the worker of RemotePlayPanel has been accepted `stop_token`, unchanged |
| E4 | Fixed | Export manager destruction wait 1 s |
| **Batch 3** | | |
| C1 | Fixed | 4 `static const std::regex`;Extract outside the lock, only update within the lock `latestProblem_`/history |
| C3 | **Not done** | The capture callback three-buffer out-of-lock copy involves the reconstruction of mailbox ownership and has not been touched in this round; see §4 |
| C4 | Not done | Same as above |
| C5 | Fixed | `PcmQueue` Continuous storage + head cursor,`pull` use `memcpy` |
| E1 | Fixed | NVENC success log first 24 times, only failures after that |
| E5 | Not done | Log merging per second is not done (analysis script relies on existing row format) |
| Delay 4 | Fixed | owner thread `MmcssScope("Pro Audio")`; capture callback thread thread_local registration |
| **Batch 4** | | |
| B4 | Fixed | `pts` → `best_effort_timestamp` → `pkt_dts`, record a log every 300 times |
| B5 | Not done | Halfway through hardware decoding → software decoding, the rollback requires seek return and history reset. This round has not been moved. |
| C2 | Fixed | software decoding thread `clamp(cores/2,2,4)` |
| C6 | Fixed | `IMMNotificationClient`, the default rendering endpoint change setting `AUDCLNT_E_DEVICE_INVALIDATED` Go to existing recovery |
| C7 | Not done | Format changes rebuild resampler untouched |
| E3 | Fixed | 2 s GPU timeout setting specific reasons |
| **Batch 5** | | |
| A1 | Fixed | HDR query cache `IDXGIFactory1`, `IsCurrent()` Rebuild on failure |
| Delay 2 | Not done | The owner wakes up and changes the event without moving (`waitLive` Still 1 ms timer slice) |
| Delay 3b | Not done | Depends on C3 |
| A2 | **Withdrawn** | upload fence moves forward to before and after FG,`veyra_fg_presentation_tests` 49 cross-queue barrier errors reported (`uploadFences_` It is also the handoff fence of the DLSS rendering queue and must override the FG list. `videoFrame_` Return to COMMON). Restore and annotate |
| Delay 5 | Fixed | `LivePairLatency` Margin 1 ms→0.5 ms, step size 0.25→0.5 ms; single measurement constant synchronization |
| A6+B3 | Fixed | `snapshot()` After copying, release the engine mutual exclusion and then fetch the flow; flow snapshot 50 ms cache |
| A4+A5 | Not done | Per-frame diagnostic context and histogram buffer untouched |
| A7 | Fixed | Command slot timestamp readback only `VEYRA_PROFILE_SLOTS` Or under the detailed log |
| B7 | Fixed | `fgDisableReadback_` Resident Map |
| A8 | Fixed | Pause polling for 50 ms |
| Delay 1 | Not done | Whether the measurement of Composed corners in professional mode requires PresentMon permission or the user's real screen has not been done. |
| **Batch 6** | | |
| B2 | Fixed | `SetUnhandledExceptionFilter` Write minidump and flush;`VEYRA_TEST_RAISE_SEH=1` Verification: complete at end of log, dmp 255 KB |
| B1 | Not done | The state convergence of step lambda belongs to reconstruction and has not been moved in this round. |
| B6 | withdraw | `recovering()` Used for single test, reserved |
| C8/C9/E6 | Not done | Annotation level items are not moved |

## 2. Threshold test results

| test | result | log |
| --- | --- | --- |
| `veyra_ui_contract_tests` | PASS (384 layout use case) | `b12/` |
| `veyra_popup_selector_tests` | 19 PASS | `b12/` |
| `veyra_subtitle_panel_tests` | 31 PASS | `b12/` |
| `veyra_subtitle_overlay_tests` | 18 PASS | `b12/` |
| `ui-fg-backends.py` | exit 0 | `b12/ui-fg-backends/` |
| `ui-layout-dpi.py` | **exit 1, "status detail cannot scroll"** | baseline exe(`bounded-repair` app) also failed the same assertion, which belongs to the existing state of the machine and is not introduced in this round;`header controls overlap` The assertion passes after D4 changes the plan. |
| `veyra_presentation_worker_tests` | 127 PASS | `b3456/` |
| `veyra_repair_contract_tests` | 205 PASS | `b3456/` |
| `veyra_capture_audio_tests` | 18 PASS | `b3456/` |
| `veyra_fg_presentation_tests` | exit 0, D3D12 errors=0 (after A2 withdrawal) | `b3456/fg-presentation.out` |
| `veyra_fg_settings_tests backend-switch` | 16 PASS (final exe) | `b3456/settings2.log` |
| `veyra_fg_admission_tests dlss 4` | pass=1, debugErrors=0 | `b3456/admission.log` |
| SEH injection | minidump writes out, log flush | `b3456/seh.log`, `veyra-crash-*.dmp` |
| 8 s file audio smoke | exit 0, 0 ERROR | `b3456/audio-smoke.log` |
| `veyra_source_tests` | **Not running**: corpus required `veyra_clip_gen`, native FFmpeg without libopenh264 | `b3456/clipgen.log` |
| `veyra_audio_timeline_tests` Wait 3 | Not running (needs parameters, not checked in this round) | — |

## 3. FG short test (30 s, full screen,`b3456/ab-final/`, earlier today `ab4`/`ab3` Compare with the same construct family)

| Working conditions | index | This round | Before (after batch 0) |
| --- | --- | ---: | ---: |
| SR+NR XeSS 4X | source/s | 49.9 | 45.4 |
| | Generate/s | 149.7 | 136.1 |
| | Original frame interval p95 / max | 23.0 / 24.8 | 26.5 / 27.5 |
| | `gpuReadyP95` | 20.8 | 23.2 |
| Native XeSS 4X | source/s | 60.0 | 58.5 |
| | Present blocks p50 | **0.73** | 11.5 |
| | `gpuReadyP95` | 15.8 | 18.0 |
| Native DLSS 6X | Submit/s | 269.9 | 237.1 |
| | Interval >16.67 ms | **0** | 3 |
| | Interval p95/max | 8.44 / 8.96 | 8.53 / 16.94 |
| | reduced right | 574 | 814 |
| SR+NR DLSS 6X | Submit/s | 140.3 | 115.7 |
| | Interval >16.67 ms | 118 | 155 |
| | reduced right | 623 | 269 |
| Native DLSS 2X | Submit/s | 120.0 | 120.0 |
| | Interval p95 | 8.76 | 8.78 |

All working conditions `errorLines=0`, `notDisplayed` The distribution is consistent with the refresh rate. Present blocking in native XeSS 4X
The drop from 11.5 ms to 0.73 ms is the biggest unexpected benefit this round, most likely from MMCSS allowing the provider cadence thread to match
owners no longer preempt each other; DLSS 6X submission rate 237→270 is the same as SR 6X 116→140. These are single 30 s
Short tests and long tests will not be counted until the user confirms.

## 3b. Batch 7 (make up for unfinished items, submit `6d019dc`,Label `checkpoint/plan-b7-done-20260922`)

| serial number | state | Remark |
| --- | --- | --- |
| C3 | Fixed | The third frame of native capture callback staging: in-lock claim, out-of-lock copy, and in-lock pointer exchange release;`tryRead` No longer blocked by copying |
| Delay 2 | Fixed | capture source exposes automatic reset event; owner `waitLive` change `WaitForMultipleObjects{event, timer}` |
| B5 | Fixed | Hardware decoding failed midway: Restart software decoding,`seekToUs` Go back to the last PTS, set the Seek flag and new epoch |
| C7 | Fixed | Rebuild resampler for sample rate/sampling format changes; stop streaming only for channel layout changes |
| A4/A5 | Fixed | Diagnostic context reuses members in each frame and updates only when the string changes; brightness sampling and histogram buffer reuse |
| E6 | Fixed | Ring coverage after command slot GPU duration record reaches 16384 |
| C9 | Fixed | Hardware decoding path EAGAIN buffer limit 8 (original 16) to avoid filling up the decoding pool |
| C8 | Comment | Receive lock scope description |
| C4, delay 3b, E5, B1 | Not done | Compressed payload pool, direct write upload heap, log merging per second, step lambda convergence |

Threshold: scheduler 127, repair contract 205, capture audio 18, FG rendering D3D12 errors=0, backend-switch 16,
File NR+DLSS2 10 s smoke 463 frame 0 error; real card MCS 4K--T800 4K30 rate test PASS (callback
29.97); 25 s capture NR+DLSS4X new/old exe comparison:`callbackToPresentReturnP95` 42.7 vs 42.5 ms, 
`gpuReadyP95` 10.6 vs 10.6, dropped 0/0, expired 2/2. **C3 and event wake-up have no measurable benefits in this working condition**:
Latency under FG is dominated by phase wait, and copying inherently overlaps with GPU work; gains, if any, are achieved without FG or 1440p60
For working conditions `test-capture-version-comparison.ps1` 120 s test, performed by user. Notice `capture-callback`
Logical `entryToLockMs` Now includes off-lock copy time, which is not directly comparable to the old value.

## 3c. Batch 8 (Closing, Submission `8a1bb0a`,Label `checkpoint/plan-b8-done-20260922`)

| serial number | state | Remark |
| --- | --- | --- |
| C4 | Fixed | Compress capture payload buffer pool (≤8), callback `takePayload` Multiplexed, returned after decoding/discarding/clearing;`close()` clear pond |
| Delay 3b (bounded) | Fixed | Native capture AVFrame is allocated with 256-byte row alignment, consistent with D3D12 upload pitch; image entry `linesize==stride` once per plane `memcpy`, otherwise roll back line by line. **Not done** Direct writing to the upload heap (needs to merge ownership of mailbox and upload rings) |
| E5 | Fixed | `present-deviation`/`output-queue`/`frame-trace` Rows merged per second `player-timing`(New `entryAbsP95Ms returnAbsP95Ms pendingFrames enhancementProcessingMs`); `VEYRA_VERBOSE_FRAME_LOGS` Keep the old row |
| B1 (bounded) | Fixed | `OnExit stopPresentation` move to `while(!stop_)` Comment out the previous line: it is declared last and destroyed first, and the scheduler is destroyed before the local referenced by its lambda. **Not done** step lambda state converges to structure |

threshold(`b8/`): scheduler 127, repair contract 205, FG rendering D3D12 errors=0, backend-switch 16,
Real card rate test PASS; 25 s Real card NR+DLSS4X `callbackToPresentReturnP95` 42.5 ms dropped 0; 
25 s real card without FG new/old exe comparison 11.56 vs 11.52 ms (flat, readAge 0.98 vs 1.03 ms, processCpu
2.01 vs 2.06 ms). `veyra_capture_compressed_tests` SKIP(missing `loop/local/fixed_clips/test_h264_1080p.mp4`). 

### 3c.1 The 8th batch of FG matrices (`b8/ab-final/`) compared with batch 6

| Working conditions | index | Batch 8 | Batch 6 |
| --- | --- | ---: | ---: |
| SR+NR XeSS 4X | source/s | 45.8 | 49.9 |
| | Original frame interval p95 / max | 26.2 / 27.1 | 23.0 / 24.8 |
| Native XeSS 4X | source/s | 58.8 | 60.0 |
| | Present blocks p50 | **12.0** | 0.73 |
| | `gpuReadyP95` | 18.0 | 15.8 |
| Native DLSS 6X | Submit/s | 240.2 | 269.9 |
| | Interval >16.67 ms | 2 | 0 |
| | reduced right | 792 | 574 |
| SR+NR DLSS 6X | Submit/s | 121.1 | 140.3 |
| | Interval >16.67 ms | 142 | 118 |
| Native DLSS 2X | Submit/s | 120.0 | 120.0 |
| | Interval p95 | 8.79 | 8.76 |

All working conditions `errorLines=0`. The 8th batch of matrices is overall one step slower than the 6th batch (about 8–12%), and the native XeSS 4X
Present blocks back to 12 ms. **Code Regression Excluded**: Submitted with Batch 6 `e11aa56` Rebuild
 (`build/fg-b6-check-20260922`, the first 16 bits of exe SHA `5E5C2B0EF2DE2FEC`, staging
`tests/fg-independent-repair-20260922/app-b6/`), and run the same working condition 2 times alternately with the 8th batch of exe:

| run | source/s | Present blocking p50 / p95 | `gpuReadyP95` | >16.67 ms |
| --- | ---: | ---: | ---: | ---: |
| Batch 6 Matrices (15:54) | 60.0 | 0.73 / 1.07 | 15.8 | 412 |
| Batch 8 Matrices (16:22) | 58.8 | 12.0 / 12.9 | 18.0 | 612 |
| The 8th batch of exe reruns 1/2 | 58.0 / 58.0 | 11.4 / 12.3, 11.3 / 12.8 | 18.1 / 18.2 | 769 / 727 |
| **Batch 6 exe** Alternate 1/2 | 58.2 / 58.0 | 11.4 / 12.4, 11.6 / 12.5 | 18.1 / 18.1 | 760 / 760 |
| Batch 8 exe alternate 1/2 | 57.9 / 57.8 | 11.4 / 12.4, 11.4 / 12.4 | 18.1 / 18.1 | 771 / 772 |

The two exes in the same period are completely consistent (difference <0.2 ms). The difference is the period: the NVML GPU average of the 6th batch of matrices is 87%,
All subsequent runs were 94–95%,`gpuReadyP95` Elevate 2.3 ms. This is consistent with the XeSS provider documented in the independent review
Bistability (two gears like source period 38 vs 54) is consistent: Provider cadence thread returns when GPU margin is 2–3 ms less
The state of "owner is waiting for an output cycle in Present". **Conclusion**: No regression was introduced in batch 7/8; the matrix in batch 6
The 0.73 ms is a one-time result of a favorable period and cannot be regarded as a stable return. For user long-term testing, please press §6 Article 1 to record at the same time
NVML GPU mean vs. `gpuReadyP95`, and compare `VEYRA_DISABLE_XESS_SOURCE_TIMING=1`. 
Raw data:`b8/ab-xess-rerun{1,2}`, `b8/bisect-{b6,b8}-{1,2}`,log
`logs/fg-independent-repair-20260922/{ab-xess-rerun*,bisect-*}.log`. 

## 3d. Batch 9 (closing three remaining items, label `checkpoint/plan-b9-done-20260922`)

### B1 full version: step lambda capture explicit (revised)

The original plan requires "Include the state required by step `LiveStepContext` Structure". The actual practice is to change the default
reference capture `[&]` Replaced with explicit capture** listed one by one, the reason is that the two achieve the same purpose (making new references become compiled
error), but explicitly capture with `[&]` The semantics are exactly the same and there is zero behavioral risk. However, moving into a structure requires rearranging about 400 lines.
All local quantities touched by lambda are high-risk refactorings with no runtime gain.

Use the compiler to enumerate the local quantities actually referenced by the lambda: 31 in the first round (MSVC to 100 errors, namely C1003
Truncated), after completion, 14 more will be reported in the second round, for a total of **45 captures by reference** + the original 12 captures by value. list all
After compilation passes (`logs/.../b1-probe{,2,3}.log`). Now anyone who declares a new local after the scheduler guard and in
If referenced in step, compilation will fail directly instead of hanging silently - this is the "lock declaration order" required to clean table B1.

### Delay 3b full version: write directly to the upload heap (**not done after actual testing**)

First quantify the upper limit of income and then decide. Actual measurement of native RTX5070 (see source code and results)
`b9/upload-bench/{up.cpp,result.txt}`, 4K NV12 = 11.87 MB, median of 60 times):

| copy | Median time |
| --- | ---: |
| memcpy → UPLOAD heap (once per plane, shape after batch 8) | 0.433 ms |
| memcpy → UPLOAD heap (line-by-line, pre-batch 8) | 0.437 ms |
| memcpy → normal system memory (compare) | 0.449 ms |

Key conclusion: **Writing to the UPLOAD heap is no slower than writing to ordinary memory** (write-combined sequential writing is at full speed), so the figure
That AVFrame→upload copy is only worth 0.43 ms. The callback copy in the real card log is 0.95 ms
 (`capture-callback entryToCopiedMs≈0.95`, 12.44 MB), twice as slow because of **read** driver buffering
It's the bottleneck, not writing.

So no matter which way you go - let the mailbox frame fall directly into the upload heap, or withhold `IMediaSample` to owner
The thread copies again - only this 0.43 ms is saved, accounting for **4%** of the end-to-end 10.8 ms without FG; with FG
When the phase waits to dominate (measured in the 7th batch), the return is close to 0. The price is to merge D3D12 resource ownership and fence retirement into
`src/source`(Currently this layer does not depend on D3D12), And it needs to be in NV12/P010/YUY2/RGB24, reconnect, Change the resolution and
D3D12VA hardware decoding re-does real card regression on each path. **The income is 4%, the risk covers the entire real card hot path, it is determined not to do**,
Keep evidence on file. If you really want to reduce the delay, the direction is the GPU side (when there is no FG `gpuReadyP95` 7.8 ms accounts for 72%), not this copy.

### Latency 1: Does pro mode have more lag than full screen (tested, no difference)

The same exe, the same video source, pro (window professional mode) and fullscreen are run alternately 2 times for 30 s each.
 (`b9/view-ab/`,log `logs/.../view-ab.log`): 

| Working conditions | view | frames | presents/s | displayed/s | notDisplayed/s | absLatenessP95 | presentCpuP95 |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| DLSS 2X | pro | 1657 / 1666 | 120.4 / 120.5 | 100.4 / 100.5 | 19.96 / 19.91 | 0.75 / 0.77 | 0.30 / 0.35 |
| DLSS 2X | fullscreen | 1666 / 1662 | 120.7 / 120.5 | 100.7 / 100.5 | 20.0 / 19.98 | 0.77 / 0.77 | 0.32 / 0.35 |
| XeSS 4X | pro | 1661 / 1444 | 60.6 / 60.7 | 101.1 / 101.2 | 0 / 0 | 1.48 / 8.67 | 1.01 / 6.19 |
| XeSS 4X | fullscreen | 1653 / 1661 | 60.6 / 60.5 | 101.0 / 100.9 | 0 / 0 | 1.52 / 1.44 | 0.92 / 0.86 |

DLSS 2X Both views are identical in every detail (difference ≤0.02 ms), at 100 Hz `displayed`/`refreshes` All
100.5/s, `refreshesWithoutNewFrame=0`. **Pro mode has no measurable additional lag. ** XeSS 4X That time
pro 8.67 ms is the provider bistable bad period documented in §3c.1 (same set fullscreen 1.44, another pro 1.48),
Not a view difference. **Border**: DXGI `GetFrameStatistics` Returning the same value in both views is **not** possible
The separate proof is independent flip; to distinguish between Composed and independent flip, PresentMon is still needed
permissions. This article only concludes that "there is no difference between user visible delay and display rhythm".

### The 9th batch of FG matrices (`b9/ab-final/`)--The "slowdown" of the 8th batch does not recur

The same set of 5 working conditions, the same 30 s, the 9th batch of exe (including B1 explicit capture) is compared with the 6th and 8th batches:

| Working conditions | index | Batch 6 | Batch 8 | **Batch 9** |
| --- | --- | ---: | ---: | ---: |
| SR+NR XeSS 4X | source/s | 49.88 | 45.79 | **49.78** |
| | `gpuReadyP95` | 20.83 | 22.87 | **20.91** |
| Native XeSS 4X | source/s | 60.00 | 58.83 | **60.00** |
| | Present blocking p50 / p95 | 0.733 / 1.067 | 11.98 / 12.89 | **0.747 / 1.030** |
| | Interval >16.67 ms | 412 | 612 | **415** |
| | NVML GPU mean | 87.3% | 94.3% | **88.4%** |
| Native DLSS 6X | Submit/s | 269.9 | 240.2 | **268.6** |
| | Interval >16.67 ms | 0 | 2 | **0** |
| SR+NR DLSS 6X | Submit/s | 140.3 | 121.1 | **139.2** |
| Native DLSS 2X | Submit/s | 120.0 | 120.0 | **120.0** |

All five working conditions returned to the 6th batch level,`errorLines` All 0. Present blocking in native XeSS 4X
0.747 ms is consistent with the 0.733 ms of the 6th batch, corresponding to the GPU average of 88.4% vs. 87.3%; the 8th batch is
94.3%. **So far, the conclusion of §3c.1 has been verified in both directions**: running two different exes in the same period has the same result.
(11.4 ms vs. 11.4 ms), running the latest exe at different times returns to 0.75 ms - the difference comes from GPU margin
The provider cadence level you are in is not a batch 7/8 code.

Note that the SR+NR XeSS 4X level: the 8th and 9th batches of NVML GPUs are both 95.5%, frequency and temperature
Also almost the same (2834 MHz / 68.1 °C vs. 2834 MHz / 66.8 °C), but the rate is 45.8 vs. 49.8.
Therefore, "GPU margin" is only a relevant quantity, not the only criterion; there are other trigger conditions for gear switching in this working condition.
There is no positioning. If the user encounters a slow speed during the long test, please record it at the same time. `gpuReadyP95`, NVML GPU mean and
`xess-fg` OK, so you can continue to zoom out.

### 9th Batch Threshold (`b9/`)

| test | result |
| --- | --- |
| `veyra_presentation_worker_tests` | 127 PASS |
| `veyra_repair_contract_tests` | 205 checks 0 failures |
| `veyra_capture_audio_tests` | exit 0 |
| `veyra_fg_presentation_tests` | exit 0, D3D12 errors=0, ERROR 0 lines |
| `veyra_fg_settings_tests backend-switch` | 16 PASS, 0 ERROR |
| `veyra_fg_admission_tests dlss 4` | pass, debugErrors=0 |
| Real card rate test (MCS 4K--T800 4K30) | PASS callback=29.968 reads=181 monotonic |
| Real card 25 s NR+DLSS4X | `callbackToPresentReturn` P95 **40.03** ms (8th batch 42.5), dropped 0, expired 0, 0 ERROR |
| Real card 25 s without FG | P95 **10.84** ms (8th batch 11.56),`gpuReadyP95` 7.82, dropped 0, 0 ERROR |
| `veyra_capture_compressed_tests` | SKIP (still missing `loop/local/fixed_clips/test_h264_1080p.mp4`) |

Both real card numbers are slightly better than the 8th batch, falling into the same direction noise range, **not counted as separate gains**, only proving that B1 explicit capture does not
Introduce regression. Other:`tools/fsr_probe`, `tools/fsr_upscale_probe` Used in worktree
`../../third_party_local/...` Use the relative path to find the FidelityFX header file, which will definitely not be found under the worktree.
`ninja`(all goals) therefore failed. This is an existing problem and has nothing to do with this round. The product goal is `veyra` with all test targets
All individual builds passed; no repairs were made, and records are pending.

## 3e. Pre-modification / post-modification same period A/B: Reduced path is a net negative return under true super resolution 6X

All previous controls were "between batches in this round", and the **baseline exe** before modification was not pulled into the same period. Added this time:
baseline `tests/bounded-repair-20260922/app/veyra.exe`(corresponding to archive
`checkpoint/pre-fg-independent-repair-20260922` / `c3f1ec8`) and the current exe run alternately for 2 rounds each.
30 s per round, evidence `b9/effect-ab/`,log `logs/.../effect-ab.log`. 
For indicators `displaySubmits` second-by-second increments (number of frames actually committed to the swap chain), discarding the first 2 seconds of warm-up.

| Working conditions | Baseline Renders/s (Mean/Standard Deviation/Minimum sec) | Current presentation/s | Generate frame baseline → current |
| --- | --- | --- | --- |
| Native NR XeSS 4X | 60.75 / 0.60 / 60, 60.62 / 0.56 / 60 | 60.58 / 0.57 / 60, 60.75 / 0.60 / 60 | 4938→4944, 4956→4950 |
| Native NR DLSS 6X | 294.6 / 11.10 / **246**, 309.5 / 11.22 / **261** | 285.4 / 11.18 / **257**, 294.3 / 7.06 / **272** | 6425→6175, 6789→6386 |
| True super resolution NR DLSS 6X | 162.3 / 4.88 / 146, 165.4 / 6.34 / 146 | **146.7 / 18.22 / 63**, **148.8 / 18.20 / 63** | 2775→2374, 2746→2432 |

The conclusions are divided into three levels:

- **XeSS 4X: No measurable differences. ** The two editions are identical in every detail. Notice `displaySubmits` Only software submissions are included.
  Frames generated internally by the XeSS provider are not counted, so this file only shows that the source rate and submission rhythm have not changed.
  It cannot be used to judge provider pacing.
- **Native DLSS 6X: Slightly positive. ** Generates 3–6% fewer frames, but increases minimum seconds from 246/261 to 257/272,
  Standard deviation is equal or better. It belongs to peak clipping.
- **True super resolution NR DLSS 6X: Net negative return, a setback introduced in this round. **Rendering rate dropped from ~164/s to ~147/s
  (−10%), and the second-by-second sequence is one notch lower overall (baseline 156–171, current 144–158), not individual jitters.

### The responsible change has been located and confirmed with the switch

Second-by-second log shows decrease in full group admissions: baseline `admittedPairs=550/546`,current `348/347` Plus
`reducedPairs=638/678`. That is, the pair that could have been admitted to the full 6X group was changed to the 2X downgraded group**
(5 cards generated become 1 card), not just to make up the group that would have been discarded. Directly verify using the switches reserved for this round
 (`b9/reduced-ab/`, same as exe, same period, alternate 2 rounds):

| Configuration | Present/s mean | standard deviation | lowest seconds | Generated frames | full group | downgrade group |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Default (Reduced on) | 147.0 / 144.3 | 17.92 / 17.36 | 62 / 62 | 2377 / 2323 | 345 / 335 | 646 / 631 |
| `VEYRA_TEST_FG_NO_REDUCED=1` | **159.4 / 163.4** | 20.94 / **6.35** | 61 / **141** | 2710 / 2810 | 537 / 558 | 0 |
| Baseline exe before modification | 162.3 / 165.4 | 4.88 / 6.34 | 146 / 146 | 2775 / 2746 | 550 / 546 | 0 |

Turn off Reduced, and the number of full groups, generated frames, and rendering rate all return to the pre-modification levels. **Reduced path for this case
Take full responsibility. ** In addition, the deep valley (minimum second 62) also appeared once when Reduced was turned off (rep1 minimum 61),
It shows that there is another reason for the deep valley - there is a time of about 36.8 ms in both versions of the same second. `graph-cpu-stall`, there is a pause,
It's not Reduced; it's just steadily driving down the overall level.

### To be decided by the user

The design intention of Reduced is to "give a presentable midpoint when over budget, rather than a whole set of holes", on native DLSS 6X
It does raise the minimum seconds; but on true super resolution 6X it takes away a group that would have been fully admitted, resulting in a net loss of 10% of rendered frames.
**Default value has not been changed without authorization**. There are three options: one is to turn off Reduced by default; the other is to only fail when full group access is required.
Only downgrade is allowed (tighten the trigger conditions, need to be changed `canAdmitReduced` the calling position); the third is to press whether to turn on true super resolution
Batch. Please make a long-term test to confirm the subjective perception before making a decision - the numerical value is 10% less. The generated frames and subjective smoothness are not necessarily in the same direction.

## 3f. Complete the same period A/B of the remaining working conditions: true super resolution XeSS 4X is the biggest benefit in this round

`b9/effect-ab2/`,log `logs/.../effect-ab2.log`, the method is the same as §3e.

| Working conditions | Baseline Renders/s (mean/standard deviation) | Current presentation/s | Generated frames | `gpuReadyP95` | Definitely late P95 |
| --- | --- | --- | --- | --- | --- |
| True super resolution NR XeSS 4X | 40.58 / 1.04, 41.61 / 1.09 | **50.38 / 0.56, 50.04 / 0.54** | 2490→4122, 2517→4110 | 29.5→21.1 / 24.8 | 59.5→49.6 / 50.8 |
| Native NR DLSS 2X | 121.29 / 0.93, 120.96 / 1.06 | 121.21 / 1.26, 121.12 / 1.05 | 1662→1662 | 12.57→12.49 | 0.75→0.73 |
| Native NR does not enable frame generation | 60.58 / 0.57, 60.75 / 0.52 | 60.75 / 0.52, 60.83 / 0.37 | — | 10.31→10.19 | 0.75→0.73 |

True super resolution XeSS 4X **Rendering rate +23%, generated frames +65%,`gpuReadyP95` Delay 8 ms, delay 10 ms,
The standard deviation also received 0.56** from 1.04, consistent across both rounds. This is the only large and consistent positive result this cycle.
The two levels of DLSS 2X and frame generation without turning on are the same, indicating that the basic playback path has not been slowed down by this round of changes.

### Revenue attribution: not XeSS timing hints, nor bounded frame skipping

Use the reserve switch to run 2 rounds each in the same period (`b9/isolate-xess/`): 

| Configuration | Present/s | standard deviation | Generated frames | `previewSkipped` | `gpuReadyP95` |
| --- | ---: | ---: | ---: | ---: | ---: |
| Baseline exe before modification | 40.5 / 42.5 | 1.08 / 4.28 | 2502 / 2706 | 535 / 480 | 29.7 / 29.6 |
| Current default | 50.0 / 49.8 | 0.45 / 0.37 | 4092 / 4065 | 282 / 291 | 21.1 / 21.2 |
| current + `VEYRA_DISABLE_XESS_SOURCE_TIMING=1` | 49.8 / 49.8 | 0.41 / 0.41 | 4044 / 4053 | 299 / 294 | 21.2 / 21.2 |
| current + `VEYRA_TEST_PREVIEW_SKIP_RESET=1` | **53.1 / 53.0** | 0.60 / 0.54 | **3690 / 3681** | 208 / 208 | 21.9 / 22.0 |

Both conclusions are different from the original plan and are recorded truthfully:

- **X1 (XeSS true source period `frameRenderTime` Tip) There is no measurable effect in this working condition**: Turn it off and it is 49.8,
  On is 50.0. The previous document recorded the income of this period as its head, and it was obtained by comparing it across time periods, which is not valid.
- **Bounded frame skipping is not the reason for this speed increase, it is an exchange in itself**: After restoring the old behavior of "resetting history every time frame skips"
  The render rate is actually higher (53.0 vs. 50.0), but it generates 10% fewer frames (3681 vs. 4065). That is, bounded frame skipping uses 6% of the source
  Rendering rate changed by 11% of generated frames, plus half the history reset was lost. What it wants to solve is **flicker and smear**, which is subjective
  Image quality, these values cannot be measured and must be determined by long-term measurements with the naked eye.
- **Then the 40.5→50 speed increase comes from elsewhere and cannot be further attributed this round. ** Excluding both switches still leaves +23%,
  The most likely source is those "less things to do per frame/less lock grabbing" changes -`snapshot()` Release the engine mutex after copying
  (A6+B3), command slot timestamp readback is changed to only be executed when profiling is turned on (A7) - both are the same as
  `gpuReadyP95` Dropped from 29.7 to 21.1. To confirm, you need to add A/B switches to each of them and rebuild them.
  Didn't do it this round.

### Final conclusions for all six operating conditions

| Working conditions | before modification → current | determination |
| --- | --- | --- |
| True super resolution NR XeSS 4X | 40.6 → 50.2 rendering/s | **Significant front** |
| Native NR DLSS 6X | Minimum second 246/261 → 257/272, generated frame −3~6% | Slightly positive (peak clipping) |
| Native NR XeSS 4X | identical item by item | neutral |
| Native NR DLSS 2X | identical item by item | neutral |
| Native NR does not enable frame generation | identical item by item | neutral |
| True super resolution NR DLSS 6X | 164 → 147 renderings/s | **Regressed, positioned to Reduced (§3e)** |

## 3g. Batch 10: Reduced path is first repaired and then closed by default.

§3e After locating Reduced as a net negative income, first try to "make it profitable", but it fails, and finally close it by default according to measurement.

### Step 1: Accounting bug (fixed, retained)

`FgRecoveryBudget::complete` The third parameter of is `warmup`, what is passed at the calling point is
`historyReset||fgRecovery||fgReduced`. `warmup=true` At this time, the measurement** only progresses `warmup_`, 
Not updated at all `base_` and `fg_`**. Therefore, about 40% of the downgrade group’s time consumption never enters the cost model, and the model only sees
Expensive groups are full, and the predicted value remains high → more groups are rejected → more are downgraded, forming a self-reinforcing loop.

The original meaning is just that "the frame generation time consumption of the downgraded group cannot lower the frame generation estimate of the full group". This is true for the frame generation cost and for the basics.
The cost doesn't hold - the base work is once per source frame, regardless of the magnification. Revised law: new `fgCostComparable` parameter,
Downgrade groups only skip `fgCost()`, the basic time consumption is recorded as usual (`ms - the measured frame generation time consumption of this group`,comparable).
Changed 14 lines in 2 files.

Effect: true super resolution 6X jitter from `sd=15.99` down to `5.48`, the lowest second is raised from **67 to 128**.
But the full group admission only changed from 340 to 335, and there was no recovery.

### Step 2: Compare the four parties in the same period and determine that it is still a net negative

`b10/fix-ab/`,log `logs/.../fix-ab.log`. Exe after repair, exe before repair, current exe closed downgrade,
Modify the pre-baseline exe, alternating between four, 2 rounds.

| Working conditions | Configuration | Present/s | standard deviation | lowest seconds | full group |
| --- | --- | ---: | ---: | ---: | ---: |
| Native NR DLSS 6X | Baseline before modification | 288.3 / 289.7 | 7.26 / 6.81 | 262 / 267 | 1212 / 1237 |
| | Close downgrade | 288.5 / 286.5 | 5.52 / 8.70 | 272 / 261 | 1222 / 1221 |
| | Downgrade (after accounting revision) | 275.7 / 272.4 | 7.60 / 7.94 | 254 / 259 | 1046 / 983 |
| | Downgrade (before accounting revision) | 273.1 / 274.8 | 7.11 / 8.55 | 258 / 255 | 1018 / 1040 |
| True super resolution NR DLSS 6X | Baseline before modification | 148.9 / 138.0 | 4.93 / 7.50 | 135 / 126 | 477 / 425 |
| | Close downgrade | 149.8 / 151.0 | 5.61 / 7.04 | 136 / 126 | 482 / 491 |
| | Downgrade (after accounting revision) | 144.2 / void | 5.48 | 128 | 335 |
| | Downgrade (before accounting revision) | 141.7 / 142.5 | 15.99 / 5.18 | 67 / — | 340 / 387 |

(True super resolution 6X The second round after accounting repair is invalid: it is manually paused during operation, and the log is visible `state=closed` and
Epoch 1→2, the number of frames is only 1224. Only one of the 52 runs was reset midway, and the rest of the data was not affected. )

Two conclusions:

1. **The current build after downgrading is turned off is consistent with the baseline before modification** (native 288.5/286.5 vs. 288.3/289.7,
   True super resolution 149.8/151.0 vs. 148.9/138.0; full group 1222/1221 vs. 1212/1237). Explain these two working conditions
   There are no regressions except Reduced.
2. **The downgrade is a net negative in both 6X operating conditions, and it remains the same after accounting revision. ** Native 288→275 (full group 1212→1046),
   True super resolution 149→144 (full group 477→335). The "native 6X slightly positive" previously recorded in §3e was obtained by comparison across time periods.
   At the same time, Duan Yibi was not established and has been overturned.

Root cause: A downgrade midpoint itself takes up GPU time. During this period, the next full group cannot afford it, so **every time it is saved,
There are more frames taken off than made up**. This is not because the parameters have not been adjusted properly, but because of the structural problems of this approach under the current budget model.

### Step 3: Closed by default (changed)

`VEYRA_TEST_FG_NO_REDUCED` Cancel, change to `VEYRA_TEST_FG_REDUCED=1` Only enabled, the default is to go back to
Original reject/seed. Accounting Fix Retention - This is true on its own and only works when downgrade is enabled.
The code and measurement conclusion are written together in a comment, indicating "Do not open it by default until the same period A/B proves to be profitable."
`scripts/acceptance/fg-independent-ab.py` Variants of are renamed simultaneously (`noreduced` → `reduced`). 

The "6X entire set of holes" problem that was originally to be solved** therefore returned to the unsolved state**, truthfully recorded: the deepest hole was in the two versions
It occurs when downgrading and downgrading are turned off. In the same second, both versions have a time of about 36.8 ms. `graph-cpu-stall`, there is a pause,
It is not caused by Reduced and cannot be solved by Reduced. To fix it, you should check the graph to submit the pause itself.

## 3h. Correction: The "net negative income" determination in §3e / §3g is wrong, and Reduced is restored to default.

§3e and §3g use **submit frame number** (`traceSubmitPerSec` / `displaySubmits` (second by second increment) judgment
Reduced is a step back. This criterion does not hold true under the combination of 6X + 100 Hz panels, and the conclusion is invalid.

### Why is the judgment wrong?

Add DXGI `GetFrameStatistics` the present data (`b10/gaps-ab-{1,2}/`, the same exe is switched with a switch,
Alternate at the same time, 2 rounds each):

| Working conditions | Configuration | Submit/s | **actual display/s** | Discard not shown/s | **missing frame refresh/s** | Interval>16.67ms | `gpuReadyP95` |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Native NR DLSS 6X | Downgrade level | 292.7 / 292.8 | **100.3 / 100.2** | 192.4 / 192.6 | **0 / 0** | 33 / 35 | 23.75 / 23.76 |
| | downgrade | 283.1 / 279.2 | **100.3 / 100.2** | 182.8 / 179.0 | **0 / 0** | **0 / 0** | 23.33 / 23.09 |
| True super resolution NR DLSS 6X | Downgrade level | 157.2 / 159.8 | **100.7 / 100.8** | 58.4 / 59.0 | **0 / 0** | 141 / 159 | 25.65 / 25.45 |
| | downgrade | 148.5 / 148.1 | **100.7 / 100.8** | 47.8 / 47.4 | **0 / 0** | **83 / 98** | **22.61 / 22.77** |

A 100 Hz panel can only light up about 100 different frames per second. Two configurations `displayed` exactly the same,
`refreshesWithoutNewFrame` All are 0. **Downgrade less submissions by about 10 pictures/s, all falling
`notDisplayed` , it will not be displayed originally. **Using the number of submitted frames to judge the quality is equivalent to getting one with an oversupply of about 3 times.
Using numbers as an indicator of perception will inevitably lead to wrong conclusions.

Re-judged according to the present caliber, downgrading is not bad in every visible indicator, but two are better:
Long interval 34→0 (native), 150→90 (true super resolution),`gpuReadyP95` True super resolution is down to about 3 ms.

### deal with

- **Reduced returns to default enabled**,`VEYRA_TEST_FG_NO_REDUCED=1` Can still be turned off for A/B.
- §3g’s accounting fix **reserved**: it fixes a real bug (the downgraded group is treated as a warmup, and the basic time-consuming is not included in the cost model).
  and makes true super resolution 6X the second-by-second jitter from `sd=15.99` down to `5.48`, minimum second 67→128.
- **No logic has been added to limit the speed according to the monitor refresh rate, and it will not be added. ** Considered "downgrade only if commit exceeds refresh rate",
  Rejected: Super refresh rate submission is not a pure waste (the more frequently you submit under flipping and discarding, the newer the picture you will get with each refresh),
  And the refresh rate will be invalid under VRR, screen change, mode change, and multiple monitors, which will cause implicit rules that the behavior changes with the monitor.
- Confirm that the software ** does not exist ** and is limited by refresh rate:`displayRefreshHz_` The entire code is read and written by only one getter
  Log, does not participate in any judgment; Present is used `syncInterval=0` + `ALLOW_TEARING`. Measured on 100 Hz panel
  292 commits per second is direct evidence.

### Lessons (written for follow-up)

**Always use the present caliber to judge frame generation income**:`displayed`, `refreshesWithoutNewFrame`, frame interval distribution.
Number of frames submitted (`traceSubmitPerSec`, `displaySubmits`) can only be used to determine whether the pipeline is working,
It is irrelevant to the look and feel when the commit rate is higher than the refresh rate. This round, the wrong criteria were used twice (§3, §3e/§3g),
The first time was a cross-time comparison, the second time was a caliber error, and both times have been overturned.

## 3i. Final frame rate rendering stability report (delivery build after restoring default)

`b11/stability/`, 30 s for each of the 5 working conditions, full screen, 100 Hz panel.`presents`/`displayed` from
DXGI `GetFrameStatistics`, take the average value in increments of seconds;`pres/s` and `sd`/`min`/`max` submitted for software
Second-by-second distribution;`gaps>16.7ms` The number of times the software commits are separated by more than one frame (16.67 ms).

| Working conditions | Submit/s | sd second by second | lowest seconds | **actual display/s** | **missing frame refresh/s** | Submission interval>16.7ms | Present blocks p50 | mistake |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Native NR DLSS 2X | 121.2 | 1.31 | 117 | **100.4** | **0** | **0** | 0.19 | 0 |
| Native NR DLSS 6X | 276.0 | 7.23 | 264 | **100.4** | **0** | **0** | 0.18 | 0 |
| True super resolution NR DLSS 6X | 149.1 | 3.97 | 138 | **100.6** | **0** | 104 | 0.19 | 0 |
| Native NR XeSS 4X | 60.8 | 0.60 | 59 | **101.1** | **0** | 400 | 0.70 | 0 |
| True super resolution NR XeSS 4X | 50.9 | 0.40 | 49 | **101.0** | **0** | 744 | 13.35 | 0 |

**Core conclusion: five working conditions `refreshesWithoutNewFrame` All are 0,`displayed` all in
100.4–101.1, that is, every time the panel is refreshed, a new picture is obtained, and no refresh fails. **

Two points of interpretation to avoid subsequent misinterpretations:

- **The "commit interval >16.7ms" in the two lines of XeSS cannot be understood literally. ** XeSS generates frames by the provider in its own thread
  directly present without going through the software's present count, so the software side only submits 51-61 times per second, and the interval is inherently
  16–20 ms. The evidence is in these two lines `displayed`(101.1 / 101.0) **Higher than** `presents` (60.7 / 51.0)
  and `notDisplayed` Is 0 - the extra frames are the provider's own present frames. This column is only meaningful for DLSS three rows.
- **The three lines of DLSS are the real submission uniformity**: 2X and native 6X are both 0 long intervals; true super resolution 6X is 104 times,
  Corresponding to the 83–98 interval after degradation is turned on in §3h, it is significantly less than the 141–159 when it is turned off.

Delivered build SHA256 top 16 `1EB4288CBF1CF701`. 

## 3j. Major correction: the display-stats indicator is wrong, and all present conclusions in §3h/§3i have been withdrawn.

### What's wrong

`PresentSink::sampleFrameStatistics` Bundle `delta.displayed` Got it
`DXGI_FRAME_STATISTICS::PresentRefreshCount` increment. This field is "The last commit shown fell on
"Number of times to refresh" is a **refresh sequence number**, and its increment per second is always equal to the refresh rate, regardless of how many frames are displayed.
So derived `notDisplayed = presents - displayed` and
`refreshesWithoutNewFrame = refreshes - displayed` It must be close to 0 structurally.

The flaw is actually always in the data: when frame generation is not enabled `presents=60.7` and `displayed=101.18`, 
Showing more than submitting is physically impossible. Previously, when I saw the same phenomenon in two lines of XeSS, it was incorrectly interpreted as
"The provider himself presents", this explanation is not valid.

### It would also be wrong to use PresentCount instead.

First `displayed` Change to `DXGI_FRAME_STATISTICS::PresentCount`, actual measurement (`b15/`): 

```
refreshHz=100.000 presents=273 displayed=273 refreshes=100 displayedRefreshDelta=100
```

`PresentCount` is incremented by the number of our own Present calls (273), and both refresh counters are equal to
refresh rate(100). **On the swap chain with "VSync Off + Allow Tear + Flip Drop",
`GetFrameStatistics` No field or combination of fields can give "how many frames the panel actually displayed"**--
A refresh in the tearing state may display the splicing of multiple frames, and the "number of frames displayed" itself is not a well-defined quantity.

### final processing

The log is changed to report only raw counts and its limitations are stated, and two derived pseudo-indicators are deleted:

```
display-stats] refreshHz presentCalls dxgiPresentCount refreshes presentRefreshDelta backend
(These counters do not reflect how many frames the panel actually displayed; measuring scan output requires PresentMon)
```

`scripts/acceptance/fg-independent-ab.py` Synchronously compatible with old and new field names.

### Conclusion of withdrawal

- **§3h All withdrawn**: Its core argument "two configurations" `displayed` same,`refreshesWithoutNewFrame`
  "all 0" comes from an error metric and does not hold. So "Reduced is equal or better on present caliber" is not supported by evidence**.
- **The "actual display/s" and "missing frame refresh/s" columns in §3i are invalid**, and the remaining columns of the table (submit/s, second-by-second sd,
  Minimum seconds, commit interval, Present blocking) from own trace, still valid.
- **§3e / §3g Judgments based on the number of submitted frames are back to being the only caliber with data support**, but they themselves are only
  Measuring the submission side of software is not equal to the perception.

That is: **There is currently no credible conclusion on whether the Reduced path will make money or lose money**. The default value remains on (status quo),
Don't change it because of a disproven argument; a PresentMon or equivalent scan-out measurement is necessary before any conclusion can be made.

### lesson

The third criterion error in this round: first comparing across time periods (§3c.1 overturning §3), and then using the number of submitted frames as the look and feel
(§3h overturns §3e/§3g), now it is the indicator definition itself that is wrong (this section overturns §3h).
**A new hard rule is added: before any new indicator is used for judgment, a "physical impossibility" check must be done**--
In this example, both "Display Frames > Submit Frames" and "100 Hz panel showing 270 frames/s" should be stopped the first time they appear.

## 3k. Frame sync redesign (tag `checkpoint/pre-pacing-redesign-20260922` rise)

### Why redo

Users reported that "frame synchronization is useless". After adding the smoke switch, perform 2 rounds of actual measurements alternately in the same period (`b13/pacing-ab/`), 
There is no measurable difference in throughput, SD per second, and media clock deviation among the three modes. However, it is slightly worse after SD per second is turned on.
(DLSS 4X: Off 3.30–3.55, On 3.44–4.79). The setting does take effect (`effective=true/2/0`), 
It’s the design itself that doesn’t do anything:

- **Uniform presentation is a no-op**: File playback presentation is accurate to within 0.8 ms of media time, with natural output spacing
  (2.72 ms in the 6X group) is already close to the target (2.78 ms), and adding the lower limit doesn't change anything.
- **Reflex returns to low queuing as soon as frame generation is started**. Low queuing only changes the DXGI queue depth from 3 to 1.
- **The entire function is disabled** under XeSS/FSR, leaving only vsync passthrough.
- **Output frame limiting only discards calculated frames when rendering**, GPU white calculation: native 6X generated per second on a 100 Hz screen
  ~5670 frames (30 s), commit ~262/s, panel can display up to 100.

### change

1. **The output upper limit is connected back to the frame generation generation** (core). according to `ceil (upper limit/source frame rate)` Launch the required magnification,
   `clamp(needed, 2, user magnification)`, it only goes down but not up. 100 Hz with 60 fps source → 2X.
   downshift through existing `snapshot_.previewFgMultiplier` reflected in the interface.
2. **Remove mode selector**.`PacingMode` enum with `mode` The field is retained but no longer participates in any judgment
   (The field layout of the saved settings is not moved);`enabled` The semantics are narrowed to "low latency queue".
3. **Speed limiter changed to absolute time grid**. It turns out that "last actual commit + interval" is used, and jitter accumulates into drift one by one.
4. **XeSS/FSR is grayed out**. Added engine side `presentationProviderOwned` Boolean quantity for UI judgment,
   Does not rely on parsing Chinese status strings.
5. **Controls reorganized into three separate**: low latency queue (checkbox 240), display synchronization (242),
   Output upper limit (243+244). Delete 241, the three items will no longer gray out each other. The state string changes to three stages.
6. The smoke switch is changed to `--smoke-pacing off|lowlatency` with new `--smoke-output-cap <fps|display>`; 
   `ui-frame-pacing.py` Synchronously remove dependence on 241.

### Actual measurement: The output upper limit really saves GPU (`b18/cap-ab/`, 2 rounds each in alternating periods at the same time)

| Working conditions | Configuration | Generated frames | Actual magnification | Submit/s | GPU | Power consumption |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Native NR DLSS 6X | Upper limit off | 5636 / 5540 | 4.42 | 263.9 / 261.1 | 88.5% / 89.7% | 221.3 / 226.5 W |
| | follow monitor | **1659 / 1650** | **2.0** | **100.0 / 100.0** | **62.7% / 62.4%** | **174.3 / 175.8 W** |
| True super resolution NR DLSS 6X | Upper limit off | 2190 / 2126 | 2.24 | 139.5 / 136.3 | 92.0% / 92.2% | 237.5 / 238.5 W |
| | follow monitor | 1621 / 1621 | 1.92 | 100.0 / 100.0 | 90.5% / 90.6% | 233.6 / 234.3 W |

- **Big gain for native 6X**: −71% frames generated, −27% GPU, **power consumption −47 W (−21%)**.
- **True super resolution 6X small gain**: power consumption −4 W (−2%). The bottleneck of this file is super resolution and denoising, and frame generation accounts for a small proportion.
  And it has only reached 2.24 times, and there is limited space to reduce it to 1.92 times. **Do not promise users power savings based on raw numbers. **

### Speed limiter drift (before and after changing the absolute grid)

| Working conditions | Submit before change/s | Submit after modification/s |
| --- | ---: | ---: |
| Native 6X + follow monitor | 97.36 / 97.33 | **100.0 / 100.0** |
| True super resolution 6X + follow monitor | 95.66 / 95.66 | **100.0 / 100.0** |

Before the change, the refresh rate was lower than 100 Hz, which meant that there were 2–4 refreshes per second and no new frames could be obtained; after the change, all four rounds fell exactly within the upper limit.

### threshold

scheduler 127, fix contract 205, FG renders D3D12 errors=0 and 0 ERROR, backend-switch 16 PASS 0 ERROR.
All working conditions `errorLines=0`. 

### Unaccepted items (marked truthfully)

- **Low latency queue** The impact of queuing delay on "submit to scan output" cannot be measured on this machine and requires PresentMon
  or external measurement equipment. **No conclusion is given for this item. **
- **Subjective fluency after downshifting**: 71% fewer frames are generated, and the numerical submission rate still reaches 100/s.
  However, whether the reduction from 6X to 2X is acceptable to the naked eye must be judged by the user.
- The default value has not been changed: the output upper limit is turned off by default and only takes effect when the user explicitly turns it on.

## 4. Reasons for not doing the item and next steps

- **C3/C4/Delay 3b (capture triple buffer, off-lock copy, write-through upload heap)**: Need to restructure mailbox ownership
  (driver write/copy/owner read third party), and coexists with the D3D12VA hardware path; the changes are large and the real card needs to be returned.
  Don’t make any rash advances this round. It is recommended to batch it separately, and the actual card A/B is the threshold.
- **B5 (hardware decoding rollback midway)**: It is necessary to save the position, restart software decoding, seek to return to the position and trigger a history reset; a separate batch.
- **Delay 2 (owner wake-up event)**:`waitLive` and `LiveGpuScheduler` The wakeAt binding is changed to
  `WaitForMultipleObjects` Requires capture source to expose event handle; does this with C3.
- **Delay 1 (Professional mode Composed measurement)**: Requires PresentMon permission or user real screen, please use it during long measurement
  Compare full screen and professional mode `display-stats`. 
- **Batch 7/8 has been made up** C3, C4, Delay 2, Delay 3b (bounded), B5, C7, A4/A5, E5, E6, C9, B1 (bounded).
- **Batch 9 Closing**: The full version of B1 is implemented with explicit capture; it is determined not to be implemented after delaying 4% of the actual measured income of the full version of 3b (see §3d);
  Latency 1 There is no difference between measured pro and fullscreen.
- **Still not done yet**: Confirmation of Composed vs independent flip (requires PresentMon permission);
  `tools/fsr*_probe` Relative paths under worktree are invalid.

## 5. Withdrawal of records

- A2 (upload fence moved forward): 49 cross-queue barrier errors, withdrawn, the reason has been written in the code comments.
- B6 (delete `recovering()`): Single test use, withdrawn.
- D4 original plan (drawer moved to the right): 720 px still overlaps, change the screenshot button into a vertical column.

## 6. Please see the user long test

1. `b3456/ab-final` Whether the benefits are reproduced in 120 s and real card; focus on XeSS native 4X Present blocking
   and zero-length gaps for DLSS 6X. NOTE §3c.1: 0.73 ms for native XeSS 4X only during 87% of GPU average
   appears, and then stabilizes at 11–12 ms; for long-term testing, please record the NVML GPU average and `gpuReadyP95` Watch together.
1c. The 9th batch of matrices has falsified the "slowing down" of the 8th batch (§3d). Please use the 6/9th batch of values as the benchmark for long-term testing.
1b. Newly added in the 8th batch: whether the compressed capture (MJPEG) long-play memory is stable; no FG 1440p60 real card 120 s is used
   `test-capture-version-comparison.ps1` control `app-b6/veyra.exe` and `app/veyra.exe`. 
2. Subtitle shortcut keys, failure reason toast, narrow window screenshot button position, and pop-up drop-down no longer close automatically.
3. Drag the border, middle-drag to zoom (when subtitles are on), and scroll the diagnostic panel.
4. Whether the headset will be restored within 1 s when unplugging or plugging in the headset during playback.
5. If it crashes during the long test,`logs/` It should be `veyra-crash-*.dmp` And the end of the log is complete.
