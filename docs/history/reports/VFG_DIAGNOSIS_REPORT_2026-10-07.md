# VFG real GTA6 gear review (2026-10-07)

Conclusion: Replicate user feedback. Medium only achieves 2X standard in this native material; the average GPU time consumption is lower than the source frame budget, and there is no guarantee that frame interpolation can be submitted in time according to the output interval. There are two independent problems: generation and present share the CPU owner, causing ready frames to miss the deadline; after downshifting, the performance ball only reflects the actual reduced work and cannot represent the margin of the request rate. High high magnification also has insufficient real calculation cost and recovery retry spike. **This round is only for troubleshooting, and the product implementation has not been modified or optimization has been declared completed. **

## Identity, conditions and caliber

- Source code starting point `af5bfc3a66afce3047868229a3070a91c0fc9c22`, independent branch `codex/vfg-diagnosis-20261007`;Does not change the desktop, main, or other working trees.
- Use official 2.0.5 NVIDIA package original EXE, SHA256 `acd49a23074b58ec9698d260d63b2d5a59a640627e09a9b83f0127ae47ebb936`. The private copy only adds QML automatic settings and observation loaders, no C++/shader/DLL modifications, and no recompilation. VFG SDK 1.3.0 / nvidia-vfx 0.2.0.0, comes with five DLLs and checks SHA256 according to the original manifest.
- RTX5070 12GB / driver 616.56; GPU Normal, log `requested=2 actual=2`;Independent rendering queue Priority0. Window 1280×800, Auto synchronization, frame limit, strict first frame access. Maintain its own PID window in the foreground every second; when the native video sub-window gets focus, the main QML `active=false` Cannot be used to determine the background.
- original film `E:/Ai/Knowledge/Xiao Qijie/GTAVI_An_Extended_Look_4K_Native.mp4`, this round of ffprobe: 3840×2160, H.264, 30/1fps, BT.709, 1608.066667 seconds. 14115273308 bytes, mtimeNs1789034773254693400, consistent with the existing complete hash receipt; reuses the existing SHA256 `93db61292353f19aaf6bfa2fbd3a094d1140300785ab2d93b0c06aa7881f8b3f`, **The entire 14GB film was not rehashed in this round**.
- NR original runtime3, SHA256 `E16BCF15E16E13F527491CDF7845B2FE6521A738D8F7C9C721866A8496E1FC8E`;Single layer internal 1080p, style 0, intensity 1, zero motion, control/anti-flash. SR, HDR, Color Off, mute audio but retain normal media clock. **VFG still runs at final 3840×2160**, 1080p is limited to NR internal inference size only.
- 21 groups of quality × magnification, fixed from the same starting position of the original film, independent process serialization; about 5 seconds of warm-up and then observation for 20 seconds, each group of 20-21 1Hz samples, a single process of about 30-40 seconds. No pressure/competition for GPU load or driver or display settings modifications.
- The FPS in the table below is the median application presentation submission reading per second within the observation window, not the physical display FPS, ETW PresentMode, or screen latency. The time consumption is the median of the average value of completed work per second; CPU P95 is the median of the log rolling window P95, and cannot be called the combined P95 of the entire segment. script `passed` It only means that the sampling/backend/exit contract is passed, **it does not mean that the rate performance reaches the standard**.

## All gear results

| magnification | 30fps source target | Low actual submitted fps | Medium actual submission fps | High actual submitted fps |
| --- | ---: | ---: | ---: | ---: |
| 2X | 60 | 60 | 60 | 37 |
| 3X | 90 | 90 | 82 | 30 |
| 4X | 120 | 112 | 84 | 30 |
| 5X | 150 | 123 | 74 | 33 |
| 6X | 180 | 130.5 | 57 | 33 |
| 7X | 210 | 131.5 | 34.5 | 32.5 |
| 8X | 240 | 128.5 | 30 | 32 |

Medium8 and High3–8 trigger scheduling downshift; High rate is not the actual continuous completion request rate. Low4 and Medium3 are already below the target. Just because the average FPS is higher than 2X does not mean it is stable and meets the target. There are no full-length movies or long-term acceptance here.

| use case | Enhancement total time taken ms | FG stage ms | GPU usage % | CPU commit rolling P95ms |
| --- | ---: | ---: | ---: | ---: |
| Low3 + NR | 10.48 | 3.77 | 37.7 | 12.55 |
| Medium2 + NR | 11.51 | 4.49 | 39.8 | 13.52 |
| Medium4 + NR | 19.04 | 12.27 | 60.9 | 21.86 |
| High2 + NR | 25.02 | 18.12 | 77.7 | 29.12 |
| High5 + NR (downshift hybrid) | 18.74 | 19.66 | 67.8 | 28.77 |

The FG stage includes CUDA/D3D12 handover and corresponding work, and cannot be called pure model kernel time. The downshift/seed group and the complete group are mixed in the time window. The number of effective samples in each stage is different, and the medians are taken in each column. These medians cannot be added directly. The source frame budget is 33.33ms; the total enhancement time and GPU usage of High5 are both lower than the 70% green ball threshold, but the actual 33fps is far lower than the 150fps target.

## Confirmed reason

### 1. The GPU queue has been separated, and the CPU present will still be occupied by the entire group of generations.

`VideoPresenter::open` An independent queue/fence and 3 command slots have been created for the application frame generation; "opening another GPU queue" cannot be regarded as an unfinished fix.`LiveGpuScheduler`Explicitly require all callbacks to be executed on the graph owner.`EngineController`Called the entire time on the same thread `graph->process`, and then advance the presentation again;`EnhanceGraph`VFG is called one by one until a group of generation work is submitted, and the old group present is not advanced in the middle.

Medium4 has no GPU admission denial, no reduced, no source frame preview skipping, no command-slot CPU fence wait: the entire session `fgEvaluated=2299`, `fgReadyValid=2295`, `fgInvalid=0`, `fgReduced=0`;but `generatedPresented=1355`, `generatedExpiredAfterEval=928`. About 40.4% of the determined valid generated frames expire before present. The original frame is still roughly 30fps, and the media time is roughly twice as fast.

Steady state 18.334 seconds log difference: 550 source frames processed, 1541 rendering submissions, 659 generated frames expired, previewSkipped=0, slotWaits=0. The decoding rolling P95 is about 0.468ms, the Present CPU is about 0.340ms, and the entire CPU group submits the rolling P95 about 21.856ms. 4X should submit a frame every 8.333ms, and the measured submission interval P95 is about 21.752ms.

frame by frame `pacing-sample` The monotonic host time is related to `frame-batch` Log cross-positioning found 569 such long intervals in the observation segment: the next picture in the previous group is ready, but it is covered by the next group of CPU processing for more than 80% of the present interval. Specific example: The next picture belongs to batch177 and has been observed 14.264ms before the start of batch178 processing; batch178 is processed for about 18.047ms, and there is 19.119ms between the two presentations. The PTS goes from 5833.333 directly to 5850ms. The candidates in the middle 5841.667ms were not presented in time.

The starting point of CPU processing comes from the monotonic host original record, and the end point is mapped with UTC millisecond logs. There is a quantization error of about milliseconds in the approximate interval; it cannot be used to claim microsecond accuracy. But the difference between 19ms blocking and 8.33ms target interval, and independent `graphSubmitP95Ms` The conclusion is consistent with the expired count. ** It has been confirmed that blocking occurs during the entire group of processes/commits. It has not been measured by individual SDK calls. It is impossible to say which NvVFX/CUDA API is waiting internally. ** Although the product is passed on `NvVFX_Run(effect,1)`, this flag still cannot be regarded as actual measurement proof that the CPU must return immediately.

### 2. The performance ball represents the actual overhead and cannot determine whether the requested rate can be presented on time.

QML three balls are used separately `chainTotalMs/stageBudgetMs`, the busiest GPU engine in the system is occupied, use it again `chainTotalMs/stageBudgetMs`. The third "budget" ball does not use the actual output achievement rate; the CPU entire set of commit intervals and expired generated frames do not enter these three color conditions.

Medium4: 19.04/33.33=57.1%, GPU 60.9%, three balls can be all green, but the submission is only 84/120fps. High5: 18.74/33.33=56.2%, GPU 67.8%, also all green, actual only 33/150fps; the reason includes a large amount of reduced/seed/skip, the measurement is the result of less work. It only takes 18.74ms to infer the complete High5 from this set of green balls.

The existing running status has a prompt of "output not up to standard/scheduling downshift", which does not mean that failure is not reported at all; the problem is that the semantics of the ball can easily be understood as a rate capacity assessment.

### 3. In addition to the insufficient calculation of High high magnification, recovery detection will create additional spikes.

The single FG stage of High2 is about 18.12ms, and that of Medium2 is about 4.49ms; the complete High5 must generate 4 intermediate frames, which cannot be replaced by single or downshift group costs.

High5 session `fgCandidate=3056`, `fgSkippedBeforeEval=2577`, `fgReduced=352`, `fgReadyValid=428`, the generated frame actually renders 81 and expires 347. Log full cost prediction jumps between 7.578–79.798ms.`FgRecoveryBudget::predicted` After the complete FG sample has not been updated for more than 2 seconds, use `value_or(0)` Combine the base cost; the reduced group is not allowed to update the full FG cost, so the expensive full group will be released again at the approximate base cost. Example: source711 predicts admission at 7.883ms, source712 predicts admission at 76.326ms and rejects it again. The average value of a certain second in the High8 FG stage reached 123.31ms.

This explains the recovery swing of "low load for a while, sudden long pause, and then downshifting", which is a changeable scheduling problem; but it cannot be claimed that 4K High5/8 has a complete real-time computing margin on the 5070. Simply relaxing the expiration threshold will retain older graphs and increase latency without eliminating computation or CPU blocking.

## Controlled experiment

- Medium4 + NR, Auto→Manual allows tearing: 84fps for both groups, 19.04→18.92ms; this phenomenon is not caused by waiting for vertical synchronization.
- Medium4, turn off NR: 84→113fps, total time 19.04→12.35ms, still lower than the 120 target. Explain that reducing base processing can alleviate, but not eliminate, pacing issues during the entire set of VFG submissions.
- High2, turn off NR: 37→58fps, the FG stage is about 18.10ms, and there are still samples that do not meet the standard. NR overhead reduction cannot be used to pretend that the VFG itself is optimized.
- Medium4 + NR, turn off frame-by-frame detailed logging: still 84fps, total time consuming 19.04→19.02ms; detailed logging overhead is not the dominant reason for dropped frames this time.

## Optimization sequence and acceptance conditions

1. First use the segmented CPU timing that can be turned off to locate the blocking of SetImage/SetU32/NvVFX_Run and CUDA handover calls. Compare and verify with the official sample: the input binding and unchanged magnification of the same pair do not need to be set repeatedly for each subframe; now the FrameMultiplier is reset for each subframe, and the document stipulates that this setting resets the FrameIndex/Timestep. **There is no A/B evidence to prove that these repeated settings cause cache failure, and we cannot directly claim that deleting them will speed up the cache. **
2. If SDK submission will still occupy the owner for a long time, decouple the time-consuming submission from PTS present, or use safe segmented collaboration to advance. There is already independent rendering GPU queue reservation. Maintain capacity caps, cross-thread ownership, producer/consumer fences, failure signals, batch leases, and seek/reset/exit sequences; you cannot fake compliance by expanding the queue, dropping source frames, or stretching the audio timeline.
3. Correct the recovery detection after the complete gear cost expires: the unknown cost should be explicitly marked as unknown, retain interpretable history/single subframe information and retry in a controlled manner to avoid recalculating the complete FG to 0 in each round. You can't simply save a high cost forever so that downshifting never resumes.
4. The performance display also gives the request magnification, actual output achievement rate and downshift/expiration reasons; the third ball can restore the output achievement rate semantics. The current load budget can continue to be displayed, but it cannot replace the judgment of compliance.
5. Use the same original file, EXE/runtime identity and private configuration A/B. The primary goal is to reduce ready frame expiration, improve commit interval and actual FPS for Medium3/4; High2 also needs to be reviewed. High full magnification must pass the real budget separately, High4/8 stability is not promised in advance.

Official information: [VFG 1.3.0](https://docs.nvidia.com/maxine/vfx/1.3.0/Filters/VideoFrameGeneration.html), [Fixed official sample](https://github.com/NVIDIA-Maxine/VFX-SDK-Samples/blob/52011f89c1741d06b40ea312af1f20be8be9ec62/apps/VideoFrameGenerationEffectApp/VideoFrameGenerationEffectApp.cpp). Each run only generates one intermediate frame, and the magnification M requires M-1 times. VFG only supports batch size 1; the batch optimization of other VFX filters is not applied to VFG. There is no download, replacement or modification of the runtime library in this round.

## Review and product

The source code only adds this report, plan and measurement/analysis script, and finally adds WORKLOG. Order:`python -B scripts/acceptance/vfg-diagnosis.py prepare`; `case medium2-nr --quality 1 --multiplier 2`; `case medium4-nr --quality 1 --multiplier 4`; `case medium4-nr-tearing --quality 1 --multiplier 4 --tearing`; `matrix`;Contrast `case medium4-no-nr --quality 1 --multiplier 4 --no-nr`, `case high2-no-nr --quality 2 --multiplier 2 --no-nr`, `case medium4-nr-quiet --quality 1 --multiplier 4 --no-verbose`; `python -B scripts/acceptance/vfg-diagnosis-report.py`; `audit`, Python AST, `git diff --check`. 

Log/JSON:`E:/项目/Veyra/logs/vfg-diagnosis-20261007/<case>/`; Summary `analysis.json`;Private app/profile:`tests/vfg-diagnosis-20261007/`;Subprocess TEMP/TMP/CUDA cache:`tmp/vfg-diagnosis-20261007/`;Original identity with other work-tree dirty changes baseline:`archives/vfg-diagnosis-20261007/start.json`. Keep a copy of the private app and necessary configurations and logs for subsequent optimization and retesting, without generating additional delivery packages or deleting other task files.

Early failure of the script is retained faithfully: prepare first encoding name`utf8-sig`Invalid, repair`utf-8-sig`After the execution was successful, the baseline/app had not been created when it failed; for the first time, the analysis assumed that each admission log has admittedPairs and KeyError, and the correction was to read according to the actual fields; then the problem of repeated fields covering the real fields in the same line of explanation text was corrected, the actual value that appeared for the first time was uniformly retained, and the JSON was recalculated and analyzed. No product abnormalities occurred, and failed measurements were not used as evidence of passing. The final verification of 21 sets of main matrices and 4 sets of comparisons, and the original package/other working tree preservation results are in the final receipt.

No merge/push/Release/shutdown. Other graphics cards/drivers, full screen, real capture/streaming, full movie stability or physical display delay were not tested; this round of conclusions is limited to the above 4K file playback conditions. Self-examination is not independent reviewer acceptance.
