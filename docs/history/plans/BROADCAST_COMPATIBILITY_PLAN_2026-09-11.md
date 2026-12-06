# Live streaming compatible with experimental mode

## scope

Users requested to provide optional switches for capture and comparison, and to provide professional mode UI adjustment solutions first. This time, FLIP_DISCARD is restored by default, and "Live Broadcast Compatibility·Experimental" is checked to use FLIP_SEQUENTIAL. There is no process detection, and there is no reliance on OBS to start successively. This experiment is not a fix that has been proven to solve the capture problem; the previous conclusion that "sub-window FLIP_DISCARD is the root cause" lacks actual capture control, so the conclusion is withdrawn.

The entrance is located at the top of the professional parameter panel and to the right of the restore default button. All four pages are visible and do not scroll with the parameters. The active mode is displayed in the real-time processing status. The overall UI rearrangement only writes the plan, see `PROFESSIONAL_UI_LAYOUT_PLAN_2026-09-11.md`. 

## behavior and boundaries

- `EnhancementSettings.captureCompatible` Default is false; v10 default save switch, old v1-v9 defaults to false. Restore the default to turn off live broadcast compatibility.
- `PresentSink::Desc` Receive the switch and use GetDesc1 to confirm that the swap chain type created meets the request; if it fails, an error is returned and the set transaction is responsible for rollback. Maintain RGBA8, triple buffering, original vsync/tearing and GPU rendering paths, no frame-by-frame CPU pixel readback.
- `VideoPresenter`Pass settings to the rendering side, play/capture/ordinary pictures are emptied, reconstructed and rolled back at the original transaction boundary, including pause preview and recovery paths. There is a short pause in the switching, and the complete graph reconstruction is currently used. It cannot be called a cost-free switching of only one row of parameters.
- When the total enhancement is turned off, the display settings still take effect independently of the request, and NR/SR/FG are not turned on. The preview renderer is reconstructed separately for large images, and all NR tiles are not reprocessed for pure display changes. Offline video export does not use this option to change the output.
- XeSS uses a proxy swap chain; the actual GetDesc1 shall prevail, and incompatibilities will be handled through the existing error/fallback mechanism. This round does not promise that third-party capture will capture all XeSS generated frames.
- There is no automatic detection of whether external software has captured the screen, the status only indicates that the swap chain option has been applied. Neither mode guarantees traditional BitBlt capture of GPU footage; subsequent comparisons should differentiate between WGC window capture, game capture, and monitor capture.
- There is no external capture control evidence of changes in performance and image quality. It cannot be claimed that one frame is permanently added, the screen is bound to be black, or that GPU usage has been improved.

## Verify records

This round of switch and setting access is completed, standard entrance `Veyra.cmd` correspond `out/build/x64-release/veyra.exe` Updated. EXE SHA256 `041A14751E182936B21A8878AE7C3508C96EF9009FA9C1D05171121315A82F74`. 

Actual execution:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Root . -Preset x64-release
out/build/x64-release/veyra_repair_preset_tests.exe logs/broadcast-preset-test.v1
out/build/x64-release/veyra_repair_contract_tests.exe
python scripts/acceptance/ui-broadcast-mode.py out/build/x64-release/veyra.exe
python scripts/acceptance/ui-broadcast-mode.py out/build/x64-release/veyra.exe --xess
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/gates/delivery.ps1 -Root . -BuildDirectory out/build/x64-release
```

Build exit0, log `logs/broadcast-mode-build.log`; 81 CPU contract items, 42 groups of v4-v10 preset migrations and complete settings passed, and the v1 upgrade also passed. Real RTX5070 running, NR and DLSSG Create `0x1` /SEH0. The UI script uses the actual button to trigger Standard → Compatible → Standard, and then closes the total enhancement and then goes back and forth; covering pause, full screen entry and exit, 1280x900 and 1040x540 fixed position and scrolling non-moving switches, the screenshot is not black. DLSS results `logs/broadcast-mode/1789101764400727400/result.json`,XeSS results `logs/broadcast-mode/1789101876592375800/result.json` Both are PASS, corresponding to app.log record request and actual swapEffect and Applied revision. The screenshot is the software desktop display and is not captured pretending to be an external window.

delivery23 items PASS, 42.881 seconds,`logs/delivery/e6eb77b2bcc5468781d458f7e5371e77/result.json`, `logs/broadcast-delivery.log`. This time there is no physical capture card, community NR and compatibility mode combination, special large picture switching project, external recording image quality/performance comparison or new error injection fallback test; rollback access to existing transactions. The only next step for acceptance is for the user to switch on and off the same capture source and record the external software capture method. Do not interpret a passing test as meaning that the original capture failure has been resolved.

Modify files: setup structure and v10 presets/unit tests;`PresentSink.h/.cpp`, `VideoPresenter.h/.cpp`, `EngineController.cpp`, `EngineControllerImage.cpp`; `SettingsWindow.cpp`, `AppShell.cpp`, `LiveStatusPanel.h`; Added UI regression script, this plan and professional layout plan, and WORKLOG. No frame-by-frame process enumeration or additional color conversions are introduced.

The first time the UI script waits for the capture dedicated frame-rate log, it times out during file playback, but the program actually plays normally; it waits for the file player-timing record instead. Click immediately after the second total enhancement is closed to trigger the existing main switch transaction mutual exclusion, and the script is added to wait for the UI to complete the transaction; the product mutual exclusion is not bypassed.

There is no new running DLL this time, and it has not been pushed or released. The original NR dual runtime workspace modifications continue to be retained.
