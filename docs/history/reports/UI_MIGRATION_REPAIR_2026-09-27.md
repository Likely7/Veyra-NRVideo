# QML restorative repair report (2026-09-27)

## Conclusion and boundaries
This round fixes the identified QML build, deployment and acceptance script failures and does not continue the old R5.3 target. The new build, entry contract, three QML test programs and eight automatic smokes have been passed; the complete interaction/visual, back-end equivalence and performance have not yet been accepted, and the entire migration or all historical issues cannot be declared completed.

There is no evidence of behind-the-scenes model routing or so-called "downloading" identified in this report; no model, provider, or account billing configurations have been modified. Engineering defects and routing reasons are different conclusions.

The warehouse is `C:/Users/123/Desktop/Veyra DLSS Video Player`, branch `codex/ui-qml-migration-20260925`. This is a separate branch on the master checkout, not a managed linked worktree. HEAD keep `53a2d31c6b34f74b7b6d2953ee2caaec63d44e1d`, main remains `df41580f7fa0d2b26718f355640470e8cb94b324`; There are no new commit/tag, merge, push or release in this round. Frozen backend, CMake, old AppShell remain intact, no blind rollback. 09-25 had a wider back-end authorization, and all historical work cannot be retrospectively determined to be unauthorized based on the boundaries of 09-27.

## Confirmed issues and fixes
| document | Issues and minimal fixes |
|---|---|
| `tests/qml/QuickSmokeTests.cpp` | New build reproduces C2665: QString is incorrectly passed into fromLocal8Bit; use applicationDirPath + QDir instead to construct staged qml path |
| `scripts/run-unit-ui-migration.ps1` | The string array parameter is changed to a named hashtable; the pre-built scratch is cancelled, and the data test that rejects the existing directory is created by itself; the timeout limit is 1–300 seconds |
| `scripts/acceptance/qml-ui-smoke.ps1` | Similar parameter transfer repairs; the upper limit of ExitAfterMs is 270000, plus 30 seconds, the margin will not exceed 300 seconds |
| `scripts/stage-ui-migration.ps1` | File check confirmed that the offscreen plug-in and QtTest module are missing; scan Quick Test imports and deploy qoffscreen.dll with Qt installed, check QtTest/qmldir |
| `scripts/acceptance/resolve-ui-migration-entry.ps1` | Force check the above two dependencies and record the offscreen hash and QtTest paths |
| `scripts/acceptance/test-ui-migration-entry-contract.ps1` | Positive examples to complete dependencies; add two counterexamples of missing offscreen and missing QtTest |
| `scripts/build-ui-migration.ps1`, `.cmd` | Limited to four QML targets, no more transparent transmission of any build targets/options |

The unit/smoke sub-process sets the stderr log, and explicitly writes the QML cache to the TEMP subdirectory of the E disk in this round, without modifying the global environment. The plan corrects the contradiction between "one UI entry" and "only one exe allowed" and retains three test programs; the recovery manual adds real staging steps and limited retry/stop conditions.

For the first time, the data test of unit reports that scratch exists and easing times out. The initial stderr alone is not enough to prove that all timeouts are caused by missing offscreen; the missing items come from file inspection, and the retest will pass after filling them in, without filling in the failure reasons.

## verification evidence
Run: `repair-overnight-20260927-035400`. The following log paths are based on `E:/项目/Veyra/logs/repair-overnight-20260927-035400`. 

| examine | result | evidence |
|---|---|---|
| first build | C2665 real failure, keep the original log | `build-qml.log` |
| New directory build after repair | 387/387, exit 0 | `build-qml-fixed.log` |
| Entry contract | 7/7, failures=0 | `entry-contract-fixed/run-20260927T040503574Z-439d5f62/result.json` |
| QML single test | All three programs pass/exit 0 | `unit-final/summary.json` |
| Quick internal use cases | 9 passed, 0 failed, 0 skipped | `unit-final/veyra_qml_quick_tests.log` |
| automatic smoke | 8/8, both exit 0 | `smoke/run-20260927T040646067Z-1b47552e/result.json` |
| Six PowerShell script syntax | Zero syntax errors | `syntax-final.json` |
| Parameter counterexample | Reject backend target, unit/smoke for more than 300 seconds | `script-checks.json` |
| Frozen item independent hash before and after | checked=474, changed=[] | `frozen-comparison.json` |

Scope guard has passed at each stage; the final result after the document is closed is written `guard-final.json`, Failure shall not be completed with an early result report. The 474 items include 405 existing generated remnants, which is not equal to 474 back-end source code files; guard/baseline has not been changed in this round.

Eight items of smoke: home, minimal, professional, node, export, settings, capture dialog, professional playback. The actual log does not match the retrieved QML references/types/syntax, object creation, missing module and load failure errors. Play the record sourceAccepted=173, realSubmitted=173, realPresented=168, generatedPresented=0 and exit normally; these are software counts, not physical screen framerate or backend regression-free proof.

## Product and execution portal
- Backup before repair:`E:/项目/Veyra/archives/repair-overnight-20260927-035400`, containing 13 candidate files, tracked-before.patch, status-before.txt, frozen-before.json; not a full project backup.
- Successful build:`E:/项目/Veyra/build/repair-overnight-20260927-035400/qml-fixed`. 
- Runnable entry:`E:/项目/Veyra/tests/repair-overnight-20260927-035400/app-fixed/veyra_qml_ui.exe`. 
- runtime source:`E:/项目/Veyra/releases/1.4.4/final/Veyra-1.4.4-win64-portable`. 
- Fixture:`E:/项目/Veyra/tests/repair-overnight-20260927-035400/fixtures/test_av_1080p.mp4`;Copy existing local fixtures, see fixture-source.json for source/hash, old test results are not reused.
- TEMP root:`E:/项目/Veyra/tmp/repair-overnight-20260927-035400`. 

For the script entry and complete parameter contract, see the recovery manual: build-ui-migration.ps1 (qml), stage-ui-migration.ps1, test-ui-migration-entry-contract.ps1, run-unit-ui-migration.ps1, qml-ui-smoke.ps1 (this round ExitAfterMs=3500). The current round of build/staging/log/temp/fixture is explicitly passed in; for subsequent recurrences, the empty directory of run must be changed. The final order is `powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/acceptance/ui-migration-scope-guard.ps1 -Evidence E:/项目/Veyra/logs/repair-overnight-20260927-035400/guard-final.json` and `git diff --check`. 

## Incomplete and stopping conditions
- U2/U3 passed, U4 only passed automatic smoke; complete manual interaction/window/DPI/full screen, U5 seventeen-frame design comparison, U6 user acceptance has not been completed.
- DXC DLL discovery, VCINSTALLDIR and font directory warnings remain. Passing the test does not constitute visual, new machine carrying case, or release acceptance. The unit console may display `=3`, the judgment is based on the JSON of each program's status/exit.
- The frozen backend, R5.3, NR, and capture/export performance have not been re-verified; the old implementation of main has not been restored, and it is not claimed that the original link has been restored at an equivalent cost.
- Failure logs and build tracebacks are retained; staging contains junctions pointing to Release runtime and cannot be deleted recursively blindly.
- This report ends this turn without resuming unattended or extended auditing. Limited retry, test time limit and prohibition of changing guard manufacturing are only engineering constraints, not the server-side billing upper limit/external automatic circuit breaker.
