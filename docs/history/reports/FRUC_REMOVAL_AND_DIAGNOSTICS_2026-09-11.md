# FRUC removal and diagnostic closure

Date: 2026-09-11. baseline `da5c1b4`. This software construction and related regression passed; the user's actual card acceptance has not been executed.

## This scope

Per latest user decision: Endgame FRUC removed; existing framerate/timing preserved, remaining diagnostic gaps fixed. Performance optimization is on hold, audio/video synchronization will be accepted by the user's actual card, UI/cross-screen DPI will remain as it is, and there is no rush for release. AMD NR is on hold, is not a current delivery blocker, and is not claimed to be implemented.

## FRUC Remove

- delete `FrucBackend`, `FrucWorker`, IPC protocols, standalone integration tests and legacy UI test scripts. Previous submissions have removed CMake targets and shared graph execution branches. This time, the remaining source code and `Fruc = Dlss` alias,`--fruc` parameter.
- Professional mode only provides DLSS / XeSS, corrects the corresponding UI test index and XeSS initialization failure fallback check; retains the XeSS preview 2X boundary.
- The default writing format is upgraded to v8: the old FRUC=1 of v4/v5 and the FRUC=1 of v6/v7 are all migrated to DLSS, and the original magnification is retained; the XeSS=2 of v6/v7 is migrated to the new XeSS=1. 2 in v8 is an illegal value, and the ambiguous v7 will no longer be written. Invalid configurations continue to reject and protect the original file.
- Correction `package-portable.ps1` Syntax error with trailing comma; application allowlist does not contain FRUC worker, runtime allowlist does not contain NvOFFRUC/CUDA11. No new packages are made or published assets are modified.
- Delete the local development run directory `NvOFFRUC.dll`, `cudart64_110.dll` and two old FRUC EXEs in the build directory. Only these four explicit paths are cleaned; local SDK originals, history logs, and old release assets remain.
- After correcting the deletion of branches in the previous round `resolveGeneration` Log still references undefined `disabled` Compilation error; retain the original semantics of DLSS disable readback.

Older software does not understand v8 presets; there is no guarantee that new presets will be returned directly to older versions for use. Historical FRUC documentation is retained as contemporary evidence and is not a current feature inventory.

## Diagnosis and Repair

Previously, the common reset reason finally defaulted to SceneCut, and all setting switches were recorded as Resize. Seek / PauseResume / Settings are now explicitly preserved, and source Drops are separated from PTS discontinuity; shared graphs return actual detected PTS transitions, cuts, or cadence breaks. Leave None if there is no reason, do not make up the cut lens.

New `diagnostics/ResetCause.h` and `FrameTrace.h`, access `EngineController` Diagnostic preview with existing Logger:

- Fixed 8192 event loops, coverage count, export in record order; independent of 64 deduplication error records.
- Save session, revision, epoch, source, batch, fence, PTS, host monotonic time, record Submitted / Ready / Present / Gpu / Reset / Cancelled.
- Submitted's time consumption refers to the CPU submission, Ready refers to the fence completion observed, Gpu refers to the real GPU timestamp sample, and Present refers to the submission return, which are not equal to screen scanning.
- The detail corresponding to Reset `ResetReason`, count corresponds to `ResetOutcome`, the total time consumption is the existing life cycle CPU observation; reasons 9=Settings, 10=PtsDiscontinuity, 11=CadenceBreak, the original enumeration number is retained.
- Only trace capacity/coverage summaries are written per second; hot path recording is not formatted, does not write to disk, and does not add GPU pixel readback. The diagnostic preview reads a fixed-limit snapshot before formatting, and does not occupy the track lock during formatting.
- Real cards, physical device lost and screen scanning are still untested. The trace is a recent window, not an infinite history, and there is no promise to recover unexported memory events after a crash.

There are no modifications to the image quality parameters, SR -> NR -> FG order, source frame elimination policy, or export integrity checks.

## Actual verification

The following commands are executed from the project root directory, and the logs are located in the gitignored directory. Less than 300 seconds per test process; GPU tests serial.

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Root "C:\Users\123\Desktop\Veyra DLSS Video Player" -Preset x64-release
./scripts/acceptance/scheduler-short-test.ps1 -Name fruc-final-contract -Exe out/build/x64-release/veyra_repair_contract_tests.exe
./scripts/acceptance/scheduler-short-test.ps1 -Name fruc-final-presets -Exe out/build/x64-release/veyra_repair_preset_tests.exe -TestArgs logs/continuation-repair-20260910/fruc-final-presets.v8
./scripts/acceptance/scheduler-short-test.ps1 -Name fruc-final-live -Exe out/build/x64-release/veyra_live_presentation_tests.exe -TestArgs @('loop/local/fixed_clips/test_av_1080p.mp4','logs/continuation-repair-20260910/fruc-final-live')
python scripts/acceptance/ui-fg-backends.py
python scripts/acceptance/ui-fg-backends.py --reject-xess
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/gates/delivery.ps1 -Root "C:\Users\123\Desktop\Veyra DLSS Video Player"
```

Using the fixed test videos from the old directory does not enable the old loops.

| project | Actual results/evidence |
| --- | --- |
| Release build | exit0; `logs/continuation-repair-20260910/fruc-trace-build-final.log` |
| contract | 77 items PASS, 0.073 seconds;`logs/scheduler-repair-20260910/fruc-final-contract.result.json` |
| Default | Original roundtrip and 30 sets of v4-v8 backend/magnification migration PASS, 0.177 seconds;`fruc-final-presets.result.json` |
| Actual engine replay | 28-item PASS, 4.792 seconds; NR+DLSS2X/4X, settings, pause and resume, diagnostic export;`fruc-final-live.result.json` |
| Backend UI switching | XeSS -> DLSS -> off PASS; `logs/continuation-repair-20260910/ui-fg-1789091809460815600/result.json` |
| UI failure fallback | Keep DLSS after XeSS rejects it, and then close PASS;`ui-fg-1789091833910763700/result.json` |
| delivery | 23 items PASS, 42.852 seconds;`logs/delivery/ef265e2874624e6aa6e80f7a8c34f8d8/result.json` |
| script/residue | PowerShell Parser parses packaging script PASS; running code/build/test only retains FRUC in preset migration annotations;`git diff --check`Pass |

Real RTX logs `logs/continuation-repair-20260910/fruc-final-live/engine.log`: Feature18 Create `result=0x1 handle=non-null seh=0`; DLSSG Create / Evaluate `result=0x1 seh=0`. Pause the recovery life cycle reason=7/outcome=1; set rebuild reason=9. The actual diagnosis exports 465 events, overwritten=0, see the same directory `diagnostics.txt`. Delivery actually covers NR/NVOF, native 4K correctness, files/pictures, NVENC H.264/HEVC and cancellation, not performance or physical capture acceptance.

Final application SHA256:`E078E0B9348841E8A109E1160E704862F175B43F7C5E07C1ADB1D50F73432804`. 
Native NR DLL SHA256 is still `E16BCF15E16E13F527491CDF7845B2FE6521A738D8F7C9C721866A8496E1FC8E`, Authenticode Valid; no SDK/runtime/model entered Git.

Failed to leave a file: the first round of new trajectory compilation reasons `runSessionId` Declaration order failed (`fruc-trace-build.log`), the complete build passes after adjusting the declaration order; once by Windows PowerShell `-File` Passing an array causes the test parameter binding to fail, and the test program has not been started yet. Instead, it passes after the current PowerShell directly calls the script. Pre-pure FRUC build and preset check saved as `fruc-removal-build.log`, `fruc-removal-presets-first.result.json`, does not replace final evidence.

## Next step

The authorization software has been finalized and is waiting for users to use the machine. `Veyra.cmd` Start the new EXE test. Native 4K high-cost combination performance, true capture audio/video synchronization, physical audio device plugging and unplugging, true cross-screen DPI and AMD NR are not declared passed; will not be continued to be expanded, packaged or released at the user's discretion. Only create local source code archives.
