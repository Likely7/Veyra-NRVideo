# NVIDIA G-SYNC program configuration

## Why is this entrance needed?

The player's "Variable Refresh" switch controls the rendering strategy and does not save NVIDIA driver configuration for the user.
Program-specific configuration may still be overridden to "Fullscreen only" when Global G-SYNC has Windowed and Fullscreen selected.
Veyra's full screen is a borderless window; therefore both windowed and full screen may still run at the screen's maximum refresh rate.
These two subdivisions at the program level are not fully displayed in the ordinary control panel, and users usually need to use the Profile Inspector additionally.

In a comparison of Win10 / RTX 4070 SUPER / GS27QTS 280 Hz, the global two items are 2 and the Veyra-specific two items are 1.
Just changed the dedicated range to 2 and restarted manually, the real-time refresh count of the window and full screen monitor started to change, and the log appeared
`requested=true, active=true`. The player code and sync strategy remain unchanged. This result supports adding program configuration entry,
This should not be attributed to the fact that Windows 10 or borderless rendering natively does not support VRR.

## How to use

Find **NVIDIA G-SYNC Configuration** under **Professional → Display → Variable Refresh**:

- **Check**: Read the driver configuration of the current EXE full path and do not write to the driver.
- **FIX**: Backup original state, only allow windowed and full-screen G-SYNC for current path. After saving, manually restart the player.
- **Restore original settings**: Available when there is a valid recovery record; you can also click Clean again when the recovery is completed but the record cleaning fails.

"Window and full screen allowed" only means that the configuration has been saved. Actual activation still depends on the driver and monitor report.
Settings such as the G-SYNC master switch and monitor technology on the monitor and NVIDIA control panel still need to be turned on correctly.
The normal "variable refresh" switch continues to retain the original rendering settings semantics.

The same path overwrite update usually retains the driver association; after changing the directory, the current new path is used for checking and repair.
Old paths, other programs, global/basic/predefined/shared configurations will not be modified automatically.
Configurations matching only by EXE file name are not automatically written and should be handled manually when prompted.

## Manual configuration

1. From [original author release page](https://github.com/Orbmu2k/nvidiaProfileInspector/releases) Get Profile Inspector and launch it as administrator as required.
2. Select associated current `veyra_qml_ui.exe` Veyra-specific configuration; when the new path is not configured, create a separate configuration for it and add the current EXE.
3. Within this Veyra configuration, place `GSYNC - Application Mode` and `GSYNC - Global Mode` Both are set to **Fullscreen and Windowed**.
4. Click **Apply Changes** and restart Veyra manually. Entries with Global Mode in their name can also be saved in the program configuration, while still selecting the Veyra-specific configuration.

## Write and restore boundaries

Adjust only `VRR_MODE (0x1194F158)` and `VRRREQUESTSTATE (0x1094F1F7)` Two DWORDs:
1 is full screen only, 2 is windowed and full screen. Create a dedicated full path configuration when there is no association; the existing configuration must be an exact matching custom single-program configuration.
Recheck the snapshot before writing, save it using a DRS session, then read it back in the new session, and check that the global two items have not changed.

The original state atoms are saved to the software data directory `driver-profiles/vrr-<path summary>.json`, does not overwrite existing original records.
When restoring the original inherited value, delete the overwritten item to avoid hard-coding the old global value; stop when independent modification by the user is detected.
Configurations created by this function without adding other settings can be restored and deleted as a whole; otherwise, only two items will be restored and other settings will be retained.
Recovery records and writes are serialized by file locks, records are retained on failure, and writes are not automatically retried.

All operations are triggered by explicit clicks, executed in the background, do not automatically switch windows or restart, and do not poll the driver during startup or stable playback.
If the permissions are insufficient, the user will be prompted to try again as an administrator during configuration without changing the player startup permissions.
through the system `nvapi64.dll` Works without adding SDK, Python, Profile Inspector or driver DLL with the package.
This entry does not change NR/SR/FG, recording, HDR, sync, frame limiting and GPU priority logic.

## Independently verified

`tests/vrr-profile` It can be separated from media/AI development dependencies and compile real driver adapters, Qt controllers and interface tests separately.
The strategy test does not call the driver by default; the controller test replaces the three driver entries through link period simulation and does not read or write the real configuration.
Interface testing follows the real `VRow`, `VButton`, `Theme` and translation catalog covering four languages and 280/360/520 pixel width.

Running in a development environment or GitHub Actions with MSVC 2022 and Qt 6.8.3:

```powershell
cmake -S tests/vrr-profile -B out/vrr-profile -G "Visual Studio 17 2022" -A x64
cmake --build out/vrr-profile --config Release --parallel 2
ctest --test-dir out/vrr-profile -C Release --output-on-failure --timeout 120
python -X utf8 -B scripts/i18n/extract.py --check
```

This set of checks does not replace a full player build, actual driver writes/restores, GPU performance or optical latency acceptance.
