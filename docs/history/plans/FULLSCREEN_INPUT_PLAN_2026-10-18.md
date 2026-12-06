# Full screen click and mouse hiding repair

Users requested that the professional mode click on full screen to pause/resume incorrectly and the minimalist full screen pointer not be hidden should also be fixed. Isolate branch codex/fullscreen-input-20261018, based on the completed AMD0.44 branch f6c4fd9; do not change main or the branch under construction by Claude and will not release it.

## Recurred

- Independent private configuration GTA4K playback, click the full screen button in professional mode, ui-fullscreen enabled=true and ui-transport pause appear at the same time. Pressing the play bar and releasing it will make the screen geometrically expand to full screen, and the window-level TapHandler mistakenly regards it as a screen click.
- After fullControls=false and Qt.BlankCursor=10, the arrow is still visible on the actual screen. The Qt picture layer and native video HWND pointer strategies are not synchronized.
- Baseline evidence E:/项目/Veyra/logs/fullscreen-input-20261018/baseline; only baseline staging adds observation probes, production QML does not add observation timers.

## Minimal modification

1. The screen TapHandler records whether it is in the screen when pressed. Changing the layout of the button will not change the ownership of the click. Preserves the existing behavior of single-click pause, double-click full screen, and streaming capture.
2. Unify QML/native video hiding conditions, use existing afterAnimating/snapshotChanged following and WM_SETCURSOR synchronization. Only affects the current foreground video area, respects floating layer cropping, and exits full screen/display control recovery; does not use the global ShowCursor count.
3. UI33ms/250ms, 1.6 seconds automatically hides unchanged, does not add playback Timer/requestUpdate/full redraw, does not change media/effects/scheduling.

## verify

Limited concurrency independent build, Qt Quick/layout/preview geometry regression; Windows native real mouse check professional mode play and pause two states to enter and exit full screen, minimalist full screen idle hiding/activity recovery, menu/lock and exit. Record the real OS cursorShowing and transfer logs after the operation. You cannot just use the QML request value to pass. Normal/software UI verified separately to the extent feasible. All products E:/项目/Veyra correspond to the fullscreen-input-20261018 directory; single test ≤300 seconds, build ≤900 seconds. Hardware/inputs not covered must be stated clearly.
