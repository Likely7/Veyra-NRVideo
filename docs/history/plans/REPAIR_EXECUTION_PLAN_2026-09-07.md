# Veyra repair implementation plan: SR4K, real frame generation, DLSS5 parameters and Chinese full screen

Date: 2026-09-07. Status: **Scheme has been written; user has selected B1–B5, code construction is left to the next dialog to start explicitly**.

This round of users requested detailed documentation and research on Magpie, and B1–B5 have been clearly selected. This file is not a completed report, does not alter the current EXE, and does not grant permission to modify drivers, run third-party scripts, download runtimes, publish publicly, overwrite protected hashes/gates, or launch unattended goals.

Supporting document: [Magpie function list and selection table](<C:/Users/123/Desktop/Veyra DLSS Video Player/docs/MAGPIE_FEATURE_BACKLOG_2026-09-07.md>);[Current delivery status](<C:/Users/123/Desktop/Veyra DLSS Video Player/docs/DELIVERY_STATUS.md>). 

## 1. What exactly will be delivered this time?

The user has clearly requested that the next construction should be completed together:

1. Fix the problem of serious slowdown after SR4K is turned on: separate "super resolution output to 4K" and "DLSS5 native 4K inference", and cannot let a check box secretly change the entire link to the highest load.
2. Fix 2X frame generation: not only is the call successful, but the generated content, output textures, timestamps and display scheduling are correct.
3. Add real 3X, 4X DLSSG; capture, playback, and video export share the same implementation.
4. Added DLSS5 parameter adjustment, including model control and change intensity of processing results; still pictures, videos and captures are available, and the parameters used in the export record are exported.
5. Complete borderless full screen, reliable shortcut keys, Chinese interface, adjust parameters without restarting the video or getting the UI stuck.
6. Three entrances are reserved: capture card, video player, and picture/video enhanced export. Still supports 4K SDR; real-time files default to lower NR internal resolution, native 4K is optional, and video export defaults to native 4K.
7. B1 Comparison of the original image/processed image of the same frame: instantaneous switching and split-screen drag bar, the comparison object and time point must be clear.
8. B2 resident performance panel: displays the real GPU/CPU sub-items of SR, NR, NVOF, FG, synthesis, and rendering. The setting values are not regarded as actual measured values.
9. B3 User Default: The entire set of enhanced parameters is applied at one time. It supports creation, copying, renaming, deletion and restoration of built-in defaults, and does not allow arbitrary disruption of the fixed processing sequence.
10. B4 optical flow quality level: performance, balance, quality, the actual level is displayed according to the native capability; multiple consumers share one estimate.
11. B5 Diagnostic Center: recent errors, expandable reasons/suggestions, desensitized copy and open log directory; no automatic upload of logs, materials or paths.

B6–B8, C1–C7, and V1–V2 are still candidates and do not automatically receive construction authorization. Don't drop in another FG backend, HDR, global window capture, depth models, arbitrary plugin chains, or batch processing systems.

### 1.1 Do not make false promises

- 50 different source frames/second, the target of 2X is 100 output moments/second; 3X and 4X are 150 and 200 respectively. Goal achievement is also subject to GPU throughput, actual build results, display refresh rate, and scheduling.
- The capture card outputs 60 frames/second, which does not prove that the game screen updates 60 times per second. 30-frame games may repeat frames in a 60Hz transfer; the repeat rhythm in a 50Hz transfer may be more irregular.
- A 60Hz screen cannot fully display 100 different frames/second. The interface must differentiate between target, build, commit, and confirmable display statistics.
- Existing native data shows that native 4K NR inference takes about 22–23ms/source frame. NR alone exceeds the 16.67ms budget of 60 source frames/second; fixing the queue does not eliminate this computational cost.
- Lowering the NR internal resolution remains a faster experimental enhancement route and is not equivalent to native 4K NR image quality, nor is it guaranteed to be the same as Magpie or official game integration.
- This time we will no longer debate whether Feature 18 can be called, but we still need to check that the parameters are indeed effective, not repeated frames, wrong colors, or statistical falsification.

## 2. Current evidence and root cause grading

In this round of read-only code, existing evidence and public information, there is no new GPU actual test.

| Phenomenon | Confirmed code facts | Conclusion cannot be drawn directly | Repair direction |
| --- | --- | --- | --- |
| stutter after SR4K is turned on | The Controller directly sets the work extent to 3840×2160; the real-time resolution reduction branch requires SR to be turned off. Subsequent NR/flow/FG share work extent | There is no guarantee that just changing the thread will restore native 4K60 | Unpack source, SR/base, NR, FG/output extent |
| frame generation numbers are up but not smooth | Graph has only a single generated output, and the count is increased after successful Evaluate; the display end does not verify the actual display rhythm. | Generated count cannot be regarded as 100Hz display proof | Establish a chain of evidence for frame identity, content and presentation |
| Real-time output rhythm is suspicious | Each pair of frames is rebased at the CPU process return time; the generated frame is rendered first, then the real frame is rendered after waiting approximately half the source frame interval | CPU return does not equal GPU completion; Present(0) is not proven to be the only failure | Independent stable output timelines and bounded GPU-ready scheduling |
| 30 frames game improvement is not obvious | Duplicate detection relies on a minimal PTS difference; duplicate images with normal transmission intervals will not be recognized by this condition, and the caller does not consume duplicate results. | Not all FG issues can be attributed to duplicate frames | First confirm the basic 2X, then proceed to content rhythm identification |
| 3X/4X does not exist | Backend fixes multiFrameCount and multiFrameIndex to 1; Graph, Presenter, and Encoder all generate frame designs based on one frame. | capability once returned a maximum of 5, which does not mean that the existing software supports multiple magnifications | Generalize the entire frame batch, you cannot just add the drop-down box |
| Poor parameter changing experience | The NR parameters are hard-coded in Graph; some UI switches call open and stop and wait for the worker to exit. | You should not use the file to be reopened each time to simulate real-time parameter adjustment. | Frame boundary parameter snapshots and asynchronous reconfiguration |
| Full screen is incomplete | There is F11/window style switching, but the video area, toolbar, and sub-control focus processing is incomplete. | You cannot write "increase full screen from zero", nor can you say that it has been fully accepted. | Completion of windows, layouts, input and recovery behaviors |

The existing real-card fix that addresses capture frame ownership and old PTS waits cannot undo its true results; but its short test of about 49–50 source frames/second does not prove that SR4K and real 2X have been fixed. For historical evidence, see [ capture delayed repair record](<C:/Users/123/Desktop/Veyra DLSS Video Player/docs/CAPTURE_LATENCY_FIX_2026-09-07.md>). 

### 2.1 Read and modify the actual file first

| Existing files | Next round of responsibilities |
| --- | --- |
| [EngineController.cpp](<C:/Users/123/Desktop/Veyra DLSS Video Player/src/engine/EngineController.cpp>), [EngineController.h](<C:/Users/123/Desktop/Veyra DLSS Video Player/include/veyra/engine/EngineController.h>) | Parameter request, mode/resolution planning, audio and video timeline, statistics; remove and adjust parameters by reopening |
| [Production EnhanceGraph.cpp](<C:/Users/123/Desktop/Veyra DLSS Video Player/src/pipeline/EnhanceGraph.cpp>),[header file](<C:/Users/123/Desktop/Veyra DLSS Video Player/include/veyra/pipeline/EnhanceGraph.h>) | Real GPU graphs, resolution decoupling, NR parameters, optical flow consumers, multi-output batches |
| [DlssFgBackend.cpp](<C:/Users/123/Desktop/Veyra DLSS Video Player/src/ngx/DlssFgBackend.cpp>),[header file](<C:/Users/123/Desktop/Veyra DLSS Video Player/include/veyra/ngx/DlssFgBackend.h>) | SDK parameter type, MFG index, output validity, error message |
| [DlssNrParameters.h](<C:/Users/123/Desktop/Veyra DLSS Video Player/include/veyra/ngx/DlssNrParameters.h>), [NgxParameters.h](<C:/Users/123/Desktop/Veyra DLSS Video Player/include/veyra/ngx/NgxParameters.h>) | Reuse existing strings and strongly typed setters; no guessing of parameter names |
| [VideoPresenter.cpp](<C:/Users/123/Desktop/Veyra DLSS Video Player/src/engine/VideoPresenter.cpp>), [PresentSink.cpp](<C:/Users/123/Desktop/Veyra DLSS Video Player/src/gfx/PresentSink.cpp>) | Any batch of texture rendering, capacity control, actual submission statistics, display capability query |
| [CommandSlotRing.h](<C:/Users/123/Desktop/Veyra DLSS Video Player/include/veyra/gfx/CommandSlotRing.h>) | Maintain unified allocation of cursors; command slots are separated from frame output resource ownership |
| [SceneCadenceAnalyzer.cpp](<C:/Users/123/Desktop/Veyra DLSS Video Player/src/core/SceneCadenceAnalyzer.cpp>) | Content duplication, confidence and interruption identification under normal PTS interval |
| [VideoExportJob.cpp](<C:/Users/123/Desktop/Veyra DLSS Video Player/src/engine/VideoExportJob.cpp>), [NvencD3D12Encoder.cpp](<C:/Users/123/Desktop/Veyra DLSS Video Player/src/sink/NvencD3D12Encoder.cpp>) | Multi-rate frame sequence, CFR, tail frame, audio track; unfix 4 SRV descriptor assumptions |
| [application main.cpp](<C:/Users/123/Desktop/Veyra DLSS Video Player/apps/veyra/main.cpp>) | Chinese panel, parameter control, magnification, status, full screen; does not carry algorithm implementation |
| [ParityDecode.hlsl](<C:/Users/123/Desktop/Veyra DLSS Video Player/shaders/ParityDecode.hlsl>) | Maintain established color restoration contract; new residual synthesis implemented independently thereafter |

Note: The project also has the same name [core/EnhanceGraph.cpp](<C:/Users/123/Desktop/Veyra DLSS Video Player/src/core/EnhanceGraph.cpp>). You cannot claim to have fixed the production GPU graph by changing a set of counting logic there; the actual production entry above is the pipeline version.

## 3. Target link: decouple picture size from expensive inference

### 3.1 Vernacular version

First obtain a clean original image, super resolution to 4K if necessary, and use it as a basemap to retain details. The real-time file only allows DLSS5 to process a smaller copy, extract "what DLSS5 has changed compared to the original copy", and add these changes back to the 4K base map. Finally, use the enhanced real frame frame generation to draw the player's own subtitles and buttons.

It is not to reduce the entire picture to 1080p and then enlarge it to pretend to have complete 4K details; nor is it to directly use the Raw output of DLSS5 as the final image.

### 3.2 Proposed shared GPU graph

```text
capture / file decoding / picture
        │
        ├─ Clarify range, matrix, transfer → Linear source screen
        │ └─ Original timing A/B → shared NVOF / confidence
        │
        └─ SR off: keep source basemap; SR on: DLSS SR → target 4K basemap B
                                                   │
                         ┌─────────────────────────┴──────────────────────┐
                         │ Real-time NR: reduce basemap → Parity → NR → Parity restore │
                         │ Native NR: Original size basemap → Same processing │
                         └─────────────────────────┬──────────────────────┘
                                             NR change
                                                   │
                                   Adjustable variation intensity → backfill to base B
                                                   │
                                  DLSSG: OFF/2X/3X/4X
                                                   │
                                Share FrameBatch (real frames + generated frames)
                                    ├─ Presentation Timeline → Player UI/Subtitles → Display
                                    ├─ NVENC → CFR Video and Audio Track
                                    └─Static picture output (without going through FG)
```

The resolution/residual idea of this route can be referred to Magpie, but the implementation must be completed independently; it also clearly indicates that reducing the input resolution will cause loss of information. [Magpie 0.6.6 Instructions for Use](https://github.com/SAOG0721/Magpie/releases/tag/v0.6.6-experimental)

### 3.3 ResolutionPlan: no longer only passes workWidth/workHeight

Add a shared, immutable ResolutionPlan data structure to record at least:

- sourceExtent: Actual decoded/capture size, cannot be inferred from "4K" in UI.
- baseExtent: The true basemap size that preserves details; when SR is turned on, it is the target output selected by the user.
- nrExtent: The actual processing size of the model; the default upper limit of the real-time file is about 1920×1080, maintaining the aspect ratio, and rounding according to the runtime alignment requirements.
- flowExtent: the actual input size used for estimation; raw grid extent is saved separately and cannot be confused with pixel size.
- fgExtent: The size of the final real frame and all generated frames; normally matches baseExtent.
- outputExtent: encoding or display content dimensions; window physical size should not trigger NR re-creation.
- mode, whether SR is actually enabled, estimation vector source, color contract identification and configuration revision.

Default behavior:

| Input and selection | base map | NR | Output description |
| --- | --- | --- | --- |
| 1080p, SR off, real time | 1080p | 1080p | 1080p content; window magnification does not count DLSS SR4K |
| 1080p, SR4K, real-time | SR to 4K | 1080p copy | 4K basemap + low resolution NR variation backfill |
| 4K, real-time | Native 4K | 1080p copy | Preserves input basemap detail; not native 4K NR |
| 4K, native quality files | Native 4K | Native 4K | Actual performance warning shown, real-time 60 source frames/second not guaranteed |
| Picture/video export default | Source dimensions or explicit SR target | Native basemap size | Offline processing, do not use the player's default real-time resolution reduction |

NR internal size can provide "real-time/balanced/native/custom scale", but balanced and custom are only selected from the legal size set, and the panel displays actual pixels, not just percentages. The default profile does not change with the load; if an automatic profile is provided, it must be actively selected by the user and the adjustments that occur must be clearly displayed.

A "1:1 super resolution" panel is no longer created when the source has reached the selected SR output size, and the panel states native size pass-through; this should not implicitly enable another DLAA mode.

### 3.4 Optical flow sharing must be supported by consumer coordinate adaptation

1. Optical flow is estimated based on the same source time A/B before NR changes the picture. Priority is given to multiplexing NVOF once; it is prohibited to run the same optical flow three times for SR, NR, and FG.
2. Preserve the base contract: current→previous; divide the S10.5 value of NVOF SHORT2 by 32 to get the estimated input pixel displacement. grid=4 represents the sampling interval, not the displacement divided by 4.
3. For the target size Wt×Ht, the pixel displacement is converted according to the corresponding width and height ratio; the sampling grid and the vector amplitude are two different things. The width and height are scaled separately and cannot just be multiplied by a "4K magnification".
4. SR, NR, FG use their own adapters. Whether the SDK requires pixel displacement or normalized displacement, and whether it requires an inverse sign, check each item with the existing header files and known translation use cases; the correct symbol of NR cannot be directly regarded as the correct symbol of FG.
5. If the SR creation flag selects low-resolution motion, the source scale is transmitted; if the output scale is selected, the outgoing scale is transmitted. You cannot just change the texture size without changing the flag and mvecScale.
6. Confidence and motion are mapped simultaneously, and low-confidence areas are cleared/attenuated. Capture resets the history when missing frames, cutting lenses, or switching parameter times; non-adjacent A/B cannot be used as consecutive frames.
7. No making up numbers for missing game depth or jitter. The source of existing constants/estimated depths must be indicated; newly added depth models do not belong to this task.

This solution does not mechanically adopt the Magpie author's evaluation of "certain optical flow/another FG is better"; those are candidate bases, not native image quality conclusions. [Optical flow configuration and sharing records](https://github.com/SAOG0721/Magpie/blob/experimental/docs/experimental/todos/20260905-v0.6.5-r8-TODO.md)

### 3.5 Independent implementation constraints for residual backfilling

- Basic definition: In the same linear color space, "NR reduction result minus the base map copy sent to NR" is the change amount; after controlling the change amount, boundary-preserving resampling is used to backfill to the high-resolution base map.
- The full-size route with default parameters should try to maintain the existing Parity restoration results; the current color baseline cannot be changed without reason.
- When all changes are zero, no matter which residual parameter is adjusted, the result should be equal to the base plot.
- A total change intensity of 0 must be returned to the base map; 1 is an NR change without additional scaling. When the NR switch is turned off, the model work is skipped directly. Don't just set the change intensity to 0 and continue to spend all the inference overhead.
- NR reduction, residual synthesis, and display/encoding each have clear color spaces. It is forbidden to repeat sRGB codecs, subtract Raw NR, and mix UI into model input.
- Downsampling must have anti-aliasing, and upsampling must handle boundaries and ringing; use independently implemented explicit filters first, check them with checkerboard/text/highlight composites, and then decide whether to add more expensive algorithms.
- High-frequency details that are not processed by NR cannot be filled in out of thin air; backfilling only preserves the existing details of the base map. Low-resolution enhancements may also cause edge haloing and temporal flickering, and native file selections must be preserved faithfully.

## 4. Modify the "frame generation call" into a real output chain

### 4.1 Unify FrameBatch and resource lease

HasGenerated + a single genSlot of existing FrameOutputs is not enough. Replaced with a capped frame batch containing at least:

- epoch, settingsRevision, sourceFrameId, actual PTS of A/B.
- Array of entries for real frames and 0–3 generated frames; each entry has kind, subframeIndex, target PTS, texture/descriptor flag, readyFence, and resource lease.
- SDK return value, whether interpolation is disabled, reset/bootstrap, and clear reason for no output.
- kind at least distinguishes Real, Generated, and Hold. End frame hold or decoded duplicate frames cannot be counted as Generated.

Processing rules:

1. The first real frame A is rendered only once. After receiving B, render the generated frames between A/B in the verified chronological order, then render B.
2. Even if the same SDK input is used, the three generated results must have output resources that do not cover each other; after being submitted to the sink, they must not be reused before GPU consumption is completed.
3. The lifetime of the SDK input A/B, motion, depth, and parameter versions covers all Evaluate of the frame batch. Display and encoding cannot see content that is half-covered by the next real frame.
4. The command slot ring and output frame pool are counted separately. Retains a graph submission owner; the display thread and processing thread cannot share the same CommandSlotRing cursor without locks.
5. Frame pool size is calculated by maximum in-flight batches × maximum 4 outputs per batch and actual video memory budget. A bounded pool can be preallocated, but textures cannot be allocated/leaked per frame, nor can queues be deepened unbounded.
6. The capture ingress is still the latest mailbox with capacity 1, and the internal A/B history is calculated separately. No real frames will be lost in offline export; players must not fake compliance by losing source frames.

### 4.2 Four layers of evidence for 2X

Locate in order. If a certain layer fails, repair that layer without first blaming the driver or remote software:

1. **Call layer**: feature capability, Create/Evaluate, precise parameter type, return code, frame interpolation disable flag. Pass does not equal image correct.
2. **Content Layer**: With artificially generated moving textures/edges A/B, check that the generated frame is not an endpoint copy, full black, or linear blend; the direction of movement and center position are correct. Still images are not suitable for demonstrating "differently generated frames".
3. **Resource layer**: Compare batchId/subframeId, input and output textures, fence, and epoch; eliminate problems such as presenter getting the wrong SRV, output overwriting in advance, and reading the previous batch.
4. **Presentation layer**: Submit according to the target time, record the actual submission time of each item and the available display feedback; it cannot only accumulate the number of Present successes.

The outputDisableInterpolation result supported by the SDK must be connected to the validity judgment. The specific reading and GPU consumption methods are checked according to the local SDK; if small state reading is used, it must be asynchronous, the entire normal playback pixel cannot be read back, and the state cannot be blocked frame by frame. Build results that are not yet confirmed to be valid must not be claimed to be displayed in the UI.

### 4.3 Scheduling strategy

- File playback uses the audio master clock or the existing media clock, mapping the PTS to a stable host deadline; not changing the track speed to mask performance shortcomings.
- capture establishes an anchor to the source timeline using the current session's monotonic clock, and explicitly incorporates the at least one-frame wait required for A/B. You cannot reset the anchor point every frame with "CPU Commit Complete".
- The processing completion condition is corresponding to the GPU fence; the display capacity and deadline are judged separately. Using interruptible waiting, you can exit waiting immediately when receiving stop/seek/resize/setting changes, without holding UI locks.
- Normal paths do not fence wait per pass CPU. GPU dependencies are concatenated by queues/fences; CPUs only wait for bounded pool capacity, render capacity, or expiration time.
- Explicitly configure swapchain frame-latency waitable object/maximum queue depth; log reasons when capabilities are unavailable, and still keep software queues bounded. You cannot treat a DXGI option as a universal low-latency switch.
- The sudden backlog cannot continuously reissue expired generated frames, resulting in "debt collection". capture should discard expired ingress and invalidate the history; skipping expired generation frames that are not shown are counted individually.
- For files, you cannot drop real source frames to improve throughput numbers. When the budget is exceeded, it is clear that the report level cannot be run in real time, allowing the user to select a lower level; offline exports are processed in complete time series.
- When the display is not capable of carrying N× source frame rate, real frames are retained first and generated frames are selected according to the display time slot; a prompt that the complete theoretical magnification is unreachable is displayed. Don't secretly turn the 4X button into a repeating frame, nor automatically change the user-selected magnification without telling you.

Present(0) allows intermediate commits to be discarded under the flip model; this is a mechanism that must be checked and is not the only proven cause so far. [Microsoft Present Documentation](https://learn.microsoft.com/en-us/windows/win32/api/dxgi/nf-dxgi-idxgiswapchain-present)

Magpie's Front Edge Sync is a cadence control of its controllable commit boundaries, not free capture latency reduction, nor is it synchronization across processes or scan lines. Veyra should independently implement the above media clock strategy and cannot directly copy the usage premise of "first frame limiting the source program". [Magpie Frame Sync Instructions](https://github.com/SAOG0721/Magpie/blob/experimental/docs/FRAME_SYNC_GUIDE.md)

### 4.4 Statistics that must be disassembled

Panels differentiate at least:

- Transfer source FPS; optional content update FPS (unknown if unknown).
- Real frame FPS actually processed; effectively generated frame FPS.
- Target output FPS; actual submitted FPS; monitor Hz.
- Confirmable display FPS/display interval. Only display feedback that can be associated with this application frame can be filled in; if not supported, it will be null/"unmeasured" and may not be replaced by the Present return rate.
- The respective counts of ingress discards, processing losses, generation disabled, expired not rendered, and display limits.
- capture callback→frame capture, each GPU pass, waiting, Present CPU time consumption, etc.; strictly separated from photon delay.

Indicate:`capture 49.9 | processing 49.8 | valid generation 49.7 | submission 99.5 | screen 144Hz | actual display: failed to measure`. This is a field design example, not an existing test result.

### 4.5 Content Pacing: Solving 30-frame games packed into 60-frame signals

After you get the basic 2X right, then implement:

1. Compute lightweight differences and duplicate features from existing GPU footage, allowing asynchronous reading of small statistics and disabling full-frame readback. Combine PTS intervals and consecutive samples to determine stable repeating patterns.
2. The mode is "Follow Transfer/Auto Recognition/Manual Content Frame Rate". Manual 30 is just a timeline intention and cannot be forcibly deleted every other frame without looking at the actual content.
3. Automatic recognition only takes effect when the confidence level is high; static menus, pauses, and local changes in animation cannot simply be judged as low FPS. Repeated frames will not trigger a full chain reset every time.
4. Re-establish A/B for certain content endpoints; frame interpolation only during valid time interval. Waiting for endpoint B still adds the necessary lookahead and cannot pretend that future frames have been provided internally by the capture card.
5. By default, the file does not remove source frames or modify the audio and video duration. If content deduplication is used for output, the complete timeline needs to be retained and recorded separately from "source frame discarding".
6. The 30, 50, and 60 content update modes record the generation and submission data respectively, and cannot be accepted only on a 60Hz desktop static image.

## 5. Real 3X / 4X: from SDK to export together

The local parameter basis is [nvsdk_ngx_defs_dlssg.h](<C:/Users/123/Desktop/Veyra DLSS Video Player/third_party_local/nvidia/DLSS_SDK_310.7.0/include/nvsdk_ngx_defs_dlssg.h>), not the interface text of Magpie.

| UI total magnification N | Number of real frames generated per pair | multiFrameCount | multiFrameIndex | Expected output time |
| --- | --- | --- | --- | --- |
| Close / 1X | 0 | FG is not called | none | Real frames |
| 2X | 1 | 1 | 1 | 1/2 of the interval from A to B |
| 3X | 2 | 2 | 1, 2 | 1/3, 2/3 |
| 4X | 3 | 3 | 1, 2, 3 | 1/4, 2/4, 3/4 |

These expected time sequences must be verified with known motion to be consistent with the actual output of the runtime. You cannot just write the correct PTS and the image sequence is correct.

Implementation requirements:

- The MultiFrameCountMax of capability represents the maximum number of generations, not the total UI magnification. 4X requires at least 3; each time the process/device is initialized, read the actual capability and query return code of the machine.
- All sub-calls of the same real frame keep the same BackbufferFrameID, input, epoch and model parameters, and the index order increases; the real frame ID cannot be incremented every time one is generated.
- Unsupported gears are disabled and the reason is displayed. The maximum number of 5 that has been queried is only used as a historical clue and does not replace this result.
- The actual number of output resources, descriptor heap capacity, fence life cycle, Presenter and NVENC are all adapted. It is forbidden to change only the two constants in Backend.
- You cannot re-output a 2X texture three times; you cannot concatenate two 2X textures to pretend to be native 4X; you cannot use linear blending to fill in the SDK and still mark it as DLSSG after failure.
- The first endpoint of reset does not generate cross-epoch frames. Midway rate adjustments are handled by resource reconfiguration, and old/new rates are not mixed across batches.
- 4X does not require additional waiting for C to get three sub-moments, but increases GPU work and output pressure; the performance shortfall must be visible and cannot be promised without additional cost.

### 5.1 Video export

1. Output frame rate changed from hardcoded 2× to source CFR × N; uses rational time base and does not accumulate floating point errors.
2. For M consecutive real frames, the normal interval includes M real frames and (M−1)×(N−1) generated frames. Future intervals that are missing at the beginning and end cannot be regarded as successfully generated.
3. To maintain the original video duration, Hold can be explicitly held at the end when needed; holdFrames are recorded separately and are not counted as generatedFrames. The same applies to scene switching boundaries, without frame interpolation across lenses.
4. NVENC input uses real output texture and D3D12 fence; removes descriptor index assumption that only supports 2 real + 2 generated, respects encoding resource map/unmap lifetime.
5. Export parameters are frozen at the beginning of the task. Continuing parameter adjustment in the playback panel cannot change the task being encoded; canceling still retains the explicit partial policy, and the audio track and timestamp must be recorded.
6. Native 4K export can be slower than real time and the capture latest-frame dropped frames policy must not be applied. The picture has no timeline and the FG controls are disabled and explain why.

## 6. DLSS5 parameter panel: two types of adjustments must be distinguished

"DLSS5" is the user-facing name; technical log notes `DLSSNR / Feature 18 / local experimental`. The current document is not a public product interface with a common official SDK contract, and the experimental parameter range cannot be written as an official NVIDIA guarantee.

Recent changes to Magpie differentiate between model controls and residual controls, and correct some scope/terminology. The following Veyra data contracts give priority to reusing keys and types that already exist in this project; the UI scope is the constraint to be adopted, and does not mean that each file has been verified locally. [Parameter semantics revised](https://github.com/SAOG0721/Magpie/blob/experimental/docs/experimental/todos/20260904-v0.6.5-r2-fix1-TODO.md)

### 6.1 Model parameters: write into existing Feature 18 Evaluate

| Chinese name | There is currently a key | type | Current default | Draft UI | Acceptance limits |
| --- | --- | --- | --- | --- | --- |
| Model strength | DLSSNR.Intensity | F32 | 1 | 0–1 in steps of 0.05 | 0 means not pre-determined, which means it is closed; judge based on the actual output. |
| Local light and dark adjustment | DLSSNR.LocalToneStrength | F32 | 1 | 0–1 in steps of 0.05 | Not marked as full frame exposure control |
| local structural adjustment | DLSSNR.LocalStructureStrength | F32 | 1 | 0–1 in steps of 0.05 | Not labeled for reliable geometric reconstruction |
| Skin structure | DLSSNR.SkinStructureStrength | F32 | −1 | Auto −1; Manual 0–2, experimental | Automatically is the sentinel value, no ordinary negative slider is used; character segmentation is not guaranteed. |
| style | DLSSNR.Style | I32 | 0 | Default 0; experimental value 1/2 open after verification | Show number/experimental label first, don’t pretend to be official natural/movie mode |
| Automatic masking | DLSSNR.UseAutoMask | I32 | 0 | Off/On, experimental item | Returning successfully does not prove validity; if there is no evidence, it will prompt unconfirmed/not supported. |
| In-screen UI fixes | DLSSNR.UICorrection | I32 | 0 | Off/On, experimental item | No way to restore native HUD-less buffering, and no guarantee of fixing game text |

constraint:

- Strongly typed setters must use ParameterBlock; do not directly guess Boolean as U32, or use Style as F32.
- Validate finite/range/enumerations before committing; reject NaN/Inf. The parameter snapshot saves the original value and the actual applied value to prevent the control from displaying 0.5 and the engine still using 1.
- Initialization maintains current defaults, and migrating configurations does not change the user's saved NR/SR/FG, device, or audio options.
- Hint.Render.Preset is temporarily kept at a fixed value of 0, and no additional A/B/C, game names or official modes are invented; the experimental effect is tested by Style and existing controls.
- If no difference is observed for a certain parameter on a fixed sample, it can only be said that the sample has not confirmed the effect; if the runtime rejects the value, it will roll back and display that it is not supported. You cannot leave an invalid slider to pretend to be a function.

### 6.2 Delta parameters: handled by Veyra’s GPU compositor

These parameters do not correspond to new NGX keys, do not modify the DLL, and do not rely on the RenoDX add-on:

| Chinese name | Proposed scope/default | independent function contract |
| --- | --- | --- |
| total change intensity | 0–2 / 1 | Controls the total change of NR relative to the base map; 0 returns to the base map, and exceeds 1 for additional amplification |
| Darkening changes | 0–2 / 1 | Controls the darkening caused by NR; not a semantic shadow mask |
| Brightness changes | 0–2 / 1 | Controls the brightening caused by NR; not identifying true reflective or luminous objects |
| color change | 0–2 / 1 | Controls the color change relative to the base image; if NR is desaturated, the enlarged change may be grayer |
| brightness change | 0–2 / 1 | Controls the brightness change relative to the base image; not equal to the full image brightness knob |

The UI can note the Magpie common names "Shadow/Structure, Reflection/Glow, Residual Saturation/Brightness" in the tooltip, with the main label adopting the more accurate "Variation". Do not write "reflection and shadow material channels obtained" in promotions or logs.

The sequence of independent synthesis implementation: first control the brightening/darkening changes, then adjust the brightness/color difference relative to the base image, and finally backfill the total intensity with high resolution. The specific mathematical implementation, color space and edge protection must be completed independently and the Magpie shader is not copied. All 1 takes the neutral shortcut to avoid extra color roundtrips; combination parameters are verified with zero variation, black and white gray, saturated color and highlight samples.

### 6.3 It takes effect in real time and the video cannot be restarted.

Added new shared NrSettings / ResidualSettings / ProcessingSettings, recommended to be placed independently `C:/Users/123/Desktop/Veyra DLSS Video Player/include/veyra/engine/EnhancementSettings.h`. The file does not exist yet, it is just proposed to be added.

Status protocol:

1. The UI modifies the DesiredSettings and sends the latest bounded request; continuously drags the slider to merge the intermediate values, eliminating the backlog of hundreds of reconfigurations.
2. The render owner receives and verifies at real frame boundaries; all subframes generated in the same A/B batch use the same settingsRevision.
3. Publish AppliedSettings after successful application; the panel displays "Effective / Waiting for application / Application failure and reasons". Failure will keep the last available configuration, and failure to update the appearance on success will leave the old engine values.
4. NR model parameter changes invalidate the relevant NR/FG history once; reset cannot be repeated for each display frame. Upstream SR/size/source changes must reset all dependency history.
5. Only the residual parameters change, no need to recreate the NGX. Static images can reuse the base map and NR restoration results, and only re-synthesize them; modify the model parameters and re-Evaluate the image, and the request cannot be ignored because "the image is not moving".
6. SR target, NR resolution, optical flow resource configuration, and magnification belong to resource reconfiguration: stop new submissions → bounded emptying/cancel old epochs → create required resources → atomic switching. Do not join the entire playback worker in the UI message thread.
7. Parameter changes do not reselect the device, reopen files to 0 seconds, or erase paused status, subtitles, or export settings. When a brief pause is needed, "Applying" is clearly displayed and cancellation is supported.
8. Save schemaVersion and last successful configuration; export record freeze snapshot. Built-in defaults, item-by-item resets, and B3 user-named presets are included in this scope.

Magpie is also distinguishing between expected/actual parameters, real-time updates, and resource restarts; its associated update records contain limitations that do not perform GUI/GPU validation. Here we only draw on the idea of status management, and do not treat its document check as local machine acceptance. [Parameter interaction record](https://github.com/SAOG0721/Magpie/blob/experimental/docs/experimental/reviews/20260906-v0.6.6-parameter-interaction.md)

## 7. Chinese interface and full screen

### 7.1 Interface organization, no new UI framework

Continue with Win32. It is recommended to centralize text resources from main.cpp to `C:/Users/123/Desktop/Veyra DLSS Video Player/apps/veyra/UiStrings.h`, the layout/parameter window is an independent class; the paths are all planned to be added and are not currently existing results.

Main interface area:

- Source: Open video/picture, capture device, format, video and audio device. Keep the actual device identification and do not change the selection due to localization.
- Enhancements: DLSS5 switch, SR output target, NR real-time/native, frame generation off/2X/3X/4X, parameter panel.
- Parameters: three groups: basic model/experimental model/variation, current value, restore to default, waiting to take effect status and description.
- Playback: pause, progress, volume, full screen; export: save pictures, export and cancel videos.
- Status: True source/build/commit/show limitations and bugs, no longer just show a vague FPS.

The basic Chinese version covers titles, buttons, menus, dialog boxes, prompts, export progress, error summaries and status; the underlying HRESULT, parameter keys, and device hardware names retain the original text. The layout is calculated based on DPI, leaving space for Chinese text and not retaining the fixed English width unchanged.

### 7.2 Full screen behavior

- The "Full Screen" button is visible, F11, Alt+Enter, double-click the video area to enter/exit; Esc to exit.
- Use Unified Messaging/accelerator distribution so that shortcut keys are still reliable when the focus is on buttons, sliders, and drop-down boxes; necessary keys must not be accidentally pressed when editing input boxes.
- The borderless window uses the actual area of the current monitor, maintains proportions, and hides the player toolbar and excess margins; the control layer can be displayed by moving the mouse and hidden when idle.
- Save normal WINDOWPLACEMENT, style/exstyle, DPI and display information before entering; exit and restore, and limit the visible desktop when the display is disconnected.
- Drag to another screen to update refresh rate and output size; window scaling only rebuilds necessary swapchain resources, not NR.
- Alt+Tab restores normally and does not copy Magpie's policy of "the effect must be manually reopened after cutting out" adopted by Magpie for its own window capture problem.
- Player subtitles/controls are composited after FG. The existing game HUD in the capture screen cannot be removed as a player control.

## 8. Detailed implementation contract for selected B1–B5

### 8.1 B1: Original image/processed comparison of the same frame

You must first define which layer the "original image" is, and you cannot use two different PTS images to create effect differences. The interface provides:

- **Input original painting vs final enhancement**: The input original painting is scaled to the output size by ordinary AI-free, used to observe the overall impact of SR+NR.
- **Pre-enhancement basemap vs final enhancement**: Use post-SR and pre-NR basemaps of the same size to isolate the impact of DLSS5/residual processing. This is selected by default.
- Click or hold the "original image" to switch instantly; the split-screen drag bar uses the same sourceFrameId, epoch, and settingsRevision. The drag bar only displays the composition and does not re-execute NR.
- The image and paused video must be completely stable; playback/capture only compares to the same true anchor point. There is no natural "original painting input at the same time" in the generated frames between A/B. At this time, the split screen clearly displays "real frame comparison", and the nearest endpoint must not be used to pretend that the frame comparison was generated at the same time.
- Comparing textures stay entirely on the GPU, using bounded resource leases; UI, subtitles, and performance panels do not enter the model being compared. B8's automatic paired screenshots are not selected, and this option does not automatically save any capture images.

Implementation entry: EnhanceGraph outputs reference texture with identity; FrameBatch saves references and fences; VideoPresenter adds compare pass and drag bar constants; the application layer only sends comparison mode/position.

Acceptance: The fixed picture confirms pixel by pixel that both sides of the drag bar come from the same input; the sourceFrameId of the left and right sides of the sports video recording is the same; when the default mode is fully closed, only normal scaling errors are allowed on both sides; continuous dragging does not reopen the media, does not increase NGX Evaluate, and does not generate CPU full-frame readback.

### 8.2 B2: Real Performance Panel

Performance data is divided into two categories, and mixed writing is strictly prohibited:

- GPU query timestamp: upload/color, SR, NVOF, NR, residual composition, FG (sum per subframe and batch), final blit; not supported or null when frame not executed.
- CPU/Scheduling: capture frame age, decoding, image submission, GPU waiting, deadline waiting, Present call, queue buffer level, expired discard.

Each sample carries epoch/settingsRevision/extent/magnification. Use a fixed-size history window to calculate the latest value, p50, and p95; segment when the device is rebuilt or the setting era is switched, and the two configurations are not mixed into an average value. The panel refreshes at most about 4Hz, the rendering thread only writes non-blocking snapshots, and the UI thread doesn't query the GPU or wait for the fence.

Also displays source, content (if configurable), processed-real, valid-generated, submitted, display (if configurable) FPS and display Hz. The ____ does not work `Source FPS × Magnification` Fill in the actual output, and you cannot call the CPU process time GPU time or photon delay.

Acceptance: cross-check at least one pass with independent GPU timestamp; when an effect is disabled, the pass displays "not executed" instead of 0ms; after turning on SR4K, you can directly see which step increases the time consumption; closing the performance panel does not change the algorithm results and significantly increase the frame time.

### 8.3 B3: User preset

The preset only saves controlled processing settings: NR model/delta, SR target, NR size policy, FG magnification, B4 optical flow request, content frame rate mode, and flags that require a resource restart. It does not save DLL paths, SDK objects, device indexes, media paths, arbitrary shader paths, or executable commands.

It is recommended that each user store the `%LOCALAPPDATA%\Veyra\config\presets-v1.json`, schemaVersion=1; after the temporary file is written, flushed, parsed and read back successfully, it will be replaced atomically. Keep original files/backups and return to built-in defaults when crashed or damaged. Diagnostic center will explain the reason. All defaults cannot be cleared silently.

Function scope: Create new, copy from current, rename, delete user preset, set default, restore built-in default; user preset name removes leading and trailing blanks, limits length and prevents duplication of names. The built-in default is read-only and does not use unproven names such as "best image quality". Deletion only affects the preset and does not delete the media or logs.

Applying a preset is a single settingsRevision transaction: verify the full snapshot before switching again; Live parameters take effect at frame boundaries, resource parameters show "Applying" and are performed as bounded reconfiguration in 6.3. If any field fails, the entire set will be rolled back to the previous AppliedSettings, and half a new set and a half old set are prohibited.

Acceptance: Values do not drift after restarting the application; old/unknown schema fail-closed and a diagnosis is given; switching presets retains the playback position, pause state, capture device and audio selection; the export task freezes the preset snapshot at startup, and then modifying the preset does not pollute the ongoing output.

### 8.4 B4: Optical flow performance/balance/quality file

Establish `OpticalFlowRequest` and `OpticalFlowApplied`, respectively save the SR/NR/FG request, NVOF actual perf level, grid, input/output extent, provider, rollback reason and revision. The documentation in the UI is performance/balance/quality; internal mapping must be verified based on local Optical Flow SDK enumeration and capability, and values cannot be guessed based on text.

The same A/B and the same source scale only perform shared NVOF once. When multiple enabled consumers have different requests, select the estimate that can satisfy the highest request and is supported by the machine, and then perform independent coordinate/confidence adaptation for each consumer; the panel displays "Request" and "Actual" at the same time. If the file is not supported or the resource budget is insufficient, roll back to the most recently available file and clearly prompt that silent change to Zero Motion is not possible.

Highest Quality/Extremely High Cost is not a fixed fourth tier this time around. This will be added in the future only if the SDK does provide it and the measured gains and overhead can be accounted for. Real-time default balancing; presets can save request values but must not overwrite capability results.

Switching gears is a resource reconfiguration: stop new submissions at epoch boundaries, drain the current bounded batch, rebuild the NVOF once, reset the relevant history, and then publish Applied atomically. Stable fallback is only reset when the "failure↔recovery" state transition occurs. It cannot be reset every frame, resulting in never having a history.

Acceptance: The log and B2 panel show the actual perf/grid/extent; when SR/NR/FG is turned on at the same time, each pair of A/B has only one shared NVOF execute; the third gear at least uses representative motion films to record GPU p50/p95 and non-zero motion/confidence, and the image quality does not rely on the success of the call to draw conclusions.

### 8.5 B5: Diagnostic Center

Add bounded `DiagnosticEvent`: Time, severity, component/stage, HRESULT/NGX/NVOF/SEH code, source/base/nr/flow/fg/output extent, epoch/frame/batch/subframe, settingsRevision, runtime identity, Applied optical flow/fallback, number of repetitions, and user-executable suggestions. The same faults are counted according to the combined fingerprint, and a fixed number is retained at most. Log flooding cannot slow down the playback.

The main interface displays "Latest Problem", and the details page can be expanded, the desensitized text can be copied, the application log directory can be opened, and the application log directory can be closed manually. The full media path, Windows user name, device serial number and material content are removed by default when copying content; the file extension, size, error code and runtime hash can be retained. Users can preview before copying, and there is no automatic upload, no Internet access, and no accompanying pictures or videos.

Diagnostics must log failures instead of swallowing: parameter application rollback, capability not supported, FG interpolation disabled, device removed, NVENC map/encode, audio track, configuration corruption, display limited and expired frames have respective reasons. Normal monitor Hz limits are a hint, not disguised as an SDK glitch.

Acceptance: Fault injection/illegal parameters generate accurate events respectively; the copied text does not contain the absolute path of the project or user name; "Open log directory" only opens the existing local directory and does not create an upload package; closing events does not delete the original log; high-frequency identical errors only increase the occurrenceCount.

## 9. Advancement sequence and deliverables at each step

The following is the future construction sequence, not the items that have been implemented in this round. Use R numbers to avoid confusion with older Phase 0–7 historical states. Each task only modifies its necessary scope, and connects to the actual application after completing a usable section, so as to prevent the UI from lagging behind the probe for a long time.

| Task | specific product | Pass conditions / shortcuts not allowed |
| --- | --- | --- |
| R0 contract preparation | Fixed A1–A7+B1–B5 range, checked old Phase5–7 evidence boundaries, current dirty tree and EXE identity | Do not rebase/change access control without authorization; do not overwrite test pieces that have been modified or deleted by users |
| R1 Observation and Ability | FrameBatch/ResolutionPlan/Settings/Metrics/DiagnosticEvent contract; query FG/NVOF/display capabilities | Write the failed use case first; separate the target from the actual test; the untested display rate is unknown |
| R2 True 2X | FrameBatch/resource lease, content and index repair, stable output timeline | When NR/SR is turned off, first prove different intermediate frames and correct timing; then return to NR. Only successful calls cannot pass |
| R3 SR4K+B1 Basic | ResolutionPlan, source-side shared optical flow, SR/NR/FG adapter, low-resolution NR variation backfill, same-frame reference | The log proves that the output size of the base image is 4K/NR1080/FG; the comparison identity is correct; it does not pretend to be native4K |
| R4 multiple magnification and output | Generalized MFG 2/3/4, Presenter/NVENC descriptor and resource pool, CFR/Tail/Audio Track | True subframes, PTS, and export numbers per rate are consistent; explicit disabling is not supported |
| R5 parameter+B3 | Strongly typed NR, residual pass, real-time snapshot, image cache, atomic preset persistence | Single parameter does take effect; the entire transaction is rolled back; parameter adjustment/default change does not return to 0 seconds |
| R6 B4+ content rhythm | Sharing three levels of optical flow, actual gear feedback, and 30/50/60 content duplication strategy | One NVOF per A/B pair; don’t mistake static scenes for low frame rates; fallback has a reason |
| R7 B1/B2/B5 Product UI | Compare towbars, performance panels, and diagnostic centers with access to actual software | Same frame comparison; GPU/CPU statistics are not mixed; diagnostic desensitization and no automatic upload |
| R8 Chinese with complete full screen | All interfaces are Chinese, layout/DPI, shortcut keys, borderless multi-screen recovery | Pause/drag/focus/Alt+Tab/full screen resume is available, irrelevant models will not be rebuilt. |
| R9 joint short test and delivery | New standalone repair-v2 acceptance runner, standalone read-only review, updated user guide and status | The old phase/delivery gate will not be changed; all new claims have current evidence; the old PASS will not be used as proof of new releases. |

The visible diagnostic controls of R2/R3 enter the application with their respective codes; R7/R8 integrates the complete experience and does not postpone the available interface until all algorithm research is completed.

### 9.1 Proposed new module boundaries

- `C:/Users/123/Desktop/Veyra DLSS Video Player/include/veyra/engine/EnhancementSettings.h`: Types, legal scopes, and immutable snapshots.
- `C:/Users/123/Desktop/Veyra DLSS Video Player/include/veyra/pipeline/FrameBatch.h`: Frame identity and lease, not UI logic.
- `C:/Users/123/Desktop/Veyra DLSS Video Player/include/veyra/pipeline/ResolutionPlan.h`: Dimensions and consumer coordinates contract.
- `C:/Users/123/Desktop/Veyra DLSS Video Player/src/engine/PresentationScheduler.cpp`: Time mapping, expiration/capacity judgment and statistics, without initiating another set of NGX.
- `C:/Users/123/Desktop/Veyra DLSS Video Player/shaders/NrResidualComposite.hlsl`: Backfill with independent changes, without copying competing product codes.
- `C:/Users/123/Desktop/Veyra DLSS Video Player/include/veyra/diagnostics/DiagnosticEvent.h`: Structured, desensitizable, fixed-capacity diagnostic events.
- `C:/Users/123/Desktop/Veyra DLSS Video Player/src/engine/PresetStore.cpp`: Schema checksums are atomically persisted locally and do not include arbitrary execution capabilities.
- `C:/Users/123/Desktop/Veyra DLSS Video Player/shaders/CompareComposite.hlsl`: GPU comparison of the same frame, without saving or reading back user materials.
- Test into existing `C:/Users/123/Desktop/Veyra DLSS Video Player/tests/unit` and `C:/Users/123/Desktop/Veyra DLSS Video Player/tests/integration`; The probe only assembles the production module and does not stack the second set of algorithms.

If the project already has a module with the same responsibilities, priority will be given to expansion rather than mechanically creating a new concept with the same name; the final new file will be subject to inspection during construction.

## 10. Five Minute Test Contract

This section is the test design after authorized construction. **These commands or tests were not executed during the writing of this document. **

Users are asked to test for a maximum of five minutes. All newly run tests share an actual cumulative execution budget of up to 300 seconds, including reruns, diagnostics, and manual operation timing; not five minutes per use case. The build is recorded separately, and running tests must not be hidden in the build command to avoid budgeting.

Recommended distribution:

| cumulative budget | Verify content | evidence left behind |
| --- | --- | --- |
| 0–30 seconds | CPU contracts and composite graphs: extent, MFG quantity/PTS, zero residual/default, configuration rejection, repeat cadence | Unit results and failure cases, no actual card required |
| 30–95 seconds | 30/50/60fps synthetic motion short film, 2X/3X/4X calls, content, resources and timing; allocate several representative combinations, not exhaustive Cartesian product | Per-subframe ID/validity, artificial endpoint location, generation ≠ copy/mix, commit interval |
| 95–145 seconds | 1080p→SR4K real-time NR, 4K real-time NR, short segment native 4K; GPU query timestamp | Actual extent, GPU p50/p95 per pass, processing/discarding, normal path without pass-by-pass wait |
| 145–195 seconds | Parameters, B1 comparison, B3 preset, B4 third gear, B5 fault injection, B2 panel, Chinese/full screen | Applied revision, same frame identity, actual gear, desensitization diagnosis, GPU/CPU statistics |
| 195–245 seconds | Short video export represents magnification, H.264/HEVC and audio track, CFR/tail, cancellation; joint inspection | ffprobe actual frame number/duration/audio track, generated and hold are separated |
| 245–300 seconds | Only used for short testing or missing critical items after the first failed targeted fix | Total duration and remaining unverified items; no need to use up if there are no failures |

Test Materials: Non-private clips and images generated by priority projects. Diagnostics allow a small amount of readback of these composites; user captures, game recordings, or desktop screenshots must not be saved by default. Without actively restarting the current application or occupying the capture device, the actual card operation is still performed according to the user's current permission.

### 10.1 Clear acceptance, no promise of physical impossibility

- 2X/3X/4X: True texture count, motion times and CFR/PTS are correct at declared supported sizes/scales; any disabled/reset output does not count towards successful build.
- SR4K real-time: NR is no longer forced to run at 4K, basemaps and output sizes are true; when source 50fps is required, actual sustained processing power and frame drops are reported, and "70fps completed" cannot be written as 35fps multiplied by 2.
- When 50→100 is selected and the hardware/display capabilities are sufficient, the actual measurement submission should be close to the target and have a stable interval; when the screen is not fast enough, the report is limited, and the test threshold is not changed to pretend to display 100 frames in full.
- Doesn't require native 4K NR to hit 60fps. If 4K FG and SR themselves still exceed the budget, bottlenecks will be reported separately. The total line after NR resolution reduction cannot be called real-time without measurement.
- The GPU time consumption uses the GPU timestamp of the query heap; the CPU submission time cannot be used as the GPU pass time. Display scan/photon delays are not measured without measurement equipment or reliable feedback.
- The short test only proves short-term correctness and cannot be rewritten to be 30 minutes durable or compatible with all capture cards. Projects that are under budget are logged as not executed; block completion statements that actually depend on the project, but no longer run in vain all day.

It is recommended to fix the following numerical acceptance criteria when confirming the start of work, and then relax them after seeing the results: after the clear start/reset interval is eliminated from the synthetic constant source, the actual processing rate must reach at least 98% of the source rate; the submission rate without display upper limit must reach at least 98% of the effective target; the ingress discard within the continuous running window shall not exceed 1%; the rational number expected difference between the generated PTS and j/N shall not exceed one output time base tick. Monitor mismatches, SDK disabled builds, or frame pool backpressure must be reported separately and not quietly removed from the denominator. Visual motion content and GPU performance still need to be combined with the aforementioned evidence, and digital pass-through cannot replace content correctness.

### 10.2 Independent acceptance after authorization

The build still uses the current entry point. New function acceptance must be created `scripts/acceptance/repair-v2.ps1`, do not rewrite or forward the old Phase5–7/delivery gate; the second command below is the target entrance that should be provided after construction, and does not yet exist:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "C:\Users\123\Desktop\Veyra DLSS Video Player\scripts\build.ps1" -Root "C:\Users\123\Desktop\Veyra DLSS Video Player" -Preset x64-release
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "C:\Users\123\Desktop\Veyra DLSS Video Player\scripts\acceptance\repair-v2.ps1" -Root "C:\Users\123\Desktop\Veyra DLSS Video Player" -MaxRuntimeSeconds 300
```

The new runner passes the remaining time budget between its own child processes, outputs independent run-id, each command/exit code/time consumption/evidence path, and does not update the Phase5–7 status. You can run the old test binary read-only as a subcheck, but you cannot call the old gate and pass it as the new version conclusion. Build fails before repairing the build without starting the GPU use case. The independent Reviewer reads the real evidence, code differences and missing items; the second round of five-minute testing is not started by default.

## 11. Dependencies, runtimes and prohibitions

Reuse the current local dependencies without building a new one:

| rely | Current local location | Purpose and boundaries |
| --- | --- | --- |
| DLSS SDK 310.7 | `C:/Users/123/Desktop/Veyra DLSS Video Player/third_party_local/nvidia/DLSS_SDK_310.7.0` | NGX header files, DLSSG parameters and existing static libraries; no change to Streamline |
| NVOF SDK | `C:/Users/123/Desktop/Veyra DLSS Video Player/third_party_local/nvidia/Optical_Flow_SDK_5.0.7` | NVOF resources/formats/caps; no longer treat old download folder names as blocking |
| NVENC header file | `C:/Users/123/Desktop/Veyra DLSS Video Player/third_party_local/nvidia/nv-codec-headers` | Existing D3D12 NVENC route; does not package system nvEncodeAPI64.dll |
| local runtime | `C:/Users/123/Desktop/Veyra DLSS Video Player/runtime_local/nvidia` | Use the current absolute path to load rules and do not rely on the current directory of the process |
| Configuration | `C:/Users/123/Desktop/Veyra DLSS Video Player/runtime_local/veyra.ini` | Version migration and new parameters, preserving existing user selections |

DLSSNR still uses the root directory known files to enter the local runtime according to the existing staging mechanism. The identity must be:

```text
nvngx_dlssnr.dll
SHA256 E16BCF15E16E13F527491CDF7845B2FE6521A738D8F7C9C721866A8496E1FC8E
Size   165840496 bytes
Version 310.8.0.0
Signature Valid / NVIDIA
```

You may not download DLLs from Magpie add-ons, run their OTA scripts, extract new DLLs from game/driver cache, disk patch, re-sign, submit or upload the runtime. Existing RenoDX add-ons do not enter the program. Referring to the public functions of Magpie does not mean that you accept GPL source code reuse; this solution is all estimated based on independent implementation. If you want to copy the source code in the future, you must separately clarify the license and distribution plan.

## 12. Documentation, Goal and Recovery Rules

In this round, only this plan and function list will be added, and unlocked status/work records will be updated. The protected control plane is not modified and its hash is not updated.

The next round starts if the user confirms and wants to use the Goal:

1. First point out the difference between the "only 2X, 3X/4X without commitment" in the old rules and the clear new requirements this time; obtain control plane revision authorization before the start of the Goal and list the items to be adjusted.
2. Existing documents requiring coordination include [AGENTS](<C:/Users/123/Desktop/Veyra DLSS Video Player/AGENTS.md>), [Product Specifications](<C:/Users/123/Desktop/Veyra DLSS Video Player/VEYRA_PRODUCT_SPEC_V1.md>), [Construction Manual](<C:/Users/123/Desktop/Veyra DLSS Video Player/VEYRA_AGENT_EXECUTION_PLAYBOOK_V1.md>),[Current delivery plan](<C:/Users/123/Desktop/Veyra DLSS Video Player/docs/ACTIVE_DELIVERY_PLAN.md>) and applicable Goal/Access Control Instructions. Security, licensing, and true evidence rules remain unchanged.
3. `C:/Users/123/Desktop/Veyra DLSS Video Player/loop/CONTROL_HASHES.json` Agents are not allowed to recalculate releases by themselves through preflight; baseline updates require separate explicit authorization and review of differences.
4. The new plan uses R0–R9 atomic tasks, but maintains the current real needs_review/unfinished status and does not create phase checkpoints based on the write plan.
5. During implementation, tasks, failures, new evidence, and the only next action are written into the existing loop file; there are up to three different hypotheses for the same fault that add evidence. Do not fill up the time with "one more round" repeatedly.
6. The same checkout is only written by the main Agent; independent Reviewer is only read. If there is no Reviewer conclusion, please write needs_review and do not claim to have passed.
7. It is prohibited to automatically push, publish, create installation packages or upload artifacts. Technical completion and the public distribution license of a proprietary runtime are two different things.

## 13. Start of construction and final delivery list

Before starting work: keep the existing dirty tree; do not restore the ones deleted by the user `C:/Users/123/Desktop/Veyra DLSS Video Player/validation/fixed_clips/test_h264_1080p.mp4`;Record the used code/EXE/runtime identity, read the current rules, confirm the A1–A7+B1–B5 fixed range and five-minute budget.

It must be reported at the end:

- Which R tasks are completed and which are not verified, rather than a fictitious total completion percentage.
- SR/base/NR/FG/output Actual resolution, the difference between the default real-time file and the native file.
- Actual support for 2X/3X/4X, number of real frames/generated frames/kept frames, target/commit/display differences.
- Parameters that have taken effect, are not confirmed, and are not supported at runtime; whether pictures, videos, and capture entries all receive the same settings.
- Whether B1–B5 passed the same frame identity, GPU time, preset transaction, actual optical flow gear and desensitization diagnosis acceptance respectively; if one is missing, you cannot write "all completed".
- Build commands and exit codes, actual cumulative seconds of testing, evidence paths, known risks, and unique next actions.
- The specific behavior of Chinese and full screen, the software opening method; the device is not connected or the physical latency is not tested and cannot be written as accepted.

The end point of this program is software that is user-operable, has real parameters, real output, and clearly stated limits, not more probe counts, more unverified buttons, or another round of uncapped experiments.
