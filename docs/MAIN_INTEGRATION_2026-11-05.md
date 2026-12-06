# 2026-11-05 Local main integration and branch organization

## Scope and archive

User authorization organizes various branches and merges them into main, including Claude's follow-up work; and also studies the NR mesh regulator. This round does not push or release, and does not modify existing official packages, real configurations or shared test programs.

Main before merging:`8eda262f283e25f0d45e8bde6903e0b806458d82`. Archive tags:`checkpoint/pre-main-integration-20261105`. The activity tree is still `E:/项目/Veyra/worktrees/screen-recording-fix-20261022`;preceded `codex/integrate-completed-20261105` Verify, then fast forward to main.

Evidence catalog:`E:/项目/Veyra/reports/main-integration-20261105`. in `BRANCHES-BEFORE.json`, `WORKTREES-BEFORE.json`, the three original differences and the SHA256 list save the pre-merge state;`CLAUDE-SNAPSHOTS.json` Document submissions and original authorship of Claude's work.

## Incorporate content

| Work | source submission | result |
|---|---|---|
| Full screen progress bar drag | `4895549` | Maintain interaction during dragging, cancel/disable cleanup delayed jumps |
| RTX30 VFG experiment compatible | `edad6e9` | SM86 in-process compatibility and verifiable rollback, 40/50 retain native paths, retain MIT sources |
| NVENC export keyframes | `5731c54` | The IDR cycle of H.264/HEVC is synchronized with the original GOP120, and ordinary I frames still do not impersonate and can jump to key frames randomly. |
| RX7000 NR Multi-GPU Repair and Diagnostics | `ecfbb0f`, `b27c0df`, `77fcd89`, Claude `19a8680` | NVAPI matches LUID by current context; worker selects device before loading HIP; retain phase/stderr/exception diagnostics |
| NVIDIA Low Latency Enhanced File Tips | Claude `3593e52` | It is recommended to "On" for high load, indicating that the enhanced file may drop frames and increase power consumption; four languages and test synchronization |
| RTX video super resolution three versions and hybrid dual super resolution | Claude `ba00ce3` | Standard/high bit rate/streaming media, respective gears; second super resolution independently selected version; adaptable to super sampling and preset saving |

The merge commit is `5209442`, `974fa9f`, `79d1ac9`. The conflict is only in record appending, CMake source file list and graphics card capability judgment: two implementations of VFG Ampere and VideoSuperRes are retained; RTX30+ capability judgment for compatible streaming media and SM86 entry of VFG. Added five capability regressions, covering new super resolution support 30/40/50, rejecting RTX20/AMD, and not modifying the actual capability implementation.

## Exclusion and historical work trees

- The delay budget experiment was withdrawn in the failed direction, the branch does not exist, and the product interface scan did not reintroduce the feature. The decision to discontinue the study remains in effect.
- RIFE has been deleted according to the latest user requirements; this time only the retained video super resolution will be included, and the code will not be restored because the old name of the branch contains rife.
- Lecram two suspended branches and `codex/avermedia-51-switch-20260917` Diagnostic archive does not merge.
- Six old dirty trees remain in place. DLSS SR K/M/L, optical flow refinement, full-screen exit, software rendering, and old interface corrections have been covered by the newer main implementation, and historical patches will not be used to cover the current implementation. desktop old tree and common `.git` reserve.
- Redundant local branches that have been merged and not checked out by any working tree `git branch -d` Clean up; do not forcefully delete unmerged work. The work-tree branches under inspection are retained and made clear that they have been merged and are not the next step to be done. For specific SHA before and after and reasons for retention, see `BRANCH-CLEANUP-PLAN.json` and final receipt.

## This round of verification

Build command uses `scripts/acceptance/build-recording-handoff.py --task codex-main-integration-20261105 --root <active tree> --build-dir E:/项目/Veyra/build/claude-screen-recording-20261022 --reconfigure --label 2.1.2-test --jobs 2 --option VEYRA_RDNA3_NETWORK_SOURCE_DIR=E:/项目/Veyra/deps/amd-rdna3-nr-20261029/prepared`, 19 targets in total, passed in 134.4 seconds. New capability assertions are built incrementally by another 1.3 seconds. The configuration is rebuilt from the current merged source code, the build configuration impact of the previous budget experiment has been cleared, and patched PS5 FFmpeg continues to be used.

Run scripts, step-by-step commands, exit codes, and logs are located in the evidence directory. Test app:`E:/项目/Veyra/tests/codex-main-integration-20261105/app`;log:`E:/项目/Veyra/logs/codex-main-integration-20261105`; All TEMP/TMP, CUDA cache and user data are isolated to this task directory.

Passed: Video super resolution settings 240, VFG settings 683, capabilities 80, VFG module compatibility/rollback 342, HIP units 15/real HIP6 enumeration and visibility 19, worker diagnostics 14, cross-process GPU protocol 54, native VFG GPU 2425; effects chain, preset library, NR model settings, UI contract, i18n and translation stub checks passed. Three versions of the real main program/dual super resolution fixture 15 passes, no QML errors.

Seven groups of SR production exports, each group of 60 frames: standard/high bit rate/streaming media single and four dual combinations of NGX→NGX, NGX→VFX, VFX→NGX, VFX→VFX; the number of output frames is consistent, and 420 frames of adjacent frame alignment are checked for no misalignment and no black frames. Both NVENC encodings have 270 frames each, and both have frame 0/120/240 IDR. The original stss of MP4 is 1/121/241. Source frame matches without statistics are called full image quality acceptance.

The first test script missed passing the output directory parameters of some tests, missed deploying the Qt QML module, and missed building the screenshot output directory. The fixture was corrected after retaining the failure log; the product implementation was not modified for these fixture issues. The first over-copied non-target test EXE has been purged from this task app, leaving only 19 targets. The old user configuration link in the donor has been removed from this task app, and the original donor has not been changed.

The first high-bitrate model load in cold cache takes about 12.4 seconds, triggering the engine-hang no-progress diagnosis, and the stack is in NVIDIA PTX JIT; it then resumes and passes all interface steps. Keep the cold start evidence and do not report it as "no errors throughout" or the loading pause has been resolved.

The complete QtQuick after correcting the fixture is **146 passes/0 fails/0 skips**, including full-screen seek, low-latency prompts, menu layout and screenshot use cases, and is completed in 46.8 seconds. The hot cache real main program retest passed 15 items again, the model loaded for about 1.3–1.5 seconds, and the engine/QML errors were all empty; see `QML-FINAL.json` and `ui-sr-families-ui-warm.json`. 

This machine is RTX5070. RX7000 users can enable NR based on previous field feedback. This round only has HIP6/protocol/CPU contract verification; there is no local HIP7 NR inference. RTX30 real card and new super resolution HDR have not been verified this round. The new VFX DLL is still only in the local test run directory, the Release manifest has not been expanded, and this integration is not released as an official package.

## NR Reticular Regulation Study

See [Research with Three Candidate Directions](NR_WEB_CONTROL_RESEARCH_2026-11-05.md). It is recommended to start with the four-axis "change net" and the six-axis "protection net". Direct mapping of parameters, retention of values, comparison of default outlines and original paintings; model and running settings are listed separately. There are no changes to the NR interface, saving format or algorithm in this round.
