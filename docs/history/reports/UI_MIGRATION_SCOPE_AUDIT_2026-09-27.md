# 2.0.0 QML migration scope audit

Audit date: 2026-09-27
Audit branch:`codex/ui-qml-migration-20260925`
Audit HEAD:`53a2d31c6b34f74b7b6d2953ee2caaec63d44e1d`
`main`: `df41580f7fa0d2b26718f355640470e8cb94b324`

## in conclusion

The mission did go astray. The original task was to replace the UI, but "the data that the interface needs to display/operate" was misinterpreted as "the engine link must be modified first." This is not a requirement for UI migration, but a scoping error. There is currently no evidence that all original links have returned and passed, so these changes cannot be said to be safe, nor can the R5.3 results be said to be 2.0.0 progress.

There will be no destructive rollback this time: first freeze the out-of-bounds content that has entered the branch and working tree according to the current hash, and retain the evidence; from now on, 2.0.0 will only do QML page, QML bridge and UI acceptance. Scope guard will prevent new backend paths and will also prevent existing out-of-bounds files from continuing to change.

## isolate facts

- The current directory is the main checkout, but the branch is `codex/ui-qml-migration-20260925`;It is not a Codex managed linked worktree.
- `git worktree list --porcelain` Show other historical worktrees but not the current directory `main` checkout; the current branch is the same as `main` Still isolated via Git branches.
- There are currently no merges, pushes, or releases; the old Win32 UI has not been removed.
- There are a large number of uncommitted changes in the working tree. They will not be cleaned up by this audit; the baseline will save the state and hash.

## Confirmed out-of-bounds commit

| submit | actual content | why cross the line |
|---|---|---|
| `1530844` | GraphDescription, EngineController, VideoExportJob | UI does not need to rewrite graph description and export path |
| `7e2b04d` | Source metadata, duration, poster frame, FFmpeg/source changes | This is a source/engine capability, not a QML view |
| `3710107` | EffectChain and unit testing | New link data model, not UI adaptation |
| `2aacf37` | Where Video HDR is in the link | Changing the processing order is a back-end behavior |
| `74415d2` | rebuild decision, export chain, Preset Library | Change engine, export and preset storage at the same time |
| `8cbf052` | Feature-18 multiple handle probe | NR runtime research, not UI |
| `5d3a105`, `7a2be4b` | NR multi-instance and black frame repair | Directly change EnhanceGraph and NR history |
| `7444a2d`, `babebbb` | trim-aware export, export queue/rate control | Added export semantics and encoding paths |

These commits can be retroactively reviewed, but will no longer be progressed as 2.0.0 UI tasks from now on. Their code and historical submissions do not mean that they have passed link acceptance.

## No out-of-bounds content submitted

The current dirty paths contain `CMakeLists.txt`,old `apps/veyra/ui/AppShell.cpp`, `include/veyra/engine/**`, `include/veyra/pipeline/**`, `src/engine/**`, `src/pipeline/**`, `shaders/**`, color/export/capture/audio test and R5.3 script;`src/source`, `src/sink`, `src/media` There are no uncommitted changes in the current working tree; they belong to out-of-bounds differences that have already been committed in the branch. Also in the source code directory `veyra_preset_library_tests/`, `veyra_qml_easing_tests/`, `veyra_qml_quick_tests` Generate residue.

These paths are now neither deleted nor edited.`UI_MIGRATION_SCOPE_BASELINE_2026-09-27.json` The current branch differences, working tree status, HEAD blob and SHA-256 will be recorded; subsequent hash changes will fail directly. The remnants of source code directory generation are historical evidence and are not regarded as new QML source code; the fifth audit has removed scope guard's overall ignoring of these three directories. Currently, 405 files are frozen according to out-of-bounds paths, and subsequent additions or changes will stop the unattended process.

## Error in evidence

A previous round of "UI" testing actually used:

- `E:\项目\Veyra\build\ui-qml-migration-20260925`; 
- `VEYRA_BUILD_QML_UI=OFF`; 
- `veyra.exe`. 

This only proves the results of the legacy Win32 entry, not QML. The build directory also exists `veyra_qml_ui.exe`, leading to the risk of confusion in subsequent staging/testing. Changed build script to explicit `-UiTarget qml|legacy`, target-level construction, and requires staging to only contain corresponding entries; subsequent recognition will only `veyra_qml_ui.exe` Standalone QML staging.

Previously unit runner scanned all `veyra_*_tests.exe`, the backend, capture, export and history fixtures will be mixed into the UI evidence; now only three QML tests are executed, and the missing requirements will fail directly. Old Win32, delivery, R5.3 performance and real capture results no longer count towards the UI gate.

## R5.3 Processing

R5.3 was not "caught" by this audit. It still has history blocking and incomplete backend acceptance, and it should never be a prerequisite for UI migration in the first place. The current action is to remove R5.3 from the 2.0.0 activity queue and freeze it, without changing the document to pretend it is complete, and without continuing to consume UI migration time.

## new finished caliber

2.0.0 UI only looks at U0–U6: scope/isolation, read-only interface inventory, correct QML construction, QML-only testing, QML smoke, 17 design frame comparisons, and archiving before user acceptance. QML only registers interface gaps and stops at UI boundaries if backend data is missing; new capabilities must be authorized separately.

Each unattended execution must first run `scripts/acceptance/ui-migration-scope-guard.ps1`. Immediate shutdown when guard fails, entry is inconsistent, QML tests are missing/failed, or design differences are not located. The guard, baseline, threshold, old link, or test selection cannot be modified to create a pass.

## Current remaining UI tasks

1. Generate and check scope baseline;
2. Read-only inventory of QML bridge and existing interfaces, registration gaps;
3. use `VEYRA_BUILD_QML_UI=ON` Build and staging independently;
4. entry contract, three QML-only tests, QML smoke;
5. Screenshots and interactive comparisons of 17 design frames;
6. Organize the E disk evidence and submit it to the user for acceptance.

Before user acceptance, the old UI will not be deleted, merged, pushed, or released.

## Secondary Audit: Anti-false positive correction for unattended acceptance

The script after the first audit still has three points that would distort the evidence, which have been corrected in this round:

1. `qml-ui-smoke.ps1` Originally allowed `legacy` parameters, and directly run one less case when the playback sample does not exist. Parameters are now only allowed `qml`; `test_av_1080p.mp4` Missing will fail directly by default, only explicit `-AllowMissingPlaybackFixture` to generate a band `status=skipped` For records, skipped cannot be counted as playback passed.
2. `run-unit-ui-migration.ps1` Originally accepted `legacy|qml`,and `-App` Can point to another directory. Now only allowed `qml`, and require `-App`(if provided) with `-StagingDirectory` are in the same directory; the three tests and QML entry must come from the same staging and appear in staging `veyra.exe` Direct failure.
3. `test-ui-migration-entry-contract.ps1` The original multiplexed output directory was fixed. Now put `-OutputDirectory` As the root directory, create a unique directory with UTC time and random suffix each time `run-*` directory and in `result.json` Write down `runDirectory`, old evidence will not become this result.

These fixes still belong to the QML acceptance script and do not touch the frozen backend path. The corrected script must pass the PowerShell parsing check and scope guard before allowing U1/U2 to continue; the unattended process stops when the script or guard fails.

## Three audits: the old default input and running directories are blocked again

After the second audit, a file-by-file review found that there are still two default values that will bypass the contract: the entry contract can be reused without parameters. `qt-probe-20260926`, smoke can read old data without parameters. `loop\local\fixed_clips`, and write output/TEMP to the fixed directory. Corrected again:

1. `test-ui-migration-entry-contract.ps1` of `-QmlBuild` Now a required parameter and must be located in `E:\项目\Veyra`, and reject name matches `qt-probe-*` historical builds; output still consists of unique UTC+random `run-*` Directory hosting.
2. `qml-ui-smoke.ps1` No more old fixture defaults; not passed `-FixtureRoot` Or when the file does not exist, it will fail directly by default and explicitly `-AllowMissingPlaybackFixture` only generate `skipped` and ends with exit code 1. The output and TEMP root directories are both on the E drive, and unique `run-*` subdirectory and write `result.json`. 
3. `build-ui-migration.ps1` TEMP must also be empty;`stage-ui-migration.ps1` of `-Release` Change it to required and must be located on the E drive to avoid silently bringing the running dependencies of the old release package into the current evidence.

After this modification, the PowerShell AST parsing check and `git diff --check`;Scope guard must be re-executed after the document and script modifications are completed. U2–U6 are still not executed and cannot be written as passed.

## First Principles Review: Why Changing UI Shouldn’t Change Links

The responsibility of the UI is to present existing states and convert user operations into existing commands; the responsibility of the processing chain is to decode, enhance, schedule, encode and output. The boundary between the two should be the existing snapshot/facade/bridge contract. As long as the old UI can already complete a process, replacing the UI does not require changes to the process's graph description, resource lifecycle, color order, timestamps, queues, runtime, or output encoding.

"The new interface needs to display more data" cannot deduce "change the engine first". The correct sequence is: first check the existing snapshot and facade; if there are fields, receive QML; if there are no fields, it will be displayed as unknown or not connected and the gap will be registered. Only when users separately request new capabilities will an independent backend plan and independent acceptance be established. Treating GraphDescription, EffectChain, HDR sorting, NR multi-instance, trim/export queue or color shader as UI preconditions actually changes the product semantics and performance variables, making it impossible to prove whether the problem comes from the UI or the link. This is the root cause of this deviation.

## Risk conclusion after audit

1. `codex/ui-qml-migration-20260925` and `main=df41580` Still isolated, the current directory is the master checkout of the branch, not the managed linked worktree; there is no merge, push, release, and the old Win32 UI has not been deleted. Therefore, the main line has not been directly contaminated by this round of changes, but "isolation" does not mean "correct content".
2. The submitted out-of-bounds code in the branch and the current dirty out-of-bounds path together constitute a polluted R&D state. They are reserved for traceability and subsequent processing. They do not mean that the original link is still proven unchanged, nor does it mean that R5.3 is completed. The scope baseline only freezes the hash and cannot turn these changes into passing evidence.
3. Building QML on the current branch can only prove whether the QML entry of this branch can run; it cannot prove that the backend link is equivalent to `main` the original link. Subsequent UI reports must separate "QML UI evidence" and "backend link acceptance", and it is prohibited to use UI smoke, old delivery or submit FPS in place of backend acceptance.
4. `docs/CURRENT_STATUS.md`, `docs/QT_QML_UI_MIGRATION_RESEARCH_PLAN_2026-09-24.md` and old handover documents contain the old "engine retrofit first" statement. They are currently retained as historical information; only the audit, activity master plan, restoration manual and execution records are recognized for event construction. Any automated tasks reading the old route must be stopped and returned to the active scenario.

## Found evidence errors and corrections

| mistake | why not established | Current hard fixes |
|---|---|---|
| `VEYRA_BUILD_QML_UI=OFF` + `veyra.exe` is marked as QML passed | This is a legacy Win32 entry and does not prove QML | only accept `VEYRA_BUILD_QML_UI=ON`, `veyra_qml_ui.exe` |
| QML and legacy can appear in the same staging | Entries, DLLs, QML resources and logs can contaminate each other | staging must contain only one QML UI executable; entry resolver rejects `veyra.exe` |
| unit runner scan all `veyra_*_tests.exe` | Backend, capture, export and history tests are mixed into UI results | Only run three QML tests from the same staging |
| When the playback fixture is missing, one less run of smoke will still pass. | Missing input is not a pass; it hides that U4 is not executed | Fails by default; explicitly skipped must also cause the gate to fail |
| Fixed directory reuse of old entry/unit/smoke results | Old and new logs are indistinguishable and may cause contamination | Use a unique run directory for each round and record the branch/commit/executable hash |
| Old R5.3 delivery/perf/ capture results are treated as UI progress | They test the backend and legacy, not the QML UI | All demoted to historical evidence and removed from the 2.0.0 queue |

## 2.0.0 Unattended Hard Contract

Each round must be executed in the following order. If any step fails, it will stop. No guessing or automatic bypassing:

1. Record repo root, branch, HEAD,`main`, `git worktree list --porcelain` and a complete dirty path; the current directory must still be the master checkout of the target branch, and identity changes stop immediately.
2. run `ui-migration-scope-guard.ps1`. Freezing hash changes, new backend paths, missing baselines, or main moves are hard failures; guard/baseline/thresholds must not be changed to create a pass.
3. Use the only E disk build directory for this round to build QML executable and three QML-only tests; the build directory must not reuse the old CMake cache. If the build fails, the blocking will be recorded without modifying CMake or bypassing the backend.
4. Use the only staging directory in this round to execute entry contract, unit and smoke. All results must come from the same staging, the same executable hash, and the same branch/commit; the old directory can only be used for comparison, and the current results cannot be entered.
5. Missing fixtures, missing tests, skipped, timeouts, QML errors, undefined window levels, or bridge gaps can only be marked `blocked`/`not-run`. They cannot be rewritten as "diagnosis passed."
6. Only after passing U4 will the 17 design frames of U5 be compared. Screenshots must record the status and differences frame by frame, not the overall look and feel; U5 stops at the UI boundary when it finds a gap in the backend.

## Freezing Objects and Stopping Actions

- The frozen engine/source/pipeline/sink/media/gfx/ngx/shader/CMake/old Win32 path cannot be edited; the existing content will not be rolled back, rearranged, or patched.
- QML pages can only call existing bridge/facade. When new fields, new commands, new processing sequences, new runtime libraries, or new output capabilities are needed, record the interface gap, stop the interaction point, open a new backend plan and branch, and obtain authorization again.
- Disable running for UI migration `scripts/gates/delivery.ps1`, `scripts/perf-ui-migration.ps1`, R5.3 performance/capture/export gate; disables advancing U2–U6 with their results.
- Only after the current evidence of U0–U6 is complete and accepted by the user can we discuss deleting the old UI, changing the default entry, merging, pushing or releasing; these actions do not belong to unattended authorization.

## R5.3 final caliber

R5.3 **Unbeaten, uncommitted, untagged, and no longer part of the 2.0.0 UI migration queue**. Passed TrueHDR/independent LUT, some software short tests, 1080p120 and 720p60 real capture can only be used as narrow-range historical evidence. Four rounds of fixed performance have not passed, 4K input still fails with 0 frames, Media Foundation real card export is not completed, high-load audio issues have not been finally explained, and the complete backend threshold has not been closed. Any subsequent documentation must not refer to R5.3 as completion, preconditions, or QML progress.

## Four audits: Control evidence sources to prevent unattended root directory changes

This re-examination found that although the previous version of scope guard would freeze out-of-bounds path hashes, it still accepted `-Root` and `-Baseline` Parameters; unattended calls may bypass the current frozen contract if another checkout or another baseline is passed in. Both baseline and guard are also uncommitted files, and their own changes cannot be regarded as reliable control points.

Already `scripts/acceptance/ui-migration-scope-guard.ps1` Change to:

- Fixed warehouse root directory `C:\Users\123\Desktop\Veyra DLSS Video Player`, branch `codex/ui-qml-migration-20260925`, `main=df41580f7fa0d2b26718f355640470e8cb94b324`, baseline path and guard's own path; calling parameters cannot replace these identities;
- The baseline records the SHA-256 of the guard; during verification, check that the guard hash and baseline schema/path/branch/main have not drifted;
- Baseline and guard must be tracked and the Git working tree is clean. If either of the two control files is not included in Git or is modified, it will stop directly and cannot continue to build or test;
- Continue to freeze the existing engine/source/pipeline/sink/media/shader/CMake/old Win32 dirty content. Adding out-of-bounds paths and freezing hash changes still directly fail.

This hardening has been submitted via local control `53a2d31c6b34f74b7b6d2953ee2caaec63d44e1d` Done; this commit is not equivalent to merge/push/release. After re-verification, U0 has passed, but U2–U6 are still not allowed to skip stages for execution.

## Five audits: freeze historical build residues and add stage reviews

When preparing the control file, I found that scope guard had completely ignored the source code root directory. `veyra_preset_library_tests/`, `veyra_qml_easing_tests/` and `veyra_qml_quick_tests`. There are a total of 405 untracked files in these three directories. Although they are remnants of historical builds, they may still be overwritten or added during unattended periods; ignoring them will distort the frozen contract. This ignore has now been removed, and the regenerated baseline records 582 initial change paths, of which 474 out-of-bounds paths are frozen. The remaining files are processed according to their respective SHA-256 and will not be deleted or treated as QML source code.

The plan synchronizes the inter-stage review: after U0, before and after the construction of U2, after the entry contract, after the end of U3, and after the end of U4 smoke, the scope guard of fixed root/branch/main must be re-run. The stage directories are still all placed in `E:\项目\Veyra`, but the builds and tests themselves may trigger changes to artifacts or scripts within the source code; any frozen hash, control file, branch, or main pointer changes must be stopped before the next phase. In this way, the old "check once at the beginning and run all the way through" method can no longer bring contamination in the middle into the results.

The local commit chain of the control file is `3827a51`, `07a726b`, `094e5b4`, `2093a20`, `8187b73`, `53a2d31`;baseline and guard have been tracked + clean. The final U0 guard result is written `E:\项目\Veyra\logs\ui-qml-migration-20260927\scope-guard\u0-final.json`: `status=pass`, `currentChanged=582`, `frozenChecked=474`, `failures=[]`. The U1 read-only bridge audit has also passed; U2–U6 have still not been executed.

## Current stage status (the only active status after closing)

- U0: **passed**. Control files, branches, main pointers, and frozen paths have all been reviewed.
- U1: **Passed**. Bridge/facade read-only inventory completed, gaps registered; no backend links modified for UI.
- U2–U6: **Not executed**. The next round can only start from U2, a new E disk build/staging/log/TEMP must be created and guard reviewed by stage.
- R5.3: **Unbeaten**, has been removed from the 2.0.0 UI queue; any R5.3, delivery, performance, capture, or export results cannot advance to U2–U6.
