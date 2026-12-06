# 2.2.3 Performance plan implementation record (2026-11-29)

- Branch:`claude/auto-config-20261129`(On top of the 2.2.3 stabilization branch). Only submitted locally, not pushed, not merged into main, and not released.
- plan:`docs/PERF_PLAN_2.2.3_2026-11-29.md`(Chinese abstract) with `docs/PERF_PLAN_2.2.3_DETAIL_2026-11-29.md`(Fable 5.2 original proposal).
- Main submissions:`ee7af6da`(Batch 0–2 and merged PR), please see the end of this article for subsequent review and fixes.
- Reports and raw data:`E:/项目/Veyra/reports/claude-perf-223-20261129/`, playback running directory `E:/项目/Veyra/tests/claude-perf-223-20261129/runs`,script `E:/项目/Veyra/tmp/claude-perf-223-20261129`. 

## Itemized status

| item | state | Change the law | control switch |
|---|---|---|---|
| M1 PR #415 | done | Each GPU stage, capture delay, and scheduling wait window are changed to 2 seconds; capture-timing is added `gpuNrMaxMs`, `gpuReadyMaxMs`, super one frame count | — |
| M2 reason code | done | Count of decisions per frame generation pair, one row per second `[fg-reasons]` | — |
| M3 material | done | `tmp/.../gen_clips.py`: 4 frames stutter (60/59.94), 27 frames ↔ still, 30 frames + 60 frames small elements, no signal, noise | — |
| A1 static hold | Made (default change, approved) | 2.1.9 Rules: 2.5 content cycles (at least 3 frames, 41.7 ms) will be considered static. The first re-swipe falls on the content beat, and then re-snaps according to the content beat (rounded to the whole frame, 2 frames when unknown, minimum 15 frames); slow capture of ≥25 ms per frame maintains the original rule | `VEYRA_TEST_DEDUP_HOLD_PER_SAMPLE=1` |
| A2 Small changes outside the beat | Did (default change) | When frame generation is on, the change component is <4096, the distance from the previous retained frame is ≤1.25 frames, and the game beat is ≥1.75 frames, it is merged into the next game frame; the beat is also learned from the "big change" interval (the fitting period will sometimes be 1 frame if the word skips from the first frame) | `VEYRA_TEST_DEDUP_KEEP_OVERLAYS=1` |
| A3 noise adaptive weight judgment | Not done | Requires RGB24/MJPEG real card material to adjust the threshold; wrong judgment will lose the real picture | — |
| B1 trial retreat | done | The upper limit returns to 8 s; only skipping due to cost reasons fails (short pairs and keeping running empty do not count) | — |
| B2 cool down wake up | done | Threshold changed to max(0.3 ms, snapshot 15%). "Clear the hold when ready during the hold period if P95 <0.6×interval" is not done: frame generation is not run during the hold period. The ready time only includes basic processing. It is almost always lower than 0.6×interval, which will turn the hold into a trial every 2 seconds. | — |
| B3 Denied Protection | done | The model will not be run during the hold period, and the "most recently measured cost of the entire set" will be used to determine the empty run (after the frame generation sample expires, it will not be misjudged as feasible because only the basic cost is left). It will be restored after 3 consecutive pairs of feasible pairs; the hold caused by short pairs will exit when the first pair is feasible. | `VEYRA_TEST_LEGACY_REJECTION_HOLD=1` |
| B4 3X/4X Sustainability | done | The fastest nominal tempo of nearly 60 s for continuous judgment of the entire gear, full-scale testing, and cooling and wake-up. | — |
| B5 phase amount hysteresis | done | >1.00× off, <0.95× for 2 s and then on | `VEYRA_TEST_PHASE_NO_HYSTERESIS=1` |
| B6 capture path seed evaluation | done | DLSS/FSR/ANR/AMF FRC returns to Seed when it is rejected and can afford preheating; VFG (skip retention history) and RIFE are not used; they are not used during hold/trial backoff; the seed is rejected for rejection protection. | Follow `VEYRA_TEST_LEGACY_REJECTION_HOLD=1` closure |
| B7 output upper limit rounding | done | `ceil(cap/sourceFps-0.03)` | — |
| B8 late frame generation | done | Late generated frames are sent after leaving at least 40% of the slot (≥2.5 ms); under fixed refresh vertical synchronization, they will be lost after the next frame falls into the same refresh. | `VEYRA_TEST_LEGACY_LATE_GENERATED=1` |
| B9 merges five sets of state machines | Not done | The plan itself classifies it to 2.2.4 ("This version only does the convergence of B1-B5, no rewriting"); rewriting will revert all verified behaviors. | — |
| C1 content late reservation | Made (default change, approved) | Balanced half grid, 5 s wall clock; Extreme speed 1/4 grid, 3 s; Smooth gear maintained 2.2.2 (whole grid + 10%, 30 s, pause when stationary) | Select "Smooth" mode |
| C2 reload deadline margin | Done (approved) | The upper limit of 3 ms is only for smooth mode, and the rest returns to 1 ms. | Select "Smooth" mode |
| C3 VBlank Nudge | Done (approved) | Only for smooth files | Select "Smooth" mode |
| C4 capture driver buffer | Not done | Exploration items require T900/T911/HWS real cards and signal sources to be exported card by card. | — |
| D1 priority press flip mode | Done (approved, see below) | "Auto" full screen: The system reports that DWM synthesis (mode 0/3) lasts 1 s and then presses to high, and the rest (including query failure) uses real-time after 2 s; the overload guard adds a fourth condition "present to on-screen P95 > 3 refresh cycles and ≥8 ms" | — |
| D2 GPU usage | done | Calculate the maximum cross-process sum for a single engine node (same as Task Manager) | — |
| D3 high/real time cost | Tested | See actual measurement | — |
| D4 system throttling | done | Exit execution speed and timer resolution throttling on startup | `VEYRA_TEST_POWER_THROTTLING=1` |
| D5 power button | Not done | I need your approval; the existing driver configuration code only supports two G-SYNC settings, which need to be generalized and add interface/backup/restore/10 languages; the local graphics card is locked at the highest frequency, and the effect cannot be verified | — |
| E1 first step HDR present halfway | done | Curves and static metadata belong to the entire pipeline (present will be emptied before changing settings). Only frame-by-frame dynamic metadata (Dolby Vision RPU/HDR10+) will be written in advance, so HDR is also present halfway when "no frame-by-frame dynamic metadata"; Dolby Vision P7 is still excluded | `VEYRA_TEST_HDR_NO_CHECKPOINT=1` |
| E1 second step independent present thread | Not done | The present step captures a large amount of status of the engine thread (graph, presenter, timeline, statistics) by reference. To achieve thread safety, it is to rewrite present; SDR already has checkpoints, and the estimated benefit of the solution is +1–3 frames 1% low | — |
| E2 PR #414 | done | Really defer ResizeBuffers when dragging/zooming | — |
| E3 Zoom Tips | done | When present ≥180 frames and GPU ≥90%, the prompt is changed to "Save Performance" | — |
| F1 Duplicate screen without copying | Done (safe simplified version) | Only skip when the target buffer of this frame (upload memory or CPU plane, flip direction) is already the same picture; all static pictures are omitted, and the repeated samples of the dynamic 30-frame game are still copied (to omit it, the engine needs to reuse the frame, and the change area is large) | `VEYRA_TEST_CAPTURE_COPY_REPEATS=1` |
| F2 interface redraw | done | GPU interface digital easing 60→30 Hz (software interface is natively 10 Hz); audio level bar no longer exists | — |
| F3 edge patching enabled by motion | unnecessary | The compositing shader already has a fast path of "85–98% pixels within 5×5 without landing point and return directly"; press the edge to skip to read back or dispatch indirectly. | — |
| F4 NVOF parallel | Not done | The NR branch of Codex is being modified `NvOfSession`/Optical flow part to avoid conflicts; the scheme estimates that only 0.1–0.3 ms is saved in the NR→SR sequence | — |
| F5 DRED | Tested | See actual measurement | `VEYRA_DISABLE_DRED=1` |
| F6 reasoning reuse default | unchanged | You need to make a decision; it is NR and the Codex is being changed. | — |
| G1 continuously changes settings | Did (part of) | Continuous changes separated by <400 ms wait for 80 ms before rebuilding (up to 300 ms). A series of changes are only rebuilt once; the map itself cannot be canceled midway (`initialize` The cancellation pointer is only used for RDNA3 startup) | `VEYRA_TEST_SETTINGS_NO_COALESCE=1` |
| G2 breakpoint retention cost model | done | Capture clock breakpoint/driver discontinuity/jump only resets the time anchor; the cost model is only cleared when the work size or setting version changes; log meter costResets/anchorResets | Follow `VEYRA_TEST_LEGACY_REJECTION_HOLD=1` recover |
| G3 PR #331 All around | Already in the tree | The path UTF-8, FSR DLL directory, recording discard recovery status, setNrEnabled and staging heap all exist. | — |
| G4 #436 | done | Pack and add `--no-system-d3d-compiler`, d3dcompiler_47.dll no longer ships with 6.3.9600 | — |
| G5 long distance running | See actual measurement | — | — |
| H1 optical flow refinement candidate | Did (part of) | Add 3×3 vector median candidates; zero motion candidates make the FSR-generated object offset by about 5 pixels in the synthesis test (valid frames 11→3), which has been deprecated; spatial smoothing requires a new pass, which has not been done | `VEYRA_TEST_FLOWREFINE_LEGACY=1` |
| H2 optical flow size assertion | Already in the tree | `EffectChainTests` There are already two | — |
| PR #412 | done | Only retry with provider override when the version descriptor is rejected ("4." prefix matches the driver version already in the tree) | — |
| PR #413 | done | Identifies RDNA4 by PCI device number; first defaults to actual graphics card by engine | — |
| PR #416–#420 | Not combined | AMD NR / output stabilizer, belongs to the NR line that Codex is making | — |

**D1 Note**: The DXGI flip mode query in all logs (window and full screen) of this machine returns -1 (unknown). If "press high if the query cannot be found", the automatic full screen will always stop at high, which is equivalent to overturning your decision to "use real-time for full screen"; therefore, if the query cannot be found, press your decision to use real-time, and the overload guard will press the actual measured on-screen and wait for the downgrade.

## Revised after review (053f3977, 7c03126f, covering the corresponding rows in the above table)

Fable 5.2 Implementation Review:`reports/claude-perf-plan-20261129/REVIEW-impl-fable.md`(Second round `REVIEW-impl-fable-r2.md`). 

- **B4**: The fastest tempo in the recent past is the slowest per second, the fastest per minute, and is not less than 3/4 of the current nominal tempo; the duplicated tempo is recorded after learning (the "nominal tempo" of about 8 frames before the start of the broadcast is the capture cycle); the current nominal tempo is used for full-scale trial determination and cooling wake-up. Pre-repair: Short-term 60-frame content or the first few frames of broadcast will determine 3X/4X as the entire scene is unsustainable.
- **B3**: During the period of rejected protection, the judgment is based on the normal rules (full/downshift/fast model); if the frame generation cost estimate is fresh (there are full samples in the 2 s window), the model will be run without running; when it expires, a set of remeasurements will be run on the full pair (the generated frame expires as usual, and recovery admission is not counted), and the downshift/fast model will be run on the normal real and included in the recovery (they do not update the full estimate, and the second round of review is P0); the warm-up pair will also run on the empty. Removed the entire set of cost determinations that never expire (pre-repair cost spikes may never exit the hold).
- **B2**: The cooling snapshot is changed to the average of the 8 groups of basic costs after downshifting; the decrease in basic costs caused by stopping frame generation itself (field 3.4→1.45 ms) is no longer counted as cooling.
- **A2**: The folded overlay screen number is not included in the content frame rate (the game reads 30 frames before revision as 60, and the output upper limit/adaptive multiplier will be calculated incorrectly).
- **A1 Follow-up**: The pair that starts with a still state (the last new picture and the first repaint, spanning about 6 frames) does not run frame generation, does not raise the phase, and does not count as a cost failure; subsequent repaints are frame generation as usual. When first written and compared with the nominal beat, each hold pair of the still frame from the beginning is skipped (frame generation full stop). After playback, it is changed to compare with the hold interval (7c03126f).
- **D1**: Automatic real-time confirmation only belongs to this session, and is reset at the beginning and end of the session; before confirmation, the text is changed to "confirm the screen without being synthesized by the system and then use real-time".
- **G1**: No longer sleeps after draining; continuous changes that require rebuilding are deferred before draining, and the old settings continue to be out of the frame; changes that are paused and take effect in place are applied immediately.
- **B8**: The second round of review found that after changing the upper limit to min(), even the on-time generation of frames above 240 frames will expire, and the admission is still released according to the 10 ms grace, resulting in "per pair admission, per frame expiration"; it has been changed back to "no stricter than the grace": after exceeding the grace limit, at least 40% of the slots (≥2.5 ms) will be left, and the same refresh will be lost under fixed refresh vertical synchronization.
- **B5**: Only time hysteresis (>1.00 off, ≤1.00 for 2 s on).
- **D4**: When Windows 10 does not recognize the timer bit, it falls back to only executing speed throttling.

## Actual measurement

see report `E:/项目/Veyra/reports/claude-perf-223-20261129/REPORT.md`. 
