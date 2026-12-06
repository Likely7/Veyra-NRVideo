# Full screen progress bar drag fix

User 2026-11-02 reported that the progress bar cannot be dragged in full screen. Isolate branch `codex/fullscreen-seek-20261102`, baseline `fedd7fc`, only modify the shared playback bar and full-screen hiding conditions; do not push, merge or replace GitHub published assets.

## Causes and changes

Volume focus fix on November 1st `FullscreenBar` Returns focus to the main window when not interacting, but `CineBar.interacting` Only includes volume press/edit, missing progress bar. Real Windows reproduction: received 7ms after pressing the progress bar `MouseArea.onCanceled`, no release or seek commits. It's not that the video decoding is slow, or that dragging is prohibited in full screen.

- The progress bar scrubbing is included in the interaction; the focus of the main window is not returned during the dragging process, and is returned according to the original rules after releasing.
- Windowed playbar movement gestures are disabled during any interaction, maintaining the original movement behavior of empty areas.
- Dragging out of the track still retains the thumbnail and window mask; the full screen is automatically hidden until the complete interaction is completed.
- When dragging is canceled or source switching causes the progress bar to be disabled, the 120ms seek timer is stopped and scrubbing is cleared, and expired jumps are not submitted.
- Does not modify window flags, animations, display scheduling, volume algorithms, engines or drivers.

## Build and return

Reuse `E:/项目/Veyra/build/claude-screen-recording-20261022`,Order:

```powershell
python -X utf8 -B scripts/acceptance/build-recording-handoff.py --task codex-fullscreen-seek-20261102 --root E:/项目/Veyra/worktrees/screen-recording-fix-20261022 --build-dir E:/项目/Veyra/build/claude-screen-recording-20261022 --label 2.1.2 --jobs 2 veyra_qml_ui veyra_qml_quick_tests
```

Two incremental builds passed, 2.2s and final 0.7s. final receipt `logs/codex-fullscreen-seek-20261102/build-20261102-210225/receipt.json`. 

Added QtQuick use cases to drive the actual CineBar: full screen/windowed dragging does not move the window, click to jump, drag out boundary clamping and preview, capture cannot seek, disable and cancel cleaning during dragging. The new fixture experienced 5 failures when running the old source code; after repair, the complete package **141 passed / 0 failed / 0 skipped**, 35.819s. Both volume and input tests are also included in this round of complete kits. The tests read the current fixture from standalone qml-tests next to the executable, without using the old copy.

The first complete test in the middle 139/2/0: Exposed MouseArea disabling is not equivalent to onCanceled, the original scheduled seek can still be executed once; it passed after adding the disabling cleanup. Failure record retention `quick-first-fixed.txt/json`, unchanged testing is expected to mask the problem.

## Windows actual verification

computer-use `@oai/sky`, real 40s/1080p30 files, software rendering, independent data-dir `tests/codex-fullscreen-seek-20261102/profile`, does not account for capture card. Use an existing test run directory `tests/claude-sr-stage-20261028/app` The same product source code program and the current external QML; test observation only adds the running copy event log, and ends by restoring the product QML byte by byte.

Time is America/Los_Angeles (PST, UTC−8):

| Time (2026-11-02) | events and evidence |
|---|---|
| 20:54:14.941 → .948 | The old version cancels 7ms after pressing, interacting=false, no seek submission |
| 21:00:50.110 → .117 | The repaired version is dragged forward in full screen, and the release submission takes 33.770s. |
| 21:00:59.497 → .510 | Drag backwards in full screen, release submission takes 5.902s |
| 21:01:06.886 → .899 | Full screen click, release submission takes 20.000s |

The original logs use UTC, which are 04:54:14, 05:00:50, 05:00:59, and 05:01:06 of the next day.`baseline-console.log` with final `fixed-console.log` Keep original press/cancel/release events,`fixed-engine.log` There is correspondence `[ui-seek]` with the actual decoding position. There was no SEEK_CANCEL in the last three operations; Esc exited the full screen normally. Windowed drag and border/disable are covered by component regression, and short-term system-injected drag is not manually verified as long-term hover.

In the first manual attempt of the repaired version, the source menu/reopening occurred after the file ended and was not counted as passed; reserved `first-fixed-*.log`. Finally, use the existing startup test hook to automatically enter full screen, maintain normal automatic hiding, and then do the above independent verification. Only the test instance started by yourself is closed, and the original user configuration summary is retained.

## local delivery

`E:/项目/Veyra/test-packages/codex-fullscreen-seek-20261102/Veyra-2.1.2-fullscreen-seek-hotfix.zip`: Only two product QMLs, usage instructions and patch list. Exit 2.1.2, extract the ZIP content to the directory where the EXE is located, and overwrite the file with the same name; it is shared by NVIDIA/AMD packages. The patch list provides two official package original file summaries and patch file summaries, and the proprietary runtime library and main EXE remain unchanged. You can back up the original before overwriting `qml/Veyra/CineBar.qml` and `Main.qml` Easy to restore.

Machine receipt `E:/项目/Veyra/reports/codex-fullscreen-seek-20261102/FINAL.json`;The original QML is preserved in `archives/codex-fullscreen-seek-20261102`. The complete running package has not been re-copied, real user data or GitHub published packages have not been changed.
