# Claude's latest frame generation fix and merge into local main

User 2026-11-01 authorized "Claude just made some repairs, please merge them into Main." The range of this round is`claude/fg-no-latency-growth-20261101`in main `13016a8`There are 37 unsubmitted files on; the rest of the previously integrated content main already exists and will not be moved again, and Lecram is suspended and the line will not move. There is no push or Release authorization.

## Merge results

First preserve the complete 37 files, binary diff and SHA of Claude's workspace, then check, build and return; after checking byte by byte with the preserved snapshot, submit it as is`6e79a5e`. Cut to main`--ff-only`Fast forward, no code conflicts, no replacement or deletion of Claude product implementation. Subsequent submissions in this round will only update the status, AGENTS and this merge record.

tag before merging `checkpoint/pre-main-claude-fg-20261101` → `13016a8`;Repair tag `checkpoint/claude-fg-no-latency-growth-20261101` → `6e79a5e`. The source branch is retained for backtracking. Original archive of this round`E:/项目/Veyra/archives/codex-main-integration-20261101`;Receipt, test script`reports/codex-main-integration-20261101`, the final head is in FINAL.json.

Includes: withdrawing the previous version of automatic queue/long wait/wide budget, smooth real-time presentation of anchor points, VFG detection backoff and next-level model, VFG automatic control switch for lists and nodes (on by default, saveable), content option renamed to "Automatically eliminate duplicate frames". For specific model selection, memory cost and original measurements, please see [Claude Implementation Record](FG_NO_LATENCY_GROWTH_2026-11-01.md). 

## This round of inspection

- Build 15 related products/test targets, increment 0.7 seconds exit 0, concurrency 2, log`logs/codex-main-integration-20261101/build-20261101-053508/compile.log`. The old head/dirty=true in the receipt reflects that Claude had not submitted it at that time; before.json records the 37 file SHA and submits it as it is to ensure that the implementation under test is consistent with`6e79a5e`consistent.
- 8 combinations/settings: live timing, presentation scheduler, realtime preview, repair300 items, i18n, effect chain, NR model settings, preset library, all exit 0, no FAIL. Overwriting old and new settings/preset compatibility; not adding the default value field is mistakenly considered as the old configuration being damaged.
- QtQuick: 123 passed, 0 failed, 1 skipped.
- GPU short test: 4K playback simulation capture +VFG running switch switching, DLSS6X, XeSS2X, all 3 groups exit 0, real provider generated frames, clean exit, no D3D12 ERROR/CORRUPTION. 13.5/15.5/6.5 seconds per group, current screen 320Hz; no changing user display mode or using capture card.
- Real application interface: two starts, private profile; list default value/grayed/switched, node actual switch bidirectional modification and low-end/grayed beyond 2X, restart and save, new Chinese and English names, all passed, no QML errors. Added check that Claude only loads the node page but does not click the switch. The original Main.qml is restored after injection.
- The program EXE, worker, shader and construction are checked; QML/translation is consistent with the source code; the original official donor manifest, 97 default running components and the original user configuration fingerprint are checked in FINAL.

Command entry:

```
python -X utf8 -B scripts/acceptance/build-recording-handoff.py --task codex-main-integration-20261101 --root E:/项目/Veyra/worktrees/screen-recording-fix-20261022 --build-dir E:/项目/Veyra/build/claude-screen-recording-20261022 --label 2.1.1-test --jobs 2 veyra_qml_ui veyra_live_timing_tests veyra_presentation_worker_tests veyra_realtime_preview_tests veyra_repair_contract_tests veyra_ui_i18n_tests veyra_effect_chain_tests veyra_nr_model_settings_tests veyra_preset_library_tests veyra_qml_quick_tests veyra_presentation_pacing_tests veyra_live_presentation_tests veyra_amd_nr_graph_tests veyra_rdna3_nr_contract_tests veyra_lmxxf_nr_tests
python -X utf8 -B E:/项目/Veyra/reports/codex-main-integration-20261101/verify.py stage
python -X utf8 -B E:/项目/Veyra/reports/codex-main-integration-20261101/run.py cpu-merge
python -X utf8 -B E:/项目/Veyra/reports/codex-main-integration-20261101/verify.py qml
python -X utf8 -B E:/项目/Veyra/reports/codex-main-integration-20261101/run.py gpu-merge
python -X utf8 -B E:/项目/Veyra/reports/codex-main-integration-20261101/ui.py
```

The GPU and offscreen software QML were used in parallel. The otherVeyra in the log is the QtQuick test program of this round, not the user player. Only functional regression is performed, not performance A/B. The captureToPresent field of the script pacing_stats is used to incorrectly subtract the relative media PTS from the host, resulting in a meaningless large number; these fields are not accepted in this round, and the delay changes are not declared according to them. XeSS internal generation does not enter ordinary generatedPerSecond, use test assertion/SDK provider data confirmation.

## boundaries and products

Claude's 60Hz model speed A/B has not been re-run; its 5060Ti data is RTX5070 working thread plus delay simulation, not a real card; real capture card, 5060Ti, RX7000 inference, VRR or model switching image quality has not been tested. The records that the source-gap EOF snapshot was unstable and the two FSR probes lacked the local SDK were not passed in this round, and the full build was not repeated to cover them up. All targets in this round passed, and no new checks failed.

The running directory is still`E:/项目/Veyra/tests/claude-sr-stage-20261028/app`, the EXE is built for this test; it does not repackage or cover the 2.1.1 official assets. Only the renewable TEMP of this round will be cleared, and the original Claude work, dependencies, logs and necessary evidence will be retained. The original configuration, default running components, drivers and other working trees are maintained. The official version is still 2.1.1; local main integration does not mean it has been publicly released.
