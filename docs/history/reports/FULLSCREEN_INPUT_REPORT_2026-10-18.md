# Full screen input repair and acceptance

fixed in `codex/fullscreen-input-20261018`; Based on AMD0.44 Completed branch `f6c4fd9`. The product code is `33ec229`, `2065efb`, only change `qml/Veyra/Main.qml` and `apps/veyra-qml/main.cpp`. Not merged into main, pushed or published.

## Cause and treatment

The full screen button for professional mode is within the playback bar. The button first switches to full screen, and the window-level screen TapHandler then processes the release at the same time; at this time, the screen rectangle has been expanded, and it is mistakenly thought that the user clicked on the screen, so it pauses or resumes. The baseline measurement appears at the same time `ui-fullscreen enabled=true` and `ui-transport pause`. 

Now when pressed, both "whether it is within the screen" and "whether it is on the floating layer" are recorded simultaneously, and this source is used to determine the click ownership. The full screen button no longer triggers a screen click; actual screen clicks can still be paused/resumed. I also found that when double-clicking to exit full screen, the second click on the screen will be rejected by the reduced rectangle, which cannot offset the first pause. This feature has also been removed and the re-judgment after releasing is removed. In the end, double-clicking to exit in both playback and pause states remains in the original state.

Minimalist fullscreen originally only requested Qt.BlankCursor. Video is a native HWND outside of Qt, its window class has an arrow pointer, and lacks native handling of synchronization with Qt's hiding strategy. QML now shares a hidden condition with native, existing afterAnimating/snapshotChanged following synchronizes SetCursor on state change, and handles WM_SETCURSOR for the video and its parent window. It only acts on the current foreground video area, respects floating layer cropping, does not change the pointers of other applications, and does not use the ShowCursor global count. Preserves the pointer when opening an adjustment panel or dialog box.

Reference: [Microsoft SetCursor](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setcursor), [WM_SETCURSOR](https://learn.microsoft.com/en-us/windows/win32/menurc/wm-setcursor). These interface descriptions support native pointer processing; actual success is subject to local logs.

## Actual measurement

Windows, RTX5070, Qt6.8.3, use `E:/Ai/Knowledge/Xiao Qijie/GTAVI_An_Extended_Look_4K_Native.mp4` and independent configuration for each round. Verification of native mouse/keyboard operation via computer-use, without using the old SendInput script.

| examine | result |
| --- | --- |
| Click the full screen button during professional mode playback | Play continuously, pause without error |
| Click the full screen button while professional mode is paused | Stay paused and resume without error |
| Play/pause two states, double-click to exit full screen | Two screen clicks offset each other and the final state remains. |
| Screen click to pause/resume | reserve |
| Minimalist full-screen static hiding, activity recovery | Pass, including pause |
| Home adjustment panel, Ctrl+L lock/unlock | Pass |
| OBS compatible software interface minimalist full screen hide/restore, Home, F11 exit | Pass |

Final GPU log:`logs/fullscreen-input-20261018/gpu-pro-153358/player.log`. Enter full screen at 15:34:09 and 15:34:32, and there is no transmission switch near the button operation; double-click to exit twice and pause→resume and resume→pause appear respectively, maintaining the state before the operation. 15:34:10.866 and 15:34:34.214 records `hidden=true overVideo=true applied=true cursorKnown=true cursorShowing=false`, corresponding after actual activities `cursorShowing=true`. 

Final software interface log:`logs/fullscreen-input-20261018/software-min-153508/player.log`. 15:35:42.119 The recording system pointer has been hidden, 15:35:52.311 the activity is restored, 15:35:56.977 the panel is opened and restored; 15:36:05 the full screen is exited normally. The time is Taipei local time, and the original log is UTC. Operation time, original screenshots, and machine verification are summarized in `E:/项目/Veyra/reports/fullscreen-input-20261018/native-actions.json` and `final.json`;Do not replace system cursorShowing readouts with pointer markers that may be displayed by the snipping tool.

## Build and return

- `python E:/项目/Veyra/tmp/fullscreen-input-20261018/build.py`: The 5 target was built from scratch in 258.6 seconds; the incremental build after double-clicking was completed in 17.6 seconds. Actual input/binary SHA see `reports/fullscreen-input-20261018/build.json` Pointed to receipt.
- `stage.py`, `checks.py`: In the end, 82 items of Qt Quick, 384 group layouts, 18 items of real D3D12 preview geometry and 2449 translation checks passed. final receipt `logs/fullscreen-input-20261018/checks-153313/receipt.json`. 
- `verify.py`: The source/build/run directory QML is consistent, the five executable files are consistent, and the 2014 shared dependency files are consistent with the original test directory SHA; the transmission switch and system pointer status assertion pass, the number of QML Timers remains unchanged, and main is still 26c0d61.
- The 33ms/250ms refresh frequency is not increased, and the 1.6 second hidden timer is retained; there is no new Timer, update/requestUpdate, full redraw or video processing modification. During the static window period of the software interface, the main window has been recorded 0 times/10 seconds, and it is not used to pretend to be NR/frame generation performance measurement.

The first round of Quick failure was that the staging of this task mistakenly skipped all qml directories and missed deploying the Qt module. It was corrected to only skip the application of the Veyra module and link the Qt module as it is. After 82 items passed, the failure log was retained in checks-152840. The first native regression found and retained the failure evidence of double-click exit, and then re-measured and automatically checked using the final 2065efb after completing the correction. If there is a click on the changed position of the play bar during the process, the corresponding operation does not appear in the log, and it is not counted as passed. Click the actual button after re-observation.

## Delivery and boundaries

Locally available builds:`E:/项目/Veyra/tests/fullscreen-input-20261018/app/veyra_qml_ui.exe`;This is an independent QA directory and no official ZIP has been produced. All test instances have exited normally. Builds, logs, private configurations, screenshots, and temporary files are all in the E drive task directory; there is no writing to the old dirty tree on the desktop or the Claude directory, and no changes to drivers, proprietary runtimes, or real user configurations.

No AMD real card, Moonlight/PC game penetration session, multi-monitor mixed DPI and NR/FG load performance benchmarks have been conducted. In the first round of tools sending Escape, no exit was observed, and Esc is not listed as verified; F11 and double-clicking the real screen to exit have been independently verified. The above-mentioned uncovered items were not included in the two repair certificates.
