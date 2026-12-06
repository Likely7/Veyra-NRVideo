# 2.2.3 Stabilization fix (2026-11-29, Claude)

- Branch:`claude/223-stabilize-20261129`, modified from Antigravity `06cac58c` pull; working tree `worktrees/claude-223-stabilize-20261129`, build `build/claude-223-stabilize-20261129`, private running directory `tests/claude-223-stabilize-20261129/app`. 
- in accordance with:`reports/claude-antigravity-review-20261129/{REVIEW,RECTIFICATION,CODEX-HANDOFF}.md` and `reports/claude-stability-223-20261129/STABILITY-TEST.md`. Users requested "to fix everything first and bring the current version back to a relatively stable state."
- Not merged with main, not pushed, not released. Submit each fix separately and indicate the number in the submission instructions.

## Matters that require the user’s decision (unanswered, handled by handover default value)

| serial number | matter | Processing of this branch |
|---|---|---|
| U1 | NVIDIA low latency "on + enhanced" | Delete and restore the behavior and testing of 11-12 (1cd2ff74); the archive value 2 reads "on"; "Speed Racing" is no longer on Boost |
| U2 | 1:1 RTX video super resolution fix for compressed 4K source (#357) | Keep the deletion of 2.2.3 and do not change the code; the update instructions must be written clearly |
| U3 | Frame generation phase of automatic deduplication frame pairs | Restore exclusions for 11-13 |
| U4 | AMD NR processing caps | Restore 1080p (including RDNA3 protocol size check and interface description) |
| U5 | DRED default value | Recovery is always on |
| U6 | present queue priority | Restore default normal |
| U7 | GPU priority "auto" | Always "High"; "Real-time" is manual only, and the engine automatically returns to "High" when fully loaded (see P0-1) |
| — | Screen edge patching is enabled by default | Unchanged; each generated frame under 4K is about +0.5 ms. It is stated in the downshift prompt and the default value can be determined by the user. |

## Fix list

| serial number | submit | content |
|---|---|---|
| U1/B1 | df2b2e32 | Remove "On + Enhance", NvidiaLowLatencyTests.h is consistent with 2.2.2 |
| U3/B2 | ce9d94e6 | Deduplicate frame pairs without adding frame generation phase (preserving the nominal interval of #401) |
| U4/B4 | 26662e44, dafd6d70 | AMD NR 1080p; EffectAvailability/NrModelSettings/EffectChain/tst_nr_web_editor assertion recovery 2.2.2 |
| U5/B8 | 15b7b5d4 | DRED is always on, delete the marked file "Only open next time" |
| U6/B7 | 31d884c2 | The present queue defaults to normal priority. |
| P0-4/A5 | c30699e2 | HDR output is not present mid-process |
| P0-5/A2 | ddc0751a | Capture card frame generation phase over budget is 0 (remove 1.00–1.10 times reservation) |
| P0-3/A3+A4 | 54c60e00 | GPU wait no longer feeds watchdog/midway present; removes GPU soft recovery; adds new `VEYRA_TEST_SLOT_FENCE_STALL_MS` injection |
| build | 8da5f0dd | Fixed the amd_nr_graph and remoteplay_profile test targets that were damaged by modification. |
| P0-1 | 5e181e8e | "Auto" = High; Added engine side GpuOverloadGuard: Manual "Real-time" returns to "High" after continuous overload for 1 s, and recovers after 10 s of continuous overload. |
| P0-2 | a59daeba, e8ce9edd, 57f90d89 | Downshift prompt (status bar, frame generation panel); retain full cost; trial backoff 8→16→32→64 s, stop trial when 2% over budget |
| P0-6 | c6564d5e | File playback is queued into the GPU at most one source frame interval |
| P1/B5 | b6d7f3c8 | Restore refresh every 2 seconds feature availability |
| P1/B6 | 44f6f75c | Restore shadow graphics card filtering; the counter list is brought back by the GPU sampling thread and does not account for startup time |
| P3/D1 | a90e9403 | VFG CUDA stream restores default creation |
| P3/D2 + i18n | 22eb692f | The word list check will fail if there is no translation; complete all new copy and SettingsPage:240 |
| P2/C1 | 99239c91 | The startup directory is subject to the version record; if the switch fails when app\ exists, it will not fall back to the old activation; the launcher is checked end-to-end. |

## D4: 2.2.3 Modify the old test (relative to 2.2.2)

| test | 2.Changes in 2.3 | This branch handles |
|---|---|---|
| NvidiaLowLatencyTests.h, tst_nvidia_low_latency.qml | Available when changed to "On + Enhance" | Reverting to 2.2.2 (U1); new test retention for capture delay policy |
| EffectAvailabilityTests, NrModelSettingsTests, EffectChainTests (AMD size), tst_nr_web_editor.qml | Change to AMD 1440p | Recovery 2.2.2 (U4) |
| LiveGpuSchedulerTests (phaseAllowance) | Added "1.05x Smooth Preservation" | Change to "1.05 times is 0" (P0-5); 2.2.2 The original assertion remains unchanged |
| LiveGpuSchedulerTests(FgCostSettling constant) | Number of trial groups 4→3, maximum doubled 2→4 (2/4/8/16/32 s) | Retention: more conservative, consistent with the direction of stabilization; users are still advised to inform |
| EffectChainTests (1:1 RTX video super resolution) | Changed to not doing same-size repairs (#357) | Reserved, corresponding to U2’s default "keep deleted", pending user decision |
| EffectChainTests (AMD Optical Flow Dimensions) | Change to only NR and follow the first layer of NR when using optical flow | Reserved (correct fix for Wave 1, consistent with 11-28 transition) |
| tst_dedup_modes.qml | Copywriting renaming in deduplication mode (Wave 3) | Reserved, interface copywriting is a product decision, please inform users |
| tst_mask_editor.qml | Eliminate the default expansion state of the editor | Reserved, please inform users |
| NrCorrectionGpuTests, NrTemporalGpuTests | Follow performance NR layer shader binding changes | Reserved; objective image quality comparison of D3 has not been done. |

## verify

Full report and comparison table:`reports/claude-223-stabilize-20261129/REPORT.md`,receipt `FINAL.json`, original data `tests/claude-223-stabilize-20261129/runs/`. 

- Build: The complete build (2 concurrent) passed, including two test targets that could not be compiled originally.
- Units/contracts: presentation_worker 278, repair_contract 390, effect_chain 593, effect_availability 83, nr_model_settings 46, live_timing 577, realtime_preview 57, preset_library 691, ui_contract, ui_i18n, etc. all 0 failed; Qt Quick 309/0/1; glossary 3889 entries 0 missing.
- Real machine (RTX 5070, monitoring window idle 320 frames):
  - 4K file VFG high 3X window (the scene where you are stuck): 2.2.2 monitoring window has an average of 17 frames, the longest freeze is 1–1.9 s; the repaired version has an average of 295 frames, the longest pause is 18.7 ms, and the longest desktop is 11 ms. Veyra automatically switches to 2X and prompts "VFG high 3X each pair is about 39.2 ms, exceeding 33.5 ms Budget, automatically switched to 2X".
  - Full-screen same scene: average 297 frames, maximum 18.7 ms; manual "real-time": automatically returns to "high" at the 5th second, maximum 31.4 ms.
  - Capture card playback 4K 3X (manual real-time): returns to "High" at 2 seconds; stops after one trial (37.6 ms, more than 2% over budget), 59–60 frames per second for 60 seconds; there is a 115.7 ms pause during broadcast initialization.
  - File Near Full (VFG High + Medium 3X): GPU Ready P95 Mid 26.8 ms (33.5 ms between frames).
  - Long run 4K NR + VFG high 2X 120 s: 0 errors, no memory increase, maximum pause 15.8 ms.
  - Hot switch: pause at sampling point 26/72, same as 2.2.2; maximum continuous pause 10–14 s, 2.2.2 this time 8 s (not up to "not to exceed 2.2.2").
  - Watchdog injection: command slot stuck for 9 s, dump written out at 8.06 s, restored later.
- Launcher end-to-end: Fixed version 6/6, 06cac58c ran the old version in the "record new version/app old version" scenario.

## Not done or verified

- P0-2 Item 4: 4K 3X of 2.2.3 is about 0.35 ms more expensive than 2.2.2. The source is not bi-divided wave by wave and is not optimized.
- P0-3: No error verification of 2 minutes of 4K NR + VFG 3X under the D3D12 debug layer is performed (debug layer construction is required); the failure path after the fence timeout (>10 s) follows 2.2.2, and no new injection is added.
- P2: The updater only does the launcher layout end-to-end check (fake player 6 scenes). Real 2.2.2→2.2.3 upgrade, 2.2.3→2.2.4 atomic switching of signed update packages, files being occupied during switching, and launcher self-replacement all require signed update packages and formal packaging scripts, which were not run this time.
- P3/D3: Completed in "Supplement" below (three segments of SDR material); HDR source has not been tested.
- RECTIFICATION The performance retest in Section 3 (QML cache on, same priority, 3 alternations, CPU slope) has not been done; this time only the stability is tested.
- 30-minute long-distance running, real capture card, and other graphics cards (AMD/Intel/30/40 series) are not tested; all real machine data comes from the local RTX 5070, 320 Hz HDR/VRR screen, and UU remote is turned on in the background.
- U2 (1:1 RTX video super resolution repair and delete) and screen edge patching are enabled by default, still to be decided by the user.

## Supplement (afternoon of the same day): Actual testing and repair of other requirements in the Antigravity solution

Users requested that the issues mentioned in the Antigravity round of dialogue that have not yet been completed be addressed: 60 → 30 / "Crazy reset of frame generation model" during automatic deduplication, high-load VFG expired frames, #401, settings page becomes full screen, NR performance file color is strange. The actual measurement uses capture playback (the engine has the same set of scheduling codes; software decoding and deduplication will only take effect when comparing the entire picture - the frames played back by hardware decoding have no picture identification, and neither version is deduplicated) and the real program injection driver. The material is two variable frame rate sources generated by Antigravity (1080p60 internal 40/30/20 frames; 1440p 59.94 internal 30→26→22→27.5→30 frames, simulation #401).

| submit | content |
|---|---|
| 884a52fa | 2X restores the pair-by-pair admission of 2.2.2 (full-scale sustainable judgment and full-scale cooling are only used for 3X/4X); Wave 9 "advance frame fetching" is only enabled when the entire group takes time to fit into the frame interval; 60→30 stretched frame pair restores the phase learning of 2.2.2 and the basic delay according to the actual span, and the phase upper limit of #401 is retained |
| 78112eec | Lazy loading of the dialog box does not execute the "when opening" logic when opening it for the first time: DialogLayer adds opened(), and 7 dialog boxes are changed to onOpened |

Actual measurement results (RTX 5070, capture playback, 2.2.2 compared to the repaired version):

- Automatic deduplication (two pieces of material): the two versions are consistent second by second, the output accurately follows the game frame rate (40/30/20 → 80/60/40; 26/22 → 52/44), 0 frame generation history resets, 0 expired frames, and no dropped frame seconds. Native playback does not reproduce the "crazy reset frame generation model".
- 60→30 (intelligent compatibility) in the game frame drop segment: 2.2.3 Each stretched frame pair (one frame occupies 3 frames and 50 ms) is displayed as 33 + 17 ms (100% uneven), 1% low 30.6; after repair, 25.1 + 25.1 ms (0% uneven), 1% low 39.4 (2.2.2 is 38.2). The phase is from 36 → 44 ms in the frame-dropping period, and returns to 36 ms after stable 30 frames. There is no drift like #401.
- 60 frame content + VFG high 2X 1080p (P95 17–19 ms per pair, frame interval 16.7 ms): 2.2.2 110 fps / 15 expiration; before the repair, the entire frame generation was turned off (60 fps), and after the 2X whole-frame judgment was removed, almost all generated frames were expired (60 fps, GPU 88%), due to Wave 9's early frame fetching queues the next frame behind the running frame generation; both repaired 112 fps / 9 expired, automatic deduplication mode 113 / 3 (2.2.2 110 / 1).
- Dialogs (real program, 13, window 1280×800 and full screen 2560×1440): all centered floating cards, the same dimensions as 2.2.2 one by one. It was also discovered that lazy loading regression: refresh/read when 7 dialog boxes of capture card, PS5, Moonlight, Xbox, screen capture, audio, and network address are opened are never executed (the native PCIe capture card list in the capture card dialog box is empty), which has been fixed.
- NR performance layer color (real program screenshots, three GTA VI recordings × 3 pause frames, Oklab): Current Oklab version ΔE mean 0.17–1.22, colored pixels with hue shift >10° ≤1%, neutral color shift ≤0.002%, dark a/b drift ≤0.26, brightness change direction consistent with NR itself (related 0.96–0.995). The same picture was calculated offline according to the original linear formula of Wave 4. The number of colored pixels with a hue shift of >10° is 6–14% during the day, up to 28% at night, and about 0.8% of the pixels in the dark area have negative values-this is the source of the "weird color"; Antigravity 06cac58c’s Oklab modification is correct, and the shader is not changed.
- NR output comparison 2.2.2 (same pause frame, identical source picture): ΔE mean 0.14–0.26, p99 1.4–1.9; the two runs of the repaired version are the same pixel-by-pixel, so this is a small difference caused by the 2.2.3 NR pipeline changes (merged downsampling encoding, output encoding), below the visible threshold, not traced.
- Qt Quick: 307 passed, 2 failed, 1 skipped. What failed was the two items of BeautyListDelete. Replacing all the QML that was changed today back to the original version, and the original 2.2.3 build of Antigravity also failed. The same test passed in the morning, and it was determined that the environment problem of the machine at that time was not identified.

Still haven’t done yet: color comparison of HDR source, 30-minute long run, deduplication/60→30 on the real capture card (the PCIe card of this machine is not connected to the game signal, so playback is used instead).
