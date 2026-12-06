# 2026-09-16 Fixed two cases of export failure + XeSS/FSR frame generation export (isolated branch)

branch `codex/framegen-fsr-dolby-20260916`;2026-09-16 has been merged into main (merge `24e7de7`); not pushed or published.
The original text of the user instruction: "Fix it, and check if it cannot be exported using XeSS frame generation, and fix it together."

## 1. Case 1: All export processes die while NVENC session is open (User A)

evidence(`C:\Users\123\Desktop\Export failed\export-worker-*.log`, 5 workers are consistent):

```
[nvenc] CreateInstance status=0 detail=
[nvenc] OpenD3D12Session status=15 detail=
```

`status=15` = `NV_ENC_ERR_INVALID_VERSION`. Device creation, NVOF, NGX, DLSS-G in the same log
All capability queries are normal, except that the NVENC session is rejected based on the version number. The machine is RTX 5060, driven by
32.0.15.8157; The phenomenon disappeared after the user reinstalled the driver and pointed to System32. `nvEncodeAPI64.dll`
The identity/version is inconsistent with the driver.

amending the law (`src/sink/NvencD3D12Encoder.cpp`): First time using compile time `NVENCAPI_VERSION`
When it cannot be opened, press 13.0 → 12.0 → 11.0 to downgrade and try again (skipping the main version that just failed). After success, it will be recorded in the log.
Indicate the actual accepted version. H.264/HEVC + D3D12 + Low Latency are all available starting from 11.0, so downgrade does not change
product capabilities.

This machine (RTX 5070 / driver 32.0.16.1656) cannot reproduce the "old DLL", so a hook is added for testing only.
`VEYRA_TEST_NVENC_FIRST_OPEN_FAILS=1` To force skip opening the first time, verify the ladder itself:

```
[nvenc] test-only: skipping the first OpenD3D12Session so the apiVersion ladder runs
[nvenc] OpenD3D12Session retry apiVersion=13.0 status=0
[nvenc] OpenD3D12Session accepted apiVersion=13.0 (compiled 13.0 was refused)
[export-verify] decoded=300 expected=300 eof=true cancelled=false passed=true
```

Conclusion boundary: Ladder has been implemented and verified to be runnable/recoverable, but the "failure on the user's machine" cannot be reproduced on this machine,
The user is required to retest with the new package in the actual environment.

## 2. Case 2: 99% overall failure (user B, two 12MB worker logs have the same point)

evidence(`C:\Users\123\Desktop\BUG Export failed 99 stuck\export-worker-11628.log`): 

```
[media] demuxer: opened ... durationUs=854150000 timeBase=1/1000
[source-file] opened 1920x1080 dur=854.15s avgFps=60.000 container=matroska,webm codec=hevc
[export-timeline] CFR declared=60/1 candidate=60/1 timestampQuantum=0.001 sampled=120
[export-timeline] CFR rejected source=51247 pts=854.133 expected=854.1166666666667
```

854.15s × 60fps ⇒ ~51249 frames, error index 51247 is one of the last frames of the stream; deviation
16.33ms ≈ exactly one frame interval ⇒ **The last frame timestamp is one frame later** (container/encoder last frame rounded or last
GOP truncation).`CfrTimeline` The phase window is tightened frame by frame, and the last frame is judged to be "uneven" for 25 minutes.
The export fails overall on the last 1 frame.

Amendment:

- `include/veyra/engine/CfrTimeline.h` New `tailAccepts(index,pts,estimatedFrames)`: 
  Only if the frame belongs to the **last 3 frames** estimated by "Container Duration × Frame Rate" and the deviation is ≤ 1.5 frame intervals + 1
  It is released when the quantization step size is used; it is not released when the total number of frames cannot be estimated (duration is missing).
- `src/engine/VideoExportJob.cpp`: Leave first when refused `tailAccepts`, the hit is calculated `tailSnapped`
  And warn; the miss still fails hard, but the text is changed to readable "Source file Nth frame timestamp offset X milliseconds... Stopped
  Write and retain partial". The completion message states "Tail N frames have been aligned at a constant frame rate" when tail alignment occurs.

Why this is safe: The encoder writes the packet using the **output frame number** (`writer` of `pts=outputIndex`
Then press the output time base resampling), the output is originally a strict CFR grid; tail alignment only changes the display duration of the last frame,
Does not move any written frames and does not affect track interleaving (tracks advance by the output grid). Intermediate transitions still take the hard failure path,
The last frame channel cannot be used to fool around.

## 3. XeSS / AMD FSR frame generation export (new user question)

Conclusion: **It’s not that there is no wiring, it’s that the texture cannot be obtained. **

- XeSS-FG 3.0.2 header files only `xefg_swapchain.h` / `xefg_swapchain_d3d12.h` / `xefg_swapchain_debug.h`; 
  `libxess_fg.dll` There are only `xefgSwapChain*` (`...CreateContext/InitFromSwapChain/TagFrameResource/
  SetPresentId/...`), there is no entry for "non-swap chain, output to application texture".
- On the FSR side, the exchange chain context of FFX is held by the provider itself (`FsrFgPresenter` only got
  `IDXGISwapChain4*`). Generate frames directly into the display link.
- Therefore, it is impossible for the export pipeline (NVENC to take texture encoding) to get the generated frames of these two paths. The old implementation simply rejected the entire
  When exporting a task, the user cannot get any files.

new behavior (`VideoExportJob.cpp`): 

1. When requesting XeSS/FSR frame generation, the export uses the DLSS frame generation in the image instead (the export originally requires NVIDIA NVENC),
   Before starting, write the replacement relationship into the progress prompt and log (`present-sink frame generation cannot feed the
   encoder requested=... ; substituting the in-graph DLSS path`). 
2. When DLSS initialization is rejected due to magnification, it is downgraded to 2X, and a prompt "This export is downgraded to 2X" is prompted.
3. When DLSS is not available as a whole (for example, a graphics card without DLSS-G), only the original frame will be output and the prompt "frame generation is off" will be displayed.
   The task still produces complete files.
4. All three results will appear in `export-timeline` / `export-counts` / In the completion message, there is no silence.

## 4. Native verification (RTX 5070, all frame-by-frame decoding verification)

Test material (recurrence case 2):`out/tail-jump.mkv` -- 300 frames 1080p30, MKV 1ms quantization,
Last frame PTS = 10.000s (grid should be 9.967s) by ffmpeg `setpts` structure.

| Order | result |
| --- | --- |
| `veyra.exe out/tail-jump.mkv --export-out out/tail-jump-export.mp4 --no-nr --no-sr --no-fg` | exit 0; 300 frames @30fps;`tailSnapped=1`; `export-verify decoded=300 passed=true` |
| `... --fg-xess --fg-multiplier 4` | exit 0; 1200 frames @120fps;`backend=DLSS`, write the replacement prompt into note; pass frame-by-frame verification |
| `... --fg-fsr --fg-multiplier 2` | exit 0; 600 frames @60fps;`note=AMD FSR frame generation is generated directly from the display swap chain...` |
| `VEYRA_TEST_FG_MULTIFRAME_MAX=1 ... --fg-dlss --fg-multiplier 4` | exit 0; 4X→2X downgrade; 600 frames @60fps |
| `VEYRA_TEST_FG_MULTIFRAME_MAX=0 ... --fg-dlss --fg-multiplier 4` | exit 0; frame generation is closed as a whole; 300 frames @30fps |
| `VEYRA_TEST_NVENC_FIRST_OPEN_FAILS=1 ...` | Staircase recovery; 300 frames; exit 0 |

Automatic check:`veyra_repair_contract_tests.exe` 169 items 0 failed (4 new last frame rules added, including
"Intermediate jumps must not go through the last frame channel");`scripts/gates/delivery.ps1` PASS, 
`logs/delivery/95a4effb615949cbaedd502d87272cb1/result.json` (46.9s). 

## 5. CLI bug fixed by the way

`apps/veyra/ui/AppShell.cpp`: `--fg-xess` / `--fg-fsr` / `--fg-dlss` In the first pass of parameter analysis
is not recognized and will fall into the position parameter `autoInput`,then `clip.mp4 --fg-xess …` will open a file called
`--fg-xess` file (`demuxer: avformat_open_input failed code=-2`). Change to positional parameters
All known valued switches are skipped when re-deriving, and GPU backend parameters are now position independent. This path only serves testing/diagnostics
Entry and UI are not affected.

## 6. Undone and Boundary (truthfully)

- **FFX non-exchange chain FG**:`ffxCreateContextDescFrameGeneration` +
  `ffxDispatchDescFrameGeneration{outputs[4]}` does exist (FidelityFX SDK 2.3.0),
  In theory, "real FSR frame generation export" can be achieved. This round has not been realized and will be included in the follow-up tasks.
- **XeSS frame generation export**: The SDK has no non-swap chain entry, it can only be replaced or closed, and the real XeSS frame can never be obtained.
- **Case 1 field recurrence**: The local driver is normal and cannot reproduce the old one `nvEncodeAPI64.dll`, the original user is required to retest.
- **Untested**: FSR frame generation export on AMD graphics cards (the export path still only supports NVENC); 40/30 series are exported by real machines.

## 7. Test package (main merged, not pushed, not released)

`C:\veyra-test-packages\final-exportfix-r5\Veyra-1.3.1beta-win64-portable.zip`, 
469,779,240 bytes, SHA256
`A7B10DD98C47A052F5479ED5B652BBA67E1B0D8F7D3C645D5388B611AB9930EC`; 
In the bag `Veyra.exe` SHA256 `81782558FE0486632A6A544F7E19B0D91D76D2B2C716681094AAEC5AE5E70D26`
(Consistent with the build tree). Run directly with the EXE in the package `--fg-xess --fg-multiplier 2` Export 300 frames of footage:
600 frames @60fps, frame-by-frame verification passed, exit 0.
