# Development and verification portal

> 2026-11-13 Full effect elimination repair: The current app still tests/codex-fg-quality-labels-20261113/app, EXE00b39a4f.... Complete EffectExclusion and update PresentBlit_ps, fix the ANR mask synthesis submission order; 88 build shaders are verified by SHA one by one, and the original main entrance/user configuration is maintained. [Fixed with true pixels/export verification](EFFECT_EXCLUSION_REPAIR_2026-11-13.md). 

> 2026-11-13 frame generation label: The latest local app is tests/codex-fg-quality-labels-20261113/app, and the source/build is still the main directory in the table below. The original main launcher has pointed to the new app and retained the original manual-profile, and the user's original running instance has not been interrupted. See [Annotation changes and verification](FG_QUALITY_LABELS_2026-11-13.md). 

> 2026-11-13: The current local main and independent acceptance entrance are shown in [Integration Record](MAIN_CLAUDE_ANR_INTEGRATION_2026-11-13.md). Claude's original dirty tree and old ANR entry are retained as original evidence, and the old shared build is no longer regarded as the current mainline program. The public distribution package is separate from this round of testing directories; the ANR component is not authorized for this round of public distribution.

## path

| use | Current entrance |
|---|---|
| Source code construction tree | `E:/项目/Veyra/worktrees/main-claude-anr-20261113` |
| Shared Git repository | `C:/Users/123/Desktop/Veyra DLSS Video Player/.git`, cannot be deleted based on the old copy |
| Reusable build | `E:/项目/Veyra/build/codex-main-claude-anr-20261113` |
| Official package/source code | `E:/项目/Veyra/releases/codex-release-2.1.5-20261110`(including corresponding source code/abstract) |
| Current full running donor | `E:/项目/Veyra/releases/codex-release-2.1.5-20261110` Immutable NVIDIA/AMD ZIP; do not copy the unzipped directory in use |
| Basic dependencies | `E:/项目/Veyra/deps/core`; See other roots`E:/项目/Veyra/deps/DEPENDENCY_ROOTS.json` |
| Qt | `E:/项目/Veyra/deps/qt/6.8.3/msvc2022_64` |

The working directory, log and TEMP of the current task are all on drive E. Don't copy the entire repository as a backup, and don't permanently copy the complete running package for each use case.

## Build

Run the existing entry from the construction tree and reuse the verified MSVC/Ninja and dependency parameters; this script does not download dependencies:

```powershell
python -X utf8 -B scripts/acceptance/build-recording-handoff.py --task codex-main-claude-anr-20261113 --root 'E:/项目/Veyra/worktrees/main-claude-anr-20261113' --build-dir 'E:/项目/Veyra/build/codex-main-claude-anr-20261113' --reconfigure --label 2.1.5-main-integration-test --jobs 2 veyra_qml_ui
```

Subsequent task replacement`--task`,Keep`codex-`or`claude-`Prefix; the build directory is only created when preparing a standalone configuration. Passed for the first time/when changing the CMake or QML resource list`--reconfigure`. The build concurrency limit is 2 and ≤900 seconds; there is no need to modify the global PATH/TEMP.

Script usage`logs/pr64-avermedia-20261019/build-20261019-094942/receipt.json`Fixed dependency parameters, so this small receipt is an active configuration input and cannot be deleted casually as an old log. FFmpeg uses a verified tree containing PS5 slices256, dav1d and compressed PGS zlib; its corresponding source code and license are retained.

## verify

- Build the product and change related targets first, and then run the corresponding unit/contract/QML/actual startup check; each process takes ≤300 seconds.
- Bridging/QML structural changes should cover UI contracts, translations, QtQuick, settings/preset saves and restores, capture dialogs and actual private configuration startup to ensure no binding/creation errors. Public QML properties, methods, signals and configuration formats are maintained.
- When the behavior of processing graphics, frame generation, audio, and export changes, the corresponding GPU/output checks will be added. Do not use repeated full testing instead of advancement if there are no relevant changes.
- The product uses the test run directory shared by the task; when replacing EXE/QML, create a new file before replacing it to avoid overwriting the official donor original through hard links. The original bytes of the runtime library/model are not changed.
- After inheriting the running component from the historical package/old test directory, it must be synchronized and verified with the shaders actually built this time. The old shaders of the donor cannot be inherited as the product of this round. Executed after the target program exits `py -3.11 -X utf8 -B -I scripts/acceptance/sync-built-shaders.py --build-dir <this build> --app-dir <this app> --apply --report <E disk task receipt>`, then remove`--apply`Independent inspection, all build shader SHA must be consistent before acceptance/delivery. Normal package-qml-release.py would have copied build/shaders; manual private stages must also comply.
- Does not use real user configuration, does not automatically connect to PS5/PC/Xbox or capture card, and does not stop other people's processes. The real card verification boundary is written truthfully.

The actual commands and test results of this round continue to be recorded in [Execution Record](PROJECT_MAINTENANCE_EXECUTION_2026-10-27.md)and`E:/项目/Veyra/reports/project-maintenance-execution-20261027`;Historical passes are not automatically equal to current passes.

## Mission wrap-up

Document code and documentation changes, builds/tests, checked vs. unchecked, retained running donors, cleanup items, and space changes. Close the completed work tree/branch after merging; only keep main, ongoing tasks and explicitly suspended items. Historical information from [Index](history/INDEX.md)Find; see [Map](history/PATH_MAP.json), for the retirement environment, see [branch recovery](BRANCH_ARCHIVE.md). 

Push, Release, asset upload and message sending are still authorized according to the user's current request; this round is only organized and integrated locally.
