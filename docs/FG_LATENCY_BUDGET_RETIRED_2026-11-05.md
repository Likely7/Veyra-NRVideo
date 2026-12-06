# Frame generation delay budget: failure direction and termination recording

**Status: Canceled, research stopped. ** 2026-11-05 The user made a clear decision: delete the independent function branch and not continue to advance. The document will be recorded as a failed direction. Without explicit re-authorization by the user, the implementation and test entrance will not be restored or another branch will be opened to continue this experiment.

## Why terminate

Actual cases where users expect that "the lowest level processing is not good, but automatic or +1/+2 source frames can be processed stably and completely". This round did not obtain repeatable evidence that is sufficient to support this goal: the lowest gear is already close to full frame under normal load; when it is critical or continues to exceed the budget, increasing the budget will still cause downshifts and expiration, and automatic gearing does not reliably eliminate these problems.

The initially reported approximately 182 → 240 submissions/second was mixed into the first load wait. After verification, it has been clearly revoked and can no longer be used as functional benefits. The comparison should be calculated from the steady-state interval after actual playback; just "parameters take effect, the queue is expanded, the code can be constructed, and the basic regression passes" cannot prove that the function has actual value. The software submission count is also not equal to the actual display frame rate of the screen.

There is a discrepancy between the implementation goal and user needs: this experiment adds limited waiting/file pre-reading to the original real-time scheduling, and will still downgrade if it fails to meet the deadline; it does not implement "complete processing priority, and would rather wait or re-buffer than reduce frame generation". Small caches may absorb short-term fluctuations, but cannot increase sustained processing throughput. What is negated here is the implementation and delivery direction of this project, which cannot be expanded to mean that all buffering mechanisms are ineffective.

The new output pool, memory access, deadline, audio/video reset and persistence logic increase maintenance and regression risks, while the benefits are not fully proven. Cancel according to the user's decision, no longer increase the budget level, adjust parameters to find publicity cases or continue to expand.

## Undo results

- independent branch `codex/fg-latency-budget-20261104` Deleted. Experiment submission `be3f7ff`, `cd574f0`, `5de305b` It has never been merged into main, nor pushed or published. No new experimental branches or tags are kept.
- active work tree `E:/项目/Veyra/worktrees/screen-recording-fix-20261022` Switched back to main. main before switching is `fedd7fc29b9adbc13defd13d0c718a9db3d128ed`;This round only adds termination instructions to main.
- main's `src`, `include`, `qml`, `shaders`, `CMakeLists.txt`, `tests`, `i18n` The tree is consistent with the above baseline and the product code does not `FgLatencyMode`/`fgLatencyMode` and other budget interfaces. Existing functions such as original frame generation scheduling, NVIDIA low latency, and vertical synchronization are not affected by this cancellation.
- Uncommitted diagnostic probe changes will only be discarded after retaining textual evidence. The test programs, startup scripts in the experiment directory, and programs matching the experiment receipts in the shared build have been removed, with a total of 54 files (including cache entries). There is no rebuilding software or starting new GPU trials.
- Shared build directory `E:/项目/Veyra/build/claude-screen-recording-20261022` of `build.ninja` Removed, stay `RECONFIGURE_MAIN_REQUIRED.txt`. The next build must use the existing build script `--reconfigure` Points to main, old experimental cache must not be delivered as main.
- The official release package, other branches and working trees remain unchanged. Shared SDK/model/DLL/shader connections are not traversed and deleted. User configuration and log retention; experimental `.fg-latency` The session is only kept as history and the formal configuration is not migrated back.

## evidence location

Revocation list and verification:`E:/项目/Veyra/reports/fg-latency-retirement-20261105/REMOVAL.json`, `DELETE_PLAN.json`,final `FINAL.json`. 

The original development and test evidence is still in the following directory, which is for historical purposes only, not for pending or current acceptance:

- `reports/fg-latency-budget-20261104`
- `reports/codex-fg-latency-review-20261104`
- `reports/codex-file-fg-budget-20261104`
- `reports/codex-file-fg-investigation-20261105`
- `reports/codex-fg-budget-case-20261105`

The old receipt has been marked for withdrawal; the corresponding test directory is left `EXPERIMENT_RETIRED.txt`, the deleted program or entry cannot be called further. There are no GitHub pushes, releases, running component replacements, or configuration migrations in this round.
