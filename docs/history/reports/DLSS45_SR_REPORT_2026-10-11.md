# DLSS 4.5 SR takeover results (2026-10-11)

Completed Claude's unfinished DLSS SR model selection and access. Leave K as default, add M and L; both list and node pages are selectable, and can be saved and restored with list/node presets, standalone mode sessions and node drafts. Use the currently approved DLSS 310.7 original and do not download or modify the DLL. Actual image quality is compared by users, this report makes no claims about image quality or performance improvements.

## Baseline and changes

- Native Claude session `56393e4a-57bd-464c-a461-310bf74a3ad2` In the end, the user requested that only the new super resolution be connected and the actual screen be tested by the user; Claude left 9 unsubmitted files. original tree `E:/项目/Veyra/worktrees/dlss45-sr-20261011` Leave it as is.
- independent branch `codex/dlss45-sr-handoff-20261011`, baseline main `049902bd941785d63199b025bb5b414da50bd53f`. The original patch, 9 files and 57 old working trees/504 dirty files are archived in `E:/项目/Veyra/archives/dlss45-sr-handoff-20261011`;Reuse and verify that Claude already has source-before.bundle and does not copy the complete project.
- Share settings → chain globals → graph → NGX transfer model. The six unsigned render-preset hints are explicitly set to K=11 / M=13 / L=12, and the model changes will cause the original image to be rebuilt. Inactive model edits will not require a rebuild when turning off SR or using RTX Video SR/FSR. Reject illegal model values.
- Complete the encoding and decoding of old PresetStore v31, PresetLibrary v12, and ChainSession v7; K can still use the old format by default. New model library/session writing `.dlss-sr` Next file, keep the old file; continue to update the same side file after returning to K to prevent the next error from restoring the old M/L.
- The "DLSS model" option is added to the professional list and node page. Only the Simplified Chinese/Traditional Chinese/English/Japanese translations of the two pieces of copy will be added, and the old translations will not be deleted. There are no changes to UI draw frequency, timer, GPU priority, NR, FG or other super resolution algorithms. The independent VFG mixed branch is not integrated.

## Construct and verify evidence

All products are located in `E:/项目/Veyra/{build,tests,logs,tmp,archives}/dlss45-sr-handoff-20261011`. 

Build command:`python -B -I E:/项目/Veyra/tmp/dlss45-sr-handoff-20261011/build.py`. Reorganize 34 complete dependency closure items according to the changed header files, and link GUI and related tests to 9 EXEs; retain DeckLink SDK and existing PS5 slice / dav1d / subtitle FFmpeg. Build successfully `build-20261011-204653` Taken 48.7 seconds; final build after fixing the test fixture `build-20261011-205014` It took 19.4 seconds and the product source did not change again. This is an incremental build that reuses verified mainline objects, and does not pretend to be clean or full re-editing.

Final GUI:`E:/项目/Veyra/tests/dlss45-sr-handoff-20261011/app/veyra_qml_ui.exe`;Show version `2.0.6-DLSS45-test-20261011`; SHA256 `b064968ae42b1bb21175b137c9d1ceebc4915fc34acfd6e3e492440ccd6afe43`. 

| verify | Results and evidence |
| --- | --- |
| Share settings, activate/deactivate model editing, diagrams and export parameter contracts | `harness/regress.py chain contracts` via log `dlss45/tests-20261011-204842` |
| Old configuration and K/M/L codec | Same turn `presets` pass;`library` Passed the final retest, log `dlss45/tests-20261011-205141`. Contains list/node/draft independent models, preset applications, import and export, old file protection and invalid data atomic rejection |
| RTX 5070 Actual NGX | `regress.py models`, the user's GTA original 4K material starts to drop to 1080p in 12 seconds, 1080p → 4K, and each model has 32 continuous moving frames. Three times of Create, 96 times of Evaluate, and three times of Release all returned `0x1 / Success`, SEH=0; each of the three models outputs f1/f8/f32 PNG |
| Output integrity | `verify-output.py` Check that the 9 PNGs are all 3840×2160, not black and not constant;`models/output-integrity.json` Save pixel statistics with SHA. Manual viewing of M-f32 only confirms the actual picture and does not evaluate image quality based on it. |
| List/node entry for normal GUI | `ui-smoke.py` Temporarily inject QML into the private running directory to drive the actual production bridge; cut M→L, save/restore list M, connect node SR, cut L→K and restore node L, and return to list M. All are completed.`ui-20261011-205634/selection`, 30.3 seconds, actual 1080p→4K, SR active |
| Restart session | `ui-smoke.py restart`, `ui-20261011-205851`, 5.2 seconds; restore list M, independent node L, and two presets, and return to list M. Production Main.qml bytes restored, test Loader removed |
| Original and workspace protection | The SHA of the donor 1626 file remains unchanged before and after the test;`protect.py verify` The original 57 trees/504 dirty files, Claude patch and 9 original files were checked item by item and passed. Newly added files are all text source code/documents and do not contain SDK, DLL, models or media. |

Current DLSS runtime: 310.7.0.0, 58,977,904 bytes, Authenticode Valid, SHA256 `BE6E434A94CA32499515EB62CA0E6C274526055D568D0426E4C652DCDFB6EE6E`. The test run directory reuses the existing original hard link; EXE/QML/shader replacement uses atomic replacement with new files and does not write to the original hard link.

## Failure records and restrictions

1. The first build failed because the new test mistakenly returned void `PresetLibrary::apply` Treated as result with accepted field; fixture corrected, rebuilt. The first library regression misuse is prohibited from overwriting by default. `put(entry)` Update existing entry; change to explicit `put(entry,true)` Passed the retest. Failure receipts are retained, and the original batch is not marked as passed.
2. Initial GUI restart driver wait `applying=false`, but when there is no film source, the settings need to be applied, so it stops at driver state0; this is not a model loss. When the driver is changed to have no video source, the session is directly checked and the independent retry passes. The product is not modified as a result.
3. When the GUI switches to K for the first time, Create takes 8.84 seconds; at 8.14 seconds, the existing watchdog reports no progress, and the stack is at `nvptxJitCompiler64.dll` / NVIDIA object loader, then Create is successful, the screen is restored, subsequent L/M switching and exit are normal. It shows that cold compilation of this driver can cause pauses and misleading unresponsive prompts; there is no hidden diagnosis or increased timeout to create a pass, nor can all cold starts be guaranteed to be fast. Finally launched with M for user testing.
4. The success returned by the interface proves that the preset hint is accepted and the screen is generated. The undisclosed internal model state of the runtime cannot be read. Other graphics cards, real capture cards, HDR, long-term memory stability and subjective image quality were not accepted in this round; there was no performance comparison in this round and the speed-up percentage was not reported.

## Delivery method

To start the private app normally, use `--data-dir E:/项目/Veyra/tests/dlss45-sr-handoff-20261011/profile --page pro` and existing `gta6-1080p30-60s.mp4`, current list M, 4K target, optical flow motion input, only SR is enabled. Configuration and cache are independent, and the user's original configuration is not changed. See this round for activation and final protection receipts `logs` down `launch` / `final.json`. 

There is no merging of main, push, package, release or shutdown. In the future, if the user approves the image quality, it will be integrated according to the user's authorization.
