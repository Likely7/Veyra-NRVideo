# Full software known issue ledger and repair routes

Date: 2026-09-22. baseline `edfd886`, `codex/5090-capture-fg-20260921`. 
workspace `E:/项目/Veyra/worktrees/playback-nr-20260920`. 
The first version only reviews the document; the user subsequently authorizes the implementation in a bounded manner. The latest results are shown in the next section and
[Evidence of execution](BOUNDED_REPAIR_EXECUTION_2026-09-22.md). "Next steps" in older sections do not imply implementation or adoption.

## 2026-09-22 Bounded construction results

| serial number | This round of disposal |
| --- | --- |
| C2, H1 | Modified and passed targeted tests: format key through opening/reconnection, checking negotiated size/FPS/subtype; HDR query failure retains the valid status of the same target, clearing cache across targets. It is not a unified root cause proof that the user becomes confused/flickering. |
| D1, D2, D3 | D1 still has 6X long gap and specific content position errors; the 2X short test of this machine is about 120 submissions/s. D2 retains the existing P010 upload optimization, but the 5090 retest has not been obtained; the D3 compatibility path has not been changed, and 30/40 has not been retested. |
| X1, X2, X3, X4, F1 | XeSS4 with true super resolution + NR still has about 40 source/s problem, and the source time candidate continues to be off by default; resource contract verification and switching regression are passed, which is not enough to prove that the game jelly/underspeed flickering has been fixed. Stop performance tuning without new evidence |
| C1, C3, C4 | The native native four-format open/reconnect is passed. The measured 60 mode is about 57-59 and is within the existing 5% tolerance. It cannot be called a stable 60; the user's 1-second power interruption or the same input PotPlayer image quality difference is not reproduced. 4K YUY2 composite 1:1 brightness and color pass; user symptoms still open |
| A1, C5, C6 | Audio and compression decoding have been repaired and retained, and there is no retest of these real cards/codecs this round; compressing 10bit to 8bit is still a boundary |
| H2, H3 | H2 does not perform real HDR floating window/cross-screen verification, H1 cannot replace it; H3 retains the user-confirmed effective Elgato metadata repair, and does not change the global color |
| N1, N2, N3 | Independent denoising has not yet been delivered, NR anti-flash is off by default and is not used as a FG mask filter; the real style is still 0/1/2, no additional model files are created |
| P1, P2 | The final output frame limit of XeSS/FSR and the complete native Reflex+FG are still not completed; do not pretend to be input speed limit or low queuing fallback |
| U1, U2, U3, S1 | UI/redraw/preset/color/subtitle directional regression passed, FG resize and life cycle passed; did not pretend to be the actual high DPI quick drag/second screen/HDR/all subtitles codec acceptance |
| M1, E1, R1 | File playback, backend switching, pause seek/resume/exit of user videos passed; large MKV/audio track/export/PS5/desktop capture has not been changed in this round and has not been fully retested, and old fixes and boundaries are retained. |
| B1, Z1 | Only local R&D staging is updated, not an independent release package; no push/release; Dolby Vision/NR overlay suspended, NVIDIA FSR4 withdrawn |

Accept the correctness fix, but do not announce that the main performance problem has been solved; do not close the case with "pure lack of computing power" when the upper limit of the physical hardware cannot be proven.
The historical basis and unresolved issues are retained below. The current construction results are subject to the above table and execution records.

User requirements cover the entire software. History XeSS and DLSS 6X are the core unresolved items of this ledger.
It cannot be replaced by the latest capture log, nor can it be closed due to multiple rounds of "repair completed" records.
This ledger is a list of known issues and acceptance gaps. It is not a line-by-line audit of the entire source code or proof that all potential bugs have been exhausted.
For specific input/resources/HDR/definition construction boundaries, please see [Full Link Solution](../plans/FULL_CHAIN_REGRESSION_REPAIR_PLAN_2026-09-22.md). 

## 1. State caliber

- **Unresolved**: User symptoms or measurement issues still exist, and the cause cannot be promised.
- **Code Gap**: The current implementation has confirmed that a missing contract or feature is missing, but this does not mean that a user failure has been proven to be caused by this.
- **Candidate Not Accepted**: There have been experiments/no changes submitted, and the delivery conditions have not been met.
- **Repaired and awaiting return/actual machine**: There is evidence of repair and limitation; no repeated construction, and return after the relevant path changes.
- **Suspension/Withdrawal**: Comply with the user's decision and not convert it to this round of construction projects.

P1 indicates that it affects the main user experience, and P2 indicates functional gaps or limited working condition risks; it is not to predict the severity of unknown root causes.
The historical test below is not a re-score of HEAD today. Results with different versions, material sizes and statistical ranges will not be mixed.

## 2. DLSS: 6X historical issues have not been resolved, and 2X cannot be missed.

### D1/P1: High submission rate but uneven rendering

1.The 4.3 release notes themselves state that fixed 6X is not yet uniformly rendered: native 4K60, NR internal 1080,
When SR bypasses, the partial recent window is about 295–303 commits/second, and there is still a long gap of about 16.8ms.
This is not a stable 360fps, nor is it a true super resolution result under the same conditions.

The subsequent 30-second version comparison under the same conditions and on the same machine is:

| scene | 1.4.3 commit/s | The tested development version was submitted/s at that time | Interval P99, old/dev version |
| --- | ---: | ---: | --- |
| Native 4K, NR, DLSS 6X | 272.03 | 268.23 | 16.934 / 16.899ms |
| True 1080p→4K super resolution, NR, DLSS 4X | 135.44 | 134.42 | 17.063 / 17.099ms |
| True 1080p→4K super resolution, NR, DLSS 6X | 139.67 | 138.05 | 17.125 / 17.127ms |

The native input's rear segment 298 and another round's full segment 268/272 cannot be combined into the conclusion of "performance degraded by 30fps".
However, none of the three sets of results can prove uniform high magnification. 60Hz source frame interval 16.67ms normal;
If the target is 360 times of uniform output, the output interval should be close to 2.78ms. Frequent occurrence of entire 16.8ms gaps is abnormal.
P99 cannot explain the entire look and feel alone, but also needs to check the gap frequency, real screen time and actual display.

Already evidence: a set of heavily loaded DLSS 4X/6X samples about 132.85/135.93 commits/s,
295/361 Group real-only related to budget rejection/history seeding, expires to 0 after generation.
There is also a complete set of GPU measurements: native NR 6X about 18.07ms, real super resolution +NR+6X about 22.92ms.
These are serial work times under the current implementation, not unoptimizable hardware lower bounds;
Nor can we describe all losses as "calculated but deliberately not shown."

The next step is not to cancel the budget globally again:

1. Using the existing group-by-group evidence, the long gaps fall into missing input, late processing, budget rejection, one-time sowing, and
   Invalid generation, ready and not rendered in time. Each group is only counted according to its actual process to prevent repeated attribution.
2. Check whether a single recovery is triggered repeatedly on consecutive sources, whether the budget uses the correct ready fence/period of the same group,
   Whether the original frame is rendered incorrectly affects the next set of states. The correct seeding fix is already preserved; don't rewrite it without a counterexample.
3. Only the specific sequence/status errors for "The generation is valid and ready in time but missed rendering" will be fixed;
   No need to delay deadlines, stack frames, or reduce image quality to make passes on GPU critical path over-budget sets.
4. Use footage with known motion positions to check the time positions of the original frame and each generated frame to fill in the gaps left by old records
   interpolation-position acceptance gap. Texture pixels not being covered does not equate to correct interpolation time.

Completion threshold: The ratio of long gaps and bursts in the entire section under the same working conditions is improved, and source coverage, frame age, and image quality do not deteriorate;
Only the average submission rate goes up without acceptance. There is no promise of 6X for all machines under the current computing budget.

### D2 / P1: 5090 companies 2X are not satisfied, low occupancy

User logs for 4K P010/60, native NR, quality optical flow show source processing ~56–58fps,
Total commit ~106–114fps; budget ~999 accepted/1 rejected, 690 valid builds/0 invalid,
689 Generate render/1 expired. Quality optical flow is about 5.3ms, NR is about 8.5ms, and ready is about 14.7–15.3ms.
Therefore, this log does not support the explanation of "a large number of generated frames are blocked by the gate".

Accepted P010/P016 redundant CPU upload elimination, the local upload median value is about 2.4→0.93–0.98ms,
18 GPU pixel fingerprints are identical. Still missing 5090 corresponding to the entire link retest; switching and reconstruction takes about 1.618 seconds,
About 95 is calculated separately from lost sources and cannot be mixed into the steady state.
The next step is to follow the input → upload → optical flow/enhancement → generation → rendering to find the first overdue date, giving priority to 2X basic continuity.
On to 4/6X. Just because the 5090 GPU averages 60% doesn't mean that all features should be easily maxed out.

### D3/P1: 30/40 series compatible and continuous operation

1.4.1 User feedback is available, and this history cannot be overturned; but "can create Feature/can choose 6X"
and "The current version is evenly 6X on all 30/40 cards over time" are two acceptances.
Keep the existing native/compatible branches, and the 50 series will not apply the 30/40 patch; check switching, recovery, and
Timeout and exit. There is currently no evidence of a new real card, so it cannot be remarked as generally unopenable, nor can it be marked as passed for all models.

## 3. XeSS: 4X continuity regression and jelly/flicker handling separately

### X1/P1: Heavy load continuity is indeed worse than 1.4.3

Comparison of the same version: native 4K+NR+XeSS 4X, both versions are about 60 source frames/s;
True 1080p→4K super resolution +NR+XeSS 4X, source frame rate 58.51→39.84/s,
The outer Present interval P99 is 30.279→40.921ms; the SDK output is about 96.39→129.79/s.
You cannot use rising output numbers to mask poor source motion coverage.

The old version repeatedly suppress/resume 27/37 times every 30 seconds, and there was actually no frame generation during part of the time.
The baseline XeSSPresenter/Pacing implementation at that time was the same as 1.4.3, but the peripheral start and stop behavior was different;
The single commit has not been completed, so it cannot be said that the only cause of the commit has been proven, nor can it be restored by secretly stopping the frame generation to pretend to be repaired.
XeSS up to 4X, no 6X. XeSS at that time the swap chain was 2560×1440, DLSS generated 4K,
These data only support comparison with the same backend version and do not support performance ranking of the two algorithms.

### X2/P1: provider waits are interleaved with GPU work, low power consumption is not idle proof

Old test under the same working conditions: XeSS 2X source 60, output 120/s, GPU 91.58%; 4X source 39.84,
Output 129.79/s, GPU 72.73%. Diagnostics off pacing available to source 51.98, output 183.61/s,
GPU 94.81%, but burst rendering failed and cannot be used as a release solution.

351/351 reserved first subframe scheduling entries still have unfinished fence; entry to deadline segment
Average 8.465ms/P95 14.300ms, followed by a wait of ~3.815ms. About 8.5ms including GPU dependencies,
Queues and wake-ups cannot be completely deleted, nor can all GPU algorithm time-consuming calculations be calculated.
Another SDK returns 47.473ms for a sample with 36.954ms native Present.

The next unfinished step is to close the loop on the specific waiting for ownership: queue the signal of the fence, submit the preorder,
The ready moment and the actual presentation wake-up are related to distinguish the incomplete graph, incomplete provider generation, system Present blocking,
Scheduled late after ready. Before finding the exact error, no more simple experiments of removing the owner, changing the queue, or increasing parallelism will be conducted.

### X3/P1: Already source time candidate, not an accepted optimization

`VEYRA_TEST_XESS_SOURCE_TIMING` Off by default; historical source throughput is about 40→52/s,
The continuous sample is about 52.09/s, but about a quarter of the output interval is less than 1ms, and occasionally there is a gap of about 46ms.
Intel allows frameRenderTime=0, and the default 0 cannot be regarded as an API violation.
It only fills in the complete rhythm and image acceptance that this candidate lacks, and does not package it into a new solution and re-run throughput figures;
Disable if it does not simultaneously improve continuity, image quality and frame age. A set of pending solutions that have failed are not retried.

### X4 / P1: There is no unified cause for jelly, drag frame drop, and under-speed flickering.

The switching capability cache/XeLL cycle, window transformation motion mapping, and breakpoint recovery have been partially repaired;
Synthetic drag/zoom regression doesn't prove fast game turning without jelly.
Next fix NR/SR/optical flow settings and check motion, color, HDR base, mapped texture,
The actual consumption of the descriptor and provider is completed, and the under-speed and restored images are checked.
Algorithm motion estimation defects, color jumps, and temporal position confusion are recorded separately; AMD optical flow is not changed by default.
Does not rely on sharpening or masking with the default NR anti-flicker filter, does not turn off generation when dragging.

## 4. Summary list of all software problems and acceptance gaps

The following table supplements D1–D3 and X1–X4. Existing bugs that have been fixed will not be re-recorded as unfixed bugs.

| Number/priority | Modules and questions | Current status | Subsequent actions and closing conditions |
| --- | --- | --- | --- |
| C1/P1 | Native capture intermittent interruption/stuck | Unresolved; the latest log effect is fully disabled and there is still a callback interval of 1.18/1.31 seconds | Check callback entry/exit, lock, driver, owner first pause; including the entire process of interruption, the case cannot be closed with the fast frame after recovery |
| C2/P1 | Risk of becoming blurry after reopening/selecting the wrong mode | The format identity/FPS contract gap has been repaired, single test and local four-format reconnection passed; the cause and effect of user confusion has not been confirmed. | Retain the affected equipment for re-inspection and do not equate contract repair with full clarity repair |
| C3/P1 | Overall capture clarity is not as good as PotPlayer | Unresolved; existing YUY2 1:1 synthetic brightness test without additional blur | For the same format and size, first compare the source/1:1, and then look at the chroma reconstruction, scaling and NR residual; you cannot simply increase the sharpness |
| C4/P1 | GC573 RGB 53/57 and OBS 60fps | Actual card root cause/acceptance is not completed; recent FPS statistics fixes cannot prove throughput fixes | Divided into request/connection/callback/processing/submission; reuse the boundary evidence of C1 and do not forge duplicate frames to make up the number. |
| A1/P1 | GC551 Silent, partial multi-channel card | The missing timestamp, PCM/bit stream sink, and GetFormat fallback have been fixed, and the model of the actual card has not been accepted. | Check driver audio pin/carrier/decoding/output; do not bind irrelevant microphones according to brand |
| C5/P2 | Compression capture packet loss, B frame/hardware decoding recovery | EAGAIN, output identity, PTS, keyframe recovery have been fixed; real card overflow and other codecs have not been fully accepted | Retain bounded recovery; related modifications return packet loss/software and hard switching, and do not use native P010 as compression decoding |
| C6/P2 | Compressed 10bit/HDR input | Functional boundaries: software conversion explicit to 8bit NV12; non-native P010 path | It can only be supported after separately designing the bit depth/HDR contract. It cannot be pretended to be the existing native P010 support. |
| F1/P1 | Both backends are under-speed flashing/intermittent stutter | Unresolved; not limited to high magnification, nor accurate to 15 seconds | Starting from the 2X test, both D/X backends can check motion pauses, texture/brightness alternation and HDR output switching respectively. |
| H1/P1 | HDR query fails and is mistaken for SDR | Three-state and target isolation have been fixed, failed/clear SDR/target and session switching tests passed | Real HDR cross-screen acceptance is still required; it should not be regarded as under-speed flickering has been eradicated |
| H2/P2 | HDR control floating window causes tone switching | Full screen lock reduces triggering, not color link fix | Check swap chain/output color space/window compositing; real HDR display acceptance, case cannot be closed with SDR screenshots |
| H3/P2 | Elgato MK.2 HDR color cast/automatic recognition | Users have reported that it has been fixed; private metadata repairs are retained | No more global color adjustment; device tree, original state restoration and non-target devices are used as regression boundaries |
| N1/P2 | independent input denoising | Not delivered; VFX probe creation failed, no valid denoising output or GPU interop acceptance | First prove that the runtime/API/model within the license is available, and then connect the shared graph separately; there is currently no implementation plan to commit to. |
| N2/P2 | Image quality/cost of NR time domain anti-flicker | Off by default; the residual shader partially passes, and the subjective acceptance of fast motion is insufficient. | Detail, ghosting, HDR, switch/export return; 42ms old data without new filters/screen delay |
| N3/P2 | NR style 0/1/2 with 033 | Not a source of new models; presets cannot be passed off as additional styles | Keep the three real model files; no longer create 3–6 IDs, and do not rename NR to denoising |
| P1/P2 | XeSS/FSR custom final output frame limit | Currently it is explicitly not supported, and the default is no limit; the requirement has not been completed. | It must take effect at the final output layer of the provider and does not pressure the source frame; first confirm the available interfaces and do not need to enter a speed limit instead. |
| P2/P2 | Native Reflex+FG, VRR and tearing | Reflex+FG falls back to low queuing, VRR is unknown; XeSS can already transmit VSync | Separate acceptance of queue rhythm and scan synchronization; do not declare completion when there is insufficient evidence of complete native markup/real screen |
| U1/P1 | UI fast scrolling overlaps/smearing/control flickering/cannot keep up with dragging | Layout/redrawing has been repaired, static and some control tests passed, fast motion real screen coverage is insufficient | High DPI, continuous scrolling, pop-up windows, dragging and HDR linkage returns; if there are recurrences, local rendering will be repaired |
| U2/P1 | Corner zoom/cross-screen stuck | 1.4.3 Nested callback/DPI has been fixed, and users have accepted it and it is available. | This round of resource/display changes must be returned; synthetic DPI does not pretend to be true cross-screen |
| U3/P2 | Settings, Named Presets, V Contrast, Single Restore | There has been repair and limited regression, and there is no evidence of new recurrence. | Migrate old configuration/restart persistence/cancel transaction regression, not rewrite with new functions |
| S1/P2 | Subtitle pop-up window, continuous adjustment, double line shrinking/graphic subtitles | Fixed; the new default is not to automatically shrink, the bitmap retains the geometry | Multi-track, ASS explicit positioning, bilingual, PGS, multi-DPI/full-screen coverage; codec is not supported and does not pretend to be supported. |
| M1/P2 | MKV opens slow/seek, track switching, file clock | Existing hardware decoding/media and silent clock fixes are retained; no evidence of recurrence in this round | Cold open/seek/multi-track and under-speed audio continuity returns with large files; judgment cannot be made based on the old "30 seconds" record and still fails. |
| E1/P2 | Export failed/last frame, color correction not applied, NR+HDR screenshot | NVENC/CFR/color/screenshot fixes have been made; user HDR real screen combinations are not fully covered | When the shared image is changed, the export and cancellation/reopening, audio, subtitles, color correction, and screenshots are short-lived; frame-by-frame production access control is not restored. |
| R1/P2 | Window/desktop capture, PS5 streaming | Independent clock/connection fixes have been made, no evidence of this new failure | Source switching/still picture/minimize/reconnect and common processing map return; if there is no real source, it is clearly untested |
| B1/P2 | Mixing test packages, source code and diagnostic staging | There has been a leaky DLL/old manifest, and the repaired package does not mean that any staging can be delivered. | Next time, the source code and component list will be fixed in the package, and the inclusion/exclusion fixes will be verified item by item, and the compiled package will not be regarded as the portable package passed. |
| Z1 | Dolby Vision, NR overlay, NVIDIA FSR4 | The first two are suspended, and FSR4 is withdrawn. | Do not automatically resume construction; make it clear that existing AMD FSR SR does not support HDR, and do not pretend to be a universal HDR enhancement |

Current source code review positioning:`VideoPresenter.cpp:171` historical identity,`:177` Source time candidate,
`:272` Provider frame limit,`:284` FSR sync,`:293` Reflex fallback;
`CaptureCompressedDecoder.cpp:96` Compressed high bit depth conversion;`EnhanceGraph.cpp:804` FSR SR HDR border.
See Section 3 of the full-link scheme for the rest of the capture/resource locations. The line number corresponds to the current round of work tree, and future modifications should be located by symbol.

## 5. Construction priorities and prohibition of duplication

1. **First priority is D1/D2/X1–X4/F1. ** Existing group-by-group data is classified first, instead of adding a large pile of logs first.
   At the same time, use C1 to fully shut down the supply as a comparison to prevent public link pauses from being attributed to FG; we cannot wait for all capture /UI issues
   It's all over before dealing with the history of 6X and XeSS.
2. **The deterministic gap that can be closed independently is C2/H1. ** Taking fault injection and contract regression as the threshold,
   Don't claim they take care of all flickering, freezing, and blurring. C3 performs matching image quality control alone.
3. **Return to other modules before accepting any scheduled fixes. ** Low/high magnification, two backends, native and true super resolution,
   SDR/HDR, files and capture are separated; the related life cycle covers switching/seek/pause/drag/cross-screen/exit.
   Change public images and recheck screenshots/exports/subtitles/colors. You cannot just run FG smoke.
4. **Function gap single column. ** Independent denoising, provider output frame limiting, and complete Reflex are prerequisites for implementation.
   No false promises as this round of stutter root cause fixes. The hold item remains on hold.

No more scheduling: global cancellation of admission, queue expansion, fixed delay, increase queue priority, simple thread removal/
owner/output-by-output release, FG/Enhance overlap without new critical path evidence, NVOF/SR overlap,
Same group cost estimator, screen removal/optical flow history copy/native optical flow size direct transmission, XeSS group pending,
Present interval feeds back to the provider, drags to stop generation, automatically downgrades or reduces image quality.
Source time candidates only check the unfinished part. For details, see [Experimental Index](FG_EXPERIMENT_INDEX_2026-09-21.md). 

Each implementation is archived separately and has a fixed baseline; the minimum comparison is withdrawn if there is no benefit, and there is no need for another optimization to cover this regression.
Fully loaded GPU is not an acceptance goal, nor is stable power a substitute for correct motion/graphics and frame spacing.
Report boundaries when there is no evidence of software blocking that can be eliminated, and do not promise that the hardware will be able to perform at full rate through infinite trials.

## 6. Evidence and current round of verification

- [1.4.3 Comparison with the same conditions](../releases/RELEASE_143_SCHEDULING_COMPARISON_2026-09-21.md): Historical version number of this watch.
- [1.4.3 Release Notes](../releases/RELEASE_NOTES_1.4.3.md): The then-disclosed 6X/GC573/definition boundary.
- [Existing XeSS candidate and failure records](FG_STABILITY_PROGRESS_2026-09-21.md). 
- [NR/FG follow up and acceptance](NR_FG_FOLLOWUP_ACCEPTANCE_2026-09-21.md). 
- [Repair General Ledger](POST_1_4_3_REPAIR_LEDGER_2026-09-21.md): Historical cutoff point, the package status is based on the current entry.
- [5090 records](RTX5090_CAPTURE_FG_REPAIR_2026-09-21.md). 
- [Switch/YUY2/Definition](FG_BACKEND_SWITCH_REPAIR_2026-09-19.md). 
- [capture audio/screenshot/subtitles](CAPTURE_UI_SYNC_ACCEPTANCE_2026-09-19.md). 
- [Seven decoding/subtitles review](SEVEN_AUDIT_REPAIR_2026-09-19.md). 
- [UI/NR/Source Clock Correction](CORRECTIVE_AUDIT_2026-09-21.md). 
- [Early Full Link Acceptance Boundary](SCHEDULING_CHAIN_AUDIT_2026-09-18.md). 

This round does not run on GPU/real card, does not recompile, does not package, and does not submit/publish; only code and records are checked and documents are updated.
v1.4.0 failed in the pre-build stage, so it cannot be said that it has reached the current performance conclusion for v1.4.0.
The original seven uncommitted code/test files remain; HDR candidates are still awaiting run acceptance.
