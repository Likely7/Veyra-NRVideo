# 2026-10-05: Normal load matching comparison

Users requested to "test a wave and see". In this round, we first verified the performance of the same stress test build without additional load, and staggered retesting of the pre-optimization baseline. It is not a new round of stress testing; it will not start competing processes, close other user applications, or modify global driver configurations.

## Fixed conditions and archiving

The task directory follows perf-nr-20261004. before is 5782948/checkpoint/perf-nr-3c-normal-load-before-20261004; the label date is the original task date, and the test occurred on 2026-10-05 (Asia/Taipei).

- A: Store the pre-optimized product 8cdc612, EXE b7081f0e6045bc791105bc80de364247e169e3522891ef50cf9f62bbbfc10eb4, tests/perf-nr-20261004/app-A.
- B: EXE 97dbccbfa029e4604e308c1df4198742c8e505c1510b891715f3aaf4b9afeb34, tests/perf-nr-20261004/app-B2d, indeed used in the previous twelve rounds of stress testing. build/B2d has relinked the complete COMPUTE candidate and cannot use its current file to pretend to be the same pressure build; this round explicitly verifies and reuses the archived artifact.
- RTX5070/616.56; M1 1080p30, SHA03b2a0dc...; Lecram NR310.8.3.0, F95 raw bytes. 1080p in two layers of NR, DLSS SR to 4K, DLSS2X, time domain off, 1280×800, normal GPU process/rendering priority.
- Each independent profile and log, 50 seconds of normal playback, and 10-48 seconds of steady state. There are three rounds of A/B, B/A, and A/B, with a total of six groups; serial, with a maximum limit of 280 seconds for a single product process, and does not overlap with the build or other GPU tests for this task.
- The replay driver fixes the EXE/runtime/source hash and records the artifact manifest of all EXE/DLL/QML. Reuse only updates the perf-run.json of the existing test Loader, and the product load is maintained; the sourceCommit call by harness is not the compiled source code of the sealed EXE, so do not confuse the two.

## Indicators and Conclusions

The original three rounds of six groups and one pair of confirmations, a total of eight groups, have ended and there is no remaining testing process. The exit/effect configuration/fixed EXE and source/runtime hashes passed, and all EXE/DLL/QML artifact manifests were checked again file by file for consistency after the test. Continuity anomalies still need to be located, and process PASS cannot represent smooth acceptance.

| rounds | A's NR | B's NR | A enhanced total | B enhanced total | A/B full log maximum cumulative preview frame skipping |
|---|---:|---:|---:|---:|---:|
| 1 | 7.480 | 7.267 | 21.448 | 21.219 | 0 / 0 |
| 2 | 7.305 | 7.237 | 21.340 | 21.271 | 0 / 0 |
| 3 (exception reserved) | 8.846 | 8.813 | 23.8155 | 21.545 | 89 / 13 |
| 4 (Save as confirmation) | 7.287 | 7.245 | 21.204 | 21.169 | 0 / 0 |
| All four wheels centered | 7.3925 | 7.256 | 21.394 | 21.245 | No averaging to mask anomalies |

The unit is ms (except for frame skipping columns). The original three-round median A/B NR7.480/7.267, enhanced 21.448/21.271, single pair confirmed A/B NR7.287/7.245, enhanced 21.204/21.169, the original result was not replaced by the confirmed group. All four rounds include abnormal NR changes of -1.85% and enhancement changes of -0.70%, which are smaller than the fluctuations of this round and do not claim to increase the speed of continuous playback; this setting does not measure the generally slower NR cost after optimization. The eight sets of steady-state windows are all 1280×800 and active=false, indicating that this round is running in the non-foreground, but it cannot be generalized to mean that all background frame drops have been fixed. The steady-state GPU frequency is mainly 2812–2827MHz, which is not locked.

The NR field is the steady-state median of the rolling P95 of the last layer; the enhancement total is the steady-state median of the rolling mean after merging and deduplicating the enhancement intervals of each frame. A3 has a row of mean=-1 indicating that the statistics are temporarily unavailable, and the original CSV and receipt are retained and should not be regarded as negative GPU time consumption. The software Present interval is calculated from the successful submission log. The median of the four rounds of P99 statistics is A17.25765/B17.2475ms. Do not treat Qt Timer as FPS or software events as physical scans. All rounds are reserved and no merit will be selected; GPU frequency/usage records are available for verification.

The same B EXE97dbccb... The previous 2X normal queue had three NRs competing: NR's three-round median was 11.367ms, enhanced 27.653ms; after removing its own pressure, the above-mentioned four-round median was 7.256/21.245ms. The high readings are closely related to competition conditions, and there is no widespread NR regression that was previously feared; the environment still fluctuates normally, and the pressure/normal difference at different times cannot be regarded as a certain code optimization benefit, nor can regression of other untested settings be ruled out.

Command: py -3.11 -B scripts/perf/nr-normal-load-compare.py normal-load-20261005-v1. Logs and data: E:/项目/Veyra/logs/perf-nr-20261004/normal-load-20261005-v1-*, artifacts.json, completed.json, comparison.json, per-run.csv in summary. The test/temporary path is the labels of the same task tests/tmp. After passing, the results of this wave will be reported to the user first, and this round of diagnosis should not be regarded as the completion of 3c complete COMPUTE performance or the entire solution.

## Continuity anomalies and bounded confirmation

The original 3rd round A software submission max2843.8827ms, steady-state log previewSkipped maximum 87, full log final 89; engine-stall frame1328 total3008.731ms, controlAndSchedule2946.789ms, graphSubmit1.141ms, source jump triggers history reset. The UI status sampling log interval per second is about 3.8s, and the maximum interval of the independent 16ms UI Timer is actually 2729ms. The two items are not confused. The third round of B has a max of 139.9184ms, a steady-state previewSkipped accumulation of 12–13, and an expired generation of 12–14. Its maximum engine-stall is 261.255ms (controlAndSchedule191.625ms, graphSubmit68.756ms). Neither round can be called "completely silky smooth" or cover up these events with a PASS exit. The root cause has not been proven and cannot be directly attributed to external load; the original meter and log are retained.

The newly added confirm parameter only supplements the fourth round of a pair of B/A, with a single round of 50 seconds. The original six groups are not replaced, and the single pair confirmation is not regarded as evidence of the stability of the three rounds. Command: nr-normal-load-compare.py normal-load-20261005-v2-confirm confirm; the path is the same as the task label-summary. Source code archive before confirmation 561ea60/checkpoint/perf-nr-3c-normal-confirm-before-20261004.

Confirm that B/A preview frame skipping is 0, the maximum software submission interval is 71.7471/69.3008ms, and the generation expiration is 1/2 respectively. The fact that the second-level outage does not recur does not mean that the root cause has been solved. The remaining normal rounds also have a long submission interval of about 69–73ms. The six non-abnormal rounds are about 99–105ms engine cycle (graphSubmit is about 68–72ms) near the source frame303/304. The same material positions A/B appear. They are retained as existing scheduling/graph submission investigation clues. They are not called new NR returns or have been located.

Summary evidence: normal-load-20261005-v1-summary/all-eight-review.json and all-eight.csv, including eight sets of complete paths, original three-round and single-pair confirmation groups, unremoved exceptions, UI foreground status/timing and GPU snapshots. The product will not be changed this time; the end of the measurement is archived according to checkpoint/perf-nr-3c-normal-load-docs-20261004 and checkpoint/perf-nr-3c-normal-confirm-docs-20261004. The receipt corresponds to the task archives *-docs/checkpoint.json. In the next step, the continuity anomaly will be listed in R0, and the complete COMPUTE performance of 3c is still pending. This diagnosis should not be regarded as a complete solution.
