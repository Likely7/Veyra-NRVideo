# 2.1.3 Default gear and low-latency prompt reconstruction

User requirements: Super resolution defaults to mid-range; NVIDIA low-latency warning is changed to red, and only "On + Enhance" is displayed; the previous round of build products is deleted and 2.1.3 is rebuilt.

## change

- `kDefaultVideoSrQuality=2`, list/node, base/second super resolution unified mid-range. When switching from DLSS/FSR to the RTX version and there are no existing gears, this default will be used (standard 2, high bitrate 17, streaming media 21). Existing gears and saved settings will not be migrated and overwritten.
- NvidiaLowLatencyEditor shared components display warnings when selected, Boost uses Theme.err in red text, and Off/On has no warning. Non-NVIDIA hardware unavailable instructions remain in the normal color.
- No changes to low-latency driver calls, models, or runtime libraries; version remains at 2.1.3. There is no push/release in this round.

## Cleanup and Path

last round`codex-build-2.1.3-20261106`The packages, ZIPs, acceptance decompression copies and test binaries are deleted after SHA verification on a file-by-file basis according to the controlled list; personal configuration/log and modified files not included in the list are retained. The shared build cache, dependencies, old official versions, and source code working trees are not deleted.
Cleanup script/actual manifest in`reports/codex-rebuild-2.1.3-20261106/cleanup-old.ps1`with CLEANUP-PLAN/CLEANUP.json. Do not use cross-shell deletion or recursion into connection targets.

Reuse`build/claude-screen-recording-20261022`, the new task is`codex-rebuild-2.1.3-20261106`;test-packages/tests/logs/tmp/verify/reports are all isolated according to new tasks, and the old interactive configuration remains in place.

## verify

Build the main program, AMD workers and related QML/settings/presets/contract targets; update the original UI contract and low-latency interaction use cases, and verify the restoration of new default and explicit saved values. New package with per-file SHA/CRC and independent decompression with minimum PATH to start/play. The actual command, failure and pass, and delivery identity are subject to the WORKLOG and new task FINAL.json. This plan does not serve as proof of passing.

## This round of actual verification (2026-11-06)

Product source code 7a2d15d, PE 2.1.3.0.9 target first build took 127.6 seconds; it was found that the preset writing format was overwritten with the default value of 4 for the second super resolution. After correcting the five judgments of PresetStore/PresetLibrary to be unified constants, the final incremental build took 11.8 seconds. Files that have been explicitly saved are not overwritten.

The final settings, effects chain, preset library, NR model, UI contract/i18n and translation extraction check passed; complete software QtQuick173/0/0, GPU low latency prompt 6/0/0. The actual program's new configuration base/second SR is all mid-range. The three RTX versions are all mid-range when there is no original gear. It is clear that the high-end value is retained; the list and node are verified one by one. Off/on does not display warnings, and on + enhancement displays red text. Screenshot viewed. Saved 4/19 with low latency "on" and then restarted and the recovery passed, no engine/QML errors.

Keep failure records: The first time the old default judgment caused the setup/preset test to fail (a test process exited to generate a dump), after the correction, all relevant checks passed; only the dump of this test was moved to the E drive log after path evidence and SHA verification. In the middle of a complete Quick, 5 existing menu geometry assertions failed; the menu independent 14/0 and complete 173/0 of the same source code/final program passed the retest, but the cause of the intermittent period was not determined, nor was it announced that the menu would be repaired this round. The real UI fixture first misused the old interfaceMode key, and then missed the first empty diagram of the node mode. The fixture has been corrected and verified with private configuration again; the product has not been changed to accommodate the fixture.

The last round of products cleaned 9,422 files SHA by SHA, with a logical size of 8,000,253,348 bytes, which is not equal to the actual net release of the disk. Old personal configurations/logs, dependencies, and historical official packages are retained. The new package path is test-packages/codex-rebuild-2.1.3-20261106, and the independent launcher uses the new test configuration. The subsequent results of ZIP file-by-file verification and minimum PATH decompression and playback are subject to the FINAL.json of this task. NVIDIA/AMD two-pack native RTX5070 default effect off cold boot does not replace AMD inference or real card capture acceptance. Not pushed/Release.

Reproduction command:`python -X utf8 -B scripts/acceptance/build-recording-handoff.py --task codex-rebuild-2.1.3-20261106 --root E:/项目/Veyra/worktrees/screen-recording-fix-20261022 --build-dir E:/项目/Veyra/build/claude-screen-recording-20261022 --label 2.1.3 --jobs 2 --option VEYRA_RDNA3_NETWORK_SOURCE_DIR=E:/项目/Veyra/deps/amd-rdna3-nr-20261029/prepared veyra_qml_ui veyra_amd_nr_worker veyra_qml_quick_tests veyra_ui_contract_tests veyra_ui_i18n_tests veyra_video_ai_settings_tests veyra_effect_chain_tests veyra_preset_library_tests veyra_nr_model_settings_tests`. Check the script reports/codex-rebuild-2.1.3-20261106/check.py, ui_runner.py/defaults-ui.qml/defaults-restart.qml; the actual command, environment, first failure/retest and log path are in ACCEPTANCE.json and logs in the same task. The packet command is`python -X utf8 -B scripts/acceptance/package-2.1.3.py seal`and`cold`. 

## Packetization and cleaning is actually completed

Application source code archive 1177696, product 7a2d15d; two ZIP file-by-file SHA/CRC and independent decompression minimum PATH playback passed (NVIDIA=207 real rendering frames, AMD=208 real rendering frames, default effects are turned off, native RTX5070). The final package, source code and network source code summary are available in test-packages/codex-rebuild-2.1.3-20261106/DELIVERY.json. The two packages have no personal configuration/log/test program/SDK. The temporary verification copy cleans 5541 files SHA by SHA, and the old and new interactive configurations, logs and final packages are retained. The single test dump automatically generated by the system has been moved to the E disk log after path and SHA confirmation. Git only accepts documents and continues to update them after they are archived; there is no push/Release. Complete actual commands, first failures, fixes and logs are in reports/logs for this task.
