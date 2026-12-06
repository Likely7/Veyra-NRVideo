# File preview overload lateness and delay caliber fix solution

Date: 2026-09-12. Status: Plan, not yet implemented. Baseline main/9383f3b, 0.0.5 released. The user requested a repair plan based on the 4060 log; in this round, only the code/log will be checked and recorded, and the product will not be changed, built, or released.

> Subsequent updates: The processing time of the main panel confirmed by the user and the additional display delay of the first item of details have been implemented separately, see `PROCESSING_METRICS_ICON_2026-09-12.md`. This solution predicts that scheduling modifications such as frame selection/expired original frame presentation have not yet been implemented.

## 1. Goal

Keep the existing audio continuous and media time at double speed, reduce the delay of the picture that can be avoided when the file enhanced preview is overloaded; let the panel distinguish the processing time, queuing, picture delay, and audio/video timeline deviation. You may not create "zero latency" by clearing counts, moving clocks, pausing sounds, dropping PCM, or automatically degrading user image quality.

Real-time capture/PS5 still does not have the input of future frames, and does not impose the file advance processing method. Export, picture and pause specified single frames are still processed completely, and the export check is not aggravated.

## 2. Existing evidence and boundaries

User file C:/Users/123/Desktop/veyra-app.log, 737320 bytes, last record 2026-09-12T06:26:34Z. RTX4060, 0.0.5 portable version; adjust the configuration multiple times, multiple file sessions, and do not mix the entire log.

14:25:13 (UTC+8), revision13: 
- extraDelayEstimateMs=62.649, pendingFrames=2. 
- decodeP95Ms=0.428, graphSubmitP95Ms=2.907, gpuReadyP95Ms=85.449, presentP95Ms=0.954. 
- SR P95=10.168, NR P95=17.370, Flow P95=0.909, FG=0. 
- previewSkipped accumulated 730; this is not 730 frames lost in one second.
- Nearby audio hold=false, recovery=false, lead sample 54.396/63.375/77.750ms.
- 14:26:24 revision14, panel 0.578ms, pendingFrames is also 2. Performance comparisons between different configurations cannot be made strictly under the same conditions, but it proves that "queue 2 frames" cannot directly convert a fixed delay.

P95 sources/windows are different and cannot be added or derived from gpuReadyP95 subtraction algorithm P95 for GPU queuing. decodeP95 only measures the current read call and does not prove that the complete decoding pipeline delay is 0.428ms. The audio lead uses the end point of the presented coverage interval, and the panel late uses the original frame PTS. The sampling time is also different, and the two are not required to be equal.

Clear code gaps:
1. RealtimePreviewScheduling.h's previewCandidateExpired only looks at now > pts+duration, not the estimated completion time. If the source frame has just caught up to the current time and then performs enhancement, it may still be late when completed.
2. The comment in the same file still states that "there is only one in-flight batch, and the completed original frame must be the latest"; the actual engine capacity is 2, the generated frame has an expiration judgment, and the completed original frame has no corresponding freshness selection.
3. File enhancementDelayEstimate is actually max(0, audio/mediaClock - presentedFramePTS), not the full enhancement cost or the strictly measured causal difference of on-off enhancements.
4. A soft history reset will be performed every time a frame is skipped; user logs are repeatedly reset=true. Breakpoint resets must currently be retained, and discontinuous history cannot be secretly reused to increase the count; the performance/image quality penalty must be factored into the prediction.

These proof strategies are insufficient to assert that all 60ms of 4060 can be eliminated. Source code review did not reproduce the user load.

## 3. P0: First explain the measurement clearly

Maintain the existing four algorithm cards, curve and bottom layout, without adding a new screen of numbers:
- Local video curve title: Picture Late · Average; Description: Relative to normal playback time, audio is a reference clock, not actual screen measurement.
- capture/PS5 reserved: Enhanced additional delay · Estimation; clear starting point is the actual decodedHost or capture callback respectively, insufficient baseline shows unmeasured.
- Details are displayed: original frame GPU execution, waiting for GPU completion after submission, waiting for rendering after GPU is ready, original frame lateness average/P95, deviation of audio relative to video coverage. The execution time overlaps with the CPU observation wait, and it is clear that they cannot be added directly.
- When enhancement is not turned on, do not force the real file delay to be written as 0: the actual picture delay is recorded; the definition of "additional enhancement delay is 0" is reserved separately in the corresponding estimate.
- Statistics bind session/revision and source frame identity. First frame, seek, set reconstruction, pause, and endpoint recovery are marked separately; if the curve is missing or broken, no need to add 0 points.
- The result compared to the current audio device clock is not a physical sound and picture difference; the actual output of WASAPI/display/speakers still requires additional measurements.

A sampling correlation log is used to record the main clock, source PTS/duration, expected readiness, submission, GPU readiness observation, Present return and discard reasons during frame selection. The normal state is summarized/sampled at most per second, and abnormal short circular trajectories are exported on demand; the complete log is not flushed frame by frame, and pixel readback or CPU fence waiting is not introduced.

## 4. P1: Select frames based on estimated completion time

Reuse existing single-GPU owners and bounded preview queues without creating new playback loops.

- Estimate the "completion cost of a new frame" from completed tasks of the same revision/size/backend, taking into account necessary color, optical flow, NR, SR, residual/output and soft reset costs; the optional FG cost is independent.
- The queued work is separated from its own execution. Use unfinished tasks and measured completion service times to predict candidate completion positions, and prohibit repeated addition of end-to-end waits and GPU execution.
- Candidate targets are selected based on the media time of the expected completion time; if the source frame display interval is expected to have passed and there are more suitable candidates, it will be skipped before uploading/enhancement, and frames covering the expected display time will be selected first.
- The file can be decoded normally in advance. What is skipped is the preview enhancement opportunity after decoding, keeping the compression reference chain, PTS/sequence number true; continuous seeking and frame tracking are not allowed.
- The prediction window has a hard upper limit and confidence/hysteresis. Start with limited warm-up before making major settings changes. You cannot rely on conservative P95 to keep jumping to the future. When the throughput is sufficient, it will still be presented frame by frame.
- The catch-up decoding loop limits the workload at a time and returns to presentation, seek, and stop processing regularly. Waiting, EOF, invalid duration, and repeated/non-monotonic PTS are handled according to the source contract.
- Do not expand the existing GPU task capacity/texture pool; holding frames across reads requires av_frame_ref/clone+RAII, and borrowed raw pointers cannot be retained.
- Audio does not add delay compensation based on this prediction. File advance processing arranges the picture around the audio clock to avoid two compensators chasing each other.

Prioritize FG before saving the original frame for enhancement; when 30fps can only handle 15fps, the output PTS should evenly cover the timeline, close to every other frame selection rather than the first half second of playback.

## 5. P2: Remove avoidable presentation of old results

First review the tasks and lease relationships of LiveGpuScheduler, and then expand:
- Among the two ready original frames, the old frame has passed the display interval and the new frame is in the allowed rendering window, directly select the updated result.
- The only available original frame cannot be unconditionally discarded due to "lateness", and subsequent frames that have not been completed by the GPU cannot be treated as displayable replacements; future PTS cannot be displayed in advance.
- The original frame/generated frame is presented in a monotonic PTS. When the old original frame is removed, its generated frame opportunity is also processed, and time regression or FG endpoint mismatch is prohibited.
- Skipping rendering does not mean saving already performed GPU work, which is counted separately; resources are still released after the actual GPU/consumer fence is safely completed.
- When there is no ready task, the last displayed texture is retained and the new frame rate is not faked. The last frame of EOF, paused viewing, and seek confirmation can still be completed.
- The adjustment needs to retain the "still occupied and prohibited from overwriting" protection of the output slot, so that old seek crashes are no longer introduced.

This can only reduce redundant old results, but cannot replace P1, nor does it guarantee that 60ms will be reduced to 0.

## 6. P3: Audio, FG and real-time source boundaries

- Existing continuous audio is retained; Stop/Reset is not called during normal load fluctuations, PCM is not lost, and media speed is not changed.
- FG budget uses modified admission deadlines, retaining hysteresis and limited recovery detection. Check whether 30 → 2X locks 30, XeSS starts and stops frequently, or 4X freezes for a while.
- Soft breakpoints continue to reset the necessary time history; uniform frame selection/reducing unnecessary chasing can reduce sudden resets, but does not cancel breakpoint protection.
- The capture/PS5 audio automatic compensation algorithm will not be changed in this round, and future frame pre-reading will not be applied to the live broadcast. If shared rendering selections affect live sources, latest frame behavior must be independently verified.
- No automatic switching of NR real-time/native files, SR targets or backends; overload status is still displayed faithfully.

## 7. Acceptance and delivery sequence

Before starting work, Git archives and isolates branches. Node 1 measures/displays, node 2 predicts and selects frames, node 3 is ready for selection and regression, each node updates this record, WORKLOG and saves it in Git.

Reproducible fault testing is prioritized:
- 60fps source, each source frame is stable at about 25–30ms. Processing cost: The old strategy can be reproduced late; the new strategy is expected to be more timely and evenly skip frames.
- 30fps source, approximately 66ms per frame: renders approximately 15fps but source PTS covers a real second and cannot be slowed down to half a second; audio is continuous.
- 60 → 120 only reaches about 110 render: audio does not wait for target FPS.
- 30/35ms fluctuations, short GPU spikes, cost increase/decrease and NR/SR sequence switching: prediction convergence, no long-term pursuit of the future, no periodic pauses.
- Normal 4K30 NR+2X, DLSS3X/4X, and XeSS2X do not degrade; there is no need to repeatedly restart the function to recover.
- No audio track, mute, early end of audio track, seek drag, pause single frame, EOF last frame, set transaction and endpoint recovery.
- The original frame/generated frame PTS does not regress; resource peaks and queues remain bounded; there is no additional PCM discarding/resetting, and no device errors.
- Capture/PS5 shared code returns; exporting frame numbers/timestamps/audio tracks inherits existing checks.

First use deterministic simulation verification of the production scheduling strategy, and then do the actual RTX5070 GPU and the user's 4060 A/B; the simulated load cannot pretend to be 4060 results. Steady-state window is taken after startup/warm-up of each configuration. Compare audio continuity, real/generated rendering rates, tardiness mean/P95, dropped frames distribution, GPU cost versus ready waits, not just panel numbers. If the new solution relies on significantly extra frame skipping to reduce lateness, it should be reported truthfully and evaluated whether it is worth it.

It is recommended to run a unified delivery gate after passing the partial inspection, and a single test should take ≤300 seconds. If there is no 4060 origin test, "4060 has been repaired" will not be written; if there is no physical measurement, "zero audio/video difference" will not be written. The specific lateness reduction threshold is first established by the deterministic load budget and the old version of A/B, and cannot be relaxed arbitrarily afterwards.

This solution does not require new SDK/runtime, does not release 0.0.6, and does not cover 0.0.5 assets. The only task in the next step is to implement P0 correlation measurement and establish an old version of reproducible overload samples, and then implement P1/P2.
