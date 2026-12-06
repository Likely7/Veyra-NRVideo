# Frame generation stability and existing function finishing plan

2026-09-21 Follow-up study: P1/P2 scheduling construction details by
[frame generation execution and presentation reconstruction plan](FG_RUNTIME_REPAIR_PLAN_2026-09-21.md) convergence;
The new solution has not yet been implemented or has achieved performance acceptance, and other to-do and historical evidence status below will continue to be retained.

Date: 2026-09-21. Status: User authorized to execute, P0 timeline diagnostics in progress.
Start of construction archive `d2ae8ee` / `checkpoint/pre-fg-stability-20260921`; 
Isolate branch `codex/fg-stability-20260921`. There are no fully accepted scheduling optimizations yet.
P0 diagnosis has been archived; P1 true source time prompts candidates for repeated short tests with benefits, is turned off by default, and there are still output bursts.
Evidence and remaining acceptance can be found in [Construction Progress](../reports/FG_STABILITY_PROGRESS_2026-09-21.md). 
Allow local modification, construction and bounded testing, without pushing or packaging for release.

## goals and boundaries

The goal is to reduce long gaps, maintain source frame continuity, and improve interpolation accuracy while preserving user-selected
Magnification, resolution, enhancement quality and functionality. Average FPS improvements alone cannot be relied upon to complete a fix.
No fixed waits, no automatic magnification reduction, no reliance on blurring, turning off effects, reducing internal dimensions, or sneaking in
Lose more source frames to create revenue. Existing bounded real-time catch-ups must still process and record dropped frames according to the real PTS.

The native RTX 5070 is the engineering acceptance benchmark; other hardware is given to users for internal testing and will not block native repairs.
It is also not possible to write that this machine has passed as all models have passed. New processing paths for NR overlays and Dolby Vision continue to be on hold.
The generalization 1.4.2/1.4.3 that has been decided to stop will not be restarted; only specific problems that can be reproduced by this solution will be studied.

The 60fps source frame interval is 16.667ms, and the ideal output interval for 4X/6X is 4.167/2.778ms.
Source frame coverage, temporal position of generated frames, commit interval and frame age must be observed separately.
Software submission, SDK internal submission, system display events, and screen actual light are different indicators.
Low average GPU usage does not prove that key resources are available; stable power consumption does not independently prove smoothness.

## Baseline and current status

- Workspace:`E:/项目/Veyra/worktrees/playback-nr-20260920`. 
- Historical comparison baseline:`codex/fg-utilization-20260921` / `e71d715`; 
  The current construction baseline is the above `d2ae8ee`, which contains overlap experiments that are turned off by default and not accepted.
- Beta delivered:`f029707` correspond
  `E:/项目/Veyra/test-packages/1.4.4beta-20260921-nr-followup/`. 
- Official version reference:`v1.4.3` / `3b4570e`, does not mean that high rate stability has been passed.
- Existing unsubmitted optical flow/super resolution overlapping experiments, quality probes and scripts must be inventoried first and saved separately.
  It does not overwrite or mix with the baseline, and experiments that are turned off by default are not considered accepted optimizations.
- Create separate recoverable archives of actual baseline and experimental status before implementation. Each modification that passes acceptance is independent
  Submit; if it fails, only this change will be revoked, the evidence will be retained, and the modifications made by users or other tasks will not be rolled back.

| project | current conclusion | Subsequent vesting |
| --- | --- | --- |
| XeSS 4X heavy load source frame continuity | Worse than 1.4.3; the old version repeatedly stops frame generation, which is not a correct repair baseline. | P1 |
| DLSS 4X/6X long gap | Still exists; not all loads fail | P2 |
| Jelly feeling/deformation | No improvement acceptance evidence obtained | P1/P2 Image Contract Check |
| Output frame limit | Unlimited by default; XeSS/FSR paths are not yet supported | P3 |
| UI layout/capture startup | It has been repaired and there are partial regressions. Fast scrolling and true cross-screen have not yet been fully accepted. | P4 |
| Subtitles two lines reduced/full screen locked | The default font size has been modified and locking has been implemented, but the HDR floating window behavior still needs to be checked. | P4 |
| NR anti-flash | Already implemented and turned off by default. Some samples are valid. There are still limitations on fast movement and heavy loads. | P5 |
| independent denoising | Not connected, existing VFX creation attempts failed. | P6 |
| NR model style | Still as of 0/1/2, 033 does not provide a portable new model style | No fictitious new number |
| Feedback from GC551/GC573 and other devices | No affected equipment has been repaired and accepted | Keep the problem, don’t claim to solve it |
| Elgato HDR | If there is user feedback on successful repair, promotion to full device acceptance is prohibited. | Keep fixes and regressions |

## P0: Gather evidence and establish an attributable baseline

Prioritize the reuse of existing logs, source code and tests, and do not repeat large matrix benchmarks. Fixed media clips, effects order,
NR internal size, super resolution mode/quality, optical flow, window/swap chain size, display mode and runtime identity.
Native 4K input to 4K is not the same as true 1080p super resolution to 4K. XeSS and DLSS currently have different output sizes.
Cross-backend results with different pixel loads cannot be used as performance rankings.

First do timeline alignment: source ID, epoch, revision, real PTS, A/B identity, subframe index,
Generate validity, budget rejection reasons, GPU submission/completion, XeLL, Present start and end, queue residence.
Multiplexing bounded memory tracking; the entire online cumulative interval distribution and long gaps cannot only report the last few seconds or
A set of generated intra-frame intervals. Sampling export is done after the test. Normal playback, frame-by-frame writing to disk or pixel readback is prohibited.
Cross-CPU/GPU clocks need to be calibrated; data without calibration are reported separately, and the addition of irrelevant stages P95 is prohibited.

Output: Classify the main long gaps and mark the evidence coverage and unknown parts. The schedule will not be changed without evidence.

## P1: Correspondence between XeSS time and frame

See Magpie fork `3841698348bfb246623d4acf791984c8b68a577b` source code,
No longer use binary panel running scores of different input links as a judge of merit.

1. Check whether the input texture, previous frame, optical flow, size/unit/direction and A/B time interval are consistent;
   Covers frame skipping, repeating frames, resets, zooming and format switching. Game native vectors are not assumed to exist in the video.
2. Separate the real source time, input input time, GPU working time and SDK wait. confirm `frameRenderTime`
   Practical usage in current SDK and compatibility patches. Passing 0 is not a confirmed error.
3. Prioritize the verification of the feedback hypothesis that "Present backpressure lengthens the estimation period and further slows down the input."
   If true, experiment with source identity/timestamp-aware estimates with explicit reset; Magpie's median estimate is only a candidate.
   You cannot hard-fill the nominal 16.667ms to actually skip multiple frames of input, nor can you repeatedly deduct waiting.
4. If the evidence points to resource waiting or XeLL marking cycles, only that part will be repaired; the optical flow and rhythm algorithms will not be changed at the same time.

Check documents:`src/engine/VideoPresenter.cpp`, `src/gfx/XessPresenter.cpp`, 
`src/gfx/XessPacing.cpp`, `src/engine/EngineController.cpp`. 
Magpie source highlights:`XeSSFGTiming.h`, `XeSSFGPresenter.cpp`, `Renderer.cpp`. 
Reused code must document fixed commits, GPLv3 sources, actual changes, and third-party statements.

Completion conditions: The frame coverage of the same load source and the entire output rhythm are improved, the frame age does not increase, and the image correspondence is correct.
No regression in 2X/4X and switching/zooming under light load. If only the FPS increases, the burst becomes heavier, or the deformation increases, then roll back.
The maximum local XeSS limit is 4X. It is prohibited to use DLSS6X configuration as XeSS6X acceptance.

## P2: DLSS full set of gaps and recovery

For each long gap association: first/last deadline, budget estimate, actual GPU time consumption, entire group rejection,
Expired discarding, status readback, and history warm-up. First, distinguish between "too late to count" and "had time but was mistakenly rejected".
Key inspections `FgRecoveryBudget.h`, `EnhanceGraph.cpp`, `EngineController.cpp`. 

Only correct proven double billing, failure estimates, incorrect deadlines, or unnecessary recovery. The history that needs to be restored cannot
Skip; each generated output must still have matching validity and fences. You cannot force admission of an entire group of late arrivals indefinitely.
Keep the 2X/4X/6X selection and do not replace user requests with automatic downshifting.

Choose another direction only if the timeline proves that there is an idle that can be eliminated: Isolate blocked source Read/Present,
Or have a truly independent NVOF work overlapping with Video SR. Resource ownership, cancellation, retirement and queue caps first
Write it clearly and then implement it. There is already an independent rendering queue, and adding another queue is not considered a new solution.

Completion conditions: The number of long gaps/tail intervals decreases, the effective coverage generated does not decrease, source coverage, frame age, audio
And image quality does not deteriorate. Combinations with insufficient computing power report measured boundaries and do not claim stable full magnification.

## P3: Complete the output frame limit contract

The default is left unrestricted; user frame limits, vertical synchronization, and display refresh rate are saved and interpreted separately.
First verify whether the XeSS/FSR provider has an available output rhythm interface. It is forbidden to directly limit the real input to
Target output FPS/magnification to pretend to be output limit. You cannot secretly lower the source frame rate by the display refresh rate.
If you need to render layer selection frames, you must prove that the SDK queue, life cycle and uniform sampling contract are not violated;
Make it clear that this is the upper limit of the output, and there is no guarantee that any magnification/refresh rate can be displayed at equal intervals.

Unlimited coverage, 30/60/120, custom non-divisible values, dynamic switching, save and restore, vertical synchronization switch.
24fps video cannot display 120 complete independent frames per second at 60Hz, no false promises are made.
Remain explicitly "incomplete" when there is no correct integration path, and must not pretend to be successful.

## P4: Return of existing functions and finishing

- UI: fast scrolling, grouping, drop-down hover, numerical input, single item restoration, NR preset, professional window
  Drag and zoom continuously; check for overlap, ghosting, flickering and coordinate drift. Layout single testing does not replace dynamic visual inspection.
- Subtitles: single line/double line/multiple lines, text/graphics, subtitle switching and continuous adjustment in the same font size; retain screen overflow protection.
- Full screen lock: the mouse does not pop up the control, and the exit path is valid; recording HDR status and swap chain reconstruction cannot
  Claims HDR tone jump elimination just because the lock button is active.
- capture: available devices on this machine to verify first frame, continuous rendering, format/frame rate switching and disconnection recovery; not valid
  The signal cannot be used as a game acceptance, and the video cannot replace the DirectShow capture acceptance.
- DLSS/XeSS switching, seek, pause and resume, scene switching, zoom/DPI, exit and initialization failure rollback.
  When this machine only has a single screen, it clearly records the real cross-screen test, and the synthetic DPI does not pretend to be a physical multi-screen pass.
- HDR color contracts, color grading, screenshots, and settings migration are retained; targeted export regression is added when shared images are modified.

Only recurring issues will be fixed, no full UI reconstruction or full capture architecture replacement will be done.

## P5/P6: NR anti-flash and independent denoising delivered separately

P5: Anti-flash is turned off by default. Use the same source frame comparison to turn off/on, focus on quick turns, occlusion, thin lines,
Text, skin tone, dark noise, lens cutting and HDR. Look at both residual flicker and details and tailing; edge energy
This does not mean that all details are preserved. History weighting has a visual response cost and does not claim zero latency because there are no additional future frames.
First locate the GPU cost/history rejection problem and then optimize. Do not use strong smoothing in exchange for low flicker values.

P6: Independent denoising: First complete the minimum GPU-only creation, input and output and quality verification, and then discuss product integration.
The previous failure to create NvVFX does not mean that the native graphics card does not support it; only retry when there is evidence of new interfaces/dependencies.
One cannot speak of super resolution quality numbers or named presets as new NR model styles. If no implementation is available, it is explicitly unfinished.
No null switches are appended; new running components must comply with existing source, license, and release authorization rules.

## Limited Experimentation and Acceptance Rules

Each positioned hypothesis first makes a minimum candidate; after failure, it can be revised with new evidence at most once, and there is no new evidence.
Stop in that direction immediately. It is forbidden to change parameters to increase the running score infinitely. Old failed direction check
[Non-NR experiment record](../reports/FG_NON_NR_EXPERIMENTS_2026-09-20.md), repeated without reason.

Diagnosis usually takes 10-30 seconds. Candidates use 30-second comparisons of the same fragment order and staggered; only do it when there is stable profit.
120 seconds continuous verification. Each process takes up to 300 seconds with a watchdog; the build is not parallel to the GPU performance test.
Record the entire segment and the steady-state segment, and start and cut lenses are listed separately; the income from different runs must exceed the baseline's own fluctuations.
Do not rerun when there is sufficient evidence. If you cannot observe the actual interval or pixels of the generated frames, it is clear that the item is not accepted.

Simultaneous recording of acceptance: source frame coverage/frame skipping, valid generated frames, entire interval P50/P95/P99/max and long gap
Number of times, commit burst, frame age/queue residency, audio continuity, GPU time/wait, and image quality.
Power consumption/occupancy only assists positioning. Does not increase fixed waiting, nor accept the smoothing gains from increasing queuing.

The status of each stage is "to be executed/located/candidate verification/accepted/rollback/restricted by conditions", and the process is prohibited from exiting 0
Written as image quality or frame rhythm pass. After acceptance, create an independent Git archive to record commands, EXE and runtime identities,
Test configuration, results, untested range, and fallback points. We will ultimately decide whether to create a new beta.

Products are unified in `E:/项目/Veyra/{tests,logs,tmp,build}/fg-stability-20260921/`; 
The source code, scheme and WORKLOG are in the current workspace. Do not push, do not publish, do not replace existing delivery packages.

## evidence entrance

- [Current status](../../CURRENT_STATUS.md)
- [Link Review](../reports/FG_PIPELINE_REASSESSMENT_2026-09-21.md)
- [Compare with condition 1.4.3](../releases/RELEASE_143_SCHEDULING_COMPARISON_2026-09-21.md)
- [Delivered for beta acceptance and limitations](../reports/NR_FG_FOLLOWUP_ACCEPTANCE_2026-09-21.md)
- [UI, capture and correction of the original six requirements](../reports/CORRECTIVE_AUDIT_2026-09-21.md)
