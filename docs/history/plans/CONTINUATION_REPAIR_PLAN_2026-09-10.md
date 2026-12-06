# Backend switching, real frame rate, link delay and audio/video synchronization continue to fix the solution

> 2026-09-11 The latest user closing decisions take precedence over the old scope of this article: FRUC is completely removed; AMD NR is shelved; performance/UI remains current; real card/audio/video synchronization is subject to user acceptance; release is suspended. The construction and regression of FRUC and timing diagnosis software gaps have been completed. For details, see [Ending Evidence](../reports/FRUC_REMOVAL_AND_DIAGNOSTICS_2026-09-11.md). The FRUC repair, AMD access and old next steps below are only historical plans, not continuing authorization.

Date: 2026-09-10. Status: The plan has been written and is to be implemented; this article does not mean that the following functions have been fixed. Code baseline:`be00e27`. 

This round corresponds to the five questions raised by users and takes over the FRUC reset, GPU scheduling and timing tasks that were not completed in the previous round. The current execution entry is this article, the latest user instructions and [WORKLOG](../../WORKLOG.md). Old loops, control hashes, and phase queuing no longer take effect; a single test is up to 300 seconds, not five minutes cumulative for all tests.

## 1. Why not all the last round was completed?

Completed in the last round were DLSS capture pre-submit skip, frame stream ledger, and partial lifecycle fixes. It was necessary to withdraw the FRUC synchronization candidate after it failed, but then ended up with partial results, without completing the original plan S3/S4, and without solving the complete operational closed loop on the user side. This is an incomplete delivery and cannot be replaced by a joint short test pass.

There are already verifications and there are coverage gaps:

- The successful call of the XeSS independent GPU use case does not prove that the options on the professional page are visible, clickable, and can be switched in real time. The return of the four pop-up selectors to a generic UI also doesn't justify this specific entry into XeSS.
- The successful execution of AMD FidelityFX optical flow does not prove that AMD NR is connected. There is currently no AMD NR provider and cannot be said to support AMD DLSS5.
- The correct source frame completion count does not mean that the user wants to see the processing output FPS that contains valid frame generation.
- FRUC Normal playback passes and does not override known failed post-reset pixel checks.
- The old handover page has not kept up with implementation and still refers to the added XeSS and SR goals as research phases. This round synchronizes the current entry, and old records are only retained for historical purposes.

Each subsequent completion must meet the following requirements at the same time: the user can operate, the request is indeed effective, the real data can be verified, and the abnormal status is visible. Any missing items will continue to be listed as incomplete.

## 2. Current facts and positioning

| User issues | Source code verification results | Conclusion of this round |
| --- | --- | --- |
| XeSS FG not found | `SettingsWindow.cpp` Created ID 208 with DLSS/FRUC/XeSS; but selector with y=8 overlaps with title 1103 with y=12, height 30 | Confirmed layout rectangle conflict; UI verification still needs to be run for complete coverage and click hits |
| AMD / NVIDIA NR cannot be selected separately | `EnhancementSettings.h` Only NR switches, parameters, size strategies; none `NrBackend`. `OpticalFlowBackend::AmdFidelityFx` Only controls optical flow | Real NR provider access and switching transactions are required, and you cannot just add buttons. |
| FPS does not match actual output | `EngineController::snapshot()` use `processingRate_` cover `s.fps`, the completion event comes from `resolveGeneration`, only counts true source frames; Generate/Present already counts additionally | The input FPS is not directly filled into the processing FPS, but the final processing output is not counted; the completion of the observation is also affected by the advancement of the rendering worker. |
| Insufficient information in real-time status area | `WorkspaceChrome.h` Fixed picture NR ring and source frame processing, other indicators are scattered in `TelemetryWindow.cpp` | Change to a centralized and compact real-time status area, using the same indicator snapshot |
| Audio/video is out of sync after processing | `CaptureCardSource.cpp` Use DirectShow `RenderStream(...Audio..., nullptr, nullptr)` Automatically connect to audio renderer; video uses independent GPU/FG/Present | Capture has no controllable PCM delay queue and co-presentation clock, and has an audio-first, video-later structure. |

The native official SDK 3.0.2 for XeSS is available at `xefg_swapchain.h` Will `framesPresented` Defined as "Number of frames sent to be presented during the last call." Current `XessPresenter::afterPresent()` Accumulate this value. It is the number of renders reported by the SDK, not the number of frame-by-frame GPU completions or screen scans measured by the app.

File playback already exists `AudioPipeline`, WASAPI `AudioRenderer` Along with the audio master clock, the capture pass-through problem cannot be pushed down together. Need to check the first buffer and `IAudioClock` Anchors, pauses/seeks, underruns, and co-promoting during sustained GPU overload.

## 3. Backend switch and switching contract

### 3.1 Professional mode control

Enhancement pages are arranged by independent meaning:

1. NR boost switch.
2. NR implementation:`NVIDIA NR` / `AMD NR (experimental)`. 
3. NR processing size: real-time file / native file, only the modes actually supported by the current provider are listed.
4. Super resolution switch, algorithm and 2K/4K/8K targets, maintaining existing functionality.
5. Parameters and protection areas actually supported by the current NR provider.

frame generation pages are arranged in fixed rows: page title,`frame generation method`, backend selector, magnification,`motion estimation`, Optical flow backend and its parameters and content rhythm. DLSS / FRUC / XeSS must be toggled in independently visible positions; XeSS is currently preview 2X, no fake 3X/4X is provided.

Revise `SettingsWindow.cpp` The local layout table cancels the fragile way of repeatedly shifting the y coordinate when adding controls to this page. Distinguish between combo folding visual height and drop-down list height, use the same set of row heights to calculate layout, scroll range and hit area. Keep the existing frosted glass and self-drawn selectors; the mouse wheel only scrolls the page and does not change the parameters. The name is retained and the reason is displayed when the option is unavailable. It cannot be hidden directly.

`NVIDIA NR` It is the current experimental Feature 18 path with a fixed identity, and does not rename the "original version" to the official public SDK integration.`AMD NR (experimental)` Is another network execution implementation, neither AMD Optical Flow nor NVIDIA drop-down name change.

### 3.2 Configure transactions

Add in sharing settings `NrBackend`, inherit the existing desired/applied revision, verification, default migration and failure rollback. NR switches, providers, internal dimensions, optical flow and FG are kept separately. Old presets default to the current NVIDIA path; unknown enumerations reject or explicitly migrate, and cannot index out of bounds.

Provided uniformly to the UI `requested / applied / capability / reason`, the backend status at least distinguishes between shutdown, switching, warm-up, running, unavailable, and failure. Only after successful initialization and valid output from the corresponding provider is obtained, "Run" can be displayed. The SDK DLL exists or the configuration write was not successful enough.

Switch commits on source frame boundaries, cancels old asynchronous work, waits for consumer fences of used resources, advances epochs, and resets uniformly. Creation fails retaining last available session, UI states that request was not applied; cannot silently continue NVIDIA/DLSS after user selects AMD/XeSS and shows switched. Replacing the physical adapter requires restarting the device and cannot be disguised as seamless provider switching for the same device.

XeSS involves proxy swap chains and XeLL, verifying resource release and reconstruction of DLSS -> FRUC -> XeSS -> Shutdown -> DLSS. Rendering results are only counted once, and old SDK generation counts cannot remain when the switch is turned off. XeSS does not support exporting; explicit preview capability boundaries are preserved.

### 3.3 AMD NR body

Undertake [AMD NR Research Program](SR_TARGETS_AMD_NR_PLAN_2026-09-10.md) a fixed source. The preferred candidate is still MIT D3D12/HLSL network core, fixed submission `628620a74f3fcd3b5081620bd86308f57fc210a3`. This round did not reconnect the network to audit the upstream, and did not treat old research as new actual measurements.

Implement closed loop:

1. Review fixed commits, licenses, minimal dependencies, and native compilation conditions. Only reuse the network core and retain attribution; do not load the ReShade add-on, do not put the SDK, models, weights or dumps into source code Git.
2. Query SM6.10, D3D12 linear algebra, required FP8/FP16 type and matrix shape on the actual device, and verify the corresponding PSO creation. Based on capabilities and results, it cannot be judged solely by GPU brand.
3. Independent implementation `AmdNativeNrBackend`, encapsulates network creation, recording, completion resources and reset; the priority is the same as device/queue. Isolated workers are used only when different Agility environments are needed, and resources and requests are bounded.
4. According to existing research, the 1920x1080 internal network and 1920x1152 padding are first supported; the network is fully executed, and the time history, color encode/decode and output change with the input are checked. Parity cannot be superimposed twice by default, nor can normal sharpening or original image be passed back as NR.
5. access sharing `EnhanceGraph` For the NR node, continue SR -> NR -> FG. The current frame, motion, size, epoch, and resource fence are consistent; parameters expose only those parts of the network that are empirically supported.
6. Users can choose AMD implementation; specific reasons are given for actual unsupported hardware/mode. When this candidate cannot yet fulfill native 4K/8K NR, it must display the actual internal 1080 size and cannot silently pretend to be in native mode. Image and video exports follow existing native policies and checks, and AMD combinations that fail are explicitly unavailable.
7. Complete network and product path verification on the appropriate target AMD GPU, recording adapter LUID, complete execution, GPU time, peak memory, same-image comparison, and continuous frame reset. Only when these passes are AMD NR features complete.

The existing native evidence is RTX5070 and Ryzen9700X core display, not the RX9070XT verified by upstream. If there is no target hardware execution, it will be clear that "AMD real machine has not been verified". Gray selectors and capability rejections are just interaction/error handling done and do not replace steps 3 to 7.

ZLUDA remains an offline technology candidate; it does not connect frame-by-frame CPU synchronization or black graph paths to the default real-time graph. The HIP binary route follows the checked restrictions and does not assume that the outer MIT grants it repackaging rights. Existing Runtime Pack authorizations do not automatically cover new models/runtimes; the release scope will not be expanded this time.

## 4. Actual frame rate statistics

### 4.1 Indicator definition

| UI name | Statistical events | Not allowed substitution |
| --- | --- | --- |
| Processing Output FPS, Primary Value | Real output frame completed in the last second + effectively generated output frame, with deduplication; both parts must be GPU-ready | Enter the FPS multiplier, CPU submission, Evaluate times, repeat/invalid/warm-up frames |
| Source Frame Processing FPS | Real source frame output completed | capture callback or file nominal FPS |
| Effective frame generation FPS | DLSS/FRUC actual valid and GPU completed intermediate output | Request magnification, number of candidates, only API success |
| Render Submit FPS | The real/generated frame events that are actually successfully fed into the rendering, retaining components respectively | Monitor refresh rate, theoretical target FPS, failed Present |
| capture input FPS | capture callback actual arrival event; nominal mode single column | Fixed equipment parameters are directly used as actual measurements |
| XeSS Submit FPS (SDK) | Each Present corresponds to `framesPresented`, only accumulate once by present ID and window | GPU completion rate or screen scan rate of this application |

"Processing output" reflects how much has been calculated, and "presentation and submission" reflects how much has been sent. Valid generated frames that have been completed but later expired belong to calculations that have been done and must enter the expired/unrendered statistics at the same time; high output numbers cannot cover up low rendering. The presentation submission value and overload status are always kept next to the page's main value.

The generated frames of XeSS are inside the SDK proxy exchange chain, and there is currently no frame-by-frame output fence that this application can read independently. Home location changed to explicit when XeSS is enabled `Output submission FPS (XeSS SDK)`, and the source frame processing FPS is retained;`Total processing output`Displays are not independently measurable. You can't mix the two calibers into an unlabeled "real-time FPS". Measurement will be expanded when new trusted completion events are added in the future.

### 4.2 Data implementation

- Expand `FrameFlowWindow` and `FrameMetrics`, all events carry session, applied revision, epoch, source sequence, batch, real/generated index and related fences. Completion, cancellation, expiration, and submission are each counted once.
- Unify the sampling clock and window width to avoid adding FPS from two different starting points. In the last 1 second event window, the UI is refreshed every 250ms; when the window is not full, it indicates that sampling is in progress. Reserves capacity to support 1000fps, no limit to 60.
- GPU-ready observations are uncoupled from rendering waits: you cannot wait until the scheduled rendering time of a generated frame to record the completion of the previous batch. Reuse non-blocking fence checks with the existing waiting mechanism without adding busy polling or CPU waiting per frame.
- Fence polling is the time when the host observes the completion and cannot be disguised as the precise completion time of the GPU. Record observation lag; if the GPU phase takes longer, use timestamp. After the state machine is modified, check whether the burst count comes from polling being blocked.
- The session/settings switch clears the window, and old transactions cannot be mixed with new settings; the window boundaries and preheating status are clear during epoch reset. High-frequency Drop cannot allow the UI to continuously extrapolate extremely short windows to high FPS; if there are insufficient samples, sampling will be displayed and the dropped frames count will be retained.
- pause/stop returns to zero within one second. A single processing of the image displays the time taken for a single frame, and does not display the FPS of continuous playback; no sample, stage closed, failure unmeasured, and valid 0 are expressed respectively.
- clean up `PlayerSnapshot::fps` Ambiguous naming and internal old average value assignment; the bottom column, status area, diagnostic window and log consumption are the same snapshot, and cannot be counted separately.

The example is only for acceptance arithmetic: 60 real outputs + 40 valid generated outputs, the processing output should be displayed as 100; among them only 30 generated outputs are sent for rendering, the corresponding rendering is up to 90, and 240 cannot be displayed. This example is not a measured value of the current software.

## 5. Total delay and sub-link timing

### 5.1 Measurable bounds on total delay

The main indicator is named `total software delay`. capture The real frame uses the time difference between the frame callback entering this process and the return of the corresponding Present. Synchronous display measurement boundaries; it does not include the capture card hardware front-end that can accurately restore, nor does it equal HDMI to screen lighting delay.

There is no separate capture callback for generating frames. Record the parent frame A/B, generated PTS, and B arrival to delivery time, and calculate its timeline age according to the effective source PTS to QPC mapping; you must not directly use B's arrival to pretend to be the complete age of the generated frame. When the mapping cannot be established, Untested is displayed and cannot be fixed. `1/f` Alternative lookahead.

File mode display `software residence time`(The frame enters processing until Present returns) and `PTS is late`(relative to the audio master clock), not calling the decoding prefetch dwell all interactive delay. Non-real-time exports continue to use the throughput/progress caliber.

XeSS's measurable total latency endpoint is agent Present return; SDK internal render queuing and actual scanning are unknown if not publicly measured. Don't treat this moment as already on-screen.

### 5.2 Stages and Statistics

| Stage | Measurement method |
| --- | --- |
| capture wait/decode | Callback, read/decode start and end QPC; hardware decoding GPU time consuming will be reported only with independent support |
| GPU slot/CPU submission | Slot lease and submit boundary QPC, waiting times, in-flight peak value |
| Input color, SR, optical flow, NR, residual synthesis | Existing D3D12 GPU timestamp, bound to the current frame identity |
| FG | Each subframe and the entire batch interval of DLSS; the actual execution completion interval with evidence of FRUC; the internal time consumption of XeSS is unknown if it is not available |
| Output conversion / blit | Relevant GPU timestamps are not omitted or included in color items twice. |
| GPU ready waiting | Submit/observe and consumer wait are separated, and GPU execution time is not called |
| frame generation waits for the next source frame | The relationship between the actual arrival of A/B and PTS, the single-column algorithm waiting and the configured lookahead number |
| Present / Present | Deadline waiting and API calls are timed separately |
| reset/rebuild | Record emptying, destruction, creation, warm-up and recovery of the first effective output time by reason |

The total delay is obtained directly from the first and last moments of the same frame and is not calculated by adding the above lines. The CPU/GPU stages may overlap, and multiple queue timestamps must be checked for frequency and calibration; the sum of each P95 is not equal to the total delay P95. Closed, pending, and untestable cannot all display 0ms.

The status area displays the average value of the last second and the total delay P95 by default, and the details list the number of samples and P95 of each stage. The aggregation comes from the same window and the same applied configuration; expired samples are not used as the current real-time values. Frame-by-frame diagnosis uses a fixed-capacity ring (initial value 8192, overflow count), and is summarized every second; errors are recorded immediately. Does not increase normal video pixel readback.

## 6. Real-time processing of status area layout

Modify the existing area in the screenshot without opening a new diagnostic window that must be found manually. Delete the fixed 16.7ms NR ring that occupies a large area, and use NR as a link that takes one line.

Structural representation,`--`They are all layout occupancies, not measurement results:

```text
Real-time processing status running/warming/overloading
Processing output -- fps Total software latency -- ms
Render submission -- fps Total latency P95 -- ms
Source frame generation -- fps valid frame generation -- fps
capture input -- fps dropped frames / expired -- / --
------------------------------------------------
capture/decode -- ms slot wait -- ms
Color conversion -- ms super resolution SR -- ms
Optical flow -- ms NR -- ms
Residual/synthetic -- ms frame generation FG -- ms
Output conversion -- ms Render wait -- ms
Present -- ms audio/video Deviation -- ms
------------------------------------------------
NR realization + actual internal dimensions / SR target / FG method and magnification
Audio synchronization status / current compensation amount / reason for unavailability
```

When file input, FG is closed, XeSS, or there is no audio track, the line name and status corresponding to the above definition are used. Input FPS is for auxiliary purposes only, primary values always have clear processing or SDK output meaning. The bottom column also changes the caliber simultaneously, instead of calling processing in one position and input value in another position.

Layout implementation constraints:

- Adjustment `ChromeLayout` and `AppShell` The boundaries of the status area, parameter area, and playback bar are reserved. You cannot just continue to draw words at the current fixed height.
- 296 to 420 logical pixel sidebars use compact two-column indicators; narrow windows are reorganized by entire row. The short window can scroll the status details, and the main value and total delay remain visible; the video and playback bar are not blocked, and the daily mode is kept simple.
- Use a fixed-width area for numbers. The main value font size is about 18 to 22, and the stage font size is about 11 to 12; decimal changes will not cause layout jitter. Long backend names are wrapped and important unavailability reasons are not truncated.
- Retain the existing real frosted glass, transparent text and self-drawn controls; only refresh the changed area to avoid whitening the entire window and flickering of the native background.
- UI acceptance must cover 100%/150%/200% DPI, minimum window, maximize, drag to zoom, professional expansion, scrolling, full screen entry and exit, and selector popup.

## 7. Audio/video synchronization repair

Misalignments such as "audio in Veyra plays first and picture post-processing is completed" can be fixed by arranging sound playback according to the same media timeline. It doesn't eliminate the NR computation and FG waiting costs, nor does it delay the sound played by the PS5/TV/external headset bypassing the Veyra.

### 7.1 capture audio

1. Change automatic audio renderer pass-through to controlled audio reception, prioritize reusing the existing DirectShow native sink mode, and obtain the negotiated PCM format, sample PTS, duration, and discontinuity. The callback only writes bounded PCM rings and does not perform GPU work or block waiting.
2. Clarify the mapping of DirectShow reference clock and audio/video sample PTS to QPC. The new renderer cannot unintentionally change the graph clock and cause the video callback rhythm to drift. When the device PTS is missing or the clocks are inconsistent, an estimation mark is given and accurate synchronization cannot be reported.
3. Extract the reusable part of the existing WASAPI sink and use a small-scale PCM source interface to access files and capture; the second set of players is not copied. Format conversion/resampling is done only once, retaining volume, mute, and device selection.
4. Estimate the audio target playback time from the actual rendering progress of the corresponding video PTS, combined with `IAudioClock`,The current padding and device delay determine when,the PCM is submitted. FG uses generated PTS to participate in the timeline and does not add the entire NR time consumption, total delay and lookahead three times.
5. The automatic compensation is initially set from 0 to 250ms, and the default is automatic; the PCM ring capacity covers the compensation and small jitter, but there is a hard upper limit. When the queue is full, it is clearly reported and re-anchored according to the capture recovery strategy, and the backlog cannot be unlimited. The actual queue volume, device queue volume and total compensation are respectively visible.
6. Small deviations are corrected for clock drift with bounded smoothing/slow resampling; mutations are flushed at controllable boundaries, short faded in and out, and re-anchored to avoid popping or frequently pulling the pitch as soon as the NR quality is changed. Don’t chase a continuously overloaded video stream by growing your audio queue.
7. Settings offer Auto/Manual/Off. The manual offset is initially set from -250 to +250ms in 1ms steps. Positive values indicate that the sound is later, while negative values only reduce the available delay; sounds that have not yet arrived cannot be advanced, and the actual clamping value is displayed. The scroll wheel does not modify the offset.
8. The reason why the display cannot be fully aligned is when the GPU is continuously overloaded, the audio is already behind the video, or the compensation limit is reached. By default, the upper limit of two video batches is not increased; larger video compensation must have an explicit mode and cannot be added to the queue secretly.

`audio/video deviation`Calculated by subtracting the video presentation PTS from the estimated playing audio PTS at the same host time, a positive value is defined as sound leading. There are still unknown scan delay timestamps on the rendering side that are software estimates. The time already included in the device buffer is no longer compensated repeatedly.

### 7.2 File playback

- Keep the audio master clock and source PTS; decoding prefetch 500ms is not equal to 500ms artificial auditory delay. Do not directly delete the buffer to pursue low latency on the surface.
- Check the order of filling in the first batch of real PCM, starting WASAPI and establishing a valid clock anchor. The clock must be in an invalid state when it is not started or the device reports an error, and the default 0 cannot be used as the trusted media time.
- When pause/resume, seek, EOF, changing audio devices or switching backends, the audio and video are uniformly paused, cached, re-anchored and resumed. Old audio cannot be played after canceling the old epoch.
- Temporary underloading allows a bounded joint rebuffer; if the current image quality continues to be lower than the real-time speed, it is clearly prompted that the current combination cannot be played in real time, and the joint pause or waiting for the user to adjust the file is maintained. The audio cannot continue to advance and the video cannot catch up for a long time.
- File playback and export do not silently drop real source frames for frame chasing, do not change PTS, and do not write preview audio compensation to the exported audio track timeline. Exported integrity code maintains the status quo with existing checks.

### 7.3 Synchronous acceptance

First tested with synthetic material with known PTS flash/beep and media clock with injectable delay, covering 0/20/60/120ms video delay, jitter, 60 transfer 30 processing, backend switching, pause/seek, audio device loss and compensation cap.

Internal goal: When processing scenarios that can continue to be real-time and the clock is valid, the software estimates the absolute value of the A/V deviation P95 to not exceed 30ms after convergence; re-converge within two seconds after changing the configuration, and cannot continue to drift or unbounded queuing. This value is a target for acceptance, not an existing measurement. For the first time, I took a short test of 120 seconds, and the individual items still did not exceed 300 seconds.

Internal timing passes do not certify external auditory/screen sync passes. It is then up to the user to check the actual card; if performing loopback recording or screen capture diagnosis, indicate its own delay boundary and do not treat it as a high-speed camera photon measurement.

## 8. Legacy scheduling and FRUC repairs from the previous round

### 8.1 FRUC must take pixel repair as a passing condition

Continue to use [Last round implementation record](../reports/SCHEDULER_REPAIR_IMPLEMENTATION_2026-09-10.md) Evidence of failure: after reset, the first pair may return to the last real frame, and the second pair may return to the previous pair of interpolations. diagnostic `cuCtxSynchronize` The D3D11 completion notification passed 6 epochs, but the pure GPU completion candidates did not pass and were eventually withdrawn.

The next step is to establish input writing -> CUDA/D3D11 mapping -> FRUC execution -> output visible -> step-by-step resource and fence evidence of D3D12 consumption. Each step must point to the same resource, generation and producer completion conditions, focusing on checking the context/stream of the actual operation of the SDK, the shared resource mapping life cycle and old output reuse.

Reappear first `--reset-pixels`, again changing a synchronization point; diagnostic readback is for testing only. Production paths must not take every frame `cuCtxSynchronize`, CPU fence wait or increase the timeout to cover up errors. The lightweight reseed must compare the color/displacement/PTS with the fresh worker; the fresh worker itself must also pass the pixel check and cannot be correct by default.

Only reconnect to FRUC admission after the reset pixel and recovery time have passed. The closed loop of Skip -> Recovery -> Valid Generation must be checked to avoid repeated rebuilding that will always warm up and the valid generation will always be 0. On failure, the last available path and clearly known limitations are retained, and the FRUC project cannot be marked as complete.

### 8.2 Complete Scheduling and Proven Performance Waste

- Complete old S3: single GPU owner advances submit, fence-ready, deadline and present; UI and callbacks only issue commands. Unable to wait for future PTS within the lock, stalling GPU-ready statistics and new source reads.
- Capture real source frame coalesce occurs before expensive SR/NR submission, only consumes the latest frames that are still valuable; intentionally 60->30 sampling is separated from mailbox dropped frames, and the history is reset correctly. File/Export does not use this elimination rule.
- Keep mailbox=1, present active+queued<=2, and existing bounded texture/command slot; submitted GPU work cannot be revoked, and its lease will be reused after the consumer fence.
- Complete the remaining reset time, frame-by-frame fixed loop and ready observations of the old S1 for use by the indicators of this plan.
- The old S4 makes decisions one by one based on new evidence: only merge small commits that are confirmed to be wasteful, and check NGX/NVOF/FRUC dependencies and resource status. If there is no benefit, the measurement conclusions will be retained and no forced merging will be done to complete the task.
- Compare source throughput, effective generation, rendering rhythm, total delay P95, slotwait and video memory with the same configuration; lower GPU usage but lower output/rendering is not a performance fix.

## 9. Execution order and modification boundaries

| order | Task | Main files/modules | Completion conditions |
| --- | --- | --- | --- |
| R0 | XeSS visibility, standalone NR backend settings, capabilities/actual backend status | `SettingsWindow.cpp`, `EnhancementSettings.h`, `PresetStore.cpp`, `EngineController`, `PopupSelector.h` | Users can find/select XeSS, normal/failure switching is truly visible, and presets are compatible; AMD is still individually accepted |
| R1 | Unify FPS and link timing, change real-time status area | `FrameMetrics.h`, `FrameFlowWindow.h`, `FrameRateWindow.h`, `EngineController`, `EnhanceGraph`, `XessPresenter`, `WorkspaceChrome.h`, `AppShell.cpp`, `TelemetryWindow.cpp` | Numbers come from events, distinguishing GPU completion/SDK submission/Present; all links and total latency are displayed together |
| A1 | AMD NR complete network closed loop and shared graph access | New NR provider, initialization by capability, candidate independent build target, shared color/reset | Real network and effective output; hardware gaps are clearly listed, no optical flow/gray button calculation required |
| R2 | FRUC synchronization, S3 state machine, capture coalesce, S4 measurement decision | `FrucBackend`, `FrucWorker`,protocol,`PresentationWorker`, `EngineController`, `CommandSlotRing` | The reset pixel and recovery pass, the events/leases are consistent, there is no unbounded queuing, and there is evidence of performance A/B |
| R3 | capture/file audio/video synchronization | `CaptureCardSource`, `NativeCaptureSink`or audio sink,`WasapiAudioSink`, `EngineController`, professional setting | Common PTS/clock, controlled compensation, overload/equipment abnormality clear, A/V short test up to standard |
| R4 | Integrated regression, current handover and local archive | `tests`, `scripts/acceptance`, `docs` | The five user requirements and R2 are submitted separately, and the unaccepted items are not covered by the overall pass. |

The first and only action: Reproduce the overlap between professional page ID 208 and 1103 and modify the frame generation page layout to verify that the XeSS items are actually selectable and the applied backend has truly changed. Then proceed according to the table above. When A1 encounters real hardware or dependency obstruction, record the specific gaps and proceed to R2/R3; the final report still retains the AMD unfinished status and cannot be fully completed just because other repairs have been passed.

The GPU-ready observation of R1 is dependent on the R2 state machine: the available statistical contract and UI are completed first, and then the observation lag is rechecked after R2; it cannot be claimed in advance that the final processing rate has completely eliminated the scheduling deviation. R3 uses the stable timeline of R1/R2; the AMD provider is connected to the same timeline and does not build additional counting and audio systems.

## 10. Testing and evidence requirements

The single external timeout is set to 290 seconds to leave room for process cleanup; the same GPU/capture card is not grabbed in parallel. Perform narrow testing first and then integrate, and do not repeatedly run long tests that are not related to changes.

| examine | Scenarios and real evidence |
| --- | --- |
| Controls and transactions | Click the three FG options one by one, switch to NR, modify when closed/paused, old preset, reason for unavailability, rapid continuous operation, DPI/narrow window/scrolling without coverage |
| FPS event contract | 15/30/60/1000 event rate, staggered completion and CPU submission, repeated completion, warm-up, expiration, cancellation, reset, and stop flow; 60+40 examples meet the definition |
| GPU backend | DLSS/FRUC 2X/3X/4X are verified respectively, XeSS 2X single-column SDK renders the count; AMD NR requires complete execution and pixels of the target device; API success is not enough |
| Delay | Inject known waits to verify the total delay at the beginning and end; overlapping CPU/GPU stages are not added repeatedly; the closed/unknown stage status is correct, and old epochs are not polluted |
| FRUC | `--reset-pixels`All epochs, fresh workers and reseed are compared and effectively generated after 2X/3X/4X recovery; ordinary live passes cannot be replaced |
| Scheduling | Realtime and native 4K high-cost files have fixed configurations A/B respectively; source/setting switching, scene cut, drop, resize, device lost; boundaries/lease/PTS are correct |
| Audio | Synthetic A/V, controllable delay, compensation boundary, clock drift, seek/pause/restart, device loss, no audio track; internal and real card results are separated |
| old ability | 60->30->60, SR2K/4K/8K already has path, picture, file playback, NVENC export and cancellation; does not expand export check |

There are already reusable command examples. When implemented, the records are updated according to the actual parameters and new targets. They cannot be copied as "run":

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Root . -Preset x64-release
./scripts/acceptance/scheduler-short-test.ps1 -Name continuation-contract -Exe ./out/build/x64-release/veyra_repair_contract_tests.exe
./scripts/acceptance/scheduler-short-test.ps1 -Name continuation-worker -Exe ./out/build/x64-release/veyra_presentation_worker_tests.exe
./scripts/acceptance/scheduler-short-test.ps1 -Name continuation-fruc-reset -Exe ./out/build/x64-release/veyra_fruc_tests.exe -TestArgs @('2','logs/video-sdk-trial-20260909/pan.nv12','--reset-pixels')
./scripts/acceptance/scheduler-short-test.ps1 -Name continuation-xess -Exe ./out/build/x64-release/veyra_experimental_backend_tests.exe -TestArgs @('xess','logs/continuation-repair-20260910/xess')
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/gates/delivery.ps1 -Root .
```

Record commit/work tree status, EXE and worker hashes, GPU/driver, runtime identity, input hash, complete applied configuration, command, exit code, time consumption, logs and failures each time. Joint delivery will continue to use the existing 23 contracts; this targeted use case will be added without modifying its export integrity threshold.

Finally report the R0/R1/A1/R2/R3/R4 status item by item. Only when there is corresponding evidence for the five product requirements and the repairs undertaken can the plan be claimed to be completed. The boundaries of untested hardware, incomplete source code access, failed candidates, and only SDK submissions must be clearly retained; do not use old Phase or old pass log padding.

## 11. Document delivery record of this round

This round only includes read-only source code/local SDK document verification, screenshot viewing, and repair plan/handover entry update. No product code was modified, no EXE was rebuilt, no new Create/Evaluate, AMD network, FRUC or real card tests were run, and no running software settings were manipulated.

previously `be00e27` The evidence of RTX short test and failure can still be seen [Scheduling Implementation Record](../reports/SCHEDULER_REPAIR_IMPLEMENTATION_2026-09-10.md). They are historical baselines and do not prove that the new fixes added to this plan have been passed. The Git working tree is clean when you start this round; there is no push, release or packaging of the runtime in this round.

Documentation check:`git diff --check`Passed; PowerShell checked 29 local links, code fences and new solution line ending blanks in 7 documents and passed. The scope of inspection includes new solutions, README, HANDOFF, WORKLOG, SR/AMD research, XeSS research and old scheduling plans. The inspection results are not recorded as product test passes.

The next step is to prepare to implement R0. The scope of the project has been determined, and there is no need to re-discuss the old loop or end it early on the grounds of the five-minute cumulative limit.
