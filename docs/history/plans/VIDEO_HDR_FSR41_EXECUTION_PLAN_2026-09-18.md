# Video HDR and NVIDIA FSR 4.1 construction plan

> 2026-09-18 Final decision: The user canceled the FSR4 fix and requested a rollback, and the experimental entrance and access have been removed. RTX Video HDR reserved; the FSR4 targets, tests, and next steps below are historical records of a terminated plan and will no longer be executed. See WORKLOG for rollback results.

Date: 2026-09-18

The user subsequently authorizes the local test UI: Add "FSR 4.1 AI (Experimental)" in the super resolution algorithm drop-down and carry an independent provider with the local test package, replacing the previous stage restriction of only diagnosis entry in this article. Enhancements are still turned off by default and will not be released to the public; image quality and RTX30/40 matrices are still pending acceptance.

This solution corresponds to the user's decision: first connect to RTX Video HDR, and then try to connect FSR 4.1 AI super resolution to the NVIDIA path. The user has been authorized for construction, building and local testing; global driver settings will not be changed, pushed or released. The current progress can be seen in the execution record and WORKLOG below. The success of the test cannot be inferred from the plan.

## goals and boundaries

### Primary target: RTX Video HDR

Allows SDR files, capture card and Remote Play video to be converted to HDR within Veyra and continue through existing NR, SR, FG, subtitles and output chains without breaking native HDR pass-through. Goals include:

- HDR display: HDR10/PQ, BT.2020, RGB10/P010 Contract clear.
- HDR export: HEVC Main10/P010, correctly write color parameters; do not pass ordinary PNG/JPEG as HDR.
- Conversion is only performed on SDR input; native PQ/HLG input does not duplicate TrueHDR.
- Video HDR output can continue into the internal FG; generated frames must not perform TrueHDR again.
- Only HDR conversion is turned off when the capability is unavailable, the player, normal SDR display and export are still available, and real NGX results, SEH and driver reasons are logged.

### Second target: NVIDIA FSR 4.1.1

Bundle `int3rrobang/fsr4-int8-reverse-engineering` provider serves as an isolated experimental backend to verify whether it can run stably under Veyra's video input contract. The goal is not to disguise research previews as official support:

- Fixed upstream commit `88635b94083965a7c3b5f64e099808b8ba2ce576`. 
- Uses official AMD 4.1.1 provider/SDK data provided by native users, only in `E:/项目/Veyra/` Build under; the official DLL, extract container, weights, and build DLL do not go into Git.
- The runtime must log the provider version, whether it actually entered 4.1.1 INT8 ML, input/output sizes and fallback reasons; silent fallback to FSR 3.1 is prohibited.
- Do diagnostic tools and A/B first, and do not add it to the default UI or release package before it passes the image quality, timing, performance, and device removal thresholds.
- Fallback to existing FSR 3.1/Normal scaling on failure, cannot disable playback links by turning on FSR4.

## Secure evidence before commencing work

Create two isolation points before construction:

1. `codex/video-hdr-20260918`: Created from the current main; complete Video HDR minimum closed loop and export first.
2. `codex/fsr41-nvidia-20260918`: Created from stable commits of the Video HDR branch; only puts FSR 4.1 providers/adaptations and experimental probes.

Started saving Git status and creating archive `0e3d4ac` / `checkpoint/pre-video-hdr-fsr41-20260918`, the HDR isolation workspace is `E:/项目/Veyra/worktrees/video-hdr-20260918`. The FSR branch is created after the HDR stable commit. All builds, SDK copies, logs, test packages and temporary directories comply with AGENTS.md's `E:/项目/Veyra/` rule.

Video HDR existing runtime identity (read-only record, does not mean it has been executed):

```text
third_party_local/nvidia/RTX_Video_SDK_1.1.0/bin/Windows/x64/rel/nvngx_truehdr.dll
SHA256 9A80575F247190C05FE80EAC0C4BAA1D0D4D932348F26808310B5EC4BF9EEB4B
Size 3955752 bytes, Version 1.1.0.0, Authenticode Valid NVIDIA
```

The official DLL, SDK path and SHA-256 of the FSR 4.1 provider are re-registered at startup; files cannot be retrieved from the game directory, driver cache or network temporary address. When there is no official 4.1.1 provider data, you can only compile the smoke/interface check without proprietary data first, and cannot claim that FSR4 is connected.

## Phase A: Video HDR Color Contract

### A1. Split input, work and output states

Revise `EnhanceGraphDesc` With related status, make the following fields stand alone:

- `sourceTransfer/sourcePrimaries/sourceRange/sourceBitDepth`: Actual input color description.
- `hdrInput`: Whether the input is already HDR; cannot be inferred with the output target.
- `hdrConversion`:SDR→TrueHDR is enabled and its capability status.
- `workingTransfer/workingPrimaries`: The real contract of the texture in the picture.
- `hdrOutput/hdr10Output`: Display or export target no longer acts as a proxy for input HDR.

Key inspections `src/pipeline/EnhanceGraph.cpp` current `hdrOutput && !hdrInput` Deny, FSR HDR Disable, HDR Video SR Proxy, Color Correction/Residual Compositing and FG Input Assets. Remove all uses before removing protection `desc_.hdrOutput` Change the branches to the correct fields one by one.

### A2. Added TrueHDR backend

New `include/veyra/ngx/TrueHdrBackend.h`, `src/ngx/TrueHdrBackend.cpp`, independent package:

- absolute path `LoadLibraryExW` load `nvngx_truehdr.dll`, does not depend on the current working directory.
- Initialization/shutdown, parameter assignment,`Available`, minimum driver version,`FeatureInitResult` Query.
- Create a Feature once; frame-level Evaluate uses shared D3D12 resources, command slots, and fences.
- Input the RGBA8/BGRA8/RGB10 SDR resources supported by the SDK; first do a clear SDR encoding from the linear FP16 working diagram, and do not directly disguise FP16 as SDR.
- An explicit path for output using RGB10 PQ/BT.2020 or FP16 scRGB; first product closed-loop priority RGB10/PQ to match existing HDR10/HEVC output.
- All return values, SEH, resource size/format, GPU time and failure parameters are entered into the log; the frame-by-frame CPU blocking wait of the example is not copied.

TrueHDR is performed at most once per source frame, and the results go into subsequent FGs. The actual SDK does not have a timing reset parameter; pause/seek reuses the same frame-by-frame Feature, and other historical modules are still reset according to the diagram. When the size, source, output HDR status and device life cycle change, it will be released/rebuilt with the image and exited. Cannot introduce additional CPU/GPU waits for each refresh of pause/seek.

### A3. Access Sharing EnhanceGraph

Recommended first order:

```text
SDR decode -> NR/SR/Coloring -> SDR encoding texture -> TrueHDR -> FG -> Subtitles/OSD -> sink
Native HDR decode -> existing HDR contract -> FG -> subtitles/OSD -> sink
```

Implementation points:

- File, capture, and Remote Play share the same graph; the three TrueHDR links are not copied.
- Both existing SR→NR and low-latency NR→SR are supported, but TrueHDR is only placed between the final SDR source result and FG.
- When NR/SR is turned off, TrueHDR must still work independently; when TrueHDR is turned off, the original SDR behavior is maintained pixel by pixel.
- Subtitles/OSD are synthesized according to HDR reference white after FG; avoid subtitles being converted by AI or frame generation.
- Optical flow, depth, and confidence continue to serve as guidance branches, and error motion is not calculated from the final PQ value.
- Native HDR does not go through SDR→HDR; transfer/matrix/range parsing and bypass behavior of HDR input remains traceable.

### A4. Display and export

Check and modify:

- `src/engine/VideoPresenter.cpp`: HDR swapchain, DXGI color space, cross-screen/full-screen reconstruction and HDR switch.
- `src/sink/NvencD3D12Encoder.cpp`: P010/HEVC Main10 input, fence, BT.2020/PQ metadata; off-screen export is allowed regardless of whether the display is HDR.
- `src/engine/VideoExportJob.cpp`: SDR input When TrueHDR is enabled, exported color descriptions, MaxCLL/MaxFALL are only written when there is a trusted source; incorrect old metadata cannot be copied.
- Screenshot chain: HDR raw format or SDR map provided explicitly, plain PNG/JPEG marked as SDR.

The above acceptance is a targeted inspection during the development period and does not restore the export access control that has been canceled by the user, end frame-by-frame scanning, or require additional time-consuming mandatory verification. Just keep the API error handling and true output format contracts.

The first version of the UI only provides master switches, peak brightness, contrast, saturation, neutral gray and status reasons. Parameter ranges follow the SDK; settings are saved and refreshed immediately on pause. The "requested value" and "actual effective value" are displayed separately. Failure cannot only show that it is enabled.

### A5. Video HDR Acceptance Gate

Automatic check:

- TrueHDR DLL identity, absolute load path, Available/driver/FeatureInitResult.
- Create/Evaluate/Release real return value and exception log in each stage.
- 8-bit SDR, RGB10 SDR, native PQ, mixed color description, full/limited range.
- 720p/1080p/2160p, aspect ratio, resize, seek, pause and resume, source switching, device lost.
- SDR playback, capture, Remote Play, HDR display, HDR export, FG 2X/4X/6X combination.
- Off-screen export and log verification can still be completed without an HDR display; fallback to SDR without TrueHDR capability.

Artificial/image quality checks: black level, near-black gradient, 203/400/1000 nit color blocking, BT.2020 border color, moving highlights, subtitle white level, and scene transitions. "Screen brightening" cannot be used as a substitute for HDR correctness, nor can monitor screenshots be used as proof of HDR values.

The Video HDR stage is only allowed to be merged into the FSR branch after "playback does not fall back error, export is decodable, color metadata is correct, and FG combination passes".

## Phase B: NVIDIA FSR 4.1.1 Experimental Backend

### B1. External provider construction and isolation

exist `E:/项目/Veyra/deps/fsr41-nvidia-20260918/` Save upstream checkout and user-supplied SDK references; in `E:/项目/Veyra/build/fsr41-nvidia-20260918/` Build. Official DLLs, extract containers, t18s, weights, generated DLLs, or full SDKs may not be copied to the Git workspace.

Run the upstream CPU smoke and provider queries first; then fix the FFX API version, export symbols, size queries, and quality file mapping. Output file names are preserved as required by the provider and do not overwrite existing AMD providers in the product directory.

### B2. Veyra adaptation layer

in existing `FsrSrBackend` An explicit experimental provider branch is added to reuse the graph entry and resource life cycle; it is distinguished by the absolute path, precise version and caller slot ABI, without creating a duplicate backend or disguising the 4.1 provider as an existing AMD 3.1 provider:

- Provider path, version, hash, and experimental status are logged explicitly.
- After querying the version, only select the provider that is indeed 4.1.1 INT8; unknown versions refuse to be created.
- Resource size, dispatch thread group, quality ratio, HDR input capability and reset contract are adapted one by one.
- Veyra video guidance only estimates optical flow and constant/agent depth; passed in according to the existing current→previous, post-SR pixel unit contract, retaining low-confidence attenuation.
- Don't make jitter: Video has no real engine jitter; fixed zero jitter must be logged as a video mode limitation.
- When provider creation/dispatch fails, fallback to existing FSR 3.1/normal scaling on a frame or session level basis without locking playback.
- seek, scene cut, PTS discontinuity, capture drop, resize, pause/resume, source switch, device lost atomic reset.

### B3. Experimental Probes and A/B

Add stand-alone probes or extend existing `fsr_probe`, only assemble the product backend:

- Fixed single frame, continuous sequence, reset and destroy; record provider version and each dispatch GPU time.
- 720p→1080p, 1080p→1440p/2160p, 2160p native, different aspect ratios and odd sizes.
- Static text, thin lines, hair, texture, fast movement, occlusion, scene cut, before and after subtitles.
- Compared to normal scaling, existing FSR 3.1, DLSS SR/VSR; same input frame, same PTS, same output size.
- Records video memory, GPU utilization, frame drops, device removal, long-term stability, and image quality differences; cannot just verify that Create was successful.

Passing conditions: at least two segments of continuous processing lasting no more than 300 seconds each without device removal/stuck, recording whether restarts occur between the two segments, and not pretending to last for ten minutes; all reset scenes can be restored; dynamic A/B of the same material has no systematic smearing/flickering/broken text. The GPU time, video memory and real-time frame rate of each resolution are reported separately, and there is no guarantee that all graphics cards will be natively 4K real-time. If the image quality or stability fails, the isolated diagnostic entry should be kept; if the performance is simply insufficient, the available size/quality files and offline export results should be given, and the entire backend should not be judged as unusable.

### B4. Hardware Matrix

First complete the evidence on an NVIDIA card that can run the INT8 provider, and then test RTX 30, RTX 40, and RTX 50 respectively. You can't substitute upstream GTX 1650 reports for Veyra testing, nor can you substitute RTX 50 results for 30/40. Each card records driver version, video memory, provider identity, input size, quality level, average/P95 GPU time and failure code.

The FSR 4.1 experiment does not modify NVAPI camouflage, DLSS MFG unlocking, or existing FG scheduling; these three are recorded separately to locate the failure caused by the provider, resource contract, or frame scheduling.

## Licensing and Release Gate

- Veyra source code still does not contain NVIDIA SDK/runtime, AMD official DLL, FSR4 extraction data or native build DLL.
- When source code migration occurs, in `THIRD_PARTY_NOTICES.md` Added fixed repositories, commits, licenses, file lists, and Veyra changes; only borrows from reference projects and records sources when not copying implementations.
- The RTX Video SDK runtime library applies to the NVIDIA SDK license and cannot be relabeled as GPL/MIT; independent runtime manifest and user authorization are required before release.
- The upstream source code of the FSR 4.1 research provider is MIT, but AMD official data, extracted bytes, and each SDK file are processed according to their file-by-file license; the README of the research repository cannot be regarded as a distribution authorization.
- Video HDR code will not be released automatically after passing acceptance; new runtime libraries entering Release require separate authorization from the current session.

## Delivery order

1. Establish Video HDR isolation branches, state archives, and local TrueHDR identity records.
2. Complete color contract splitting, TrueHDR backend, shared graph and SDR HDR10 display.
3. Complete Main10 export, subtitles/OSD, settings save, rollback and special log.
4. Run the Video HDR automatic gate with the real machine matrix; if the failed item is specified, do not replace it with the old HDR recording.
5. Establish FSR4 experimental branch from HDR stable commit and build upstream provider smoke.
6. Connect to the FsrSrBackend experimental branch and independent probe to complete local A/B and record missing items in the hardware matrix.
7. UI defaults, Release runtime, and version numbers are discussed only after the two-stage evidence is complete.

## Execution record

2026-09-18: Document refresh and first round of Video HDR implementation completed. The final color route selection is RGBA8 SDR -> TrueHDR FP16 scRGB (1=80 nit) -> existing HDR sink, non-direct PQ output. Shared graph, live parameters, schema 20 saving, request/validation status, SDR display fallback, HEVC Main10 export has been accessed.

RTX 5070 / 616.56: Create/Evaluate/Release 0x1, SEH 0; HDR independent, 2X/4X/6X, NR+DLSS SR+6X, native HDR regression passed. 90 frames are exported to Main10/P010 equivalent encoding, BT.2020/PQ, and passed ffprobe/decoding during the development period; exporting SDR after removing TrueHDR passed. Default roundtrip/migration pass. Actual HDR display (currently Windows HDR is not turned on), cross-screen, physical capture, PS5 and RTX 30/40 are not implemented, and full-link real card acceptance is not claimed based on off-screen testing.

The FSR provider has been generated/built in the external directory from the fixed upstream submission, and the six-slot resource has been adapted to the same queue reset. CPU smoke, RTX 5070 real video and synthetic sequences, odd sizes, NR+HDR+6X combination all passed; the first creation took 23.7 seconds, and subsequent processes took about 0.5 seconds. The cold start cost cannot be ignored. Image quality has not yet passed a formal open standard, diagnostic entry remains; 30/40, actual HDR display and full dynamic scene matrix have not been implemented. See WORKLOG and LOCAL_HDR_FSR41_TEST_2026-09-18.md for actual commands and results.
