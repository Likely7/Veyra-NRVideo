# XeSS tearing, stutter and GC573 RGB slowdown: joint troubleshooting of three logs

Date: 2026-09-19. Status: Diagnosis and construction plan, new repairs in this plan have not yet been implemented.

current branch `codex/capture-ui-sync-20260919` There are uncommitted fixes from the previous round and will remain as they are. This round will not be built, packaged or released. For the acceptance scope of repairs, see `CAPTURE_UI_SYNC_ACCEPTANCE_2026-09-19.md`, cannot be used as evidence that these three users passed.

## 1. Input and evidence boundaries

The original logs are all in `C:/Users/123/Desktop/`;The following time retains the original Z time of the log without conversion. The files are:

|serial number|document|primary source|SHA256|
|---|---|---|---|
|A|Screen tearing, xess stutter, power instability.log|RTX 5080, ASUS 4K PRO, P010/NV12 multiple switching|EF8CC4897FF7D75751DF374D856509871412D19B1C6E9034A4B3A512BDDD6CF8|
|B|573 capture RGB60fps mode card 53fps.log|RTX 5090, GC573, multiple capture modes|82AD479467D20CEDDEA77B61D39DCF963142631B0764CC85D4ED2B188200C8A4|
|C|Screen tearing xess card.log|RTX 5070 Ti, PS5 RemotePlay, 1080p60 H.265|9DB419ACD30FD24FE86DBF2519A7F2D4384CAA9F3119AC369C64F0A0620128C8|

Analyzed separately by session, format, setting revision, and provider. C is not a capture card; its general capture-timing log callbackFps=0 does not mean no input. Without power sampling or physical screen scan evidence, the cause of wattage fluctuations or latency seen by the eye cannot be measured from these logs.

## 2. Proven and yet to be proven

### 2.1 GC573 does have an input throughput of about 53.49fps. You cannot just modify the FPS display.

B Lines 18034–18050: 08:24:26, negotiate 3840x2160, 60fps, RGB24, stride=11520, sample 24883200 bytes; requested 3 buffers, returned 4. The actual buffer count does not equal the measured queuing delay.

Stable interval after the effect is turned off:

|Time|received|processed|dropped|Processing CPU P95|GPU ready P95|Present CPU P95|
|---|---:|---:|---:|---:|---:|---:|
|08:28:00.825, line 19534|11337|10348|7|2.092ms|0.769ms|0.390ms|
|08:29:00.385, line 19921|14523|13534|7|2.014ms|0.683ms|0.289ms|

59.Within 560 seconds, both received and processed increased by 3186, which is about 53.49fps, and the number of discards did not increase. The NR/Flow/SR/FG phase takes zero time, and the remaining NR cumulative count cannot be interpreted as still running. The problem is before the capture callback is completed or the callback itself, not this period of enhanced rendering.

You can't conclude from this that the hardware only outputs 53fps:`CaptureCardSource.cpp` The received grows after copying;`NativeCaptureSink::Receive` Call the callback while holding the lock, and then execute the callback while holding the capture lock. `copyCaptureSample`. `CaptureMediaType.h` The RGB24 path extends BGR24 to BGR0 pixel by pixel, which occurs in the driver's frame sending thread. Software callbacks that in turn block the driver are a clear risk, but the copying of old logs is not time-consuming, so it cannot be determined as the only root cause.

### 2.2 XeSS anti-tear has an independent access problem, which has been fixed in the current workspace

Lines 166 and 944 of C record requested=true/2/2, true/0/1 respectively, and effective=false; old implementation `VideoPresenter::configurePresentation` and `PresentSink::configurePacing` Clear vsync directly under XeSS. Display synchronization is selected but is turned off by the software, which is a defect confirmed by the code.

Currently uncommitted changes have handed XeSS display synchronization to the provider without enabling application layer queue waiting. The last round of verification was based on the outer Present parameter sync=1/flags=0, which did not ultimately generate a subframe scan, nor did it prove that the user's screen was tear-free. The new implementation of effective.enabled=false only means that application cadence control is off, it can no longer be interpreted as VSync off alone. The evidence ultimately presented by the provider must be supplemented.

VSync solves the tearing caused by frame changing during scanning, but cannot automatically solve insufficient input, uneven frame intervals or frequent historical failures.

### 2.3 PS5 log points XeSS stutter to the decoded link

C remoteplay-progress at 06:35:14–24: receive/decode ~58–60fps, mostly 60, received=decoded, queue=0, errors=0. The window transport/assembly errors=0, packetWindowLost=0; these are window metrics and cannot be inferred that the entire file was never lost.

The same segment capture-timing: 06:35:15.565 to 06:35:24.660, received from 214 to 756, processed from 126 to 630, dropped from 86 to 124, historyResets from 11 to 49. This corresponds to about 59.59fps input and 55.42fps processing, with 38 new discards and 38 new resets. Present CPU P95 multiple times around 17–18ms, GPU ready P95 around 20–21ms; these quantiles cannot be added together for a single frame total latency.

code `EngineController.cpp` Trigger temporalBreak for Drop/preview frame skipping; XeSS resets according to conditions such as motion discontinuity of the previous frame. Therefore, "backend waiting slows down consumption -> mailbox coverage -> history reset -> frame generation discontinuity" is the priority verification mechanism. The number of logs related to the code path supports this direction, but there is still a lack of frame-by-frame waiting for attribution and reset reasons, and it cannot be claimed that complete cause and effect has been proven. Frame drops cannot be covered up by canceling the necessary reset, otherwise discontinuous motion information will be used for frame interpolation.

C's inBurst intervals have been seen as 0.385–7.476ms, 0.608–11.406ms, and the nominal interval for 60fps 4X is 4.167ms. Existing inBurst statistics exclude batch boundaries and represent neither full output uniformity nor scan intervals.

### 2.4 5080 power consumption fluctuation: Scheduling long frames and changes in generation volume are the main thread, active frame limiting is only a statistical boundary

Additional user note: The main symptom of the 5080 is that the power consumption goes up and down. Previously, it was emphasized that active frame limiting in the last segment is not enough to explain this symptom. Further inspection revealed that native 4K30 segments without active frame limiting also had persistently scheduled long frames; this cannot be classified as normal 60->30 behavior.

**Evidence of native 30fps, unchanged settings:**

- 11:22:20.299 (line 833), source=1846: Enhanced graph GPU span=14.059ms, readyObservedAge=21.215ms, deadlineWait=12.168ms, present=60.573ms, callbackToReturn=93.955ms. 11:22:21.994 (line 848) Another present=55.485ms, graph GPU span=13.027ms. This is a single frame field, not adding different P95s. GPU spans do not contain the full XeSS inner workings, and Present is not pure sleep.
- 11:27:25–34, revision=11, engine-stall occurs repeatedly, totaling about 68–69ms, of which scheduleAndPresent takes about 62–64ms, and graphSubmit CPU takes about 3.4–4.0ms. Line 3541 confirms capture60To30=false, rateSkipped=0. It is not an initialization during user switching settings, nor is it an active half-frame jump.
- 11:27:32.198 -> 11:27:33.228, input is about 30.1fps, processing is about 27.2fps, generated frame increment is about 61.2fps, 3 new drops and 3 historyResets are added; NR P95 is about 14.50ms. 11:27:33.158 SDK result=3, framesPresented=1 in the same period. The input is still there, the enhancement/generation/output workload is no longer even.
- Most of the NR P95 at 11:22 is about 13–14ms, but the Present P95 varies from about 5–6ms to more than 30ms. P95 only supports window differences and cannot backend each frame or specific wattage.

**Even in active frame limiting segments, there are additional exceptions:**

12:58:11.738 -> 12:58:12.743, received +60, processed +27, generated +54, dropped +6, historyResets +6; generated +93 about one second before. NR P95 is 14.346ms at both points, Present P95 is from 1.966ms to 24.590ms, and the setting revision=5 remains unchanged. It then returned to around 90 generated frames per second. The active frame limit target of this segment is stable at 30, which cannot explain the temporary drop in the generation volume to about 54; these counts have asynchronous completion boundaries, and the short window ratio is not the pair-by-pair generation success rate.

**Multiple verification results:**

|direction|Log/Code Facts|current judgment|
|---|---|---|
|Input suddenly cut off|The native 30-segment incremental input is still about 30; capture-discontinuity recording is concentrated on the first few frames of each connection|The gap of about 100ms in open flow cannot be used to explain the repeated stutter after a few minutes; the jitter arriving in a short time still needs to be verified frame by frame.|
|NR The workload per frame changes significantly|The selected exception window NR P95 is relatively stable, and the changes in generation and waiting are more obvious|It is not supported to identify NR computing power fluctuation as the main cause; without a complete single-frame GPU sequence, it cannot be completely ruled out|
|frame generation active budget suppression|Capture XeSS does not take FgRecoveryBudget admission; there is no xess-fg-gate event in the log|Old diagnostic of DLSS budget repeated rejection cannot be applied; enable/reset changes still need to be checked|
|render drag next enhancement|The main loop of a single GPU owner calls presenter.present synchronously; the queue capacity is 2, and the thread's source processing cannot be continued before Present returns during the advancement process.|Confirmed code coupling and long frames are primarily scheduled/rendered; the highest priority mechanism|
|Multiple layers of waiting interact with each other|The current path is XeLL beginInput sleep, capture timeline deadline, provider subframe scheduler|Each has different responsibilities, and you cannot conclude that they are duplicated just by counting waiting points; you need to measure their respective deadlines, time usage, and GPU holes.|
|Provides subframe rhythm|11:22:02.424 inBurst min=0.615ms/max=8.879ms; 11:22:06.438 min=0.664ms/max=8.344ms, nominal target 8.333ms; refused/bypassed=0|There is a short gap, and this segment is not caused by fallback; it only covers within the batch, and lacks complete evidence between batches.|
|Scenario/Historical changes|Frame drops, historyReset, AMD OF reset and generation drop appear in the same section|It is necessary to distinguish between Drop, scene cut, parameter change, and ID discontinuity, and reset cannot be canceled uniformly.|
|CPU Log/UI/Rebuild|The selected stable long frame periodicLogs/tail is very small; there is a second-level stall for initialization and switching.|Handover reconstruction cannot be counted as steady state; there is no evidence that log writing is the main reason for the selected long frame|
|Video memory/driver power management|Initial budget ~15GiB, recorded graph minimum ~1GiB, but does not include full SDK allocation; no wattage/frequency/throttle telemetry|There is insufficient evidence to conclude that the video memory is exhausted or underclocked; nor can the initialization budget rule out runtime persistence issues.|

The explanation that is most consistent with the current evidence is that scheduling/rendering long frames interrupts the main loop supply, and some source frames are overwritten and trigger a history reset. The generation workload decreases and then resumes. It can cause user-observed load/power consumption fluctuations, but the power consumption causation must still be confirmed by synchronization telemetry; the Present 60ms cannot be directly called the GPU idle 60ms.

A The last segment of the input is about 59.95fps, but the capture frame limit of 60 -> 30 is explicitly enabled. At the end, sourceAccepted=3190, sourceSkippedBeforeGraph=3189, and about half of the skips are consistent with user settings. It is necessary to check the discarding and resetting of the mailbox. All 3189 cases cannot be counted as faults.

A 11:22:02.918 has enabled=0/framesPresented=1, and 11:22:06.942 has enabled=1/result=3/framesPresented=1, indicating that there is a period that does not reach 4X. The native XeSS 3.0.2 header defines 3 as WARNING_TOO_FEW_FRAMES, annotated as Frame ID should be over 0; must not be misinterpreted as insufficient graphics card performance. It needs to be positioned in series with enable/reset/Frame ID.

The native P010/NV12/RGB path is not the same path as the compressed capture packet discarding, EAGAIN, and rearranged PTS problems discovered in the previous review, and the latter is not forced to be the root cause of these three logs.

## 2.5 DLSS 4X/6X frame generation limited additional review

Additional user feedback is limited to 4X/6X for multiple users. It cannot be assumed that the cost of frame generation is always small: currently `src/pipeline/EnhanceGraph.cpp:1902` Execute Evaluate 3 times for 4X and 5 times for 6X, as well as resource conversion, status reading and submission; the actual cost must be measured according to resolution, equipment, and magnification. Low GPU utilization could also be a result of insufficient input, display backpressure, or software refusing to work.

### Confirmed code mechanism

1. `EngineController.cpp:1186` Refuse to update before calculating `lastFgRejected100ns`, the interface is marked as restricted in about 1 second. This flag is not a GPU saturation criterion. XeSS runs on the presentation side and does not use the budget in this diagram, so it must be diagnosed separately.
2. `EngineController.cpp:1289` The Present service sample only deducts allocator waits and still contains DXGI/driver blocking;`FgRecoveryBudget::admit` Then add its P95 to the estimated remaining work. Displaying backpressure can cause an entire set of FGs that have not yet been calculated to be rejected. The current single test even explicitly covers "80ms Present leads to rejection", but it only verifies sample expiration recovery and does not cover periodic display blocking and continuous generation.
3. `EnhanceGraph.cpp:1892` Decide whether to execute the entire group at once; refuse to set `fgHistorySkipped_`. The next time it is allowed, it will reset and execute all subframes, but `hasGenerated=false`, the next pair can be output only if they are allowed in succession. A rejection at least loses the chance of generating the current group and the subsequent warm-up group; alternate rejection/approval can continue to count the warm-up but has no effective frame generation. You cannot directly delete necessary resets, otherwise historical errors will turn into screen glitches.
4. The budget uses the duration of the last subframe, and rendering is eliminated based on the duration of each subframe (capture tolerance 10ms). Therefore, "permitted calculation" does not guarantee that all 3/5 subframes can catch up.`LivePairLatency` Currently, it is only allowed to be earlier than the old phase, and cannot exceed the "one source frame interval + base cost upper limit"; it needs to be checked whether it is sufficient for the slower FG and 6X first subframe, and the delay cannot be directly increased globally without measurement.
5. The budgeted graph span is the envelope of GPU timestamps at the beginning and end of the same queue, including dependent waits, and is not the sum of the pure execution times of each stage. CPU elapsed is not equal to the amount completed by GPU: there is a conditional submission point before admission, but the last base segment is submitted only after admission. Execution, dependencies, supply holes and display waits must be separated. Repeated billing or CPU busyness cannot be used as GPU progress.

Calculation example (only model, not real-machine test): budget forecast 12ms, base schedule deduction 2ms, remaining period 8ms, tolerance 10ms, no Present waiting requires 10ms, it can be approved; when Present P95 is 17ms, the demand becomes 27ms, and it is rejected. It proves that waiting can trigger a limit, but does not prove that 17ms blocking can definitely be safely ignored; it shows that bounded backpressure is still needed when throughput is indeed insufficient.

### Log boundaries and counter-evidence

A's 11:35:30.863 to 11:35:34.929,`fgSkippedBeforeEval`It is always 9, which is a cumulative value. Each row of 9 cannot be counted as a continuous new rejection. There were about 121/120fps submitted at 11:35:31/32; it dropped to 94 at 11:35:33, epoch100->102, warm-up 15->21, generation expired 3->7, and the rejection before calculation did not increase. This drop is more in line with a historical reset/expiration and cannot all be attributed to budget gates. A's 87 throttling admission logs are all true, but the cumulative count proves that there is a rejection event of missed sampling, and the current sampling per second cannot restore its current cost.

Also check the desktop old 5060 log, no non-zero found `fgSkippedBeforeEval`, it cannot be used to prove the root cause of this 4X/6X budget; the old 5090 specified log does not currently exist. This round does not cover the 6X failure field of all feedback users, and there is no new hardware test.

### Repair sequence and acceptance supplement

1. Prioritize logging of reasons and itemized costs for rejection events: budget, first/last subframe deadline, display wait, GPU stage/dependency, source interval, multiplier, warm-up state. Aggregate by window and retain the first state transition to avoid interference caused by large amounts of logs frame by frame. The UI distinguishes pre-calculation rejection, expiration, warm-up, invalid SDK, and display throughput upper limit.
2. Model required computation costs and display backpressure separately; preserve bounded display queues. You can't just reset the Present item to zero, nor can you claim to have fixed it by turning off the budget and calculating it all. Based on the first subframe readiness and subsequent subframe rhythm calibration period, it is confirmed that the same wait is not deducted repeatedly.
3. The recovery strategy must be able to complete continuous warm-up and effective generation to avoid alternate rejection and repeated warm-up; it must still reset when the real source breakpoint is reached. Verify that all subframes are expired, only the first few are expired, and brief display blocking is performed without creating false frames or modifying the FPS count.
4. Check whether the single owner synchronization Present and the previous batch of GPU completion waits block the next frame that can be safely prepared; first quantify, then repair within the existing resource ownership and bounded queue, and advance together with the 5080 work continuity troubleshooting.
5. Added controlled timeline regression: 2X/4X/6X, 30/59.94/60 sources, periodic 17/33/80ms rendering blocking, one-time rejection, alternating rejection, continuous recovery, sample aging, real GPU over-budget and input breakpoints. Assert valid generation recovery, reasons for dropped frames per class, queue caps, and historical correctness, rather than just asserting the admit return value. Then compare it with the parameters of 120 seconds of real machine, and report respectively the FG execution time, effective generation, display submission, expiration and recovery time; 30/40/50 is an independent record of acceptance.

## 3. Construction sequence

### P0: Measure the ownership of each waiting and dropped frames

1. Add in-session increments to existing diagnostics: actual source type, input arrived, decode completed, graph submitted/completed, render enqueued, provider call started/returned. Bind source ID, epoch, revision; statistics fixed window P50/P95/P99/max, do not refresh production logs frame by frame.
2. Distinguish between input mailbox overwriting, active frame limiting, performance skipping, generation failure, and display elimination; reset records the reason and the identity of the preceding and following source frames.
3. The synchronization status is split into user request, application waiting, provider scheduling, and actual sync/tearing flags. The provider generates frames that record the full sequence interval, including batch boundaries, and decodes the SDK return code.
4. Use the existing callback lock wait/replication indicators from the previous round to complete the callback entry/exit, driver PTS, negotiation format and allocator; confirm that diagnosis will not significantly reduce throughput.

### P1: XeSS presentation and historical continuity

5080 gives priority to three sets of 120-second comparisons with the same input: NR only, XeSS4X only, NR+XeSS4X; fixed native 4K30, canvas and display modes, excluding active frame limiting and parameter switching. Measure enhanced graph GPU, XeSS provider GPU, XeLL sleep, media deadline, proxy present and final subframe scheduling respectively; synchronously adopt power/core frequency/video memory/utilization/throttling reasons, and align with a common monotonic clock. Without 5080, this machine only verifies the mechanism and cannot replace the user's power consumption acceptance.

A GPU timeline or equivalent verifiable queue evidence must be used to differentiate between "Present waiting for GPU execution" and "CPU waiting for display causing next batch of GPU work to not be submitted". If the latter is confirmed, preferentially adjust the preparation/commit order within the existing bounded scheduler to allow independent next source frame preparation to take advantage of wait times; preserve the same queue resource state and consumer fence contract during XeSS tag->Present. You cannot directly move the Present to another thread and reuse the texture at the same time. If independent queues/threads are involved, separate resource ownership and GPU verification matrices will be implemented before implementation. Only merge waits when the measurement confirmation period is repeated. You cannot remove all rhythm control at the same time or use busy waiting to consume power to "stabilize power". The acceptance goal is to reduce steady-state long frames and abnormal generation gaps, not to insist on constant wattage.

1. Authentication provider final Present based on existing VSync changes; full shutdown must still be in effect. Low queuing/Reflex and other application waits are not stacked on the XeSS scheduler, and the interface explains the actual effective range.
2. Break down where wait, GPU ready, and graph threads are blocked within Present. Check resource life cycle, shared GPU ownership and lock scope; shorten blocking when evidence is available, and do not use unbounded queues in exchange for high FPS.
3. Use the existing XeSS native scheduler access and zero render-time feedback fixes; check whether the user package contains these modifications. 2X and multi-frame paths are accepted separately to avoid reintroducing double waits.
4. Check enable/reset/Frame ID: the current real frame at the breakpoint is correctly entered into the history, and the next pair of consecutive frames is restored; repeated redrawing is not generated. Preserve necessary history resets and don't mask problems by stopping generation when dragging/turning, repeating original frames, or changing counts.

### P1: GC573 RGB60 callback and negotiation

1. Use the same card and the same signal, run OBS and Veyra respectively, and record the actual AM_MEDIA_TYPE, AvgTimePerFrame, size, subtype, stride, direction, allocator and audio path. You can’t just compare the interface to display "60". Use real rational numbers when comparing 60 to 60000/1001.
2. First do the entrance test with all effects turned off, then single NR, XeSS 4X, and combination; the audio switch is only used as a positioning variable. Check the graph clock/delivery cadence instead of removing the clock directly.
3. If copy/lock is indeed the bottleneck: compress driver callbacks into bounded application-owned packed RGB copies, reuse existing GPU unpacking paths; retain top-down, flip, stride, range/matrix contracts. Necessary CPU fallback priority reuse has been implemented in mature vectorization and the source has been recorded.
4. Do not hold driver samples for a long time, do not reuse frames still held by consumers, do not increase unbounded queuing; keep the latest-frame mailbox. Can't be fixed by forcing NV12, duplicating frames, or hiding actual FPS as RGB60.

### independent review items

The compressed package queue/frame identity/EAGAIN/PTS, D3D11 context4 release, subtitle anchor overlap/missing cache key previously reviewed by the software will be regressed separately. They are code review findings and are not a common explanation for all symptoms in the three logs.

Follow-up status: These seven items have been `codex/seven-audit-20260919` Completed code repairs and native targeted regressions. For evidence and uncovered items, please see [Seven Repair Reports]](../reports/SEVEN_AUDIT_REPAIR_2026-09-19.md). Authentic capture card verification is still not complete.

## 4. Acceptance and delivery

- Use the same input, format, effect, display refresh rate and driver settings before and after repair; each stable scene lasts 120 seconds, and a single test does not exceed 300 seconds. There is a single column in the transition stage, and the failure window cannot be deleted to create an average.
- GC573: Native RGB 4K60 with full effects off, comparing callback entry, copy completion, and processing throughput; target follows real input 60/59.94, no sustained 53fps platform. Based on the same conditions OBS/driver PTS, if the actual card is missing, it will be clearly not accepted. Check RGB orientation, color, artifacts, and audio/video sync.
- XeSS: 2X/3X/4X, 60fps and 30fps sources, two types of display conditions off/VSync, static, continuous turning, panning, resize, setting switching, breakpoint recovery; DLSS 2X/4X/6X for regression control. The current XeSS upper limit is 4X, and DLSS 6X is not mistakenly written as XeSS support.
- Statistics of the length of the full output sequence, effective generation per second, frame drops/resets/warnings, and queue caps; independent inspection of display events and visible tearing. Provider submitted/presented counts do not replace physical screen refresh evidence.
- Power must be separately measured by hardware telemetry with timestamps to determine whether it follows work interruptions; it cannot be attributed solely from utilization. Screen end-to-end latency must be measured externally, and software logs only report in-process metrics.
- The acceptance conclusion will be written after the build, related unit/integration tests, GPU debug layer and true source return; scenarios without real cards or display devices are listed for user verification. Do not use native RTX5070 in place of 5070 Ti/5080/5090/GC573 Full model acceptance.

In the initial planning phase, only the original logs and codes are read. Subsequent user authorization construction and archiving `5a1931b`, isolate branch `codex/fg-scheduling-repair-20260919`;For implementation and actual acceptance, see [ frame generation scheduling acceptance](../reports/FG_SCHEDULING_ACCEPTANCE_2026-09-19.md). Logs, tests, and temporary products are in `E:/项目/Veyra/{tests,logs,tmp}/xess-gc573-20260919/`, build reuse `E:/项目/Veyra/build/slider-reset-20260919/`. The packed RGB used in the GC573 log has been unpacked by the GPU, and the CPU pixel-by-pixel expansion cannot be continued to be written as a confirmed root cause; the actual card's 53fps and 5080 power consumption still need to be verified.
