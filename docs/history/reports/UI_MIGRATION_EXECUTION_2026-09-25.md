# Veyra 2.0.0 unified execution records
Update time: 2026-09-27 (three sections of Codex follow-up decisions have been supplemented; 17 screens/42 animation acceptance contracts have been completed; this round only documents)
Current branch: codex/ui-qml-migration-20260925
Current HEAD: 53a2d31c6b34f74b7b6d2953ee2caaec63d44e1d (scope guard controls submission)
baseline initial snapshot:babebbb24ab1eaaf677d78c17ed3d63b8b9fbaec
main: df41580f7fa0d2b26718f355640470e8cb94b324
Merge/push/Release: neither happened.

Unified requirements roadmap: [2.0.0 complete upgrade and recovery plan](../plans/UI_V2_0_0_MASTER_PLAN_2026-09-27.md). Checked against Claude's original user instructions, three subsequent Codex real user messages, approved prototypes, and fixed Git revisions. It is not a new construction authorization: it is still subject to AGENTS's UI-only contract, and the backend is separately authorized, branched, and accepted. The old S/G/B/R/U numbers are only for traceability, no new parallel queues will be opened, and the old Goal will not be restarted.

### Conclusion of this supplementary review
- Codex `01a0dbab…`, `01a0dd72…`, `01a0de1a…` The handover/correction has entered the master plan C01–C06;`36dd851 / 8a1be6a / 7444a2d / babebbb` Plans and partial results/untested boundaries are retained. Historical Goal auto-continuation text does not count for new authorization.
- The design is still there: 16 core files relative `5f307fc` Only CRLF/LF differences; one original screenshot helper was later modified, and two were added later, so it is not false to claim that all bytes have not changed. This round is not rendered and external font loading is not verified.
- P5 is broken down into design source/deviation permission, 17 screen mappings, 42 complete animations, CUI01–CUI05 extension defects and exit conditions. Font substitution, solid color posing as blur, and playbar shifting cannot be approved by default.
- Mainline priority, 1.4.4 rollback and old UI protection remain unchanged; all 17 screens, 42 animations and delayed defects are still subject to complete acceptance.

## Complete 2.0.0 Current Progress
| Stage | This confirmation status | Next step/release conditions |
|---|---|---|
| P0 safe takeover | The document audit baseline has been established; the back-end construction authorization has not been restored | The backend must clarify new authorizations, branching strategies, and per-slice protection contracts |
| P1 original R5.3 | Unresolved; the old implementation has partial evidence and has not yet been closed. | Check the candidate identity/fixture immediately after P0 and reproduce the first clear defect |
| P2 NR/original chain | There are implementations and historical restorations, but not full acceptance | Layers 1–4, legacy default/low latency, time history/anti-flash and protection verification |
| P3 R5.4/R5.5 | Not accepted | Fixed order equivalence precedes sorting, nodes must actually execute |
| P4 full functionality | Partial implementation, partial bridging and backend gaps | Press F01–F24 and vertical slice completion, not delivered as gray button |
| P5 Design and Interaction | 17 screens, 42 motion effects, and CUI01–CUI05 have not been fully accepted. | Verify screen by screen/motion effect/real playback according to P5.1–P5.5 of the overall plan. Unapproved deviations will not be released. |
| P6 total regression | Not executed | All products of the same candidate version are returned, and failure/skipping shall not be counted as pass. |
| P7 candidate package | Not executed | Clean environment, dependencies/licensing, configuration migration and fallback evidence |
| P8 final delivery | Unauthorized, not executed | Deletion, merge, push, and release of the old UI must be confirmed separately before proceeding. |

The next door to restore the complete upgrade is the explicit authorization of **P0 → P1.1**, which is not the immediate start of R5.3 this round. The current executable scope is still the original UI-only contract; interface gaps are recorded and stopped, fake controls are not installed, and the full performance matrix is no longer run. This round only revise the plan, AGENTS/guard/baseline and existing source code remain. The previous QML build and smoke passes are still real partial results, and are not equivalent to R5.3, design animation or full 2.0.0 passes.

## 2026-09-27 Earlier UI stop-loss contract and evidence (historical records, the safety lock before P0 is still valid)
- The current workspace fact has been checked: the main checkout is in `codex/ui-qml-migration-20260925`,and `main=df41580` Branch isolated, but not managed linked worktree; not merged, not pushed, not released, old Win32 not deleted.
- Used before `VEYRA_BUILD_QML_UI=OFF` + `veyra.exe` The results are all downgraded to legacy historical evidence; QML only accepts `VEYRA_BUILD_QML_UI=ON`, `veyra_qml_ui.exe`, separate staging and matching `qml/Veyra/qmldir`. 
- Acceptance scripts have been tightened:`qml-ui-smoke.ps1` only qml is allowed,`FixtureRoot` It no longer points to the old fixture by default, and the playback fixture fails by default if it is missing; the output /TEMP is generated uniquely under the E disk root each time `run-*` Table of contents;`run-unit-ui-migration.ps1` Only three QML tests are allowed to be executed from the same QML staging; entry contract's `-QmlBuild` Must be explicitly provided and rejected `qt-probe-*`, use a unique run directory each time; stage's `-Build`, `-App`, `-Release` All must be provided explicitly.
- U4 (operation/interaction) and U5 (17 frame design comparison) are two independent gates. Any bridge gaps are only registered and do not modify engine/pipeline/source/sink/media/gfx/ngx/shaders/CMake.
- The fifth audit made up for the remaining historical blind spots of scope guard:`veyra_preset_library_tests/`, `veyra_qml_easing_tests/`, `veyra_qml_quick_tests` No longer ignored overall, the current 405 residual files are frozen with the baseline. Guard must be re-run after build, entry/U3, and smoke. Early guard results cannot be reused during stage switching.
- The unattended rounds after this article must run scope guard first; scope guard, entry contract, and QML-only test will stop if any one of them fails. R5.3/R5.4/R5.5, delivery, performance, capture matrix, and export gate are not part of the active queue for this execution record.

## current facts
| project | fact | in conclusion |
|---|---|---|
| Git isolation | The current directory is in an independent branch, main has not been merged | Branch isolation still holds |
| Worktree | Currently, the main checkout switches to the isolated branch, not the Codex managed linked worktree. | Should not be described as linked worktree |
| Submitted range | Contains engine/source/pipeline/NR/export/color changes between 1530844 and babebbb | Historical backend submissions are frozen, regardless of UI completion; authorization must be judged independently at that time |
| Uncommitted range | CMake, old AppShell, engine/pipeline/shader, R5.3 scripts and tests still have dirty paths | Hash frozen after baseline |
| False detection entrance | Old evidence using E:\项目\Veyra\build\ui-qml-migration-20260925, VEYRA_BUILD_QML_UI=OFF, veyra.exe | Cannot be used as QML evidence |
| Correct entrance | QML using VEYRA_BUILD_QML_UI=ON, veyra_qml_ui.exe and standalone staging | Subsequent QML gate will only recognize this entry |
| R5.3 | There are historical implementations and partial passes, but performance and other acceptances have not been closed; this round only fixes QML build/test, and does not fix or re-test R5.3 | Unresolved, frozen; cannot be counted as completed |

For a detailed list of cross-border violations, see UI_MIGRATION_SCOPE_AUDIT_2026-09-27.md.

## Completed UI side basics
- QML pages, components, Qt entries and bridges already exist in the current branch;
- The build script has been changed to explicitly differentiate between qml/legacy, locking the target executable when building;
- The staging script requires a single UI executable to prevent the old veyra.exe from being mixed into the QML app;
- The unit script only looks for three QML tests and no longer scans all back-end tests;
- Entry resolver / contract / QML smoke has added entry consistency check.

The code state itself is not equivalent to gate passing. This round has rebuilt and executed the entrance, QML single test and automatic smoke. The results are shown in the table below and `docs/UI_MIGRATION_REPAIR_2026-09-27.md`;Does not replace full interactive, visual or backend acceptance.

## Current to-do (only these are allowed)
- [x] U0: Control file commit and final scope guard completed. old results `status=pass`, `currentChanged=178`, `frozenChecked=71` For historical records only; the current baseline is `initialChanged=582`, `frozen=474`, including a total of 405 files remaining in the three source code root directories. guard fixed root/branch/main/baseline, both baseline and guard are tracked + clean; the final result is `status=pass`, `currentChanged=582`, `frozenChecked=474`, `failures=[]`, for evidence see `E:\项目\Veyra\logs\ui-qml-migration-20260927\scope-guard\u0-final.json`. 
- [x] U1: Read-only inventory of QML bridge's consumption of existing engine APIs, recording interface gaps; see `docs/UI_MIGRATION_BRIDGE_AUDIT_2026-09-27.md`. Frozen links are not modified.
- [x] U2: brand new `qml-fixed` Build Complete 387/387, Real `app-fixed` Staging includes QML UI, three test programs, offscreen plug-in and QtTest module; CMake is not changed or the backend source code is frozen.
- [x] U3: Entry contract 7/7, three QML-only test programs passed 3/3; Quick internal use cases 9/9, zero failures, zero skips. The final result is `unit-final/summary.json`. 
- [ ] U4: Automatic smoke 8/8 passed, including file playback and capture dialog entry; complete manual interaction, window level, DPI, full screen and visual/text experience acceptance have not yet been completed, and the entire U4 is not marked as passed.
- [ ] U5: Screenshots/interactive comparisons of 17 design frames;
- [ ] U6: Organize the evidence and submit it to the user for acceptance.

### This round of restorative repair is closed
- Run: `repair-overnight-20260927-035400`;Evidence root directory:`E:/项目/Veyra/logs/repair-overnight-20260927-035400`. 
- The actual recurring QString type misuse, script parameter passing, scratch directory contract conflict and Qt test deployment missing items have been fixed; the build/test target and timeout limits have been tightened, and the QML cache is written to the E drive directory of this round.
- The scope guard passes at each stage; the hash comparison before and after independence is `checked=474, changed=[]`, 405 of which are remnants of existing builds, not 474 back-end source code files. The result after the document is closed is `guard-final.json` shall prevail.
- There are no commits, guard/baseline changes, frozen backend rollbacks, main merges, pushes or releases in this round; no unattended Goal has been restored. The remaining U4/U5/U6 are not within the automatic advancement range of this round.
- There was a broader authorization for engine modifications in 09-25, and all historical backend changes cannot be retroactively deemed unauthorized based on the UI-only contract of 09-27.

## Explicitly move this target
"Move out" here only refers to moving out of the current UI to perform subtasks, and does not mean canceling the original 2.0.0 feature upgrade. The requirements and item-by-item gaps have been filled in Section 2.1 of the general plan; the independent function construction plan has not been completed, and the frozen backend has not started automatically.
R5.3 multi-instance color correction, R5.4/R5.5, EffectChain/GraphDescription new capabilities, NR multi-instance, color shader, export queue, trim, capture/decoding/audio/frame generation links are not part of the 2.0.0 UI migration. Any changes to them must be stopped and authorized separately.

## evidence path convention
Each round is generated by UTC time plus a random suffix `<run>`, and record the actual path in WORKLOG:
- Build:`E:\项目\Veyra\build\ui-qml-migration-20260927\<run>\qml`; 
- Testing/staging:`E:\项目\Veyra\tests\ui-qml-migration-20260927\<run>\app`; 
- log:`E:\项目\Veyra\logs\ui-qml-migration-20260927\<run>\`; 
- Temporary directory:`E:\项目\Veyra\tmp\ui-qml-migration-20260927\<run>\`; 
- entry contract and smoke will also generate unique `run-*` subdirectory and write out the real directory in JSON; old `ui-qml-migration-20260925`, `qt-probe-*`, `goal\r5.3` The catalog is not admissible as current evidence.

Not executed items must explicitly say "not executed" and must not be replaced with old Win32 or R5.3 results.
