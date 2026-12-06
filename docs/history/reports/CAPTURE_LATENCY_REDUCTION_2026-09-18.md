# capture DLSS paired rendering delay optimization

Status: The historical version of this machine has been compared with parameters, candidate construction and targeted regression have been completed; only about 2ms software delay benefit has been confirmed, occasional long frames have not been resolved, and the candidate does not represent full acceptance. benchmark `410061a`, archive `checkpoint/pre-capture-latency-reduction-20260918`, follow the isolation branch `codex/frame-pacing-20260918`, not merged or published.

## Basis and scope

In the last round of VC-007PRO 4K30 NV12, NR real-time 1080p, DLSS 4X, the measured original frame callback to rendering returned about 42.2ms; the original frame was ready for about 10.1ms, and then waited for about 31.8ms. The old strategy schedules B's target time at the source period plus the underlying GPU cost. The three interpolations of 4X must be between A/B and presented sequentially. B cannot be inserted in front of them in advance to pretend to reduce delay.

This round only optimizes the physical capture's own DLSS rendering phase. Magnification, PTS, image quality, audio, and resource fences preserved; file, export, PS5, and XeSS provider timings unchanged.

## accomplish

Get the statistics of each completed valid batch from existing CPU fence observations `max(ready_i - arrival_B + pts_B - pts_i)`. It is the amount of B delay required to maintain atomic frame intervals; the CPU observations are a conservative upper bound and do not pretend to be GPU timestamps.

Before submitting the next batch, select P95 in the latest second and up to 64 batches, plus a 1ms wake-up margin. Shortening begins after at least 8 valid batches; each batch is shortened by no more than 0.25ms and no more than 1/16 of a subframe interval, and increases are immediately followed by more conservative estimates, at most reverting to the old strategy. There is no reanchoring, hidden scaling down, extra fence waits or dropped frames after the current batch is completed.

Setting changes and explicit draining clear estimation, warm-up/recovery batches are not trained; expired samples are returned to the old strategy, and the old rendering generation does not participate in new estimation. Diagnostic environment variables `VEYRA_TEST_LEGACY_CAPTURE_PHASE` Only used for baseline comparison with the same construction.

## acceptance plan

Single test covers 2X/4X/6X, missing test, slow frame, sample aging, gradual forward and reset. Actually compile the product and test program, first perform a short test, and then fix the real card configuration for 120 seconds each to compare the old/new off mode and low queuing, check the delay, actual submission interval, dropped frames, frame generation limit and incremental delay. Only benefits and rhythm evidence are established simultaneously. All runs were 300 seconds or less.

Product: Build inheritance `E:/项目/Veyra/build/frame-pacing-20260918`;The tests/logs of this round are respectively `E:/项目/Veyra/tests/capture-latency-reduction-20260918`, `E:/项目/Veyra/logs/capture-latency-reduction-20260918`;The temporary directory is inherited `E:/项目/Veyra/tmp/frame-pacing-20260918`. No portable package is generated.

Physical HDMI/card internal/USB and display scanning are not tested; the scene is provided by the current host, and the static main interface cannot be regarded as a quick game acceptance.

## Comparison of real cards of the same construction

Fixed VC-007PRO 3840x2160 30fps NV12, NR internal 1080p, DLSS 4X output 4K, SR off, audio inlet on but output muted, RTX 5070/616.56. Each round is preheated for 10 seconds and then officially sampled for 120 seconds. Window 1280x760, Monitor 2560x1440 / 100Hz, tearing allowed, same as last round. Old/new use the same binary, only the old group sets the process environment variable to bypass phase estimation.

| Metrics, milliseconds | old policy/closed | new policy/closed | New strategy/low queuing |
| --- | ---: | ---: | ---: |
| Call back the original frame to Present and return P50 | 42.439 | 40.233 | 40.057 |
| P95 | 42.788 | 40.857 | 40.427 |
| P99 | 42.930 | 41.557 | 40.737 |
| Max | 43.230 | 42.466 | 41.278 |

The P50 before and after the same mode is reduced by 2.206ms (5.20%); the difference between low queuing and new shutdown is very small and cannot be explained as a universal mode benefit. Three rounds of NR/FG are always activated. In the official window, the newly added capture dropped, FG skipped, FG expired, and command slot wait are all 0. The actual number is about 29.97 callbacks/second and 119.88 Present submissions/second. A 100Hz panel won't display the full 120 frames per second.

The submission intervals P01/P50/P95/P99 of the old/new closed group are 5.424/8.375/10.684/11.118ms and 7.827/8.359/8.716/8.866ms respectively; there is no interval smaller than half the target or larger than 1.5 times the target for the two groups. The P50 of the first/last 30 seconds delay of the new group is 40.248/40.217ms, with no delay accumulation. The observed reduction in interval fluctuations this round cannot be generalized to smoother conditions for all content or machines.

There is still provider warmup/skipping in the warm-up phase. The existing restricted labels are retained for about 0.85 seconds at the beginning of the official window (about 0.7% of the sample). There is no new skip in the official window. The startup label is not hidden or the statistics are cleared.

### Why not save 32ms

Wait about 32ms after the original frame is ready, most of which is the time for A/B frame generation to be arranged in PTS order. The first frame generation already has an independent GPU fence, so there is no need to wait for the second and third frames to be completed. The first frame generation of the newly closed group is ready to observe. The P50 is 13.104ms, and the rendering time is 15.222ms. It takes about 8.34ms for another three segments before reaching the original frame B, which is about 40.23ms. Displaying B directly in advance will destroy the timing and cannot be considered an optimization of the same quality and magnification.

The user requested to keep the capture plan and continue to compare the real 1.4.2beta before adding frame synchronization. Stop the 60fps/MJPEG alternative test and remove the corresponding test entry. The "old strategy" in the above table only turns off phase optimization in the new version and cannot be used as a comparison with historical versions.

## Historical version comparison method

from `checkpoint/pre-frame-pacing-20260918` / `6e69eeb` create `codex/beta-latency-ab-20260918`, workspace `E:/项目/Veyra/worktrees/beta-latency-ab-20260918`. put it `src/`, `include/` with original `Veyra-1.4.2beta-source.zip` In comparison, 220 source code/header files are consistent (only CRLF/LF are unified). The history engine remains unchanged, with only the common sampler and CMake test targets added.

Both versions compile the same `CaptureLatencyComparisonTests.cpp`, reuse the same NR/FG/SR originals with NGX configuration, turn off frame-by-frame detailed logging. 10 seconds warmup per round, officially 120 seconds; fixed VC-007PRO 4K30 NV12, NR internal 1080p, DLSS 4X, SR off, WASAPI capture with output muted, 1280x760 window, 100Hz monitor, sync off by default. Read the timing through the old version of the existing snapshot, sample every 50ms, and only retain the snapshot of the change in the Present count of the original frame. Statistics are **sampled snapshot distribution**, not full frame statistics, nor HDMI to screen.

The three groups are historical beta, new version synchronization is turned off and phase optimization is bypassed, and new version synchronization is turned off and phase optimization is enabled. Finally repeat historical beta to check sequence/load drift. This comparison uses the production engine recompiled from historical source code and does not pretend to be an external end-to-end measurement of the original portable GUI binary.

Historical construction:`E:/项目/Veyra/build/beta-latency-ab-20260918`;evidence:`E:/项目/Veyra/tests/beta-latency-ab-20260918`;temporary:`E:/项目/Veyra/tmp/beta-latency-ab-20260918`;The build log is still in this round `logs/capture-latency-reduction-20260918`. The first launch is missing the PresentBlit shader dependencies and local NGX configuration of the new test target, and evidence of failure remains in `beta120`; Complete the test target dependencies and configuration and then restart. Failure to start will not participate in the official results.

### execute command

Execute in the history workspace:

```powershell
./scripts/build-isolated.ps1 -Root. -BuildDirectory E:/项目/Veyra/build/beta-latency-ab-20260918 -DependencyCache E:/项目/Veyra/build/frame-pacing-20260918/CMakeCache.txt -TempDirectory E:/项目/Veyra/tmp/beta-latency-ab-20260918 -DisplayVersion 1.4.2beta -Targets veyra_capture_latency_tests
```

Execute in the current workspace:

```powershell
./scripts/build-isolated.ps1 -Root. -BuildDirectory E:/项目/Veyra/build/frame-pacing-20260918 -DependencyCache E:/项目/Veyra/build/frame-pacing-20260918/CMakeCache.txt -TempDirectory E:/项目/Veyra/tmp/frame-pacing-20260918 -DisplayVersion 1.4.2beta -Targets veyra_capture_latency_tests,veyra_presentation_pacing_tests
./scripts/test-capture-version-comparison.ps1 -Build E:/项目/Veyra/build/beta-latency-ab-20260918 -Name beta-a120
./scripts/test-capture-version-comparison.ps1 -Build E:/项目/Veyra/build/frame-pacing-20260918 -Name current-off120 -LegacyPhase
./scripts/test-capture-version-comparison.ps1 -Build E:/项目/Veyra/build/frame-pacing-20260918 -Name candidate120
./scripts/test-capture-version-comparison.ps1 -Build E:/项目/Veyra/build/beta-latency-ab-20260918 -Name beta-b120
python scripts/acceptance/analyze-capture-version-comparison.py E:/项目/Veyra/tests/beta-latency-ab-20260918 beta-a120 current-off120 candidate120 beta-b120
```

Common test source SHA256:`129F56C6EC5B705BBF95CC6C76D1E6BE3CDB474568A291D22905E56F9BC2B9B1`. Source code audit and runtime identity are stored in `source-audit.json`, `runtime-identities.json`. The new test target for the old engine contains independent PresentBlit shader dependencies; NVIDIA/AMD/Intel directories reuse approved runtime libraries, and the root directory FFmpeg DLL inherits the currently patched dependencies, local `ngx-local.json` Homologous replication. No user UI preferences are read or overwritten.

### Recovery completed

This round `recovery/result.txt`: Real card injection reports mailbox dropped frames after 80ms work delay, and restores NR/complete frame generation after cancellation without continuous accumulated delay; pause/resume, 2X→6X→4X all restore real NR/FG, and stop normally. Single measurement covers phase range/expiration/reset,`unit.log` PASS; Repair Contract `contracts.log` 205 items 0 failed. RTX 30/40 was not executed in this round and is not replaced with 5070 results.

## Historical comparison results

The actual sequence is old beta A → new version turned off and phase optimization disabled → new version turned off and phase optimization enabled → old beta B. After all four rounds are warmed up, it officially runs for 120 seconds and exits 0. NR and DLSS4X are fully activated. Software callback is around 29.97fps, with a median submission reading of 120fps; does not represent a 100Hz panel showing 120fps.

| Sampling software delay, ms | old beta A | The new version is closed/not optimized | New version closed/optimization candidate | old beta B |
| --- | ---: | ---: | ---: | ---: |
| P50 | 42.578 | 42.631 | 40.496 | 42.683 |
| P95 | 43.412 | 43.503 | 42.829 | 43.392 |
| P99 | 45.179 | 44.171 | 43.662 | 44.437 |
| Max | 317.326 | 172.015 | 56.673 | 45.045 |
| Median first 30 seconds | 42.523 | 42.480 | 40.574 | 42.485 |
| Median last 30 seconds | 42.808 | 43.245 | 40.452 | 43.027 |
| Added capture dropped frames to the official window | 23 | 5 | 0 | 0 |
| Added FG in the official window and skipped it in advance | 3 | 0 | 0 | 0 |
| Formal window new generation frame expires | 18 | 5 | 8 | 4 |
| command slot wait | 0 | 0 | 0 | 0 |

Conclusion: **The software latency of the new version of off mode falls between the two old beta medians, and no obvious basic latency regression caused by the new frame synchronization has been measured. ** The optimization candidate is 2.135ms (5.01%) lower than the new version without optimization, which is consistent with the approximately 2.2ms gain in the previous set of frame-by-frame log comparisons in this round. No changes to resolution, capture format, magnification or NR levels.

The tail cannot be omitted: the old beta A official window has dropped frames and 276–317ms delay in about 87.5/87.8/92.4 seconds; the old beta B does not reproduce the same level spike. The new version also has a 172ms sampling spike without optimization. The optimization candidate is still 8 frames out of date, so we cannot claim to have eliminated stutter, nor can we claim that the stability fix was successful based on a single round of smaller maximums. There are other running applications on this machine, and the user process has not been closed; there is a lack of system-level scheduling tracking, and the spike cannot be arbitrarily attributed to applications, drivers, or external loads. The proportion of snapshots in the restricted state is 1.483%/0.719%/0.718%/0.719%, including the warm-up tag inherited from the beginning of the official window; each count increment is retained faithfully.

### stage cross checking

Here is the snapshot median of the legacy rolling-mean metric, not a frame-by-frame stage sum, nor mixed with the previous set of full log statistics:

| Stage, ms | old beta A | The new version is closed/not optimized | Optimization candidates | old beta B |
| --- | ---: | ---: | ---: | ---: |
| callback to read | 1.066 | 1.047 | 1.098 | 1.038 |
| GPU Color/Upload | 0.193 | 0.196 | 0.193 | 0.195 |
| GPU optical flow | 1.064 | 1.070 | 1.083 | 1.089 |
| GPU NR | 6.270 | 6.297 | 6.296 | 6.292 |
| GPU residual synthesis | 0.258 | 0.262 | 0.262 | 0.271 |
| GPU FG batch | 5.836 | 5.904 | 6.137 | 6.138 |
| Enhancement phase interval | 13.425 | 13.507 | 13.770 | 13.787 |
| Render per CPU service | 0.268 | 0.246 | 0.251 | 0.254 |

NV12 is native pixel input without H.264/HEVC/MJPEG compression decoding. The old version already exists `capture-pair` Timing and A/B frame interpolation arrangement, about 42ms is not generated out of thin air by new options; the optimization comes from reducing conservative rendering margins, and GPU operations are not faster. CPU/GPU asynchronous overlap, three generated frames and original frames are arranged according to PTS. These stages cannot be simply added to the total physical delay.

All four rounds of logs are actually created. NR Feature18 and DLSSG, Create returns `0x1 seh=0`; DLSSG warm-up Evaluate `ok=1 result=0x1`, the subsequent NR/FG count continues to increase, and there is no ERROR in official operation. Detailed Evaluate frame-by-frame output is turned off uniformly in this history A/B, and frame-by-frame return code evidence cannot be fabricated; the above is the same as the construction of detailed logs.

## Delivery and boundaries

The product engine is modified to `LivePairLatency.h` and `EngineController.cpp`; Single test/recovery scenario, shared historical comparison probe, CMake target, two analysis scripts and comparison startup script are responsible for acceptance, and the document is updated to WORKLOG/CURRENT_STATUS. This round of product construction records `build.log`, common probe construction `build-current-ab.log`, `build-beta-ab.log`, `build-beta-ab-repair.log`, the result CSV/JSON, failed startup and four-round logs are retained. No SDK/runtime library has been added to Git; it has not been packaged, merged, pushed or released, and the original beta package has not been changed.

Only the capture callback→software Present return comparison is completed here; the internal card/USB first half, the display queue after Present, and scanning have not been tested, so the difference in user somatosensory in the untested stage cannot be ruled out. The only next task is to make repeatable attribution of the same origin to occasional long frames and complete the actual screen-side comparison, which cannot be replaced by changing the capture format.
