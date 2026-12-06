# Real-time frame sending and capture delayed connection results

branch `codex/live-deadline-latency-20261112`, baseline `1cd2ff7`, final application `2.1.5-latency-test`, EXE SHA256 `4b0e2b7b82250ad22747cd71014c06a1938804a7094ccdf8bcf04a854a212a20`. Local test delivery, main is not closed, push/Release is not done, and the computer is not shut down.

The user requested to continue along with Claude's unfinished walkthrough. The basis is `E:/项目/Veyra/reports/claude-low-latency-audit-20261112/FINDINGS.md` and original run1; for the plan, see [Construction and Review Criteria](LIVE_DEADLINE_LATENCY_PLAN_2026-11-12.md). The complete receipt, original log and recalculation script of this round are respectively in `E:/项目/Veyra/{reports,logs}/codex-live-deadline-20261112`. 

## final changes

- Only real-time native frames that are ready and waiting for rendering deadlines enable precise wake-up. You can wait for the timer to sleep first, and spin up to the last 1 ms; you can exit after capturing to frame, GPU completion, stop/pause/seek. GPU not ready and display capacity polling do not enable spin. Preserves single owner, two-batch queue, and existing source clock/phase without adding lookahead or overall display latency.
- The frame generation in the SDR real-time graph is at the checkpoint of upload/color/flow/SR/NR/FG, and the same owner can send out the expired frames in the old lease. Rendering must use a standalone command ring; no entry into XeSS, HDR output, files, images, export, or reset. Do not rebuild the graph, apply settings, or collect graph queries in callbacks; allow parsing old frame state and registering its consuming fence.
- Physical capture No frame generation allows recording/committing rendering as soon as the graph is submitted, with producer/consumer order guaranteed by a GPU-side wait on the existing rendering queue; completed observations and resource leases are retained. There is no pixel readback or pass-by-pass CPU wait.
- ready-driven frames no longer print a fixed initial anchor as an ever-increasing lateness time. Log increase `deadlinePaced`, `duringProcess`, unknown ready=0 does not participate in delayed recalculation. The calculation method of interface FPS and 1% low has not been modified.

## native results

RTX 5070, Ryzen 7 9700X (16 logical threads), 2560×1440/320 Hz, T911 3840×2160 60 NV12, SDR; NR with a layer of 1080p, base super resolution turned off. The measurement window starts after a stable wait, and the window and full screen are recorded separately. The source clock, NR settings and scaling are the same; each example uses a separate data directory, with audio turned off. "Old version" refers to the last round of testing programs that went to Boost `787cf3e8…`, instead of using public 2.1.5 to pretend to be the same source control.

| Compare with same conditions | Old version | final version |
|---|---:|---:|
| DLSS 2X submission rate | About 120 FPS | About 120 FPS |
| DLSS 2X frame-by-frame return interval P99 conversion 1% low (window/full screen) | 105.39 / 106.66 | 115.19 / 115.76 |
| DLSS 2X original frame lateness median (window/full screen) | 0.954 / 0.922 ms | 0.095 / 0.091 ms |
| VFG 2X frame-by-frame return interval P99 conversion 1% low (window/full screen) | 107.08 / 109.10 | 114.67 / 115.36 |
| VFG 2X original frame lateness median (window/full screen) | 0.304 / 0.304 ms | 0.001 / 0.001 ms |
| No frame generation: callback to Present returns median (window/full screen) | 1.548 / 1.564 ms | 1.067 / 1.081 ms |

For the rest of the frame-by-frame results, see this task. `FINAL.json`, `quiet-*.json`. DLSS 4X+60→30, FSR 3.1 2X+vertical sync, XeSS 2X+variable refresh, VFG 2X+normal Reflex/variable refresh all completed the window/full screen short test. The provider is responsible for XeSS generation and rendering. The frame-by-frame application log of about 60 calls cannot be used to pretend that the screen refresh rate after generation is 1% low and the interface continues to display unknown.

DLSS increases CPU sampling by approximately 0.06–0.13 logical cores under the same conditions, which is equivalent to approximately 0.4–0.8 percentage points for the total number of 16 threads on the machine. This cost comes from accuracy and checkpointing; it is not guaranteed to be the same for other CPUs.

These are software submission and CPU observation data, not handle-to-screen, capture card hardware, or optical end-to-end latency. The full-screen DXGI estimate of the original run1 has been waiting for about 1.9 ms, and the unanalyzed conclusion of "full-screen always composited" cannot be followed. The current compositionMode=-1; PresentMon 2.3.1 failed to start due to insufficient permissions. The system permissions were not changed, and the unconfirmed "independent on-screen" status label was not added. The driving reason why the original field of 4070 Ti SUPER/160 Hz dropped to 30, and the benefits of other graphics cards and HDR real cards are not within the scope of this machine.

## Failures, Corrections and Unused Experiments

1. Initially the fixture will resync write to stdout every frame `console.log`, while also writing official engine logs.`Logger::write` fflush each line of stdout within the global lock. Continuous batch testing exhibits 100–300 ms CPU stalls, source drops, and significantly low frames; these poor samples are retained intact and control flow returns PASS and is not considered a performance pass.
2. Change the fixture to stdout→NUL, and only keep the official engine log and stderr; the product logger is not changed, and diagnostic events are not deleted. Nine sets of old and new comparisons and 18-segment measurements of the same final EXE all passed the actual frame rate/long delay/error check, and two VFG segments were stably measured for 20 seconds each. The I/O interference of repeated output is consistent with the observed phenomenon; three rounds of thread stack monitoring did not catch the original pause, and we cannot claim that the call stack has been used to prove that it is the only cause. Stop using the batch test window that copies stdout of each frame for frame rate acceptance of products.
3. The second version tried "directly advance scheduler immediately after precise wake-up", EXE `e330f08f…`. The batch it was in had long pauses; it was also normal in a separate retest, so the shortcut was not proven to be the cause of the pauses. In the end, it was still removed, and the original unified control/completion observation order was retained; the 116 readings of this experiment were not used as the final delivery score.
4. The final DLSS test of the first round was shut down normally in the third section and could not be considered a complete pass. Subsequent complete life cycle and non-duplicate output controls have been completed.
5. For the first time, the AMD synthetic test returned 2 due to the lack of two test identity DLLs in the private running directory. After filling in the task temporary directory, 128/0 and D3D12 Debug 0 errors occurred; the fake provider was not put into the deliverable app. The first error in the file life cycle was Off, but the fixture required On, so the assertion failed; everything passed after changing the correct parameters. The dependency prefix is only FFmpeg DLL and no CLI; the synthetic test input is generated by the FFmpeg CLI installed on the machine, and the product still uses the verified patched DLL.

## Build, return and deliver

use `scripts/acceptance/build-recording-handoff.py --task codex-live-deadline-20261112 --root E:/项目/Veyra/worktrees/screen-recording-fix-20261022 --build-dir E:/项目/Veyra/build/claude-screen-recording-20261022 --label 2.1.5-latency-test --jobs 2`. first `--reconfigure` Six goals 103.4 s; final product/presentation/contract three goals 29.2 s; AMD figure goal 8.7 s. Each receipt is in the same task logs/build-*.

Final scheduler 156, timing 172, preview 57, contract 301, waiting/event 9 items passed; waiting for microtest old P99 0.988 ms, new P99 0.010 ms (only proves this microtest). AMD composite image 128/0, Debug 0; file DLSS native life cycle and VFG continuous playback passed. For relevant output, see `QA-final.json`, `remaining-QA.json`, `QUIET-MATRIX.json`. Test max 300 s, build concurrency 2.

`IDENTITY.json` Verified that 128 runtime components/portable DLLs are consistent with existing manifest SHA256/size, old donor EXE is still `787cf3e8…`, the QML temporary probe has been removed. The test app continues to use read-only hard link dependencies and only replaces the task EXE, Main and local test metadata. Licensing and default components remain.

Entrance:`E:/项目/Veyra/tests/codex-live-deadline-20261112/Start frame sending and capture delay test.cmd`. Standalone manual-profile, does not cover official applications or original user settings. Build continues to reuse `E:/项目/Veyra/build/claude-screen-recording-20261022`. Clean/occupy results in the same task `CLEANUP.json`. The system automatically approves `blocked by policy` Refused to delete 6 test tools (22,372,352 bytes) copied in this round, no more specific reasons were given; the cleanup was not performed in this round, and no alternative deletion methods were tried. Original logs, private configurations, temporary caches, and tools are retained in this task directory. The dependency of about 1.06 GB is the logical size of the path of the shared hard link, not the actual space occupied or reclaimed by the new volumes in this round. The launcher was actually started, and there was no automatic capture in the independent configuration, and then a normal exit was observed; the interface screenshot was blocked and was not used as evidence of passing.

This round is self-review and actual testing, and there is no independent Reviewer acceptance statement.
