# Development and verification portal

Updated: 2026-11-19. [Current status](CURRENT_STATUS.md) ·[Repair this round](PS5_SDR_CODE_VALUES_2026-11-19.md) · [Execution Rules](../AGENTS.md). 

| use | Current entrance |
|---|---|
| main source code | `E:/项目/Veyra/worktrees/main-claude-anr-20261113` |
| Current build | `E:/项目/Veyra/build/codex-ps5-sdr-code-values-20261119` |
| Current private run/configuration | `E:/项目/Veyra/tests/codex-ps5-sdr-code-values-20261119` |
| Logs and reports for this round | `E:/项目/Veyra/logs/codex-ps5-sdr-code-values-20261119`, `reports/codex-ps5-sdr-code-values-20261119` |
| Sharing Git | `C:/Users/123/Desktop/Veyra DLSS Video Player/.git`,reserve |
| Official 2.1.9 original package | `E:/项目/Veyra/releases/codex-release-2.1.9-20261115` |
| Existing virtual camera add-on package | `E:/项目/Veyra/releases/claude-release-2.1.9-virtual-camera-20261117` |
| Basic dependencies / Qt | `E:/项目/Veyra/deps/core` / `E:/项目/Veyra/deps/qt/6.8.3/msvc2022_64` |

Historical tasks are still retained as their own records; do not continue to use 2.1.5/2.1.6 or old shared builds as the current program. [Full text of old entrance](history/reports/DEVELOPMENT_before_main_2026-11-18.md)For traceability only.

## Build

```powershell
py -3.11 -X utf8 -B -I scripts/acceptance/build-recording-handoff.py --task codex-ps5-sdr-code-values-20261119 --build-dir E:/项目/Veyra/build/codex-ps5-sdr-code-values-20261119/main-app --root 'E:/项目/Veyra/worktrees/main-claude-anr-20261113' --label 2.1.9-ps5-sdr-test --jobs 2 --option VEYRA_LIBDOVI_ROOT=E:/项目/Veyra/deps/codex-pr-integration-20261118/libdovi --option VEYRA_RP_CHIAKI_SOURCE_DIR=E:/项目/Veyra/deps/codex-pr-integration-20261118/chiaki-stage --option VEYRA_RP_CHIAKI_VERIFY_DIR=E:/项目/Veyra/deps/core/chiaki-source veyra_qml_ui
```

Verified this round `build/codex-ps5-sdr-code-values-20261119` From a reserved isolated tree `worktrees/ps5-sdr-code-values-20261119`, after completion, close main locally. The main reconstruction example above uses standalone `main-app` output to avoid reusing CMake caches from different source trees; the build script will reject source-root mismatches.

First time/change CMake options or display version transfer`--reconfigure`. Keep the build concurrency ≤ 2 and single time ≤ 900 seconds. Script reading`logs/pr64-avermedia-20261019/build-20261019-094942/receipt.json`Fixed dependency parameters, this small receipt cannot be deleted according to the old log. Keep patched FFmpeg and the actual corresponding source code/license.

The virtual camera module and installer are built from product target dependencies; the x86 module is built from a separate Win32 CMake subproject. The independent diagnostic goal is`veyra_virtualcam_transport_tests`, `veyra_virtualcam_probe`, `veyra_virtualcam_cadence`, `veyra_virtualcam_gpu_tests`. Only run in the task directory, use private IPC namespace and configuration to avoid affecting user producers; do not update system components without authorization for testing.

Qt main program is `veyra_qml_ui.exe`. The default development build works via `Veyra.cmd` start up. Carrying case and installer use `scripts/package-portable-update.py` and `scripts/package-windows-installer.py`, package root directory `Veyra.exe` is the launcher. old `run-test.cmd` and Win32 packaging scripts are disabled. Export timing and damage input gate usage `veyra_export_probe`, the generated frame export is also covered by VFG regression.

## Verification and stage

- Each test process takes ≤300 seconds. Select the contract/CPU/QtQuick/GPU/real product to return based on the actual changes, retain the failure, and do not regard the historical results as passed this time.
- A task shares a running stage, and the configuration/log is isolated by use case. The copy donor first checks the original ZIP/manifest, all modifiable files are replaced with new files + atoms, and writing through hard links is prohibited.
- The stage must synchronize all build shaders this time and check SHA one by one:`scripts/acceptance/sync-built-shaders.py --build-dir <build> --app-dir <app> --apply --report <task receipt>`; Never take it again`--apply`Independent inspection. You cannot inherit the old shader to cover up missing packaging.
- QtQuick/UI changes cover language, setting saving and real startup; camera covers dynamic frame sequence/timestamp/color/size/stop/start/consumer. Advertising 60FPS does not equal 60 different pictures, and statistics cannot replace frame-by-frame verification.
- Does not stop the user process, does not automatically connect to the host or grab the device. System installation still needs to be confirmed by the Windows administrator; ordinary permissions consumers and administrator OBS will be explained separately.

## Archiving and Delivery

A clean working tree that has been merged with main and has no processes/local files in use can be closed after tip mapping and verified bundles. For restoration, see [Branch Archives]](BRANCH_ARCHIVE.md). Preserves dirty trees, paused research, dependencies, and formal assets; does not add path bytes to pretend to be an actual disk reclaim.

The local main source code version is 2.2.0. The most recent hand test build was from before the integration `74e9bf3b`. The portable version signature verification reuses OpenSSL Crypto in the existing Chiaki dependency, and the Magewell SDK path is `E:/项目/Veyra/deps/magewell/3.3.1.1596`. The public version on GitHub is 2.1.9. User configuration, running components and BGM distribution boundaries are executed according to AGENTS and actual manifest.

## Added external dependencies (#136 / #133)

Full Windows builds enable libdovi by default and must be provided `VEYRA_LIBDOVI_ROOT`(include/libdovi, lib, bin, MIT LICENSE); the DLL/LIB that contributed PR must not be merged into the source code. Fixed source quietvoid/dovi_tool `d1abe0e27ff2c7ab3339614d06db9f8a058af6b2`, libdovi 3.4.0, Rust 1.88+; use its cbindgen.toml to generate matching headers,`cargo rustc --manifest-path dolby_vision/Cargo.toml --lib --release --locked --features capi --crate-type cdylib -- -Cpanic=abort`. DLL and MIT LICENSE follow user packages, SDK/import libraries are not packaged. Only streamlined development builds can explicitly turn off VEYRA_ENABLE_LIBDOVI, and the turned off version cannot be considered a complete delivery.

PS5 uses new standalone Chiaki stage, press `scripts/remoteplay/patches/0001..0005` Patches and run verify-chiaki-stage.py sequentially; keep the original stage. The nanopb generator needs to put the protobuf/tools/protoc of the dependent package into the **subprocess** PATH. Do not change global PATH or reuse unvalidated build caches.

Linux standalone OBS module and verification see [OBS_FILTER.md](OBS_FILTER.md). 

## measuring harness

Other agents recalculate frame delays, stage times, graphics errors, and CPU/GPU usage in isolated directories. The entrance is `tools/measurement_harness`. It only reads trace, log, telemetry.csv and PPM given by the caller, and only writes `--work-dir`, user configuration and driver will not be changed.`export-run` Gives the mean/P50/P95/P99 of capture, decode, enhance, present_return;`compare-runs` Export twice side by side. The upstream official version does not have this set of diagnostics exported. Used on the same Windows `collect-compare.ps1` Use PresentMon, nvidia-smi and process CPU for each upstream and local fork, and then use `compare-hosts` Out of control; mobile slow-motion counts are optional for hand-filled CSV. present_return ends with Present return, not screen delay. The declared panel is 2560×1440, 200 Hz (refresh interval 5 ms, just 1000/200, not measured frame time). Indicator definitions, running commands, and items that cannot be measured on cloud Linux are written in [measurement harness](../tools/measurement_harness/README.md). 

```bash
python3 tools/measurement_harness/test_harness.py
python3 tools/measurement_harness/harness.py self-check --work-dir /tmp/veyra-measure-self-check
python3 tools/measurement_harness/harness.py export-run --work-dir /tmp/veyra-latency-run --input /path/to/diagnostic --warmup 0
python3 tools/measurement_harness/harness.py compare-runs --work-dir /tmp/veyra-latency-compare --before /tmp/before/latency-run.json --after /tmp/after/latency-run.json
python3 tools/measurement_harness/harness.py compare-hosts --work-dir /tmp/veyra-host-compare --original /tmp/original --fork /tmp/fork
```
