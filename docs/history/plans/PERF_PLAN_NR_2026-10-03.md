# NR / Enhanced pipeline performance optimization plan (2026-10-03, submitted to Codex for implementation)

Source: User request to study the performance practices of SAOG0721/Magpie (the experimental branch of Magpie integrating DLSSNR / RTX Video / DLSS·XeSS frame generation, GPL-3.0, licensed under the same license as Veyra) and the original Blinue/Magpie, move what is available, and continue to dig deeper on its basis. This article was drafted by Claude and no implementation code was written; all "benefits" are estimates and must be measured before being written into the release notes.

## 0. Required reading and restrictions

- material:`E:/项目/Veyra/deps/saog-magpie-research-20261003/`(21 version release notes,`docs_*` Design/review documents,`src_*` Key source code:`DLSSNRFilter.cpp`, `DLSSNRMultiPass.h`, `DuplicateFrameCS.hlsl`, `HalfResOpticalFlow.cpp`); `E:/项目/Veyra/deps/magpie-research-20261003/`(Original Magpie D3D12 fork `DuplicateFrameChecker`, `FrameRingBuffer`, `FrameProducer`). Key points to read:
  - `docs_experimental_reviews_20261001-v0.6.9-dlssnr-overhead.md` + Corresponds to TODO (multi-layer NR whole chain scheduling)
  - `docs_experimental_reviews_20261001-v0.6.9-duplicate-frame-filter.md` + TODO (duplicate frame filtering and cache invalidation rules)
  - `docs_experimental_reviews_20260905-v0.6.5-r9-dlssnr-switching-stutter-REVIEW.md`(Lessons on capturing interrupts, performance monitor unbounded waiting, etc.)
- Borrowed code must indicate the source repository, file and license (GPL-3.0) in the file header.
- Comply with the repository AGENTS.md: independent worktree/build/tests/logs directory (`E:/项目/Veyra/...`), do not change the user driver / NVIDIA App / OBS / RTSS configuration, the data directory is still `user-data-2.0.0`, add Chinese copywriting run `scripts/i18n/extract.py` And complete zh-TW/en/ja.
- Baseline branch: Use the latest integration line at the time (2.0.1 candidate/main, whichever is actual). Notice `worktrees/player-startup-speed-20261003` There are uncommitted changes (`main.cpp`, `EngineController.*`, `QmlPlayerBridge.*`, `SettingsPage.qml` etc.), which may conflict with this plan, please coordinate the merge sequence first. Claude's small plane restored in `claude/rtss-compat-20261003`(28a440b, unmerged), which is in `SettingsPage.qml` A new "Monitoring Software Compatibility" row has been added, and the "Performance" group should be arranged adjacent to it.
- It is not allowed to remove necessary GPU synchronization for framerate, swallow device removal, or treat unready readback results as valid decisions.

## 1. Baseline (native RTX 5070, driver 32.0.16.1656, 2026-10-03)

1080p30 file, NR (community-Lecram-RTX50) + DLSS SR to 4K, log `[player-timing]`: 

| item | P95 |
|---|---|
| gpuNrP95Ms | 5.57 |
| gpuSrP95Ms | 2.8–3.2 |
| gpuFlowP95Ms (NVOF grid4) | 1.2–1.4 |
| gpuResidualP95Ms | 0.24 |
| gpuColorP95Ms | 0.03 |
| enhancementProcessingMs | 9.9–12.1 |

`[reset-lifecycle]`: Turn on NR to rebuild createMs=2377 (where `NGX Init_with_ProjectID` 1.63 s, NR snippet Init_Ext 0.11 s, CreateFeature 0.52 s); then open SR to rebuild createMs=1342 (Init_with_ProjectID 0.92 s). Every rebuild `Shutdown1` Later `Init_with_ProjectID`. The screen freezes during reconstruction.

SAOG branch log (RTX 5070 Ti, 4K level): NR 100% input 15–18 ms, 40% approximately 4–6.5 ms, 25% approximately 2.6–3.1 ms, that is, NR consumption approximately decreases linearly with input pixels.

Conclusion: The overhead is almost all in NGX (NR/SR) and NVOF, and less than 3% in self-written shaders. Optimizations such as shader half-precision, DXC, and descriptor heap are not performed.

## 2. Already have / do not do

- NR "Internal Processing Resolution + Residual Backfill" (the number one optimization in SAOG v0.6.0) Veyra already has:`qml/Veyra/NrLayerEditor.qml` of `nr-resolution`, `GraphDescription.h` of `nrLayersExtent`, `shaders/NrDownsample.hlsl`(average area),`shaders/NrResidualComposite.hlsl`(Edge weighted bilinear). Not redone; the sampling core difference (Lanczos-2 / Catmull-Rom) belongs to image quality and is not included in this plan.
- Half-resolution block matching optical flow, depth estimation: not done (Veyra already has NVOF / AMD OF / GPU-DIS; SAOG itself has abandoned depth).

## 3. Stage 0: Do three experiments first (the conclusions will be written into docs and then followed up)

| experiment | method | decide what |
|---|---|---|
| Can E1 NR instances dynamically change the input size? | Independent test program or test switch: CreateFeature with maximum size (DLSSNR feature id 18), pass smaller input/subarea when Evaluate (refer to the render subrect parameter of DLSS SR), check the return value, screen, and history. Community DLL and official DLL are tested once each | 3b Use "single instance dynamic size" or "pre-built 2–3 size instance switching" |
| Can E2 NGX create an instance in the background thread? | The main thread continues to Evaluate the old instance, and the background thread uses an independent command allocator/list to createFeature on the same device, running for 10 minutes + repeated 50 times | Is 2b feasible? |
| E3 true repeating frame ratio | capture card (user has)/screen capture, records the exact same ratio frame by frame within 60 seconds; host 30/40/60 frame game, video, desktop each section | The real income of 1a and 1b |

Each experiment produces one `docs/PERF_E{n}_*.md`, including the original log path.

## 4. The first stage: big returns, low risks, no change to the picture

### 1a The entire chain of repeated frames is skipped

status quo:`src/pipeline/EnhanceGraph.cpp` About 1834 lines `analyzeLuma` Sampling SAD only for the CPU upload path, the result `out.contentDuplicate` Used only for frame generation suppression (~line 2778) and subject to `desc_.contentRate!=Transport` Limitation; NR/SR/optical flow runs every frame. GPU decoding / D3D12 input (`gpuRgb` branch) without any duplicate detection.

design:
- GPU Accurate Comparison: Reference `DuplicateFrameCS.hlsl`(Gather four-channel comparison, 8×8 intra-group merge + atom flag). SDR vs RGB, HDR/FP16 vs RGBA. Compare the "source of this frame" with the "accepted source of the previous frame" after source color conversion and before NR/SR/optical flow.
- Judgment timing: The comparison results need to be obtained before recording NR. Option A (do it first): Submit the comparison + copyback, CPU and other results to the same queue first (the original Magpie uses D3D11 for small dispatch, about tens of microseconds; Veyra uses D3D12 and also needs to be measured `dupReadbackWaitUs`). Option B (if you wait for obvious results after quantification): Dynamic spot check-gradually extend the check interval after 16 consecutive frames without repetition (original Magpie `DuplicateFrameChecker`: Initial 16 frames, the number of skips is increased to 16), once the hit is repeated, frame by frame is restored. It is forbidden to regard the unready result as any judgment other than "not repeated".
- Hit repetition: Do not advance NR/SR/optical flow history, do not Evaluate, directly re-present the previous enhanced output (follow the existing "re-presentation" path, frame generation is still based on the existing `contentDuplicate` rules processing). The next calculation of optical flow must be compared with the "accepted source of the previous frame", not the skipped repeated frames.
- Cache invalidation (as per SAOG 0.6.9 rules): Parameter revisions, upstream input revisions, resize, color semantic changes, device rebuilds, epoch/seek, capture interruptions all invalidate the cache, and the next frame is forced to be processed completely. Failure output must not become reusable cache.
- Export: The file source also follows the same logic (fewer duplicate frames, and the overhead is one comparison). When exporting, you must ensure that the output frame number and timestamp remain unchanged, only the pixels are reused.

Switch: Settings → Performance → "Skip Duplicate Frames", on by default, preference key `skipDuplicateFrames` (bool). 

log:`[dup-frame] checked= skipped= ratio= readbackWaitP95Us= mode=exact|dynamic`, one row every 10 seconds; Performance Ball added "Duplicate frames skipped xx%".

acceptance:
- On E3 material, the skip rate is consistent with E3 statistics; 30-in-60 material `enhancementProcessingMs` The average value is about half (reported as measured value).
- Video without duplication: The overhead of each frame increases ≤0.1 ms (actual measurement), and the picture is consistent with that when it is turned off frame by frame (300 frames are extracted for comparison).
- Frame generation on/off, NR anti-flicker on/off, seek, pause, resize, HDR one round each, no flicker, no history confusion.
- The number of exported frames, timestamp, and duration are the same as when closed.

### 5a Skip black borders (Veyra does not have it now)

design:
- Detection: Count the maximum brightness of each row/column on the source color (low resolution abbreviation is enough, GPU has small dispatch or reuse existing luma sampling), and the valid area is confirmed only if N consecutive frames (≥60) are consistent; the threshold is conservative (such as linear brightness <1.5% and minimal variance); dark scenes and fade-ins do not change the confirmed area; changes must last ≥1 second before switching.
- Processing: NR/SR/optical flow only processes the effective area, and the black border area is directly filled with black during output (without going through the model). Effective area change = one controlled rebuild (fast rebuild after multiplexing 2a); no rebuild if E1 proves dynamically resizable.
- Only adsorbs the "standard" proportions: 2.39/2.35/2.2/1.85 upper and lower black borders, 4:3/3:2 left and right black borders; no cutting is performed when it is non-standard or the detection is unstable.

Switch: Settings → Performance → "Automatically skip black borders", turned on by default, key `skipLetterbox` (bool). 

log:`[letterbox] active=x,y,w,h ratio= confirmedAfterFrames=`;Performance ball "Black border skipped xx%".

Acceptance: 2.39:1 film sources, 4:3 games, full-frame film sources, dark scene clips, title fade-in clips, one segment each; cropping does not accidentally damage the picture (frame-by-frame comparison to see if it is completely black outside the effective area), NR/SR GPU time is reduced according to the pixel ratio (reported actual measurement).

### 3a Process GPU Scheduling Priority

Design: On launch `D3DKMTSetProcessSchedulingPriorityClass`(gdi32 export, called by function pointer), setting items: normal/high/real-time. The original Magpie #1146 used "high"; SAOG 0.6.1 changed it to "real-time" and improved it based on user feedback; both the original author and Sunshine recorded that "real-time" may make the system unstable. Default is "high". Only log on failure.

Switch: Settings → Performance → "GPU Priority", key `gpuPriority`("normal"/"high"/"realtime"), the change will take effect immediately (can be called repeatedly), no restart is required.

Acceptance: Run a fully loaded GPU program (such as 3D test or game) at the same time, compare Veyra's frame time P95 and the number of dropped frames under normal/high/real-time; record the frame rate changes of the other party's program.

## 5. Phase 2: Eliminate switching stutter

### 2a Preserve NGX core across rebuilds

status quo:`EnhanceGraph` own `coreHost_`(about 1092 lines `std::make_unique<ngx::NgxCoreHost>()`), each rebuild first `Shutdown1` Again `Init_with_ProjectID`. Change parameters in real time `EnhanceGraph::applySettings`(about line 2820), return false before rebuilding.

design:
- Bundle `NgxCoreHost` Promote to the device context level (reuse within the same D3D12 device and the same runtime directory),`EnhanceGraph` Borrow only. The device is rebuilt, the runtime directory changes (community/official NR DLL switching), and after TDR (NGX cannot be reinitialized after the device is reset in the same process, see 2.0.1 records) before it is actually closed/reopened.
- frame generation compatibility patch (Ada/Ampere MFG unlock, DLSSG transfer,`FgCompatibilitySession` prepareDriver / beginInitialization / endInitialization) is hung before and after core initialization: when the frame generation backend or frame generation switch changes, the core will still be fully reopened according to the original process; other reconstructions (NR/SR switch, resolution, number of layers) will retain the core.
- Parameter block: Before rebuilding, confirm that all parameter blocks of the old image are destroyed (the existing "leaked parameter block" detection is retained).
- The closing order remains unchanged: Function → Parameter Block → Core.

Acceptance: Turn on/off NR, turn on/off SR, change the number of NR layers, and change the NR resolution 20 times each.`[reset-lifecycle] createMs` Before and after comparison (target: non-frame generation related reconstruction <0.6 s, actual measurement reported); the backend is still normal after switching frame generation; VRAM does not increase with the number of times (`[vram-watch]`); exit without leak warning.

### 2c Recently configured instance cache

Design: When rebuilding, keep 1 copy of the NR/SR feature (and its texture) of the old image by key (size, model, logo, runtime library). Only keep it if the video memory margin (budget − usage) is greater than its occupation × 1.5, otherwise release it immediately. Directly reuse when switching back to the same configuration, and reset the NR history once.

No switch. log `[feature-cache] hit|miss|evict key= bytes=`. 

Acceptance: NR on → off → on, open createMs for the second time and then decrease (report actual measurement); not retained when the video memory is tight (use `VEYRA_TEST_VRAM_LEAK_MIB` Manufacturing pressure verification).

### 2d start preheating

Design: After the homepage is idle for 2 seconds, the NGX core is initialized in the background and an NR/SR instance is built according to the default preset (the size is the last session source size, otherwise 1080p). When the video is opened for the first time, it will be taken over directly if the configuration matches. User opens video during warm-up: wait for warm-up to complete instead of building in parallel.

Switch: Settings → Performance → "Preheat enhanced components at startup", enabled by default, key `prewarmEnhancement`(bool). Non-NVIDIA graphics cards do not warm up.

Acceptance: After a cold start, open the video for the first time and turn on NR, compare the first frame time and pause (report actual measurement); no video memory is occupied when the switch is turned off.

### 2b background mapping and seamless switching (depends on E2)

Design: When reconstruction is required, the old picture continues to appear on the screen; the new picture is created in a background thread (independent allocator/list, same device and queue); after the creation is completed, the old picture is atomically switched at the frame boundary and released. When the video memory is insufficient for coexistence, the existing paused reconstruction will be returned and a prompt will be displayed.

No switch. log `[graph-swap] buildMs= swapFrame= fallback=`. 

Acceptance: When switching `[present]` There is no gap (maximum presentation interval < 2 frame intervals), audio/video synchronization does not drift; 50 consecutive switching times without leakage or device removal.

## 6. The third stage: automatic adjustment according to load

### 3b Dynamic NR internal resolution (E1 dependent)

design:
- Added "Auto (by load)" option in NR layer "Internal Processing Resolution".
- Budget = frame interval × 0.8 (frame interval is taken as the content frame rate, see 1b; when frame generation is turned on, it is calculated based on the real frame). Watch every 0.5 seconds `enhancementProcessingMs` P95: Downshift one gear if it exceeds the budget, and raise one gear if it is below budget × 0.7 for 3 consecutive seconds. The gear range is 100/85/70/55/40%, the lower limit is 40% (SAOG records that if the size is too small, TDR will occur; the safe lower limit is confirmed in E1).
- Implementation: If E1 is feasible, change the input size of a single instance; otherwise, pre-build two instances of the current file and the adjacent lower file, and reset the NR history once when switching files.
- Exports are not used (exports are always processed in full).

log `[nr-auto] level= budgetMs= p95Ms= reason=`;Performance ball "NR Auto 70%".

Acceptance: Start a GPU full program during playback, and the automatic mode can bring the frame time back within the budget without jumping back and forth (switching ≤4 times per minute); image quality: There is no obvious jump at the moment of switching (screen recording check).

### 1b Recover budget based on content frame rate

Design: After 1a counts a stable content frame rate (such as 30 frames of content in a 60Hz signal), the budget of 3b is calculated based on the content frame interval, thereby automatically raising NR to a higher level. It only takes effect in the "automatic" position and does not require a separate switch.

Acceptance: On 30-in-60 material, after the automatic gear is stabilized, the gear is higher than when the same material is turned off 1a (reported actual measurement), and there is no frame drop.

### 1c Repeat frame rhythm prediction

Design: After the statistics of 1a confirm a stable rhythm (such as the alternation of "old and new" in the 60Hz signal, or 3:2 pull-down), predict whether the next frame will be repeated according to the rhythm: frames predicted to be repeated are multiplexed directly without comparison; frames predicted to be new are processed as usual. A true comparison check is still performed every N frames (initial 8, adjustable); any prediction error (prediction is repeated but the actual situation is different) immediately exits prediction, resumes frame-by-frame comparison, and processes this frame completely as a new frame. Rhythm sources can be reused `SceneCadenceAnalyzer` (`src/core/SceneCadenceAnalyzer.cpp`). 

The main benefit is that it saves comparison and readback waiting at high resolution, and allows the scheduler to know in advance that "the next frame does not need to be counted" (can cooperate with 3b to allocate budget in advance). Do not make a separate switch, just use the "skip repeated frames" switch.

log `[dup-frame] predicted= verified= mispredicted=`. 

Acceptance: The misjudgment rate for 30-in-60, 24-in-60 (3:2), and 40-in-120 materials is 0 (every verification is correct); when the rhythm is broken (the game drops frames, cuts scenes), the prediction is exited within 1 frame; the output when turning off prediction is consistent with that when turning it on frame by frame.

## 7. Phase 4: Structural changes

### 3c queue division of labor

Design: NR/SR/Light Exiled to `D3D12_COMMAND_LIST_TYPE_COMPUTE` queue (normal priority), color output and rendering blit go DIRECT queue (`D3D12_COMMAND_QUEUE_PRIORITY_HIGH`). Existing frame generation independent rendering queue (`src/engine/VideoPresenter.cpp` About 30 lines) first change to HIGH to do a small experiment before deciding to fully split. You must first confirm that NGX NR/SR Evaluate can be recorded on the compute list (if not, just adjust the rendering queue priority).

Acceptance: NR full load + frame generation 2×/3×,`[pacing]` / `[present-cost]` Presents the interval jitter drop (reported as measured).

### 5b file playback and export across frames in parallel

Current status: Optical flow is performed on NVOF standalone hardware, but the main queue `Wait(nvofOutFence_)` After continuing (around lines 2181–2195), the shading unit is idle during this time.

Design: When playing and exporting files (live capture is disabled to avoid adding delays), the NVOF of frame N+1 is submitted in advance during the NR/SR recording of frame N; two sets of flow/conf textures and corresponding fences are required. Export also has two frames in progress at the same time (encoded in the NVENC standalone engine).

Acceptance: Comparison of 8K and 4K export time (target speed increase of more than 10%, actual measurement reported), the output is consistent with the serial version frame by frame; the live capture path behavior remains unchanged.

### 4a/4b multi-layer NR whole chain scheduling + first coarse then fine

Current situation: Multi-layer NR Each layer is re-downsampled from the full-resolution output of the previous layer (~2415 lines), and each layer is stacked back at full-resolution (`compositeNrLayer`, about line 2332).

design:
- 4a: According to SAOG 0.6.9, only downsample once to obtain L0, each layer is directly connected in series at low resolution to obtain LN, and export once `LN − L0`, one upsampling stack. Note that each layer of Veyra has independent residual parameters (`residualSettings`), and SAOG is changed to a set of total parameters, the picture will change; a plan needs to be decided in advance: retain the residual parameters of each layer (applied layer by layer at low resolution) or change to total parameters (requires user confirmation).
- 4b: Allow different internal resolutions of each layer (low resolution in front, high resolution in back) to make a recommended combination of multi-layer NR.

Acceptance: 2/3 layer time `gpuResidualP95Ms` The total processing time is reduced (reported actual measurement); the single-layer picture is consistent with the status quo frame by frame.

### 5c GPU idle during pause

Design: After the pause, complete the processing once and then stop the repeated processing (the rendering will use the existing frames); when only the residual parameters are changed during the pause, the NR output will be reused and only the superposition will be redone (SAOG 0.6.9 "Residual-only does not rerun NR").

Acceptance: After a 30-second pause, the GPU usage is close to 0; during the pause, the residual slider screen changes in real time and the NR Evaluate count does not increase.

## 8. Settings and interface summary

Settings → Add "Performance" group (placed after "Monitoring Software Compatibility"):

| OK | Control | key | 默认 |
|---|---|---|---|
| Skip duplicate frames | switch | `skipDuplicateFrames` | open |
| Automatically skip black borders | switch | `skipLetterbox` | open |
| GPU priority | Normal/High/Real-time | `gpuPriority` | high |
| Warm up enhanced components on startup | switch | `prewarmEnhancement` | open |

Added "Auto (by load)" (3b) to the "Internal Processing Resolution" of the NR layer, which is not selected by default. Preference in `QmlPlayerBridge::setPreference` Register in the whitelist/verification; those that need to be read before Qt starts are placed in `apps/veyra-qml/main.cpp` Preference for reading blocks. New status lines added to the performance ball: repeat frame skipping ratio, black border skipping ratio, NR automatic gear.

## 9. Comparative testing (must be done at every stage)

### 9.1 Control group

| Group | content | use |
|---|---|---|
| A baseline | Version before starting this project (2.0.1 candidate or the same commit of main at that time), full build + packaging | The "before" of all "before and after" comparisons |
| B this stage | After the completion of this phase of the build, new functions will be switched on by default. | "back" |
| B-off | The same build, all new switches are turned off at this stage | Prove that after closing, it is consistent with the behavior and picture of A (regression protection) |
| C external reference | SAOG0721/Magpie Experimental v0.6.9 (official release package, only runs in the isolation directory and does not change anything other than its configuration) | Horizontal reference for NR overhead, switching pauses, and repeated frame skipping rate; for reference only, do not seek to achieve the same number. |

A, B, B-off use the same machine, the same driver, the same NR DLL (the record file version is the same as SHA256), the monitor refresh rate, HDR switch, and window size (fixed 2560×1440 full screen or fixed window) are the same; before testing, close other GPU load programs and record `nvidia-smi` Memory/frequency snapshot.

### 9.2 Fixed material (placing `E:/项目/Veyra/tests/perf-matrix/media/`, record source with SHA256)

| serial number | material | Override |
|---|---|---|
| M1 | 1080p30 real shot/game recording 60 seconds (existing `gta6-1080p30-60s.mp4`) | Basic NR/SR |
| M2 | 4K60 file 60 seconds | High resolution overhead, export |
| M3 | 2.39:1 movie clips (including dark field, fade in and out) | 5a |
| M4 | 4:3 game screen (black borders on the left and right) | 5a |
| M5 | capture card: host 30 frames game running 60Hz signal, 60 seconds (needs to be provided by the user or field capture) | 1a/1b/1c |
| M6 | capture card: 60 frames game | 1a Extra overhead without duplication |
| M7 | 24p content 3:2 pulled down to 60Hz (can be generated with ffmpeg) | 1c |
| M8 | Screen capture: desktop still + window dragging | 1a, 5c |
| M9 | 8K export 10 second clip | 5b |

### 9.3 Configuration matrix (select the applicable row for each material)

| serial number | Enhance settings |
|---|---|
| S1 | NR 1 ply only, 100% interior |
| S2 | NR 1 layer, interior 50% |
| S3 | NR 1 layer + DLSS SR to 4K |
| S4 | NR 2 layers + SR + frame generation 2× |
| S5 | NR 3 layers (coarse first, then fine combination, 4b later) |
| S6 | S3+ simultaneously runs fully loaded GPU programs (for 3a/3b) |

### 9.4 Indicators and capture methods

- Performance: from logs `[player-timing]` Pick `enhancementProcessingMs`, `gpuNrP95Ms`, `gpuSrP95Ms`, `gpuFlowP95Ms`, `gpuResidualP95Ms`; `[present-cost]`/`[pacing]` Get the presentation interval P50/P95/P99 and the maximum value; the number of dropped frames;`[vram-watch]` Video memory peak; process CPU% (psutil samples per second). Run each set 3 times, take the median, and report the min/max.
- Switching pause (second phase):`[reset-lifecycle] createMs/totalMs`; Presentation gap = the time difference between two real Presents before and after the switch; P50/P95 for 20 times of each switch.
- New count:`[dup-frame]`, `[letterbox]`, `[nr-auto]`, `[feature-cache]`, `[graph-swap]` All walks of life.
- image quality / consistency:
  - Items that should not change the picture (1a, 1c, 2a, 2c, 2d, 2b, 3a, 3c, 5b, 5c, and B-off): Export the same material (the export can be reproduced), compare it frame by frame with the export of A, and require it to be consistent frame by frame after decoding (the pixels are exactly the same; if they cannot be completely consistent due to NGX non-determinism, first use A to measure the noise floor twice, and then require that the difference between B and A does not exceed the noise floor), use ffmpeg `-lavfi psnr/ssim` Output frame-by-frame numerical archive.
  - Items that will change the picture (5a black border area, 3b, 1b, 4a/4b): PSNR/SSIM comparison + key frame screenshots side by side (still details, text/UI, thin lines, moving edges, dark parts, highlights), subject to user subjective confirmation; "faster" cannot be used instead of image quality conclusion.
  - Playback (non-export) screen:`scripts/ui-check` Screenshot comparison with keyframes.
- Export: Output frame number, timestamp, duration, and audio track are consistent with A (ffprobe); time consumption and average fps.

### 9.5 Result table template (one copy for each stage, write in `docs/PERF_RESULTS_<stage>_2026-10-xx.md`)

| material | Setting | index | A | B | B-off | C (reference) | change | in conclusion |
|---|---|---|---|---|---|---|---|---|
| M5 | S3 | enhancementProcessingMs average | | | | | | |
| M5 | S3 | Repeated frame skip rate | — | | — | | | |
| M1 | S3 | Presentation interval P99 | | | | | | |
| … | | | | | | | | |

Rules: Only projects that have completed all three groups of A/B/B-off and passed the image quality consistency check can be marked as "complete"; projects with digital degradation or inconsistent images will be rolled back or turned off by default, and the reasons will be stated in the result document.

### 9.6 Scripts

exist `scripts/perf/` New driver script: given the build directory, materials, settings, and times, automatically start (reuse `scripts/ui-check/ui-check.py` switch with existing tests), capture logs with psutil, parse the above metrics, output CSV and draft results table. External reference C only performs manual or semi-automatic recording (does not change anything other than its configuration), and writes the measurement method.

## 10. Delivery and Recording

- Each stage is submitted separately, and the submission information clearly states the before and after numbers of the comparative test in Section 9;`docs/WORKLOG.md` Add items; write stage conclusion `docs/PERF_*_2026-10-xx.md`. 
- Return: repair contract, xbox, Qt Quick, i18n, qml-data, export queue/lifecycle/mp4/mkv, OBS game capture (including compatibility mode), small aircraft automatic compatibility (if merged).
- No publishing or pushing. After completion, the measured data will be reported to the user, and the user will decide whether to advance to the version.
