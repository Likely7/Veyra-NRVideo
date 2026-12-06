# Veyra QML interface recovery sub-scheme (history range preservation)
Date: 2026-09-27
Status: Complete 2.0.0 roadmap has been completed by [Full upgrade and recovery master plan](UI_V2_0_0_MASTER_PLAN_2026-09-27.md) take over. This document retains the scope, facts and gaps of the UI stop loss phase and no longer defines all 2.0.0.
Branch: codex/ui-qml-migration-20260925
Starting point: main `df41580f7fa0d2b26718f355640470e8cb94b324`;The initial snapshot of scope baseline is `babebbb24ab1eaaf677d78c17ed3d63b8b9fbaec`;The current control submission is `53a2d31c6b34f74b7b6d2953ee2caaec63d44e1d`. 

2026-09-27 The latest requirements have reconfirmed the complete UI redo and new capabilities. The original R5.3 must be closed first, and UI-only cannot be used instead of complete delivery. Unify the execution sequence and demand ledger and see the new master plan; the progress is still only recorded in `UI_MIGRATION_EXECUTION_2026-09-25.md`. None of the old S/R/U queues should be automatically restarted directly.

**The current construction boundary has not yet been unfrozen:** Only the plan is written in this round; AGENTS, scope guard and baseline are retained as they are. The backend freeze continues until code start confirmation is obtained and the explicit control contract migration for the new solution P0 is completed. The following UI-only entries are a record of this protection phase and are not a permanent removal of new 2.0.0 features.

Current stage status (2026-09-27 restorative repair): U0/U1 retains existing evidence; this round U2 **passed** (new QML build and real staging), U3 **passed** (entry contract 7/7, three QML test programs passed, Quick use case 9/9). U4 **Only automatic smoke 8/8 passed**, complete manual interaction acceptance has not been completed; U5/U6 has not been executed. See evidence `docs/UI_MIGRATION_REPAIR_2026-09-27.md`. This report ends this turn without automatically advancing the remaining stages or reverting to the old unattended Goal.

## 1. Goals and Boundaries
The currently executable UI migration sub-goal is: migrate the approved design draft to a QML interface and let it consume existing product capabilities. It is not a complete 2.0.0 feature upgrade list; users have reconfirmed this round that the upgrade still includes new and modified features, and the requirements remain in Section 2.1 and will not be canceled due to the suspension of back-end construction. After migration, users can use the playback, capture, settings, presets, export and dialog entries that have been connected to the bridge in the QML portal; capabilities that have not yet been connected must be clearly displayed as interface gaps and cannot be covered up with fake controls or back-end modifications. Functional semantics continue to be provided by the existing engine, and the interface does not redefine the processing chain.

### 1.1 First principles of boundaries

UI migration only changes the presentation layer and input adaptation layer. The existing source, engine, pipeline, sink, media, shader, runtime library, timestamp, queue and output semantics are all external contracts of this round. The data required by QML is first searched from the existing snapshot/facade/bridge; if it cannot be found, it will be displayed as "Not connected/untested" and registered. It is not allowed to add back-end fields or change the processing chain in order to fill in a control. Any action that turns a UI gap into an engine/pipeline change is considered a scope failure and must be stopped and another backend task started.

The current branch already contains a batch of historical backend changes, so the results of this round of QML operations can only be used as "evidence of the UI entry of this branch", and cannot be claimed to be equivalent to the original links, completion of R5.3, or no performance regression. These contents are frozen by the scope baseline and will not be rolled back, modified, or counted towards UI completion. Historical authorization must be judged based on the user instructions at the time of occurrence. The tightened boundaries on 2026-09-27 cannot be used to retroactively determine that all 09-25 backend changes are unauthorized. Scope audit see `docs/UI_MIGRATION_SCOPE_AUDIT_2026-09-27.md`. 

Modifications allowed:
- qml/**
- apps/veyra-qml/**
- QML adaptation layer: src/ui/Qml*.cpp, include/veyra/ui/Qml*.h, ThumbnailProvider.*
- tests/qml/**, tests/unit/Qml*, tools/qt_probe/**
- Approved design draft prototypes/ui-redesign-2026-09-25/**
- QML migration-specific build, test, and acceptance scripts
- docs/UI*, docs/WORKLOG.md

Modifications prohibited:
- src/engine, src/pipeline, src/source, src/sink, src/media, src/gfx, src/ngx, shaders
- include/veyra/engine, include/veyra/pipeline, include/veyra/source, include/veyra/sink, include/veyra/media
- CMakeLists.txt, old Win32 apps/veyra/ui/AppShell.cpp
- New features or refactoring of export, capture, decoding, audio, frame generation, NR, color processing chain
- R5.3 multi-instance color correction, R5.4, R5.5, and any new backend capabilities

If the QML page finds that the existing interface lacks data, first record the "interface gap" and stop at that point; the engine must not be modified to allow the page to pass. Back-end capabilities must be branched out, authorized, and accepted.

## 2. Existing backend changes and frozen scope
The current branch already contains commits such as GraphDescription, source metadata, EffectChain, Video HDR, Preset Library, NR multi-instance, trim-aware export, export queue/rate control, and R5.3 color chains. They are not rolled back, modified, or counted toward 2.0.0 UI completion; UI_MIGRATION_SCOPE_BASELINE_2026-09-27.json records and freezes its current state.

These changes were not accepted by the new link. Old R5.3 performance, delivery, complete unit or real capture results can only be used as historical evidence and cannot be used as proof of QML migration.

### 2.1 2.0.0 Original new/modified demand ledger (retain the demand and do not restore the old automatic execution queue)

Source: Git `5f307fc:docs/UI_MIGRATION_MASTER_PLAN_2026-09-25.md` Sections 0, S2, S4, 6, and this round of users’ reconfirmation of the scope of function upgrades. The old UI-only correction document removed the back-end construction from the active queue, but this action should not be equated with withdrawing the original product requirements. The table below is a requirement and gap tracking, not an authorization to start work on the new backend or a certificate of completion.

| original demand | There is evidence/gap | Subsequent acceptance boundaries |
|---|---|---|
| NR overlay, instance independence, sequence adjustment, anti-flicker repair | The branch has a history of NR multi-instance modifications and is currently frozen; the anti-flicker and complete upgrade effects cannot be judged based on this. | Single/multi-layer correctness, runtime compatibility, historical reset, low latency and old path regression, separate acceptance |
| Node editing and actual execution, list/node presets are saved separately | There are already pages and some preset capabilities; the node preset export has not yet been accessed. | Do not replace execution and export passes with canvas/save passes; frame generation must be last, only frame generation is followed after HDR |
| Independent multi-instance color correction/LUT, color correction by group restoration | R5.3 has implementation and partial narrow verification, but the whole has not been accepted; it cannot be written as solved | Single pre-color grading maintains the original fusion path; multi-instance accuracy and performance pass thresholds respectively |
| Customize export resolution, clip range, multi-file queue, CBR/VBR/constant quality, preset export and remaining time | There are some back-end implementations in history, which does not mean that the entire group is completed; the node default export gap, and the MF real card acceptance is not completed. | Check resolution, duration, audio/video synchronization, rate control, cancellation/failure recovery item by item; NVENC and MF are recorded separately |
| Subtitle function and four levels of stroke: none/thin/medium/thick | Current interface gap related to bridge audit record subtitles | Cannot be done with disabled controls or static windows as a function |
| Audio output device selection, stereo downmix | The bridge interface is currently missing and follows the system default device. | Device switching, downmixing and synchronization must have real evidence and cannot be completed until the UI is changed. |
| Screen capture thumbnail | The original plan clearly requires that this round of special acceptance has not been completed. | Thumbnails must be associated with the real window/target and cannot be passed through placeholder images. |
| Settings page, playback position memory, default decoding/screenshot directory, unified presets and management | Already have some UI/persistence capabilities; full interaction still awaits U4, not completed by the entire set of markers | Saving, restoring, and old configuration migration are verified item by item; capture session recovery is still a known gap |

The final decision of retaining the original plan: only display and submit FPS, without adding physical display FPS function; the previous displayFps placeholder field cannot be mistakenly listed as a new requirement that must be added. The authorization restrictions for deletion, merge, push, and release of the old UI remain unchanged.

**R5.3 Current status: unresolved, frozen, cannot be replaced by passing QML automatic testing of this round. ** `docs/WORKLOG.md` The historical records of 2026-09-27 show that the TrueHDR and six independent LUT narrow tests have passed, and the 1080p120 NV12/720p60 MJPEG capture short test has passed; however, the four rounds of fixed performance have not passed, the full unit still fails/skips, the 4K MJPEG short test frames=0/exit=1, and the MF real card export has not been accepted. This is a summary of the historical evidence, there is no re-run of R5.3 this round, no inference of screen end-to-end latencies based on software counts or attribution of all failures.

Subsequent UI migration and function upgrade must be scheduled separately. Before starting the functional upgrade, the existing implementation, minimum change whitelist, dependencies, isolation/fallback points and acceptance commands must be clarified item by item; projects that need to change the frozen backend will still be stopped at the current boundary, and clear construction authorization must be obtained separately. Disable automatic modification of guard/baseline, lowering thresholds or resurrecting old R5.3 infinite retries. The above-mentioned functional construction plan has not yet been completed, and the demand account cannot be claimed to be a complete and executable upgrade plan.

## 3. UI-only stage
### U0 Audit and Isolation
First record the repo root, current branch, HEAD, main pointer,`git worktree list --porcelain` and complete dirty paths, then run scope guard and check the baseline. The current directory is the isolated branch of the main checkout and must not be written as managed linked worktree; "branch isolation is established" does not equal "the working tree is clean" or "the backend link is correct". guard only recognizes fixed warehouses and fixed branches `codex/ui-qml-migration-20260925`,fixed `main=df41580f7fa0d2b26718f355640470e8cb94b324` and fixed baseline; baseline and guard must have been incorporated into Git and the working tree is clean, and the evidence source cannot be replaced by parameters. The current final baseline records 582 changes and freezes 474 cross-border paths. If any identity, pointer, control file status or frozen hash is inconsistent, it will stop and the backend gate will not run.

### U1 interface read-only inventory
List the bridge/facade methods and status fields used by the QML page, mark the gaps, and the product is fixed as `docs/UI_MIGRATION_BRIDGE_AUDIT_2026-09-27.md`. It only fixes the signal, serialization, thread and life cycle issues of the QML adaptation layer without changing the engine/pipeline behavior; if the page lacks backend fields, U1 records the gap and stops the interaction point.

### U2 QML builds correctly
Use existing CMake configuration to `VEYRA_BUILD_QML_UI=ON` Build simultaneously `veyra_qml_ui`, `veyra_qml_data_tests`, `veyra_qml_easing_tests` and `veyra_qml_quick_tests`. Each round must explicitly provide a new E:\项目\Veyra build, log, and TEMP directories; directories that already contain CMake cache or any files must not be treated as a new round. Rerun scope guard once before and after the build; any frozen hash, branch, main, or control file state changes are stopped immediately. No modification is allowed before or after building `CMakeLists.txt` Or any frozen backend path; log block and stop if configuration/compilation fails. legacy `veyra.exe` Even if present, QML staging must not be entered.`build-ui-migration.ps1` only accept `-UiTarget qml`, and refuse to reuse non-empty build/TEMP/log; stage scripts `-Build`, `-App`, `-Release` All must be provided explicitly, and all three paths are on the E drive.

### U3 QML-only automated testing
First run the entry contract and write the results to the only run directory in this round; re-run the scope guard after the entry contract; then only execute from the same QML staging `veyra_qml_data_tests.exe`, `veyra_qml_easing_tests.exe`, `veyra_qml_quick_tests.exe`. The three tests must exist in the staging, and the executable hash, branch, commit, and QML cache switches in the entry JSON must be consistent with the current run. Missing tests, timeouts, or failures prevent the next step; must not scan or execute all `veyra_*_tests.exe`, the test must not be passed from another staging. Run scope guard again after U3 ends.

### U4 QML smoke and interaction
Pass `qml-ui-smoke.ps1` Verify home, minimal, professional, node, export, settings, capture dialog, exit and available file open paths. The script can only accept QML entries;`FixtureRoot` There is no longer an old path default that fails when not explicitly provided or the file does not exist, only explicit `-AllowMissingPlaybackFixture` can be logged as skipped, and skipped still causes the process to exit 1. Rerun scope guard after U3 ends, before smoke starts, and after smoke ends; any failure stops immediately. Output and TEMP automatically create an empty run directory with UTC+random suffix each round. Interaction verification separately records page switching, menu/pop-up window, drag and drop, playback control, setting save, full screen and DPI; only use the command line parameters actually supported by the QML program and save stdout/stderr/QML logs.

### U5 design consistency
Only after the U4 operation contract is approved, compare it one by one. `prototypes/ui-redesign-2026-09-25/` 17 frames to verify page structure, window hierarchy, proportion, static layout, animation, menu, pop-up window, full screen and DPI behavior. Each frame records screenshots, status (pass/fail/not-run) and difference elements separately; differences must be located in the frame/element and cannot be passed by "looking similar". U5 is not allowed to reversely request engine/pipeline modifications; when the design draft conflicts with the existing bridge, the interface/design gap will be recorded and stopped at the UI boundary.

### U6 Seal before user acceptance
The only **UI entry** for acceptance staging is `veyra_qml_ui.exe`, while retaining the required `veyra_qml_data_tests.exe`, `veyra_qml_easing_tests.exe` and `veyra_qml_quick_tests.exe`;Not only one exe can exist in the entire directory. Qt plug-ins, QML modules, dependent DLLs and approved components must still be present. Not allowed to mix in `veyra.exe`, back-end test or probe; the old Win32 source code will not be deleted yet. Save build, entry, unit, smoke, screenshot and scope guard evidence and update execution documentation. After the user clearly accepts it, we will discuss deleting the old UI, switching the default entry, merging main, push or release.

## 4. Unattended Hard Rules

### Closing conditions for this round of restorative repair (2026-09-27)
- The current mandate is to fix confirmed issues, not to automate the entire U2–U6 phase or restore old goals. After this round of targeted repairs and verification is completed, a report must be issued and concluded.
- Audit findings must point to specific files, actions, or evidence of failure; "audit again" must not be treated as an infinite new to-do, nor must it be committed by rewriting baseline/guard, rewriting hashes, or creating control commits for guard.
- The same failure can only be retried after proposing a new, verifiable reason and making minimal modifications; if the repair fails twice, the block will be recorded and stopped. Repeating the original command to consume the quota is prohibited. Individual tests are still limited to a maximum of 300 seconds.
- The backend freeze remains in effect. If the actual build fails and the frozen path is located, keep the log and report it; do not roll back the entire batch of backend changes with a general "repair/restore" command.
- This section is an execution constraint, not an external billing circuit breaker; before the server limit is configured, it will not be claimed that over-consumption has been prevented, and a new round of unattended service will not be automatically started.

Run each round first and save the original output:
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/acceptance/ui-migration-scope-guard.ps1

Scope guard failures must stop and report the path, hash, and reason. Guard, baseline, thresholds or test entries must not be modified to create a pass; guard and baseline themselves must remain Git tracked + clean and cannot be bypassed with another file. Each stage only recognizes the JSON and logs of the current run directory; old logs cannot replace the results of this round. The script exit code is 0 but the result JSON is missing, fields do not match or contain `skipped` Time cannot advance. Build, staging, TEMP/TMP, unit, smoke, screenshots and logs must use the unique E:\项目\Veyra directory for this cycle; reusing old staging or fixed run directories is prohibited. Not allowed to run `scripts/gates/delivery.ps1`, `scripts/perf-ui-migration.ps1`, R5.3 performance/capture/export gate to advance UI progress. When it is found at any stage that the frozen path needs to be modified, the real interface is missing, the entry is inconsistent, the test is missing, or the fixture is missing, the status can only be `blocked`/`not-run`, the unattended process must stop at this stage.

### 4.1 Recommended Single Round Catalog Contract

make `<run>` Add a random suffix to the UTC time and log the full path in WORKLOG:

```text
E:\项目\Veyra\build\ui-qml-migration-20260927\<run>
E:\项目\Veyra\tests\ui-qml-migration-20260927\<run>\app
E:\项目\Veyra\logs\ui-qml-migration-20260927\<run>
E:\项目\Veyra\tmp\ui-qml-migration-20260927\<run>
```

U2–U4’s `build`, `staging`, `unit`, `smoke` and entry contract must refer to this set of directories; entry contract's `-QmlBuild` Must explicitly point to this round of build and reject `qt-probe-*`;any parameters still point to `app\veyra.exe`,old `qml-app`, old fixed staging or history `goal\r5.3` , it will be regarded as an entry error and the operation will be stopped. smoke's actual evidence directory will regenerate a unique `run-*` subdirectory, the resulting JSON must record the actual directory.

## 5. Complete the definition
The 2.0.0 QML UI migration can be marked complete only if all of the following conditions are met:
1. U0–U6 currently have complete evidence and the product is in E:\项目\Veyra;
2. scope guard passes, the frozen backend path has no change;
3. QML build, QML-only testing, entry contract, smoke and design consistency acceptance passed;
4. New back-end features, old Win32 tests, or FPS submission are not considered as the basis for passing the UI;
5. No deletion, merging, pushing or publishing is performed until the user explicitly accepts it.
