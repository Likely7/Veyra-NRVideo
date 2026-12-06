# Stuck in capture (field logs(15)) Repair record (2026-10-10)

## Authorization and Scope

- User: "Here is user feedback. The game often gets stuck while playing, so we need to troubleshoot and fix this problem." He then provided clues, "The information pop-up window in the NVIDIA app will freeze after 2.0 and later." "The software will freeze within 10 seconds of capturing." and asked, "It is estimated that the problem is similar to the previous small aircraft adaptation." "Maybe it needs to be an accidental phenomenon. You should make some adaptations based on the current evidence." "There is also the game plus, and we will also adapt it together."
- Follow the rules of the same session: save and branch first, and then return if the result goes backwards.
- Only the monitoring/overlay software compatibility (selection of interface drawing method), engine stuck diagnosis and exit process are changed. Do not change capture, NR/SR/FG, rendering strategy, GPU priority, runtime, driver and user configuration. No merge/push/Release.

## Archives and branches

- checkpoint label `checkpoint/pre-claude-freeze-20261010` Point to main `5ba186a`. 
- `archives/claude-freeze-20261010/`: `source-before.bundle`(verified) and `start.json`(48 working trees, 495 SHA of uncommitted files; field log package SHA256 `10366440…e304`). 
- branch `claude/freeze-fix-20261010`, working tree `worktrees/freeze-fix-20261010`. 
- Build:`py -3.11 -I tmp/claude-freeze-20261010/build.py freeze`(Reuse the CMake graph of vfg-next, only recompile the changed file and its containing closure; new file `src/engine/EngineWatchdog.cpp` Incorporated into veyra_engine using compile parameters of EngineController). test build to `veyra_qml_ui` An additional public symbol PDB is generated for `symbolize.py` Restore the address in the log.

## field log conclusion (logs(15), RTX 5060 Ti, driver 617.42)

- 2026-10-10 11:47–13:14 (UTC) A total of 12 times. Each time the engine thread (GPU owner) no longer writes any logs after a normal frame, there are no errors and no 10-second fence timeouts; the capture callback and audio thread run as usual.
- 10 times out of 12, the interface thread also stopped at the same moment (`[qml-frames]` disappears along with the window log), leaving only the capture/audio thread: these are the two "out of the picture" threads stuck with each other. The other two times the interface was alive for another 10 seconds to 1 minute.
- The process does not exit after the user point is closed (it is closed at 11:48:53, and the process lives until it is terminated at 11:54:25) because it has to wait for the engine thread when exiting.
- All 12 occurred with HDR output (HDR10 RGB10 PQ) and NVIDIA NGX enabled: 11 with 4K30 P010 + DLSS frame generation 2X and 1 with 1080p60 + RTX Video HDR. In the same log, the SDR output or the NGX function was disabled for about 35 minutes without freezing.
- GPU priority is not the cause: the first 8 times it was "real time", then it got stuck 4 more times after the user changed it to "high". The plan to use "High" as a candidate under NVIDIA+HAGS early in the session was therefore abandoned, and the default value remained unchanged.
- Every time it starts `[overlay-hooks] NVIDIA overlay / instant replay is injected`(nvspcap64.dll). However, it is also loaded by the driver when the local floating window is closed, so the presence of the module does not indicate whether the floating window is opened or not; the NVIDIA App only runs when the floating window is opened. `NVIDIA Overlay.exe`(Actual test on this machine: none before turning on, 5 processes after turning on).
- Combined with user clues (capture of versions after 2.0 freezes within a few seconds after opening the floating window; the 1.4.4 interface does not have a D3D swap chain), and the precedent of device loss caused by RTSS switching between two D3D12 swap chains: the floating window simultaneously hooks up the interface and video swap chains, and the two threads get stuck when they exit the screen at the same time, this is the explanation that is currently most consistent with the evidence.

## Native reproduction (RTX 5070, driver 616.56, floating window on, D3D12 interface)

| Group | content | result |
| --- | --- | --- |
| a1 | 2K60 NV12 without special effects 25 seconds | No lag, 60 fps |
| a2 | DLSS frame generation 2X 35 seconds | No lag, 120 fps |
| a3 | Full screen + DLSS frame generation 2X 35 seconds | Not stuck |
| a4 | HDR output (RTX Video HDR) + DLSS frame generation 2X 45 seconds | Not stuck |

This machine did not reappear for a short period of time, which is consistent with "occasional" and graphics card/driver differences. The following changes are adapted based on existing evidence, and field effects require feedback to users for confirmation.

## change

1. **Monitoring software compatibility extends to NVIDIA information pop-up window and game plus** (Settings → Monitoring software compatibility, default is "Auto"):
   - NVIDIA info popup detected on startup (`NVIDIA Overlay.exe`, GeForce Experience is `NVIDIA Share.exe`) or Game Plus (`GamePP*.exe`), the interface is drawn with software just like the small airplane, and there is only one D3D12 swap chain for the video in the process; the D3D12 processing and presentation of the video remain unchanged.
   - The pop-up window only appears during running (the interface has been drawn with the graphics card) and it is recommended to restart compatible drawing. The text is divided into small aircraft / NVIDIA information pop-up window / Game Plus; the appearance of modules injected by Game Plus (GPP64.dll, GameTracker64.dll, shade64.dll) will also trigger it. Ask only once per run.
   - When "off", the interface is always drawn by the graphics card. The setting instructions indicate that opening a floating window or adding a game may freeze.
   - log:`[app] NVIDIA overlay running=… GamePP running=… interface=software|GPU`. 
2. **Engine stuck monitoring** (`EngineWatchdog`): When there is no progress in the playback loop for more than 8 seconds
   - Record `[engine-hang]`: The last completed stage, thread CPU time, floating window/small plane/game plus status, and the call stack of the stuck thread (module + offset + recent exported function name, for example `ntdll.dll NtDelayExecution`); 
   - Write a small dump in the log directory `veyra-hang-*.dmp`(Contains only thread stacks, modules and handles, about 1.2 MB, maximum one copy per process);
   - A pop-up prompt "The picture engine is not responding and diagnostic information has been recorded; if the picture does not recover, please close the software and reopen it"; take the stack again after 10 seconds to distinguish between "completely blocked" and "idling"; when recovering, record how long it has been stuck.
3. **No more stuck when exiting**: When closing the software, wait for the engine thread for up to 20 seconds; when monitoring determines that it is stuck, wait only 3 seconds, and then end the process directly (previously it would always hang and could only be ended in the task manager).
- Test switch:`VEYRA_TEST_ENGINE_HANG_MS`(Let the engine block for specified milliseconds after playing 120 frames, -1 is permanent),`VEYRA_TEST_IGNORE_NVIDIA_OVERLAY`, `VEYRA_TEST_IGNORE_GAMEPP`. 
- New copy has been added to i18n/catalog.json (Traditional Chinese/English/Japanese);`scripts/i18n/extract.py --check` Same as main (29 missing translations, 0 placeholder issues).

## test(script `tests/claude-freeze-20261010/harness/ab.py`,log `logs/claude-freeze-20261010/freeze/`)

| Group | content | result |
| --- | --- | --- |
| t1 | Floating window enabled + automatic + DLSS frame generation 2X | Start the software drawing interface (`nvidiaOverlay=true … interface=software`), 120 fps, original frame callback → present 13.9/14.6 ms (13.4/13.8 ms in D3D12 interface) |
| t2 | Engine blocked for 12 seconds | Record call stack at 8 seconds (NtDelayExecution ← SleepEx ← Playback loop), write dump 1.25 MB, pop-up prompt; record resumes after 12062 ms |
| t3b | Engine shuts down after permanent blockage | Record at the 8th second; review "stack unchanged, CPU 0 ms" at the 18th second (blocking rather than idling); wait 3013 ms before closing and end the process with exit code 0 |
| t4 | The simulated game Gaga (system ping renamed GamePP.exe) was running before starting | Start the software drawing interface, capture 60 fps |
| t5 | The simulation game Gaga starts during the running of the software | Record and pop up restart suggestion after about 1 second |

return:`py -3.11 -I tests/claude-freeze-20261010/harness/regress.py freeze …` All 13 groups passed (chain, contracts, hdr, presenter, lifecycle, video, rollback, inactive, inactive-node, sr, slider, menu, components; Qt Quick 13/8/22 items), receipt `logs/claude-freeze-20261010/freeze/tests-20261011-030000/receipt.json`, the donor test package is consistent file by file.

## Unvalidated and borderline

- This machine does not freeze again. The effect of repairing the field requires feedback from the user to open the floating window and actually use it to confirm. If it's still stuck, try a new one `[engine-hang]` Logs and dumps will give you the stuck call directly.
- The game Gaga is not installed on this machine and is only simulated using the process name; its auxiliary process name and whether it is still injected when the in-game display is turned off have not been verified. GeForce Experience `NVIDIA Share.exe` Behavior not verified natively.
- Officially built EXE without PDB,`[engine-hang]` The frames of our own modules only have offsets; system and driver modules (ntdll, dxgi, d3d12, nvwgf2umx, nvspcap64, etc.) have export names that can indicate which type of call is stuck. It is recommended to keep the same version of PDB or MAP when publishing.
- The software drawing interface is the same as the small airplane compatibility mode: the interface is drawn with the CPU, and some shadows and blurs are simplified; users who turn on the NVIDIA floating window by default will take this path. If you want to keep the graphics card drawing, you can change "Monitoring Software Compatibility" to "Off".
- If the user happens to confirm "restart" when the engine is stuck, the process will be terminated directly and will not be automatically reopened.
