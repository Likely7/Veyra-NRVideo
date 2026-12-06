# VFG continues to optimize: scheduling costs and severe overload recovery

Status: Local VFG directional acceptance passed; local candidate `2.0.6-vfg-next`. Officially 2.0.6, main and other working trees remain as is. Final package audit and ZIP cold start with `E:/项目/Veyra/verify/vfg-next-20261007/final-check.json` shall prevail.

Two VFG file playback scheduling modifications are retained in this round: the downshift group estimates the queuing cost based on the actual frame interpolation; after the full group cost expires, a well-founded estimate is retained in severe overload scenarios to reduce blind retries. The software submission frame rate of high-end 3X has been improved; the high-end 8X request, which is seriously over budget, can output the existing 2X fallback more continuously, but there are still late retests and cannot be regarded as achieving full 8X.

## Conditions and statistical methods

- RTX 5070 / 12GB, driver 616.56; GPU priority requested=2, actual=2 (normal), rendering queue priority 0.
- original film `E:/Ai/Knowledge/Xiao Qijie/GTAVI_An_Extended_Look_4K_Native.mp4`, 4K30; the identity of the original film has been verified SHA256 `93db61292353f19aaf6bfa2fbd3a094d1140300785ab2d93b0c06aa7881f8b3f`, size 14115273308 bytes, mtimeNs 1789034773254693400.
- Original NVIDIA NR, single-layer internal 1920×1080, intensity 1, style 0, zero motion; automatic picture control/SR/HDR/color correction off. VFG input and output are still native 3840×2160.
- The same candidate EXE, independently configured, window 1280×800, Auto synchronization, output frame limit turned off. Observe for 20 or 40 seconds after 5 seconds warm-up; GPU test serial, no build or competing GPU load during performance observation.
- Frame rate is the median software Present reading per second, not average frame rate, physical scan output, or end-to-end latency. Expired frame interpolation, preview jump source by observation segment `player-timing` The first and last difference statistics of the cumulative amount; this does not include the warm-up phase.
- The control switch is only set for the test subprocess:`VEYRA_TEST_VFG_FULL_REDUCED_QUEUE_COST=1` Restore old queue estimates,`VEYRA_TEST_VFG_NO_OVERLOAD_ESTIMATE=1` Turn off new severe overload protection. No user settings or driver modifications.

## Finally compared with EXE

Final EXE SHA256:`c007c7fc9072a6114eb2479b1880b65f5386a5fd445e6c58513faf3c1328a2b2`. Production code submission `ba38f7e`; In the future, only the acceptance scripts and documents will be sorted out, and the final build/archive submission will be shown in the package list.

| Gear level/request magnification | observe | Old strategy submission FPS | New strategy submission FPS | Observe segment expiration frame interpolation: old → new | Observation segment preview jump source: old→new |
| --- | --- | ---: | ---: | ---: | ---: |
| High/3X | 20 seconds | 70 | 74 | 4→7 | 0→0 |
| High/8X | 40 seconds | 37 | 60 | 215→38 | 36→16 |
| Medium / 8X | 20 seconds | 209 | 216 | 10→6 | 0→0 |
| Medium / 7X, old first then new | 40 seconds | 200 | 210 | 10→2 | 0→0 |
| Medium / 7X, new first then old | 40 seconds | 200 | 202.5 | 19→20 | 0→0 |

High-grade 3X final comparison is about +5.7%; previous adjacent comparisons are 69→73, 69→74.5, 69→75, an increase of about 5.8%–8.7%. Mainly reduce ineffective warm-up: final whole round `fgWarmup` Decreased from 144 to 2, and the effective generated frame present for the whole round increased from 1012 to 1095. These two round counts include warm-up and cannot be mixed as table observation segment data. The final high-end 3X's expiration count increased slightly, and one cannot claim that all lateness metrics dropped.

The two rounds of mid-range 8X are 208.5→216 and 209→216 respectively, about +3.4%–3.6%, and the model FG time consumption does not decrease significantly. The mid-range 7X short test once showed 210 → 200, and then the two groups were lengthened and the order was exchanged without repeated decline; this gear fluctuates greatly, and no definite improvement commitment is given.

On high-end 8X requests, most input pairs are still downscaled to 2X: the 30fps source outputs about 60fps, not 240fps. In the final 40-second comparison, the expired frame interpolation was reduced by approximately 82.3% and the preview jump source was reduced by approximately 55.6%; the window median of the software's absolute entry deviation P95 ranged from 33.083ms to 0.521ms. This is a software timing deviation that does not translate into screen latency reduction. A 30-second remeasurement may still cause a delay and source jump, and does not eliminate all stutter.

The final normal load anchor point: low-range 8X=240fps, mid-range 4X=120fps, high-range 2X=60fps; the observation segment preview jump source is all 0. Low 8X / Medium 4X / High 2X expired frame interpolation 3 / 1 / 0 respectively.

## Two reasons and implementation

1. `pendingCompletions` VFG groups that have been downgraded to 2X and only perform frame interpolation once will still be billed at the full requested magnification. Now use base + measured Fg1 GPU P95, and use the original complete estimate as the upper bound. Missing, illegal, multiple executions or historical warm-ups of measurements retain original estimates; only works on VFG.
2. After the full FG cost expires in two seconds, the original budget is returned to base. High-end 8X takes about 115ms for a full set of FGs, while the source interval is about 33.3ms; cost misses repeatedly trigger retries for the full set, causing lateness, discarding, and history recovery. New VFG-specific estimates are only additionally rejected if the full cost is missing, not warmed up, and the full set of estimates exceeds the two-source interval; retains the scale corrected for the current first GPU time and does not falsify new GPU measurements. There will be no additional interception when the first admission is more than 20% faster than the reference; the original admission must still pass.

Source/history/settings reset clears the relationship; the new complete group actually updates the relationship. In order to prevent a subsequent frame interpolation exception and the first frame being unchanged, causing a permanent downgrade, a complete retest can be scheduled at most once every 30 seconds, and must pass the original admission; reservations must be made before submission to prevent multiple asynchronous groups from retrying at the same time. No modification deadlines, graces, models, resolutions, shaders, sharing `FgRecoveryBudget` or other frame generation backend.

The performance ball for high-end 8X reflects actual 2X work after downshifting; it shows headroom and does not represent the remaining time to accommodate seven high-end inferences. This round of improved scheduling and invalidation did not make inference on the NVIDIA model itself any faster.

## Attempts to withdraw and adversarial review

- Only one producer-dependent experiment is performed on the same input pair. With EXE, high 3X=68/68.5, medium 8X=210/210, medium 6X=180/180fps, there is no confirmed benefit.`VfgBackend.cpp` The official baseline original bytes have been restored; experimental submission `ff8fdf4` and `tests/vfg-next-20261007/bin/producer-v1` Leave a certificate.
- Native SDK 1.3 After correctly creating the CUDA context,`CudaGraph` Get/Set both return -5, CUDA graph is not enabled. [Official parameter description](https://docs.nvidia.com/maxine/vfx/latest/API/Reference/TypeDefinitions.html)Explain that this ability depends on specific effects; [VFG official interface](https://docs.nvidia.com/maxine/vfx/latest/Filters/VideoFrameGeneration.html)Still used to generate one output per call. There is no SDK to download or replace.
- The first version of Severe Overload is estimated to get 60fps at 20/40 seconds, expiration and jump source are both 0, but lacks low-frequency recovery detection, may be locked for a long time by an anomaly cost, and this version is not delivered. Finally, a 30-second retest was added and all main controls were re-run; the late results of the first version of 0 were not used as the final version.

## Acceptance and evidence

- `overload-v2` Build successful; VFG settings, budget bounds, unknown measurements, reset, and frequency limit detection: 353 checks, 0 failures.
- `final-matrix.json`: 13 final normal playback cases, all exited normally, enhanced continued to be enabled, configuration was not rolled back, and no errors; all 3 quality files were covered.
- `final-native-720-sync`, `final-native-720-async`, `final-native-4k-async`: 1033 checks each, 0 failed, 8/10-bit, 3 quality × 2X–8X, cut mirror, same address update, reverse parity, midway index, duplicate slots, and no CPU drain update passed. The pixel-by-pixel hash of each 42 groups/168 images output is consistent with the corresponding baseline; the 720p two are compared with the official 2.0.6 baseline of this round, and the 4K is compared with the previously verified 4K records of the same model/implementation. 4K test 117.937 seconds.
- `final-lifecycle`: Actual GUI 2X–8X/three-quality hot switching, VFG 8X↔DLSS 6X, pause/seek/resize, full-screen round trip, list/node preset and restart, missing library rollback, injection Run failure to disable enhancement and continue basic playback; all four processes passed. Export worker frozen upscale 8X job producing 64fps at 240fps.
- `final-exports`: 21 720p triple quality × seven magnifications, one native 4K NR+VFG 4X, cancellation and missing library boundaries, a total of 24 cases passed; 22 successful exports all checked HEVC, 8× magnification frame number, strictly incremental CFR PTS and duration, using the actual shared image/D3D12 NVENC. 4K NR+VFG4 has 8 source frames, 21 frame interpolation, 3 first frame hold, and 32 encoded frames; hold is not considered as a new valid frame interpolation.
- `measurements.json` Verified all 587 compilation inputs, production differences only EngineController and two VFG budget headers;`VfgBackend`, DLSS/XeSS/FSR, NR, shader/QML/CMake maintain baseline. The default SDK/DLL/model original bytes, source code Git has no new running components.

All evidence is located in `E:/项目/Veyra/logs/vfg-next-20261007` and `E:/项目/Veyra/verify/vfg-next-20261007`;The source code is located at `E:/项目/Veyra/worktrees/vfg-next-20261007`. The original logs and failure receipts are retained, and no independent reviewer acceptance is claimed.

The first build specified a settings target that did not exist; the first capability probe did not build a CUDA context; two cases of log parsing missed P95 numbers; the first unit command to pre-build the target directory caused the parameter contract exit2; the first version of Low8 overlapped with the re-editing and the subsequent Medium4 triggered the EXE SHA assertion. These were logged in the WORKLOG, retained failed and revalidated with the final serial case.

## Local retesting and boundaries

The complete NVIDIA native candidate is located at `E:/项目/Veyra/test-packages/vfg-next-20261007/Veyra-2.0.6-VFG-next-NVIDIA-win64-portable.zip`, the corresponding source code is in the same directory as SHA256SUMS. Unzip and run `veyra_qml_ui.exe`, use the original GTA video, single-layer original 1080NR, and GPU normal priority to test high-end 3X / mid-range 8X; when you need native high-end 8X, you still need a more abundant GPU budget.

This package is copied independently from the official version 2.0.6, only the EXE is replaced, this description and the new package list are added; the original bytes of QML/shader/runtime components and licenses are retained. ZIP cold start uses an independent E disk configuration, only retains the system PATH, and verifies that the actually loaded Qt/codec comes from the decompressed package; the completion result is as follows `final-check.json` shall prevail.

This round is a short test of this machine; other GPUs, real capture/streaming, HDR content and long-term stability are not replaced by these data. NVIDIA's continued growth in graphics memory has not been investigated or announced to be fixed in this round. Main merge, push, official release and shutdown have not been executed.
