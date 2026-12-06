# capture card live broadcast window title fix (third-party window capture "Veyra cannot be recognized")

## in conclusion

capture card source (`capture:` / `capture2:` connection string) was written as a file name into the main window title, causing Veyra's title to become a 776-character hexadecimal device path string when the capture card was running. Only this string of machine code can be seen in the taskbar, Alt+Tab, and the window list of third-party live broadcast tools (the live broadcast companion also truncates the title to 259 characters before using it). Users cannot recognize Veyra in the main window list. Therefore, "if you open the capture card before it is captured, you will not be able to capture it." However, "if you capture the window first and then open the capture card, it will always be normal."

This repair only changes the window title and return basis, but does not change the capture, color, chain change and rendering path. `capture:`/`capture2:` Connection string format.

## Actual measurement evidence (this round, user’s actual machine)

1. Capture card The title of the main window of Veyra when it is running (actual measurement of Windows process,`Get-Process ... MainWindowTitle`): 

```text
Veyra — capture2:005C005C003F005C...005C0067006C006F00620061006C:0:0:0040006400650076006900630065003A0063006D003A...0077:0
Length 776 characters (hex-encoded video device path + audio endpoint path)
```

2. The title of the same process when "no source is opened" is `Veyra - local experimental version`(14 characters), when playing a file `Veyra - <filename>`;Only the capture card source will become a machine string.

3. Live companion's own window capture callback log (`%APPDATA%\webcast_mate\biz-logs\2026-09-15-21-42-14.log`) when adding a Veyra source was logged to:

```text
[window capture] compatibleGameCallback {"windowClass":"VeyraApp","windowExe":"Veyra.exe",
"windowTitle":"Veyra — capture2:005C005C003F...007B00360035006500380037003700330064002D00",
"captureType":"WindowRTVisual2D","errorCode":"0x00000000"}
```

This field has only 259 characters, and stops at half a hexadecimal character at the end, indicating that the tool side truncates the title to a fixed length before participating in source naming/identification; the front-end code in the package (`resources/app/app.content/resource/js/52682.*.js`)use `window.EnumWindows` Result generation source name `${exe} ${title}`, and press `hwnd`/`pid` Tie back.

4. of the same session `mediasdk_server` The log shows: In this round of "capture card is already running, add the game source", the injected hook actually goes through (`Load Shared Texture Success, size: 842 x 494, flip: 0`, `OnAutoSwitchMode from Window to Game`,after `GameSource` Every 10 seconds profile has data for more than 60 seconds continuously). Therefore, "the content of the picture cannot be captured (all black)" is not the primary root cause of this cycle. The unidentifiable title is the difference that is consistent with the phenomenon.

## Code root cause and fix

- Root cause location:`apps/veyra/ui/AppShell.cpp` of `openFile()` Execute unconditionally
  `SetWindowTextW(mainWindow, (L"Veyra — " + std::filesystem::path(file).filename().wstring()).c_str())`. 
  source of capture card `file` is the connection string,`filename()` Returns the entire connection string; PS5 streams have separate headers, so only the capture card is affected.
- Fix: Add pure function `apps/veyra/ui/SourceTitle.h::windowTitleForSource()`: 
  - `capture:` / `capture2:` → `Veyra - capture card · LIVE`(with the software `MediaTitle` Copywriting is consistent)
  - `remoteplay:` → `Veyra — PS5 Remote Play`
  - Others → `Veyra - <filename>`; empty string → `Veyra - local experimental version`
- `AppShell::openFile()` Call this function instead, and other behaviors (engine opening, recently opened records, subtitle search) remain unchanged.

## Verification (actual execution)

```powershell
cmd.exe /c out\build\veyra-build-x64-release.cmd # exit 0, 4/4: UiContractTests, AppShell, two links
out\build\audio-continuity-repair-20260915\veyra_ui_contract_tests.exe <temporary directory>   # PASS, exit 0 (new title contract assertion)
out\build\audio-continuity-repair-20260915\veyra.exe --smoke-seconds 6 capture:9:0:-1:0
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts\gates\delivery.ps1 -Root . -BuildDirectory out/build/audio-continuity-repair-20260915
```

- Actual measurement of the new build runtime title:`Veyra - capture card · LIVE`(18 characters).
- Control 1.3.0 Portable version same command:`Veyra — capture:9:0:-1:0`(The original connection string enters the title directly to confirm the difference before and after repair).
- capture card real machine (user's current 1.3.0 session) before fix: 776 characters (see above).
- delivery short test 23/23 PASS, 59.633 seconds,`logs/delivery/7283c292af9e471bbba9c4bc8b0316af/result.json` (`status=software_short_gate_passed`, `capture=awaiting_user_capture_test`); this build EXE SHA256 `0F1DEB29D80E80264CC5EE1D6D210D9415DEBC68EBA47DD22A1C73500D5700A4`. 
- Description: smoke exit code is 1, the reason is forged device index `capture:9:...` There is no frame, smoke judgment condition requires `frames>0`;This round of smoke is only used to read the real window title and is not used as a capture/playback pass.

### Real capture card running retest (same machine and device, after repair)

Use native entity capture card (`\\?\usb#vid_345f&pid_2131&mi_00...` + `@device:cm:{33D9A762...}\wave:{73A0923C...}`, that is, the same connection string of the user session, is reconstructed as `capture2:` form) to run the repaired candidate EXE:

```powershell
out\build\audio-continuity-repair-20260915\veyra.exe --smoke-seconds 12 <capture2: connection string>
# t+4s / t+9s actual measurement MainWindowTitle = Veyra - capture card · LIVE (18 characters)
# exit = 0
```

`logs/veyra-app.log` Corresponding fragment:

```text
[capture] configured 1920x1080 nominalFps=60.000 upstreamSubtype=0x32595559 formatHr=0x0 ... audioDevice=0
[present] present-sink: window 1280x712 swapEffect=flip-discard buffers=3 vsync=0 tearing=1 captureCompatible=false
[capture] Run hr=0x0 actual=1920x1080 nominalFps=60.000
[app] smoke frames=685 generated=0 failed=false ... capture=true processedFps=60.00 callbackFps=60.01 captureDropped=0
```

That is: after the repair, the actual frame output of the capture card is 685 frames / about 11.5 seconds, 0 discards, no failures, and the title of the entire process window is a readable short name.

## Unvalidated and borderline

- The UI retest of Live Companion/OBS is not directly driven to see if "open capture first and then add the source" works; there is no third-party application UI automation available on this machine, and the tool-side conclusions come from its own logs and the front-end code in the package, which is beyond the control of Veyra.
- It is not claimed that third-party tools will definitely return to normal: if a tool still imposes additional restrictions on title length or content, Veyra cannot cover it; what this fix eliminates is the machine string title created by Veyra itself.
- Not pushed, not published; changes are only in the workspace (`apps/veyra/ui/SourceTitle.h` New,`AppShell.cpp`, `tests/unit/UiContractTests.cpp` modified), the candidate EXE is located in `out/build/audio-continuity-repair-20260915/`. 

## The only next task

Use this candidate build, add Veyra once each using the "window capture" and "game capture" of the live broadcast companion in the same capture card scenario, record: whether the title in the list is `Veyra - capture card · LIVE`, whether to draw, and the magnitude of the delay in drawing. If there is still no picture in the window capture, the next step is to do WGC content comparison (source three-party comparison), and then check the chain/combination path if necessary, instead of adjusting the image quality parameters first.
