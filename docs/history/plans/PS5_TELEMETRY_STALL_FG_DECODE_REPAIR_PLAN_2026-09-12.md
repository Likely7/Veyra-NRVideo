# PS5 status panel, freeze frame, frame generation degradation and decoding switching repair solution

> Latest status: This round of code, construction and automatic regression have been completed; the original PS5 occasional freeze frame has not reappeared, and new recovery and hardware decoding are waiting for user acceptance of real connections. See [Acceptance Entrance](../reports/PS5_REPAIR_ACCEPTANCE_2026-09-12.md) and [evidence of execution](../reports/PS5_TELEMETRY_SCHEDULER_EXECUTION_2026-09-12.md). "Not yet under construction" below refers to the initial investigation time point and does not represent the current status.

Date: 2026-09-12; Baseline 30694da; Status: Investigation and plan, not yet under construction. This round of read-only code/log, save and ignore directory evidence and update documentation, no product code changes, no new GPU load running, no release. The user added: "The ui is OK, but the screen is stuck." Whether the sound/handle continues is unconfirmed.

## 1. Confirmed facts

### Panel statistics

Location: apps/veyra/ui/LiveStatusPanel.h, include/veyra/engine/FrameFlowWindow.h.

1. "Total software latency" is softwareLatencyMs, which is actually the one-second rolling sample average; "Total latency P95" is the 95th percentile of the classmate, updated every 250ms. Therefore, the difference between the screenshots of 32.0ms and 43.6ms is a normal statistical result, but the label does not make it clear, and users should not be allowed to compare the "total delay" of two unknown calibers.
2. The timing starting point of PS5 is Chiaki complete video sample callback arrival100ns, and the end point is the return of the corresponding original frame Present. Including post-callback queuing, decoding, enhancement, and rendering; excluding PS5 rendering encoding, previous network/framing, and screen scanning. The persistence of file advance processing cannot be directly interpreted as audio/video lagging behind.
3. The "processing output" is the GPU completion of the original frame + the valid generated frame; the latter may subsequently expire. Screenshot 76 = 59 original frames + 17 is effectively generated, which is not inconsistent with 59 presentations, but the large character 76 can easily be mistaken for the actual present frame rate.
4. The bottom bar of PS5 has been connected to remoteReceivedFps/remoteDecodedFps, but this panel still presses the capture flag to get captureFps, so the input shows 0: it is determined that the panel wiring is wrong.
5. "Fetching frames/decoding" measures the consumption time of Engine::read, and the actual FFmpeg decoding of PS5 is done by an independent owner. Most of the current numbers are just for fetching mailboxes and cannot represent the time taken for decoding.
6. CPU submission, GPU execution, and GPU ready waiting overlap; P95 in each stage is not the same frame. It is forbidden to add them together to get the total delay.

### frame generation: The principle of the old scheme is correct, the current implementation needs to be revised

Checked docs/REALTIME_AV_SCHEDULING_REPAIR_PLAN_2026-09-11.md (9885759, 5bc91cd implementation records), SOFTWARE_AV_SYNC_REPAIR and WORKLOG history.

The old solution requires continuous audio, double normal speed, and optional FG for priority saving. It is clear not to press "switch mode if FPS is lower than the target". Recovery must be included in the warm-up. Frequent switching will not make it slower. It does not require "permanently lock 30 if it is less than 60". Fix to preserve audio continuity without restoring old holdForVideo pauses.

Source code verification:

- LiveFgAdmission conducts comprehensive admission based on the deadline for generating PTS, completing P95 and 10ms grace. It is not a simple comparison of FPS.
- Each time EnhanceGraph jumps, fgHistorySkipped_ is set, and the next access is reset, out.hasGenerated=false. If the jump/allow is alternated, it will cost Evaluate to repeatedly warm up without effectively generating frames. This is an important feedback loop risk.
- After the generation is completed, there is still an expiration judgment, and the admission, warm-up, and A/B presentation timeline must be jointly checked; the expiration judgment cannot be directly deleted to increase the number, which will display old frames and increase delay.
- fileCompletion will mix different costs with FG, without FG, preheating, etc. Real-time liveCompletion has 500ms aging, and it still needs to be verified whether the recovery can continue to be successful; the conclusion of one backend/source cannot replace everything.
- fgBudgetLimited comes from the accumulated fgSkippedBeforeEval>0: once skipped once, "Insufficient budget" will always be displayed, which is not the current window status. This is a definite status caliber error.
- XeSS uses XessGenerationGate independently: source interval suppression for 12 consecutive times of lateness>1.5, and recovery for 60 consecutive lateness<0.5 intervals; hysteresis and recovery must be measured separately, without DLSS Evaluate logic.

Log evidence is saved in logs/ps5-telemetry-audit-20260912/veyra-app.log (ignored by Git), SHA256: 2E498C4C1681906972517A99030E972DD2BAA067A42F65914C39C2A704A0A26A.

The cumulative total at the end of session2/revision5/epoch16: 537 original frames presented; 537 FG candidates, 347 skipped before submission, 190 Evaluate, of which 95 were warmed up and 95 were effectively generated; only 19 were effectively generated and presented, and 76 were expired. The original frames of the last few windows are about 60fps, and the rendering is also about 60fps. Proving that the large amount of generated calculations that don't translate into rendering can't be attributed solely to the 5070's performance shortcomings. However, this section is input at 60fps, and the 30 → 60 described by the user needs to be reproduced with the same settings. It cannot be claimed that the complete root cause of the permanent lock 30 has been confirmed.

### Freeze frame: UI is alive, GPU deadlock cannot be concluded based on this

The log is UTC, and 18:10 corresponds to 02:10 the next day locally:

- Revision5 setting reconstruction occurred at 02:10:23, totaling 1691.889ms, creation 1432.729ms, destruction 239.140ms. This produces a noticeable pause, but then continues to output for 24–31 seconds, which cannot explain all subsequent freezes.
- In the last cycle, 02:10:31.804 is output, there are two audio-resets at 02:10:33.422, and statistics are closed only at 02:10:51.626. Subsequent GPU draining and resource release were normal, and no device-lost or FFmpeg errors were seen in this section.
- The closing count is 53 more source frames than the last cycle count; when the log stops, it does not mean that the screen stops immediately. Lack of independent reception/decoding/presentation of heartbeat and stop reasons, unable to distinguish between disconnection, waiting for IDR, thread blocking or user stop.
- The failure timeout of RemotePlaySessionSource without decoding output is currently 30 seconds, during which the last picture may be retained; telemetry will also expire when Engine stops advancing. The user confirms that the UI is operable, and the scope should be positioned to the video link, without the entire program crashing.

## 2. Panel layout and data contract

### Additional evidence: Users reproduce 4K30 native NR+DLSS2X

After the user reproduces this solution and provides parameters, the new log of the local machine has been read. The evidence is saved in logs/ps5-telemetry-audit-20260912/file4k30-native-nr-2x.log, SHA256 EE5C5302EFCA80013C85072002670A2E4DA49272D7925FF9C736F37F85611B3B.

- H264, 3840×2160, avgFps=30, software decoding threads=4. Initially real-time NR internal 1080p, then local 02:24:38.758 was changed to NR/flow/FG all 3840×2160; 02:24:40.134 applied revision4, DLSS multiplier2.
- End statistics of revision4: sourceAccepted689, realSubmitted690, realPresented689, FG candidate 690, rejected before submission 682, Evaluate8, warm-up 1, valid 7, generated presentation 0, valid generated expired 7. The original frame without preview is skipped. Statistics show that within this setting window, initial playback/cancellation results in a difference of 1 between submission and presentation, and all 690 frames cannot be treated as independent new media frames.
- Steady state is about 30 source frames and 30 renderings per second, and playbackSpeed is about 1.00. The performance is indeed that only the original frame is rendered, not just a UI error, nor is it caused by slow playback of the media.
- GPU NR P95 is about 21.6–22.2ms, the optical flow interval is about 6.3–6.6ms, the GPU ready waiting P95 is about 29–30ms, and the graph submission P95 is about 2ms; the FG stage retains about 2.58ms samples, but this window is only executed 8 times, which cannot be used as the measured cost of FG after that, let alone P95 in all stages can be added. The consumption of frame fetching is about 0.2ms and does not represent the complete decoding cost of the CPU.
- There is only 1 FG warm-up in this case, and the main problem is long-term access denial, not the 95 repeated warm-ups from the previous PS5 session. Two failure use cases must be retained.

Combined with the strong suspicion of the code: the file path is processed for one batch first, and then the PTS of the original frame of the batch is presented before proceeding to the next batch. The interval from A to B at 30fps is 33.33ms, and the frame generated in the middle of A/B should be presented at A+16.67ms; if A is displayed before B is processed, the existing readiness cost of about 30ms has exceeded the midpoint plus the 10ms grace. Initially, when there were no prediction samples, it was allowed 8 times, and all 7 valid results expired; after 8 completed samples, the admission was changed to long-term rejection, which is consistent with the log. It is still necessary to verify the starting anchor point and queuing contribution pair by clock/deadline trace, and it is not false to say that an independent reproduction experiment has been completed.

P1 must add a closed loop of "decoupling file preprocessing and presentation": process future file frames in advance according to the same media/audio clock, establish a strictly bounded GPU result queue, and cannot only pre-decode and still wait for A to be displayed before enhancing B. Safe reuse according to existing dual slot/lease/fence audit, without duplicating playback loops or infinite buffering. It is not solved by rewinding timestamps, slowing down the sound for a long time, increasing the audio delay indefinitely, or displaying expired frame interpolation. Turn on /seek to have a clear limited warm-up and continuous steady-state sound. This fix takes precedence over simply adjusting the admission threshold and hardware decoding access. The existing cost does not prove that it must reach 60, nor does it prove that the hardware can reach up to 30; it is necessary to schedule and post-test the actual sustained throughput.

The old solution §3.1 clearly requires a bounded advance processing window. The implementation here does not fully solve the situation of "the original frame is ready before the deadline, but the intermediate frame interpolation has already expired". This time it is recorded as a fix for the old scheduling gap; correct rules such as continuous audio are still retained.

Four groups of information: overview, link, PS5 source information, folding advanced diagnosis. The overview is fixed and visible, and the narrow panel is arranged vertically without crowding out terms.

### Overview

| Field | meaning |
| --- | --- |
| render submission | 59fps; clearly not a screen scan test. XeSS Confirmable number of commits using SDK only |
| request target | 60fps = source 30×2; PS5 transmission 60 does not equal game content 60 |
| Local screen delay | Average 32.0ms / P95 43.6ms, same row, same original frame group |
| Current status | Normal / Partial frame generation / Resume warm-up / Original frame underspeed / Waiting for video / Rebuilding |

PS5 subnote "Complete video frame received→Present return, excluding host and screen"; the file uses "Preview Resident". The one-second window is updated every 250ms. If there are no new samples, "Untested/Data Expired" will be displayed. If the old data is not kept, it will appear to be full time. P95 is explained with a hint as 95% of the valid samples do not exceed this value.

### Link time consumption

Display in real order: Queue after receiving → Decode → Pending after decoding → Upload/Color → SR → Optical Flow → NR → Residual → FG → Output/Presentation. Default average ms, P95 in details; separate shutdown, warm-up, and unmeasured, do not replace unmeasured with 0.

GPU execution/queue interval and CPU wait single column, overlap is noted. FG displays the entire batch cost and magnification; A/B waits using real time points and does not use fixed 1/f to fill in the table. Do not make a pseudo-exact additive waterfall chart and do not add all segmented P95s.

### PS5 streaming information

- Negotiate format/resolution/frame rate, request bitrate and measured Mbps.
- Receive complete video frame fps, decode fps, send enhanced fps, original frame rendering fps, generated frame rendering fps; the counts of each stage in the source code cannot be interchanged.
- Actual decoder/adapter/fallback reason; how long since the last video was received, decoded, and rendered; number of keyframes and requests to wait.
- Damaged/lost source frames, FEC recovery, receive queue discard, decode mailbox coverage are listed separately, default window increment, cumulative folding.
- Chiaki has session.rtt_us, but it is measured by Senkusha when the connection is established; failure may default to 1000us. There must be validity and time stamp. The default value cannot show "actual measurement 1ms", and the measurement during establishment cannot be called real-time ping.
- Real-time RTT must reuse the verified protocol samples; do not add high-frequency detection silently. RTT is not a one-way video delay. It cannot be directly ÷2 plus the local time consumption, which is called end-to-end.
- The framing time takes two time points: the earliest packet on the machine and the frame completion time. The existing complete sample callback has no starting point. There is no reliable simultaneous measurement for host rendering/encoding, one-way network, and display scanning. It shows "not directly measurable" and does not estimate a number to pretend to be a real test.

### Advanced diagnostics

GPU completed output, calculated but not displayed, skip before FG submission, warm-up, original frame preview skip, number of samples, command slot/queue high buffer level, reconstruction segmentation, audio buffer/compensation/software deviation. The home page does not display revision/epoch/fence. The window status is separated from the historical accumulation, and a permanent alarm cannot be caused by a dropped frame.

## 3. Construction sequence

### P0: Independent progress and freeze frame recovery

Network callback, decoding owner, GPU submission/completion, and Present success record the last time, sequence number, session/revision, error, and validity respectively; lightweight snapshots do not rely on the GPU to publish each frame. 1Hz summary and status change frequency limited output, no frame-by-frame refresh.

When there is no new screen, the stage prompt will be displayed for about 1 second, clearly distinguishing between pause/setup and rebuild. Stop packets, reference damaged/etc IDR, decoding no output, GPU fence does not advance, Present failure are tested separately; existing restricted IDR requests are reused. Error resources are recycled through the original unified life cycle, and the SDK thread cannot be killed or the texture released before the fence. There is an upper limit on the number of times of automatic reconnection/backoff, user stop priority, and no unlimited reconnection.

Specially check the cause of this double audio-reset; ordinary NR time-consuming fluctuations cannot be regarded as audio interruption. Whether the sound continues is currently unconfirmed.

### P1: Repair FG access - warm-up - closed loop

1. Record the number of admission/rejection/warm-up/valid/expired/presented windows, cutoff margin, prediction cost, A/B interval and queue age for each type to build a regression that can fail.
2. Unpack the original frame, add FG, and restore warm-up costs; retain valid samples by backend/size/revision to avoid mixing costs and obsolete P95 self-suppression.
3. Explicit running/underspeed/limited recovery detection status; recovery requires continuous preheating plus at least one opportunity to produce a valid frame. Preheating cannot be allowed once and rejected next time. The deadline and queue upper limit are retained, and Evaluate cannot be forced unconditionally.
4. When the capacity is about 50-55, 30 → 60 allows to stabilize part of the FG, and does not only output 30 for the entire section because it is less than 60; if the margin is indeed not enough to warm up, the original frame can be temporarily used, but the reason must be explained and restored after the load is reduced, and the gear cannot be locked permanently.
5. XeSS independently accepts SDK start and stop, actual counting, and hysteresis recovery. It is not possible to create effective output using the number of Present times × magnification.
6. The audio maintains 1× continuity, true PTS, and uniform preview frame skipping; it does not restore stopped audio, does not silently change NR/SR image quality, and does not relax the expiration window to change to better-looking numbers. The user setting 2X will not be overwritten, and the actual achieved amount will be listed separately.

### P2: Panel and PS5 data access

FrameFlowMetrics/RemotePlay snapshot first defines the unit, window, frame group, validity, and clock, and then connects LiveStatusPanel and TelemetryWindow to share the formatting contract. The actual decoding time is sampled at the call point of FFmpeg; B frames/single packet multiple frames correspond to the correct frameID. Chiaki variable data is safely exported by the owner and is not read naked across threads by the UI.

### P3: software decoding / hardware decoding optional

It is recommended to "automatic (prioritize hardware decoding)/hardware decoding/software decoding", the request is separated from the actual path. If automatic initialization fails, software decoding fallback can be specified once; if hardware decoding fails, you will be prompted to select software decoding, and hardware decoding will not be displayed. Switch to restart decoding, wait for key frames and reset history. You cannot switch frame by frame.

Reuse the existing FFmpegVideoDecoder::openD3D12VA and MediaFileSource hardware decoding foundation to adapt to PS5 Annex-B input; do not copy the second set of playback loops. RemotePlaySource's current CPU format check, clone, and output queue cannot directly accommodate D3D12VA frames. They must also adapt to GPU resource references, fences, and life cycles, otherwise they are just invalid switches.

Use the same adapter texture to enter EnhanceGraph to avoid hardware decoding and then download to the CPU before uploading. The video decoding queue and enhancement queue are synchronized with the GPU, without the CPU waiting for each frame, and without blocking the audio/handler. Keep PS5 display curve, range/matrix/transfer, software and hardware same code stream verification color and PTS.

Software decoding does put decoding on the CPU, but it cannot count NR/SR/FG for the GPU. NVDEC is an independent video engine and still shares resources such as memory bandwidth and power consumption; therefore, "software decoding must be selected to enhance GPU usage" is not true. software decoding also has CPU consumption and upload costs. Determined by CPU, Video Decode, 3D/Compute, Copy, video memory, effective rendering and local resident A/B, you cannot just compare a total GPU percentage.

NVIDIA original information: https://docs.nvidia.com/video-technologies/video-codec-sdk/13.0/nvdec-video-decoder-api-prog-guide/index.html. This data proves the nature of the dedicated engine, but does not prove that this software will definitely reduce the number of ms. No new SDK/runtime distribution will be added this time.

## 4. Acceptance and archiving

Single test <=300 seconds, normal 30-60 seconds; P0/P1/P2/P3 large nodes local Git and WORKLOG, no push/release.

| scene | Pass the threshold |
| --- | --- |
| 30 → 2X, sufficient → about 50/55 capacity → recovery | No permanent shutdown due to less than 60; distinguish between calculation completed/present; no preheating oscillation, recovery progress |
| 60→2X about 110 capacity; 30 original frames can only process 15 | Audio 1× does not increase Stop/PCM discard; PTS covers the entire time period; delay/queue is bounded |
| DLSS2X/3X/4X, XeSS2X | Each actually calls/generates/presents evidence and does not replace each other. |
| PS5/Files/capture | The data comes from the correct source; the PS5 input is no longer 0; the email address is not pretended to be decoded |
| Mean/P95 Deterministic Fixture | Known samples get the expected quantile value; classmates are in the same group; expire after stopping; do not add overlapping stages |
| Stop package/bad reference/IDR/change parameters/pause/resize | Stages can be positioned, prompts are accurate and real-time, recovery is limited and can be canceled, and there are no dangling resources. |
| H264/H265 software hardware decoding same clip | Actual hardware frame and fence evidence, color/PTS/reference are correct; actual comparison of each engine and latency |
| UI and old player/export | Key indicators can be understood on the homepage; narrow panels do not truncate; export does not inherit preview frame skipping |

Source code evidence, log evidence, speculation, and user acceptance are reported separately. This time, it will not be claimed that the root cause of the freeze has been determined, that 30→60 has been repaired, or that hardware decoding has been connected. It will not extend the previous "test without problems" to the new problem of this round that has been passed.

The next only task: P0 supplements the independent video progress and FG decision-making evidence. First, reproduce and repair the generation calculation but almost no generation rendering, and then advance the panel and decoding switching.
