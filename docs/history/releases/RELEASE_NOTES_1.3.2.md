# Veyra 1.3.2beta test package instructions (isolated branch build, not released)

**This is a beta package for users to test on actual machines, not an official release. ** Build source: branch
`codex/capture-decode-latency-20260916`(main not merged, not pushed, Release not created).
This package is based on all the contents of 1.3.1beta, focusing on capture (MPEG/compressed format) link reconstruction.

## 1.3.2beta2 fixes (must read for those who received beta1)

**beta1 has a regression that seriously affects the native capture format (YUY2/NV12/RGB series)**: the frame pool modification of the decoding worker
Incorrectly applied to uncompressed paths,`read()` Put the native path `pendingFrame` Leave blank, the next driver callback is determined to be
Capture error → The engine reconnects repeatedly (about once every 1 second), and the user sees "only 2 frames in capture".
Compression formats (MJPEG/H.264/HEVC) are not affected, which is why it is not exposed in the MJPEG test of beta1.
beta2 has been fixed, and the four paths are run for 2 minutes each on real devices: YUY2 1080p60 7664 frames / YUY2 4K18 2150 frames /
MJPEG 1080p60 7176 frames / MJPEG 4K18 2150 frames, all 0 dropped frames, no reconnection.
New `scripts/acceptance/capture-paths-smoke.ps1`: One command to verify both native and compressed paths.

## 1.3.2beta3 fix: PS5 streaming "cannot connect"

**Phenomenon**: In the previous version, streaming was often unavailable, reporting "PS5 has ended or refused to stream (termination code 12 / error 2012)" or 2004.
And the more you try again, the less likely you are to connect.

**Actual root cause** (measured directly with the local PS5): PS5 will judge the new connection as ** within about 20 seconds** after the session ends.
`RP_IN_USE`(The session is still occupied). And our old retry backoff is only **1/2/4 seconds** - all three retries hit this window,
It was rejected every time and then gave up directly; all the user saw was "Unable to connect". Clicking repeatedly will just keep refreshing the window.

**FIX**: Recognized `RP_IN_USE` When the backoff is changed to **10 / 20 / 40 seconds**, the interface displays "PS5 is releasing the previous streaming session.
Automatically retry after waiting (n/3)"; ordinary network interruptions still use the original 1/2/4 seconds.

**Actual test evidence** (same PS5, same PC):

| scene | result |
| --- | --- |
| H.264 / 20 Mbps / 20 seconds | 1118 frames, hardware decoding, 0 errors |
| H.265 HDR / 100 Mbps / 25 seconds | 1373 frame, hardware decoding, 0 errors |
| **Reconnect immediately 3 seconds after the last session ends** | Automatically wait → Retry → **2715 frames, 0 errors** (the old version will definitely fail here) |

New `veyra_remoteplay_probe.exe`(Output with the build, not in the portable bag): You can test streaming without opening the GUI,
`--codec h264|h265|h265hdr --bitrate <kbps> --seconds <n>`, to facilitate comparison of bit rate/encoder/reconnection later.

**Note**: **Do not click continuously to reconnect** after streaming failure - each failure will reset the PS5 release window;
The new version will wait automatically. It is recommended to wait for more than 20 seconds when reconnecting manually.

## The multi-frame upper limit of 40 series: can reach 6X (clarified on 2026-09-17)

The placement point of the patch in the runtime library is `test dl,dl /je <Blackwell-only check> /mov esi,5`: **5 (6X) is originally
The default upper limit**, "Blackwell only" is just a conditional branch attached to the front. Our patch skips that branch
 (`0f 84 → eb 04`), the comment clearly states "all count/index/profile restrictions after the branch are retained". Therefore **40 is after patching
The upper limit of reporting is 5 (6X)**, and the UI will provide magnification options accordingly (the options are reported by the runtime library `maxGeneratedFrames` drive,
There are no hard-coded restrictions like 40 series = 4X).

**Not yet verified on 40 series machines** (this machine is only 50 series). Three things need to be confirmed:
`FG capability available=true multiFrameMax=5`, the actual number of generated frames is close to 5×, and the picture is stable
(**Ada does not have Blackwell's flip metering hardware and high rate timing is the biggest unknown**).

40 series verification command:
```powershell
.\Veyra.exe <Any video> --fg --fg-multiplier 6 --smoke-seconds 15
```

## 1.3.2beta4: New path for 30 series (RTX 30) DLSS frame generation

Although the 30 series unlocking was "applied successfully" in the previous version, the provider's frame generation availability gate still rejected sm_86 (real 3060
log:`FG.Available=false`). This version adds **in-process NVAPI architecture camouflage** and corrects the order to
"Install before NGX initialization", **enabled by default on RTX 30** (other architectures don't follow this path at all):

- provider is told to run on Blackwell (0x1B0) → architecture gate passed;
- The kernel is still provided by the sm_86 rewrite (69 fatbins) → the program actually runs on Ampere;
- When the disguise cannot be installed, it will automatically fall back to the old redirection path and will not become unavailable;
- Debugging available environment variables:`VEYRA_TEST_NVAPI_SPOOF_ARCH=0`(Turn off camouflage and return to the old redirect path),
  `VEYRA_DISABLE_AMPERE_MFG_UNLOCK=1`(Series 30 is unlocked overall). **Do not set 0x190**: Press Ada when measured on this machine
  When reporting, the first generated frame will Evaluate the fault and hang the process.

**Native verification (RTX 5070, simulated 30 series configuration)**: camouflage + sm_86 kernel → `FG capability available=true
multiFrameMax=5`, 376 real frames/374 generated frames, no crashes; neither the 50 series default path nor the 40 series path installs camouflage
(Control run without `nvapi-spoof` Activity). **Not verified on real 30 series hardware** - that's exactly what this package is designed to test:
Bundle `logs/veyra-app.log` inside `[ampere-mfg] ... spoofed=?`, `FG capability ...`, 
`[ngx] fg-backend ...` and `[app] smoke frames=/generated=` Just send back a few lines.

## capture link (the focus of this article)

- **The compression format no longer uses the system decoder**: MJPEG/H.264/HEVC/AV1/VP9 by `ConnectDirect` Delivered directly to our
  Compression sink, decoding is completed by its own backend, and no longer goes through the path of "system decoder → forced RGB32 → SampleGrabber".
- **MJPEG's own software decoding worker**: DirectShow callback only copies the compressed payload (hundreds of KB), and an independent thread decodes it as
  full-range NV12; bounded queue discards the old and keeps the new. 2-minute actual measurement on this machine: 0 dropped frames in both 1080p60 and 4K18.
  `errors=0 queueDrops=0`;Per frame on the picture side CPU P95 1080p 1.987→0.36ms, 4K 6.218→0.92ms.
- **H.264/HEVC/AV1/VP9 uses D3D12VA** (shared Veyra device), the texture is directly imported into the image; the first frame cannot be imported and automatically falls back to software decoding.
  The native capture card does not have these two formats. The synthetic code stream verification: H.264 hardware decoding / software decoding each has 900 frames, HEVC has 252 frames each, and the number of frames is consistent.
- **Level three fallback**: D3D12VA → software decoding → RGB32 compatible path; if any level fails, the flow will continue, and the log will indicate the current backend.
  The compressed format is still ranked after the native format in the format list of the capture panel (the delay gear label remains unchanged).
- **Delayed caliber note**:`[capture-timing]` of `callback→Present` / `readAgeMs` Now contains our own decoding
  (The decoding of the old path occurs in the system decoder, not in the window), so these two numbers are not directly comparable to the old version;
  For end-to-end delay, please use the camera method or compare it with OBS/PotPlayer source.

## color

- capture color A/B tool (`veyra_capture_color_probe.exe <capture path> <directory> [--legacy-rgb]`) fixed
  Cross-border crash of biplane format, now both new/old paths can output comparison images. **Pixel-by-pixel acceptance of still images has not been done yet**,
  If you find color abnormalities during testing, please attach the output of the two commands.
- H.264/HEVC in-band parameter set and `MPEG2VIDEOINFO`(Annex-B/avcC/hvcC/four forms of length prefix)
  All have been analyzed; 10-bit compressed input will currently be reduced to 8-bit (a warning will be written in the log), and HDR compressed capture is not implemented.

## Inherited from 1.3.1beta (unchanged)

- DLSS 6X (50 series)/40 series MFG unlocked/XeSS MFG (2X-4X)/AMD FSR frame generation and super resolution;
- Dolby/DTS bit stream decoding (AC-3/E-AC-3/TrueHD/DTS/DTS-HD) and capture audio manual selection;
- N1/N3/N4 optimization (GPU unpacking, format sorting, buffer negotiation) of native capture format (YUY2/NV12/RGB series).

## Test focus

| scene | suggestion |
| --- | --- |
| MJPEG capture card (1080p60/4K) | Turn off all enhancements and compare delayed motion perception with OBS/PotPlayer; see `[capture-timing]` of `readAgeMs` and `captureDropped` |
| H.264/HEVC capture card | Confirm that the screen can appear; the log should be `compressed ConnectDirect codec=h264/hevc ... hr=0x0` and `backend=d3d12va`;If displayed `backend=software` Or fall back to RGB32, please send the log back |
| color | Running in still picture `--legacy-rgb` A/B (see above) |
| native format card | Confirmed no regression (should be consistent with 1.3.1beta) |

## known boundaries

- H.264/HEVC is not verified on this machine’s real card (this machine’s card only has YUY2/MJPEG); AV1/VP9 capture is not verified.
- End-to-end photon latency not measured; for 4K18 `readAgeMs` There is an unspecified 0.4–3ms difference from the previous build.
- Frame pool fixed at 4 frames (1080p ~12MB / 4K ~50MB system memory).

## Package contents

- `Veyra.exe`, FFmpeg runtime library, VC runtime library,`shaders/`
- `runtime/experimental/`(NVIDIA components),`runtime_local/intel/experimental/` (XeSS), 
  `runtime_local/amd/fidelityfx/`(AMD FidelityFX SDK 2.3.0, MIT, AMD Signature)
- Licenses, third-party notices,`release-runtime-manifest.json`
