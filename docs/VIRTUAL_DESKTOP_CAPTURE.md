# Screen Capture: Windows Virtual Desktop (Multiple Desktops) Support

## Target

Between multiple virtual desktops in Windows (Win+Ctrl+D to create new, Win+Ctrl+←/→ to switch, task view Win+Tab):

- The program (game, player) is placed on **Desktop 2**, and Veyra is placed on **Desktop 1** to display the enhanced screen, and you can select and capture that window without switching over.
- After the capture starts, no matter which desktop the user switches to or moves the source window to another desktop, the capture session is maintained without interruption or reopening.

Multiple monitors were previously supported (the "Monitor" type listed each screen one by one), which is not affected by this change.

## reason

The Shell will do DWM cloak (`DWMWA_CLOAKED == DWM_CLOAKED_SHELL`). 
The original window enumeration filters out all cloaked windows, so other windows on the desktop do not appear in the list.
Windows Graphics Capture (WGC) still composites and frames cloaked windows, so you just need to get those windows into the list.

## accomplish

| Location | change |
|---|---|
| `include/veyra/source/VirtualDesktop.h`, `src/source/VirtualDesktop.cpp` | New module. Use public `IVirtualDesktopManager` (`IsWindowOnCurrentVirtualDesktop`, `GetWindowDesktopId`) to determine whether the window is on another desktop; from Explorer's `HKCU\...\Explorer\VirtualDesktops` Read-only obtains the task view order (desktop number) and user-defined desktop name. When the registry layout is not recognized, the number/name is unknown and the function is still available. |
| `ScreenCaptureSource::targets()` | In cloaked windows, only if **shell cloak + manager confirms that it is not on the current desktop + desktop GUID is in the task view list**, it will be listed; other cloaked windows (hanging store application frames, start menu and other shell interfaces) are still excluded. The current desktop window remains at the front in Z order (the default selected items remain unchanged), and other desktops are arranged at the back in task view order. |
| `ScreenCaptureTarget` | New `otherDesktop`, `desktopNumber`, `desktopName`.  |
| `ScreenCaptureSource::open()/read()` | COM is not called on the engine thread, only `DwmGetWindowAttribute` Check once every second whether the source window is hiding the desktop, and the log record is switched; when the source window is hiding the desktop and there are no new frames for 2 seconds, the status prompts "Some programs (such as Chrome, Edge) will pause drawing when the desktop is not displayed." It will be cleared when there are new frames or when returning to the current desktop. The session itself is not rebuilt. |
| `src/ui/bridge/Capture.cpp`, `qml/Veyra/ScreenSourceDialog.qml` | Target list display `[Desktop 2] Title`(renamed desktop display `[Desktop 2 · Name]`); prompts when selecting other desktop windows. |
| game mode | Game mode will give the foreground to the source window, and activating windows on other desktops will cause Windows to switch desktops and leave the Veyra screen, so the source window refuses to open game mode on other desktops and prompts to move the window or turn off game mode (check in real time before starting). |
| `apps/veyra/ui/ScreenCapturePanel.cpp` | The old Win32 panel also displays the desktop badge. |
| `i18n/catalog.json` | Added Traditional Chinese/English/Japanese translation of 6 new articles. |

## known boundaries

- **Program stops drawing on its own**: WGC can capture windows on a hidden desktop, but some programs will pause rendering when invisible. Typically, the window occlusion detection of Chromium-based browsers (Chrome, Edge and applications based on it) will treat windows on other desktops as being blocked; at this time, the screen will stop at the last frame. You can put the browser back on the current desktop, or turn off occlusion calculations using its startup parameters (`--disable-features=CalculateNativeWinOcclusion`). Most games and players are not affected.
- **Minimizing the window** still cannot be captured (consistent with before, returning "the window has been minimized and waiting to be restored").
- **Monitor Capture** can only capture the content currently displayed on the monitor, that is, the current desktop; Windows does not have a public interface to output the entire desktop screen separately according to the virtual desktop. To capture the contents of a hidden desktop, use window capture.
- **Game Mode** requires the source window to be on the same desktop as Veyra (see above).

## verify

- On Linux with MinGW-w64 (g++ 13,`-Wall -Wextra -Wpedantic`) compiled and linked `VirtualDesktop.cpp`, no warning.
- The rest of the changes rely on MSVC, Qt, C++/WinRT, FFmpeg, and are **not yet built or run on Windows**; build and following tests need to be completed on Windows.
- `veyra_screen_capture_tests` (`tests/integration/ScreenCaptureTests.cpp`) New virtual desktop use case: When there are at least 2 virtual desktops in the system, test the pattern window to move itself to another desktop (Windows only allows processes to move their own windows), check
  1. The window is cloaked by the shell;
  2. `targets()` It is still listed with a desktop number;
  3. WGC reads real red/green/blue stripe pixels after opening;
  4. Continuously output frames within 1 second during hiding (>20 frames);
  5. It is no longer cloaked after moving back to the original desktop.

  Printing when there is only one desktop `SCREEN virtual desktop cases skipped` and skip. Before running, press Win+Ctrl+D to create a new desktop, and then switch back to the original desktop to run the test.
- Manual verification suggestions: Desktop 2 opens a continuously changing window (game or local player), Desktop 1 opens Veyra → Screen Capture → Window, appears in confirmation list `[Desktop 2]...`, the screen will continue to update after the capture is started; then switch to the desktop 2. Move the window to the desktop 3. Confirm that the capture will not be interrupted.
