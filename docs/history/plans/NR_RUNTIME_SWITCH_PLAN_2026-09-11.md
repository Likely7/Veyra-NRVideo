# NR dual runtime switching

User provided `E:/Ai/mg/DLSSNR-DLL-Options-310.8.0.0/Community-RTX40-RTX50/nvngx_dlssnr.dll`, it is required to select the RTX50 original version or the RTX40/50 community compatible version in the software. The original version retains the default, and the professional mode provides manual selection; it does not automatically switch or expand compatibility commitments based on untested hardware statements.

## inputs and boundaries

- Original version: 310.8.0.0, 165840496 bytes, SHA256 `E16BCF15E16E13F527491CDF7845B2FE6521A738D8F7C9C721866A8496E1FC8E`, NVIDIA signature is valid.
- User-specified community version: same version and size, SHA256 `984BEE0F775C277D5829B8FD6775D53A7B0F75396C852B3AAF06A18375F81014`, Authenticode `HashMismatch`. This is not a valid signed NVIDIA original; the user explicitly selected this file for native access and did not modify or re-sign it.
- The native RTX5070 only verifies two versions of loading, real NR output, switching and rollback. The actual effect/stability of RTX40 has not been verified by this machine. The released 0.0.2 assets will not be modified for the time being, and the community DLL will not be added to the default release whitelist or Git.

## implement

1. Set up a new Original/Community runtime enumeration, the old preset defaults to Original, and the new preset saves the selection. The three entrances share Graph, and image blocking and export also carry this setting.
2. The original directory remains unchanged, and the community version is placed there`nr-community/`Subdirectories, all retain file names`nvngx_dlssnr.dll`. Only the NR adapter switches the absolute path, and the SR/FG/VSR and NGX configurations are not migrated.
3. The professional mode adds the "NR running version" option, and follows the existing glass selector and scroll wheel only page scrolling rules. During operation, first drain the GPU/rendering, release the old Feature/DLL, and then rebuild; if there are missing files, missing APIs, or initialization failure, set transaction fallback.
4. The directional test covers preset migration, actual Create/Evaluate and non-black output of the two versions, round-trip switching, rollback of missing files, and community version video export. The upper limit of a single test is 300 seconds. Perform necessary delivery and update WORKLOG.

## delivery status

Native access and targeted verification completed. The enhancement page of professional mode has added "NR running version": the default is "NVIDIA original · RTX 50", and "community compatible · RTX 40/50 experimental" can be selected. The real-time status shows the actual version in effect, and when NR is turned off, it shows that it is not running. Choose to save to v9 preset, the old v1-v8 preset defaults to the original version. Switching requires rebuilding the pipeline and there is a short pause; if initialization fails, it will roll back and cannot be called a pause-free hot switch.

Initial delivery only updated `out/build/release-0.0.2-final/veyra.exe`, missing commonly used entrances, and the user took screenshots to confirm that the old program was still open. Subsequently, the standard build target has been cleaned and completely rebuilt after the old process exits. `out/build/x64-release/veyra.exe`;now root directory `Veyra.cmd` A new version with dual runtime selectors can be opened directly. There are no updates to GitHub or the 0.0.2 release assets this round.

Import supplement delivery:`cmake --build out/build/x64-release --target clean`, then `powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Root . -Preset x64-release` Complete 174 target exit0, log `logs/nr-runtime-default-entry-build.log`. Standard Entry EXE SHA256 `4AB989BC9223F8EE821CF449CE7A0F2DE14C49F7C3C08E1ECC4299DC411E88D4`. Run again with this EXE `python scripts/acceptance/ui-nr-runtime.py out/build/x64-release/veyra.exe runtime_local/nvidia/nr-community/nvngx_dlssnr.dll`, the original/community round trip, missing file fallback and both window layouts are PASS, the results `logs/nr-runtime-switch/1789100030646506400/result.json`. Full GPU/export evidence of the isolated build below is preserved, without conflating different path EXE hashes.

### Modify range

- `EnhancementSettings.h`, `EnhanceGraph.h/.cpp`, `DlssNrRuntimeAdapter.cpp`: Enums, standalone directories, NR loading and setting contracts.
- `EngineController.cpp`, `EngineControllerImage.cpp`, `VideoExportJob.cpp`: Play/capture shared settings transaction, chunked pictures, and video export running version delivery and rollback.
- `PresetStore.cpp`, `RepairPresetTests.cpp`: v9 persistence, legacy migration, invalid enumeration rejection.
- `SettingsWindow.cpp`, `LiveStatusPanel.h`, `AppShell.cpp`: glass selector, actual status and `--nr-community` / `--nr-original` parameter.
- `CMakeLists.txt`: Fix native MSVC/Ninja header file dependency recognition;`scripts/acceptance/ui-nr-runtime.py`: Actual control switching and rollback check.
- `AGENTS.md`, this plan and `WORKLOG.md`: User-specified file authorization, identity and delivery evidence.

### Build and verify

Final EXE SHA256:`6C3723B1E0F3E10BA456905E39F94824A7E650C5E10E28545201DFCE73A75976`. The following are all completed on the native RTX5070, and a single short test takes less than 300 seconds. The command is run from the project root directory;`$exe` Indicates the absolute path of the new version of EXE above,`$clip` express `loop/local/fixed_clips/test_av_1080p.mp4` The absolute path, the old material directory name does not represent the recovery loop process.

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Root . -Preset x64-release -BuildDirectory out/build/release-0.0.2-final
out/build/release-0.0.2-final/veyra_repair_preset_tests.exe logs/nr-runtime-preset-test.v1
out/build/release-0.0.2-final/veyra_repair_contract_tests.exe
python scripts/acceptance/ui-nr-runtime.py out/build/release-0.0.2-final/veyra.exe runtime_local/nvidia/nr-community/nvngx_dlssnr.dll
& $exe $clip --nr-community --nr --sr --fg --export-out logs/nr-community-export.mp4 --max-frames 12
& $exe $clip --nr-community --nr --no-sr --no-fg --smoke-dual --smoke-job --smoke-dual-export logs/nr-community-worker-final.mp4 --smoke-seconds 22
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/gates/delivery.ps1 -Root . -BuildDirectory out/build/release-0.0.2-final
```

- After clearing the targets of the isolated build directory, a complete rebuild of 174 targets was successful, logs `logs/nr-runtime-clean-build.log`. The original user process has not been terminated.
- There are 81 items in the CPU contract, 36 default groups of migrations, and the current field round trip passed; the default test uses a new temporary file, and re-run must change the path that does not exist.
- Community version play:`logs/nr-community-second.stdout.log`,Init_Ext/CreateFeature18 is `0x1`, SEH0, 239 times NR, 236 times NVOF; save 1920x1080 non-black JPEG.
- UI: `logs/nr-runtime-switch/1789099278517146300/result.json` for PASS. The actual pop-up selector completes Community → Original → Missing community file rejects and restores the original → Community → Original; the source remains open, and each successfully switches Create to `0x1`. Both 1280x900 and 1040x540 can be accessed by scrolling, the scroll wheel does not change the options, and the video pixels are not black.
- Community SR+NR+FG export:`logs/nr-community-export.stdout.log` and MP4. 3840x2160, H264+AAC, 120fps, 24 frames; 12 source frames, 11 generated frames, 1 explicit CFR padded frame, padded frames cannot be written as generated frames.
- Independent export process:`logs/nr-community-worker-final.stdout.log`, `logs/export-worker-24872.log`. The child process explicitly loads the community directory, Init/Create `0x1`, SEH0, export 120 source frames and continue playing in the foreground, the freezing parameters will not change with the foreground modification, exit0. Use ffprobe to check the output video and audio tracks.
- In the end, all 23 items of delivery were passed, in 43.129 seconds;`logs/delivery/e39733bf752b414c9fbc06f4c08ef230/result.json`, `logs/nr-runtime-delivery.log`. This item contains the original baseline and does not replace the community version special results.

### Failure and Correction

Empty window launch crash after initial incremental build occurs before NR is loaded. Debug locates `exportJob.poll()` Access violation in wstring destructor: native CMake cache for Chinese `/showIncludes` The prefix is garbled, and the Ninja record header file dependency is 0. After setting the new field in the structure `ExportJobManager.cpp` There is no recompilation, resulting in mixed ABI. through actual `/c /utf-8 /showIncludes` The compilation probe extracts the original byte prefix and completely reconstructs the solution; in the end, the target records 13 dependencies, including `EnhancementSettings.h`. Debugging evidence `logs/nr-ui-exception.log`. Forcing VSLANG is invalid because the English compilation resources are not installed.`/EP`The probe is different from the actual compilation prefix and is not used; the failure log is retained in `logs/nr-runtime-dependencies-build.log`, `logs/nr-runtime-prefix-build.log`. 

The two early failures of the UI script were that the short window did not scroll to the control and the log buffer had not been refreshed. It was corrected to scroll to reach and wait for the real Applied record to pass. The first independent export test leaked `--smoke-dual`, worker, exit1 is not triggered; after completing the parameters, the above final test passes. These failures are not interpreted as community DLL incompatibilities.

### Not verified and next step

The Create/Evaluate, effects, performance and stability of RTX40 hardware have not been implemented; there is no new physical capture card/long-term test this time. The picture block setting transfer has been connected but has not been specially designed for the community version of super large pictures. The only next step is for RTX40 users to use the new version and select a community-compatible running version for actual testing and collect real logs. Native pass does not mean that the entire 40 series is compatible, nor does it mean that community files have valid NVIDIA signatures. This DLL is only left in the gitignore local directory and is not submitted or automatically released.
