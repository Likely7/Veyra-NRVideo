# QML Migration Recovery Manual (Historical Stop Loss Phase, 2026-09-27)
The complete construction queue has been unified to [2.0.0 Complete Upgrade and Recovery Plan](UI_V2_0_0_MASTER_PLAN_2026-09-27.md), this file only retains the UI recovery evidence and the existing protection process, and does not drive unattended separately. The new route first saves the status quo/explicit migration control contract in P0, and then closes R5.3 in P1 until it is complete 2.0.0; the following U0–U6 cannot be regarded as the entire upgrade.

Only the document is changed in this round; the current AGENTS, scope guard and baseline have not been changed, and the backend freeze will continue to be effective until P0 is completed. You must not continue directly with historical R/S/G/U commands, nor permanently exclude interface gaps from the scope of the new version.

Current stage (2026-09-27 restorative repair): U0/U1 retains existing evidence; this round U2/U3 **passed**, U4 **only automatically smoked 8/8 and passed**, the full manual interaction acceptance has not been completed, and U5/U6 has not been executed. Restoration and evidence see `docs/UI_MIGRATION_REPAIR_2026-09-27.md`. This round will stop once targeted verification is completed, and subsequent phases will not be automatically executed or the old unattended Goal will be restored. The current HEAD is `53a2d31c6b34f74b7b6d2953ee2caaec63d44e1d`, main is fixed to `df41580f7fa0d2b26718f355640470e8cb94b324`;This directory is the branch master checkout, not the managed linked worktree.

## Fixed order for each round
1. Record `git status --short --branch`, `git rev-parse --show-toplevel`, `git rev-parse HEAD`, `git rev-parse main`, `git worktree list --porcelain`, confirm that the branch is still `codex/ui-qml-migration-20260925`, and make it clear whether the current directory is a linked worktree.
2. run `scripts/acceptance/ui-migration-scope-guard.ps1`;The script fixes the current warehouse, target branch,`main=df41580f7fa0d2b26718f355640470e8cb94b324`, baseline and guard paths, and requires that the two control files have been tracked and clean. Stop immediately if it fails, no building, no testing, no code changes.
3. Generate UTC + random suffix for this round `build`, `staging`, `logs`, `tmp` Four E drive directories. Directory must be empty; any existing CMake cache, old executable, old `qml/` or old `entry.json` None can be reused. The release source of the stage must also be explicitly specified as the E drive directory, and the old default value of the script cannot be used.
4. only use `scripts/build-ui-migration.ps1 -UiTarget qml -Out <this round of build> -Log <this round of logs>\build.log -Temp <this round of tmp>\build`;Script fixed build `veyra_qml_ui` and three QML tests, no need to upload them again `-Targets`. Run scope guard once before and after the build; stop immediately if any failure occurs.
5. After the build is passed, first set the deployment sub-process `TEMP`/`TMP` For this round E plate `tmp\stage`, then execute `scripts/stage-ui-migration.ps1 -UiTarget qml -Build <this round of build> -App <this round of staging> -Release <approved E drive portable package directory>`. Staging must have QML UI, three QML tests, QML modules and running dependencies. Then execute `scripts/acceptance/test-ui-migration-entry-contract.ps1 -QmlBuild <this round of build> -OutputDirectory <this round of logs>\entry-contract`;The positive and negative example directories of this script are only entry verification fixtures and cannot be used as real runnable staging**. Run scope guard again after entry contract, and then execute `scripts/run-unit-ui-migration.ps1 -Root <warehouse> -UiTarget qml -PlayerExe <this round of staging>\veyra_qml_ui.exe -BuildDirectory <this round of build> -StagingDirectory <this round of staging> -Out <this round of logs>\unit -TempDirectory <this round of tmp>\unit`. The three tests are only taken from this real staging; the branch, commit, cache switch and executable hash of the entry JSON must be consistent with this round.
6. After U3 is completed, run scope guard again, and then run `qml-ui-smoke.ps1`; Explicitly pass in the staging, fixture root, output root and TEMP root of this round. The script generates unique `run-*` subdirectory and in `result.json` Record the actual path. Lack `test_av_1080p.mp4` Fails by default; if used explicitly `-AllowMissingPlaybackFixture`, only skipped can be recorded and cannot be recorded as playback passed. The process must still exit 1. After smoke completes, run scope guard again.
7. After U4 runs/interacts and passes, execute U5 separately: record the screenshots and differences of the 17 design frames one by one; unexecuted, failed, and interface gaps must remain in their original status.
8. only in `qml/**`, `apps/veyra-qml/**`, QML bridge, QML tests, migration scripts and UI documentation fixes; updated execution documentation and `docs/WORKLOG.md`. 

## QML entry contract
- VEYRA_BUILD_QML_UI=ON; 
- veyra_qml_ui.exe; 
- New and empty this round...\app\qml staging;
- The staging root directory must not contain veyra.exe at the same time;
- qml/Veyra/qmldir exists and matches the build directory.

Old veyra.exe, VEYRA_BUILD_QML_UI=OFF, old delivery staging and backend fixtures cannot be written to QML pass. Even if the old log shows pass, it cannot replace the QML evidence of the current run.

## Unattended stop rule
Scope guard will stop immediately if there is any frozen hash change, new backend path, main pointer change, control file is not tracked/not clean, entry contract is inconsistent, non-null/reuse staging, QML-only test is missing or fails. It is not allowed to replace root/baseline through parameters, and it is not allowed to automatically roll back, delete, change thresholds, skip tests, or change failure to diagnosis pass. If QML needs to modify engine/pipeline/source/sink/media/gfx/ngx/shaders/CMake in order to complete a certain control, immediately record the interface gap and end this round.

## Backend interface gap
Only the gaps are recorded and engine/pipeline/source/sink/media/gfx/ngx/shaders/CMakeLists.txt is not changed. When new capabilities are needed, independent backend plans and branches are created, which are separately authorized by the user; the current 2.0.0 target suspends this capability.

## end condition
2026-09-27 This round of user authorization is restorative repair: the report ends after the defect has been confirmed to be repaired and targeted verification is completed, and the design acceptance will not be automatically promoted or the unattended Goal will be restarted. The rules for repeated failure stops, test time limits, and prohibition of guard/baseline rewriting are in Section 4 of the General Plan; these textual rules are not equivalent to server-side billing circuit breakers.

U0–U6 Only after the current evidence is complete and user acceptance can we discuss deleting the old Win32 UI, switching the default entrance, or integrating the mainline. Merge, push, and release still require explicit authorization from the user at the time.

## Description of current pollution status

This branch retains the historical backend changes discovered by the audit. The scope baseline is only responsible for freezing them. It does not mean that they have passed the link acceptance, nor does it mean that the QML results can be extrapolated to `main` equivalence. R5.3, delivery, performance, capture, and export evidence are all dequeued from this manual's UI; these paths must not be re-opened because unattended processes need "something to run."
