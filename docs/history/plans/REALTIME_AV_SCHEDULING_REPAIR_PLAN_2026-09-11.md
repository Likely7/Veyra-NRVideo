# Continuous audio and real-time video scheduling repair solution

Date: 2026-09-11. Status: **Implemented (isolated branch `agent/av-scheduling-repair`,submit `9885759`+`5bc91cd`)**. Baseline: 0.0.4, product commit `cecf34e`;Start save point tag `checkpoint/av-scheduling-2026-09-11`(submit `21ce5d3`, no C++ source code differences from the 0.0.4 product). P0–P4 code and native (RTX 5070) regression completed: A/B proof 0.0.4 audio policy failed on persistent underspeed assertion, passed after repair; capture production algorithm is unchanged according to §3.2, capture XeSS underspeed gating only file path + unit coverage this round. See the complete order, evidence and outstanding items `docs/WORKLOG.md` "Continuous Audio and Live Video Scheduling Fixes" bar. 4060 actual machine re-inspection, physical sound and picture measurement and long-term stability still need to be accepted by the user.

Goal: When playback or capture enhancement processing cannot reach the requested frame rate, keep the sound continuous, the media time advances normally, and the video delay is bounded; short-term time-consuming fluctuations do not stop the sound repeatedly. Use clear preview frame selection to deal with insufficient computing power, do not cover underspeed with audio pauses, and do not claim to improve the computing power of NR itself.

## 1. This issue and evidence

The main session of the user 4060 log is a 60fps file. The 32 consecutive statistical windows of DLSS2X advance an average of 51.45 source frames/second and submit 102.89 pictures/second; the section without FG is only 47.39 source frames/second. For the basis and statistical caliber, see [4060 Diagnosis](../reports/RTX4060_AUDIO_UNDERRATE_2026-09-11.md). The log has no sequential audio pause events and does not write inferences as the measured number of pauses.

0.0.4 of `AudioVideoContinuity` When the lead exceeds 20ms and lasts for 100ms or when the lead reaches 80ms, WASAPI is paused, and the video coverage catches up and then resumes. It tolerates brief jitters, but continues to undershoot periodically. The "deviation is bounded, overload can be paused and resumed" in the previous regression cannot be used as the passing conditions for this continuous playback.

Three indicators must be separated:

| Condition | Source media time | Audio requirements |
| --- | --- | --- |
| 60 original frames + 50 generated frames/second | Normal advancement for 1 second | Continuous normal playback without pausing due to less than 120 |
| 55 original frames + 55 generated frames/second, original film 60fps | Only advances for about 0.917 seconds | Current strategy will silence; new strategy must correct video selection and workload |
| The 30fps original film only shows 15 frames, but the PTS evenly covers that second | Normal advancement for 1 second | The audio is continuous at the expense of more incoherent video actions. |

Fixed the issue of not writing "Switch to a certain mode if the FPS is lower than the target" for the deadline and media time. There are fluctuations in the statistics window at any one second, and the request of 120 is not a sound switch.

## 2. Formulate product rules and scope

This solution recommends that file playback and capture preview adopt "continuous sound, normal speed, and less display of frames when overloading is allowed" by default. No new automatic switching of NR image quality, SR resolution or backend is added; the selected video frames are processed according to the user-selected image quality, and priority is given to reducing optional frame generation work. FRUC, AMD NR or new SDK will not be restored.

When the original frame is insufficient, sample according to the real PTS, 30 → 15 should be close `1, 3, 5...29` or `2, 4, 6...30`, instead of broadcasting first `1…15` Then slowly play the remaining half second. The actual frame selection varies with completion time and fixed parity is not guaranteed. What is lost is the opportunity to enhance/display this preview. The source file is not modified, and the PCM, audio track or subtitle time is not lost accordingly.

Scope isolation:

- File real-time playback: allows skipping the original preview frames that are expired or cannot be processed in time.
- capture preview: retain the current capacity of 1 latest frame mailbox, continue to suppress expired work during the enhancement submission and rendering phases.
- Image processing, single frame pause viewing: complete the specified picture, and cannot skip the frame requested by the user due to the real-time deadline.
- Video export: frame-by-frame processing, complete audio track, and original CFR last frame policy; existing integrity checks remain intact and the preview's dropped frames policy is not inherited.

**Relationship to historical rules:** `AGENTS.md` Implementation discipline and old product specs were "Player/Export must not drop source frames". This solution proposes to only revise the player part for real-time file preview, and the export constraints are retained. No rules or products will be changed in this round; when users request to start work according to this plan, the clear scope of the first step of synchronization cannot be allowed to allow subsequent agents to reuse the old rules to restore the suspension policy, nor can exceptions be expanded to export without authorization.

No second set of enhanced engines will be added. Keep sharing `FrameSource → EnhanceGraph → FrameSink`, single GPU owner, absolute path loading, existing colors and SR→NR→FG order.

## 3. Clock and link design

### 3.1 File playback: audio clock advance, video preparation

Audio decoding, PCM queue and WASAPI threads continue to work independently. The steady state uses the media PTS mapped to the actual audio device clock as the main clock; mute still advances this clock, and volume 0 cannot be regarded as no audio track. Files without audio tracks use a monotonic main clock; they switch to the video tail clock only after the legal audio track ends.

```text
File Track → Audio Decoding → Bounded PCM Buffering → WASAPI Continuous Output → Actual Media Clock
                                                        ↓
File screen → Bounded pre-decoding → Select the frame that is about to be displayed → SR/NR → Optional FG → Present by PTS
```

- When opening and seeking, the starting point of the audio and video media is still aligned first, allowing limited warm-up and audio pre-filling; after the common starting point is established, audio Stop/Reset cannot be called or the audio anchor point is repeatedly moved due to ordinary GPU underspeed.
- The target presentation moment of the video comes from the original PTS with this common anchor. Files can be decoded/enhanced ahead of time, rather than waiting for the audio to reach the frame before starting all GPU work.
- Introduce a limited advance processing window, initially estimate the completion time according to the actual measurement under the same settings, and then modify it based on the current queue; limit the number of decoded frames held, GPU slots and presentable results, and do not pre-decode the entire file into the memory.
- The time consuming of file preprocessing is mainly absorbed by startup warm-up and advance calculation. Each frame cannot be `gpuNrP95Ms` Simply add a new audio delay; that will repeatedly compensate and catch up with the master clock schedule.
- Only called because the screen is lagging behind `holdForVideo()` The normal playback branch is removed; explicit states such as first frame /seek/explicit pause/endpoint resume are retained separately.

### 3.2 capture card: retain input clock mapping, only compensate for new software waiting

There are no free future frames for the capture card. Continuous capture The input lag already experienced by both audio and video must not be compensated again.

Automatic compensation follows a verifiable mapping:

```text
M = audio input host time − audio input PTS
D sample = Video Present return host time − Video PTS − M
```

`D sample`Including waiting for future frames, enhancement and rendering scheduling in the software, but the Present return is not the screen scan moment. Calculate based on the real capture input timestamp, do not use the reciprocal of the target FPS to pretend to be a measured delay.

- Audio remains buffered with bounded delay and output is continuous. The existing capture resampling/clock correction is multiplexed first, and the diagnosis is first made to prove which branch causes the sound to stop, and then modified.
- The video maintains a stable age through latest frame and expired work culling; the compensator is not responsible for eating up the infinite video backlog.
- Automatic compensation retains the existing 1500ms upper limit and 2000ms total audio queue budget, which will not be expanded this round. Manual audio offset and off sync settings are still in effect.
- Input endpoint interruptions, device disconnections, or source PTS transitions are handled separately and cannot be classified as normal NR fluctuations.

### 3.3 Small fluctuations and big changes

It is recommended that the initial parameters be used as strategy values to be verified and cannot be regarded as measured results: the observation window is delayed by about 1 second, and the estimate is updated every 100ms; a ±10ms dead zone is reserved around the stable target. Observation eliminates pauses, seek, reconstruction, failed epochs and abnormal timestamps, and delay glitches are not directly re-anchored.

The file's tiny jitter priority is absorbed by the early processing window and video rendering deadline. Capture-side small-scale clock correction is implemented along existing bounded resampling, and cannot insert silence, truncate PCM blocks, or change audio PTS to fake continuity. The correction rate and maximum ratio must be determined and recorded based on actual listening/continuity tests. This plan does not promise that a certain speed change will be lossless or completely inaudible.

Large changes in settings result in latency steps, allowing for an explicit resync/short fade; no commitment required and no interruption during NGX rebuild. The new stability interval must not contain any residual compensation. The 30/35ms fluctuation without changing the settings cannot take this branch.

## 4. Video frame selection and submission strategy

### 4.1 Let’s save the work of frame generation first

First measure the completed source frame processing, FG and Present costs. Predict valid samples using the same backend, setting revision and size; reject creation/warmup anomalies. CPU submission time, GPU execution time, and queuing/ready time are separated and cannot be added together for repeated billing. When the newly configured samples are insufficient, the system will be preheated conservatively, and then limited detection of FG will not be permanently shut down due to lack of samples.

DLSS existing `EnhanceGraph::FgAdmission` Is a pair of boolean permissions, currently only used in the capture path. The file preview should also be judged before submitting FG Evaluate: whether the generated frame still has a chance to be displayed, and whether it will squeeze out the deadline of the next original frame. If the budget is insufficient, this pair of optional generation work will be skipped and the normal source frame rhythm will be maintained.

The first version of 3X/4X can continue to use the entire batch permission/skip, and does not change the multiFrameCount/index contract of the SDK without authorization to save a certain subframe. Scatter the selections according to batches to avoid a long section of full complements and a long section of full closures. If additional warmup is required to restore FG, it must be included in the actual cost; it is better to stably reduce the supply or temporarily not supply it when the speed continues to be low, and not to switch frequently, which will make it slower.

For generated frames that have been submitted and have expired results, rendering should still be skipped; however, "not displayed after calculation" is recorded separately and cannot be counted as saving GPU work. All skipped results are still waiting to be recycled after their actual fence, and resources must not be overwritten in advance.

### 4.2 XeSS independent access admission

XeSS generation occurs within the SDK swap chain, and you cannot reuse the assumption that "the engine sees every generated frame", nor can you just call a normal Present to claim that SDK generation has been skipped.

current `XessPresenter::tag()` has been called `xefgSwapChainSetEnabled`. During implementation, check the disabling, re-enabling, resource validity period and history requirements of the local fixed SDK, and verify whether the generation can be temporarily disabled according to the selected frame/stable interval and continue to present the real original frame. If frame-by-frame switching gains or correctness do not hold, use a stable deactivation/resumption interval with hysteresis and do not rebuild the swap chain every frame.

The actual SDK generation count, switch return value, and original frame progress are recorded separately; the actual output is not calculated by multiplying the number of engine Presents by 2. During recovery, the FG history is re-established according to the currently valid A/B input.

### 4.3 The original frame enhancement cannot be processed completely

This is when the expensive enhancement of part of the preview of the original frame is skipped. Use the main clock, completion time prediction and PTS to select candidates that will be presented at the moment to ensure that the screen content continues to cover the current playing position. The algorithm cannot simply "take the next frame of the file at a time", nor can it only process the first half of each second.

File decoding maintains encoding reference relationships and display PTS ordering. Decode normally first, and then discard output frames that no longer require enhancement; do not discard H.264/HEVC compressed packets at will, otherwise the reference frame may be damaged. The first version does not use rude pursuit of constantly seeking key frames. If the decoding itself is lower than the real-time rate for a long time, it cannot be solved by dropping frames before the GPU alone. "Insufficient decoding" must be listed separately, and the overall repair cannot be considered passed.

It is recommended to add up to 3 decoding candidates that hold references. The GPU continues to use the existing fixed command slots and strictly bounded result pool; the internal reference frames of the decoder are counted separately. The decoding owner can be a separate CPU worker, and all D3D/NGX calls still belong to the single GPU owner.`MediaFileSource::read()` To return a borrowed AVFrame, cross-calls must be cloned/refed and released with RAII, and dangling raw pointers cannot be put into the queue.

Frame selection rules:

1. The display window has passed and a more suitable candidate is available: Skip before uploading /color/SR/NR.
2. There is still time and it is expected to be completed: submit the necessary original frame processing, and then evaluate the optional FG.
3. It is found that it is expired after completion: when there is an updated ready screen, the old results are eliminated; when there is no updated result, the previous display is retained and the next opportunity to complete is selected. "All frames are expired so the screen is always black".
4. When the underspeed is fixed, try to form a uniform effective display interval. After the processing is restored, it will smoothly return to the full source frame rate without replaying the backlog of old pictures.

The source PTS, sequence number and duration remain true; it cannot be renumbered into continuous 15fps and then said to be undropped frames, nor can repeated held frames be counted as new processed/generated frames.

### 4.4 Timing history and frame reduction image quality

Skipping source frames changes the time span of motion estimation. SR/NR/flow/FG must see a consistent actual source sequence and PTS; motion input spanning two frames cannot be assigned a frame time.

In the first version, preview source frames are skipped and processed according to explicit historical breakpoints, the unified reset coordinator is reused, and the resource lease/fence is retained. When only the generation work is skipped and the original frame is continuous, press the existing `fgHistorySkipped_` Restore FG without rebuilding all enhancements. Soft history reset does not mean repeatedly destroying/creating Features.

Lasting for 30→15, the timing history may be lost frequently, reducing the NR/FG effect. Dynamic image quality and throughput verification must be included, not just sound. If you want to optimize to retain history under a stable sampling rhythm, you must additionally prove the true PTS span, flow matching and SDK behavior, and define it as a clear new sampling contract, and breakpoints cannot be ignored secretly.

## 5. Status and exception recovery

| status/event | Audio | Video & History |
| --- | --- | --- |
| Open/seek preheat | Bounded pre-filling, no playback before the first valid common anchor point | Clear old queue, reposition; handle negative starting audio PTS, B-frames and non-zero starting points |
| Steady state or underspeed of computing power | Continuous, ordinary GPU waiting cannot Stop/Reset | frame generation admission, timely frame selection, expiration elimination |
| User pause/resume | Explicit pause, resume re-establishes co-temporal relationship | Paused screenshots/single frames are still accurate; continuous playback of dropped frames is not applied |
| Setup rebuild | One-time bounded fade/resync available, report reason | Merge the latest settings; isolate the old revision; roll back to the existing version if it fails |
| resize/full screen/display mode | Ordinary short rearrangement does not stop the sound repeatedly; necessary resources are clearly recorded for reconstruction | Only invalidate necessary resources and history; prevent submission across old epochs |
| Audio endpoint failed | Real failure and recovery status, no false reporting of sound continuity | Freeze common clock or controlled recovery without unbounded advancement of stale audio clocks |
| Audio track ends first/no audio track | Properly switching monotonic clocks | Keep the end of the media and avoid audio EOS freezes |
| Device lost/source switching/PTS breakpoint | Clean and re-anchor | Cancel old tasks, wait for fence, and reset the entire history |

Currently, the first file audio starting point appears in the 4060 log. `-1.3ms`, the first original frame is not displayed until the file is switched. The cause and effect has not been confirmed. This round, the negative PTS/audio starting point is included in the startup regression. We cannot miss the first frame because we only repair the underspeed.

## 6. User visible status and diagnosis

Reuse the "real-time processing status" of the professional mode and only fill in the necessary information. There will be no major changes to the layout or a new row of parameter adjustment options in this round:

- Request output: For example, 120fps; actual source frame processing, valid generated frames, and rendering submission are displayed separately.
- Normal playback speed: According to actual measurement of media PTS/wall clock, for example 1.00×, do not use actual processing FPS/source FPS to directly pretend to be playback speed.
- Status: "Normal", "Insufficient frame generation budget", "Preview skipped frame", "Insufficient decoding", "Resynchronizing". Do not change the NR/image quality parameters selected by the user without authorization.
- Audio compensation, audio/video software deviation, skipped original frame/FG calculation, expiration number after calculation is completed. Present/SDK submission and actual screen refresh are still marked separately.

Ordinary logs are summarized every second, and status changes are immediately recorded and frequency limited: audio clock PTS, video PTS/coverage, synchronization target, reason for entering/exiting waiting, cumulative Stop/Reset, frame generation admission/recovery, high buffer level of each queue, input/setting/epoch and backend. There is already a batch mechanism along the log writing path, and the normal path does not force frame-by-frame disk flushing or pixel readback.

The diagnosis must be able to answer: how many original frames were counted, how many enhancements were skipped, how many valid frame generations were counted, how many expired results were wasted, whether the sound stopped, and whether the media time slowed down. Logs/originals do not enter Git.

## 7. Step-by-step construction and document placement

Each step completes the construction and related narrow testing before continuing, forming a closed product loop, without stacking large sections of core implementation into the test main.

| step | change | Main documents/drop points | complete evidence |
| --- | --- | --- | --- |
| P0 Evidence and New Contract | Synchronized real-time preview of frame skipping rules; added audio status events and deterministic underspeed use cases, failed to save 0.0.4 | AGENTS, current plan, FrameFlow indicators, AudioTimeline/LivePresentation test | The old code failed at 60→120 underspeed and 30→15 continuity use cases instead of modifying the old results |
| P1 clock decoupling | Independent steady-state audio advancement, explicit hold reason, file common anchor/endpoint recovery | WasapiAudioSink, AudioVideoContinuity, EngineController; necessary small clock strategy classes | Normal/light jitter audio does not stop; clear pause/seek is still correct |
| P2 video real-time closed loop | Bounded candidate/advance processing, selection by PTS, DLSS admission, expired result recycling, historical breakpoints | MediaFileSource, EngineController, LiveFgAdmission/LiveGpuScheduler, EnhanceGraph | Continuous under-speed media is still 1× and there is no backlog; NR-only under-speed is also covered |
| P3 XeSS and capture | SDK generates admission lag, capture software delay smoothing and breakpoint recovery | XessPresenter, VideoPresenter, CaptureAudioSession, CaptureCardSource | The two backends are run separately, and the synthetic/real card evidence is reported separately. |
| P4 status and full return | Professional status counting, lifecycle/export regression, user package front endpoint verification | PlayerMetrics/FrameFlowWindow, AppShell/Diagnostic UI, corresponding integration tests | New acceptance matrix completed; export integrity not reduced |

P1 cannot be delivered as "fixed" alone, otherwise the sound will just keep going and the video will lag further and further. P2 cannot just drop frames on the rendering side, it must prove that FG Evaluate or the original frame enhancement submission work has been reduced.

If you need to add policy switches, only retain the internal diagnostic A/B switch to compare with 0.0.4, do not default the old silence mode to user fallback, and do not add new scheduling parameters that users must understand. There is no requirement to change the version number, push to GitHub or replace the already released 0.0.4 in this round.

## 8. Acceptance Matrix

The following are all items to be executed after implementation; no new GPU or acoustic measurements were added when this plan was written. A single test can last up to 300 seconds, and 20–60 seconds of steady-state samples are recommended; the startup/explicit interaction window is separate from the steady-state, and failures are not erased.

| use case | must prove |
| --- | --- |
| 60fps→2X, capacity controlled to about 110 submissions/second | The sound speed is double the normal speed; when the budget is insufficient, priority is given to saving FG; the source PTS completely covers the real time and cannot reproduce the 55 original frames/second slow playback |
| 30fps original film, NR capacity is about 15 frames/second | The selected PTS covers the entire second, and the intervals are nearly even; the display is not only the first half second; the audio does not stop with the frame |
| 30/35ms alternation and ±10ms short fluctuation | 0 extra audio Stop/Reset/PCM underrun; no compensation jumps or frequent FG switches per frame occur |
| Sufficient→continuously insufficient→recovery, 60 seconds | During the underspeed period, the media advances normally and the queue is bounded; after recovery, it returns to the full frame without replaying the backlog; the log has clear reasons |
| NR underspeed with FG turned off, SR only, basic playback only | Don’t misattribute all problems to FG, measure real processing rather than theoretical counts |
| DLSS2X/3X/4X and XeSS2X | Independent admission/recovery/authentic generation verification; XeSS cannot use normal Present count x 2 as success |
| Pause seek, negative audio PTS, audio track EOS, no audio track/mute, endpoint recovery | No first frame deadlock, old PCM/old epoch pollution, time regression, EOS tail loss |
| Setting modification/failure rollback/resize/full screen/source switching | Bounded number of explicit resynchronizations, interpretable state, no dangling references or old frame flashbacks |
| Synthetic capture common input delay + software 30/35ms, 80/160/400ms steps | Compensation for common input delays is not repeated; small fluctuations are continuous, large steps are only controlled by one resynchronization; the queue does not grow |
| Real motion, text, scene switching and 15fps sampling | Historical reset/FG recovery without error across frames, severe flickering, old textures or false generation counts |
| NVENC H264/HEVC and image export | The original frame number/duration/audio track/last frame/cancel check passed; the export does not have any preview skip frame count |

Proposed quantitative threshold:

1. Excluding the user's explicit pause/seek/setup reconstruction/endpoint disconnection, the difference between the steady-state 30-second audio media progress and the wall clock does not exceed 100ms, and the audio additional Stop/Reset/underload is 0. You can't rely on looping silence, throwing out PCM, or sneaking the sound through.
2. The PTS actually presented after file frame selection continues to cover the main clock position and cannot be less than half of the media; the 15 pictures from 30→15 should be distributed throughout the second. Target 110 is a load use case and does not require exactly 110 pictures per second.
3. The software synchronization error uses the presentation time audio PTS to compare with the video PTS. capture If the audio and video PTS origins are different, first unify the origin according to the input mapping; after the origins are consistent, the compensation D cannot be subtracted again, otherwise the deduction will be repeated. The compensation amount and remaining synchronization error are listed. It is planned that P95 will not exceed `max(35ms, source frame interval + actual audio endpoint buffering time)`, reporting the maximum value, slope and observation point at the same time. The discrete error caused by keeping the picture until the next display is separately noted. The natural frame interval of 15fps cannot be disguised as a measurement accuracy of 1ms.
4. There are fixed upper limits for queues, candidate frames, and in-transit GPU resources; 60 seconds of continuous underrun must not produce latency/memory trends that increase over time. Specific clock uncertainty and sparse sampling are written in the report, not just the average value.
5. After the candidate source code is changed, execute the applicable `scripts/build.ps1`, integration tests and `scripts/gates/delivery.ps1`;Follow`run-short-test.ps1`External timeout. The existing export gate maintains the original judgment, and retains the old and new A/B evidence when updating the old "overload should stop sound" assertion based on the new preview semantics.

Do not write 4060 passed because the local machine passed 5070. 4060 should be re-verified by the user on the same 60fps file with the same settings; the logs should independently illustrate the true processing rate, media speed, audio stalling and frame skipping reasons. Physical speaker/screen synchronization and long-term live broadcast stability still need to be in separate columns and should not be replaced by software PTS.

## 9. Main risks and stopping conditions

- Low processing frame rate will cause the loss of short-term picture information. This is a trade-off between normal speed and fixed computing power; it cannot be promoted as "all frames are retained and image quality is completely unchanged".
- Frequent reset of the original frame may lose NR timing benefits, and FG re-warming may offset the savings; if this problem occurs, first fix the sampling rhythm and disable invalid generation, and the queue cannot be expanded infinitely.
- Insufficient decoding, audio source interruption, driver failure, and extremely long blocking of a GPU task are not guaranteed to be completely eliminated by this strategy; they must be diagnosed separately from normal underspeed.
- It does not accept new codes that only make the audio continuous while the video falls behind, nor does it accept small deviations but periodic silence. If the proposed synchronization threshold fails, the reason will be recorded and implemented, and the threshold will not be relaxed silently to make it pass.

Next task: P0 - Synchronize the real-time preview frame trade-off contract, add observable audio events and persistent underspeed regression to stabilize failure in 0.0.4; then complete P1/P2 as the same deliverable closed loop.
