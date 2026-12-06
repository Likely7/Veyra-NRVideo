# 2026-09-06 User directly takes over the execution plan (history)

> 2026-09-18: The current entry is [CURRENT_STATUS](../../CURRENT_STATUS.md), the current construction is [Video HDR/NVIDIA FSR4](VIDEO_HDR_FSR41_EXECUTION_PLAN_2026-09-18.md). The following is a historical record and is not a current list of product defects.
>
> 2026-09-10: The user has abandoned the old Loop and the forced advancement sequence of this plan. Currently, the latest user instructions and corresponding repair plans are executed, the old control hash preflight is not run, and the repair is not blocked with the old STATE/BACKLOG. Keep this file for traceability, and existing testing tools can still be used directly for related regressions.

Original words of authorization: Take over directly, organize the documents and make detailed plans first, and complete the software; the test will take up to five minutes; the current capture card is not connected, and the user will test the card in person; turn on the target mode.

This revision replaces the strict serial construction sequence, 30-minute endurance, and unattended physical card acceptance requirements of old R0–R12; it does not revoke code correctness, good faith evidence, fixed binary identity, or licensing requirements. Only this user is authorized to rebuild the control plane hash, and the lock will be restored thereafter. Old long tests are kept as history, no re-running, no risk of passing beforehand.

## Delivery and acceptance

2026-09-07 Supplementary user decision: The measured native 4K NR GPU is about 22–23ms/frame, and the color restoration is about 0.28ms. The user clearly answered "Accept, default real-time file, native 4K optional". Therefore the player/capture defaults to the clearly marked 1080 working real-time file (still decoding 4K input, and final display scaling); leaving native 4K and SR 4K optional. Video export preserves native 4K. It is forbidden to pass the real-time 60fps as native 4K NR 60fps. This article is a new user authorization revision synchronized with the delivery document, and the control plane records the new hash and then locks it again.

- Deliver a natively executable Win32 program: player, DirectShow capture card entry, image/video enhanced export. EnhanceGraph, a product shared by three entrances, cannot be assembled with three probes.
- Preserved Windows x64/C++20/D3D12, 4K SDR, experimental NR, optional SR with FG 2X, NVOF and explicit quality degradation. Depth is an optional provider. Constant depth cannot be called AI depth, nor can Auto fallback be called an implemented provider.
- The upper limit of each complete call for automatic testing is 300 seconds (timeout kills the child process and reports failure); priority is given to narrow testing of 10-60 seconds. The final combined video test was also under 300 seconds; no shortened test claims to demonstrate long-term stability. Do not re-run long tests in a loop to consume user time.
- The capture function must implement enumeration, format selection, start/stop, audio and video access and disconnection processing; the hardware is not connected `awaiting_user_capture_test`, does not prevent delivery to user testing, but never allows realistic cards to pass.
- Native delivery is separate from public release. Distribution license not resolved yet `distribution_blocked`; No installation package, no runtime upload. Completion of the goal refers to the agreed delivery of native software and does not mean authorization for public release.
- The stage status indicates acceptance and does not prohibit the development of the next product module with independent value. Iterative integration of UI/controller with underlying defects is allowed; failure to pass the bottom layer is not allowed to be marked as successful in the upper layer. New context read-only Reviewer to check final differences and short tests without re-running hour-level durability.

## Verified true starting point

HEAD 6f0ebaa; Only the user test piece of the working tree is deleted and retained. Already shared `src/pipeline/EnhanceGraph.cpp`, no longer says that the GPU chain is only in probe. old `src/core/EnhanceGraph.cpp` Is unit testing implemented with counts, which must remove ambiguity in production proofs. Product UI/capture/export is not available yet.

Current priority defects: software NV12 upload reads uninitialized descriptors, shader treats byte bit type as floating point, chroma width is wrong; NR is still tied to Zero motion, NVOF is placed after NR; reset does not reject old NVOF; native extent/CPU of quality JSON cannot prove real indicators when GPU time/hard-coded queue and fence/destructed VRAM. The old conclusion "serial runner is the only bottleneck" was not proven with correct timing and is withdrawn.

## Execution list and sequence

### F0 document and evidence repair

Update README/Rules/Goal/State/Backlog, retain the original text of the historical log and add error corrections; establish this plan as a unique sequence, and rebuild the control hash and preflight. Change unobserved values to null/unimplemented, cannot default to 0. Do not consider historical 30-minute counts as evidence of the current correct picture.

### F1 first fixes the real screen input

build `src/pipeline/EnhanceGraph.cpp` Software NV12 ingestion: Use explicit rowPitch/plane footprint CopyTextureRegion or full valid raw SRV; correct dimensions per plane, YUV metadata passed explicitly, upload buffer with fence ownership. build `shaders/Nv12Upload.hlsl` Byte alignment/normalization (if the main path is exited, bad backup cannot be left). Remove unproven "injection/driven" attribution. Short video no-feature/NR and GBV narrow test, diagnostic frame capture verification is not black and changes with input; diagnostic readback does not enter the normal path.

### F2 Shared Quality and Life Cycle

post-SR original working color -> NVOF A/B -> densify/confidence -> NR parity encode/evaluate/decode -> FG -> sink. Canonical flow is current→previous working pixels, FG is adapted individually; first/reset disables old flow, scene/seek/resize/source-switch resets the entire history. Reuse NvOfSession with the existing proven raw/32 contract. Unify resource pool/command slots, eliminate errors first and then optimize synchronization. Use query heap+queue frequency to get the real GPU time, and the CPU enqueue time is in a single column. Temporarily missing depth shows Motion Only. After provider asset permission/shape verification, optional inference can be added. Do not write false successfully.

### F3 product player launched first

Add a new shared engine/controller (do not copy main.cpp), the worker has D3D12/NGX; the UI passes the bounded command queue open/pause/seek/stop/resize/toggle. Win32 windows have open files, play/pause, progress drag, NR/SR/FG/quality, full screen, status/error and recent files; subtitles/OSD are after FG. Reuse MediaFileSource, PresentSink, WasapiAudioSink. The audio clock is used as the main clock, and lateness is not truncated to achieve pseudo-synchronization; performance deficiencies are clearly displayed, and player source frames are not implicitly lost. Open native4K and 1080p→4K video for short test.

### F4 image and video export

The picture is decoded/directed/sRGB using Windows WIC and connected to the same graph; WIC PNG/JPEG is written to a temporary file and renamed atomically after decoding and verification, and is not overwritten by default. D3D12 NVENC of video system nvEncodeAPI64.dll, input texture/fence and output bitstream slot are bounded; FFmpeg only encapsulates the code stream and retains/converts the audio. The official header of Video Codec SDK is required. First check the local dependencies, and then check the official available SDK/header and license; guessing the ABI from unknown DLL is prohibited. Without SDK, it only blocks the corresponding items without delaying UI/pictures/capture. CPU raw pipe must not be exported as qualified video. Progress/cancel/error/partial restores actual connection.

### F5 capture entrance

Use FFmpeg avdevice dshow (if the dependency does not build avdevice, Windows DirectShow access), real friendly-name/media-type/audio enumeration; select the 1080p/2160p30/60 actually provided by the device. The latest mailbox capacity is 1, dropped frames trigger a unified reset; no FG is 0 extra lookahead, FG is A/B for one frame, and the quality mode is A/B/C at most; it must not be claimed that the capture buffer provides free future frames. No device clearly displays "capture card not found" and no virtual PASS is created. The user's real card list covers selection format, preview/audio, NR/FG, stop and restart, disconnection, delay and image quality.

### F6 Closing and Delivery

First dependency check/settings/run log export (excluding media SDK and runtime); short test covers video playback and seek, switch, 4K input and output, PNG/JPEG, H264/HEVC export decoding test. Independent read-only review, no parallel writes. Record exe/runtime/input/config identity, real call/exit code, output location, and known limitations. Deliver the executable path with minimal operating instructions and capture hardware acceptance left solely to the user. The stage access control still honestly reports that the project has not been completed, and does not declare completion based on the UI appearance.

## Dependency location and build

- runtime fixed `runtime_local/nvidia/nvngx_dlssnr.dll`, SHA256 `E16BCF15E16E13F527491CDF7845B2FE6521A738D8F7C9C721866A8496E1FC8E`; Start absolute path/identity check and change versions without connecting to the Internet. ReShade addon never loads.
- NGX SDK: `third_party_local/nvidia/DLSS_SDK_310.7.0`; NVOF: `third_party_local/nvidia/Optical_Flow_SDK_5.0.7`; FFmpeg: `C:/veyra-deps/installed/x64-windows`(Check the actual path with CMake cache).
- Build:`powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\build.ps1 -Root . -Preset x64-release`. 
- gate: `powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\loop-gate.ps1 -Gate preflight`;The phase gate was rewritten as this short test contract, and the missing items clearly failed.
- JOURNAL writes tasks/narrow tests before each round of changes, and STATE/EVIDENCE/WORKLOG writes actual results after completion. When three different assumptions fail and still cannot be advanced, only the independent item is blocked and the old matrix is not rerun. It is not allowed to change the driver, close the remote software, delete STOP, or relax the screen accuracy without authorization.
