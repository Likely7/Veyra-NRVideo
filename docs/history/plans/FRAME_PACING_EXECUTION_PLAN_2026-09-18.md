# Frame synchronization solution that can be completely turned off (2026-09-18)

## status and goals

Status: The isolation implementation and the short test of the native software have been delivered, and the complete hardware acceptance has not been completed. The results can be found in [Acceptance Report](../reports/FRAME_PACING_ACCEPTANCE_2026-09-18.md). Start of construction archive `6e69eeb` / `checkpoint/pre-frame-pacing-20260918`, construction branch `codex/frame-pacing-20260918`, workspace `E:/项目/Veyra/worktrees/frame-pacing-20260918`. Not merged into main, pushed, published or repackaged.

The actual scope is different from the original plan: native Reflex only opens experimental calls when there is no frame generation; Reflex selected under FG explicitly falls back to low queuing, retains the magnification, and does not declare Reflex+FG completed. The XeSS/FSR provider path does not impose external cadences. The input/rendering thread was not migrated and the sole root cause of this feedback was not proven. PresentMon ETW has insufficient permissions, and only the software residency and submission intervals are measured; the real display delay and the complete hardware matrix below still need to be verified.

Based on the latest user requirements: new features must be able to be completely turned off, and multiple options must be provided for users to weigh rhythm and latency. The R&D baseline is `codex/fsr41-nvidia-20260918` The current working tree, including uncommitted FSR4 rollbacks and 1.4.2beta changes; these changes cannot be missed just from the current HEAD branch. For relevant code evidence and official information, see [Research Record](../reports/FRAME_PACING_RESEARCH_2026-09-18.md). 

The goal is to reduce avoidable queuing, late post-burst commits, and render interval fluctuations while protecting audio/video synchronization. FPS digital smoothing is not equal to picture smoothing, and the statistical caliber cannot be modified to make improvements. Currently, it is only confirmed that the shared CPU thread has a structural risk of blocking the presentation. The frame-by-frame record of this feedback has not yet been obtained, and it cannot be claimed that the unique root cause of the user's machine has been found.

New installations and upgrades are turned off by default. Preserving the existing DLSS 2X–6X selection for RTX 30/40/50, this feature is accomplished without lowering the multiplier, stopping audio, or slowing down the media clock. The scope is files, capture, and real-time preview of PS5; pictures, paused single-frame processing, and video export are not affected by the new rate limiting policy.

## Settings and user-visible behaviors

Add the "frame synchronization" master switch in the existing playback/frame generation setting area, which is turned off by default. After turning it on, the following three modes can be selected, with a total of four states:

| Status/Mode | specific behavior | Delays and Limitations |
| --- | --- | --- |
| closure | Do not enable the cadence waits, queue limits, VSync requests, or Reflex calls added by this feature; resume off baseline | There are still normal audio/video synchronization, frame generation dependencies and system rendering delays. |
| low queuing | Schedule work based on real PTS, processing time, and available rendering capacity to reduce early accumulation; no additional buffering of an entire source frame is required | The goal is to reduce queue retention; when input is out of supply, uniform output cannot be guaranteed, nor is the delay of all machines guaranteed to be reduced. |
| Uniform presentation (frontier) | Arrange submissions according to the output timeline before the final Present, combining resource readiness and display back pressure; latecomers will not catch up in a row | Allows limited margin for rhythm changes, and the new software retention time is designed to be at most one output frame interval; it is not the end-to-end delay upper limit |
| NVIDIA Reflex (experimental) | Native NVAPI Sleep/markers when there is no frame generation; explicit fallback to low queuing when FG is enabled | Native interface successful, can be shut down; additional performance gains not demonstrated, multi-frame native mark integration not completed |

When the main switch is turned on for the first time, "Low Queuing" is selected by default, and the user's last selection is remembered thereafter. The above-mentioned "low queuing" is a different setting from the existing "low latency mode" that changes the order of NR/SR execution, and cannot reuse its fields or automatically modify the processing order.

There is also a "Display synchronization" drop-down option under the main switch, which is saved separately from the rhythm mode:

- **Allow tearing (default)**: Use Present(0) with tearing when supported, do not request VSync; tearing may occur. This pathway is not naturally exclusive to VRR.
- **Vertical Sync**: Request VSync to avoid tearing; may increase display backpressure and latency, and does not promise the lowest latency.
- **Automatic**: Select a verified synchronization strategy based on current output and rendering capabilities; conservatively use a compatible VSync path when VRR cannot be confirmed to be effective, and the status displays the actual selection. Hardware supporting VRR does not mean that G-SYNC is currently in effect.

When the main switch is turned off, the above drop-down control is disabled but the preferences are retained, which actually cancels the display synchronization request of this function. Mode switching does not override the user's display sync selection. The software does not change the NVIDIA App, control panel, or monitor settings, and does not treat "refresh rate minus 3" as a general rule. The custom FPS limit will not be increased in the first round to avoid adding another set of conflicting speed limiters.

24fps×6=144fps, but a 120Hz screen cannot fully display 144 different frames per second. Maintain user 6X settings; need to choose the preview to faithfully record the number of skips when rendering frames and not secretly change the source rate. 23.976 etc. The time base maintains rational number accuracy without rounding to 24/144 which accumulates error over time.

## "Completely Closed" Execution Contract

Closing must be a runtime undo, not just hide the UI or save a boolean:

1. Apply the new policy version to the owning thread, and wake up the scheduled waiting, capacity waiting and pause waiting of this function; abolish the deadline and queuing quota of the old policy, and do not continue to execute the old version callback.
2. If Reflex is enabled, call the shutdown configuration to cancel low-latency mode, speed limit, and boost, and check the return value; then stop the periodic Sleep/markers call of this function. The shutdown failure must show the true status and do not pretend to be closed.
3. Restore the baseline swap chain rendering parameters and maximum frame delay configuration; if the swap chain needs to be rebuilt, relevant resources will be drained at one time according to life cycle rules, without waiting for the GPU frame by frame, and without interrupting steady-state audio.
4. Mode conversion uses the requested/effective/revision state; only the owning thread submits the effective state, and the UI does not display "Effective" first. In case of failure, explicitly retain the original effective mode or return to shutdown, and do not secretly change to another mode.
5. The user-closed decision is persisted immediately and must not be re-enabled on the next startup; other modes are saved after successful application. Save again when exiting, the image quality default will not carry this setting.

Turning off cannot revoke the resource security constraints of the GPU fence, the original PTS/audio/video synchronization, the frame generation algorithm waiting for the next frame, the provider's own necessary scheduling or Windows/DWM/driver settings. Its precise meaning is to completely close this new strategy, not to promise zero waiting or zero delay.

Independently confirmed bug scheduling and resource lifecycle fixes are retained for all modes, closing should not re-enable fixed bugs. Closed acceptance is for "no new optional policy overhead" while comparing behavior with the original baseline.

## Scheduling and backend boundaries

There is only one tempo control owner per rendering path. Unified handling of media PTS, GPU ready, display capacity, and cancel signals without stacking multiple competing wait loops. No additional CPU fence waits for each pass, no second set of EnhanceGraphs or playback loops created.

| path | Processing principles |
| --- | --- |
| Own swap chain, no frame generation / DLSS 2X–6X | Main access point for software mode; reuses existing independent GPU present queue with bounded lease/fence lifecycle |
| Presented by XeSS or an existing FSR provider | Retain the provider's scheduling ownership; only deliver the corresponding policy after confirming its public capabilities, and do not repeat pacing at the outer layer. The currently unsupported mode displays the reason why it is not effective. Keep frame generation enabled and user preferences, and do not restore the removed FSR UI. |
| Smooth Motion | Do not change the driver settings, do not control or count the frames generated by the driver; external RTSS/driver speed limits may be superimposed and included in the comparison record |
| Export / Picture / Pause Single Frame | Does not apply preview tempo controls, restore export eligibility gates, or end frame-by-frame scanning |

RTSS's Async, Front Edge Sync and Reflex limiter are different mechanisms and cannot be regarded as the same NVIDIA technology. Front Edge Sync refers to waiting before the original Present call, which does not mean waiting before the GPU starts rendering; Async does not mean no blocking or automatic asynchronous decoding. This solution draws on its distinction of waiting positions and does not claim to replicate the RTSS algorithm.

RTSS author discussion entrance:<https://forums.guru3d.com/threads/understanding-fes-mode-is-front-edge-sync-mode-visually-smoother-looking-than-async-back-edge.456412/>. Previously in this round, only the search summary was retrieved, and the forum text returned 403; its implementation source code and license were not audited, and the RTSS binary was not ported. The official interface follows the NVIDIA/NVAPI documents in the research records, and the actual version and license are fixed during construction.

### Blocked and late

First, measure the time taken to synchronize demux/decode, graph CPU submission, GPU dependency and Present. If input reading blocks the rendering of ready frames, increase bounded prefetching and interruptible reading first; the upper limit of the queue also constrains the number of frames, time span, and memory. Cannot copy the capacity of a live capture 1 mailbox to file playback and arbitrarily discard decoded frames.

If you still need an independent rendering thread after input isolation, complete the explicit ownership design first: the graph submission thread generates immutable frame tasks, and the rendering owning thread handles the final subtitles/OSD and Present; only the lease version and fence are transferred across threads. Waiting for GPU relies on the use of a queue mechanism. The CPU only waits when resource rotation is necessary and does not copy textures to form an unbounded cache.

Uniform mode uses absolute deadlines to avoid accumulated drift based on "last wake up time + interval". When late, preview frames that still have display value are selected according to the real media clock, without squeezing expired subframes into a bunch or repaying the backlog by delaying the entire media clock. Only perform necessary resets on affected historical boundaries, and cannot unconditionally reconstruct all features every time a generated frame is missed.

seek, source switching, resize, pause recovery and device lost uniformly invalidate old tasks, maintain the existing historical reset contract, and prohibit old epoch frames from reappearing on the screen.

### Reflex feasibility threshold

Keep NGX straight, don't introduce Streamline. Check first `NvAPI_D3D_SetSleepMode`, `NvAPI_D3D_Sleep` and `NvAPI_D3D_SetLatencyMarker` The device, thread and frame boundary contract clearly identify the ID correspondence between the source frame and the MFG subframe. Source frame rate limiting cannot be applied to each subframe, and non-existent game simulation/input stages cannot be used to create delay readings.

The full Reflex+FG original plan required interface success, actual queuing changes, switchability, 2X/4X/6X stabilization and audio/video evidence. This round only delivers Reflex experimental calls without frame generation and FG rollback with clear status prompts, and cannot mark the entire Reflex plan as completed. No frame generation. Experimental measurements show no additional benefit over low queuing. 50 series hardware Flip Metering is still a separate research project, and it does not claim to have been successfully connected based on the model or interface.

## Set storage and change range

- new independent `PresentationSettings` Value type and passed into EngineController; not stuffed `EnhancementSettings`, does not trigger irrelevant NR/SR reconstructions and does not pollute derived parameters.
- `apps/veyra/ui/UiPreferenceStore.h` current `VEYRA_UI 5` Upgraded to 6; the number of read and write fields is the same, the old 1–5 are turned off by default. Unknown versions or damaged configurations retain the original files and use atomic replacement and disk flushing.
- `AppShell.cpp` Responsible for initialization, switching and persistence; can be used `save(p, nullptr)` Save UI preferences separately without overwriting the last applied image quality setting. existing `PresetStore` v20 will not be upgraded with this feature.
- `SettingsWindow.cpp` Added main switch, mode and display synchronization selection to display request/actual status and failure reasons; the last selection will be retained when the main switch is turned off.
- `EngineController`, `VideoPresenter`, `PresentSink`The associated scheduling module handles policy lifecycle and backpressure; expanding input prefetch or rendering threads only when evidence requires it.
- The diagnosis adds source serial number/PTS, subframe serial number, target time, CPU observation GPU ready time, Present start and end, waiting reason/duration, queue depth, discard reason and policy version. The CPU observation ready time does not pretend to be a GPU completion timestamp; the missing event is clearly unavailable.

## Construction sequence and deliverables

1. Save the source code archive of the current actual working tree and confirm that the FSR4 fallback is included; then start `codex/frame-pacing-20260918` Isolate branches/workspaces. Completed, archived `6e69eeb`;Do not push or publish.
2. Add low-overhead measurements to obtain shutdown baselines and align actual display events with PresentMon/FrameView; differentiate between count window fluctuations, input blackouts, compute underruns, commit bursts, and display mismatches.
3. Fix blocking and late catch-up by evidence, complete ownership and cancel contracts; verify closure path before implementing two software modes and display synchronization.
4. Connect UI and independent persistence to complete opening/closing/restarting/cross-backend switching and regression.
5. Complete the Reflex native interface test and open the experimental mode after passing the above feasibility threshold; when using mature open source implementation, record the source, fixed submission, license and changes, and do not repeat the existing reliable implementation.
6. Build and complete relevant automatic and real-machine short tests, and record real failures and uncovered hardware. The test package will be packaged when users request it; no new version will be released based on this solution alone.

The root directory of this round of products is unified as `E:/项目/Veyra/`, generated `build/frame-pacing-20260918`, `tests/frame-pacing-20260918`, `logs/frame-pacing-20260918`, `tmp/frame-pacing-20260918` and `worktrees/frame-pacing-20260918`. No new test package generated.

## Acceptance and counter-evidence

Each short test should last no more than 300 seconds; the steady-state control recommends a single test of 180 seconds, with a separate warm-up record. Verify the narrow range first, and then expand the combination based on failure and change risks. You cannot use a huge matrix to cover up untested results.

| examine | Completion conditions |
| --- | --- |
| Completely closed | Each mode is turned off after being turned on, including waiting and stopping; the old policy waiting is cancelled, the new periodic speed limit/Reflex call is zero, the restart is still turned off, and the existing audio/video/resources are safe and normal. |
| Multiple options and save | Old configuration migration, round trip, damaged file protection, shutdown and restart, image quality preset switching are all correct; the request and the actual status are not confused |
| blocking and catching up | Controllable input/submission delay injection is reproducible; the queue is bounded, cancellation is timely, expired subframes do not catch up suddenly, and the audio does not slow down |
| tempo and delay | Compare the submission and actual display intervals of P50/P95/P99, maximum break, queue dwell, audio/video offset, dropped frames from the same source and settings; rhythm improvement cannot be exchanged for unreported delay accumulation. |
| Rational numbers and multiples | 23.976/24/25/30/60fps, DLSS 2X/4X/6X; do not change magnification or source PTS, faithfully record display limits across different refresh rates |
| life cycle | Continuous switch switching, cross-backend, seek, pause and resume, stop, resize, cross-screen, device lost, no deadlock, old frames, suspended lease or shutdown failure |
| Actual scene | Fixed 60/120/144Hz with available VRR, window/full screen, subtitle/HDR/window capture; files are accepted first, real capture and PS5 are accepted separately, missing device flags are not implemented |
| Hardware and Reflex | 30/40/50 each have card holding evidence; this machine 5070 does not replace 30/40. Record NVAPI return value and closeability evidence, interface success does not equal performance success |
| non-preview path | Export parameters and processing behavior are not affected by new configurations. Products that are not added will be verified frame by frame. |

When comparing the shutdown mode to the baseline, new delays/throughput regressions that exceed the measurement fluctuations cannot occur; if they do, first check whether the switch is truly bypassed. If the uniform mode only makes the FPS curve flatter and the actual display interval does not improve, the benefits are not proven. Reflex is not advertised to reduce latency if it does not reduce queuing or cause audio/video/multi-frame regressions.

The main risks are repeated pacing by the provider, unconfirmable VRR actual status and superposition of external speed limits. There is no migration thread in this round. Rendering events are not screen photon delay measurements, and we do not claim to have measured end-to-end display latency without high-speed photography or dedicated equipment measurements. Tested software data and untested items are shown in the acceptance report.

The next only acceptance task: use the same source, same effect, and same magnification to control off/low queuing/uniform presentation on the respondent's RTX30/40 machine, obtain display events and audio/video evidence, and then decide whether to merge it into the release; the short test of this machine cannot prove that the long-term fluctuations of the original user have been eradicated.
