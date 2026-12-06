# DLSS / XeSS frame generation execution and presentation reconstruction solution

> 2026-09-22: The execution sequence is determined by [full link regression scheme](FULL_CHAIN_REGRESSION_REPAIR_PLAN_2026-09-22.md)
> replace. The current user requires troubleshooting first and only writing the solution. The resource contract and acceptance criteria in this article are for reuse.
> It is not used as a direct rewrite/split thread/parallel overlap start command; failed experiments will continue to be excluded.

Date: 2026-09-21. Status: Research proposal, not yet implemented or proven refactoring benefits.
Source code baseline:`b69d22c`, `codex/fg-stability-20260921`, 
workspace `E:/项目/Veyra/worktrees/playback-nr-20260920`. 
This round only reviewed the source code, SDK contract and existing test evidence; no new performance tests were run or product code was changed.

## 1. Conclusion and commitment boundaries

It is recommended to replace the execution, resource handover and presentation coordination layer of frame generation, retaining the existing NGX/XeSS algorithm calls and
30/40 series compatible implementation. Deliver verifiable 2X first, then cover DLSS 3X/4X/6X and XeSS 3X/4X.
Veyra's XeSS is up to 4X, and there is no XeSS 6X to be repaired in this plan.

There is currently no honest promise of "90% solution for all graphics cards, all loads". Existing evidence includes both software coupling,
Budget rejection and recovery overhead, as well as situations where the current serial execution exceeds the source frame period. The deliverable goal of the rewrite is
Eliminate additional losses caused by software and prove effective output and rhythm improvement at the same quality and magnification.
Passing on RTX 5070 does not mean passing on RTX 30/40, nor does it guarantee that 3060 can run at full 4K NR + 6X.

No new fixed buffer delay, no automatic magnification reduction, no reduction of NR/SR quality or internal size, no increase in hiding
The source frame is discarded. Repeated frames, SDK call counts, or submitted FPS are not considered valid motion frames or the actual screen refresh rate.
Already real-time expiration processing continues to count accurately; continuous audio, media double speed and export integrity are maintained.

This plan converges and replaces the P1/P2 scheduling construction details of the old closing plan. Other functional statuses such as P3-P6 are still visible.
[Original closing plan](FG_STABILITY_COMPLETION_PLAN_2026-09-21.md), they are not extended or modified this round.

### Historical plan deduplication

There have been actual A/B results in the following directions, no repeatable returns have been achieved or negative returns have occurred, and the plan has been removed from
Deletions to be implemented: GPU cost estimator in the same group, removal of Present screen clearing, optical flow history copy,
The native optical flow size is directly handed over to DLSSG, the graphics queue priority is improved, and XeSS only retains a set of pending
Source frame, NVOF overlap with Video SR, global cancellation of DLSS admission, fixed waiting, blind
Add queues, unconditionally accept late arrivals, and simply split CPU/presenter threads or owners. complete data
Remain in [experiment index](../reports/FG_EXPERIMENT_INDEX_2026-09-21.md) and corresponding to the original experimental records;
You must not rename these directions and try again later.

"XeSS True Source Time Hint" is one of the only remaining performance candidates: throughput gains have been made, but still needs to be completed
Frame-by-frame cadence, resource lifecycle and image correspondence acceptance, it cannot be written off as a completed fix. Currently not really
The boundaries solved are guidance, HDR reference images, descriptors, allocators, state readback and backbuffer
full resource lease, provider retirement after XeSS matches Present, and historical validity, committed
Separation of status and display opportunities. These are verified for correctness first, and then performance is discussed.

## 2. Proven facts and unproven inferences

The code location is based on the baseline submission.

| fact | Source code / existing evidence | Constraints on the plan |
| --- | --- | --- |
| Presentation callback shares CPU owner with read source and enhanced submission | `LiveGpuScheduler.h:9`; `EngineController.cpp:1146,1275,1349` | Independent GPU queue cannot eliminate CPU Present blocking |
| DLSS has been submitted subframe by subframe, with independent ready fence, status readback and PTS | `EnhanceGraph.cpp:1953-2039` | The new frame-by-frame fence cannot be regarded as an optimization; publishing and consumption boundaries need to be dealt with |
| Currently, the CPU submission of the entire graph.process is completed first, and then the results are added to the rendering task. | `EngineController.cpp:1146-1275` | As a record of the current situation; simple incremental release/removal of owner has no benefits and is not included in performance improvements. |
| DLSS budget can be Skip or Seed after rejection; Skip interrupts FG history | `EngineController.cpp:1102-1131`; `EnhanceGraph.cpp:1928-1945` | One less set may be accompanied by subsequent recovery costs; continuous history cannot be faked |
| XeSS Present internal wait prevents the same owner from continuing to submit | `VideoPresenter.cpp`, `XessPresenter.cpp`, `XessPacing.cpp` | Need to distinguish between work that can be submitted in advance and real GPU dependencies |
| There is an unfinished fence at the XeSS first subframe scheduling entry | 351/351 entries are retained, the average time in the front section is 8.465ms, and the average time in the back section is about 3.815ms | The previous section is not pure sleep or pure GPU operation, and the safe wait cannot be deleted. |
| XeSS source time hints have partial benefits | The heavy load source submission under the same conditions is about 40.03 -> 52.23/s, and the continuous test is 52.09/s. | Candidates still have about a quarter of SDK output intervals less than 1ms and are not accepted |
| DLSS current serial path has actual throughput pressure | Native NR 6X complete group average is about 18.07ms; real super resolution + NR + 6X is about 22.92ms | The 16.667ms cycle of 60fps requires shortening the critical path; changing the deadline cannot make up for it |

DLSS heavy load has `baseline/sr-nr-dlss6/result.json` The graphSubmit P95 is
1.663ms, slotWaitMs is 0. GPU time gaps between FG calls in earlier native input audits
The total average is only about 0.083ms. Therefore, the main penalty of DLSS cannot be attributed to CPU command slot waits,
Nor can we promise to recover a few milliseconds by moving threads or merging several commits.

18.07/22.92ms is the measurement range of the current implementation, not a purely computational lower limit that cannot be optimized. If fully maintained
Serial, to enter 16.667ms, the entire group time needs to be reduced by approximately 7.8% / 27.3% respectively, not counting the uncovered overhead.
There is currently no evidence to support recovering this time through overlap; average GPU usage and power consumption cannot alone answer the critical path question.

In the old sample of file heavy load, DLSS 4X/6X has about 132.85/135.93 submissions per second, respectively.
295/361 Set of real-only outputs related to budget rejection and seeding, generated with an expiration count of 0.
This supports tracing decisions and continuity before frame generation, but does not support discarding after generation as the only reason.
Related counts are inclusive and cannot be added. The sample range is shown in the original results, not the new running scores of this round.

The most important counter-evidence: canceling admission has previously made a set of capture tests about 204.10 -> 184.76 times
Submissions per second, the source acceptance rate decreases, and post-generation expiration increases; the file test also has about 59fps, and 1620 expired files.
This time, unconditional generation, cancellation deadlines, or queue expansion are no longer considered new solutions.

## 3. Boundaries to be rewritten

reserve `FrameSource -> EnhanceGraph -> FrameSink` Three-entry shared architecture, NR/SR/optical flow algorithm,
Color contracts, post-title compositing and export processing. The following are suggested responsibilities and do not require the machine to create all files accordingly.

| Responsibilities | Minimum scope of change | must be retained |
| --- | --- | --- |
| Frame input and resource lease | Existing FrameBatch/FrameLease, EnhanceGraph output bounds | epoch, revision, real PTS, source serial number and resource identity |
| Real-time execution coordination | Retain the existing owner; only repair resource retirement and status handover with evidence | File audio clock, capture capacity 1 mailbox, currently up to 2 source batches in transit; do not use thread splitting/owner splitting as a performance solution |
| DLSS execution adaptation | EnhanceGraph's FG calling segment, FgRecoveryBudget and publishing interface | Direct NGX, 2X-6X, per-output validity and existing compatibility patches |
| XeSS rendering adaptation | VideoPresenter, XessPresenter, XessPacing | Proxy exchange chain, native dependency waiting, 2X-4X and provider resource contract |
| life cycle control | Transaction handover of open/seek/pause/resize/switch/close | UI owner, atomic history reset, released after GPU consumption is completed |

### 3.1 Immutable input and two-way resource handover

Each accepted input clearly carries session/epoch/revision, A/B source identity and PTS, settings snapshot,
Color space, size/subrect, motion previous frame identity, reset reason, all resource leases and ready fence.
The rendering thread must not read back the modifying graph global state or the current UI settings to interpret old frames.

Must cover color, motion, depth, HDR base/reference image, mapped texture, descriptor, allocator,
Status readback area and backbuffer. Prioritize reuse of existing double buffers; single variable guidance if not met
Lifecycle, use resource slots subject to the same in-transit upper limit, and add copy/video memory costs in separate columns.
You can't just put a colored texture into a shared_ptr and think it's async correct.

The following cross-queue dependencies must be formed:

```text
Enhanced queue: write B -> Signal ready(B)
Consumption queue: Wait ready(B) -> Read B / Generate / Present -> Signal consumed(B)
Resource reuse: Wait consumed(B) -> cover the same slot next time
```

XeSS's consumed must cover and match the provider work submitted in Present and cannot be used
blit fence before Present. According to the Intel UNTIL_NEXT_PRESENT contract and Magpie implementation,
The queue used Signal should be initialized to the SDK after the matching Present returns, and then the production queue Wait
Later reuse. The CPU return itself is not a GPU completion; it must not drain internal SDK queues or jump fences on a frame-by-frame basis.
The current implementation of same-thread/same-queue has not therefore been shown to suffer from premature reuse bugs.

The complete cross-queue resource status, NGX parameter block and Feature owner must also be clear.
A/B calls of FG Features in the same time domain remain ordered; multi-threads are prohibited from Evaluating the same instance at the same time.
The number of command slots and the number of frames in transit are managed separately, and resource retirement issues cannot be covered up by increasing real picture queuing.

### 3.2 Excluded scheduling optimizations

Simple CPU commit/render split threading, owner splitting, output-by-output release, and `FG(B)` with next batch
`Enhance(C)` The parallel overlap of has been verified as no benefit, negative benefit or missing in the experimental path of this project.
Provable critical path shortening. They are deleted from the plan to be implemented, and presenter workers and independent
FG queue or "post first then wait" performance improvements.

This does not remove the resource correctness requirement of 3.1: if there is subsequent explicit early reuse, provider retirement or
For state handover evidence, only the corresponding lease and fence contract are repaired; parallel overlap cannot be reintroduced in the name of resource repair.
The existing data has also ruled out the explanation that "deleting the FG call gap of about 0.083ms will solve 6X".
There is no evidence of new GPU critical paths, and no high-rate stable full-speed write delivery results.

## 4. What should each of the two backends repair?

### DLSS: Reduce real losses first, then fix verifiable misjudgments

Keep the entire group magnification, each subframe position, frameId, reset and NGX parameter contract.
Record the historical status and display status separately as: history missing/valid, submitted/pending, valid but displayed
Opportunities expire, budget rejects, real input breakpoints. A frame that has been submitted as valid but not shown should not be displayed simply because
Discarding resets the algorithm history; actual skip, seek, or input breakpoints do not avoid necessary recovery.
Behaviors already met by existing code are retained and this rule is not automatically counted as a new bug discovered.

The schedule is temporarily judged from the entire group deadline to an explicit source batch work plan: before submitting the next batch of heavy loads
Before clearing the current batch of FG work, the real first/last deadline and resource usage. Accepted FG will not be next
Lots of hard work that can be postponed is unintentionally pushed to the back. In the early stage, the original access judgment is retained and the new execution sequence is verified first.

Then only bill for duplicates, completed work still in the queue, expired estimates, or errors that can be justified by the timeline.
Deadline to modify admission. The rejection log must be matched with the actual completion/waiting data to form doubts; not executed
The entire set has no real GPU cost and cannot be declared a "false rejection" based on estimates alone. Necessary controlled diagnostic generation
It must be bounded, and global cancellation of admission cannot be put back into the product.

The key points for acceptance of the recovery state machine are whether unnecessary repeated seeding occurs after rejection and how long it takes to recover after the load is lifted.
Effective interpolation. Restoration costs must be factored into the plan and each rejection cannot be assumed to be free restoration for the next group.
Failed peer cost estimators are not redone. Even if output decisions improve, the source frame skip rate must not be hidden.

### XeSS: Time sources, tags and resource dependencies aligned together

Complete image/lifecycle acceptance of existing true source time hint candidates first. It has repeated benefits for heavy loads,
But 52 source frames/s and significant bursting aren't enough to be called stable 4X. Continuous A/B separated by real PTS; breakpoints,
When unknown or history does not match, press the SDK contract to reset / adopt the allowed default value, do not hard-fill 16.667ms.
`frameRenderTime=0` It is a value allowed by the SDK. Currently, passing 0 itself is not an API error.

The Intel XeSS 3.0.2 document makes it clear: XeLL must be enabled to enable FG; Sleep must precede all markers of the frame.
Once per frame, XeLL ID must be the same as PresentId. It cannot be done by shutting down XeLL or removing Sleep
Claim optimization. The application's optional frame synchronization shutdown should not be interpreted as canceling the provider's required dependency management.

There is only one interpolated rendering rhythm owner. File real PTS/audio clock continues to determine media progress,
Cannot be replaced by processing frame rate; XeSS controls its own generated frames and does not apply additional per-subframe Sleep.
It is necessary to examine where existing candidates are affected by downstream blocking feedback and not assume that the status quo is repeating rate limits everywhere.

If there is still evidence of "the input is available in time but the SDK deadline is abnormal" after resolving resource/submission blocking, transplant again
Magpie’s source cycle and timestamp strategy. Keep native anchors and fences; prohibit waiting for resources
Subtract them all from the cycle, squeeze multiple outputs together by compression period, or re-anchor the file audio clock.
The trade-off caused by normal VSync / custom frame limits must be single column and not pretend to be a return to uncapped mode.

## 5. Upstream reuse scope

Fixed source: [`SAOG0721/Magpie`](https://github.com/SAOG0721/Magpie), experimental, 
submit `3841698348bfb246623d4acf791984c8b68a577b`, GPLv3. 
Direct reference or port after contract fulfillment `XeSSFGTiming.h`, `XeSSFGPacing.h` corresponding strategies,
`XeSSFGPresenter.cpp` queue handover, and `Renderer.cpp` bounded production/consumption structure.
The specific copied code is recorded in files. `THIRD_PARTY_NOTICES.md`, retaining the original source and modification instructions.

This version of DLSS has a maximum performance of 4X, and the CPU waits for the fence to generate frames step by step. The entire code cannot be replaced as it is.
Veyra 6X. Its D3D11 effects side, capture tempo and Veyra D3D12/media audio clock are also different.
There is no evidence that it is faster. The SDK contract source is native xess-3.0.2
`doc/xess_fg_developer_guide_english.md`(XeLL, resource validity, thread safety) and
`doc/xell_developer_guide_english.md`(Sleep, tag and commit rules).
Do not copy SDK documents, header files or runtime libraries into source code Git, and do not add unverified runtime components.

## 6. Implementation sequence and exit conditions

| Stage | bounded delivery | What to do after passing |
| --- | --- | --- |
| A: Freezing and attribution | Create checkpoints for the actual code; reuse current evidence and fill in necessary CPU/GPU alignment tracking; draw resource dependencies | Locate provable resource/call boundaries, don’t just look at GPU utilization or split threads again |
| B: Resource contracts and retirement | Unchanged image quality/algorithm frame handover; fixed guidance/HDR/descriptor/allocator/backbuffer lease; XeSS legal timing and post-Present retirement | First pass the two backends 2X, close FG and life cycle regression |
| C: Back-end specialization | XeSS source time/marker fixes; DLSS evidence-based execution order/budget recovery fixes, individually | Verify the high magnification of each backend and retain the changes that really improve it |
| D: Evidence review | Perform retests under the same conditions for still existing waiting, admission misjudgments, and resource handovers; do not attempt to parallelize and overlap by default. | Only establish new controlled experiments if new evidence shows that the critical path can be shortened |
| E: Acceptance and submission | Entire pacing, content, latency, and functional regression; untested hardware documented | After each item is accepted, commit/checkpoint independently and then decide on the test package. |

It will be executed with a minimum candidate for each item and no more than one revision with new evidence after failure. Check the direction of known failure first
[Experiment Index](../reports/FG_EXPERIMENT_INDEX_2026-09-21.md). Product codes with no or negative returns are withdrawn,
Keep documentary evidence. Only resource correctness improvements were made in the process and were marked as such, and cannot be promoted as performance fixes.

The current machine PATH contains `wpr.exe` and `nvidia-smi.exe`;xperf, PresentMon, not found
nsys command, no profiler is started this round. Phase A prioritizes GPUs that leverage existing bounded tracking and calibration
timestamp; capture a 10-20 second ETW if necessary. The fact that a tool is executable does not mean that its graphics events are available.
The unattributable tail is written as unknown, and the test is passed without inference.

Develop and test product usage `E:/项目/Veyra/{build,tests,logs,tmp}/fg-runtime-20260921/`. 
Keep existing dependencies, do not overwrite delivered packages, do not change main, do not push or publish.

## 7. Acceptance criteria

The following numbers are suggested acceptance thresholds, not measured improvements or probabilities of success.
Fixed clips per time, effects order, internal/output sizes, window and monitor sizes, runtime, drivers,
Sync/limited frame mode. XeSS currently retains large swap chain sizes and cannot rank different pixel loads with DLSS.

### index

Simultaneously reports on input acceptance, real source coverage, effective interpolation, SDK/application submission, and actual testable system display
Events, full segment P50/P95/P99/max intervals, burst ratio, frame age, expiration, recovery and GPU critical path.
CPU ready observations are upper bounds; cross-CPU/GPU clocks must be calibrated. Do not add up the P95 for each stage.
XeSS SDK-return interval is not equal to scanout; physical display latency is untested without camera/hardware evidence.

The following frame-by-frame rhythm thresholds only apply to observable output-by-frame events, and the same backend must be compared with the same type of events.
If you can only observe a whole group of outer Present returns, you cannot infer that the frames within the group are uniform.
Separate reports for the generation/submission side and the system display side; targets exceeding the monitor refresh rate cannot be used as physical displays
Coverage threshold. When frame-by-frame or display events are missing, mark them as unmeasured respectively and do not use average FPS instead.
All loads require that the P50/P95 frame age measured by the same type of start and end events does not fluctuate beyond the baseline, and cannot be added as a new
The queuing delay is exchanged for passing the rhythm threshold; the performance test must also record the peak memory and the number of resource slots.

Assume the source period is T, the magnification is M, and the target output period is D=T/M. At fixed source rate, VSync off, output
For steady-state segments that are unrestricted and have enough workload, the recommended threshold is:

- The source coverage is at least 99%, and the effective motion output is at least 95% of the target; 2X and high magnification are accepted separately.
- The output interval P99 does not exceed 2D; the catch-up burst less than 0.25D is less than 1%.
- No sustained T-level gaps in 120 seconds attributable to scheduling; screen cuts/explicit resets and input self-stall single columns.
- Gaps confirmed by observation, caused by unnecessary rejection or repeated seeding are zeroed out. Unknown items cannot be excluded before passing.

Under heavy load conditions that fail to reach full speed, partial optimization can be accepted, but "full rate repair" cannot be marked:

- Compare at least two sets of interleaved 30-second short tests, and the improvement exceeds the baseline self-fluctuation; if there is benefit, do another 120 seconds.
- P99 or the number of long gaps should be improved by at least 20%, and the remaining tail indicators should not be degraded; only an increase in average FPS is not accepted.
- Neither the source coverage nor the effective generation coverage will be reduced; the P50/P95 frame age shall not increase beyond the baseline fluctuation.
  In particular, it is not allowed to queue one more frame in exchange for smoothness. Compares the same input clock to the same end event.
- NR/SR settings, guidance, color and sharpness are equivalent; no new duplicate interpolation, staggered frames or jello/smearing.

Independently test known trajectory/cut footage to check frame identity and content; real video to check quick turns, occlusion,
Thin lines, text and shadows. Diagnostic frame capture is separated from performance testing, and pixel readback is not added to the normal product path.
SDK valid flags or unique texture hashes alone do not prove correct motion time positioning.

### Coverage and regression

Test native input first / real 1080p -> 4K, FG single open / NR+FG / SR+NR+FG medium coverage
The minimum combination of changed dependencies, 2X first; then covering XeSS 3X/4X and DLSS 3X/4X/6X, 30/60fps,
and the return of the media clock for 24fps files. The heavy load will be run only after the light load has passed. The maximum time for a single process is 300 seconds.
watchdog is in effect, builds and GPU tests are not parallel.

keep existing `veyra_fg_sustained_tests` and `ui-fg-backends.py` Product link testing;
Added meaningful resource/timing replay, covering random ready/Present delays, upper limit of two batches of resources,
Cancel and reset; it is used to verify retirement and history boundaries, not to re-certify CPU/presenter splits
Or there are benefits from parallel overlap, and you must not use tests that only verify your own new constants.

Must return: backend/magnification switching, seek, pause and resume, lens cutting, resize, DPI/cross-screen, window middle key
Drag, exit, input disconnection, device loss, HDR, subtitles and screenshots; changes to the shared image will be exported and returned.
The control thread first stops new admissions and replaces the generation, and then rebuilds after the provider owner completes safe retirement. Can't be there
Waiting for Present/join while holding the UI lock, nor releasing the resources being read by the GPU in advance after canceling the job.
If there is no second monitor or the capture card is affected, it is clearly untested and does not need to be proved by video instead of the real card.

RTX 5070 is responsible for the complete acceptance of this machine; 30/40 retain existing compatible calls, at least one of each is required to be actually
Machine verification enabled, 2X, high magnification and continuous playback. If the hardware result cannot be obtained, the result will be "pending real card verification".
The architecture cannot be used to disguise the machine as the performance acceptance of 3060/4070.

## 8. Feasibility determination

If the resources and timing are correct and no wait is found that can eliminate the wait, it is recorded as unresolved under the current implementation and runtime.
Throughput bounds; failed overlap experiments are no longer enabled by default. Attribute only if supported by new critical path evidence
GPU computing or runtime internal limitations; failure of limited experiments does not mean that the hardware has no room for optimization.
When maintaining quality, magnification and low latency, it cannot guarantee continuous and uniform full speed, nor can it rely on automatic degradation,
Duplicate frames or new queued camouflage tasks are completed. Stop this performance direction at this time and deliver the accepted independent fix
and clear configuration boundaries, which are subsequently chosen by the user.

The credibility of this plan comes from the fact that every step can be refuted and withdrawn by comparing it with the same conditions, not from the fact that it has not been tested.
The "90%" number. A complete reconstruction must also be proven to be better than the baseline step by step, and the official version cannot be directly replaced because of major changes.

## evidence entrance

- [Current status](../../CURRENT_STATUS.md)
- [Magpie fixed source code review](../reports/MAGPIE_SCHEDULING_SOURCE_AUDIT_2026-09-21.md)
- [Existing XeSS Candidates, Waiting and Fallback Evidence](../reports/FG_STABILITY_PROGRESS_2026-09-21.md)
- [Counter-evidence of DLSS restoration and cancellation of admission](../reports/DLSS_RECOVERY_REPAIR_2026-09-20.md)
- [DLSS cadence and historical test boundaries](../reports/FG_CADENCE_REPAIR_ACCEPTANCE_2026-09-20.md)
- [Non-NR experiments and cohort serial costs](../reports/FG_NON_NR_EXPERIMENTS_2026-09-20.md)
- [Compare with condition 1.4.3](../releases/RELEASE_143_SCHEDULING_COMPARISON_2026-09-21.md)

Main native evidence:`E:/项目/Veyra/tests/fg-utilization-20260921/baseline/`, 
`E:/项目/Veyra/tests/fg-stability-20260921/{whole-off30,whole-on30,whole-on120,fence-on}/`. 
