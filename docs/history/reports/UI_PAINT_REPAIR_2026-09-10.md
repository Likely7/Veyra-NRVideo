# Native control flashing repair

2026-09-10. Phase 7 remains `in_progress`;This is a limited UI fix and does not represent the completion of overall performance or actual card acceptance.

## Reasons and modifications

The original control subclass only takes over `WM_PAINT`. Windows native controls also draw synchronously during text, selection, focus, editing, and slider position changes before custom drawing overwrites it;`WM_PRINTCLIENT` Old custom draws will also be bypassed. This is a specific entrance where the native appearance may be briefly exposed, and it is not claimed to exhaust all flashing scenarios for users.

- `apps/veyra/ui/Theme.h`: Temporarily turn off native redrawing while updating native control status, and then uniformly disable custom buffer drawing and redraw. Native text, selection, notification, keyboard input, and focus models are retained; hidden controls will not be displayed due to resume redrawing, and the state of the outer batch closed redrawing is retained.
- Same file: labels, buttons, drop-down boxes, sliders and frosted glass edit boxes `WM_PRINTCLIENT` Use the same custom drawing method. The native printing used to obtain glyphs inside the edit box is still retained.
- `apps/veyra/ui/PopupSelector.h`: List selection, scrolling and focus update adopt the same protection; list printing also uses custom buffer drawing.
- `tests/integration/ControlPaintTests.cpp`, `CMakeLists.txt`: Added return of real Win32 controls, checking draw notifications, printing pixels, input behavior and visibility.
- `scripts/acceptance/ui-settings-page-scope.py`: NR resolution switching is changed from a fixed wait of 1 second to the existing log polling of up to 4 seconds, retaining the actual size assertion.

No modifications were made to video textures, GPU processing routes, capture colors, Windows frosted glass materials, SDKs, or runtimes.

## actual execution

The commands are all run from the project root directory. Wrapper for native existing `logs/baseline-repair-20260909/run.py`, single external timeout 290 seconds; test serial.

| command (prefix `python logs/baseline-repair-20260909/run.py`) | Results/Logs (all in this directory) |
| --- | --- |
| `build veyra veyra_control_paint_tests` | exit0, `build-090204.log` |
| `build veyra_popup_selector_tests` | exit0, `build-090604.log` |
| `build veyra_control_paint_tests` | After adding input check exit0,`build-090652.log` |
| `ui-paint-native-input out/build/x64-release/veyra_control_paint_tests.exe` | 21 PASS, `ui-paint-native-input.log` |
| `ui-paint-popup out/build/x64-release/veyra_popup_selector_tests.exe` | 14 menu scenes PASS,`ui-paint-popup.log` |
| `ui-paint-settings python scripts/acceptance/ui-settings-page-scope.py` | Instant application of parameters, no wheel misadjustment, independent fields, discrete buttons, restore default PASS,`ui-paint-settings.log` |
| `ui-paint-resize python scripts/acceptance/ui-window-resize.py` | 24 moves, 24 zooms, 4 menu opens, 18.266 seconds exit0,`ui-paint-resize.log` |
| `ui-paint-fps python scripts/acceptance/ui-processing-fps.py` | Daily/Professional/Narrow window frame rate display and pause zeroing PASS,`ui-paint-fps.log` |

Actual RTX settings page log:`logs/settings-page-scope-10174b8d1a724aed839a22c39bc6b856.log`. Both Feature18 and DLSSG Create are `0x1 (NVSDK_NGX_Result_Success)`,final `smoke frames=600 generated=379 failed=false nrEvaluated=609 nvofExecuted=599`. This load is repeatedly rebuilt and enhanced, and its lateness cannot be used to measure normal and stable configuration performance.

The first round of settings page testing did fail:`logs/settings-page-scope-83059d05536748ef80592896060a7e3f.log` Old enhancement resources are still released at the end of the fixed 1 second wait. Change it to wait for the real-size log for a limited time before passing; instead of deleting the assertion. For the remaining 15 early draw checks see `ui-paint-native.log`. 

Build EXE SHA256:`E97B716B99116BEC942262FFEF1612299CBB2F4B0BDA7C308A5BFF318B3B5157`. 

## Acceptance Boundary

There is no real card test, long-term desktop screen recording or Chinese IME candidate input acceptance, and there is no new independent Reviewer conclusion. Without re-executing the complete delivery, this round of evidence does not replace the existing access control. The control plane, SDK/runtime has not been modified, and Release has not been pushed or uploaded.

Next task: Restart `Veyra.cmd`, review the original specific operation of flashing white. The verified synchronized native background drawing entrance is blocked and the printout does not have a large white background, which does not mean that there is no flicker in any desktop environment. The existing FRUC reset pixel and critical load cadence issues are still open.
