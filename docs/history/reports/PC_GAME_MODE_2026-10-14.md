# PC game mode (penetration operation) implementation record 2026-10-14 (Claude)

See [PC_GAME_PASSTHROUGH_PLAN_2026-10-14.md for the plan](../plans/PC_GAME_PASSTHROUGH_PLAN_2026-10-14.md). 

The user’s response: "Add a switch to the capture, use your hotkey, don’t count down, and if it’s a capture monitor, just remove the yellow indicator box.
Full-screen Veyra is equivalent to being able to directly operate the entire computer, and then process the content you didn't notice."

branch `claude/fg-gpu-home-20261014`. The evidence is `logs/claude-fg-gpu-home-20261014/`. 

## usage

1. The screen capture dialog adds a new "Game" section and a "Game Mode" switch (Screen Options `passthrough`), select window or monitor.
2. There is no countdown after clicking "Start Capture": Veyra moves to the captured monitor (the monitor where the game is located when the window is captured) and goes to full screen,
   Capture enters penetration as soon as it starts drawing:
   - Use keyboard, mouse and handle to directly operate the following programs;
   - When the monitor is captured, any program on the screen can be operated directly, just like using the computer directly.
3. Adjust the screen: Press Home, open the adjustment panel (list mode is the inspector, node mode is the canvas), Veyra undoes the operation.
   How to close the panel: Press Home again, press Esc, or click on the screen next to the panel, and the operation will automatically return to the program.
4. Exit: Ctrl+Alt+Home exits full screen and penetration, and Veyra returns to the foreground. Capture continues; re-entering full screen will re-enter penetration.
5. When the capture ends or fails (for example, the game window is closed), it automatically exits full screen and prompts the reason.

## accomplish

- **`include/veyra/ui/GamePassthrough.h`** (header-only, in-process, GUI thread):
  - **Hotkeys**:`RegisterHotKey`, `MOD_NOREPEAT`. 
    - Ctrl+Alt+Home will refuse to enter and penetrate if it cannot be registered.
    - Home is only occupied when the user is "in the screen": the game is in the foreground during window capture, and the foreground program is on this screen during monitor capture.
      In other programs, Home still belongs to that program.
  - **Top**:`SetWindowPos(HWND_TOPMOST)`. 
  - **Hand over the front desk**: Window capture is handed over to the captured window; monitor capture is handed over to the first ordinary window in z order on this screen, if not, it is handed over to the desktop.
    Used when failed `AttachThreadInput` Dig everything out and write a diary of the results.
  - **Follow the game**(`SetWinEventHook`): During window capture, if other programs on the same screen come to the foreground, the screen will retreat behind it (still above the game);
    The game is back and the screen is on top again. Start menu, Alt+Tab, taskbar, and desktop do not trigger this action.
  - **Watchdog**: The GUI thread has no heartbeat for 3 seconds, and the watchdog thread is used `DWMWA_CLOAK` Hide the screen (no GUI thread cooperation required);
    Unhide after recovery, exit game mode and prompt.
  - **New display window**: Newly displayed self-windows during capture are excluded from the capture before being displayed (`WM_SHOWWINDOW` /
    `SWP_SHOWWINDOW`), it also becomes penetrable during penetration.
- **Main window penetration**: Use Qt's own logo, in `Main.qml` `Qt.WindowTransparentForInput |
  Qt.WindowDoesNotAcceptFocus`bind to`veyra.passthroughActive`, and additionally add`WS_EX_NOACTIVATE`
  (Qt does not set it for this window). Reason: Software interface (RTSS, NVIDIA floating window, Game Plus compatibility mode, common among players)
  The main window is not a layered window; the layered bits added from outside will be removed by Qt (actual measurement `game-softui2`), you can’t get through it if you click on it.
  After being handed over to Qt management, both renderers are stable (`game-softui4`, `game-gpuui4`). 
- **bridging**:
  - `gameMode`, `passthroughActive` property;`setGamePanelOpen`, `gameModeScreenIndex` method,
    The latter matches by HMONITOR `QNativeInterface::QWindowsScreen`. 
  - `gameHotkey`, `gameModeStopped` Signal.
  - The state machine runs in 16 ms polling: game mode capture drawn + full screen → penetration; panel open → panel; otherwise normal window.
  - Release the status first (Qt changes the window logo first), and then transfer it to the front desk.
  - only `startScreenCapture` The session corresponding to the URI opened in game mode is considered game mode.
- **When game mode starts**:
  - Capture without pointers (the real pointer is at the top, to avoid the second delayed pointer);
  - Crop to zero (the picture corresponds to the screen one-to-one, wherever you click);
  - Window capture also removes the yellow frame;
  - When an exclusive full-screen game is detected, the prompt is changed to borderless; when the game window does not fill the screen, it is prompted that the click position may not be correct;
  - Hides the control bar and playlist window during penetration.

## Monitor capture fix (applies to all monitor captures, not just game mode)

- **Yellow border**: Set after applying for borderless access in Windows 11 `IsBorderRequired(false)`. Actual measurement `access=4` (Allowed), 
  `required=false`. Systems without this attribute retain the border.
- **The control bar is captured into the screen**:
  - Reason: The control bar window is not displayed until about 0.1 seconds after the capture is opened. The old code only excludes the window that is visible when it is opened, so its affinity is `0x0`. 
  - Bugfix: Hidden Qt windows were excluded when opened; windows shown later were excluded on the GUI thread, before being shown.
  - The engine thread no longer holds the lock and calls any window functions to avoid interlocking between the GUI and the engine.
  - The measured control strip affinity is `0x11` (`mon-aff2`). 
- **URI compatible**: borderless is placed in bit 1 of the cursor field of the URI. The parsing result of the old URI (0/1) remains unchanged and the test is covered.

## Actual measurement (RTX 5070, 2560×1440 HDR single screen)

| scene | result | evidence |
|---|---|---|
| Monitor capture game mode | penetrate `0x8080028`, the front desk is handed over to the program on the screen; Home panel `0x80008`, front desk Veyra; press Home again to return to penetration; Ctrl+Alt+Home to exit, the style will be restored to `0x80000` | `game-monitor`, `game-gpuui4` |
| Software interface | penetrate `0x8080028`(Still after 3 seconds), panel `0x8`,quit `0x0` | `game-softui4` |
| Window capture game mode | The test window gets the foreground (the window itself records focus-in), the screen index is 0, and the border is closed; a prompt that the screen is not filled appears. | `game-window2` |
| Close the captured window | Automatically exit full screen, Veyra returns to the foreground and prompts "capture window has been closed" | `game-window3` |
| Press Esc/click the screen in the panel | Close the panel and return to penetration without exiting full screen | `game-escclick` |
| GUI stuck for 5 seconds | The screen will be hidden (cloaked=1) after about 3.1 seconds; unhide, exit full screen, prompt after recovery | `game-hang2` |
| dialog box | Screenshot to check the gray display and description of the new partition, pointer and crop line | `dialog-game` |

Hotkey test with delivery `WM_HOTKEY`(not pressing the real keyboard);`RegisterHotKey` Write your successes and failures in the log.

return(`tests-183824`): 

- repair 259/0, UI contract passed, realtime preview 0 failed;
- Rhythm test 6X playback vertical synchronization, screen XeSS, screen DLSS 4X, and life cycle all passed;
- `veyra_screen_capture_tests` The two new borderless URIs passed, and the exclusion and recovery checks passed.
  Five of the RGB color checks failed: the local desktop is HDR, and the color threshold of the test is set according to SDR (the red bar measured 255,110,115).
  The same test built separately with the original capture code also failed with these 5 (`veyra_screen_capture_tests_baseline.txt`), 
  It has nothing to do with this change.

## Not done/to be verified

- Real games (Raw Input shooting, mouse pointer classes, controllers) and anti-cheating games have not been tested.
- The exclusive full-screen game itself cannot be covered, only prompts are given.
- The "fit to window" mode, zoom mode (pointer mapping), and handle key combinations of windowed games are not implemented (P2/P3 in the plan).
- Hotkeys cannot be changed in settings (Home / Ctrl+Alt+Home is already listed in the "Fixed" list on the settings page).
