# Log 50 frame generation: short timestamp error reset repair

2026-10-12. Branch codex/fg-capture-recovery-20261012, baseline main a167831b. Completed reproducible defect fixes, builds and directed regressions; no main merge, push or production of release packages. The actual card performance still needs to be retested by the original user.

## What has been changed

SceneCadenceAnalyzer originally used the previous frame interval directly as the next frame baseline. The 1ms positive increment in the Elgato4KPro log happens not to be `<1ms` of repeated frames, and the following 16.683/20.833ms normal increment exceeds `3×1ms+5ms`, causing the NR/optical flow/frame generation history to be reset incorrectly. Now it is changed to the median of the last 5 non-repeating positive intervals normalized by sourceStep; only 5 numbers are saved, without adding 5 frame buffers or waiting. The window is cleared with an explicit reset. Source PTS, frame number, sample duration, VRR, true large breakpoint and lens cut detection are retained.

The only production modifications are include/veyra/core/SceneCadenceAnalyzer.h and src/core/SceneCadenceAnalyzer.cpp. CMake only registers new permanent GPU regressions; new/expanded tests are in tests/integration/CaptureCadenceFgTests.cpp, tests/unit/SceneCadenceTests.cpp. The UI, EngineController, rendering strategy, frame generation budget/deadline, queue capacity, GPU default priority, driver/runtime library/model originals have not been modified. Keep 33ms statistics/250ms status rhythm.

The switching failure in the log also involves swap chain occupancy issues. Main already has 108cbaa of persistent swap chain reuse and failed resize to retain the old buffer; this round verifies that they cover the same format switching of DLSS↔VFG without repeated modifications. The test retains the real external COM reference and forces ResizeBuffers to return 0x887A0001: continue to use the old buffer to draw, and restore 800×450 after the external reference is released.

## This round of actual testing

| examine | result |
| --- | --- |
| Single test should be reproduced first and then repaired | 30 checks/5 failed before repair; 30/0 after repair, including cycle 1ms, continuous short exception, sourceStep, 48-120Hz simulated VRR, 200/400ms true breakpoint, lens cut/flash/repeat frame/reset |
| Same GPU regression negative control | The actual library of main before repair was mistakenly reset twice in 224 frames and generated 221 frames; expected exit1, D3D12 error 0 |
| GPU playback after repair | RTX5070; P010 input, 640×360, DLSS/VFG × 20.833/16.683ms four groups; 224 frames per group, 223 valid generation, error reset 0, four pairs before and after exception can be generated; original PTS and intermediate PTS order maintained, 200ms true breakpoint reset correctly, D3D12 error 0 |
| Swap chain/size recovery | The above four groups retain the same chain across backends; the real holding of the backbuffer causes the resize to fail once and succeed after release; the original 16 rounds of SDR/HDR settings/external reference pixels return and close/invalidate windows/reopen pass |
| Shared time/budget contract | timing and 259 contracts passed; the admission threshold was not modified |
| User GTA original 4K video | 8 rounds of NR/FG/SR hot switching, seek/slow playback transaction confirmation and fault rollback/stop all passed, with a maximum of 43.9 seconds for each item; non-field capture FPS comparison |
| Production QML applications | The actual GTA playback, private profile, and automatic normal exit of GPU and software UI all passed; there is no QML error; this is a startup regression, not a new UI performance A/B |

Build command:`python -X utf8 -B -I E:/项目/Veyra/tmp/fg-capture-recovery-20261012/build.py`. Reusing the immutable verified cache, reprogramming 22 dependent closure objects and relinking 10 EXEs took 55.4 seconds; it was not a full reprogramming from scratch. Full CMake configuration to verify new target and existing PS5/Moonlight/Xbox/DeckLink support. The compilation warnings of the existing unmodified code/SDK are retained; the new rhythm implementation has no compilation warnings.

Main return commands:`tests/fg-capture-recovery-20261012/harness/regress.py scene timing contracts capture-cadence`, `presenter lifecycle video rollback`, `capture-cadence-before`, all in the same task private running directory; the last item is a negative control for expected failure.`tmp/fg-capture-recovery-20261012/gui-smoke.py`Verify both production UIs. ≤300 seconds per test process, ≤900 seconds per build.

## Evidence, protection and failure records

Product root directory E:/项目/Veyra; this task archives/build/tests/logs/tmp/reports all have the same name. Build receipt logs/fg-capture-recovery-20261012/build-20261012-152556/receipt.json; GPU replay fg-recovery/tests-20261012-152709; GTA/swap chain regression 152749; negative control 153016; GUI gui-20261012-153428. validation.json checks 598 source code/configuration, 329 build input, 10EXE, QML and original package 1626 files, and the original user log SHA is maintained.

The strict old tree protection check failed truthfully: 63 of the 64 old working trees were still completely consistent, and claude/xess-flow-tune-20261012 had parallel uncommitted edits during this round; the tree was used by another task, and it was not written, rolled back, or merged into it in this round. All original branches tip and main are maintained. The old start/guard is not modified to make it pass; see worktree-audit.json for the difference.

There have been failures with tool fixtures: standalone unit test compiler PATH/Windows environment key parsing, backslash escaping when copying build scripts, old Ninja diagrams not having a settings_transaction target, negative-checked directory assertions mistakenly including its own output directory, and GUI logs actually being in app/logs instead of data-dir. They were only re-verified after repairing the E disk fixture; the failure of the original test unit 5 and the mistaken reset of the old GPU2 were evidence of expected defects and were not falsely claimed to have passed. Another archived old GUI log was not copied because the directory name was written incorrectly. The first console was still at 153322, and the fixture was not counted as passed. Strictly preserve old tree differences and do not resume parallel tasks. There is no modification of the product to suit the fixture.

## Can't claim anything yet

The above 224 frames are synchronous GPU regression and cannot be counted as real-time throughput or physical screen frame rate; 221 → 223 is not said to be a general performance percentage. This unit does not have the Elgato4KPro/5070Ti/120Hz combination of the reviewer, and its actual submitted FPS, VSync blocking and long-term behavior have not been verified. If the 48fps time scale given by the driver is inconsistent with the 60fps callback, the original timestamp is still retained, and there is no forced retiming for this round. Budget alarms can still occur when the actual GPU is under-speeded, the deadline is exhausted, or external modules continue to hold resources. The next step is for the user to retest with this build, original settings, and provide new logs. After confirming that the false reset has disappeared, the remaining access loss can be determined.

At the end, only the 7 parsed and verified temporary subdirectories, 792 files/70,852,248 logical bytes, under the tmp of this task are deleted; the logical bytes are not used as accurate physical release amounts. Task scripts, actual builds, privately available running directories, profiles and necessary evidence retention, see cleanup.json for details.

Available local test program: E:/项目/Veyra/tests/fg-capture-recovery-20261012/app/veyra_qml_ui.exe. There are no new release packages, and the user configuration has not been changed. For Git submission/archiving and storage arrangement, see reports/fg-capture-recovery-20261012/final.json.
