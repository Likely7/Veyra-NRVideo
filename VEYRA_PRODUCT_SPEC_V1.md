# Veyra V1 Product and Technical Specifications

> **2026-10-04 Project Alignment**: This article is a V1 historical technology contract, and the following historical ranges such as Win32/2X/SDR/Prohibited Distribution cannot be substituted for subsequent user authorization. The current public version 2.0.3 is a new Qt/QML interface, with PC/Xbox/PS5 streaming, layered NR, up to VFG8X and AMD/NVIDIA subcontracting; see the specific support and untested boundaries. `docs/CURRENT_STATUS.md` and 2.0.3 Acceptance Document. Currently only local NR performance optimization, execution record `docs/PERF_EXECUTION_NR_2026-10-04.md`; Double speed/subtitles/RTSS/UI/full screen repairs have been retained, and HDR/Dolby PR will not be promoted without authorization. Shared graphs, real PTS/source frames, reset, colors, necessary synchronization, source/binary isolation continue to apply.

> 2026-09-18: This article retains the V1 historical baseline. Current release capabilities, HDR/multichannel extensions, up to 6X and new feature status see [CURRENT_STATUS](docs/CURRENT_STATUS.md). Press [ in the current task to turn off the frame synchronization scheme](docs/history/plans/FRAME_PACING_EXECUTION_PLAN_2026-09-18.md)with [Actual Acceptance Report](docs/history/reports/FRAME_PACING_ACCEPTANCE_2026-09-18.md)Execution; NVIDIA FSR4 experiment terminated by user and rolled back. The old SDR limits, 2X scopes and gates below do not revoke subsequent authorized implementations. A single test lasts up to 300 seconds, and untested items are reported explicitly.

Version: Launch V1.3 (2026-09-06 Takeover of re-baseline)

Date: 2026-09-06
Status: The user has confirmed the boundary of the three-entry launch; the historical Phase 5 product-level passing conclusion was revoked due to inconsistency between the gate and the implementation, and the component evidence is retained.

## 1. Product Definition

Veyra is a Windows native tool that applies the same set of DLSS enhancement maps to three inputs:

1. HDMI/USB/PCIe capture card real-time preview;
2. Local video playback;
3. Image or video enhancement and export.

It addresses "engineering contracts for organizing final pixels into DLSS consumables" and is not a game mod, nor does it promise to restore game engine native data from video pixels.

The only criterion for the completion of V1 is that all three entries can actually complete the end-to-end task with one executable program, jointly use real Feature 18, and pass 4K SDR, long-running, recovery, diagnosis and output review; if any entry or 4K main path is missing, V1 will not be completed. Internal implementation is still progressing according to atomic tasks, but internal milestones must not be used to pretend that the MVP has been released.

### 1.1 2026-09-06 Implement completeness supplement

"Sharing a set of enhancement engines" must meet the following requirements at the same time:

- `EnhanceGraph::process` Or its explicitly split pass graph submits the real D3D12/NGX/NVOF work itself, instead of just increasing the counter and leaving the work to the harness;
- Player, Capture, Image Export, and Video Export are only called through the stable source/graph/sink interface, and the code must not be copied from a probe with more than 3000 lines;
- Probe can only assemble product libraries and capture evidence, and cannot be the only implementation;
- Native 4K evidence must be recorded in JSON. Source/working/output extent are all actual 3840×2160 paths; the second run of 1080p material does not constitute 4K;
- The dependency manifest can only prove the identity of the dependency or the explicit fallback after its absence, but cannot prove that the provider has been implemented or the image quality gate has passed.

When any of the above items are not met, even if the old gate returns 0, the corresponding stage must be reopened.

## 2. Why it’s still worth doing now

Magpie and recent GitHub projects have demonstrated that "windows/images/videos can call Feature 18". So Veyra no longer treats the call itself as a moat.

The clear differences with Veyra are:

- The physical capture device is a first-level input and does not require opening OBS first or putting the capture screen into another window;
- Play and export direct consumption source files, avoid desktop secondary capture, and retain PTS, colors and independent audio tracks;
- The three entrances share D3D12 graph, Guidance, reset and parameters, and the results can be reproduced;
- Offline mode can use future frames to verify motion/depth, real-time tools cannot;
- Image quality diagnostics show motion, depth, confidence, reset and GPU time per pass instead of just "on/off".

If all that's left in the end implementation is "open the video and then Zero Guidance and adjust Feature 18", the project should be stopped because there is no product difference anymore.

## 3. First commitment and clear boundaries

### 3.1 Must start

| scene | Starting ability | success definition |
|---|---|---|
| Capture | Windows DirectShow/UVC 1080p/2160p 30/60 video device + same-device audio; low latency/high quality buffer mode; NR; optional SR and FG 2X; windowed/full screen | Real 4K60-capable device; 2160p60 continuous for 30 minutes; real Feature 18/FG; queue and history window bounded; audio audible; actual measurement of each segment delay |
| Player | MP4/MKV/MOV up to 3840×2160, 23.976–60 fps, H.264/HEVC; play/pause/seek/loop/full screen; audio; external/embedded basic subtitles; NR; optional SR/FG 2X | 30 minutes each of 4K30 and 4K60 + seek storm; A/V drift within threshold; no old history leaks; cannot sustain playback by dropping source frames |
| Export | PNG/JPEG input and output; up to 3840×2160 H.264/HEVC video input; D3D12 NVENC H.264/HEVC MP4/MKV output; optional SR/NR/FG 2X; audio remux/AAC; basic subtitle policy clear | Both encoding outputs can be re-decoded by ffprobe/itself; frame number, size, duration, audio track, subtitle report and hash satisfy gate; cancellation/crash does not leave false success files |

### 3.2 No commitment for first launch

- HDR/10-bit; 
- DLSSG 3X/4X; 
- All vendors’ private capture SDK;
- The VFR is exported as is; the export is uniformly the CFR selected by the user;
- AV1/ProRes, ComfyUI, browser UI;
- Game-side injection or sidecar native depth/motion;
- The NVIDIA experimental runtime or model weights are included in the installation package.

4K refers to 3840×2160 pixel capability and does not automatically include HDR. When encountering HDR/P010 content, you must explicitly reject it or display "need to convert to SDR first". You must not continue processing after misinterpreting it as SDR. Batch jobs can be added after the single file task is stable, but they cannot block the 4K gate of the three main entrances.

## 4. Platform and operational boundaries

- Windows 11 x64; 
- C++20, Win32, D3D12; 
- NVIDIA RTX; DLSSG reference gate is mainly RTX 5070 + HAGS on;
- Direct NGX, do not connect to Streamline at the same time;
- FFmpeg library for file demux/decode, DirectShow input, audio/subtitles and mux;
- libass + FreeType/HarfBuzz for SRT/ASS text subtitle rendering, the final subtitle layer is located after FG;
- NVIDIA Video Codec SDK 13.1 header files come from the local directory after the user accepts the EULA; the final video path uses the system `nvEncodeAPI64.dll` + D3D12 resource/fence, do not use raw-frame `ffmpeg.exe` pipe is the first implementation;
- WIC for PNG/JPEG;
- WASAPI shared/event mode for player and capture audio;
- NVOF comes from system `nvofapi64.dll`, the compiled header files come from the local Optical Flow SDK placed after the user accepts the EULA;
- Depth Anything V2 Small / Video Depth Anything Small is only enabled if the model license, hash and local path are all determined.

## 5. Unforgeable input reality

### 5.1 Game native DLSS may be obtained

- engine depth; 
- object/camera motion; 
- exposure and camera matrices;
- jitter; 
- HUD-less color, UI alpha; 
- render/output subrect. 

### 5.2 Capture card is actually only the same as ordinary video

- pixels that have been composited, tone mapped and possibly compressed;
- PTS/duration; 
- Color metadata that the file or device can provide;
- Independent audio/subtitles (if container remains).

So Veyra's `depth` and `motion` is estimated guidance. If the UI is burned into pixels, it cannot be separated perfectly. The product text must be called "Estimated/Enhanced" and cannot be called "Native Equivalent".

## 6. Unified data contract

### 6.1 FramePacket

```cpp
struct FramePacket {
    GpuTexture color;          // canonical linear RGBA16F
    Rational pts;
    Rational duration;
    uint64_t sequence;
    ColorDescription colorInfo;
    FrameFlags flags;          // seek/cut/drop/resize/discontinuity/eos
    SourceKind sourceKind;     // capture/player/image/export
};
```

Mandatory rules:

- All sources only perform range/matrix/transfer parsing and conversion once in ingress;
- `pts` Need not `double` Guess, the internal holding is a rational number/100ns integer;
- The D3D12 state and owner fence of the source texture must be specified with the packet;
- packet is not allowed to imply the current working directory, global device, or raw lifetime pointers.

### 6.2 GuidanceFrame

```cpp
struct GuidanceFrame {
    GpuTexture motion;         // RG16F, current -> previous, workingExtent pixels
    GpuTexture depth;          // R32F, normalized relative depth
    GpuTexture confidence;     // R8_UNORM, 0 reject ... 1 trust
    bool reset;
    ResetReason resetReason;
    GuidanceProvenance provenance;
    uint64_t sourceSequence;
};
```

Mandatory rules:

- The direction, unit and resolution of motion cannot be temporarily guessed by the caller; the consumer adapter is responsible for scaling;
- NVOF S10.5 conversion fixed divided by 32;
- Smoothly attenuate motion in low confidence areas; if necessary, return to Zero for the entire frame, but the log must be clearly stated;
- Depth's P02/P98 normalization uses time EMA to avoid breathing every frame;
- When the depth age exceeds the limit, the lens is cut, or the motion is unreliable, Auto must not continue to feed the old depth;
- NR, SR, and FG consume consistent guidance/reset from the same frame sequence.

### 6.3 ResetCoordinator

Any of the following events triggers a monotonic `resetEpoch`, reset NVOF, depth filter, SR, Feature 18 and DLSSG at the same source frame boundary:

- open/close/source switch; 
- seek; 
- scene cut; 
- capture frame drop or PTS discontinuity;
- Recover for a long time after pause;
- resize/quality-mode change; 
- device lost/recreate; 
- guidance provenance An incompatible switch has occurred.

Different modules are prohibited from secretly deciding to reset, resulting in half the history being new and half being the old.

## 7. Unified processing diagram

```text
FrameSource
  -> Ingress color conversion (NV12/P010/YUY2/BGRA -> RGBA16F linear)
  -> Scene/cadence analyzer
  -> optional DLSS SR (V1: Zero Guidance; only when output > source)
  -> Guidance producer
       NVOF motion + cost at the post-SR working extent
       optional backward flow
       luma/depth/fb consistency -> confidence
       optional DAV2 depth + temporal reprojection
  -> parity encode -> Feature 18 -> parity decode
  -> optional DLSSG 2X
  -> strength/color mix + anti-ringing clamp
  -> UI/subtitle/diagnostics composition
  -> FrameSink (present / encode / image)
```

Order constraints:

- V1's SR is in front of Guidance, Feature 18 and FG; SR uses explicit Zero Guidance and does not consume NVOF/DAV2 that has not yet been generated;
- NVOF, depth, confidence, Feature 18 and FG all work in the post-SR working extent; when SR bypass is used, this extent is equal to the source extent;
- SR must be bypassed when 4K output is selected for native 3840×2160 input; SR must be performed only when 4K output is selected for 1080p/1440p. The UI displays source extent, working extent and present/export extent at the same time;
- FG after Feature 18;
- Veyra’s own generated UI, subtitles and OSD behind FG;
- The UI that has been burned into the source video can only reduce historical pollution through confidence/text mask and cannot pretend to be separated;
- post mix must be able to `strength=0` Accurately return to unaugmented baseline for A/B.

## 8. Guidance and image quality strategies

### 8.1 Motion

Live/Playback:

- NVOF is preferred; the input is current/previous color; the output is current→previous;
- Prioritize support for hardware grid and then densify to post-SR `workingExtent`; 
- cost maps to confidence;
- Run backward flow when performance allows to reduce the weight of the occlusion area by forward/back error;
- Allows own compute Lucas–Kanade as an explicitly marked fallback when SDK/hardware is unavailable; Zero is only a final fallback.

Offline:

- Keep at least one frame before and after;
- forward/back consistency, luma warp residual, depth residual, and boundary/out-of-frame jointly generate trust;
- Don't set confidence to 1 just because "the vector is finite".

### 8.2 Depth

Live/Playback:

- Depth Anything V2 Small, fixed model shape, FP16;
- DirectML uses the same D3D12 device/queue as Veyra; device tensor/I/O binding is used first, and the normal path of synchronizing readback and then uploading is prohibited;
- `Low Latency` Disabled by default or executed at low frequency;`Balanced` Default interval 4;
- Use motion/confidence reprojection between two inferences; use the current estimate or downweight for disocclusion;
- Model output was mapped to R32F relative depth using P02/P98 + EMA.

High quality offline:

- Prioritize Video Depth Anything Small or frame-by-frame DAV2 + bidirectional timing filtering;
- Only use Small weights that are allowed for commercial use; Base/Large does not enter the default build;
- future-looking results cannot be entered `Low Latency`;You can enter the explicitly marked extra frame delay `Buffered Quality` and offline export.

Depth `Auto` The decision-making basis is: age, depth residual, motion confidence, scene cut, and content stability. It is allowed to return to Motion Only when 2D/animation/text/fast cutting; "having depth" does not mean "better effect".

### 8.3 Scene cut and cadence

Lens cutting cannot rely solely on a fixed average difference of the entire image:

- GPU 64-bin luma histogram distance;
- Thumbnail SAD;
- NVOF confidence collapse; 
- PTS gap/duplicate; 
- capture sequence drop. 

At least two items cross the threshold at the same time or there is a clear discontinuity before reset to avoid misjudgment of flash/explosion. All thresholds go into configuration and logs.

Capture sources that already contain FG frames from console games may amplify artifacts by 2X again. V1 provides independent NR/SR/FG switches; when the source FPS has reached the target FPS, the FG is turned off by default, and cadence judgment is reported, and there is no automatic dual frame generation.

### 8.4 capture post frame and delay mode

Record consecutive capture frames as `A, B, C`: 

- The delay caused by the capture card and driver only delays the delivery of A, B, and C as a whole; it does not allow Veyra to access B before B arrives. Driver internal buffering does not count as "free lookahead".
- `NR Low Latency`: Process B as soon as B arrives, without actively waiting for C; FG is closed. The ingress mailbox capacity is 1. Expired frames are directly discarded and reset.
- `FG Low Latency`: To generate A½ between A and B, you must wait for B to arrive, so the algorithm requires a future-frame window. A½ does not exist until B arrives at the earliest; the theoretical additional lower limit for stable display is about half the source frame period plus GPU/pacing, and conservative scheduling may be close to one source frame period. A period of 60 fps is 16.7 ms, and 30 fps is 33.3 ms; the actual value must be measured, and the period formula cannot be used to pretend to be the result.
- `Buffered Quality`: Wait for C to arrive before finally confirming the A/B interval; B↔C is only used for forward/backward consistency, depth stability, occlusion/mirror cutting and trust mask, and is not disguised as an additional input to DLSSG. It requires one more future frame than FG pair mode, which is usually closer to one source frame period.
- `Export Quality`: The entire file is accessible, allowing longer lookahead/bidirectional analysis without interaction latency constraints.

Total delays must be reported separately:`capture hardware/transport + driver queue + deliberate lookahead + GPU graph + present queue + display scanout`. Veyra can only accurately measure the part after entering this process; without an external high-speed camera or device timestamp, the internal delay must not be called click-to-photon.

If the player himself relies on Veyra preview to control the game, the default `NR Low Latency` or `FG Low Latency`;Allowed if capture card HDMI OUT passes through player monitor and Veyra only serves viewer, recording or second screen `Buffered Quality`, because the control delay goes through the direct link.

Image quality benefits are not linear: from only seeing A to waiting until B, you can do real A↔B bidirectional flow, occlusion judgment and intermediate frames, which are the main benefits; waiting for C mainly improves acceleration, lens cut confirmation and depth stability, which are usually secondary benefits. By default, interactive latency cannot be sacrificed for small C gains.

### 8.5 Preset and post-processing

- Feature 18 exposes confirmed NR preset/style/intensity/local tone/local structure/skin and other parameters; parameter types must come from the verified contract;
- DLSS SR model preset is only used when supported by official header/API; E/F/J/K/L/M must not be hard-coded by third-party README;
- Can be done `Natural`, `Old Video`, `AI Video`, `Game Capture` Four configuration presets, but presets are just collections of parameters;
- `Old Video` Light deblock/deband can be done before DLSS,`AI Video` Scene-cut and history clamp can be enhanced; it must be made clear in the UI/log that these are not DLSS itself;
- Post-processing only allows bounded detail/color mix, anti-ringing clamp and switchable sharpening. Strong filters that would mask the true output of DLSS must not be overlaid by default.

## 9. Specific specifications of the three modes

### 9.1 CaptureSource

Implementation: FFmpeg `libavdevice` of `dshow` input; only supports devices enumerated by Windows. The first version does not connect to private SDKs such as Elgato/Blackmagic.

must:

- Enumerate video/audio devices and display friendly names and available formats;
- Users can choose the actual announced 1920×1080 or 3840×2160, 30/60 fps and audio equipment of the device; the first certification sample must contain 2160p60;
- Accept SDR formats that are actually supported by devices in NV12/YUY2/MJPEG/H.264/HEVC; cannot silently disguise themselves as requested formats; P010/HDR must not be mistaken for SDR;
- `fflags=nobuffer`, low-delay, controlled `rtbufsize`;Ingress latest-frame mailbox capacity is 1, A/B/C window in the picture has a maximum capacity of 3;
- Drop old video frames when processing falls behind, count and reset temporal history; the audio ring buffer has an upper limit;
- Explicitly provided by the UI `NR Low Latency / FG Low Latency / Buffered Quality`, displays the active lookahead frame number and converted milliseconds;
- window/fullscreen present; VSync/tearing behavior explicit;
- Display the latency of capture ingress, GPU graph, and present queue separately; do not call the internal time end-to-end click-to-photon.

Reference gate: real 4K60-capable device input 2160p60, continuous 30 minutes; ingress queue ≤1, history window ≤3; working set/video memory has no continuous growth; device removed=0; A/V is audible; NR Evaluate is all successful; when FG is on, the internal generated cadence is 120 Hz and the generated frames are not equal to adjacent frames/simple blend. Also run 1080p60→4K output to prove the SR path. Phase 7 remains blocked without a 4K device and cannot be replaced with files or virtual cameras.

### 9.2 MediaFileSource + DisplaySink

must:

- H.264/HEVC, MP4/MKV/MOV, up to 3840×2160, 23.976–60 fps; priority sharing of D3D12VA decode; software fallback explicit;
- Open, play, pause, seek, close, full screen, window resize;
- WASAPI audio master clock, video press PTS present;
- First frame reset after 10 random seeks; history before seek must not be displayed;
- Support external SRT and the first text subtitle in the container; ASS/SSA at least uses libass to render basic styles correctly. Subtitles are always synthesized after FG and cannot be distorted by NR/FG;
- EOF/drain, loop and error status are truly visible.

A/V gate: 4K30 and 4K60 loop for 30 minutes each, drift absolute value ≤50 ms; P95 present lateness, real source frame drop, decoding fallback into the log; theoretical FPS cannot be used instead.

### 9.3 ImageSource / ExportSource + EncodeSink

picture:

- WIC decode PNG/JPEG, apply EXIF orientation;
- Single frame NR reset=1; motion/depth defaults to Zero; optional SR;
- PNG/JPEG output, retains ICC/EXIF capabilities if implemented, otherwise explicitly reports discarding;
- Do not overwrite original file; write first `.partial`, atomic rename after verification.

video:

- Use the same file demux/decode/EnhanceGraph; writing another Python core is not allowed;
- Input/output up to 3840×2160; output CFR 23.976/24/25/30/50/60/120 or source nominal×2; DLSSG only generates intermediate frames, timestamps are strictly between adjacent source frames;
- Feature 18/FG output is converted to NV12 on GPU; spurious P010 must not be generated when 10-bit/HDR is not yet supported;
- D3D12 NVENC using Video Codec SDK 13.1: Registration `ID3D12Resource`, providing input/output fence point for each slot, encoding H.264 or HEVC; disabling the entire frame GPU→CPU raw readback;
- Just hand the compressed bitstream to FFmpeg `libavformat` mux; remux audio first, AAC if container is not compatible; copy/convert subtitles when compatible, otherwise report explicitly before starting;
- When canceling, stop the producer, drain/abort encoder and muxer, and then delete only the tasks of this task. `.partial`;Successful files will not be deleted;
- After completion, use ffprobe + its own decoder to review the frame number, size, FPS, duration, audio track, and first and last non-black frames.

## 10. UI

A Win32 executable program with three tabs:

- `Capture`: Device, format, audio, output size, NR/SR/FG, quality file, start/stop;
- `Player`: Open, play/pause, seek, full screen, NR/SR/FG, quality file;
- `Export`: Picture/video, output path/size/FPS, quality file, start/cancel, progress;
- `Diagnostics` Folding area: runtime identity, Feature 18 state, guidance provenance, depth age, reset reason, FPS, GPU ms, queue depth, dropped frames.
- Set up persistence, first run dependency check, recent files/devices, log export, post-crash `.partial` Recovery/cleanup prompts are first-run and may not be left as "do this later."

The initial UI can be simple, but errors cannot just be logged. Any fallback (software decode, Zero motion, depth disabled, FG unavailable) must be clearly stated in the UI.

## 11. Performance budget

Reference machine: RTX 5070, driver 616.56, Windows 11, HAGS on.

- 4K60 native input, NR-only: The RTX 5070 reference machine must not continue to backlog for 30 consecutive minutes, and the source frame processing drop is <0.1%; if the actual P95 graph time exceeds 16.7 ms, the 4K60 realtime gate fails and the resolution cannot be reduced silently;
- 4K60 + FG 2X: The internal cadence must stably generate a 120 Hz timeline; when the display is less than 4K120, you can use offscreen to verify the generated output, but the UI must indicate the actual present upper limit;
- `NR Low Latency` of `lookaheadFrames=0`; `FG Low Latency=1`; `Buffered Quality=2`. These numbers represent how many back frames need to be seen to generate the current interval, and are not equivalent to claiming that the display latency is exactly `N/f`;The actual ingress→present and the external end-to-end time must be measured;
- Capture ingress queue depth ≤1, history window ≤3, GPU in-flight slots 4–6; prohibiting the creation of deeper hidden queues in order to pass the 4K gate;
- Player 4K60: Do not actively lose source frames due to normal processing; if the computing power is insufficient, the selected feature must be explicitly paused/downgraded, and PTS cannot be tampered with;
- Export: D3D12 NVENC, does not read back raw pixels; the throughput can be lower than real-time, but the memory/video memory has an upper limit, and the working set does not grow linearly over time;
- 4K operation must record the D3D12 budget/usage and the peak value of each resource pool; the RTX 5070 12 GB reference machine still retains at least 1.5 GiB budget headroom at the peak, otherwise the gate fails;
- Each pass records GPU timestamp; CPU wall time must not be used instead of GPU cost;
- Depth If the real-time path exceeds the budget, Auto reduces the update frequency or turns off the depth, and frames cannot be backlogged.

If the threshold cannot be reached due to real hardware, you can apply for revision from the user with actual logs; the Agent is not allowed to relax the gate on its own.

## 12. Quality Verification

Fixed corpus:

- Thin line/texture slow movement;
- Substantial high-speed panning;
- Covering and revealing;
- Pyrotechnics/Particles/Translucency;
- human face/skin;
- Animation/2D graphics;
- UI/subtitles;
- Hard cuts, flashes, repeated frames, dropped frames;
- Old compressed video;
- Deformation/texture drift of AI-generated videos.

Each segment outputs at least `off / zero / motion / motion+depth / auto`. Save: input hash, configuration, runtime hash, output hash, flow/depth/confidence visualization, reset timeline, GPU times.

"Better than Magpie" is not a release condition for a single screenshot. You must have the same machine, the same input, the same output resolution/FPS, and the same parameters, and at least win the temporal residual/flicker and blind review of the specified scene at the same time before you are allowed to write scene-limited conclusions.

## 13. Security and Licensing

- `nvngx_dlssnr.dll` Fixed SHA256 `E16BCF15E16E13F527491CDF7845B2FE6521A738D8F7C9C721866A8496E1FC8E`, size `165840496`, signed by NVIDIA; do not modify, submit, or distribute;
- `renodx-dlss5-1.addon64` Fixed SHA256 `837B6A34D41C0EB75CB105AFEB5B985CFC72CB7F3A786C5DBB3F5415C45C978F`, size `359424`, not signed; not loaded, not injected, not distributed;
- All DLLs with absolute paths and restricted `LoadLibraryExW` flags loading;
- Magpie GPLv3 and unlicensed competing product codes may not be copied;
- NVOF SDK, DLSS SDK, ORT runtime, model, and FFmpeg binary each have manifest, hash, and license;
- A separate distribution license review must be completed before publicly publishing/installing packages/uploading artifacts; this specification only authorizes local research and development.

### 13.1 Project decisions after official release of DLSS 5

- NVIDIA has officially released DLSS 5 consumer functions, which does not mean that the public SDK has been opened to any Windows video application; "the presence of runtime in the driver" does not mean having header, Application ID, calling contract or distribution rights.
- The user decides that the current version will continue the experiment with a fixed identity `nvngx_dlssnr.dll`/Feature 18 is the R&D backend. This decision only changes development priorities and does not remove the hash, signature, absolute path, closeable, and not redistributable constraints.
- Replacement DLLs must not be extracted from the game directory, driver OTA cache or third-party releases; external dependencies must not be renamed, patched or hidden in installation resources.
- Product UI and logs must be displayed `Experimental local runtime`, actual version/hash and unavailability reasons. Experimental feature fails closed when exact hash not found, non-DLSS diagnostics/settings interface of the app can be launched.
- If the public SDK is truly provided in the future, independent `OfficialDlss5Backend` Or do a documented backend replacement; the unknown ABI must not be treated as an in-place upgrade to the current Feature 18.

## 14. V1 Definition of Done

Satisfy both:

1. Phase 0–7 gate and independent reviewer all passed;
2. All three tabs have real end-to-end screen recording/log/output evidence;
3. Capture 30 minutes, Player 30 minutes, Export fixed sample all passed;
4. Feature 18, the real Create/Evaluate/return code of SR, NVOF, and DLSSG enters the log;
5. Guidance visual proof is not Zero pretending to be motion/depth;
6. Picture/video output is not black, not constant, not simple copy; FG frame is not repetitive/linear mixing;
7. A/V, PTS, frame count, duration, reset, latency and memory reach thresholds;
8. proprietary/local assets are not tracked by Git;
9. The UI explicitly states all fallback and experimental properties;
10. No unverified claims of "native equivalence" or "overall superiority to Magpie" are made.
11. There is complete independent evidence for 4K30/60 Player, 4K60 Capture, and 4K H.264/HEVC Export; the single SR harness of 1080p→4K cannot be used to pretend to be 4K product support;
12. Setup, dependency diagnostics, device loss/reopening, export crash recovery and log export reach first behavior;
13. If NVIDIA/model/FFmpeg/encoder distribution rights have not been resolved, only tag `release candidate / distribution blocked`, installation packages with restricted assets cannot be generated and publicly uploaded.
14. All "passed" states must be supported by the corresponding gates of the current Product Spec; when harness-only, fake 4K, manifest-only, or old gates with shortened thresholds are found, the state must be rolled back and rechecked.
