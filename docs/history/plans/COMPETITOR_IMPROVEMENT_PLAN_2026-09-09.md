# Veyra compares the improved execution plan of similar projects

Date: 2026-09-09. Status: The plan has been sorted out, and the following new improvements have not yet been implemented. Currently, Phase 7 is still in progress and this article is not used to advance the acceptance status.

This time, the user requested to suspend the field tracing of "one card, recovery, and another card" first, and sort out the comparison plan. This document is based on the fixed version of GitHub survey, current source code and existing native testing, and does not represent a new round of actual testing of competing products. The recent natural operation logs only have interface operations and no corresponding stutter is recorded; the specific backend and triggering reasons have not yet been confirmed.

## 1. Recommended route

First make statistics and frame scheduling reliable, then reduce FRUC interoperability costs and file decoding costs, and finally add evidence-based image quality improvements. Preserve the existing SR → NR → FG order, two SR backends, and two FG backends.

The most valuable goal of this round is to reduce waiting, periodic pauses and invalid processing under the same picture settings, and ensure that each valid frame is delivered at the correct time. Not by increasing buffering, showing theoretical multiples, or implicitly lowering NR resolution to make the numbers better.

It is recommended to deliver in three batches:

1. **The first batch of must-dos: configure isolation statistics, lightweight logging, bounded processing and presentation scheduling, and reset event checking. ** Establish a comparable baseline first, and then modify it item by item.
2. **Decided after the second batch of experiments: FRUC CUDA interoperability, file hardware decoding, and duplicate GPU copy reduction. ** Only solutions proven profitable and correct by homologous controls are included.
3. **The third batch is advanced based on image quality evidence: motion confidence, NR/SR motion stability, FG semantics of protected areas. ** The depth model and pre-rendering cache are not added to the default running path yet.

The export integrity check maintains the status quo; the development short test does not enter the user's export process each time. Each test call can last up to 300 seconds, and the total is not subject to the "five-minute round" limit.

## 2. Comparative projects: what to learn from and what to discard

Fixed commits, source links, and initial fact-checking see [GitHub Performance Audit](../reports/GITHUB_PERFORMANCE_AUDIT_2026-09-09.md). The table below is a summary of the materials obtained and is not a third-party performance ranking.

| project | Checked method | What Veyra should absorb | Parts that are not adopted or inferred |
| --- | --- | --- | --- |
| Magpie Experimental | Bounded output, input rhythm control, clock recalibration after stutter; SR/NR/FG separation; same frame to multiple subframe generation | Clarify the three rhythms of input, processing, and presentation; avoid late frame catching up in batches; retain generation validity and fence | Does not copy the implementation; it also has CPU waits and switching stutter. Its frame synchronization documentation cannot be considered proof of native GPU acceleration |
| NVEnc | FRUC uses CUDA device pointers to manage multiple instances by target PTS; RTX VSR binning | FRUC CUDA interoperability test; each instance history is clearly bound to the target moment; multiple interpolation is checked against the real output | Offline encoding throughput is not capture display latency; does not copy the behavior of ignoring repeated backoff flags |
| RTXVideoProcessor | GPU decoding frame pool, GPU color conversion, VSR, GPU encoding, asynchronous packet reading | File-mode hardware decoding and bounded frame pool; reduces CPU pixel round-trips | Its large-capacity queue is not suitable for real-time capture; there is still copy/synchronize in the GPU; without NR+FG, the speed cannot be applied horizontally |
| 2600th/dlss5-video-player | Do NR neural caching first, then playback cache; SR can be turned on independently during playback | In the future, user-initiated file preprocessing can be provided. | Do not put it into capture mode; do not call preprocessed smooth playback real-time NR; do not add a cache management system for the time being. |
| video2dlssnr | SR → Optical Flow → NR → Compositing; video loop exists CPU raw input/output and wait | Verify order, color, and parameter contracts; observe the use of thread overlap | There is currently no clear license, no code reuse; no raw pipe return, no copying of the "full chain zero CPU round trip" promotion |
| DLSS5-Feeder | In-game scene depth, estimated movement, synthetic DLAA contract, resource exchange | Movement trust and resource timing inspection ideas | HDMI does not have native geometry for games; it does not connect to ReShade, does not create "native-equivalent" inputs, and does not require synthesis jitter, which promises to restore true details. |
| Zonnery/dlss5-nr-player | The audited materials mainly include raw pipe, upload/readback and placeholder guidance. | Boundary reference as the simplest way to call | Not as a low-latency architecture goal; fixing head does not equal completing new item-by-item performance verification |

Supplement to correct old documentation: Magpie's DAV2 description on September 3rd belongs to the historical version; Guidance for this round of fixed submissions uses ZeroDepth. This cannot be used to say that depth will never be useful, nor can we continue to use the old provider to describe its current implementation. For details, see [Correction of the previous version of the optimization plan](QUALITY_OPTIMIZATION_PLAN_2026-09-08.md). 

## 3. Current structure and what really needs to be changed

The order of the enhanced graphs is already reasonable, and there is no guesswork in the rearrangement algorithm at this stage:

```text
file/picture/capture
    → Color and timestamp analysis
    → SR: DLSS or RTX Video (can be turned off)
    → NR: Live internal size or native size (can be turned off)
    → FG: DLSS or FRUC (can be turned off)
    → Player subtitles/OSD
    → render or existing export sink
```

NVOF and confidence are supplied according to each consumer's resource and coordinate contract; FRUC uses its own internal optical flow and cannot assume that NR's NVOF results can be directly reused.

current `EngineController` In the same loop, process first, then wait for the entire batch of generated results, wait and render each subframe by PTS, and finally read the next source frame. There is a command slot ring at the bottom, which does not mean that these tasks have fully overlapped. FRUC also requires CPU submission confirmation; a complete reset will stop and create a new worker.

The target structure is "same enhancement graph, bounded resources, multiple source scheduling":

```text
capture callback → latest mailbox(1) ┐
File decoding → bounded frame pool / back pressure ├ → image submission → bounded batch to be rendered → rendered by PTS
Single frame of picture → No timing processing ┘ ↑ │
                                    └── fence / lease recycling
```

First do the event loop under a single engine owner: GPU submission, completion polling, rendering deadlines, and control commands can all be advanced without stopping to read the source while waiting for the entire batch of subframes. If the measurement still confirms that the CPU API is blocked for a long time, the affected submission or rendering will be split into threads with clear owners; instead of directly allowing multiple threads to concurrently call the same graph.

The resource limit must first be calculated based on existing slots and consumer fences. The first version of the queue to be presented can retain at most one source frame batch that has not been consumed (4X at most four items). The producer will be under pressure if it cannot get a safe idle slot; it does not expand A/B/C history in parallel, and does not regard the logical queue length as the actual resource pool peak.

## 4. The first batch: the foundations that must be corrected

### P0-A: Statistics are isolated according to the configuration of the real application

**Evidence:** Currently TimingWindow retains 1200 samples, with multiple statistics varying across settings; the NR dial only measures NR. An abnormality in 20ms → 6ms after the user turned on FG has been confirmed to be the hidden page string changing the NR size. This setting flaw has been fixed and cannot be used as an unknown pipeline acceleration again.

**Implementation:**

- Each sample is bound to the session, actual applied revision, reset epoch, source frame number and batch number. Old samples completed asynchronously are not mixed into new configurations.
- The requested configuration is not reset to "New configuration tested" when it is still in application. Rollback takes effect according to the actual revision archive.
- Rebuild short windows when configuration, source or size changes; warm up single columns without deleting stutter periods. The window has both a time limit and a capacity limit.
- Daily mode keeps it simple; Pro mode directly displays input fps, source processing fps, effective generated fps, commit fps, and true SR/NR/FG dimensions and backends.
- The time consumption of the SR, NR, and FG stages is broken down; the current indicator of FRUC indicates the queue waiting/submission interval. GPU time and CPU waits are added non-repeatingly to "Total Latency".
- No sample displays "Untested"; the number of Present calls is only the submitted frame rate. Physical display frame rate and HDMI→screen latency still have to be measured externally.

**Acceptance:** High-frequency switching of NR native/realtime, SR backend, FG switches and overrides, old GPU completion callbacks must not pollute new windows; application failure rollbacks still show actual configuration. The display label of source 15→4X can express the source 15, target 60, actual effective generation and submission rate respectively.

Main location:`src/engine/EngineController.cpp`, diagnostic snapshot structure,`apps/veyra/ui/AppShell.cpp` and GPU metric aggregation.

### P0-B: Move frame-by-frame logging overhead out of the critical wait path

**evidence:** `src/base/Log.cpp` Each time the log is written, the lock is held and fflushed. Currently, there are multiple records frame by frame. Just because the overhead exists does not mean it has proven to be a major bottleneck.

**Implementation:** Fixed-capacity structured record buffer, background batch write out; error, device loss, NGX/NVOF/HRESULT/SEH, configuration transactions and reset evidence retention. The normal UI uses low-frequency summary, and detailed tracking is enabled on demand. Buffer overflow counts and failure tails must be traceable, and failure codes cannot be silently lost or the queue can grow infinitely.

GPU timestamp is still recycled asynchronously, and GPU fence wait cannot be added for writing logs. Quantiles are no longer repeatedly copied and sorted in long windows every frame, but are instead calculated at low-frequency snapshots.

**Acceptance:** Compare CPU commit times, log queue peaks, long interval events and source dropped frames with configuration A/B; fault injection can still leave the true failure and configuration identity. Don't advertise FPS improvements without repeatable gains.

### P0-C: Bounded processing and presentation decoupling

**Borrowed from:** Magpie's cadence and bounded queue principles; implementation still follows Veyra's single-owner, resource lease/fence contract.

**Implementation:**

1. Split the batch readiness, source reading, graph submission, and next rendering deadline into pushable states; while waiting to display a certain subframe, allow subsequent source frame work with sufficient resources to be submitted.
2. The validity of the generation is determined after actual completion; invalid, expired, and canceled generated frames are counted separately. Present times cannot be passed off as real generation.
3. capture keeps mailbox=1, discards generated frames that have no display value when late, and does not catch up with all missing frames instantly. True source discontinuities still trigger a unified history reset.
4. The file does not drop source frames and preserves audio master clock, PTS and bounded backpressure. If it continues to be unable to run in real time, it will be clearly prompted and the user can choose to reduce the enhanced load; the problem will not be hidden by changing the PTS or secretly dropping frames.
5. seek, pause, mode switch, resize, source switch and device lost cancel the rendering of old epochs; unfinished textures on the GPU must wait for consumer fence recycling and cannot be reused directly.
6. Normal presentation lateness and source content interruptions are recorded separately. Clock calibration cannot be disguised as a new sequence of footage, nor can "zero lateness" mask ongoing backlogs.

**Acceptance:** No confusion in real source serial number/PTS, no cross-epoch rendering, no early texture coverage; fixed resource limit, A/V does not regress; submission interval P95/P99, maximum interval, expired generation rate and captured dropped frames under the same load can be repeatedly improved.

### P0-D: Replacement cost and repeated trigger reconciliation

**Evidence:** FRUC fresh worker reset does have startup costs; "frame drops → restart → more dropped frames" is only a known risk, and there is currently no log proof corresponding to user stutter.

**Do first:** Each reset records the reason, source sequence breakpoint, epoch, drain/stop/start/first pair recovery time; check whether the same source boundary is processed repeatedly by multiple flags. A boundary is merged into an atomic reset, and old history cannot be continued across new hiatus.

**Rework:** The lightweight reseed is only used as an independent experiment, and the fresh worker performs pixel and PTS comparison on multiple consecutive outputs after cutting lenses, PTS rollback, dropped frames, and repeated frames. FRUC's skip-warp is not directly regarded as clearing the entire history.

If the lightweight path cannot prove correct, keep the fresh worker. Continuous overload can propose a user-selectable low-rate/pause FG strategy, but it cannot automatically change the user's manual configuration, or silently display the open status as effective.

## 5. The second batch: cost improvements of super resolution and frame generation

### P1-A: FRUC CUDA interoperability test

The structure of NVEnc proves that the multi-instance, call-by-PTS route is of reference value. We currently use three instances for 4X, which is not the SDK’s built-in "inference of three frames at a time"; do not promise to obtain the reusability of the game MFG by changing the resource type.

On the premise of retaining the isolated worker, experiment with the adapter's D3D12 shared resources/external synchronization → CUDA acceptable device resources → FRUC → shared output. First confirm the actual requirements of the SDK for layout, pitch, format, CUDA context and external synchronization; if in-device copying is still required after mapping, it must also be timed, and it cannot be called completely zero copy.

Split measures parent process copy, IPC acknowledgment, SDK calls, GPU readiness and output recycling. Compare existing D3D11 workers with CUDA candidates at the same size, format, material, and NR/SR settings. The color difference between RGBA/NV12 is checked separately, and the speed after switching to a low-precision format is not regarded as the winner with the same image quality.

**Recommended conditions for entering the product:** At least three short tests have improved the critical path, the benefits are greater than the fluctuation of the machine's operation, and there is no regression in PTS/effective generation rate/image quality/reset reliability. Set "Phase P95 reduction by at least 10%" as a trial revenue target in advance, not an existing access control or a must-reach commitment; if it is not achieved, retain the candidate report and stop expansion, and do not incorporate complexity that has no benefits.

### P1-B: File hardware decoding and GPU frame pool

Priority is given to connecting the available paths of D3D12VA with the same adapter; if the dependency capabilities are not met, clear CUDA interoperability candidates will be compared instead of building two main decoding systems at the same time. Drawing on the frame pool and asynchronous packet reading ideas of RTXVideoProcessor, but using a small bounded queue and backpressure that can be canceled by user control commands.

H.264/HEVC hardware decoding frames carry color, timestamp and GPU life cycle into the shared graph to avoid reading back the entire frame after decoding and then uploading it. Software rollbacks clearly show the reason and remain available. Compare CPU usage, decode time, upload volume, total throughput and first frame /seek behavior.

**Boundary:** Original YUY2 capture does not require H.264/HEVC decoding, which mainly improves file playback; it is not guaranteed to solve the current capture card frame, and does not change the native 4K cost of about 23ms in NR itself. Check whether MJPEG has available hardware decoding capability. No default commitment is made.

### P1-C: Reduce duplication of effort and keep processing dimensions honest

- Check whether the duplicate retention of the original image, SR base image and comparison output can be changed to lease reference or copied on demand; pressing and holding the original image, split screen, screenshot, and UI protection must still correspond to the same source frame.
- Caching only works when the source identity and functionality contracts prove skippable; window redraws cannot be equated with new source frames, nor can static repeating frames be passed off as new content frame rates.
- Avoid invalid intermediate color conversions; color, parity, range, and resource state checks take precedence over fusion passes.
- Comparing DLSS SR and RTX Video SR files using same-source translation, occlusion, text and textures; user selection preserved. SR Low + Real-time NR is a real-time candidate supported by native data, and should not be changed to the best default for all materials.
- Don’t change it to FG → SR → NR: that will increase the number of subsequent high-cost pass calls, and will also change the history and image quality contract.

## 6. The third batch: continue the previous version of the image quality solution

Previous version [image quality optimization plan](QUALITY_OPTIMIZATION_PLAN_2026-09-08.md) It is the starting point of history, and the "to-be-realized" cannot be repeated as it is. Review based on WORKLOG and various special projects:

| original plan direction | Current results/boundaries | Follow-up actions in this round |
| --- | --- | --- |
| Input sizes, odd sizes, colors and previews | Special restoration and evidence of block, size/color/scaling already available | Perform targeted regression after performance optimization without rewriting the input system |
| SR parameters and motion contracts | Orientation, scaling, reconstruction and motion response experiments have been performed | Homogenous SR backend A/B for natural movement; spatial clarity does not mask temporal flicker |
| Manual UI/Subtitle Protection | Protected areas, eclosion, and time series samples have been verified | Reserved; clear NR protection is different from FG interpolation protection and burn-in HUD cannot claim perfect separation |
| Private UI resource contract | Some experiments did not meet expectations. The old UI correction switch cannot be automatically recognized successfully. | Do not forcefully accept unknown contracts to pursue publicity; the experimental logo will be retained |
| motion confidence | Gating controls such as cost, out-of-bounds, and brightness re-projection have been implemented; lens cutting/boundary has been specially verified | Use occlusion, particles, and thin-line natural materials to find failures, and then improve them locally. Incomplete frames will aggravate the calculation. |
| Bidirectional optical flow | There is an independent experiment and it has not become the default quality path yet. | First compare the costs and benefits of two-way checking of A/B frames; additional verification of C is required to be explicitly included in the lookahead, not free future frames |
| depth | NR/SR/FG have responded to experiments, but it has not been proven that introducing the default depth model has sufficient benefits. | The default path will not be added for the time being; the optional Small provider will only be considered after it is clear that repeatable benefits can be obtained in the failure scenario. |
| Video only SR / FRUC | The optional backend has been connected, and there are actual calls and short tests. | Now compare performance, rhythm and natural image quality without repeating "start access" |

Quality acceptance is recorded separately: clarity, temporal flicker, occlusion artifacts, text changes, effective generation rate. If FRUC returns successful but all repeated samples, they must continue to be counted as having no valid frame interpolation; API success cannot be used instead of image quality passing.

## 7. Unify comparison methods and execution order

### 7.1 Baseline

First record the current source code differences, EXE/worker/runtime identities and actual applied configurations, and retain existing uncommitted changes. Use an independent run-id for each experiment and do not overwrite old logs. The first batch of modifications uses the same material, adapter, output size, display mode and power environment before and after; the GPU test is executed serially.

Prioritize the use of replayable files: 1080p60, 1080p15, 4K18. 15fps is used to check the low source frame rate scene of 4X60; 4K18 corresponds to the actual public mode of the current capture card, not imaginary 1440p30. Finally, it is up to the user to confirm the input interval, audio and somatosensory effects.

First test the original image, NR only, low-end VSR only, low-end VSR+real-time NR. Then compare the 2X/4X of DLSS/FRUC on the same basis; 3X checks the correctness and intermediate costs, and does not make all settings into a meaningless combinatorial explosion. Native NR and premium SR are listed separately as cost comparisons.

Each new solution is first tested once for 10-30 seconds; only after benefits appear, three comparisons of 60-120 seconds are made. Hard cap of 300 seconds per full call. The switch/reset/fault narrow test is turned on separately, and warm-up and fault recovery are not mixed into the steady-state median, nor are they deleted from the report.

### 7.2 Evidence that must be recorded

| category | Indicators and uses |
| --- | --- |
| identity | Input hash, configuration revision, actual processing size, backend, EXE/runtime/worker hash |
| source | Difference in number of received/processed/dropped source frames, source interval distribution, known content change rate and nominal fps |
| generate | Real valid subframes, SDK repeated, number of invalid/expired/cancelled, PTS of each subframe |
| GPU / CPU | Each stage P50/P95/P99, CPU decoding/submitting/waiting, IPC, log writing and quantile calculation |
| present rhythm | Commit interval distribution, maximum interval, target deadline deviation, timeline of consecutive stutter events; all marked non-physical scanning |
| life cycle | reset reason/number of times/time consumption, epoch, queue/slot peak value, memory peak value, failure code and device loss |
| overall limit | A/V drift, source processing throughput; user real card experience single queue; temperature/frequency/power consumption and log time alignment |

"The submission interval in a valid stable segment exceeds twice the target output period" can be defined as a diagnostic event, but source duplication, SDK rollback, lens cutting and display refresh rate must be marked at the same time. Do not use this threshold to mechanically judge image quality. P99 is not tested when there are not enough valid samples.

### 7.3 How to judge software revenue and insufficient computing power

The arrival period is about 16.7ms for source 60fps; 50ms for source 20fps; and 66.7ms for source 15fps. The target output interval of 20→4X80 is 12.5ms, which does not require performing SR+NR four times on the same source frame. The 9.22/18.36/27.13ms of the existing FRUC 2/3/4X is a phase interval including waiting, and cannot be regarded as pure frame interpolation core time consumption.

- GPU stage costs are similar while queuing, tardiness, and long gaps are reduced: Conclusions supporting software scheduling improvements.
- The total work of the same dependency chain continues to exceed the source arrival budget and there is no available overlap: this configuration cannot be kept real-time and requires the user to select a lower load; cannot only look at NR single stage.
- The average throughput is sufficient but the intervals are long and short: focus on checking the rendering rhythm, SDK rollback, reset and burst waiting.
- Smoother but significantly increased capture frame age or audio/video latency: does not succeed as a low latency capture solution.

Do not simply add the parallel stages, and the sum of stage P95 is not equal to the P95 of the entire chain; use the same batch timeline and actual steady-state output to verify.

## 8. Projects not being done yet and reasons

- **Default per-frame depth model:** There is insufficient evidence of current benefits, and the new inference and memory burden are definitely present.
- **Resident automatic HUD detection/OCR:** Burning UI separation is not guaranteed, retain verified manual protection first.
- **Second cache or infinite prefetch:** Not suitable for capture low latency; file prerendering is only reserved for future active operations.
- **Parallel access to Streamline, game injection or replacement of private DLL:** Does not solve known scheduling issues and will introduce new interfaces and life cycle variables.
- **Delete reset, delete fence, and directly reuse in-transit textures:** It can make the numbers look good temporarily, but destroys the correctness.
- **Default automatic downshift/4X automatically changes to 2X:** The semantics of the current settings taking effect in real time should be maintained, and the overload cause is displayed first; automatic mode requires independent product decisions and hysteresis design.
- **Intensify the export integrity check and recommend replacing the graphics card first:** It does not comply with the user agreement and does not have sufficient basis.

## 9. Delivery and Return

Each independent difference and independent evidence will roll back the item if it fails, without overturning the currently available backend. The order is P0-A → Baseline → P0-B → P0-C/P0-D → P1-A → P1-B/P1-C → Scenario-driven quality improvement; the lightweight reseed of P0-D requires independent experimentation and cannot prevent statistical and scheduling corrections from being delivered first.

Future code delivery needs to complete relevant narrow testing, existing unified software gates and required read-only reviews; save true failures and known boundaries. Competitor products are only for interface/behavior reference, and do not automatically obtain code reuse or binary distribution authorization due to this article.

This time we only added new solutions and synchronized the handover index/work records: no changes were made to the product code, default settings, export checks, protection control files or NVIDIA dependencies; no new builds/GPU/real card tests were run. Although there was a passing record in the previous independent inspection by FRUC, the final reviewer's overall conclusion was still missing and was not completed by this article.

**The next clear implementation task: P0-A, isolate performance statistics according to actual application configuration, and present NR time-consuming, effective generation rate and submission rhythm separately. **
