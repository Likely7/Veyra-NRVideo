# Comparative audit of original plan and current architecture

Date: 2026-09-08. Audit Baseline: Local `f79ef95deb2dc0375e7a2adb936e7d4d4298f93a`. 

> Subsequent decisions and research updates: Users require that export integrity checks remain as they are and do not increase the burden on normal use; the recommendations in Section 6 below to expand each export check will no longer be implemented. Depth, C-frame and new backend are reordered according to measured benefits. For details, see [image quality, 4K super resolution and frame generation optimization plan](../plans/QUALITY_OPTIMIZATION_PLAN_2026-09-08.md). This audit retains the original gap record and does not rewrite content that has not yet been implemented as completed.

## 1. Conclusion and evidence boundaries

There are currently three real entrances and shared GPU enhanced backbone: playback, capture, image processing and video export multiplexing `pipeline::EnhanceGraph`, which contains actual NVOF, SR, NR, parity, residual synthesis and FG calls. Video export uses real D3D12 NVENC. The current project cannot be said to be only a UI or interface shell.

But it is not yet the complete implementation of the original plan. The main gaps are: the complete frame data contract is not connected; Guidance is still embedded in the enhanced graph, and quality verification only implements basic cost gating; there is no real depth inference, C-frame verification or offline bidirectional quality branch; product playback and export actively turn off hardware decoding; subtitles, export format and integrity verification are still narrower than the original scope.

This time it is a comparison of the source code and the plan, not a new round of operational acceptance. The application source code has not been modified, built, RTX / NGX Create/Evaluate, real card or performance testing has not been performed. The "existence of implementation" below does not mean that all current combinations have been run; the static derivation of the problem does not pretend to have been measured visual or latency results. Overall status maintained `Phase 7 / needs_review`. 

## 2. Compare the basis with the approved adjustments

Original baseline:

- [Product Specifications](../../../VEYRA_PRODUCT_SPEC_V1.md): Three-mode product range, frame and Guidance contract, complete quality chain.
- [Construction Manual](../../../VEYRA_AGENT_EXECUTION_PLAYBOOK_V1.md): Specific requirements for shared engines, color parsing, quality verification, depth, hardware decoding, NVENC, subtitles and access control.
- [Project Rules](../../../AGENTS.md), [Competitive product audit](COMPETITOR_AUDIT_2026-09-03.md), [README](../../../README.md) with [work record](../../WORKLOG.md): Boundary and current status.

The following changes are clearly accepted in the future and cannot be regarded as unauthorized deviations:

| Adjustment | The current interpretation should be used | in accordance with |
|---|---|---|
| Default real-time NR allows ~1080p internal processing | High-resolution basemaps are retained, and NR changes are backfilled; native NR is optional, and video export maintains native processing requirements. Real-time files cannot be called native 4K NR | AGENTS top revision; [Fix §3.2–3.5](../plans/REPAIR_EXECUTION_PLAN_2026-09-07.md) |
| Optical flow advances to the source space | The original post-SR optical flow has been changed to source-space NVOF, and then adapted to the resolution and vector scale of NR / SR / FG respectively. | Fix §3.3–3.4 |
| Depth available | The takeover plan allows Motion Only; the repair plan clearly states that "newly connected depth models do not belong to this task". It is still an unimplemented item of the original complete plan. It cannot be said that this round of repairs has deleted the existing models. | [Takeover plan F2](../plans/ACTIVE_DELIVERY_PLAN.md), repair plan line 139 |
| Daily/professional UI, background export process | Replaces the original three tab pages; mode switching reuses the foreground session, and independent local processes call the shared export library | [Dual Mode Scheme §5–7](../plans/UI_DUAL_MODE_EXECUTION_PLAN_2026-09-08.md), line 295 |
| Native DirectShow and capture audio chain | Allow native DirectShow when avdevice is missing; subsequent UI solutions accept volume control of existing DirectShow audio graph | Takeover Plan F5; Dual Mode Scenario Line 284 |
| FG 3X / 4X | It is a subsequent expansion of the scope and cannot be withdrawn on the grounds that the original V1 only promised 2X. | Repair plan §3.4, frame batch and output contract |
| Short test and actual card acceptance | Each test lasts up to 300 seconds, and the total time is not limited to 300 seconds; the current real card experience is subject to user acceptance. The old 30 minute/default native 4K60 threshold should not be reimposed | AGENTS, takeover plan, user follow-up clarification |
| Fail / Unretain partial | Subsequent UI scenarios allow retention for diagnostics; this is different from the original cleanup policy, but is not an unauthorized change. Preserving files does not equate to crash recovery | Dual Mode Solution §7 |

## 3. Original plan and current actual call chain

The core structure of the original plan is:

```text
FrameSource
  → Full FramePacket (rational PTS, duration, color, epoch, GPU ownership)
  → Unify linear work texture
  → Optional SR
  → FrameWindow + GuidanceProvider
      NVOF + multi-signal confidence + optional depth and time stabilization
      A/B live; optional C verification; export bidirectional/future frame verification
  → parity encode → NR → parity decode → FG
  → Subtitles / OSD → FrameSink
```

The actual structure of the current product is as follows. Optical flow advance, NR resolution splitting and residual backfilling are subsequent approved designs:

```mermaid
flowchart TD
    UI[Win32 daily/professional interface] --> EC[EngineController front-end worker thread]
    EC --> FS[MediaFileSource / CaptureCardSource / WIC Picture]
    UI --> JOB[ExportJobManager local subprocess]
    JOB --> VE[VideoExportJob + MediaFileSource]
    FS --> G[shared pipeline::EnhanceGraph instance]
    VE --> G
    G --> IN[AVFrame input and color conversion]
    IN --> LIN [Linear source graph]
    LIN --> FLOW[source space NVOF A/B + cost hard gating]
    FLOW --> ADAPT[FlowAdapt: NR/basemap scale]
    LIN --> SR [optional SR / high resolution basemap]
    ADAPT --> SR
    SR --> NR[optional downsampling → parity → NR → parity decoding]
    ADAPT --> NR
    NR --> RES[NR changes backfill to basemap]
    SR --> RES
    RES --> FG[SDR output conversion → optional FG 2X / 3X / 4X]
    ADAPT --> FG
    FG --> BATCH[FrameBatch: real frame/generated frame, timestamp, resource lease]
    BATCH --> PRE[VideoPresenter + play subtitles / OSD]
    BATCH --> ENC[D3D12 NVENC → MP4 package]
    BATCH --> IMG [real frame texture → WIC image output]
```

The "sharing" here means reusing the same product class and its algorithm implementation, not sharing a GPU object between the frontend and export across processes. The export process has its own devices, graphs and resources, consistent with subsequent scenarios.

Key entry: [EngineController.cpp](../../../src/engine/EngineController.cpp) Lines 66, 83–86, 155; [VideoExportJob.cpp](../../../src/engine/VideoExportJob.cpp) Lines 23, 30, 82; [ExportJobManager.cpp](../../../src/engine/ExportJobManager.cpp);[Actual enhanced image](../../../src/pipeline/EnhanceGraph.cpp) Lines 589–1020.

## 4. Compare item by item

| project | Original plan requirements | Current implementation and judgment |
|---|---|---|
| Platform and inference backend | C++20 / Win32 / D3D12 / Direct NGX; no dependency on ReShade | The main product lines are consistent. There are actual Create/Evaluate calls, not just counting |
| Three entrances share the main trunk | Source → Graph → Sink; the core algorithm does not stay in the probe | There are already real shared graphs, front controllers and export libraries. The level of uniformity of input/output interfaces is still insufficient |
| frame contract | PTS, duration, color, source epoch, GPU ownership integration | The type is defined, but the graph actually receives AVFrame, double milliseconds, reset bool and sequence number; the color and source epoch do not enter the graph with the complete packet |
| Reset | All historical module consumption unified reasons and epoch | There are actual epoch/reset inside the figure, seek, pause and resume, drop, etc. have been processed; the independent ResetCoordinator is not connected to the product call chain, and the complete reason is not connected with the source epoch contract. |
| Optical flow and confidence | cost + brightness residual + boundary/occlusion; quality mode plus two-way verification; smooth weight reduction | There are real NVOF current→previous and /32 conversion; only clear by cost hard threshold, not a complete quality chain |
| depth | Optional DAV2 Small inference, normalization, reprojection, age / Auto fallback | No model inference provider; NR depth constant 0.5, FG constant 0.9. The scope of subsequent repairs has been clarified and the model will not be accepted for the time being. |
| A/B/C and export quality | A/B frame generation; C for quality verification; export using future frames and bidirectional information | A/B frame generation and frame batching are present; C verification and offline bidirectional quality branches are missing. Exporting prescan timestamps is not a future image quality analysis |
| hardware decoding and scene analysis | D3D12VA priority; GPU histogram / SAD / confidence auxiliary cutting mirror | D3D12VA backend exists, product playback and export are set to false. Scene detection only samples the software input branch, and the hardware input branch has no corresponding content analysis. |
| Real-time NR / SR / FG | The original one is the same as working extent, and later it is changed to resolution splitting and residual backfilling. | Subsequent structures are implemented; SR, NR, FG have real paths. It cannot be directly inferred from this that all combinations satisfy real-time performance |
| capture | Capacity 1 mailbox, drop reset, bounded A/B(/C), reliable time and color | The real DirectShow and mailbox are available; the packet does not fill in the duration / colorInfo, and there is a scheduling data problem. Audio uses subsequent accepted DirectShow chains |
| GPU resources | Rotating slots, bounded history, resource pools by type/size, full-image memory budget | There are fixed command / real / generated / NVENC slots and resource leases; there is no product-level QueryVideoMemoryInfo budget and unified resource pool access |
| subtitle | External SRT, first embedded text subtitle, libass basic ASS style; FG post-synthesis | Playback of outboard SRT with post overlay present; inline text subtitles/ASS/libass chain not completed |
| Video export | D3D12 NVENC H.264/HEVC, MP4/MKV, remux/AAC, subtitle strategy | D3D12 NVENC and MP4 are real implementations; MP4 is currently fixed, audio incompatible will be rejected, there is no AAC fallback; complete subtitle processing is missing |
| Export acceptance and recovery | Complete frame number / duration / audio track / beginning and end / non-black verification; failure recovery | After the product is exported, it is only reopened and the first frame is read; special tests have conducted more extensive inspections, but this does not mean that every export is fully verified. Missing task recovery process after restart |
| Quality diagnosis | flow/depth/confidence visualization, reset reason, GPU pass time | GPU times and comparisons are shown; full Guidance visualization is missing. quality_probe self-reports depth disabled and cannot be used as proof of depth completion. |

## 5. Specific problems discovered this time

### 5.1 There are two default interpretations of color, and they are not consistent.

[MediaFileSource.cpp](../../../src/source/MediaFileSource.cpp) Lines 71–90 complete the missing matrix according to SD→BT.601 / HD→BT.709, complete the missing transfer according to BT.709, and record the assumed mark.

But [EnhanceGraph.cpp](../../../src/pipeline/EnhanceGraph.cpp) Lines 694 and 742–744 directly re-read the AVFrame: matrices not explicitly marked as BT.601 go to BT.709; transfers not explicitly marked as BT.709/SMPTE170M go to sRGB. The calling site does not pass packet.colorInfo into the image.

Therefore, for material that lacks tags, the interpretation of the source layer record and the interpretation used by the actual shader can be different. This is a static logical difference that has been located; no test piece was used to quantify the color difference this time. The first fix is to make the parsed ColorDescription the sole basis for all subsequent conversions.

In addition, the current software entry will first convert the RGB image/capture frame to NV12 before entering the linear texture; this causes the RGB input to undergo additional 4:2:0 chroma sampling. The originally planned direct RGB→linear entry should still be completed; specific image quality losses require targeted pattern verification.

### 5.2 The capture duration is missing and FG scheduling uses the wrong default value.

[CaptureCardSource.cpp](../../../src/source/CaptureCardSource.cpp) Line 134 `packet={}` After that, only fill in the PTS, source, serial number, flags and epoch, but not the duration.

[FramePacket.h](../../../include/veyra/pipeline/FramePacket.h) The Rational default value for lines 17–19 is `0/1, known=true`. It is not unknown.

[EngineController.cpp](../../../src/engine/EngineController.cpp) Lines 168–170 clamp this zero duration to `83333` A 100ns unit, which is about **8.33ms**, and is used to capture the timeline lookahead parameter when turning on FG. Real frame period should be approximately 20ms / 16.67ms for 50fps / 60fps respectively.

This proves that the duration currently configured to the scheduler is incorrect. It cannot be claimed that the measured end-to-end delay is equal to 8.33ms, nor can a certain amount of visible stutter be calculated based on this. The fix should unambiguously get the duration from the actual capture format/PTS and correctly distinguish zero values from unknown values.

### 5.3 The existing confidence has not completed the original quality verification

[NvofDensify.hlsl](../../../shaders/NvofDensify.hlsl) Lines 44–48 compute `1-cost/255`;If the value exceeds the threshold, the motion will be cleared directly. If the value is below the threshold, the original vector will be retained. A threshold of 32 is used in the figure. [FlowAdapt.hlsl](../../../shaders/FlowAdapt.hlsl) Only resampling and scale adaptation are performed, and motion is not smoothly attenuated based on continuous confidence.

There is currently no luminance reprojection residual, out-of-bounds/occlusion verification, bidirectional consistency, or depth residual verification. It's not "there is already a confidence texture, so the full confidence chain is also completed". Lines 186–187 of the original manual explicitly require multi-signal verification and smooth attenuation.

Adding a depth model does not automatically fix these problems; both low-quality optical flow and unreliable depth need to be correctly rejected.

### 5.4 hardware decoding interface exists, but the actual product is not enabled

[EngineController.cpp](../../../src/engine/EngineController.cpp) Line 85 and [VideoExportJob.cpp](../../../src/engine/VideoExportJob.cpp) Line 30 both explicitly sets `preferHardwareDecode=false`. Therefore, the decoding of these two entries is currently on the CPU and subsequently uploaded to the GPU; GPU enhancement/GPU encoding cannot be equated to hardware decoding being turned on.

[EnhanceGraph.cpp](../../../src/pipeline/EnhanceGraph.cpp) Scene analysis at lines 688–736 is only performed in the software branch, currently using CPU plots and histograms; there is no equivalent content analysis in the D3D12 input branch. Scenario analysis should be supplemented or migrated before enabling hardware decoding, otherwise the lens cutting signal of the current software path may be lost. This is a static coverage gap and no new hardware playback failure was triggered this time.

### 5.5 Old interfaces with the same name may still cause test results to be misinterpreted

[CMakeLists.txt](../../../CMakeLists.txt) Line 180 replaces the old [core/EnhanceGraph.cpp](../../../src/core/EnhanceGraph.cpp) Incorporate contract testing; line 310 adds the true [pipeline/EnhanceGraph.cpp](../../../src/pipeline/EnhanceGraph.cpp) Connect to the product pipeline.

Old core versions just copy packet/update count; real product graphs have actual GPU/NGX implementation. There are also two sets of core/pipeline concepts such as FramePacket and FrameWindow in the project. The implementation goal of IGuidanceProvider is currently only ZeroGuidanceProvider.

Therefore, we can neither use the old core shell to claim that the product has not been implemented, nor can we use this contract test to prove that the real product chain has passed. In the future, the old test model should be clearly isolated, the product interface should be connected, and the integration test should cover the actual entrance.

## 6. How to converge the architecture

No need to overthrow existing players. Already implemented shared GPU passes, NGX/NVOF adaptations, FrameBatch resource leases, NVENC, and front-end sessions should be retained to complete the data and verification chain around the original quality goals.

It is recommended to execute according to dependencies:

1. **Through the frame contract first. ** Let Source, Graph, and scheduler consume consistent duration, colorInfo, PTS, source epoch / reset reason; first fix the capture duration and default color. RGB entry avoids unnecessary NV12 staging.
2. **Complete the credibility verification of motion. ** cost + luma warp residual + boundary/occlusion to form a smooth trust; place the scene analysis in a position where both decoding paths can be used, then connect and verify D3D12VA.
3. **Connect to the original optional depth provider. ** Model identity, GPU inference, normalization, time reprojection, age and Auto fallback must be implemented together. Determine which content to enable after passing the comparison and verification. "The model has output" cannot be regarded as an improvement in image quality.
4. **Build C/offline quality branch. ** Bounded FrameWindow, bidirectional consistency and future frame verification; decide on default after proving benefits and latency costs, retaining low latency A/B.
5. **Complete product boundaries and resource access. ** MKV / AAC / subtitle strategy, full verification and task recovery for each export, and video memory budget when foregrounding and exporting in parallel.

The next only recommended task: ** Integrate the FramePacket of the real product, first correct the unique interpretation of capture duration and color metadata. ** Only the audit has been completed this time, and this transformation has not been automatically initiated.

## 7. Check records and remaining thresholds

- actually executed `git status --short`, `git rev-parse HEAD`, `rg --files`, `rg -n` and `Get-Content`, check the above solutions, source files, CMake targets and product call points. The work tree is clean when you start the audit.
- Only this report is added and the audit is recorded in WORKLOG; the application source code, EXE, configuration, protection access control, runtime and SDK remain unchanged.
- There is no build/automatic function test this time, no new Create/Evaluate return codes or RTX actual measurement logs; and no real card is run.
- The unified delivery access discrepancy documented in the README is still to be resolved; historical special access cannot replace current full access. The current version of the real card experience is still waiting for user acceptance.
- Items that are not yet complete in the original full product scope cannot be declared complete by simply updating the documentation or adding interface types. Maintain the current stage `Phase 7 / needs_review`. 
