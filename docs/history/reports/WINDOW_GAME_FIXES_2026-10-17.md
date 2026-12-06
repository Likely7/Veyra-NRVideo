# Window capture game mode correction (2026-10-17)

The user requested to cancel the waiting before entering penetration, and correct the window capture stretching, exit penetration shortcut keys and source window zoom follow; the taskbar remains suspended and the user is operating remotely.

baseline `d68d6be9c37127350698a1d4d47fc01b36b29475`, branch `codex/window-game-fixes-20261017`, isolate the working tree `/workspace/veyra-window-fixes`. Original `/workspace/Veyra-NRVideo` The main and files are unchanged. This round is a Linux cloud environment source code modification. There is no connection to user Windows, changes to real preferences, runtime libraries, models or drivers. Not packaged, merged into main, pushed or published.

## Entry and exit

The main line does not have a fixed 3-second entry countdown; it turns out that penetration requires waiting for the engine to run (including enhanced initialization), and 820ms of page animation from the home page. This round of game mode bypasses animation waits and takes over input immediately when the capture session is created, full screen and keyboard listeners are ready, enhanced to continue asynchronous initialization. There is no guarantee that the video first frame or model initialization time will be zero.

The original 3-second GUI stuck protection is retained, which is an exception recovery mechanism. Stopped/failed Opening sessions also release input.

The global keyboard hook is delivered to the message-only HWND with a stable life cycle and no longer relies on the QML main window HWND. Normal input is restored after failed delivery detection. Update controller bindings on Qt platform window creation/replacement; watchdog reads target via atomic HWND.

In the exit action, the controller first clears the penetration/inactive status, and then notifies QML to exit the full screen. QML no longer ignores the exit action because the fullscreen state has changed. Shortcut keys inherit user configuration.

## display and input

- The capture dialog box "fits the original window": the picture is displayed according to the original size and position of the source window, and supports accurate penetration of the real mouse.
- The stretch, native pixel, and fixed ratio selections for "Fill Screen" and subsequent panels actually apply to the monitor-sized video area and are no longer forced to Mode 0 by Game Mode.
- When zooming in full screen, the source window continues to gain keyboard/handle focus, and mouse clicks are intercepted by the host to avoid accidentally clicking on the unenlarged source window on the enlarged screen. The dialog box and the first entry into the zoom state prompt this limitation; switching back to adaptation mode restores the original window alignment and precise penetration.
- "Fill" follows mode 2 (proportional coverage, possibly cropping), and panel "stretch" follows mode 3 (fill in two directions). The two are not mixed.
- New captures initialize with dialog selections and do not inherit the stretch state of the previous movie; subsequent panel selections override this session setting.

This round** does not implement absolute mouse coordinate mapping** for any zoom window, and does not inject or resend mouse messages to the game. For window games that require mouse operation, use Fit to the original window, or make the game itself use borderless full screen. Real keyboard/handle compatibility still requires actual machine acceptance.

## Source window zoom

WGC updates the SourceInfo's width, height, displayAspect, and Resize tags when delivering a new size frame; the UI snapshot source size/aspect ratio of the screen capture is updated simultaneously when the engine rebuilds the processing graph. The display scale cache increases DAR to avoid continuing to use the old scale when the fixed output size does not change.

Retains the 300ms dimension stabilization wait and 250ms geometry heartbeat, without increasing frame-by-frame GPU waits or increasing UI polling frequency. During dragging, it is still possible to crop/fill edges according to the old size; after stopping dragging, the actual capture size is updated, and the time required to rebuild model resources needs to be measured in practice.

The taskbar shell tag is unchanged from the original fullscreen implementation. The monitor-sized video area belongs to the layout required for scaling, which does not mean that the taskbar problem has been fixed or accepted in this round.

## Modify range

`GameModePolicy.h` Encapsulates input status rules without platform dependency;`GameHotkeys.h`, `GamePassthrough.h` Manage sinks, failure recovery, platform window rebinding, and zoom input modes;`QmlPlayerBridge.h/.cpp` Modify entry, exit, display mode and scale cache.`ScreenCaptureSource.cpp`, `EngineController.cpp` Complement size metadata propagation;`Main.qml`, `DialogHost.qml` Synchronize input status and prompts with catalog. CMake added targeted regression with three test files.

## This round of verification

Return receipt directory `/workspace/scratch/veyra-window-checks`, do not cite historical Windows tests as evidence of passing this round.

| examine | result |
| --- | --- |
| Compile and run GameModePolicyTests on Linux C++20 | 44 passes, covering Opening, exit/fail, panels, zoom input, and actual PreviewView geometry |
| Qt 6.8.3 qmlcachegen: Main / DialogHost | Bytecode and basic-block verification passed |
| `python -B scripts/i18n/extract.py --check` | 2428 items, 0 missing items in Traditional Chinese/English/Japanese, 0 placeholder issues |
| `git diff --check` | Pass |
| MinGW-w64 GCC14 Windows target syntax checking GamePassthroughTests | Passes, includes real hotkey/penetration headers |
| Windows object compilation in the same translation unit | Pass, generate x86-64 COFF; see windows-object-command.json for command/exit code |
| Full product Windows/MSVC build and link | Not executed |
| Windows WGC/GPU/real QML bridge/real game running | Not executed |

Actual portable check command:

```sh
g++ -std=c++20 -Wall -Wextra -Werror -Wno-misleading-indentation -I include tests/unit/GameModePolicyTests.cpp -o /workspace/scratch/veyra-window-checks/game-mode-policy-tests
/workspace/scratch/veyra-window-checks/game-mode-policy-tests
python -B scripts/i18n/extract.py --check
git diff --check
```

The Qt command is `/workspace/shared/veyra-qt-tools/PySide6/Qt/libexec/qmlcachegen --only-bytecode --validate-basic-blocks -o <scratch output> <QML file>`, the two files are executed separately, and the command and exit code are in checks.json.

The Linux native CMake configuration was tried, but it was stopped during the project phase due to lack of RC compiler, and was not recorded as a successful product build. When preparing cross-tools, the apt index does not contain the required packages. Instead, use the public Debian tool package and check the SHA; Qt uses the public 6.8.2 header file and the corresponding upstream Windows public header. Tools only in `/workspace/shared/veyra-cross-check`, without entering the source code Git. The first object compilation called the Linux assembler due to the lack of Windows assembler. The failure log was saved and the tools were supplemented; the final object compilation result was received in a single column. These checks do not replace MSVC, Windows Qt linking or running.

## Windows acceptance pending

Regressions added but not run this round:

- `veyra_game_passthrough_tests`: Retain the original key use case, add real QQuickWindow full screen/penetration flag switching, panel recovery, source window scaling, scaling input style, exit key combination and native style recovery after forcing platform window replacement. This test validates Qt hosting and GamePassthrough and is not equivalent to full player end-to-end acceptance.
- `veyra_screen_capture_tests`: Source aspect ratio update, landscape to portrait resize markers and true RGB content;`--engine` Revalidation of enhanced runtime UI size/scale snapshots and persistent frame output.

Build in an isolated Windows build directory `veyra_qml_ui`, the above integration test and `veyra_game_mode_policy_tests`, no more than 300 seconds per test and no more than 900 seconds per build. The actual player continuously operates "Capture A → Full Screen → Panel Key → Resize A → Close Panel → Exit Key", respectively checking the original size mouse landing point, fill/stretch output, continuous update of frame number and native input style after exit; ordinary window, independent Raw Input program, real windowed/borderless game are recorded separately. Monitor capture served as control.

Remote testing needs to confirm that the key combination is delivered to the target machine: some remote clients intercept Ctrl+Alt+Home; unforwarded keys cannot be received by the target machine hook, so use the existing settings to change keys. Mixed DPI, cross-monitors, different permissions and real hardware input have not yet been accepted.

The next only task: Windows isolation build and actual measurement of the above-mentioned continuous process, fixed-point correction based on failure evidence; no "accepted" release package will be generated before passing.
