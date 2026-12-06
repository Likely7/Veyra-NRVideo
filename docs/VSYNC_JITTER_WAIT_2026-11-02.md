# Vertical sync capacity wait following callback jitter (2026-11-02)

A user asked about the problem of 60 Hz dropped frames, "Vertical synchronization will still drop some frames, so what's the solution?" After comparing the solutions, he chose "upper limit 3 ms".

branch `claude/vsync-jitter-wait-20261102`, based on main `8535791`. Not committed, not merged, not pushed, not released.

For analysis and comparison of options see `E:/项目/Veyra/reports/claude-vsync-slots-20261102/FINDINGS.md`, the script is in `E:/项目/Veyra/tmp/claude-vsync-slots-20261102/`. 

## reason

There are two types of dropped frames under vertical synchronization:

1. Slip caused by clock differences, such as 59.944 fps vs. 60.005 Hz, every ~16.5 seconds. Software cannot eliminate it, only variable refresh can eliminate it. This time it didn't move.
2. Additional dropped frames caused by callback jitter. When the phase is close to the refresh boundary, the generated frame occasionally fails to catch up, and the screen queue is occupied. If there is still no space after waiting for about 1 ms, it will be discarded (`[fg-drops] capacity`). 

The second one depends on the capture card. Callback jitter in the log: MCS T911 and KUHAIMI G50 are 0.01–0.06 ms, KUHAIMI 4K60 Version (4K30) is 1.87 ms. The 1.9 ms measured in 11-01 only represents the last card.

## change

`liveSmoothedCapacityWaitMs(output interval, callback jitter)`: 

| Output interval | wait |
|---|---|
| Less than 12.5 ms (above 80 fps) | Original rules, don’t read jitter |
| 12.5 ms and above | `1 + 3.125 × average deviation`, the lower limit is the original rule, and the upper limit is 3 ms |

- The average deviation is `LiveArrivalSmoother::jitterMs()`, which is approximately equal to 0.8 times the standard deviation, so the formula is equal to `1 + 2.5 × sd`. 
- Only affects in-graph frame generation under explicit vertical sync, and only when smoothing anchors are in effect (physical and screen capture). Automatic mode does not have this wait. There is no smoothing anchor point for content deduplication and streaming, which is still the original 2 ms.
- `[live-anchor]` Increase `capacityWaitMs`. In automatic mode, this value is only calculated and has no effect.
- `VEYRA_TEST_FIXED_CAPACITY_WAIT=1` Restore fixed wait for A/B.
- Single test:`tests/unit/LivePresentationTimingTests.cpp`. 

## Expected (model, not measured)

59.94 fps vs. 60.005 Hz, generated frame ready 5 ms, dropped frames per minute and real frame latency relative to the old rule:

| jitter sd | old | New (limited to 3 ms) | average | P99 |
|---|---|---|---|---|
| 0.05 ms | 0.1 | 0 | +0.01 ms | 0 |
| 0.3 ms | 0.5 | 0 | +0.03 ms | 0 |
| 0.6 ms | 5.2 | 0 | +0.40 ms | +0.4 ms |
| 1 ms | 14.8 | 0.1 | +0.82 ms | +0.7 ms |
| 1.87 ms | 37.7 | 5.7 | +1.38 ms | +0.8 ms |
| 2.6 ms | 63.0 | 22.3 | +1.42 ms | +0.3 ms |

Card latency with high jitter will indeed increase. This is a trade-off chosen by users after reading the above table.

## Actual measurement

### Build

`py -3.11 -I -B tmp/claude-vsync-slots-20261102/build/build.py veyra_live_timing_tests veyra_realtime_preview_tests veyra_presentation_pacing_tests veyra_live_presentation_tests veyra_qml_ui`. 

The first failure: the lambda where the call point is located is explicitly captured,`error C3493` no capture `liveArrival`. At that time, I used a pipeline to check the output. The background task reported an exit code of 0, which was caused by the pipeline. Later, I changed it to check the exit code directly. Passed 69.4 seconds after catch.

### 320 Hz short test

`verify.py wait sanity`: Real program + 4K playback (`VEYRA_TEST_REPLAY_AS_CARD`), VFG mid-range 2X, 8 seconds per round. result `tmp/claude-vsync-slots-20261102/wait-sanity.txt`. 

| synchronous | Inject jitter | rule | Measured average deviation | wait | Capacity dropped frames | Presentation Average/P95 | Panel average |
|---|---|---|---|---|---|---|---|
| vertical sync | 0.05 ms | new | 0.048 | 1.15 ms | 0 | 22.26/22.60 | 24.15 |
| vertical sync | 0.6 ms | new | 0.514 | 2.60 ms | 0 | 22.36/22.78 | 24.24 |
| vertical sync | 1.9 ms | new | 1.623 | 3.00 ms | 0 | 22.36/23.07 | 24.25 |
| vertical sync | 1.9 ms | fixed | 1.624 | 1.02 ms | 0 | 22.42/23.19 | 24.33 |
| automatic | 1.9 ms | new | 1.624 | not applicable | 0 | 22.36/22.99 | 24.10 |

The estimates are as expected. The bias reading is slightly higher for the first few seconds after startup (briefly to 0.17 at 0.05 ms), waits briefly to 1.5 ms, and then falls back down. The queue is not tight at 320 Hz, so this only means that there are no side effects, but it does not mean that dropped frames are reduced.

### return

`verify.py cpu`, `cpu2`, `gpu`, `live`, the result is in `E:/项目/Veyra/reports/claude-vsync-slots-20261102/`, all running on a 320 Hz screen.

| Stage | result |
|---|---|
| `veyra_live_timing_tests` | Passed, 151 items, including new rules and estimated value tests |
| `veyra_realtime_preview_tests` | Pass |
| `cpu` | 14 passed. The 7 failed items listed are all parameters not passed (`usage:`), the list is the same as the previous task, consisting of `cpu2` With parameter override |
| `cpu2` | 12/0 |
| `gpu` | 20/0 (VFG, DLSS 6X, FSR, XeSS, overload, lifecycle) |
| `live` | 5/1. `--source-gap` Failure: Snapshot at end `last real source frame is completed and current epoch fully presented`. The same item was recorded in the previous task, and it was only passed 1 time out of 3 times on the unmodified main. This time, it was not checked again. |

no reruns `qml` and `lifecycle`, this time the interface and settings were not touched.

### Real 60 Hz measured

The user switches the local screen to 60.000 Hz (the logs are checked for each round). RTX 5070, 4K source is played back according to the capture card rhythm, its own clock is biased by 800 ppm, output is 59.74/s, vertical synchronization, 2X.`verify.py wait hz60`, `hz60b`, `hz60c`, 14 rounds in total, all exits with 0, no D3D12 errors. For fixed rules `VEYRA_TEST_FIXED_CAPACITY_WAIT=1`, press "Old New New Old" for long rounds to alternate.

Statistics skip the first 5 seconds of each round. When Codex took over, all 14 rounds of original logs were recalculated (`reports/codex-vsync-handoff-20261101/evidence-review.json`): 

| frame generation / injection jitter | rule | stable section | Real frames/generated frame submissions | Submit the difference conversion per minute | Callback clock fitting line→Present end mean |
|---|---|---|---|---|---|
| DLSS / 1.9 ms | fixed | 3 rounds total about 43 seconds | 1284 / 1257 | 37.7 | 21.88 ms |
| DLSS / 1.9 ms | Adaptive | 3 rounds total about 43 seconds | 1285 / 1281 | 5.6 | 21.97 ms |
| VFG mid-range / 1.9 ms | fixed | 3 rounds total about 43 seconds | 1284 / 1280 | 5.6 | 21.85 ms |
| VFG mid-range / 1.9 ms | Adaptive | 3 rounds total about 43 seconds | 1286 / 1284 | 2.8 | 21.83 ms |
| DLSS / 0.05 ms | fixed/adaptive | About 9 seconds each | 269/269, 268/268 | All are 0 | 21.87 / 21.92 ms |

This count comes from the app's rendering commit record, not the actual frames displayed. Submission differences are also affected by statistics window boundaries, generation admission, and provider output, and cannot be equated to capacity drops on a frame-by-frame basis. Log cumulative capacity discard including startup segment: DLSS fixed 29, adaptive 10; VFG mid-range 13→8, supports the direction of capacity waiting to indeed reduce early discarding. The log records the cumulative value by seconds, and there may be unrecorded discards at the end. It cannot be regarded as an accurate total at the end.

The original conclusion "DLSS reduces display frames by 85%" was changed to "The generated frame submission gap in short samples is reduced by approximately 85%". VFG is a small sample of 4→2 and cannot guarantee stable income. The mean differences of the callback clock fitting line → Present are approximately +0.095 ms and −0.018 ms respectively. They are only software moments, not end-to-end screen delays; nor does it guarantee zero delay cost.

Original `panel_est.py` Force each commit to a unique refresh grid and fit the median latency per second. This assumption makes it impossible to tell which commits were actually replaced; the original "on-screen average +1.27/+0.39 ms" "duplicate frames/minute" and its P95/P99/max values no longer serve as evidence of acceptance. The original files and scripts are retained for traceability. Original `wait-*.json` of `captureToPresent*` Directly subtracting the relative media PTS from the host time has no physical meaning and is not accepted. The error here cannot be remedied by increasing the decimal precision.

Correction in the middle: The first version of statistics includes the first 2–3 seconds of DLSS startup, and the rendering P95 was once read as 34 ms; both sets of rules have this startup segment, and the first 5 seconds have been excluded. The current short test is not sufficient to prove that all tail latencies are not growing.

## Codex continuation ends (local date 2026-11-01)

Read Claude's latest conversation `9720f799-88ff-48b9-847a-6fef8a5f00e5`, confirming that the user has selected 3 ms, and has cut the screen to 60 Hz by itself; the interruption occurs during the finishing stage after 14 rounds of comparison and final compilation. The original date and branch of this article use 11-02, which is the original task identifier. The continuation is recorded as 11-01 according to the user's time zone.

Secure 7 uncommitted files, original patches and SHA to `archives/codex-vsync-handoff-20261101`. The product algorithm, call points and unit tests are not rewritten; only the untenable physical display benefit comments in the header file are changed to the submission standard. Incremental build 4 related targets passed, 11.8 seconds; log `logs/codex-vsync-handoff-20261101/build-20261101-223612/compile.log`. 

The two sets of CPU contracts passed; run DLSS 2X and VFG mid-range 2X each with an 8-second measurement window, and check both `refreshHz=60.000`, actual provider generation, normal exit, no D3D12 errors, jitter 1.9 ms followed by budget from ~1.02 ms to 3 ms. The test fixture includes initialization, so the process takes 18.9 / 10.2 seconds respectively. There is no copying of the entire runtime package, no modification of the display mode, or connection of a real capture card. Claude's original 20 GPU results are recorded separately from the 4 retests of this round; known `source-gap` EOF snapshot failures are retained and do not pretend to be fully passed.

The running directory is still `E:/项目/Veyra/tests/claude-sr-stage-20261028/app`, the original test startup script `E:/项目/Veyra/tests/claude-fg-60hz-pacing-20261031/Start frame generation refresh rate test.cmd` Use standalone configuration. EXE/worker/shader is checked against the build. The 97 default running components and the original user configuration check results are shown in the final receipt. Active branch retained `claude/vsync-jitter-wait-20261102`, not submitted, not merged into main, not pushed/Release.

Final evidence:`E:/项目/Veyra/reports/codex-vsync-handoff-20261101/FINAL.json`. 

## Not verified

- It's not run on a real capture card, it's all played back and injected into the jitter. The T911's low jitter comes from logs, not this measurement.
- High jitter real card (KUHAIMI 4K60 Version) does not have it.
- Only DLSS and VFG mid-range 2X were tested, and FSR and VFG high-end were not compared at 60 Hz.
- If the field clock difference is smaller than here (59.94 vs. 60.005, every 16.5 seconds), the absolute number of dropped frames will be different.
- Subjective perceptions are not evaluated.
