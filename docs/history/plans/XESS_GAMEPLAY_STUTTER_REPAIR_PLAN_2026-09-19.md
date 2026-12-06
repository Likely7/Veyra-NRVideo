# XeSS game stutter and power fluctuations: investigation and fixes

Date: 2026-09-19. Status: The user subsequently authorized the implementation, the following access issues have been fixed, and local targeted construction and GPU regression have been completed; the actual turning scenario of the affected users still needs to be accepted. Not packaged, pushed or published. The following audit paragraphs describe the pre-modification baseline, and the execution results are at the end of the article.

## Conclusion and Evidence Boundaries

Fluctuating GPU power cannot be directly judged as insufficient graphics card performance. Source frame supply interruption, CPU waiting, historical reconstruction, and GPU workload changes can all cause this phenomenon, and the same timeline needs to be distinguished. There are currently access defects that are sufficient to affect continuity; there are no logs/screen recordings of this batch of users, and we cannot claim that the common root cause has been locked.

Audit baseline:`codex/cross-monitor-20260919`, HEAD `412a19f`, including unsubmitted cross-screen, V original image comparison, etc. that have been modified. This plan does not cover these changes.

## Confirmed implementation issues

### 1. XeLL markup does not cover actual enhancement work (Priority P1)

`src/gfx/XessPresenter.cpp:183` of `beginFrame()` SIMULATION_START/END and RENDERSUBMIT_START are sent continuously immediately after calling Sleep; the call entry is at `src/engine/VideoPresenter.cpp:87`. At this point the Engine has completed graph processing/commit for that source frame and may have waited past the rendering deadline. XeLL does not see the main processing stages, and the timing learned does not represent a complete frame.

Native Intel XeSS 3.0.2 documentation `doc/xell_developer_guide_english.md:294` Sleep is required to be executed at the beginning of the frame, before input sampling, and is the first XeLL call for this frame ID; SIMULATION and RENDERSUBMIT should cover actual CPU preparation and command submission respectively. So this is an access location/timing contract issue and how much stutter actually contributes has yet to be measured.

The current rendering and processing are performed synchronously on the same owner (`EngineController.cpp` of `advanceLive`, `LiveGpuScheduler.h`). When Sleep/Present blocks, subsequent frame fetching will be postponed. XeSS also shares the direct queue/ring; DLSS uses an independent rendering queue, and DLSS cannot be used to prove that this XeSS link is normal.

### 2. Temporary loss of optical flow is expanded to close the provider (P1)

`EnhanceGraph.cpp:1886` use `haveFlow && !reset` Mark motion valid;`VideoPresenter.cpp:135` Nearby add motion validity to enabled, and then `XessPresenter::tag` Call SetEnabled(false) and no longer tag. When recovering, due to `!xessWasEnabled_` Send reset.

Official FG Guide `doc/xess_fg_developer_guide_english.md:885` Finally, the distinction is made clear: resetHistory skips the current frame interpolation but retains the current input; SetEnabled(false) does not retain the history, and recovery requires one more frame of warm-up. Current paths amplify historical disruptions. The specific number of missing frames must be measured based on the status of each frame and cannot be fixedly calculated to be the same for all devices.

The fix must make "User Closed", "Resource Unavailable" and "Current Frame History Discontinuous" become independent states. Only when the current color/depth/MV resource is legal, you can keep provider enabled and use resetHistory to express breakpoints; you cannot submit dangling resources or use the previous frame of motion. Initial/breakpoint frames need to provide contract-neutral guidance. Do not stop frame generation while dragging or turning as a workaround.

### 3. Multiple rhythm transplantation lacks upstream protection (P1, conditional trigger)

`src/gfx/XessPacing.cpp:141` Nearby, bypassed is only added when the internal scheduler is unavailable, and the rhythm of intermediate generated frames is not constrained. fixed upstream `Coldwood1026/OptiScaler` submit `70676c5f037c8c26f1ec355b250a72303cd268da` of `OptiScaler/proxies/XeFGPacing.h:750` Then check the scheduler gate, call PaceFrame if necessary, and avoid repeatedly waiting for the last frame that has been scheduled by the provider.

The local transplant plan does only transplant the scheduler core, omitting wall-clock fallback and timestamp related hooks. This is a coverage gap and does not prove to be triggered by this batch of users. History pan4 and package-xess4 both report bypassed=0, refused=0, this run cannot be attributed to lack of coverage. 2X does not go through this multi-frame patch. If 2X has the same stutter, it should first check the first two items and the source frame interruption.

GitHub read only `git ls-remote https://github.com/Coldwood1026/OptiScaler.git HEAD` return `68d4c37c0c60eeda64234a106bf9d93289d2eb53`;This round of line-by-line comparison is the fixed local version mentioned above, and does not claim to have audited the latest remote source code.

### 4. Existing smoothness indicators miss batch boundaries (P1)

`XessPacing.cpp` The inBurstGaps only counts the intra-batch scheduling return interval, while burstBoundaries only counts the number of times but not the duration, and is not a complete real Present/scan event. So "even within a batch, long pause after a batch" can show the normal average interval.

history `E:/项目/Veyra/logs/xess-view-reset-20260919/package-xess4.engine.log` There is indeed backend=XeSS in the second half (the first half is DXGI), and the intra-batch mean is about 10.37ms; exit scheduled=544/refused=0/bypassed=0. This cannot be used to determine that the entire screen is smooth or that the physical display reaches a certain frame rate.

### 5. Life cycle and statistical concurrency defects (P2)

`XessPacing::install` After holding a non-recursive mutex, calling the snapshot to acquire the lock again on the installed branch will cause a deadlock. Whether there is a repeated installation in the running path requires calling the life cycle test, which is not considered as evidence of continuous turning of stutter. The Hook thread writes statistics and the read lock of the snapshot is not followed by the write side; atomic counting or bounded snapshot delivery is required, and the in-transit callback during unloading is checked. You cannot simply increase the lock on the outer layer of the entire hook and bring the waiting lock into the frame-by-frame path.

## High-risk mechanism, not yet confirmed as the root cause of this batch

1. ** Turning around was treated as a cutting mirror. ** `SceneCadenceAnalyzer.cpp` Using uncompensated SAD and 256-bin histogram,`EnhanceGraph.cpp:1348` Use 64x36 point sampling. Rapid transitions of the same scene to different brightness areas may trigger histogram replacement (SAD > .08 and histogram distance > .9) or hard cut. The current test only has histogram-stable moving textures, which does not cover this case. Inputs such as CPU NV12/RGB/YUY2 are subjected to this judgment; GPU RGB and hardware decoding texture branches do not undergo this CPU analysis, and all window capture problems cannot be attributed to it.
2. **Feedback discontinued. ** capture latest mailbox coverage Drop (`CaptureCardSource.cpp:1123`); Engine changes Drop/previewSkip to historyReset(`EngineController.cpp:1029`). It may cause "owner waiting → mailbox overwriting → reset → frame generation warm-up → output interruption". Keep the real statistics of dropped frames and breakpoint reset, prioritize the waiting sources, and do not ignore Drop.
3. **Duplicate scheduling. ** capture XeSS still uses pairDelay of one source frame interval (`EngineController.cpp:1046,1195,1258`); then enter XeLL and provider.`PresentationScheduler::deadline` Specifically host+(PTS-source)+delay. It is necessary to check whether the delay provided by the provider overlaps with this delay. You cannot directly delete all waiting or real A/B dependencies without verification.
4. **Frame time feedback pollution. ** What is passed in frameRenderTime is the presenter call interval, which may include the previous wait and the source jitter. Intel documentation calls this value the frame time, which can be used for pacing sanity-check on non-Intel GPUs; fill in 0 if unknown. Compare the three diagnostic settings of effective source PTS interval, current value, and 0. The enhanced GPU time consumption cannot be mistakenly filled in with this value.
5. **Turn around visual bug confused with timing stutter. ** Color map cropping, motion/depth full resources and unit mapping need to be verified. Different resource resolutions do not constitute an error in themselves. Officially, low-res MV and letterbox are allowed. The focus of the audit is the spatial domain after cropping, the vector unit after scaling, and the changes in the effective area of the previous frame. The guidelines also require that the size of the interpolation area of the preceding and following frames is the same, otherwise the interpolation can be skipped. You cannot claim to have found a coordinate bug without footage and dimensional evidence.

Excluded error directions:`XessGenerationGate::observe` lie in `if(didPresent && !isCapture)` (EngineController.cpp:1309-1325), it is only used for file playback and cannot explain capture card gate control and frame generation. The file playback gate should still independently audit whether its lateness includes provider active waiting.

## Construction sequence

### A. First create a relevant timeline

Use the same epoch/sourceFrameId/providerPresentId association: capture callback, mailbox frame fetching/overwriting, graph start and end and GPU completion, planned deadline/actual waiting, XeLL Sleep, command submission, Present start and end, provider return. Each reset writes reason, MV validity, SetEnabled change, resetHistory, generated quantity and batch ID.

Use pre-allocated bounded event loops, summary output, and exception before and after windows to avoid per-API sync logs changing results. Complete the original frame/generated frame and batch boundary events; separate scheduling hooks, DXGI calls, and system display events. All time-consuming outputs are P50/P95/P99/max and expiration count, and the GPU power consumption is aligned with the QPC auxiliary criterion.

### B. Fix state semantics and XeLL lifecycle

First fix the duplicate install lock problem and fix the life cycle regression. Then under a legal resource contract, replace the ephemeral SetEnabled(false) with resetHistory. Independently verified XeSS 2X/3X/4X first frame, continuous rotation, true lens cutting, Drop, user close/reopen. The current XeSS provider cap is 4X, 6X is the DLSS path, and acceptance multipliers cannot be mixed.

Increment the XeLL frame ID from the presenter to the actual source frame working starting point of the shared owner, and transfer it to the presenter after processing in batches; after Sleep returns, select the latest input and set the real markers. Make it clear how skipped, failed, and canceled frames end or give up. You cannot sleep on the same ID twice, and you cannot allow submitted batches to be mismatched. Marker changes and pairDelay changes are separated A/B. First confirm the timing, and then decide which clock will uniquely control the presentation of real-time XeSS; the file audio master clock does not change arbitrarily.

If the source owner is still occupied by the wait, the independent owner/queue will be evaluated. Texture leases, descriptors, frame slots, provider thread ownership, GPU fence, exit/resize order must be audited first; the queue is strictly bounded, and smoothness is not exchanged for infinite caching.

### C. Content determination and multi-frame fallback

Use real turning material to prove miscut before changing the detector: Prioritize combining the existing optical flow confidence and motion compensation residuals to check the spatial continuity of the histogram candidates; there is no need to wait for the C frame additionally, and no new normal path pixel readback is required. Avoid only raising the threshold to cause interpolation of real cuts across scenes. Perform targeted verification of the CPU path first, and do not promote unverified logic globally.

Fallback implements adaptation according to the fixed upstream. It first diagnoses the gate status and whether the bypass actually occurs, and then imports the provider time base/last frame ownership protection. Keep sources, fixed commits, GPL licenses, and changes logged in THIRD_PARTY_NOTICES. Only the original DLL is modified and maintained within the process; Sleep must not be unconditionally appended to each generated frame. Verify the two states of provider scheduler and limiter, as well as rate switching and exit.

### D. Acceptance criteria

- Same input/window/refresh rate, XeSS 2X/3X/4X vs. FG off vs. DLSS 4X; 1080p60, 1440p60, 4K30, NR off/on, capture NV12/P010 separate from GPU window capture.
- Each test lasts for 120 seconds (the upper limit of a single test is 300 seconds), covering stillness, slow rotation, rapid 180-degree rotation, switching between bright and dark directions, flash, and real lens cuts; the input frames or authorized materials are retained and the test is repeated with the same motion segment.
- Supplementary testing of middle-key dragging/zooming, full screen/cropping, cross-screen, pause and resume, and magnification switching. There must be no regression where XeSS cannot be opened after dragging.
- First, pass API/GPU debug and resource life cycle inspection; the real cut mirror is still clear reset. Continuous turns in the same scene cannot be enabled/disabled repeatedly without reason; all frame generation stops must have legal reasons and associated events.
- Count the number of long intervals >1.5x, >2x, >3x relative to the target interval for complete output events, and attribute start/real cut/source dropped frames/processing underspeed/scheduling one by one. The goal is to eliminate the extra long gaps in software that don't count interruptions as content that can be generated out of thin air.
- Compare baseline to modified P95/P99, maximum pauses, reset count, and source frame age with the same footage/settings; cannot pass based solely on average FPS or power increase. After fixing one item, repeat the corresponding scenario before moving on to the next item.
- To claim "latency to the eye", external measurements such as camera/photoelectric etc. are required. This software incident only proves the process and system display path, and does not pretend to be a screen scan delay; the local 50 series cannot replace the user's 30/40 series acceptance.

## This round of actual inspection

Read the above product implementation, Intel native SDK documentation, fixed OptiScaler source code, existing pan/package logs, and read-only query GitHub HEAD. The old Desktop/logs/veyra-app.log does have XeSS 2X session and API success records, but it comes from past feedback and lacks correlation with this turnaround scenario, so it cannot be reproduced in this batch. There is no new real machine/GPU/power consumption test, nor is there any proof that the hardware driver itself is problem-free.

Subsequent products are placed in a unified `E:/项目/Veyra/`;Reuse in this round `build/slider-reset-20260919`, use of logs, tests, and temporary directories `xess-gameplay-20260919`. The source code repository only adds source code, tests and documentation.

## Authorization implementation results

- XeLL Sleep is moved before the source frame, simulation/render markers cover preparation and graph submission; frames to be rendered are associated through bounded identity mapping. When the old picture is redrawn and preemptively presented, the overridden preparation number is retired and the new presentation number is used to avoid reverse SetPresentId; this rollback mark does not pretend to overwrite the previous graph work.
- Legally input history breakpoints are submitted to neutral motion + resetHistory, the current frame is retained, and the provider is no longer closed due to the temporary lack of effective optical flow. The real user is turned off, repeated rendering, and original image comparison are still not generated.
- Reproduced 119 COMMON/UAV debugging errors when the retained buffer 2560x1440 and client 960x540 were switched to 800x600. Simply changing the frameRenderTime to 0 or changing the resource lifetime cannot solve the problem; fixing the full buffer interpolation domain and transforming the motion according to the actual contain/zoom/pan will reduce the error to 0 in the same scene.
- new `PresentMotion.hlsl` Output current-to-previous, low-resolution motion pixel units; both front and rear views participate in the calculation, and black borders/cross-borders/reset output zero. The normal link only has GPU pass and does not add pixel readback. Test-specific readback verifies constant vector, 2x zoom, 10% pan, and reset, resulting in approximately (-2,1), (-4,2), (62,1), (0,0) respectively.
- Resources are marked with UNTIL_NEXT_PRESENT/COMMON, submitted to the same queue, and will not be reused before Present returns. Unknown frameRenderTime fills in 0 allowed by the SDK, and does not feed back the waiting presenter interval as the processing frame time.
- Fixed repeated install nested mutex deadlocks and statistical read-write lock inconsistencies; transplanted fixed upstream 15-cycle median fallback, last frame limiter ownership protection; complete hook present return interval including batch boundaries. All measured schedulers are available, and fallbackFrames=0, so the fallback has not yet been verified by the actual provider condition trigger.

Native RTX 5070, driver 32.0.16.1656: 2X/3X/4X recovery, 2X/4X translation and size change regression passed, debug error 0. In the final 4X recovery test, the next frame of the three breakpoints was 3 frames, repeated presentations were not generated, and the numbered exceedance case exited normally. The main program NR + For detailed commands, logs and subsequent continuous test results, see WORKLOG.

Not completed: Affected user game materials, real capture NV12/P010, 30/40 series, power consumption alignment, physical screen delay, and complete resolution/magnification A/B matrix in the solution. The cut threshold has not been adjusted, the capture pairDelay has not been deleted, and all turn stutters have not been claimed to have been cured.
