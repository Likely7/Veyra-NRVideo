# 2026-09-17 Diagnosis: HEVC file cannot be opened + export aborted midway

This document only records the evidence and conclusions of this investigation. The product code has not been changed in this round; the repair plan in Section 5 below requires user approval first.

enter:

- video:`C:\Users\123\Desktop\IMAX.Laser.Pre.Show.New.2160P.DDP5.1.Atmos-ZhiLuan.mkv`
- Application log:`E:\App\Veyra-1.3.2beta4-win64-portable\logs\veyra-app.log`
- Export failure log:`C:\Users\123\Desktop\Export failed\`(8 copies of export-worker + 7 copies of veyra-app)

## 0. Conclusion

1. **The reason why it cannot be opened is not this video, but the overall HEVC decoding of the native D3D12VA is unavailable. **
   Native = RTX 5070 + driver 32.0.16.1656 (616.56). Any HEVC file (720p/2024p/2160p, including native
   File compiled by NVENC itself) Go `D3D12VA` will fail on the first picture and **share Veyra's
   D3D12 device is marked removed (`hr=0x887A0005`)**. software decoding fallback is continued on the same dead device, graph initialization
   It then fails and the session exits directly - all the user sees is "Cannot Open".
2. **The export failure has nothing to do with HEVC and is an issue with the source file timestamp. ** The timestamp of the 10467th source frame of the source file is greater than the constant frame rate
   The grid is a full frame late (+33.333 ms, not quantized jitter), hitting `CfrTimeline` Hard verification; mid-stage jumps are consistent as designed
   Denied (only last 3 frames exempt), export actively aborted and retained `.partial`. 
3. Incidental discovery (export path for another machine): RTX 5060 for that machine `nvEncOpenEncodeSessionEx` Third gear
   apiVersion all rejected (`status=15`), return to Media Foundation MFT; the old version of 9/16 does not have this fallback,
   So that one was a bust instead of an eight-and-a-half-minute run.

## 1. field evidence (original user log)

`E:\App\Veyra-1.3.2beta4-win64-portable\logs\veyra-app.log:3072-3088` (2026-09-17T08:02:15Z =
16:02 local time, RTX 5070 / 32.0.16.1656):

```
[media] demuxer: opened codecId=172 streams=2 videoStream=0 durationUs=72334000 timeBase=1/1000
[media] decoder: d3d12va decoder opened codec=hevc 3840x2024 lowLatency=false (shared Veyra device)
[source-file] opened 3840x2024 dur=72.334s avgFps=60.000 container=matroska,webm codec=hevc pixelFmt=yuv420p hw=true ...
[ERROR] [media] decoder: send_packet failed code=-22 text=Invalid argument
[WARN ] [source-file] D3D12VA first-frame fallback to software reason=send-packet-error path=redacted
[media] decoder: software decoder opened codec=hevc 3840x2024 pixFmt=0 threads=4 activeThreadType=1 ...
[media] decoder: frame#1 stamp=0 tb=1/1000 -> ptsUs=0 format=0 <- software decoding first frame normal
[ERROR] [gpu-timestamp] query heap hr=0x887A0005 <- device has been removed
[ERROR] [gfx-util] upload buffer alloc failed size=4 hr=0x887A0005 <- Empty descriptor heap cannot be created
```

That is: the device is `device created / timestamp heap created` is OK (same session 08:02:14 two S_OK),
There is only one D3D12VA HEVC decoding attempt in between, after which all D3D12 resource creation returns "Device Removed".

## 2. Control experiment (reproduction on this machine)

The video file itself is first excluded: the software decodes the entire film for 12 seconds with zero alarms; D3D11VA/DXVA2 hardware decoding 62 frames with 0 errors.

| experiment | Command points | result |
|---|---|---|
| IMAX file software decoding | `ffmpeg -i IMAX.mkv -f null -` | Completed in 12s, no warning |
| IMAX file D3D11VA | `ffmpeg -hwaccel d3d11va ... -frames:v 60` | exit=0, 62 frames 0 error |
| IMAX file DXVA2 | `ffmpeg -hwaccel dxva2 ... -frames:v 60` | exit=0 |
| IMAX file D3D12VA | `ffmpeg -hwaccel d3d12va -frames:v 5` | **exit=-22**, `hardware accelerator failed to decode picture` + every frame after that `Could not create the texture` |
| Native NVENC composite 3840x2160 HEVC | `d3d12va` | **exit=-22** (same two errors) |
| Native NVENC composite 3840x2024 HEVC | `d3d12va` | **exit=-22** |
| Native NVENC composite 1280x720 HEVC | `d3d12va` | **exit=-22** |
| 1.mp4 (1080x1920 H.264) | `d3d12va` | exit=0 |
| **Veyra.exe body** (1280x720 HEVC + `--smoke-seconds 6`) | See below | frames=0 failed=true, exit=1 |

Veyra ontology reproduction (change to a completely different HEVC file and follow the product's own code path):

```
[media] decoder: d3d12va decoder opened codec=hevc 1280x720 lowLatency=false (shared Veyra device)
[ERROR] [media] decoder: send_packet failed code=-22 text=Invalid argument
[WARN ] [source-file] D3D12VA first-frame fallback to software reason=send-packet-error
[ERROR] [gpu-timestamp] query heap hr=0x887A0005
[ERROR] [gfx-util] upload buffer alloc failed size=4 hr=0x887A0005
[app] smoke frames=0 generated=0 failed=true... <- Not a single frame came out
```

This command is appended to the user's portable package `logs\veyra-app.log`(One-time 6 seconds, settings unchanged:`--smoke-seconds>0`
Will not read/write preferences with "Recently Opened").

Conclusion: **The inability to open has nothing to do with this IMAX file**; HEVC+D3D12VA on this machine 5070 + 616.56 is broken.
H.264+D3D12VA is normal, HEVC+D3D11VA is normal.

## 3. Code path (why does "rewind successfully" cause the entire session to exit)

- `EngineController.cpp:200`:Local file fixed `od.preferHardwareDecode=true` + Shared device/queue (no UI switch).
- `FFmpegVideoDecoder::openD3D12VA()`: Make Veyra her own `ID3D12Device` Packaged `AVHWDeviceType_D3D12VA`. 
- `MediaFileSource::read()`: first packet `send_packet` failed → `fallbackToSoftware()`(Restart demuxer +
  software decoding), but the entire set of graphics/renderers still uses the D3D12 device that has been removed, so `EnhanceGraph::initialize()`
  exist `gpu-timestamp` / `gfx-util` fails and the session exits with the wrong path.
- The export path is the opposite:`VideoExportJob.cpp:67` fixed `od.preferHardwareDecode=false`(software decoding), so export
  I won't step on this trap - this is the reason why the user's 5060 machine can export all the way to frame 10467.

## 4. Export failure: evidence and mechanism

Two rounds of export (started at 01:29:06 and 01:40:29, each running about 8 minutes and 45 seconds) were aborted at the same frame:

```
[ERROR] [export-timeline] CFR rejected source=10467 pts=348.93333333333334 expected=348.9
        deviationMs=33.333 estimatedFrames=20451 outputIndex=20933
```

Source file (export input): 1920x1080 H.264 / 29.999 fps / AAC 44.1k stereo / mp4,
`stream->duration=61353000 @1/90000` = 681.7 s, 2 streams.

mechanism(`include/veyra/engine/CfrTimeline.h`): `accepts()` In the source of "exactly an integer number of ticks per frame"
 (90000/30 = 3000 tick, `ticksPerFrame` is an integer) on the requirement `|pts - (origin + i/30)| <= 1e-9`, 
That is to say, it must be a perfect fit;`tailAccepts()` Only let go of the ≤1.5 frame deviation within the last 3 frames of "container duration × frame rate".
Frame 10467 falls in the middle of frame 20451 → take the hard failure branch, stop writing to disk and retain partial.

The deviation is a full frame (33.333 ms), not a quantized jitter: the first 120 frames are sampled exactly as 30/1 (otherwise preflight would
Select 30000/1001), indicating that there is one less grid slot in the source timestamp before and after frame 10467.

Two possible sources, the log suppresses "decoding side dropped frames" very low:

- The file itself dropped frames / timestamp jump (VFR recording, recording dropped frames) - most likely;
- Decoding side dropped frames - triple exclusion:`receiveFrame()` Defeat `[ERROR] media ... receive_frame failed`; 
  Corrupted packet and corrupted frame in `MediaFileSource.cpp:251` / `:273` It is **hard failure and log** (stated in the source code)
  "refusing to skip source data", there is no silent dropped frames path); the two worker logs are in addition to the two CFRs mentioned above.
  Not a single line of decoding/corruption related errors in the entire 8 minutes and 45 seconds.

**To be confirmed**: It is necessary to export the source file (or generate a packet timestamp list on the machine) before a final judgment can be given.

Also record a **different** failure (the 5 workers on 9/16, all ended within 3 seconds and exited cleanly):

```
[nvenc] CreateInstance status=0
[nvenc] OpenD3D12Session status=15                    <- NV_ENC_ERR_INVALID_VERSION
[ERROR] ... No fallback, export failed on the spot (old version 1.3.0)
Version 9/17: retry apiVersion=12.0 status=15 / 11.0 status=15 → fall back to MediaFoundation-MFT, export continues
```

and `NvencD3D12Encoder.cpp:49-54` The comment is consistent ("observed on a user RTX 5060"). The current version relies on MF to protect itself.
You can continue to export, but please note that the MF path is in `bitrateMbps=0` Time is gone `UnconstrainedVBR + Quality=75`
 (`MfVideoEncoder.cpp:310-313`), only declare 20 Mbps on the media type (`:332`), **The encoder target code rate is completely
Not controlled by user settings** - A downgrade that is outside of this scope but should be recorded.

## 5. Suggestions (to be decided by the user, the code has not been changed in this round)

**A. Verification that can be done immediately (no need to change the code)**

1. Take this IMAX file and play it on the RTX 5060 machine (driver 581.57):
   - Can play → 616.56 driver D3D12VA HEVC return; conversely can also confirm that 581.57 is available.
   - Cannot put → Common factors other than environment/hardware and need to be further positioned.
2. To stay in 616.56: tell NVIDIA (or roll back to previous driver version first) - this machine can give a minimal reproducible use case
    (`ffmpeg -hwaccel d3d12va -i any_hevc.mkv -f null -`). 

**B. Product side repair (my suggested order)**

1. **Fail and throw away equipment (must do)**:`send_packet` Called after the first failure of D3D12VA
   `ID3D12Device::GetDeviceRemovedReason()`, if `DXGI_ERROR_DEVICE_REMOVED` Just rebuild the device context
   As shown in the figure, use software decoding to continue; you cannot let a dead device drag the entire session out. This is also a direct fix for "users see that it cannot be opened".
2. **HEVC hardware decoding capability detection (recommended)**: Use an **independent disposable device** to run a minimal HEVC hardware decoding detection within the process
   (1 frame, 32x32 is enough). If it fails, disable D3D12VA HEVC for the driver session and directly use software decoding - to avoid opening HEVC every time.
   Break the equipment first. The probe must be isolated from the main device, otherwise it will be a repeat of today's failure.
3. ** (optional, high cost) HEVC adopts D3D11VA hardware decoding **: The native D3D11VA is normal, but a new decoding path needs to be written and
   To share D3D11 textures back to D3D12 images, the workload is significantly greater than 1+2; it is recommended to do 1+2 first and then evaluate.
4. There is currently no decoding mode switch for local files (only the RemotePlay panel has it). Adding a "force software decoding" switch can be used as a safety net.
   But it doesn’t cure the root cause-users don’t know when to prescribe.

**C. Export side (will wait until we get the source file to decide)**

Three choices, sorted by "honesty first":

1. **Export with guaranteed timestamp**: Used to output PTS `round(pts*rate)` Instead of the frame number, the notch is retained (mp4 allows a certain
   Double the duration), perfectly A/V aligned, no pretense of CLF;`outputIndex` The 2x grid of FG should be changed together.
2. **Padding to strict CFR**: Repeat the previous frame at the gap (the user sees 1 frame of stutter at a time), maintaining the existing "output strict CFR" commitment.
3. **Status quo remains unchanged**: Just state clearly "Nth frame offset X milliseconds" in the UI/log and let users choose other tools - I don't recommend it.
   What users get is a process that is half done.

No matter which one you choose, you need to first expand the "Tail 3 frame exemption" into a "Middle ±1 frame resynchronization" policy document, and then
`CfrTimeline` Upfill single test (integer tick, non-integer tick, jump, regression tail).

## 6. Unverified / Boundary (not allowed to be considered passed)

- HEVC D3D12VA not verified on 581.57 or other drivers (native only 616.56).
- The export source file has not been obtained, so "the file itself dropped frames" can only be judged by probability, without packet-level evidence.
- The actual image quality of MF MFT has not been tested (bitrate 0 → MFT default value).
- None of the conclusions have been verified on RTX 30/40, AMD, and Intel.
- There are no Windows TDR (4101) events natively,`0x887A0005` The driver internally marks the device for removal, not the GPU suspend reset;
  This is consistent with "D3D11VA is normal at the same time", but reasons other than the driver cannot be inferred from this.

## 7. Evidence documents used this time

- `logs/diag-20260917-hevc-d3d12va/ffmpeg-d3d12va-imax.txt`(Native FFmpeg 8.1.1 D3D12VA full verbose log)
- `logs/diag-20260917-hevc-d3d12va/ffmpeg-d3d11va-imax.txt`(Same file D3D11VA comparison, 62 frames, 0 errors)
- User log:`E:\App\Veyra-1.3.2beta4-win64-portable\logs\veyra-app.log`(Lines 3072-3088)
- Export log:`C:\Users\123\Desktop\Export failed\export-worker-32444.log` / `-27300.log`

Reproduction command (native, including one D3D12VA attempt that refreshes device status):

```powershell
# Software decoding (baseline)
ffmpeg -hide_banner -i IMAX.mkv -f null -
# D3D12VA (recurring fault)
ffmpeg -hide_banner -loglevel verbose -hwaccel d3d12va -i IMAX.mkv -frames:v 5 -f null -
# D3D11VA (control)
ffmpeg -hide_banner -loglevel verbose -hwaccel d3d11va -i IMAX.mkv -frames:v 60 -f null -
# Veyra body (any HEVC file will be reproduced)
Veyra.exe <any_hevc.mkv> --smoke-seconds 6
```

## 8. Repair implementation: HEVC changed to D3D11VA (completed on the same day, 2026-09-17)

User decision: **HEVC will always be connected to D3D11VA, and no longer try your luck with D3D12VA. **

### 8.1 Implementation

| document | change |
|---|---|
| `include/veyra/media/FFmpegVideoDecoder.h` / `src/media/FFmpegVideoDecoder.cpp` | New `openD3D11VA()`(Same adapter private D3D11 device + shared texture ring + D3D11→D3D12 fence),`HardwareSurfaceView`, `receiveFrame()` Publish the shared surface frame by frame;`hardwareFrameImportable()` Support D3D11 surface |
| `include/veyra/pipeline/FramePacket.h` | New `HardwareSurfaceInput`(texture / subresource / wait fence / texture size), passed with the frame packet |
| `include/veyra/pipeline/EnhanceGraph.h` / `src/pipeline/EnhanceGraph.cpp` | `process()` Added hardware parameters; ingress support `AV_PIX_FMT_D3D11`, sharing the same SRV/wait logic with D3D12VA |
| `include/veyra/source/IFrameSource.h` / `src/source/MediaFileSource.cpp` | `SourceOpenDesc.d3d12AdapterLuid`, `SourceInfo.videoDecodePath`; **HEVC → D3D11VA**, the remaining encoding still uses D3D12VA, if it fails, then software decoding |
| `include/veyra/gfx/D3D12DeviceContext.h` / `src/gfx/D3D12DeviceContext.cpp` | `AdapterInfo.luid`(D3D11 devices require the same adapter) |
| `src/engine/EngineController.cpp` / `src/engine/VideoExportJob.cpp` wait | Pass adapter LUID with `&packet.hardwareSurface` |
| `tests/integration/HardwareImportImageTests.cpp` | Supports two hardware paths, printing real decoding path and shared surface information |
| `CMakeLists.txt` | `veyra_media` Link `d3d11` |

### 8.2 Why is it "copied into its own shared texture" instead of directly sharing the decoding surface?

Actual measurement (native RTX 5070 / 616.56):

1. Add to FFmpeg's decoding pool `SHARED_NTHANDLE` → `[AVHWFramesContext] Could not create the texture (80070057)`, 
   That is, the driver refuses to enable sharing on the DXVA decoded output texture.
2. Create a new NV12 texture yourself and only add `SHARED_NTHANDLE` → Same `0x80070057`. 
3. Replace with `D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE`(standard combination of NT handle sharing)
   → Created successfully, D3D12 `OpenSharedHandle` success.

So the final structure: FFmpeg uses the standard (non-shared) decoding pool → **GPU copies** the decoded slices each frame into our own shared texture ring (8 slots,
Preserve decoding alignment size) → D3D11 fence plus signal → Picture on D3D12 queue `Wait` Sample again. Zero readback and zero CPU wait throughout the process.
The image entry is originally differentially sampled according to absolute texel index, so the alignment blank (HEVC 128 alignment) will naturally not be read in.

Slot reuse security: application `read()` D3D12 work is only submitted once per frame, and the 6 command slots will force "the N-6th frame to be submitted before the Nth frame is submitted.
The GPU work is done" 8 slots > 6+1, so when a slot is overwritten 8 frames later, its last read has completed. Two copies within the same slot
There's also a D3D11 side fence waiting to be discovered.

### 8.3 Verification (`veyra_hw_import_image_tests`, hardware decoding vs software decoding (pixel-by-pixel full image comparison)

| Input | decoding path | Decoding side | result |
|---|---|---|---|
| 1280x720 HEVC (native NVENC) | `d3d11va` | 1280x768 (aligned) | `FULL_IMAGE_PASS=1 worst=0` |
| 3840x2160 HEVC (native NVENC) | `d3d11va` | 3840x2176 (aligned) | `FULL_IMAGE_PASS=1 worst=0` |
| **IMAX 3840x2024 HEVC (User File)** | `d3d11va` | 3840x2048 (aligned) | `FULL_IMAGE_PASS=1 worst=0` |
| 1080x1920 H.264 (return) | `d3d12va`(unchanged) | 1080x1920 | `FULL_IMAGE_PASS=1 worst=0` |

`worst=0` = The average absolute error of the whole image of 4 frames is 0, indicating that the sharing/copying/cropping link is completely consistent with software decoding, without color or geometric distortion;
Included in the test `hardwareImportFixtures`(1/3 slice texture array) also passes.

### 8.4 Not verified (not allowed to be considered passed)

- **Did not run Veyra body smoke**: in the build directory `veyra.exe` occupied by another running instance.
  Full target compilation (`cmake --build <dir> -- -k 0`) Result: **105/105 other targets all compiled and linked passed**, the only one that failed was
  `veyra.exe` link (`LNK1104: Cannot open file "veyra.exe"`, pure file lock). So "Open IMAX file, play for 30 seconds"
  This item is left to the user for easy acceptance.
- Not tested for 10-bit HEVC (P010); not tested for AMD/Intel adapters; not tested for low-latency (capture) paths.
- The reasoning for 8-slot multiplexing relies on the current architecture of "applying 6 command slots + submitting one frame for each read". Changing the ring size or scheduling needs to be re-evaluated.

## 9. Export repair: whole slot gap frame generation (On the evening of the same day, the user decided to "fix the export")

### 9.1 Strategy

- **Only fill in if "exactly an integer number of grid slots are missing":`CfrTimeline::missingSlots()` Requires that the frame timestamp falls on the grid
  (residual ≤ half a container tick), and moved forward 1..2 slots relative to the current index. Sources that fall outside the grid (true VFR jitter) or jump more than 2 slots,
  **Still hard failure**, the output does not land.
- The gap is repeatedly filled with the last real picture** (`multiplier` output frames, consistent with the number of output cells in a normal grid), **no forged interpolation**:
  DLSS-G cannot use "same frame" for interpolation, and hard interpolation will fabricate motion. frame generation counts `hold`, and separately counted `gapFillEvents/gapFilledSlots`. 
- Complete immediately `CfrTimeline::resync()` Re-anchor phase, subsequent frames continue to be strictly verified; 120 frame sampling of pre-check
   (`CfrTimeline::select()`) also recognizes the same slot gap, otherwise the file will be rejected before entering the cycle.
- The conclusion will be written clearly:`(The source file is missing frames at N/M frames, and the previous frame has been copied and filled in at a constant frame rate)`;There is another line in the log
  `[export-timeline] gap filled … (previous frame repeated; no interpolation invented)`. 

### 9.2 Verification

material:`testsrc2` 30fps / 6.000s / 180 frames CFR with `select` Cut out sample points accurately (keep the timeline):
`exp_hole1.mp4`(Missing frame 60, frame 179, timestamp 1.9333→2.0333) and `exp_hole3.mp4`(Missing 60/61/62, 177 frames).

| use case | Order | result |
|---|---|---|
| unit strategy | `veyra_repair_contract_tests` | **197 checks / 0 failures** (6 new items: gap recognition, off-grid jitter rejection, >2 slot rejection, post-resync realignment) |
| Missing 1 frame export | `veyra_export_probe exp_hole1.mp4 out_hole1.mp4` | **exit 0**; `gap filled source=60 … missingSlots=1`; `source=179 hold=1 output=180 gapFillEvents=1`; `export-verify decoded=180 expected=180 passed=true` |
| Missing 3 frames export | `veyra_export_probe exp_hole3.mp4 out_hole3.mp4` | **exit 1**, `CFR rejected source=preflight`, **No output file generated** (boundaries are not relaxed) |
| ungap regression | `veyra_export_probe exp_src.mp4 out_clean.mp4` | exit 0, `gapFillEvents=0 hold=0 output=180`, verify passes |
| **Export the application body without interface** | `Veyra.exe exp_hole1.mp4 --export-out … --max-frames 80` | **exitCode=0**, the output exists,`[app] export result=true`, verify `decoded=81 expected=81` |
| Is it the "previous frame" that is being added? | Output frame 60 vs source frame PSNR | Source frame 59 (the last frame before the hole) **43.64 dB**, source frame 60 (the first frame after the hole) 20.47 dB, source frame 57 22.20 dB → It is indeed a repeat of the previous frame, not interpolation/fabrication |

### 9.3 Modify files

`include/veyra/engine/CfrTimeline.h` (`missingSlots()` / `resync()` / `select()` gap tolerance),
`src/engine/VideoExportJob.cpp`(frame generation + heavy anchor + count + closing copy),
`tests/unit/RepairContractTests.cpp`(strategy use case),
`tools/export_probe/main.cpp` + `CMakeLists.txt`(Export verification platform without interface).

### 9.4 Boundaries (recorded truthfully)

- Only 1..2 slots are compensated; deviations above 3 slots or outside the grid are still rejected - **VFR sources are not quietly exported as CFR**.
- The gap is "frozen on the previous frame", and the DLSSG interpolation of the first frame after the gap is still taken from the two frames (before the hole, after the hole); the movement speed of that place will be faster than the real
  The timeline is slightly faster, which is an inherent cost of dropped frames in the source material itself, without any additional forgeries.
- The number of frame generations is taken into account `hold`("Duplicate frames" in the export summary), not added `ExportCounts` fields to avoid disturbing the UI contract.
