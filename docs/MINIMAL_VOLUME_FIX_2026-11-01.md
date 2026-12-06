# Minimalist play bar volume drag and value confirmation repair

User feedback: The volume is difficult to drag; after opening the numerical input, pressing Enter or clicking on the blank space cannot confirm.

at present `claude/vsync-jitter-wait-20261102` The uncommitted workspace continues, only QML/related interface tests are modified, no submission, no merging of main, no pushing or publishing. Previous frame generation modifications are retained.

## Cause and treatment

- Minimalist and full screen shared and independent `FullscreenBar`. Original window settings `WindowDoesNotAcceptFocus`, the QML focus of the input box cannot replace the Windows keyboard focus. Changed to fixed activatable window flag; retain focus when volume is held down/editing, request to return to the main window after completion; submit editing when external window is activated or play bar is hidden. Does not hide automatically during full screen editing.
- `VSlider` Original `activeTranslation` Starting from zero when dragging is active, the first click across the threshold is missed, and a single quick move leaves the value unchanged at all. The starting value is now saved when pressed, the full displacement is calculated as the current position minus the pressed position, and is applied immediately upon activation; the displacement reset after deactivation does not write the value.
- The rails protrude from both ends of the slider. The original input area only contains rails, and 100% of the center and outer sides cannot be completely hit. Volume only `fullKnobHitArea` Contains full sliders; expands volume area to 104×32, maintaining track width. The Dense Parameters panel still uses the original hit boundaries.
- Disable preemption of the playback bar's window movement gesture when the volume is pressed/drag/edited; keep the blank area for dragging the window. The volume updates with the model and is displayed with the draft value during dragging.
- The embedded value box accepts shortcut key coverage, and the main Enter/numeric keyboard is Enter to confirm and Esc to cancel; when pressed inside and outside the passive observation window, blanks can be submitted without being clicked on the next control. Turn off cleaning to hide the input focus, and do not steal focus when switching to other inputs.

## Verification and correction

Reuse `E:/项目/Veyra/build/claude-screen-recording-20261022` and `E:/项目/Veyra/tests/claude-sr-stage-20261028/app`, independently configured in `tests/codex-cinema-volume-20261101/profile`. The original documents are preserved at `archives/codex-cinema-volume-20261101`. 

Build:`python -X utf8 -B scripts/acceptance/build-recording-handoff.py --task codex-cinema-volume-20261101 --root E:/项目/Veyra/worktrees/screen-recording-fix-20261022 --build-dir E:/项目/Veyra/build/claude-screen-recording-20261022 --label 2.1.1-test --jobs 2 veyra_qml_ui veyra_qml_quick_tests`, final increment 0.7 seconds exit 0, log `logs/codex-cinema-volume-20261101/build-20261101-235611`. 

QtQuick final **132 passed / 0 failed / 1 existing skipped**, 33.4 seconds, log `quick-complete-results.txt`. Covers shared components, dragging, model binding, input, normal/numeric keyboard enter, blank submission, next input box focus, Esc, shortcut key recovery, 0%/100% dragging at both ends, single quick drag, blank moving window, and original parameter controls such as NR. 2718 translation checks, 0 missing/placeholder issues; diff check passed.

Actual Windows window uses computer-use operation, real local video, independent configuration verification: a single quick drag from 100% endpoint to about 21.95%; enter 63 and press Enter to apply to 0.63; enter 41 and click the play bar blank to apply to 0.41. The interface observation is consistent with the bridge model log. After editing, the hidden focus is cleared, the play bar is fully displayed, and the window does not move with the volume drag. The observation probe is only injected into the running directory. After completion, the four QMLs are restored to the product source code byte by byte; no scheduled diagnostic refresh is introduced in the product. Interaction and engine parameters are verified here, not acoustic volume measurements. The same control is used in full screen and the hiding condition has been corrected. This round of manual operation is in windowed minimalist mode.

If the process fails, keep it as it is:

1. The first version changes dynamically with editors `WindowDoesNotAcceptFocus`, the content of the actual software rendering floating bar is lost; the dynamic flag is withdrawn and the native window flag is kept stable. The current round of testing of this prototype, PID 14532, stopped after checking the EXE/independent data-dir, and the user process was not stopped; the exit records of other use cases can be found in each log.
2. For the first time, QtQuick used the old test fixture in the build directory, which only proved the original 123 regressions. After copying the new fixture, it was verified separately, and the old test number was not passed as a new test.
3. The first round of complete new use cases 130/2/1: Quick single drag still misses displacement, use centroid's pressed/current position instead; NR mode selection is affected by the expanded public hit range, both comparing the original component and removing padding pass, so the hit expansion is changed to volume opt-in only. Final full 132/0/1.

No changes have been made to the audio backend, frame generation, GPU settings, drivers or execution DLLs in this round. Protection verification of original real configuration 7 files, 97 default running components, and full file SHA, space and evidence in `E:/项目/Veyra/reports/codex-cinema-volume-20261101/FINAL.json`. Only a small test cache is kept for reuse, no full run packages are copied or claimed for physical space reclamation.

To continue testing, use the original `E:/项目/Veyra/tests/claude-fg-60hz-pacing-20261031/Start frame generation refresh rate test.cmd`, its running directory has been updated.
