# Full-link stutter, flicker and capture clarity review solution

Date: 2026-09-22. This document retains the facts of the project stage; subsequent users have authorized implementation,
For the latest results, see [Bounded Repair Execution Record](../reports/BOUNDED_REPAIR_EXECUTION_2026-09-22.md). 
"Not implemented/not run this round" below only refers to the read-only troubleshooting at that time and does not cover subsequent execution records.

Baseline:`edfd886`, branch `codex/5090-capture-fg-20260921`, workspace
`E:/项目/Veyra/worktrees/playback-nr-20260920`. Desktop checkout is not a baseline for this round of development.
This document replaces the execution sequence of the old plan; historical documents continue to be used as evidence and are not automatically converted to to-do.

Scope completion: [Full software problem ledger](../reports/WHOLE_PRODUCT_ISSUE_LEDGER_2026-09-22.md) It is the entrance to the complete question.
Single column history DLSS 6X, XeSS 4X heavy load regression, low magnification deficiency and legacy issues from other modules.
The following A–E are construction items organized by boundaries, which does not mean that all capture issues must be completed before processing historical frame generation;
The priority is according to Section 5 of the ledger, and D1/D2/X1–X4/F1 are all top priorities.

## 1. Judgment and boundaries

At this time, all feedback cannot be attributed to frame generation budget being too strict, nor can low GPU usage be interpreted as necessarily having headroom.
Continuous output requires at least: the input continues to arrive, the source image is processed, the time history matches, the generated image is valid,
Images are presented in correct chronological order. If you interrupt any of these links, you may get a very high average FPS.
and a very poor look and feel. You can’t just fix the FPS numbers.

The "about 15 seconds" reported by users only means intermittent, not regular periods. Users observed underspeed associated with flickering,
This is a key reproducibility condition, but it has not been proven that "dropped frames will inevitably cause brightness flickering". It is necessary to distinguish:

- Motion pause/catch-up: Discontinuity in picture time position or output rhythm.
- Texture, brightness alternation: history recovery, original frame/generated frame color or image content inconsistency.
- Full screen tone changes: HDR output status/swap chain rebuild or system display path changes.

There are no new performance runs in this round, and the user's actual flickering has not been reproduced. We cannot claim to have found the single root cause;
The probability of success cannot be guaranteed. The official version, existing test packages, and local unsubmitted candidates are recorded separately.

## 2. What can the new log prove?

User log:`C:/Users/123/Desktop/ I was running in 4k that day and it felt very clear, but suddenly the screen got stuck. Then I restarted the software and opened it again and found that the screen was very blurry.log`. 
RTX 5070 Ti; capture device VID 07ca/PID 2553, specific model not verified.

**All 8 processed pictures are opened `sr=0 nr=0 fg=0 nvof=0`. The stutter in this log cannot be attributed to executing NR or frame generation. **

| Location/Time (log UTC) | fact | It cannot be inferred from this |
| --- | --- | --- |
| Line 370, 13:13:43 | Input P010 3840×2160/30; processing/output dimensions remain 4K | NR=1080 in the resolution plan does not mean that NR or dark thumbnails are turned on |
| Line 484, 13:13:56 | Source 311: PTS jump 1187.52ms, callback arrival interval 1184.06ms | Unable to differentiate between driver outage, previous callback blocking, thread imbalance, or application lock contention |
| Line 497, 13:13:58 | Source 330: PTS jump 1314.37ms, callback arrival interval 1314.98ms | It's not just the display thread that's missing FPS; it's not a documented capture card hardware failure either |
| Line 496/509 | Recovery frame Present CPU about 0.40/0.43ms | Restoring the frame rate does not mean that there is no application blocking during the interruption. |
| 13:14:14 | Orderly shutdown presenter/graph/device; restart at 14:08 | The ~53 minute blank is not a proven deadlock or automatic restart |

The 8 actual inputs in order are: NV12 1440p120, P010 1440p60, P010 4K30,
NV12 1440p120, NV12 4K60, NV12 720p60, NV12 1080p120, NV12 1920×1200/60. 
Logs have UI options to submit, and these mode changes cannot be called silent software downgrades.
There are no new application launch records before and after 4K30; the provided files cannot restore the complete "restart after crash" process as described by users.
There are still normal operation statistics at the end of the file, and there is no corresponding termination crash stack.

Other exclusions: native input ConnectDirect, no system decode/color converter; P010 is uncompressed input,
It cannot be called "P010 decoding too slow". This device does not have an embedded audio pin, audio recovery is disabled and cannot be reconnected with repeated audio
Explain this log. The 10 allocator buffers given by the driver are not equal to the measured backlog of 10 frames.
The breakpoint log has a sampling frequency limit, and the callback time is not recorded in full. The absence of subsequent warnings cannot be used to prove that the break will no longer occur.

### Differences from 5090 feedback

Previous 5090 logs were 4K P010/60, native NR, DLSS 2X. Mass optical flow post-processing is close to the source period,
There is mailbox loss of source frames and history reset; 1000 budget judgments are about 999 acceptance/1 rejection,
690 valid generated/0 invalid, 689 generated rendering/1 expired. Not mass admission rejection.
Switch rebuild takes about 1.618 seconds and about 95 frames are lost in a single column, which cannot be blended into the steady-state average.

`edfd886` Accepted P010/P016 redundant CPU uploads eliminated, bringing the local median P010 value to approx.
2.4ms dropped to 0.93–0.98ms, 18 GPU output fingerprints consistent. This is an independent optimization,
It does not prove that the above-mentioned outage, 5090 link or flickering has been repaired.

## 3. Full link source code review

The following locations are based on the current workspace; "code gap" does not equal "user issue root cause confirmed."

| link | Evidence/current situation | in conclusion |
| --- | --- | --- |
| capture mode identity | `CapturePanel.cpp:114` Restored by stable formatKey;`CaptureCardSource.cpp:484` URI only takes numeric format index;`AppShell.cpp:330,659` Save/reopen the URI as is | The most recently opened and first opened format identity contracts are incomplete; enumeration order changes risk opening another mode |
| Actual negotiation and verification | `CaptureCardSource.cpp:565` Re-GetStreamCaps(index), SetFormat/GetFormat; no complete comparison with the original stable format key selected by the UI;`:1165` Reframe size/color, but not default mode FPS | Completion requests should be checked against the actual schema; the UI's existing stable key store must not be re-invented |
| callback/lock/I/O | `NativeCaptureSink.cpp:136` Receive holds the sink lock and calls the callback;`CaptureCardSource.cpp:386` The callback holds the source lock copy and may write warnings;`Log.cpp:95` Unified lock format diagnosis/write file/flush | The risk of synchronization blocking is established, and the actual attribution of the 1-second outage is unknown; the log flush is triggered by 250ms/64KiB/warning, and the 15-second timer cannot be fabricated. |
| Original capture frame ownership | Mailbox exchange and replication are within the same lock; sink checks dynamic media type and sample size | No evidence of recurrence of the previous "double frame coverage" has been found, and rewriting the capture architecture is not a solution. |
| File/compressed input | EAGAIN retransmission, B-frame PTS/metadata alignment, key frame recovery have been fixed and partially accepted | No repeated repairs; compression interruption and real card queue still need to be verified under relevant working conditions, and native card problems cannot be attributed to compression decoding. |
| Reading sources and presentation | `EngineController.cpp:947` Real card tryRead does not block; the same owner still handles submission, rendering and management calls | There is no ready conclusion that "capture blocks read every time"; the exact wait boundary needs to be located |
| History/Reset | `EnhanceGraph.cpp:1305,1361` PTS/scenario analysis can be reset;`:1928` DLSS skip post-seeding; difference between CPU raw frame and GPU imported luminance analysis overlay | Check the breakpoint determination and recovery content of different entries of the same content; cannot close all resets to cover up |
| DLSS recovery | There is a 2X seeding once when there is no history, and the user multiplier will be restored later; v1.4.0 has done a whole group reset; there are SDR resources that have passed the test | Accepted single seeding optimization cannot be rolled back and retried; the real image/color consistency after underspeed recovery has not yet been accepted |
| XeSS History | `VideoPresenter.cpp:171` epoch, revision, motionPreviousSource have been compared; the current image history is retained during reset and is not closed frame by frame. | It cannot be claimed that there is no frame identity check; it is necessary to verify that the actual consumption of tags, textures, and providers is consistent with the submitted identity |
| Present resources | Output lease/fence and double batch upper limit exist, SDR early original frame/generated frame resource regression passed | Complete HDR/guidance/descriptor/provider The end of consumption still needs to be verified according to the actual cross-queue contract; the queue structure will not be changed until no errors are found. |
| HDR status | old `queryHdrDisplay` Treat query failure as false, owner periodic query may trigger SDR reconstruction | Confirmed that there is a state differentiation gap; the workspace tri-state candidate has not yet run acceptance and cannot account for all SDR flickers |
| clarity | `EnhanceGraph.cpp:1569` capture usually does not enable chroma reconstruction;`YuvToLinearRgb.hlsl:73` nearest neighbor takes chroma;`EngineController.cpp:292` High quality display sampling is only remote on;`PresentBlit.hlsl:77` remaining bilinear | It may explain the difference in the look and feel of color fringing/non-integer scaling, but it does not prove that the entire picture suddenly becomes blurry; it cannot be processed by global sharpening or changing the color formula. |
| Interface/audio management | HDR query, setting transaction, screenshot synchronization, audio status/recovery may all occupy the owner; there is also a UI to read the log status | Align with the stutter time and then remove the blocking at a fixed point; do not blindly remove the owner or redo the UI |

## 4. Repair sequence and specific delivery

### A. First supplement the capture identity contract and independently solve the risk of restarting the wrong mode.

Have the capture open request carry the stable device path and selected format key, and reparse the match when opening,
Recently opened to reuse the same contract. Old numeric URIs are compatible with parsing, but you cannot pretend successful validation based on non-existent keys;
Return the selector for confirmation when it cannot be restored reliably. GetFormat/final connection type checks size, format,
Default or customized frame period, as well as user color overlay, no resolution reduction or format change without authorization.
Reconnection follows the existing stable key logic and supplements the default FPS check; legal driver frame period rounding requires tolerance and floating point equality cannot be required.

Acceptance: enumeration rearrangement, schema deletion, driver rejection/rewrite request, old URI, recently opened, disconnection and reconnection;
Clearly distinguish between user reselection and program recovery. Modify the boundary to capture request/parser/store/open without changing NGX.
This gap can be repaired directly, but it is still not allowed to be advertised as a confirmed fix for users to become confused.

### B. Find the location where the supply was cut off for the first time, and then repair the stutter amplification chain.

Reuse existing frame-flow, reset, callback, CPU stall and fence information, and correlate them according to exceptions:
capture callback entry/exit -> mailbox -> read source -> graph submission/completion -> render entry/exit.
The video input corresponds to demux/decode -> decoded frame -> subsequent public chain. You cannot just run the file and declare that the real card has passed.

Only fill in the missing key boundaries: if necessary, use a fixed-capacity memory ring to save the fragments before and after the exception, and export them once.
No frame-by-frame string/disk logging. Long CPU calls use short ETW wait stacks to distinguish preempted, mutex locks, driver calls,
Disk writes and GPU waits; the existing NR Evaluate 30ms around frame 605 is a CPU wall clock observation, not a proof of NR GPU time consumption.

Make corresponding modifications based on the evidence:

- If the callback is held by the application lock/I/O, remove the log/management operation within the lock; use bounded log writing if necessary,
  Live callbacks do not wait for disk. First use a controlled slow writer to verify the isolation, and then measure the actual benefits.
  The historical evidence of "the frame-by-frame log is still stuck after turning off the frame-by-frame log" is retained, and this item will not be repeated as a general FPS optimization.
- If the owner is held by a non-present management call, just change the confirmed call to a bounded state query/cache handover,
  No moving the entire GPU/Present owner, no video queuing added.
- If the CPU is running but the GPU dependency is not completed, locate the specific dependency/job, do not delete the fence, and determine idle status without using the occupancy rate.
- If the application is not blocked and the driver is indeed stopped, the real breakpoint is retained and the extra pause after recovery is repaired;
  Don't fake missing input, don't use it to infer that other machines are hardware problems.

Acceptance: Reduce attributed pauses under the same input/effect, source coverage and frame age do not regress; when supply is intentionally discontinued
Recovery time and image status are correct. You cannot only compare the fast frames after abnormal recovery, but must include the entire frame break.

### C. Check the under-speed recovery screen of both backends together, first 2X

Reproduce normally -> short-term processing delay/input breakpoint -> recovery, control each boundary separately to avoid changing multiple factors at the same time.
Use determined motion trajectories and materials containing static gray blocks/color blocks to distinguish picture motion and brightness pulses.
Compare the output of the same real source frames during continuous operation and recovery from interruption. Pixel scraping is for standalone diagnostic runs only.

DLSS checks source pairs, subframe time positions, valid status, first complete group after seeding, and original/generated frames
Whether to use the same color contract going into the final SDR/HDR output. XeSS checks source identity,
motionPreviousSource, XeLL cycle, and reset correspond to the texture actually consumed by the provider.
Resources must not be reused before consumption is completed; the outer Present return cannot be regarded as completion of each frame in the group.
NR/SR is also checked together: whether the pre- and post-reset residuals, guard synthesis and HDR base are consistent with the current source pair.

Only modify the identity, resource retirement or recovery state errors hit by the test; retain the real breakpoint reset,
Do not confuse "generation failed", "no display" and "algorithm history invalid" into the same status.
No undoing of verified single seedings, no introduction of default anti-flare filters to cover up errors, no sharpening to reduce so-called jelly.
There is currently no evidence to support a direct complete rewrite of the algorithm module.

There is no way to create missing true motion when active out of gear; the goal is to get it back right without extra flickering/re-seeding.
If the content is correct but the rendering is still bursty, then address the exact deadline/ready frame misordering issue.
Do not change admission when there is no evidence of erroneous rejection; 5090 The current record specifically does not support relaxing restrictions.

### D. Accept HDR Query Failure Candidates Individually

Already existed before the start of this round `HdrDisplayState`/optional query has no modifications committed. Distinguish HDR, SDR, query failed:
Failure with the display target query should not be disguised as the user turning off HDR; new sessions/display target changes must re-establish the state,
The old monitor state cannot be carried over indefinitely. Testing failure injection, explicitly turning off HDR, switching display targets and ending on restart.
Existing candidates are only built but not run, and are not considered completed; no further code changes will be made in this round.
If the under-speed SDR also flashes, C must be continued and the case cannot be closed with D.

### E. capture independent acceptance of clarity

First confirm the actual input mode and the 1:1 pixel of the full off effect, and check the step size, plane, cropping, range/matrix/transfer.
Then use the same mode and the same window visual size to compare PotPlayer; if the two programs cannot open the card at the same time, use repeatable signal sequence capture.
HDMI direct connection or different sharpening/scaling files cannot be used as lossless comparisons.

If the loss occurs in chroma reconstruction or final scaling, the multiplexing project has correct sampling implementation and is accessed according to chroma position/scaling ratio.
Lines, colored edges, text, HDR values, and GPU cost measured step-by-step. No overall sharpness, no fake 4:4:4 details.
If the original 4K sample is blurry and the software is 1:1 correct, the input differences are recorded and no "software sharpness fix" can be added.

## 5. Identify old experiments that are no longer scheduled

Controlled [Experiment Index](../reports/FG_EXPERIMENT_INDEX_2026-09-21.md), 
[Non-NR fallback](../reports/FG_NON_NR_EXPERIMENTS_2026-09-20.md), 
[Restore and repair counter-evidence](../reports/DLSS_RECOVERY_REPAIR_2026-09-20.md), 
[Repair General Ledger](../reports/POST_1_4_3_REPAIR_LEDGER_2026-09-21.md). The following are not included in the construction items of this plan:

- Global cancellation of admission/infinite admission of late FG (204.10 -> 184.76 commits/s, more lost sources/expirations).
- Same-group GPU cost estimator, cancel rendering screen clearing, optical flow history copy, native optical flow size direct transmission, and increase queue priority.
- XeSS is reduced to a set of pending (~52.25 -> 49.48 source frames/s, plus startup issues).
- NVOF/SR overlay, simple split CPU/presenter/owner, output-by-output release, and renamed FG/Enhance parallel overlay.
- Expand the queue, fix 20/35/50ms waiting, automatically reduce magnification/image quality, and stop generation when dragging.
- Feedback the Present cycle including provider wait to XeSS; capture sets a fixed 2-second timeout.
- Cancel all discontinuity/reset, or repair and re-implement the existing sticky driver flag.

**Existing candidates are not new directions:** `VEYRA_TEST_XESS_SOURCE_TIMING` It is turned off by default and has throughput benefits.
Full cadence/image not accepted; candidate acceptance is only done after C's input identity and resource contract are passed, not repackaged as a new optimization.
The SDK allows frameRenderTime=0, and the current default value cannot be directly judged as a violation.

## 6. Acceptance and limited suspension conditions

First verify that the effect is all off, then DLSS 2X / XeSS 2X; add NR+FG, SR+NR+FG, HDR combinations,
Effect order, native/internal/output sizes and optical flow levels are fixed. Later covering DLSS 3/4/6X, XeSS 3/4X,
Source 30/60fps and file 24fps; XeSS does not have 6X. File, native capture, and compressed capture are marked for coverage respectively.
1.4.0 The current comparison construction has not been successful, and it cannot be claimed that a runnable version comparison has been done; in the future, a fixed baseline that can be run will be used.
Version differences are narrowed down to the contract in question, without replacing the entire older version with the current fix.

Do a minimum of 30 seconds of staggered comparison first; then 120 seconds if there is a profit, and no more than 300 seconds in a single time.
Compare full-segment source coverage, effective generation, interval P95/P99/maximum value, long gap/burst ratio, same start and end point frame age,
Pixel/motion correctness, CPU/GPU critical path. The expenses for monitoring in the same period are listed separately; P95 at different stages cannot be added up.
GPU utilization and power are assistive only. Application/SDK submission does not equal system display, nor does it equal screen-to-eye delay.

The full speed operating condition will be used [Operating plan acceptance criteria]](FG_RUNTIME_REPAIR_PLAN_2026-09-21.md#7-Acceptance Criteria), 
The intra-group rhythm is calculated only when the output events are observable. Underspeed optimization requires at least long interval/P99 improvement over baseline fluctuations,
Source coverage, efficient generation, image quality and frame age are not degraded; standards cannot be met by dropping more original frames, queuing an extra frame, or duplicating images.
Correctness fixes and performance gains are separate and cannot be passed by unit tests claiming that user flickering is gone.

Each independent checkpoint; a minimum implementation, at most one revision with new evidence, withdrawn if there is no benefit or negative optimization
This change is recorded. Stop when pure runtime/GPU critical path is found to be over budget and has no proven removable blocks
This performance experiment, reports usable boundaries, does not automatically downshift, nor continues infinite attempts at a low GPU percentage.

Related regressions: backend/magnification switching, seek, pause/resume, mirror cutting, resize/cross-screen, middle-click drag, exit,
Input disconnection, HDR, subtitles, screenshots; share processing map changes and export regression. If there is no real card/second screen, it is definitely untested.
Do not replace the native RTX 5070 results with the 30/40/5090 or feedback actual machine results.

## 7. Other known issues and scope

Only abstracts remain in this section; full status, evidence and closing conditions are available in
[Full software known issue ledger](../reports/WHOLE_PRODUCT_ISSUE_LEDGER_2026-09-22.md). 
This summary table should not be used as a substitute for a review of historical XeSS/DLSS issues.

| project | Current status/processing |
| --- | --- |
| DLSS/XeSS high and low magnification under-speed flickering, intermittent stutter | The main line of this plan, the root cause has not been fully confirmed |
| XeSS jelly/power consumption fluctuations | Identity/movement/rhythm verified together; no evidence sharpening is a common cause |
| capture freezes, blurs when reopened, overall clarity | A/B/E; don’t lump three symptoms into one problem |
| GC573 RGB below nominal, GC551 Audio | The historical restoration does not mean that the feedbacker actually solved the card; there is no new evidence of the card in this round, so it is not solved by fabricating it. |
| HDR floating window tone changes, multi-screen/UI fast scrolling | Partial repairs have been retained, and the physical display and look and feel have not been fully accepted; D only covers query failures, but does not cover everything |
| Independent input denoising, NR anti-flicker | Standalone denoising not delivered; NR residual anti-flicker is off by default and not used as an alternative fix for frame generation flickering |
| XeSS/FSR final output custom frame limit, Reflex+FG | The former is not supported; the latter is still not a complete native Reflex link and does not pretend to be completed. |
| Fixed matters such as subtitle layout/settings, export, color presets, etc. | Keep the existing acceptance and return when relevant changes are made; if there is no new evidence, it will not be listed as a repair task again. |
| Dolby Vision, NR overlay, NVIDIA FSR4 | The first two items are suspended according to the user's decision, and FSR4 remains withdrawn. |

This is a combined review of current reports, source code and historical acceptance, not "all bugs in the entire software have been exhausted".

## 8. Current round of delivery status

Only add this plan and update CURRENT_STATUS/WORKLOG and the old plan entry prompt; no new product code modifications,
Compile, run on GPU, package, commit, merge or publish. There are uncommitted HDR candidates and SDR test changes reserved.
Subsequent products are written according to their uses. `E:/项目/Veyra/{tests,logs,tmp,build}/full-chain-20260922/`, this round has not been created yet.

Existing evidence: [5090 Upload optimization and operation records](../reports/RTX5090_CAPTURE_FG_REPAIR_2026-09-21.md), 
[Seven points of review and acceptance](../reports/SEVEN_AUDIT_REPAIR_2026-09-19.md), 
[Version comparison](../releases/RELEASE_143_SCHEDULING_COMPARISON_2026-09-21.md). 
