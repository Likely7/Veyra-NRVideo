# PC game penetration (game mode) solution 2026-10-14

> Status: **Implemented according to user decision** (2026-10-14 night: Capture the switch in the dialog box, Home / Ctrl+Alt+Home, no countdown,
> Display capture removes the yellow frame), the implementation record can be found in [PC_GAME_MODE_2026-10-14.md](../reports/PC_GAME_MODE_2026-10-14.md). 
> The following is the plan at that time ("only plan, not implemented" stage).
> Basis: Fan revision `Veyra modded version available for local PC game October 9.7z` VeyraOverlay in (only extracts text and source code to
> `E:/项目/Veyra/downloads/fan-overlay-mod-20261014/`, none of which are running), Veyra's existing screen capture code,
> Actual measurement on this machine (`logs/claude-fg-gpu-home-20261014/mon-capture-135418`, `mon-aff-135651`). 

## 0. Conclusion

Enable "game mode" in the Veyra process: capture the game window, Veyra covers the game in full screen, pin it to the top, mouse penetrates it, and does not steal the focus.
The game is always in the foreground window, with real keyboard, mouse (Raw Input) and controller. When you want to adjust the screen, press Home. Veyra temporarily withdraws the operation and opens it.
The Home adjustment panel (list or node canvas) that has been completed this round; close the panel and the operation will automatically return to the game.

The core principle of the fan plug-in is right (top + layering + mouse penetration + inactivation, the game remains in the foreground), and we continue to use this principle.
Its problems all lie in the implementation of plug-ins: external processes, log reading, low-level keyboard hooks, and window guessing. These can be avoided by changing to in-process implementation.

## 1. The reason why "full screen capture cannot be operated" now

1. **Enter all went into Veyra. ** To capture the monitor Veyra is on, Veyra uses `WDA_EXCLUDEFROMCAPTURE` remove yourself from
   Excluded from capture, so the screen is the desktop or game under Veyra. But Veyra's window is still on top, and clicks and keyboards are in
   Veyra, I can't click on anything on the screen. Switching back to the game, the game covers Veyra again, and the enhanced screen cannot be seen.
   Starting a capture from the homepage also automatically jumps to minimalist (windowed mode), which looks like it's stuck. This matter can only be solved through penetration.
2. **Self-exclusion is only half done (actual measurement). ** Exclusion only takes effect at the moment capture is turned on, for the self-window that is visible at the time. Minimalist and full screen
   The control bar is an independent window and is displayed approximately 0.1 seconds after the capture starts (log `control window visible=true`). Tested it
   affinity is `0x0`, the main window is `0x11`, so the control bar will be captured into the screen, forming a picture-in-picture.
3. **Two mouse pointers. ** Capture with pointer by default. When Veyra is in full screen on the same screen, there will be an additional delayed pointer on the screen.
   The real pointer is on it.
4. **Side Effects:** During monitor capture, Veyra is invisible to OBS and screenshots (PrintWindow is completely black). Window capture doesn't have this problem.

(This round has been fixed: Press Home in full screen in minimalist mode to bring up the professional mode adjustment menu, and in node mode to bring up the node canvas.)

## 2. Fan plug-in analysis (VeyraOverlay, C#, external exe)

practice:

- external process found `veyra_qml_ui` main window. Add it when pressing Alt+F8
  `TOPMOST | LAYERED | TRANSPARENT | NOACTIVATE` (`0x8080028`), and then hand the front desk to the window below the center of the window.
- Read Veyra log tail 40 KB: last line `[screen] opened` exist `session=0` After that, just take the screen capture.
- use `WH_KEYBOARD_LL` and `WH_MOUSE_LL` Low-level hooks collect hotkeys. Alt + double-click the upper left corner to force release; start the exe again
  Residual styles will be cleared.
- Not automatically penetrated by default (`autoOn=0`), you need to manually press Alt+F8 once.

Advantages: The principle is correct; it is manually enabled by default; multiple exits are prepared.

question:

| question | as a result of |
|---|---|
| External process changes Veyra's window style | A crash or update on either side could leave a penetration pattern. README writes that the user is locked and can only Ctrl+Alt+Del or restart |
| Reading logs to determine status | The log format becomes invalid as soon as it is changed; only the source "screen capture" is recognized |
| Low-level keyboard hook | There must be a message pump, and the modifier key status must be maintained by yourself (they have all stepped on the trap); the essence is global keyboard monitoring, and some anti-cheating will block it. |
| Focus on `WindowFromPoint` Guess "the window below" | Its own log is `focus -> game: FAILED` |
| Pin it to the top and forget about it Alt+Tab | When switching to chat or browser, these windows are covered by Veyra |
| Does not handle pointers and alignment | Two pointers appear when capturing the pointer; when the game window and Veyra screen sizes are different, the click position does not match up. |
| Only change one "main window" | Independent windows such as control bars are not controlled |
| Can only be switched using the keyboard | The controller player has to reach out to press the keyboard |

## 3. Solution: In-process game mode

### 3.1 User flow

1. **Entrance:** Add "PC Games" in the source menu to open the game mode of the screen capture dialog box (window capture is selected by default, and the visible
   large window). You can also add the "Game Mode" switch in the capture dialog box. The two internal processes are the same.
2. **Start:** Veyra goes full screen on the monitor the game is on, with the capture pointer turned off. The center of the screen displays:
   "Leave the operation to the game after 3 seconds · Home to adjust the screen · Ctrl+Alt+Home to exit the game mode." Cancellation is possible during the countdown period.
3. **In game:** When penetration is turned on, the focus is given to the game, and both the keyboard, mouse and controller can directly operate the game.
4. **Adjustment screen:** Press Home (valid globally in game mode) → Veyra undoes the operation and opens the adjustment panel (list or node canvas,
   Same as the Home panel of this round). Press Home, press Esc or click on the screen → to close the panel and the operation will automatically return to the game.
5. **End:** The game is closed, the capture ends, or press Ctrl+Alt+Home → to cancel penetration and return to the normal interface.

### 3.2 Key mechanisms

1. **Window style (GUI thread, in-process)**
   - Main window and other visible top-level windows of its own: exstyle plus `WS_EX_TRANSPARENT | WS_EX_LAYERED | WS_EX_NOACTIVATE`, 
     Again `SetWindowPos(HWND_TOPMOST, SWP_NOACTIVATE)`. 
   - Save the original value and restore it accurately when exiting. receive `WM_STYLECHANGED` It is checked from time to time and reapplied if it is changed back by Qt.
   - The control bar does not display during penetration.
   - As soon as Veyra exits or crashes, the window disappears along with the process, and it is impossible to leave a window that "covers the screen but cannot be clicked".
2. **Hotkey: Use `RegisterHotKey`, no need for low-level hooks**
   - System-level hotkeys have no problems with message pumps and modifier keys, and do not monitor other keys.
   - Home is only registered during penetration and when the game is in the foreground; other programs log out when they come to the foreground and do not grab their Home.
   - Ctrl+Alt+Home is fixed as the key to exit game mode. Both hotkeys can be changed in Settings → Shortcut Keys.
   - If any hotkey fails to be registered (occupied by other software), it will refuse to enter the penetration and prompt. Never enter a situation from which there is no exit.
3. **Cross focus**
   - Window capture: The capture target is the HWND of the game, directly `SetForegroundWindow`, no need to guess.
   - Monitor capture: Take the first visible ordinary window in the z sequence below Veyra, and then refer to the most recent non-Veyra foreground window.
   - When Veyra itself is the foreground process (click Start, close the panel), the system allows it to hand over the foreground. Also usually allowed when hotkeys are received;
     Used when failed `AttachThreadInput` reveal all the details. The results will always be written in a log.
4. **Follow the game (solve Alt+Tab)**
   - use `SetWinEventHook(EVENT_SYSTEM_FOREGROUND, WINEVENT_OUTOFCONTEXT)` Track the front window.
   - Third-party programs on the same screen come to the foreground → Veyra exits the top and is placed directly above the game, making the third-party programs visible.
   - The game returns to the foreground → immediately re-pins (not activated). Programs on the other screen are not affected.
   - Minimize the game → pause penetration; close the game → end game mode.
5. **Pointers and Alignment**
   - Game mode forces capture without pointers. The real pointer is drawn on top by the system hardware cursor without delay.
   - Alignment check: When the game client area is consistent with the Veyra screen area (game borderless full screen, Veyra same screen full screen, no cropping,
     (same aspect ratio), wherever you click is where you want it to be.
   - When inconsistent, it prompts "Please set the game to borderless full screen", or use "Fit the game window" instead (P2).
6. **Self-exclude fix (monitor capture)**
   - Newly displayed own windows during capture are also excluded. Set on the GUI thread, when the window is displayed.
   - Don't call window APIs on the engine thread to avoid GUI and engine waiting for each other (lessons from 10-10 Freeze).
7. **Pocket exit**
   - In-process implementation: Crash equals the window disappearing and will not remain.
   - GUI stuck watchdog: called by another thread when the GUI thread does not respond for 2 seconds during penetration `ShowWindowAsync` Put Veyra
     Minimize (asynchronous call, you will not get stuck), the game is immediately visible and operable.
   - Do not enter penetration when hotkey registration fails.
   - System-level exits: Win key Start menu, Ctrl+Alt+Del always available.
   - Long pressing View+Menu on the handle for 1 second is equivalent to Home (P2, SDL3 background handle event, there is a precedent in remoteplay).
8. **Delay**
   - Game mode defaults to low-latency settings: low-latency queue on, display synchronization "auto" or variable refresh, and strict frame generation rhythm off.
   - The end-to-end delay estimate is displayed in the panel.
   - Use PresentMon to measure Veyra's present mode and latency. Goal: No more latency than direct play than 1 game frame plus the overhead of frame generation itself.

### 3.3 Unsupported and restricted

- **Exclusive full screen game:** The system does not allow other windows to cover it, and capture often fails. detected
   (`SHQueryUserNotificationState` return `QUNS_RUNNING_D3D_FULL_SCREEN`) will prompt you to change to a borderless window.
- **The game's own behavior:** A few games will pause or drop the frame by themselves when they are completely blocked, or when the open panel is out of focus. Need to test and make a list.
- **Anti-cheating:** No injection, no hooks, only WGC capture and top window, which is of the same type as OBS, Discord, and Lossless Scaling.
  The risk is low, but there is no guarantee that all anti-cheating will be released.
- **Sound:** The game sound is played by the game itself (screen capture does not include audio), and the picture will be processed later than the sound by Veyra's processing time.
- **Dual-screen users can now play:** Play the game on the main screen and Veyra full screen on the secondary screen, no penetration required. Suitable for FPS where the mouse is locked by the game;
  Mouse pointer games move the pointer to another screen.

## 4. Implement segmentation

- **P1 Core**
  - `GamePassthrough` Classes: style, hotkey, focus, follow foreground, watchdog, log.
  - Window capture + borderless full screen gaming.
  - Home panel linkage and countdown prompt.
  - Game mode turns off capture pointer; self-exclusion fix for monitor capture.
- **P2**
  - Monitor capture automatically recognizes the game window.
  - Fit the game window: When the game is windowed, Veyra is borderless and stuck on top of the game client area, following movement and scaling.
  - Long press on the handle; hotkeys and default items on the settings page.
- **P3 (optional) zoom mode**
  - The game uses a low-resolution window, and Veyra enlarges the full screen, that is, using super resolution to enlarge the display size.
  - need `ClipCursor`, pointer speed conversion and self-drawn pointer, the method is similar to Lossless Scaling.

Expected scope of changes:

- `apps/veyra-qml/main.cpp`: Hook up the native message filter.
- New `GamePassthrough`: Written as header-only according to the existing directional construction method.
- `QmlPlayerBridge`: Game mode status, start and exit, capture pointer override.
- `Main.qml`, `DialogHost.qml`, `SettingsPage.qml`: Entrance, prompts, hotkey settings.
- `ScreenCaptureSource`: Only exposes "whether it is monitor capture" and does not call the window API on the engine thread.
- The frame generation, NR, and rendering algorithm are not changed.

## 5. Acceptance

- **Test game window** (comes with D3D12 program, borderless full screen, records Raw Input, click coordinates and XInput), check:
  - It’s always the game in the foreground;
  - Raw Input mouse and keyboard events can be received;
  - The click coordinates are consistent with the Veyra screen;
  - Handle available.
- **Real Games**: One each of Raw Input shooting games, mouse pointer strategy games, and controller games (to avoid strong anti-cheating online games).
- **exit**:
  - Home and Ctrl+Alt+Home;
  - Game closed, capture failed;
  - There is no residue after killing the Veyra process;
  - Watchdog minimizes Veyra when injecting GUI freezes;
  - Deny access when hotkey is occupied.
- **other**:
  - Alt+Tab to programs on the same screen and another screen;
  - When display is captured the control bar affinity is `0x11`, there is no second pointer;
  - PresentMon compares game mode and normal full-screen present mode and latency.

## 6. I need your approval

1. **Portal:** A separate "PC Games" portal (recommended), or a switch in the capture dialog?
2. **Hotkey:** Use Home to call out the adjustment panel in the game (the same as the full-screen panel, but the game cannot receive Home during penetration),
   Exit game mode with Ctrl+Alt+Home?
3. **Start method:** Countdown for 3 seconds after starting to automatically enter penetration (recommended), or is it like the fan version that defaults to no penetration and requires pressing a hotkey to enter?
