# Real-time Scheduling and Invalid GPU Work Repair Plans

> The current task has been continued to [Backend switching, real frame rate, link delay and audio/video synchronization solution](CONTINUATION_REPAIR_PLAN_2026-09-10.md). The unfinished S1 timing, FRUC recovery and S3/S4 in this article are still within the scope of the new solution; the latest first step is to fix the visibility of the XeSS control first, and the "next item" in the history below can no longer be used as the only task queue.

Date: 2026-09-10. Status: The DLSS path between the S1 core ledger and S2 has been implemented and is in short testing; the full S3/S4 has not yet been completed. Scope: capture card real-time preview and player real-time rendering; does not change the export integrity check, does not access Depth Anything, and does not adjust the algorithm sequence of SR -> NR -> FG.

2026-09-11 Update: FRUC lightweight CUDA reseed and the actual call rotation input restore pixels 2X/3X/4X by skipping, the product re-enables FRUC before submitting the admission; the "FRUC has been removed" below is the old failure record. The measured relationship between setting deduplication/audio isolation/merging after draining and generating frame A/B has been added. The full single-GPU owner has not yet been implemented; the current evidence is based on the latest segment of the continued fix implementation record.

## 2026-09-10 Implementation decision

The user has explicitly discarded the old loop, controlled hash shutdown and early phase queuing, and is currently executing the repair task directly. Old files are retained as historical data and CONTROL_HASHES is not updated to make passes. For details and actual commands see `SCHEDULER_REPAIR_IMPLEMENTATION_2026-09-10.md`. 

- Completed: independent session/revision/epoch ledger, cancellation callback, effective generation/Present rate, GPU sample epoch filtering, real capture callback sequence, DLSS entire pair of FG pre-submit judgment and post-skip reseed, 2X/3X/4X resources and PTS regression.
- The first version of S2 is judged based on the entire pair, and the last generation timestamp is used to determine whether the pair is still valuable; the MFG intermediate index is not skipped. The prediction uses the graph in the same window starting from the GPU-ready measured P95 plus Present P95, deducting the current time-consuming; possible overlapping GPU sub-stages are not added. There are only expired judgments before 8 valid samples, old predictions will be cleared if there are no valid samples within 500ms, and recovery attempts will not be permanently prohibited.
- After the FRUC trial connection, repeated reconstruction occurred, the effective generation did not increase, and the deadline skip of the product entry has been removed. Keep the original FRUC path; the regression must not be masked by diagnostic API test success.
- Continuation positioning: reset pixel errors are often the old real frame/last pair of interpolated outputs; diagnostic CUDA full context CPU synchronization passed, but multiple pure GPU completion candidates still failed and have all been removed. The next step is to locate CUDA/D3D11 resource mapping and complete visibility. Failure candidates cannot be integrated into the product.
- Native 4K NR + VSR Max + Same Origin Overload Playback for DLSS4X: 150 source frame observation points, old strategy 450 FG Evaluates, 444 expired outputs, 0 generated renders; new strategy 450 skips, 0 expired outputs, 0 generated renders, processing ~27 -> 33 fps. This replay is only proven to be a reduction in ineffective computation, not proof of real-card latency, GPU utilization percentage, or NR inference speedup.
- The entire reset time-consuming breakdown and detailed frame-by-frame fixed loop tracking of S1 have not yet been completed; by default, the existing on-demand frame-by-frame logs are still used, plus the summary of active windows and window closures per second. The command slot high-water is an observation value, not an exact peak value per submission.
- Further coalesce of S3's single-threaded GPU owner state machine with true source frames is not implemented; currently retains mutex serial protection for graph/rendering dual threads and a two-batch cap. The existing Drop strategy retains completed real frames, suppresses only old generated frames, and does not pretend that all old epoch real frames are cancelled.
- S4 does not merge command lists with unknown dependencies, and does not replace FRUC reset that fails pixel verification. The next item is the synchronization, timestamp and recovery pixel issues of FRUC reset; the actual card is still subject to user acceptance.

## Conclusion and objectives

The current implementation already limits the frame backlog, but does not have full deadline-aware frontier scheduling: a portion of the frame generation may not be rendered due to expiration until the GPU is completed. When overloaded, this manifests itself as high GPU utilization, low actual submitted frame rates, and periodic stuttering.

This is not an infinite queue runaway. The capture input is the latest-frame mailbox with capacity 1. The total number of active + queued batches of the real-time rendering worker is at most 2, and the D3D12 command slot ring is fixed at 6. The goal of the fix is not to expand these caps, but to determine whether optional expensive work still has display value before submitting it, and to make each drop point observable.

Depth Anything is not within the scope of this fix. Current product does not have TensorRT, ONNX or DirectML deep inference; NR binding is fixed `nrZeroDepth_`, FG binding static `depthTex_`. So FP16/INT8 deep models are unlikely to be the current source of high occupancy or stutter.

## known facts

| project | current behavior | in accordance with | Influence |
| --- | --- | --- | --- |
| capture input | A frame to be read; the new callback overwrites the old frame and counts as dropped | `CaptureCardSource.cpp` | Will not pile up infinitely, but overload will drop old source frames |
| render batch | The total number of active + queue is up to 2 | `PresentationWorker.h` | Prevent leases/textures from being taken up indefinitely |
| GPU commands | Fixed 6 command slots; wait for the fence before slot reuse | `CommandSlotRing.cpp` | There is hard back pressure and you cannot send unlimited commands to the GPU. |
| Generated frames | Submitted generated frames will skip rendering after deadline | `EngineController.cpp` | There is GPU work that has been computed but has no displayed value |
| native cost | Native 4K NR is about 22.9 ms, the highest-end RTX Video SR is about 6.6 ms | `PHYSICAL_CAPTURE_DIAGNOSIS_2026-09-09.md` | Both already exceed the 16.67 ms source frame budget of 60 fps; scheduling optimizations cannot turn this into a real-time file |

## indestructible constraints

1. capture keeps mailbox size 1; MUST NOT increase second buffering to improve apparent FPS.
2. File playback must not drop source frames, tamper with PTS, or corrupt the audio master clock. capture can eliminate outdated source frames, but must record the source sequence and reset.
3. Only a single graph/GPU owner is allowed to commit and modify resource state. Cannot have the UI, capture callback, and rendering threads called concurrently `EnhanceGraph`. 
4. Source switch, pause/resume, seek, resize, capture drop, scene cut, device lost, and settings revision switches must cancel old epochs atomically; any leases from canceled batches can only be reused after the consumer fence completes.
5. Normal playback, capture, and video export must not increase GPU->CPU pixel readback, per-pass CPU fence wait, or unbounded log/frame queue.
6. Native 4K NR remains a non-default, high-cost option. Real-time archives must continue to clearly identify internal NR sizes, and their meaning cannot be overwritten by scheduling fixes.

## Implementation sequence

### S1: First establish a trusted frame stream ledger

Revise `FrameMetrics`, `EngineController`, diagnostic logs and professional mode telemetry. Each count and time sample must be bound `sessionId`,actual `settingsRevision`, `epoch`, source sequence, batch id and fence value; old revision samples completed asynchronously cannot be mixed into the current window.

Add the following monotonic counts, display and place orders in windows according to revision/epoch:

- `captureReceived`, `mailboxOverwritten`, `sourceAccepted`, `sourceSkippedBeforeGraph`; 
- `realSubmitted`, `fgCandidate`, `fgSkippedBeforeEval`, `fgEvaluated`, `fgReadyValid`; 
- `realPresented`, `generatedPresented`, `generatedExpiredAfterEval`, `cancelledBeforePresent`; 
- `commandSlotsInFlight`, `commandSlotHighWater`, `slotReuseWaitCount/Ms`; 
- `presentationBatchHighWater`, `gpuReadyWaitMs`, `deadlineWaitMs`, `captureArrivalToPresentReturnMs`; 
- The total number of resets and the number of times for each reason, evacuation time, and FRUC worker reconstruction time.

The log is changed to one aggregated record per second, with frame-by-frame details only written to a fixed-capacity ring buffer with the explicit diagnostics switch. Errors, HRESULTs, SEH, NGX/NVOF return values, configuration transactions, and reset are still logged immediately. Pro mode shows "Effective Generate fps" and "Present Submit fps" and doesn't call either true scan rate or HDMI to screen latency.

Acceptance: After quickly switching NR size, SR backend, FG magnification, pause and resume, old samples will not contaminate the new revision; when the generation deadline is intentionally expired,`fgEvaluated`, `generatedExpiredAfterEval` and `generatedPresented` relationships can be restored from a single log window.

### S2: Eliminate optional work that shows no value before submission

Enabled for live capture only, file playback maintains full frame semantics.

1. After receiving a B frame, calculate the real/generated frame deadline based on the frame's arrival host timestamp, source duration, current epoch, and applied configuration. The capture card internal buffer must not be treated as a future frame.
2. A conservative forecast using recent GPU P95s from the same revision plus measured CPU submit/present P95s. When there are no samples in the window or the configuration has just been switched, it is marked as warm-up and no false optimistic estimates are made.
3. If the generated frame has expired before starting FG Evaluate, or the predicted completion time has passed its deadline, the DLSSG/FRUC Evaluate of the frame will not be submitted; record `fgSkippedBeforeEval`, still allowing the current real B-frame to be presented at the latest available opportunity.
4. If the B-frame itself is outdated, go back to the latest mailbox sample and do not perform SR/NR/FG on old source frames that have lost their preview value. The skip must set Drop/Discontinuity and trigger the same epoch reset, and cannot connect the old motion/depth/history to the new frame.
5. Commands already submitted to the GPU cannot be undone. If its generated output expires, it will continue to be recycled according to the current lease/fence, but it must be included in the `generatedExpiredAfterEval`, cannot be merged into a "valid build".

The first version only reduces the optional FG work during overload, does not automatically turn off the user's manually selected NR/SR, and does not change the actual quality level used. If NR/SR itself continuously exceeds the input budget, the UI directly displays "The current combination cannot be processed in real time", and the user switches to real-time mode or lower quality.

Acceptance: On deliberately over-budget 1080p60 input,`generatedExpiredAfterEval` dropped significantly,`fgSkippedBeforeEval` Correspondingly, texture lease, epoch, PTS and reset contracts remain passed. Real frames must not be erroneously repeated or rendered across epochs by "frame generation optimizations".

### S3: Organize real-time paths into explicit state machines

Organize the current implicit loop of "process entire batch -> wait for GPU to complete -> render by PTS" into a pushable state machine under a single GPU owner:

```text
capture callback -> mailbox(1) -> admission/coalesce -> graph submit
                                          |                 |
                                          |             fence poll
                                          v                 v
                                     reset boundary <- ready batch -> deadline/present
```

- `admission` Only consume the latest source frames, and decide whether to submit based on the available slot, lease and deadline.
- `graph submit` Allows progress within a safe two-batch resource window and cannot block source reads waiting for some future generated PTS.
- `fence poll` Remain non-blocking; poll to wait for an existing `DeadlineWait` Processed uniformly, busy spin cannot be reintroduced or a new timer must be created for each batch.
- `present` Priority is given to valid frames that are due to expire; frames generated in old epochs, canceled or expired only release leases and do not make up for underframes.
- The resource limit maintains the current two sets of real parity slots, up to six generated slots, and 6 command slots. Any new queue must have capacity, high-water, drop reason, and consumer fence lifetime.

Not in this step `PresentationWorker` The upper limit of is simply raised from 2. That would increase surface throughput while changing stutter to longer capture latency.

Acceptance: Simulate 15/30/60 fps input, 2X/3X/4X, pause, source switch and capture drop, check source sequence increment, PTS is legal, no cross-epoch display, no `frame-pool still leased`, the queue peak value never exceeds the design value.

### S4: Reduce proven commit path waste

Decision will be made after S1 data is completed, without pre-assuming returns.

- Compare the number of command-lists in each frame,`slotReuseWaitMs`, graph submit CPU time and GPU queue interval. If multiple adjacent small commits cause slot wait, merge the copy/compute/FG records that can be merged in the same dependency chain; do not force merge across NGX/NVOF actual requirements.
- Compare default logs to detailed trace logs. If the batch log reduces the submission P95 or source overwrite, keep the batch mode; if the benefits cannot be reproduced, it will not be used as a performance conclusion.
- Check settings/resize/rebuild in `drainQueue()` Only occurs at the boundaries of the real resource life cycle and never moves into the steady-state per-frame path.
- The lightweight reset of FRUC workers remains an independent experiment. The continuous pixel/PTS comparison after lens cutting, dropped frames, and PTS rollback must be used to prove that it is consistent with the fresh worker before replacement and reconstruction are allowed; otherwise, the correct but expensive fresh worker will be maintained.

Acceptance: Do a separate source A/B for each change, and record commands, input hashes, configurations, GPU timestamps, CPU waits, dropped frames and output contracts. Scheduling benefits must not be written as "NR speedup" when the GPU stage itself is not shortened.

## test matrix

Each complete call takes no more than 300 seconds; most individual calls take 10--60 seconds. Offline/playback first, and then the user conducts actual card acceptance.

| scene | target evidence |
| --- | --- |
| 1080p60 playback, NR realtime, VSR low, FG off/2X/4X | Baseline throughput, time of each stage, slot wait, actual submission and generation efficiency |
| Same source 1080p60, native 4K NR + VSR high | clear when overloaded `skip-before-eval` and `expired-after-eval`;Does not require 60fps |
| 15/30 fps content encapsulated in 60 fps capture transfer | Cadence identification, separation of input rate and effective processing rate, no repeated historical contamination |
| seek/pause/resize/source switch/capture drop | epoch/reset, lease, PTS and cancellation security |
| DLSSG 2X/3X/4X and FRUC 2X/3X/4X | The validity, deadline, duplication flag and resource upper limit of multiple subframes are verified separately. |
| User real capture card | callback FPS, mailbox overwrite, efficient processing/generating/committing FPS, frame age; true scan rate and end-to-end photon latency still need external measurement |

The passing criterion is not "GPU usage reduced to a certain percentage". It must be met at the same time: the unbounded queue is zero, there is no cross-epoch/error PTS/early texture coverage, no large number of FGs that are destined to expire are no longer executed when overloaded, there is no rollback of the effective rendering rhythm with the same configuration, and the real-time file and native 4K file labels are still honest.

## Risks and Fallbacks

- Predictions that underestimate the cost will result in frames being generated late; predictions that overestimate will result in fewer frames being generated. The first version was conservatively skipped and the reason was made public. After that, it can only be calibrated with the same configuration log.
- Discarding the real B frame prematurely will damage the capture coherence, so S2 first skips only the FG; the real frame coalesce requires separate gate and user real card observation.
- Thread boundary/lease changes may introduce resize, switching or device-lost crashes. Each stage keeps the old path switchable and passes the existing reset/resize short test first.
- Scheduling fixes do not offset the physical GPU overhead of native 4K NR. If the critical path consistently exceeds budget, the correct result is to prompt a quality choice, not to fake lower latency.

## Delivery order

1. S1 metrics with fixed capacity diagnostic buffer.
2. S2 only skips the pre-evaluate deadline of capture FG.
3. S3 real-time state machine and lifecycle regression.
4. S4 Commits, logs, or FRUC changes confirmed by origin A/B.
5. After the user accepts the actual card, it will be decided whether the default policy needs to be adjusted.

Update after each step is completed `docs/WORKLOG.md`, log actual build/test commands, log paths, failure evidence, and unresolved risks. Any GPU/real card outstanding items must be explicitly marked as unexecuted.
