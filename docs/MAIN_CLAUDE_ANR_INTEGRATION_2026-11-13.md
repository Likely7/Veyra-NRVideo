# Claude/Codex/ANR local mainline integration (2026-11-13)

Status: The relevant acceptance of the combined product 2c278af has been passed, and this round has been merged into the local main. The current user clearly requires that both sides be repaired and merged into main, which does not include push, release or shutdown. See the plan [Integration Plan](MAIN_CLAUDE_ANR_INTEGRATION_PLAN_2026-11-13.md). 

## Source and scope

| source | fixed identity | deal with |
| --- | --- | --- |
| original main | 8332c8a8382242096a2699d3ba4dd52ad47bbd74 | Checkpoint checkpoint/pre-main-claude-anr-20261113 |
| Claude's subsequent repairs | 20 uncommitted files on activity tree 6e3747a | Original byte archive, independently submit d4be12d25e825bc3ef0b4fe6ae931fdac8a0763f, the original dirty tree remains unchanged |
| Codex/ANR chain | bc4cbfa86c343e9906b3830fcc2927b6039a7d04 | Keep the original submission history and merge the candidates |
| Combination product candidates | 2c278af83d09823141eb5e7d297552e5ff03cbfe | Independent builds and regressions |

The Codex chain is not only ANR: it also includes full-effect masks that have not been combined with main before, independent NR nodes, beauty layer deletion, PSNTools Account ID entry, deduplication option simplification, Boost removal, native capture handover, log and frame sending, automatic recognition/60→30. The list of branch ancestors has been checked; only the existing Lecram two-line, AVerMedia diagnostic archive and independent native audio prototypes are no longer in the combined history and will continue to be retained in their original state. Undoing experiments will not be restored from the old branch.

Claude's changes remain unchanged:

- Expired frames are sent first, checkpoints are not waited for before the graph starts and after the VFG is submitted.
- 1% low starts the timing by pressing Present call, and the submitted FPS is still counted as actual completion; it does not count as the panel refresh rate.
- Image comparison stops early when new images are determined, and reference copies are placed after release; duplications and small changes remain accurately judged.
- Reflex sleep exception protection and log exit window correction.
- Automatic deadline margin of 0–1ms, excluding samples only seen late by the thread.
- Duplicate frame generation that can be completed within a source interval allows phase accommodation of FG costs; automatic deduplication original upper bounds are maintained.
- After 1 second of continuous rejection, the real frame is ready and sent. The detection generated frame expires, and the FG phase is restored after 8 consecutive pairs of acceptances.

Only AGENTS and WORKLOG have additional conflicts, and both sides are retained. Self-review after C++ and i18n are automatically merged: EngineController retains ANR independent error rollback and Claude scheduling; EnhanceGraph retains ANR initialization, pixel motion/resource boundaries and Claude checkpoints. The 43 non-commonly modified side branch Git blobs are exactly the same, see SOURCE-AUDIT.json. There is no independent Reviewer, only Agent in this round.

## Independent construction and verification

Source working tree `E:/项目/Veyra/worktrees/main-claude-anr-20261113`;Build/tests/logs/reports/tmp use the same task respectively `codex-main-claude-anr-20261113`. Does not overwrite the Claude shared build, nor replace the old ANR test program. The running donor uses the ANR private stage that has been verified in the previous round, and the original component bytes are fixed; QML is a private copy, and the EXE is replaced with a new file + atomic replacement to avoid changing the hard link donor.

The 17-target independent build passed in 332.4 seconds, labeled 2.1.5-main-integration-test. Actual command:

```powershell
py -3.11 -X utf8 -B -I scripts/acceptance/build-recording-handoff.py --task codex-main-claude-anr-20261113 --root E:/项目/Veyra/worktrees/main-claude-anr-20261113 --label 2.1.5-main-integration-test --jobs 2 veyra_qml_ui veyra_logger_tests veyra_live_timing_tests veyra_presentation_worker_tests veyra_realtime_preview_tests veyra_repair_contract_tests veyra_anr_settings_tests veyra_preset_library_tests veyra_vfg_settings_tests veyra_qml_quick_tests veyra_live_presentation_tests veyra_repair_fg_tests veyra_hdr_enhancement_tests veyra_vfg_export_probe veyra_fg_lifecycle_tests veyra_effect_chain_tests veyra_ui_contract_tests
py -3.11 -X utf8 -B -I scripts/i18n/extract.py --check
```

The build receipt logs are the same as task/build-20261113-051520/receipt.json, and the source code is submitted and clean 2c278af. When we only organize the documents in the future, we do not submit the documents to pretend to be another product rebuild.

Completed: log 12, timing 238, scheduling 179, real-time preview 57, contract 308, preset 629, ANR settings 48, VFG settings 683, effect chain 466 and UI contract passed. QtQuick199/0/0; the first round of process exit0 but the default stdout is empty. The test is not considered passed based on this. After changing the explicit txt/junitxml file, a complete 199 results are obtained. There are 2797 translations, 0 missing three languages/0 placeholder errors.

ANR estimated optical flow 2X + accurate optical flow 2–6X, a total of 176 generated subframes, all pixels/timestamp true values passed; 11 frames of HDR vertical, 11 frames of coexistence with native DLSS, 11 frames passed after dual ANR destroyed companions, each group of D3D12 debug errors=0. An ERROR that is rejected after intentionally holding a frame lease is a negative assertion and does not count as an unknown run failure. HDR6X+NR/SR again has 20 times NR, 20 times SR, and 90 subframes. About 998.9nit highlights and JXR passed the comparison; 6→2→5→3→4→6 resize/reset/reconstruction passed. The product exports HDR5X as 270 source→1350 output, SDR6X as 60→360, and 4K NR+SR+ANR2X as 60→120; subsequent independent decoding and GUI sub-process results are subject to the final section.

## Retained issues and acceptance boundaries

The VFG high-end window compositing problem that Claude has discovered has not been "fixed" by this merger: under a specific 1440p/4K, 30 frame content, the internal submission is 60 but the system display event is only 30-34, full screen is normal; GPU priority 5 and CUDA long task blocking DWM are mechanism inferences, not the only root causes that have been caught. The long-term GPU priority will not be changed without authorization in this round; the original evidence is still in reports/claude-game30-live-20261113/FINDINGS.md.

The real frame delay is significantly reduced when the VFG is rejected for a long time, but the budget detection every 2-4 seconds may still slow down a few frames, and it can be reduced to 1% low; the single-thread checkpoint frame sending limit, the VFG parameter switching and reconstruction seconds, the deduplication engine CPU additional overhead, etc. have not been modified in this round. Preserve facts and do not restore undone prefetch/wait/budget experiments.

This time it is a local main integration, and the public release is still the original 2.1.5 bytes. According to the fixed submission and B15 survey on 2026-11-12, the ANR core source code/explicit distribution license was not obtained at that time, the running components were left in the local private directory, and the source code Git did not contain DLL/SDK/models. There are no available components for native ANR SR/RR; node graph export is still a common unconnected function for all backends, and list export is subject to separate verification. The passing of the native RTX5070 does not represent AMD/Intel/other models or all game image quality, nor is there any proof of screen optical latency.

The original archive of the original Claude20 file is in the same task as archives, and the start and end fingerprints are in CLAUDE-SNAPSHOT.json/INTEGRITY.json; the original ANR branch and program are retained. The reproducible driver and all combinations of receipts are in the same task as reports. The final main submission/test entry/component identity can be found in FINAL.json.

## Combination acceptance closing

- 7 sets of production playback cover ANR stable/variable frame rate/60→30/every 17 frames lost, VFG half speed/variable frame rate, DLSS variable frame rate; no observed new pictures are accidentally lost/repeated, PTS is monotonous and does not borrow future time. ANR stable 30→60 is about 59.95 FPS submission, P99 interval is 16.95ms; ANR60→30 is about 59.95, P99=17.20ms; VFG60→30 is about 59.95, P99=17.19ms. Variable frame rate/static segments do not apply to the fixed 60fps threshold.
- A complete 60-second diagnostic film covers 3,600 input decisions one by one, and 0 observed new images are accidentally lost/duplicated; there are no hidden lost lines in the log, and the timestamp is valid. Original uneven footage/still recovery still has long gaps and does not declare zero stutter for all scenes.
- Actual GUI 5X, pause change 6X, cross-DLSS switching, node 5X, preset and restart passed. Illegal 320×180 size correctly turns off ANR and continues to submit FPS at 60, and the interface goes back 1X. GUI independent export sub-process output 300 frames/236 generated/0 failed.
- All the counts of the four outputs are independently decoded correctly, the PTS is strictly incremented, and the maximum interpolation error with the source PTS is ≤0.667 microseconds; the picture is not black, the 4K size is correct, and the HDR is Main10/BT.2020/PQ. There is no replacement of real PTS with nominal FPS.
- T911 4K60 NV12+1080p NR: DLSS4X + half speed at the end of the stage, 120 submitted FPS/1%low113.18, cumulative captureDropped1; VFG high 3X + half speed due to insufficient budget, maintained about 30 submitted FPS/1%low26.62, captureD dropped14, the log confirms that LiveFgRejectionHold enters protection, and it cannot be said that high 3X normally reaches 90fps; ANR automatically commits FPS/1% low58.76 at the end of 2X segment to 60, captureDropped0. ANR automatically groups 1061 samples, 531 different pictures, maxDiff102, and does have dynamic input; there is no manual frame-by-frame image quality true value or screen optical measurement, and it cannot be claimed that all game image quality / delay pass.
- 97 existing running binaries and 19 ANR originals are unchanged SHA by SHA, 104 product QML is consistent with the combined source code, and test probes have been restored. The QtQuick extra component comes from the local Qt installation and is only for local regression. Claude20 original files and branch/head/status/diff fingerprints are completely maintained; the old ANR working tree and old delivery program remain unchanged.
- The actual startup/exit of the independent launcher is 0, the default effect of the private configuration is turned off, and the input is not automatically opened. EXE SHA-256 c343e4286a429357f6530ad65847d0fec927e367b16ad460cd4ebca6e8cb1c09. Test entrance E:/项目/Veyra/tests/codex-main-claude-anr-20261113/Start main integration test.cmd. The current local test directory holds regression tools and evidence, not the new public release package.

There are no new product implementation modifications in this round, and the combination code is consistent with 2c278af; the finishing submission only updates the document/current entry. The original main checkpoint, Claude's original snapshot and ANR submission are all traceable. The actual main merge submission and final work tree status are subject to reports in FINAL.json of the same task.
