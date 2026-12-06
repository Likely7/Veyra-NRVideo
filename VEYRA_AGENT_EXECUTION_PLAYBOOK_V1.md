# Veyra Launch V1 Construction Manual

> 2026-09-10: This manual is for historical reference. Users have deprecated old loops, control hash preflight, and early Phase/R0–R12 enforcement order; current fixes must not be blocked by the old entry in this article. The current task is based on the latest user instructions, AGENTS.md, corresponding repair plan and WORKLOG. The still applicable GPU, color, and resource lifecycle contracts continue to be referenced, and the test time does not exceed 300 seconds.

> 2026-09-06 Revision of user authorization takeover: current advancement, five-minute short test and user actual card acceptance `docs/ACTIVE_DELIVERY_PLAN.md` shall prevail, replacing the old strict serial construction/30-minute test/missed equipment blocking all delivery rules below. Historical records are not proof of current adoption.

Version: 1.2 (strong Agent takeover recovery version)

Date: 2026-09-06

Scope of application: Phase 5–7; Phase 0–4 has basic code and historical evidence.
Target audience: Agents who can execute commands and write C++, but should not be forced to guess architecture, parameter direction, or acceptance criteria.

## 0. Authoritative order of this manual

1. security, binary, license and gate rules to `AGENTS.md` is the highest priority;
2. What must the product solve to `VEYRA_PRODUCT_SPEC_V1.md` shall prevail;
3. How to achieve this shall be subject to this document;
4. The only current task starts with `loop/STATE.json` + `loop/BACKLOG.md` shall prevail;
5. What have you really done before? `docs/WORKLOG.md` and `loop/EVIDENCE.md` shall prevail.

The old "capture card/depth/export is not V1" decision has been deprecated. Don't copy old routes back from Git history.

## 0.1 2026-09-06 Takeover conclusion: correct the completion status first

New Agents are not allowed from `STATE.json` The old "Phase 5 passed" literally continues with Phase 6. An adversarial review of the current tree found:

- The checkpoints and measured evidence of Phase 0–4 continue to be valid;
- Feature 18. The individual/combination probes of SR, parity, NVOF, DLSSG, WASAPI, and Present have real value and are not allowed to be overturned and rewritten;
- old `phase5.ps1` Allow only the depth manifest to pass, and put the second 1080p endurance in the 4K check position;
- `src/core/EnhanceGraph.cpp` Only copy the packet and increment the count, and comment clearly that the real GPU pipeline is still orchestrated by the harness;
- `tools/player_probe/main.cpp` About 3600 lines, it is an experimental integration field, not a reusable product engine;
- Although the latest t10 player matrix has solved the teardown crash, all scenes are still FAIL: drift P95 is about 2.8 seconds, and L2/GBV reports a large number of descriptor-uninitialized;
- Phase 7 product documentation is basically non-existent: none `veyra_app`, CaptureCardSource, ImageExportSink, VideoExportSink or full Depth provider.

Therefore Phase 5 must be reopened as `in_progress`, Phase 6/7 locked. Historical Phase 5 commits are only used as a source of component evidence and are no longer `lastGoodCommit`. The current deliverable Launch V1 progress is about 40%, not 75% based on the 6/8 Phase.

## 0.2 Experimental DLSS 5 backend decisions

NVIDIA has officially released DLSS 5 for co-op games, but the public Developer/Streamline package does not yet provide a universal DLSS 5 interface that Veyra can drop-in. The user decided to continue using fixed hash on 2026-09-06 `nvngx_dlssnr.dll` Feature 18 Do local research and development.

Execution meaning:

1. Keep and reuse `DlssNrRuntimeAdapter`, signed snippet and verified parameter contracts;
2. No longer wait for the "official SDK to go online" before construction;
3. It does not mean that the effect is equivalent to the official game path, unless proven by the same source A/B;
4. The runtime continues to be external, can be closed, precise hash verification, and absolute path loading;
5. Do not replace versions from the game, driver cache or network, do not patch, submit, package or upload;
6. When all features are completed but distribution rights are still unresolved, the final status can only be `distribution_blocked`. 

## 0.3 Strong Agent takeover recovery plan (unique execution sequence)

R0–R12 below are the current main construction lines.`loop/BACKLOG.md` Provides checkable atomic items in the same order. Any earlier R items that have not reached the exit 0/Reviewer condition are not allowed to jump to later UI or export.

### R0: Protect the existing working tree and establish a trusted baseline

Purpose: To save the real results that have not been submitted by the original Agent, and to avoid mislabeling the failure status as a checkpoint.

The first set of commands must be executed as is:

```powershell
git status --porcelain=v1
git diff --stat
git diff --check
git log -10 --oneline
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\loop-gate.ps1 -Gate preflight
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\build.ps1 -Root . -Preset x64-release
```

Known takeover baseline: preflight 70/70 and Release build exited 0 on 2026-09-06; there were 31 status entries before the control plane update, and 44 after completing this document rebaseline (including this plan/status modification);`validation/fixed_clips/test_h264_1080p.mp4` in deleted state;`loop/local/fixed_clips/test_av_{1080p,4k}.mp4` Local material has been ignored. The new Agent must re-confirm and cannot copy this result.

action:

- right `git diff --binary` Calculate hash and write JOURNAL as takeover fingerprint;
- Do not perform reset, clean, checkout or full tree format;
- Divide uncommitted code into files by file `keep / repair / generated-or-obsolete`, tabulated in JOURNAL;
- Deletion of version-controlled test pieces first leaves them as they are. R1 changes to deterministically generating corpus, and then separately reports to the user whether the deletion should be submitted;
- The failed code can continue to be repaired in the current working tree, but the failure matrix cannot be submitted as `phase-6:` checkpoint; 
- First run the narrowest NVOF, FG, audio and player probe for the current source code, and write the new run-id to the log to avoid relying on the old t10 file.

R0 evidence of completion: preflight/build exit 0, takeover of diff hash, four-category asset list, no proprietary files tracked. R0 is not a phase gate.

### R1: Rewrite Phase 5 gate, first prove that it will fail

Purpose: Delete the two false entrances of the old gate without deleting the historical log.

Modify only `scripts/gates/phase5.ps1` And a deterministic clip generator serving the gate. The new gate must first exit 1 on the current implementation, at least hit exactly:

- `EnhanceGraph` There is no actual submission of the complete GPU graph;
- When DAV2 is not implemented, it can only report explicit Auto fallback and cannot declare provider completion due to the existence of manifest;
- The native 4K path has no real extent/Feature 18/NVOF/VRAM evidence of the current run;
- The 30 minute requirement cannot be changed to 5 minutes;
- current executable/input/config/runtime hash or run-id is missing;
- The main path occurs with full-frame readback, per-pass CPU wait, or unbounded queue.

New gate input must not rely on deleted tracked MP4s. use `veyra_clip_gen` exist `loop/local/fixed_clips` or this time `logs/phase5/<runId>/inputs` Generate 1080p60 and 4K60 translation/occlusion/cut/ui/particles slices, logging generation commands and SHA256.

New gate must check JSON:

```text
sourceExtent, workingExtent, outputExtent
sourceFrames, processedFrames, nrEvaluateCount, nvofExecuteCount
guidanceProvenance, nonZeroMotionCount, confidenceP05/P50/P95
depthMode, depthFallbackReason, depthAgeP95
resetCountsByReason, sceneCutCount, crossCutHistoryCount
gpuPassP50/P95, normalPathReadbackCount, cpuFenceWaitPerFrame
queueHighWater, resourcePoolPeak, vramBudgetHeadroomMiB
workingSetStart/Peak/End, deviceRemovedCount
exeHash, inputHash, configHash, runtimeHash, runId
```

R1 completion evidence: the new gate fails closed for the current defect; the failure item is consistent with this plan. Never change the threshold first to make it green.

### R2: Complete the data contract to product specifications

current `FramePacket/FrameWindow/GuidanceFrame` It can only be considered a draft. Split and retain compatible migration layers by the following files:

```text
include/veyra/pipeline/FramePacket.h
include/veyra/pipeline/FrameWindow.h
include/veyra/pipeline/GuidanceFrame.h
include/veyra/pipeline/ResetCoordinator.h
src/pipeline/ResetCoordinator.cpp
tests/unit/PipelineContractTests.cpp
```

Must be completed:

- PTS/duration use rational or 100ns integer, disabled `uint64 ptsUs` Unable to express negative/unknown PTS;
- `ColorDescription` Contains format/range/matrix/transfer/primaries/rotation/SAR and assumed flags;
- `FrameFlags` Contains open/seek/cut/drop/duplicate/resize/discontinuity/pause-resume/device-lost/EOS;
- GPU resource is not borrowed naked and has no life cycle information: it carries at least owner slot, expected state, ready fence/value, extent/format;
- `FrameWindow` fixed `prev/current/next` and `lookaheadFrames=0/1/2`, delete a vector that can grow infinitely;
- motion is current→previous, post-SR working pixels; depth R32F; confidence R8_UNORM; record provenance/age/sourceSequence;
- reset is a monotonic epoch, and all SR/NR/FG/NVOF/depth/cadence are consumed in the same real-frame boundary;
- Unit tests cover 8 categories of reset, negative/missing PTS, rejection across epoch history, window capacity cap, and resource fence ownership.

R2 completion evidence: Debug/Release unit tests exit 0; the old probe is still built after adaptation; a set of second contracts is not copied.

### R3: Share the real GPU chain from the player probe EnhanceGraph

Create and actually link in CMake:

```text
veyra_pipeline
  FramePacket/Window/ResetCoordinator/SceneCadenceAnalyzer/EnhanceGraph
veyra_guidance
  ZeroGuidanceProvider/NvofGuidanceProvider/GuidanceValidator/DepthAnythingProvider
veyra_sources
  MediaFileSource (implemented first)
veyra_sinks
  D3D12PresentSink/WasapiAudioSink (migrate first)
```

`EnhanceGraph::process` Must actually be executed and recorded:

```text
ingress color normalize
-> SR bypass or DLSS SR
-> scene/cadence
-> NVOF inputs + execute + densify/cost
-> confidence validation + optional depth
-> parity encode
-> Feature 18 Evaluate
-> parity decode
-> optional DLSSG pair generation
-> bounded post mix/clamp
-> ProcessedFrame(real + optional generated + fences/timestamps)
```

Migration principles:

- from `player_probe` Extract the proven code and leave two copies without copying;
- The backend object is uniquely owned by the render thread, RAII reverse order: Feature→params→runtime→NGX core, NVOF must unregister→release registered textures→destroy/unload;
- create/resize can wait once, using 4–6 slots and GPU fence frame by frame; disable each pass `WaitForSingleObject`; 
- UI, source, and sink must not call private NGX parameters or shader barriers;
- `player_probe` It is finally reduced to parameter parsing, assembling source/graph/sink, running scenario, and writing JSON; the target is less than 800 lines. Unsemantic helpers cannot be mechanically split for line count.

R3 narrowest proof: identity `veyra_pipeline` library was `player_probe` Chained simultaneously with a headless integration test; both produce the same output/config hash and Evaluate count for the same 300-frame input; the old metrics-only graph test must fail.

### R4: Complete Guidance, Depth and reset quality core

NVOF: 

- Use the existing official local `third_party_local/nvidia/Optical_Flow_SDK_5.0.7`;The old "5.0 missing" record in INBOX has been invalidated;
- Reserved B8G8R8A8 input, R16G16_SINT S10.5 `/32`, grid 4, cost R8_UINT and ten sets of displacement evidence in the current → previous frame direction;
- Will `NvOfSession` Bao Jin `NvofGuidanceProvider`, the first frame/reset does not consume the old A;
- At least use cost, luma warp residual, out-of-frame/occlusion to generate confidence; offline and Buffered Quality plus forward/back consistency;
- Confidence Smoothly decays motion without using a single magic threshold to cut all low-texture areas to 0.

Depth: 

- Check first `third_party_local/depth/manifest.json`, it currently only proves the candidate identity, but does not prove that the model/runtime is complete;
- Only DAV2 Small FP16 with clear commercial terms is allowed; lock URL/version/hash/license/input/output/shape/opset;
- establish `DepthAnythingProvider`, the same D3D12 adapter, sequential session, fixed shape; the normal path uses GPU binding, and the entire frame readback/upload cannot be synchronized in the render thread;
- P02/P98+EMA, current→previous motion reprojection, age, residual, scene cut reset; 
- `Auto` Clear Motion Only when missing/late/stale/inconsistent and write the reason in JSON/UI;
- Until the real depth visual/statistics passes, it cannot be `NvofDav2` When the default.

Scene/reset: Expand the existing CPU analyzer to the actual GPU histogram/SAD input; make an integration case for seek, cut, drop, resize, source switch, pause/resume, and device lost, and confirm that the reset epoch values of SR/NR/FG/NVOF/depth are the same.

R4 mass matrix must be output `off/zero/motion/motion+depth/auto`, save flow/depth/confidence/reset visualization and timing. Samples with poor image quality are allowed to have Auto fallback, but must not be silent.

### R5: Re-close Phase 5

Press the gate of R1 to run the full 1080p60 and native 4K60 for 30 minutes each. 4K must be proved by both JSON and resource descriptors. The working extent is 3840×2160; you cannot just look at the window or output file size.

Fixed by order:

1. Release build; 
2. unit/integration/quality corpus; 
3. `loop-gate phase5` exit 0; 
4. New context read-only Reviewer reruns independently;
5. After repairing P0/P1, gate+Reviewer again;
6. checkpoint; 
7. Only then changed STATE Phase 5 back to passed and Phase 6 was unlocked.

### R6: Phase 6 correctness and performance fixes

Deal with existing real failures first, don’t expand functions first.

1. **GBV id=938**: Build the minimum reproduction based on the command list, root parameter, and descriptor index in the error; all slots covered by the root descriptor table are written with valid descriptors or explicit null descriptors before dispatch. It is prohibited to turn off GBV, filter messages or reduce the number of scans to pass.
2. **GPU timing**: Allocate query-heap timestamp for upload, YUV, SR, NVOF input/execute/densify, confidence, parity encode, NR, decode, FG, composite, present; ResolveQueryData can be read asynchronously to a small timing buffer and cannot wait for each frame.
3. **Deserialization**: Target P95 over-budget passes; eliminate duplicate 4K blits, duplicate color conversions, per-pass fence waits, and temporary textures; use keyed resource pool with 4–6 command slots.
4. **A/V scheduler**: WASAPI audio clock is the main one; Player does not lose real source frames. If it is slower than real time, it will explicitly pause/downgrade the feature. It does not allow lateness to accumulate to the second level; seek atomic flush/re-anchor/reset.
5. **FG cadence**: 59/59 truth evidence is retained; the product path once again proves that generated is non-duplicate/non-blend, PTS is a strict midpoint, and cut/duplicate/drop does not cross boundaries.
6. **Latency window**: NR Low Latency=0, FG Low Latency=1, Buffered Quality=2; the queue upper limit is written in the type and JSON, and the actual temporary lack of growth is not used as a constraint.
7. **teardown**: retain the drainQueue and NVOF of s10 and release them in reverse order; run the L0/L1/L2/no-feature matrix after each performance repair, disabled `ExitProcess` Cover up destruction issues.

Phase 6 quick threshold: both 1080p and 4K scenarios `driftP95<=50ms`, drop=0, GBV error/corruption=0, readback=0, natural return. Then ran 4K30/60 for 30 minutes each and Reviewer.

### R7: Building a real application shell and Player tab

Created after Phase 6 gate passes `apps/veyra/veyra_app`, Win32 single process, one render engine, three tabs. First do the Player vertical slice:

- `MediaFileSource`: MP4/MKV/MOV, H.264/HEVC, D3D12VA priority and software fallback with prompts;
- `EngineController`: UI command queue, source/render/audio life cycle;
- `D3D12PresentSink`: Window/full screen, VSync/tearing, resize;
- `WasapiAudioSink`: event mode, pause/seek/stop; 
- Player UI: open/play/pause/seek/loop/fullscreen, output extent, NR/SR/FG/quality; 
- External SRT and first embedded text subtitles; libass synthesis behind FG;
- Diagnostics: runtime identity, Feature state, guidance, reset, FPS, GPU ms, queue, drop, A/V drift; 
- All fallbacks are displayed in yellow in the UI, and Feature failure must not display the original image and claim to be enabled at the same time.

Player tab must drive the same library as probe, and in-UI copy pipeline is not accepted.

### R8: CaptureCardSource and Capture tab

Specific source: FFmpeg `libavdevice` of `dshow`, the device list uses DirectShow COM enumeration friendly name first; the actual opening is still done by FFmpeg library.

Implementation order:

1. CMake/vcpkg confirm avdevice;
2. Enumerate video/audio and real media types;
3. Open user selected 1080p/2160p 30/60 SDR; read back and display actual codec/size/fps/color;
4. video latest-frame mailbox capacity 1, covering the drop and triggering reset; the audio ring is bounded;
5. Connect to the same EnhanceGraph and Present/Audio sink;
6. UI exposes three latency modes and lookahead frames/internal milliseconds;
7. P010/HDR fail closed; Unsupported private device reported explicitly;
8. True 4K60+HDMI audio 30-minute verification. When there is no real hardware, it can only be BLOCKED, and the virtual camera cannot be used to pass the final gate.

### R9: Image export

`ImageSource`/`ImageExportSink` Use WIC: PNG/JPEG decode, EXIF orientation, sRGB full; single frame reset=1, motion/depth Zero, optional SR→Feature18; output write only `.partial`, decode-back checks size/non-black/hash post-atom rename, not overwritten by default. The image mode still calls the shared graph, and it is prohibited to write another Python/OpenCV pipeline.

### R10: D3D12 NVENC video export

Pre-end: Users obtain Video Codec SDK 13.1 from NVIDIA official and put it into `third_party_local/nvidia/Video_Codec_SDK_13.1.0`. If missing, R10 is marked BLOCKED, but R7–R9/R11 can continue without it.

Implementation file:

```text
include/veyra/sink/NvencD3D12Encoder.h
src/sink/NvencD3D12Encoder.cpp
include/veyra/sink/VideoExportSink.h
src/sink/VideoExportSink.cpp
tests/integration/VideoExportProbe.cpp
```

The system must be used strictly `C:\Windows\System32\nvEncodeAPI64.dll` and SDK 13.1 header: query H.264/HEVC/4K/async/input format; pre-allocate 4–8 slots; register D3D12 NV12 resource; input/output fence point; map/encode/unmap per slot, cannot register per frame; read only compressed bitstream; FFmpeg `libavformat` mux MP4/MKV; audio remux or AAC; subtitles copy/convert/explicitly rejected.

When FG 2X, the generated PTS falls strictly in the middle of adjacent real PTS. After completion, ffprobe+self-decode checks the codec, 3840×2160, FPS, frame number, duration, audio track, and the beginning and end are not black. cancel/crash only deletes this job `.partial`, the successful file does not move.

### R11: Product behavior and three-page UI finishing

- Capture/Player/Export three tabs all call the same controller;
- `%LOCALAPPDATA%/Veyra` Save settings, warehouse config only provides default;
- Start dependency/capability check for the first time;
- Recent files/devices;
- source reconnect, device lost recreate; 
- Residual partial/job manifest prompts and recovery/cleanup;
- Exclude runtime, SDK, user media and models when exporting log packages;
- Error classification and actionable messages;
- Apps can still open settings/diagnostics when the runtime is not present, but the DLSS switch fails closed.

### R12: Phase 7 combines gate, reviewer and release status

`phase7.ps1` Must be bound separately in a run manifest:

- 4K30/60 Player 30 minutes each;
- True 4K60 Capture 30 minutes;
- PNG/JPEG corpus; 
- 4K H.264 and HEVC export with audio/subtitle policy and optional FG;
- Setting recovery, device lost/reconnect, cancel/partial recovery, log export;
- Git/package content does not contain proprietary runtimes, SDKs, models, or user assets.

If any of the five groups is missing, exit 1. Only local function checkpoints can be created after Reviewer PASS. STATE= when distribution rights are unresolved`distribution_blocked`;Creating or uploading public installation packages containing experimental DLLs is prohibited.

## 1. Fixed actions for each start of work

Run in the project root directory in sequence. Any failures will be recorded first. Do not modify the gate to release it automatically:

```powershell
git status --short --branch
git log -1 --oneline
rg --files
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\loop-gate.ps1 -Gate preflight
```

Read more:

```text
README.md
AGENTS.md
VEYRA_PRODUCT_SPEC_V1.md
VEYRA_AGENT_EXECUTION_PLAYBOOK_V1.md
docs/COMPETITOR_AUDIT_2026-09-03.md
docs/WORKLOG.md
loop/STATE.json
loop/BACKLOG.md
loop/INBOX.md
```

Don't because `out/` If there is an old exe, it is considered that the current source code has passed. Each piece of evidence must be bound to the run-id, current exe hash, input hash, configuration hash, and runtime hash.

## 2. Current Code: What to Keep

Here are the basics that already exist and should be reused rather than rewritten:

```text
src/base + include/veyra/*
  Logger, HRESULT/NGX result, FileIdentity

src/gfx + include/veyra/gfx/*
  D3D12DeviceContext, 4-slot CommandSlotRing, fence/timestamp

src/ngx + include/veyra/ngx/*
  NgxCoreHost, DlssNrRuntimeAdapter, DlssSrBackend, parameters are defined centrally

src/parity + shaders/Parity*.hlsl
  RenoDX-equivalent proxy encode/decode and CPU golden

src/media + include/veyra/media/*
  FFmpegDemuxer, FFmpegVideoDecoder, D3D12VA shared devices

shaders/YuvToLinearRgb.hlsl
  YUV range/matrix/transfer -> linear RGB

tools/nr_harness, tools/media_probe
  Existing Feature 18 / SR / Video Durable Evidence Entry
```

Phases 0–4 do not include players, capture, export, NVOF, DAV2, or DLSSG. Named existence does not equal functional existence.

## 3. Target directory and target

Add in increments according to the following structure. Don’t cram all classes into `main.cpp`. 

```text
include/veyra/pipeline/
  FramePacket.h
  GuidanceFrame.h
  ResetCoordinator.h
  EnhanceGraph.h

src/pipeline/
  ResetCoordinator.cpp
  EnhanceGraph.cpp
  SceneCadenceAnalyzer.cpp

include/veyra/guidance/
  IGuidanceProvider.h
  ZeroGuidanceProvider.h
  NvofGuidanceProvider.h
  DepthAnythingProvider.h
  GuidanceValidator.h

src/guidance/
  ZeroGuidanceProvider.cpp
  NvofGuidanceProvider.cpp
  DepthAnythingProvider.cpp
  GuidanceValidator.cpp

shaders/guidance/
  NvofInput.hlsl
  NvofDensify.hlsl
  GuidanceValidate.hlsl
  SceneHistogram.hlsl
  DepthPreprocess.hlsl
  DepthNormalizeReproject.hlsl

include/veyra/ngx/DlssFgBackend.h
src/ngx/DlssFgBackend.cpp

include/veyra/source/
  IFrameSource.h
  MediaFileSource.h
  CaptureCardSource.h
  ImageSource.h

src/source/
  MediaFileSource.cpp
  CaptureCardSource.cpp
  ImageSource.cpp

include/veyra/sink/
  IFrameSink.h
  D3D12PresentSink.h
  WasapiAudioSink.h
  ImageExportSink.h
  VideoExportSink.h

src/sink/
  D3D12PresentSink.cpp
  WasapiAudioSink.cpp
  ImageExportSink.cpp
  VideoExportSink.cpp

apps/veyra/
  main.cpp
  MainWindow.cpp/.h
  CapturePage.cpp/.h
  PlayerPage.cpp/.h
  ExportPage.cpp/.h

tests/
  unit/GuidanceMathTests.cpp
  unit/CadenceTests.cpp
  integration/...
```

CMake targets: 

```text
veyra_pipeline    depends base,gfx,parity,ngx
veyra_guidance    depends pipeline,gfx and optional NVOF/DML
veyra_sources     depends media,pipeline,avdevice,WIC
veyra_sinks       depends pipeline,gfx,FFmpeg/WIC/WASAPI
veyra_app         WIN32 executable, owns UI only
veyra_quality_probe
veyra_capture_probe
veyra_export_probe
```

`veyra_app` Not called directly `NVSDK_NGX_*`, does not directly manage NVOF sessions, nor write shader barriers. It only assembles source/graph/sink and state.

## 4. Local dependency placement

All local/license-bound content is in the gitignore directory. Copying prohibited `src` or submit.

```text
runtime_local/nvidia/
  nvngx_dlssnr.dll
  nvngx_dlss.dll
  nvngx_dlssg.dll
  runtime-manifest.json

third_party_local/nvidia/DLSS_SDK_310.7.0/
  include/
  lib/Windows_x86_64/

third_party_local/nvidia/Optical_Flow_SDK_5.0.7/
  NvOFInterface/
  Common/NvOFBase/
  NvOFBasicSamples/...

third_party_local/nvidia/Video_Codec_SDK_13.1.0/
  Interface/nvEncodeAPI.h
  Samples/NvCodec/NvEncoder/NvEncoderD3D12.*

third_party_local/microsoft/windowsappsdk.ml/1.8.2124/
  include/
  lib/native/x64/
  runtimes-framework/win-x64/native/

third_party_local/models/depth-anything-v2-small/
  model_fp16.onnx
  LICENSE.txt
  manifest.json

third_party_local/models/video-depth-anything-small/
  model.onnx # Only required for actual selection of offline high-quality implementation
  LICENSE.txt
  manifest.json

third_party_local/ffmpeg/bin/
  ffprobe.exe
  LICENSE.txt
  manifest.json
```

### 4.1 Known to exist

- root directory `nvngx_dlssnr.dll` and `runtime_local/nvidia/nvngx_dlssnr.dll`; 
- `runtime_local/nvidia/nvngx_dlss.dll`; 
- `third_party_local/nvidia/DLSS_SDK_310.7.0`; 
- `third_party_local/nvidia/Optical_Flow_SDK_5.0.7`, including `NvOFInterface`, D3D12 header/sample and EULA; its code has built and completed the NVOF synthetic displacement probe, but it is still not allowed to be submitted;
- Within SDK `lib/Windows_x86_64/rel/nvngx_dlssg.dll`: 7,519,856 bytes, version `310.7.0.0`, SHA256 `135EAF0733C1E37381A8C28ABCF7A862404A54132B81787C04E35D09EFC5E36F`, Authenticode `Valid / NVIDIA Corporation`; has been staged, DLSSG capability/Create/Evaluate and 59/59 truth probe have passed, product Phase 6 has not yet passed;
- vcpkg FFmpeg decode dependency.

### 4.2 Current external blocking

- Optical Flow SDK 5.0.7 already exists; don't write it as external blocking anymore. Video Codec SDK 13.1 is still missing and users need to obtain it officially from the NVIDIA Developer Program; Agent is not allowed to click consent for the user;
- The depth model, Windows App SDK ML/ORT package and ffprobe binary must record the source, version, SHA256, and license before use;
- The capture gate requires a real capture card and loopback signal that Windows can enumerate and provide 4K60 SDR + HDMI audio.

When dependencies are missing, first complete the interfaces, CPU golden, shader, synthetic gate and UI that do not depend on it. Only write when you actually get to the hardware integration task `INBOX` And block; don't wait in vain initially.

### 4.3 runtime staging

continue to use `scripts/stage-runtime.ps1` Security principles: only copy from known absolute paths; verify size/hash/signature before and after copying; record source path and timestamp in manifest. When adding a new DLSSG, only `third_party_local/nvidia/DLSS_SDK_310.7.0/lib/Windows_x86_64/rel/nvngx_dlssg.dll` Copy and match the lock identity above; you cannot just pick up a version from GitHub release or the game directory.

Any runtime hash changes are new experimental variables; new evidence must be created and old gates must not be reused.

## 5. Build the switch

Keep and use:

```cmake
VEYRA_ENABLE_EXPERIMENTAL_DLSSNR
VEYRA_ENABLE_DLSS_SR
VEYRA_ENABLE_DLSS_FG
VEYRA_ENABLE_NVOF
VEYRA_ENABLE_D3D12_DEBUG
```

New:

```cmake
VEYRA_ENABLE_DEPTH_DML       # default OFF
VEYRA_ENABLE_CAPTURE_DSHOW   # Windows default ON when avdevice exists
VEYRA_ENABLE_EXPORT          # default ON when WIC + FFmpeg exist
VEYRA_ENABLE_NVENC_D3D12     # release export default ON; dependency missing -> configure fail
VEYRA_WINDOWS_ML_ROOT        # local extracted package
VEYRA_DEPTH_MODEL_ROOT       # local model directory
VEYRA_VIDEO_CODEC_SDK_ROOT   # local Video Codec SDK 13.1 root
VEYRA_FFPROBE_EXE            # validation only; absolute path, not baked into source
```

Rules: When the function switch is ON and the dependency is missing, CMake configure will directly fail and write the exact missing path; you cannot compile a fake backend that silently changes to Zero at runtime.

exist `vcpkg.json` Add to FFmpeg `avdevice`, and fixed the libass/FreeType/HarfBuzz version for subtitles. Don't introduce OpenCV/Python for capture. The first UI uses Win32 and does not add WebView2/Gradio.

## 6. Threads and queues

Fixed owner:

```text
UI thread            Win32 message loop; never blocks on long GPU/FFmpeg work
source thread        file demux/decode OR dshow capture
render thread        sole owner of EnhanceGraph and all NGX calls
audio thread         WASAPI event-driven render
export writer thread consumes bounded NVENC bitstream packets and libavformat mux
depth worker         one DML session, sequential Run only
```

Different modes:

| model | video source queue | Strategy |
|---|---:|---|
| Capture ingress | 1 | The new frame overwrites the unprocessed old frame; drop++; next frame reset |
| Capture graph window | 2 or 3 | FG Low Latency remains A/B; Buffered Quality remains A/B/C; will never continue to grow |
| Player | 4 | backpressure; no source frame loss; audio master |
| Export | 4 | backpressure; never lose source frames; if the writer is slow, the producer will be blocked |

1080p GPU command slots 3–4, 4K uses 4–6 and dynamically rejects over-provisioning based on the memory budget. Feature create/rebuild can wait once; frame by frame cannot be after each pass `WaitForSingleObject`. Only use fence to establish dependencies when resources are reused across queues, NVENC slots, or present.

4K resource discipline: A 3840×2160 RGBA16F texture is about 63.3 MiB and cannot be temporarily created in each pass/frame. Create button `workingExtent/format/flags` Keyed resource pool, records current/peak allocation; called before starting 4K graph `IDXGIAdapter3::QueryVideoMemoryInfo`, all NGX internal estimates, swapchain, decode surfaces, A/B/C history, motion/depth/confidence, and NVENC slots are included in the budget. Reference RTX 5070 12 GB gate requires running peak and still retaining at least 1.5 GiB budget headroom.

Window fixed definition for delayed mode:

```text
NR Low Latency: current=B, prev=A optional, next=null; do not wait for C; FG off
FG Low Latency: prev=A, current=B, next=null; A½ is generated after B arrives; lookaheadFrames=1
Buffered Quality: prev=A, current=B, next=C; C only verifies A/B guidance; lookaheadFrames=2
Export Quality: file-level bounded lookahead; not subject to interaction latency threshold
```

`lookaheadFrames` It's data dependent, not latency measurement. The steady-state additional display delay theoretical lower limit of the FG pair is approximately `0.5/f + graph/pacing`, conservative scheduling may be close to `1/f`; Adding C usually adds about `1/f`. The delays already caused by the capture card cannot be offset against these dependencies. If the player uses HDMI passthrough control, Veyra's buffering only affects the viewer/recording; if the player watches the Veyra window control, the UI does not enable Buffered Quality by default.

The revenue priority is fixed: B makes A↔B bidirectional flow/occlusion/intermediate frames possible, which is the main improvement; C is only used for acceleration, depth temporal stability, cut confirmation and trust refinement, which is the minor improvement. When the quality data does not prove that C is profitable, Auto must fall back to A/B and cannot be forced to wait one more frame just because the mode name is more advanced.

The specifications for post-frame/bidirectional flow are based on the NVIDIA NVOFA FRUC guide:<https://docs.nvidia.com/video-technologies/optical-flow-sdk/nvfruc-programming-guide/index.html>. It illustrates consecutive previous/next frames and forward/backward flow; Veyra does not use FRUC to pretend to be DLSSG.

## 7. Unified interface

Implement the interface and fake providers first, then touch the hardware:

```cpp
class IFrameSource {
public:
    virtual SourceInfo info() const = 0;
    virtual Result start() = 0;
    virtual SourceReadResult read(FramePacket&, AudioPacket*) = 0;
    virtual Result seek(Rational) = 0; // unsupported for capture/image
    virtual void stop() noexcept = 0;
};

class IGuidanceProvider {
public:
    virtual Result initialize(const GuidanceConfig&, D3D12DeviceContext&) = 0;
    virtual Result produce(const FrameWindow&, GuidanceFrame&) = 0;
    virtual void reset(uint64_t epoch, ResetReason) noexcept = 0;
};

class IFrameSink {
public:
    virtual Result begin(const StreamDescription&) = 0;
    virtual Result consume(const ProcessedFrame&) = 0;
    virtual Result end() = 0;
    virtual void cancel() noexcept = 0;
};
```

`FrameWindow` save explicitly `prev/current/next`, respective PTS/sequence and `lookaheadFrames`. `next` Missing is not an error; the provider can only perform causal algorithms consistent with the current schema. DLSSG does not receive any third frame C; C is used only for Veyra's own consistency/depth/cut/trust calculations.

The true definition of the interface can be adjusted syntax, but must not be lost: PTS/duration/sequence, color metadata, source flags, reset epoch, provenance, fence ownership, lookahead/cancel/EOS.

## 8. Feature 18: Don’t change the approved protocol

### 8.1 runtime and calling path

`DlssNrRuntimeAdapter` continue from `runtime_local/nvidia/nvngx_dlssnr.dll` Absolute path loading, restricted search flags, parsing and verification one by one:

```text
NVSDK_NGX_D3D12_Init_Ext
NVSDK_NGX_D3D12_CreateFeature
NVSDK_NGX_D3D12_EvaluateFeature
NVSDK_NGX_D3D12_ReleaseFeature
NVSDK_NGX_D3D12_Shutdown1
```

Use the signed-snippet App ID that has been tested `0x0876232C` and caller compatibility adapter. Not allowed:

- patch DLL file;
- Rename addon to DLL;
- Change back to the failed normal core Feature 18 path;
- Omit SEH/result logging;
- Copy the private parameter code in UI/source/export.

### 8.2 Create parameter types

The only true source of a string is `include/veyra/ngx/DlssNrParameters.h`. Current neutral same resolution create:

| parameter | setter | value |
|---|---|---|
| `DLSSNR.Width/Height` | U32 | NR input extent |
| `DLSSNR.InputWidth/InputHeight` | U32 | NR input extent |
| `DLSSNR.OutputWidth/OutputHeight` | U32 | NR output extent |
| `DLSSNR.Output.Width/.Height` | U32 | NR output extent |
| `DLSSNR.Upscaling` | U32 | 0; SR is an independent pre-pass |
| `DLSSNR.Scale` | F32 | 1.0 |
| `DLSSNR.ScalingRatio` | F32 | 1.0 |
| `DLSSNR.Hint.Render.Preset` | I32 | Verified profile value, default 0 |
| `Width/Height` | U32 | output extent |
| `PerfQualityValue` | I32 | Current baseline 1 |
| `CreationNodeMask/VisibilityNodeMask` | U32 | 1 |

For any new NR parameters, first do one-variable A/B in the harness, record the type, value, result and output hash, and then enter the UI.

### 8.3 Evaluate resources and parameters

```text
DLSSNR.Color   -> parity encoded Proxy
DLSSNR.Output  -> Raw Neural output
DLSSNR.MVec    -> GuidanceFrame.motion or explicit ZeroMotion
DLSSNR.Depth   -> GuidanceFrame.depth or explicit ZeroDepth
```

BaseX/BaseY/Width/Height of all Color/Output/MVec/Depth subrects are set every frame and cannot rely on legacy parameters.

| parameter | setter | rule |
|---|---|---|
| `DLSSNR.MVecScaleX/Y` | F32 | After the consumer adapter, it is 1.0; if the source extent is not adapted, it must be deduced and recorded using synthetic translation slices. |
| `DLSSNR.DepthInverted` | I32 | Consistent with the actual depth convention; estimated baseline is fixed and A/B |
| `DLSS.Indicator.Invert.X/Y.Axis` | I32 | baseline 0 |
| `DLSSNR.Enabled` | I32 | 1 |
| `DLSSNR.Reset` | I32 | `ResetCoordinator.epoch` Change first frame to 1 |
| `DLSSNR.Style` | I32 | UI value; default 0 |
| `DLSSNR.Intensity` | F32 | 0–2; default 1 |
| `DLSSNR.LocalToneStrength` | F32 | Default 1 |
| `DLSSNR.LocalStructureStrength` | F32 | Default 1 |
| `DLSSNR.SkinStructureStrength` | F32 | Default -1 |
| `DLSSNR.UseAutoMask` | I32 | Default 0, only open after independent A/B |
| `DLSSNR.UICorrection` | I32 | Playback/export defaults to 0; burning UI is not equivalent to game UI resource |

Each frame log contains at least frame sequence/PTS/reset epoch, guidance provenance, resource extent/format/state, Evaluate result/SEH, GPU ms, and output hash sampling.

## 9. Color and parity

Unified working format:`R16G16B16A16_FLOAT` linear. Feature 18 proxy/raw continues to use the verified encode/decode of Phase 2, and does not present the raw output directly.

The ingress of each source must be explicit:

```text
pixel format: NV12 / YUV420P / YUY2 / BGRA ...
range: limited/full
matrix: BT.601/709/2020
transfer: sRGB/BT.709...
primaries
rotation/sample aspect ratio
```

When metadata is missing, predictable rules with logs are used: SD defaults to 601, HD SDR defaults to 709; the UI displays "assumed". Don't adjust the NR intensity based on "it looks a bit gray" to cover up color errors.

Output SDR is BT.709 limited (video) or sRGB full (PNG/JPEG). Only do one output transfer.

## 10. DLSS SR

Reuse `DlssSrBackend` and Phase 4 passed absolute runtime path fixes. Product graph rules:

- When output and source are the same size, bypass, count `srBypassCount`; 
- When the output is larger, first SR, then parity/Feature 18;
- V1 SR explicitly uses Zero Guidance; it cannot wait for later generated NVOF/DAV2 from post-SR frames and is prohibited from forming `SR -> NVOF -> SR` circular dependencies;
- The SR output is defined as `workingExtent`. NVOF, DAV2/confidence, Feature 18 and DLSSG all consume this extent; when SR bypass `workingExtent == sourceExtent`; 
- SR only uses official SDK 310.7 header/helper;
- Render/output subrect, jitter, motion scale, exposure are explicitly set for each frame;
- Doing SR from the final pixel does not have the game's native subpixel jitter, baseline jitter=0, and cannot be promoted as equivalent to the game's SR;
- If synthetic jitter is implemented later, we can only do experiments with it turned off by default, and we must prove that it does not flicker;
- SR output needs to be truly non-black/non-constant and different from bilinear baseline; it cannot just look at `Available=1`. 

Phase 5’s first quality task combines real video `SR -> NR` String together, you cannot continue to replace the product sequence with a stand-alone SR harness.

## 11. NVOF motion

### 11.1 Header files and dynamic libraries

- include only from `third_party_local/nvidia/Optical_Flow_SDK_5.0.7/NvOFInterface` with the package `Common/NvOFBase`; 
- runtime only `C:\Windows\System32\nvofapi64.dll`; 
- `LoadLibraryExW(..., LOAD_LIBRARY_SEARCH_SYSTEM32)`; 
- parse `NvOFGetMaxSupportedApiVersion` and `NvOFAPICreateInstanceD3D12`; 
- No `nvofapi64.dll` Copy into the output or installation package.

### 11.2 Initialization

Strictly refer to the structure size/version of SDK 5.0 D3D12 sample:

1. Query API version;
2. `nvCreateOpticalFlowD3D12` Using the same D3D12 device from Veyra;
3. query supported input/output/cost formats and grid;
4. Select performance preset; give priority to the 4x4 grid supported by the hardware, and then densify;
5. Create current/previous ABGR8 input, S10.5 vector output, cost output;
6. Register resources and save handle;
7. Create app fence point and OF fence point;
8. Resize/device lost unregister/destroy/recreate in reverse order.

NVOF context is used by a single thread and is not called concurrently.

### 11.3 per frame

```text
current/previous post-SR linear color (when SR bypass is ingress color)
 -> NvofInput compute: explicit linear->sRGB, verified channel order
 -> signal app input fence
 -> nvOFExecuteD3D12(current, previous, output, cost)
 -> graphics queue waits OF output fence
 -> NvofDensify: int16 S10.5 / 32 -> RG16F workingExtent pixels
 -> cost -> confidence
 -> GuidanceValidate
```

The first frame, reset frame, does not call the flow with the old previous, and releases Zero Motion + reset. Afterwards current becomes previous.

Direction gate: Generate known rightward movement `+8 px/frame` pattern; residual should drop significantly after warping current to previous. If the results require `-8` It is correct to modify the direction of the provider and not flip it randomly on the consumer.

### 11.4 confidence

Minimum four items:

- NVOF cost; 
- forward/back error (can be done every frame according to the budget in real time, but must be done offline);
- luma warp residual; 
- out-of-frame/occlusion mask. 

Add depth residual when available. final `confidence` 0–1, motion multiplied by smooth confidence; don’t hard threshold causing edge breakage. Visualization and statistics p05/p50/p95 must be provided.

## 12. Depth Anything

### 12.1 Model and runtime

First choice is the Depth Anything V2 Small FP16. Model catalog `manifest.json` Must contain: URL, download date, SHA256, input/output name, shape, opset, license, commercial availability determination. If any item is unknown, it will not enter the release gate.

Windows ML/ONNX Runtime DML uses a fixed package and must:

- Same adapter/device as Veyra;
- `SessionOptionsAppendExecutionProvider_DML1(IDMLDevice*, commandQueue*)`; 
- disable memory pattern; execution mode sequential; 
- Fixed input shape;
- The same session is not concurrent `Run`; 
- Use I/O binding/device tensor to keep input and output on the GPU;
- If the current package cannot safely bind the Veyra D3D12 buffer, first implement bounded asynchronous staging but explicitly count, Capture `Low Latency` Depth is turned off by default. Disable synchronous render thread waiting for CPU inference.

### 12.2 preprocess/postprocess

Preprocess shader: 

- letterbox/resize to model shape;
- RGB order and normalization are defined item by model;
- FP16 NCHW buffer; 
- Logging crop/scale to map back to source extent.

Postprocess: 

- Check finite;
- Calculate P02/P98 and update EMA;
- mapped to `[0,1]` R32F; 
- Clearly define near/far and `DepthInverted`; 
- motion reprojection previous depth;
- Current inference and reprojected history are mixed according to confidence/residual;
- scene cut/reset clears EMA/history;
- The depth result contains source sequence and age and cannot be used after expiration.

### 12.3 Scheduling

```text
Low Latency: off or interval 8, never block current frame
Balanced: interval 4, reproject between results
Export Quality: interval 1 or Video Depth Anything Small, no dropping
```

Auto degradation order: stable depth -> motion only -> zero. Log/UI state the reasons: missing model, late result, age, residual, cut, DML failure.

Do not copy GPL code from Magpie. Algorithm ideas need to be implemented independently, and class names/organizations/codes cannot correspond mechanically.

## 13. SceneCadenceAnalyzer

GPU generates 64-bin luma histogram and 160×90 thumbnail SAD. Inputs include: NVOF confidence summary, PTS delta, sequence gap, duplicate hash.

Recommended baseline (then solidified by corpus, cannot be adjusted without evidence):

```text
hard discontinuity: seek/source switch/resize/drop -> immediate reset
probable cut: histogram distance high AND (SAD high OR confidence collapse)
duplicate: perceptual hash equal + SAD extremely low
flash: histogram high but motion/edge structure remains coherent -> do not reset unless next frame confirms
```

output `CadenceDecision`: normal/cut/duplicate/drop/discontinuity, with each score. It is the only content analysis input to ResetCoordinator.

## 14. DLSSG 2X

### 14.1 Integrated sources

Only use local official DLSS SDK 310.7:

```text
nvsdk_ngx_helpers_dlssg.h
nvsdk_ngx_defs_dlssg.h
nvsdk_ngx_params_dlssg.h
doc/DLSS-FG Programming Guide.pdf
sample (if the local SDK has it)
```

Also cross-check resources, frame constants and pacing with NVIDIA's public DLSS-G integration guide:<https://github.com/NVIDIA-RTX/Streamline/blob/main/docs/ProgrammingGuideDLSS_G.md>. Veyra is still directly NGX and does not introduce the Streamline runtime.

Don't copy the Magpie GPL implementation, and don't copy the unlicensed repository.

### 14.2 backend

`DlssFgBackend` Encapsulate capability/create/evaluate/release. Records before Create: GPU architecture, driver, HAGS, runtime hash/version, MultiFrameCountMax.

The initial launch only requests 2X (1 generated frame per pair of real frames). Resources contain at least what the SDK helper requires:

- current/previous real color (after Feature 18, before UI);
- motion; 
- depth or explicit ZeroDepth;
- output interpolated; 
- camera/constants, frame id, reset; 
- For HUD-less/UI/UIAlpha/BidirectionalDistortionField/OutputReal that will never be provided, press the official header setting `ResourceNeverProvided_Flags`, floating texture cannot be passed.

Motion scale cannot inherit Feature 18 values. Confirm according to the official DLSSG header definition and synthesize the translation slice; before the result is confirmed, `{1,1}` and `{1/width,1/height}` They are all called diagnostic candidates and should not be used as propaganda.

### 14.3 cadence

generated PTS = for DLSSG output `(prevPTS + currentPTS)/2`. Presentation order: previous real (submitted) → generated → current real. Parameters, reset and quality mode are only changed at the real-frame boundary.

Cut mirror/duplicate/drop/seek: Do not generate cross-border frames; reset backend; directly present current real.

Prove that generated frame is true:

- Evaluate success and output resource is not empty;
- generated hash!= previous hash; generated hash!= current hash; 
- generated is not a simple 50/50 blend (pixel residual versus blend baseline exceeds a fixed threshold);
- It is known that the object in the translation film is located at a reasonable intermediate position;
- 60 real frames yield strictly 59 usable intermediate frames (no generation before the first frame), and the time is monotonic.

## 15. Three sources

### 15.1 MediaFileSource

Combine existing `FFmpegDemuxer` + `FFmpegVideoDecoder`: 

1. demux saves stream time_base, PTS, duration, rotation/color metadata;
2. priority `AV_PIX_FMT_D3D12` Share Veyra device;
3. decode surface via YUV shader to linear RGBA16F;
4. seek: `av_seek_frame`/`avformat_seek_file`, flush codec, increment reset epoch; 
5. EOF complete drain;
6. The audio packet is sent to an independent decoder (newly added) and converted to WASAPI mix format;
7. The player uses audio clock as the master, and the export uses the source PTS as the real source.

### 15.2 CaptureCardSource

Open vcpkg FFmpeg `avdevice`, call `avdevice_register_all()`, `av_find_input_format("dshow")`. 

Enumeration can be done with the dshow device listing callback or a standalone security probe; do not parse localized stderr as a long-term API. If FFmpeg does not yet have a stable enumeration API, you can use Windows DirectShow COM to enumerate friendly names, and then pass the precise name selected by the user to dshow input.

Opening a dictionary at least attempts to explicitly select it from the user:

```text
video_size=<1920x1080 or 3840x2160 selected from the device's real modes>
framerate=60
pixel_format/device-specific format
rtbufsize=<bounded>
fflags=nobuffer
flags=low_delay
probesize/analyzeduration kept small but nonzero
```

After opening, read the actual stream codec/size/fps/color; if inconsistent, the UI will display the actual value or fail, and cannot be in silent request mode. Before P010/HDR is implemented, the source device must be rejected or required to output SDR, and misreading as NV12/SDR is prohibited.

source thread only retains the latest video packet/frame; when overwriting old frames `droppedByVeyra++`, next frame flags `drop|discontinuity`. The audio uses an independent bounded ring, which is discarded and recorded according to the clock policy when overloaded.

Initial support for Windows UVC/capture devices exposed to DirectShow, authentication modes include 1080p30/60 and 2160p30/60. Manufacturer-specific devices display "not exposed through DirectShow" and do not crash; universal support does not mean claiming that all brands and models have been certified.

### 15.3 ImageSource

WIC: `IWICImagingFactory2` → decoder → frame → color transform/format converter → upload. Apply EXIF orientation; take the first frame and warn when multipage/animation is not supported. Single frame flags include open/reset/EOS.

Pictures don't do FG. SR is optional; NR only executes reset frame. Optional still accumulation must pass through another gate, default is off.

## 16. Three sinks

### 16.1 D3D12PresentSink

- flip-discard swapchain, 2–3 buffers; 
- Support VSync on and tearing on (when hardware allows);
- Present texture and UI overlay layering;
- resize waits for the necessary fence to be rebuilt, not `Flush` per frame;
- Record acquire/submit/present result, backbuffer id, queue depth, CPU/GPU timestamp;
- Capture's "internal delay" from the decoded/captured frame arriving at Veyra's QPC to the present submit QPC does not pretend to be HDMI end-to-end.

### 16.2 WasapiAudioSink

- shared mode, event-driven; 
- Both sources of player/capture use the same sink;
- resample to mix format, ring buffer has a fixed upper limit;
- The player audio clock is the video scheduling master clock; the capture should be as close as possible to the device timestamp to prevent unbounded accumulation of audio when a drop occurs;
- pause/seek/stop flush, clock epoch aligned with ResetCoordinator;
- Log underrun/overrun, played frames, drift.

### 16.3 ImageExportSink

The output is written first and only in the same directory. `.partial`, after successful decode-back verification `MoveFileExW` Atomic replacement with the final new file; no overwriting by default. PNG lossless, JPEG quality adjustable. Failure/cancellation only deletes partials explicitly created by this task.

### 16.4 VideoExportSink

The first release must be D3D12 NVENC, and full-frame readback/raw pipe is not allowed to pass the gate:

Canonical source:<https://docs.nvidia.com/video-technologies/video-codec-sdk/13.1/nvenc-video-encoder-api-prog-guide/index.html>, especially D3D12 external resources, input/output fence points, register/map/unmap/unregister life cycle.

1. only from `third_party_local/nvidia/Video_Codec_SDK_13.1.0/Interface/nvEncodeAPI.h` Compilation; dynamic loading system `C:\Windows\System32\nvEncodeAPI64.dll`, verify signature/version, and prohibit copying with the package;
2. `NvEncodeAPICreateInstance` Then query H.264/HEVC, 3840×2160, target profile/level, async encode and input format capability; if they are missing, it will clearly fail;
3. Open the session with the existing D3D12 device and enter default-heap `ID3D12Resource`; Feature 18/FG is converted from shader to NV12, and native 4K does not go through the CPU;
4. Pre-allocated bounded 4–8 slots. Each slot has input resource, registered handle, input/output fence point, bitstream output and state machine; it is not allowed to register/unregister per frame;
5. Adjusted according to the official D3D12 contract `NvEncRegisterResource`, `NvEncMapInputResource`, `NvEncEncodePicture`;NVENC and other input fence, signal output fence after completion; wait for the corresponding slot before resource reuse, no global flush;
6. Only lock/read compressed bitstream, do not read back RGBA/NV12 pixels; hand packet, PTS, DTS, duration to FFmpeg `libavformat` Write MP4/MKV;
7. Both H.264 and HEVC must have UI options; the default is HEVC for 4K, and the code rate/CQ/preset selection is written into the job manifest;
8. Audio priority packet remux; decoded AAC if incompatible. Copy/convert subtitles when they are compatible; otherwise list the streams that will be lost before starting and let the task fail or be explicitly closed by the user, and they must not be lost silently;
9. The output is unique in the same directory `.partial`; Normally EOS flush encoder/mux trailer and then do ffprobe + Veyra self-decode before atomic rename;
10. cancel/device-lost/crash recovery only cleans the partial part of this job, unmap/unregister/destroy in reverse order; list the legacy job manifest at the next startup, and do not delete successful files by mistake;
11. `ffprobe.exe` Only used for independent verification, from absolute configuration path with manifest; diagnostic raw-pipe backend, if retained, must be compiled to default OFF and can never satisfy Phase 7 export gate.

Output CFR. Target FPS supports 23.976/24/25/30/50/60/120 or source nominal×2, up to 3840×2160; time is written in integer time base, and VFR export as is will not be released this time.

## 17. UI assembly

Let probes run end-to-end first, and then do the UI. One Win32 window, three TabControl pages, without introducing WebView:

```text
Capture: device / format / audio / output size / quality / NR SR FG / start stop fullscreen
Player: open / play pause / seek / loop / output size / quality / NR SR FG / fullscreen
Export: input / output / image-video / size / FPS / H.264-HEVC / quality / start cancel / progress
Diagnostics: runtime, backend, fallback, reset, latency breakdown, lookahead frames, GPU ms, VRAM, queue, drops
```

UI events only submit commands to the engine controller. Disable the UI thread from waiting directly for the decode/GPU/child process.

Error classification:

```text
Unsupported      device/codec/GPU capability not available
MissingLocalAsset SDK/runtime/model/ffmpeg absent
InvalidMedia     bad input or unsupported metadata
RuntimeFailure   NGX/NVOF/DML/FFmpeg returned failure
DeviceLost       D3D12 device removed/recreate failed
Cancelled        user cancelled, not an error
```

All fallbacks are displayed in yellow status; Feature 18/FG failure cannot silently display the original image but is marked "DLSS on".

Product-level UI must also: Setup write `%LOCALAPPDATA%/Veyra`, first startup dependency/capability check, recent file and device recovery, 4K/HDR support status, log package export, residual `.partial` Job prompts, device-lost can be restarted. These actions must not be left to the command line.

## 18. Quality presets

Configuration serialized to `config/`, but the local user option writes AppData, which does not override the warehouse default.

```text
Low Latency
  SR auto when target larger
  NR Natural/intensity 1
  NVOF motion
  depth off or interval 8 if budget permits
  FG off for zero deliberate buffering; enabling FG switches to FG Low Latency
  capture mailbox 1

FG Low Latency
  bounded A/B window
  wait for B, generate A-half, then present B
  lookaheadFrames=1; measured display latency is not assumed to equal 1/f
  NVOF forward/back on A/B when budget permits

Buffered Quality
  bounded A/B/C window
  C only validates A/B motion/depth/cut/trust
  lookaheadFrames=2; C usually adds about 1/f versus pair mode
  recommended when player uses HDMI passthrough, not the Veyra preview

Balanced
  SR auto
  NR Natural/intensity 1
  NVOF + confidence
  DAV2 interval 4 + reprojection
  FG optional

Export Quality
  no dropped frames
  file-level forward/back flow validation and bounded future lookahead
  DAV2 interval 1 or VDA Small
  NR + optional SR
  FG 2X to selected CFR

Old Video
  conservative deblock/deband pre-pass
  strict confidence/history rejection
  detail/color mix exposed

AI Video
  aggressive cut/discontinuity detection
  depth Auto, falls back on inconsistent geometry
  no assumption of physically valid motion
```

`Old Video` and `AI Video` Must still go through the same graph; standalone Python pipelines are not allowed.

## 19. Observation fields

Each time you run JSON at least:

```text
runId, timestamp, gitCommit, dirty
exeHash, configHash, inputHash
gpu, driver, HAGS
dlssnr/dlss/dlssg/nvof/DML/model/ffmpeg identities
sourceKind, actual format/size/fps/color metadata
decoded/captured/source frames
dropped/duplicated/real/generated/presented/encoded frames
srCreate/evaluate/bypass counts + results
nrCreate/evaluate/reset counts + results/SEH
nvofExecute/fallback/zero counts + direction/grid/cost/confidence
depthInference/reproject/stale/drop counts + age/timing
fgCreate/evaluate/generated counts + results
queue high-water marks
GPU p50/p95 per pass
capture ingress->present p50/p95
audio underrun/overrun/A-V drift
working set start/peak/end
output probe: codec,size,fps,frames,duration,audio
```

in the log `available`, `created`, `evaluated` separate. Capability available does not mean that create is successful, and create success does not mean that the output is correct.

## 20. Test assets

Add a new generator, do not submit copyrighted videos:

- `translation_8px_1080p60.mp4`: High contrast squares +8 px per frame;
- `occlusion_1080p60.mp4`: Texture is revealed after foreground occlusion;
- `cut_flash_duplicate_1080p60.mp4`: Hard cut, single frame flash, repeat, PTS gap;
- `particles_alpha_1080p60.mp4`: smoke/particle/translucent;
- `ui_text_1080p60.mp4`: Fixed text covering the moving background;
- The above five groups of translation/occlusion/cut/particles/ui are generated at the same time `3840x2160@60` Version for full resolution graph, FG, video memory and cadence gate;
- `real_4k_h264_30.mp4` and `real_4k_hevc_60.mp4`: Redistributable test material or procedurally generated material with audio, color metadata and subtitles;
- `old_video_artifacts_720p30.mp4`: Block/ringing/noise can be generated programmatically;
- `ai_warp_720p30.mp4`: Programmed non-rigid body deformation;
- `capture_loop`: Use another host or test pattern to output to the real capture card.

Generate command and SHA256 per generated asset record. Don't use black frames, solid colors, or repeated frames as your only tests.

## 21. Phase 5: Unified quality core

This section describes the target configuration; current recovery execution is based on R1–R5 of 0.3. The old gate/pass of 2026-09-03/04 cannot replace any of the following items. Only the reconstructed phase5 gate and Reviewer can be closed again.

Strictly press `loop/BACKLOG.md` The first TODO:

1. Rebuild the fail-closed phase5 gate; first let it fail due to missing implementation;
2. `FramePacket/GuidanceFrame/ResetCoordinator/EnhanceGraph`; 
3. real video `SR -> parity -> Feature 18 -> parity`; 
4. SceneCadenceAnalyzer + synthetic tests; 
5. NVOF provider + direction/grid/cost/confidence; 
6. DAV2 DML provider + age/reprojection/Auto fallback; 
7. quality corpus output `off/zero/motion/motion+depth/auto`; 
8. 1080p60 and 4K60 30 minutes endurance each, record D3D12 budget/usage;
9. gate + independent Reviewer + checkpoint.

Phase 5 gate must fail with: only Zero, motion with all zeros, known translation in the wrong direction, depth constant/stale, reset missing, SR/NR order wrong, readback appearing in the live graph.

## 22. Phase 6: DLSSG and real-time engine

Already have backend/probe as input assets only. The current execution is based on R6 of 0.3; before drift, GBV, shared engine, and 30-minute endurance are all passed, the Phase 6 status remains locked/not passed.

1. Rebuild fail-closed phase6 gate;
2. DlssFgBackend capability/create/evaluate/release; 
3. known translation proves generated non-repeating/non-blending;
4. cadence/reset/PTS; 
5. PresentSink + WASAPI + EngineController; 
6. player probe runs real video and audio;
7. 4K30/60 player, A/B and A/B/C scheduling, latency breakdown, queue/VRAM/endurance;
8. gate + Reviewer + checkpoint. 

Phase 6 can be completed with CLI/probe, but it must already be a real display/audio/FG engine; it cannot only have DLL probes.

## 23. Phase 7: Three product closed loop

Current implementation is based on R7–R12 of 0.3. Phase 7 never starts; no UI files or command line probes exist as evidence of early completion.

1. `MediaFileSource + PresentSink + WASAPI` Full 4K player with basic subtitles, settings recovery and log export;
2. `CaptureCardSource + PresentSink + WASAPI` Real 4K60 capture card, verified NR Low Latency, FG Low Latency, Buffered Quality;
3. `ImageSource + ImageExportSink`; 
4. `MediaFileSource + D3D12 NvencExportSink`, 4K H.264/HEVC, audio/subtitle policy, FG 2X, cancel/crash recovery, probe; 
5. Win32 three-page UI;
6. Three modes fallback/error/diagnostic visible;
7. 4K30/60 Player 30 minutes each, 4K60 Capture 30 minutes, 4K H.264/HEVC Export corpus;
8. With the same source as Magpie A/B, you can only write scene-limited conclusions;
9. phase7 gate + independent Reviewer;
10. First run diagnostics, set persistence, device-lost/source reconnect, partial job recovery;
11. Local checkpoint, mark release candidate; stop Goal before license/distribution blocking is cleared, and proprietary runtime must not be automatically released or packaged.

Phase 7 gate is a joint gate. Picture export cannot replace video export; screen/window capture cannot replace physical capture devices; CLI running cannot replace player interaction; Zero guidance cannot replace quality core.

## 24. Unattended Atomic Task Template

Each cycle only performs one atomic task, the format is:

```text
Before:
  git status
  preflight
  journal intent

Implement:
  Minimal code/testing, no changes to irrelevant files

Verify:
  Debug + Release build (task related)
  unit/integration probe
  current phase gate
  inspect JSON/log/capture, not exit code only

Record:
  WORKLOG
  JOURNAL
  EVIDENCE
  STATE
  local checkpoint only after gate/review rules allow
```

Up to three truly different scenarios for the same failure fingerprint. Changing variable names, repeating commands, and deleting checks do not count as different solutions.

## 25. No shortcuts

- Do not copy the source code of Magpie GPL or unlicensed competing products;
- No `renodx-dlss5-1.addon64` Inject into Veyra main program;
- Not on disk patch NVIDIA runtime;
- Don't use Zero Motion/Depth to pretend to be NVOF/DAV2;
- Don’t use blend/duplicate to impersonate DLSSG;
- Use the window screenshot to pretend to be the capture card when not in the capture path;
- There is no need to build another export core in Python/Gradio;
- Do not treat README statements as actual measurements;
- Don’t claim superiority over Magpie with a single "sharper" screenshot;
- Don’t relax the gate just because you are in a hurry. The way to save time is to reduce the matrix, reuse the graph, and do vertical slice first. I'm not lying.

## 26. Report to users every time

Must write:

- What threshold is left between the current Phase and;
- Modify files;
- The actual executed command, exit code, run-id, and log path;
- The real result of Feature 18/SR/NVOF/DML/DLSSG;
- Whether to run on RTX, real capture card, real audio; if not running, it will be clearly "not executed";
- fallback, quality and licensing risks;
- The next unique atomic task.

"The code should work" "Magpie has proven it so no need to test" "It will probably be fine after the driver is updated" are not results.
