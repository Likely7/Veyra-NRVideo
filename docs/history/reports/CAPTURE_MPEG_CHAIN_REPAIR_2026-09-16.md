# MPEG/compression capture link repair report (2026-09-16)

Status: **MJPEG has been delivered and retested on a real machine**; the D3D12VA backend of H.264/HEVC/AV1/VP9 has been implemented and passed synthesis verification
(Native capture card does not have these two formats); end-to-end photon delay, still picture color acceptance, true H.264/HEVC capture card acceptance is not performed.

Related:`docs/CAPTURE_DECODE_LATENCY_PLAN_2026-09-16.md`(Architecture and Acceptance),`docs/WORKLOG.md`(recorded on a commit-by-commit basis).

## 1. Question

Feedback from users and fans: **When using a capture card in MPEG format (MJPEG/H.264), the latency in our software is significantly higher than OBS/PotPlayer**.
Native format (YUY2/NV12/RGB) users do not have this feedback. The ¥30 UVC card of this machine provides two levels: MJPEG 1080p60 and 4K18.
Reproducible: MJPEG has followed a "compatibility path".

## 2. Reason (confirmed by code and logs, not guessed)

old path = `IGraphBuilder::RenderStream` Automatic link building:

```
Device pin → [System MJPEG/H.264 decoder] → [Color Conversion] → SampleGrabber(requires RGB32) → NullRenderer
```

Specific cost:

1. **System Decoder Present**: Decoding occurs on our `SampleCB` Previously, time-consuming was invisible, uncontrollable, and impossible to optimize;
2. **RGB32 expansion per frame**: 1080p 8.3MB, 4K 33MB, color conversion + copy are included in the link;
3. **The callback thread makes a copy of the entire frame**:`copyCaptureSample` memcpy the entire frame in the DirectShow callback;
4. **Upload RGB32 on the picture side**: The upload bandwidth is 2.7 times that of NV12 (1080p 8.3 vs 3.1MB).

Log evidence:`[capture] explicit RGB32 compatibility path subtype=0x47504A4D`. 

## 3. New architecture

```
capture card → UVC driver sample → ConnectDirect (device pin → NativeCaptureSink compression mode)
   ├─ MJPEG → Own software decoding worker (FFmpeg MJPEG + swscale) → full-range NV12 → Figure
   ├─ H.264/HEVC/AV1/VP9 → D3D12VA (shared Veyra device/queue) → Hardware entry for D3D12 texture direct mapping
   └─ Any level fails → RGB32 compatible path (only for fallback/diagnosis, no longer the default)
```

Key contracts:

- The callback thread only copies the compressed payload (1080p MJPEG single frame hundreds of KB), and the bounded queue upper limit is 3. If it is full, the old one will be discarded;
- Independent decoding worker, NV12 frames come from **4 frame pool** (delivered/pending/written/standby), worker only writes "never delivered or has been
  `read()` "Release" frames - frames held by the caller will not be overwritten;
- MJPEG forces software decoding (the driver is inconsistent with 4:2:0/4:2:2, and only one hardware path supports 4:2:0);
- When the first frame hardware cannot be imported (non-NV12/P010), it automatically switches to software decoding; when the decoder cannot be opened, it automatically falls back to the RGB32 compatible path;
- `MPEG2VIDEOINFO` The sequence header supports four forms (Annex-B / avcC / hvcC / 4-byte length prefix),
  Convert Annex-B to FFmpeg uniformly; when there is no extradata, rely on the in-band parameter set.

Submission sequence:`2a4f44f`(Compression sink + codec recognition) → `f0636f9`(MJPEG direct connection + self-decoding) →
`b10e5c2`(decoding worker) → `705e907`(D3D12VA/ software decoding backend + extradata + low latency flag + test) →
`35e5593`(Frame pool contract + probe out of bounds fix).

## 4. Measured on a real machine (MJPEG, native ¥30 UVC card, no enhancement)

**Caliber Warning**: System decoding of the old path occurs before the callback,`callback→Present`/`readAgeMs` Both windows** contain no decoding**;
The new path window starts with the compressed sample arrival callback and includes the decoding itself. Therefore the two old and new figures are **not directly comparable**,
We can only look at "same caliber items" and stability.

| Indicators (2 minutes real machine) | RGB32 compatible path (baseline) | new link | Comparability |
| --- | --- | --- | --- |
| 1080p60 frames / dropped frames | 7163 / 0 | 7175–7184 / 0 | Comparable (flat) |
| 1080p60 image side processCpuP95 | 1.987 ms | 0.364–0.375 ms | **Comparable, −81%** |
| 1080p60 readAgeMs | 0.5–1.5 ms | 5.0–6.8 ms (mean 6.0) | Incomparable (newly including decoding) |
| 1080p60 callback→Present P95 | 3.909 ms | 7.7–8.9 ms | Incomparable (newly including decoding) |
| 4K18 frames / dropped frames | 2147 / 0 | 2150 / 0 | Comparable (flat) |
| 4K18 image side processCpuP95 | 6.218 ms | 0.912–0.936 ms | **Comparable, −85%** |
| 4K18 readAgeMs | ≈2.9 ms | 19.8–22.9 ms | Incomparable (newly including decoding) |
| 4K18 callback→Present P95 | 10.496 ms | 23.6–25.7 ms | Incomparable (newly including decoding) |

Decoder internal count:`decoded≥6600 errors=0 queueDrops=0` (1080p60), `decoded≥1800 errors=0 queueDrops=0` (4K18). 

Remaining comparable objective items:

- Callback copy size: 1080p 8.3MB → hundreds of KB; 4K 33MB → hundreds of KB;
- Image upload size: 1080p 8.3MB → 3.1MB; 4K 33MB → 12.4MB;
- Candidate attribution for the decrease in processCpu (no single-factor experiment): Reduced number of uploaded bytes + less system color conversion layer.

**Notes on 4K18 readAgeMs (truthful)**: worker version (no frame pool constraint) single sampling 19.8 ms; 4 frame pool version 5 sampling
20.2 / 22.9 / 22.5 (spare=1) and 23.6 / 25.2 (spare=3). The number of spares has no monotonic effect and cannot be determined to be a frame pool cost.
The operation still fluctuates; the 4-frame pool is exchanged for a hard guarantee that "frames held by the caller will never be overwritten by workers" and are retained according to safety priority.

**Not implemented**: End-to-end photon delay (camera method), homologous comparison with OBS/PotPlayer.

## 5. Color verification (the tool is ready, strictly determine the still picture)

`veyra_capture_color_probe.exe <capture path> <output directory> [--legacy-rgb]` Now both paths can be run:

- New path:`CAPTURE_COLOR success=1 presentMaxError8=0 format=23` (NV12); 
- Old path:`format=121` (BGR0). 

**Real bugs fixed in this round**: in probe `AV_CEIL_RSHIFT(info.height, …)` of `info.height` yes `uint32_t`, 
Unsigned negation → shift gives **2147484188 rows**, crashing out of bounds on any biplane format (NV12). The old RGB32 path is single plane,
So it has never been exposed. After repair, both paths can be output. `source.raw` / `gpu.png` / `present.png` / `result.json`. 

A/B results (1080p60, same as pipeline output `gpu.png` Channel-by-channel comparison):

| contrast | max | mean | >2 code proportion |
| --- | --- | --- | --- |
| new path vs new path (two captures) | 201 | 4.63 | 36.8% |
| old path vs old path (two captures) | 202 | 4.96 | 38.3% |
| New path vs old path | 203–213 | 5.42–5.43 | 40.9–42.2% |

**Interpretation**: The current capture signal is a dynamic picture, and the content itself is changing between the two captures (the same path repetition difference is ≥ the cross-path difference).
No systematic color shift was found, but strict acceptance of ≤2 code per pixel cannot be enforced on dynamic content.

User acceptance step (about 1 minute): Switch the capture source to a completely still picture (paused video/solid color/still menu), and execute in sequence:

```
veyra_capture_color_probe.exe "capture:0:<MJPEG format number>:-1:0" out/color-ab/comp
veyra_capture_color_probe.exe "capture:0:<same format number>:-1:0" out/color-ab/legacy --legacy-rgb
```

Then compare the two directories `gpu.png`(The same path is repeated twice as the noise baseline, and the cross-path difference should be of the same magnitude).

## 6. H.264/HEVC synthetic verification (real card verification is not available)

The native card does not have H.264/HEVC format, use new test `veyra_capture_compressed_tests.exe [file]` Driver **same** capture
Decoder, the input is Annex-B data of local H.264/HEVC files (`h264_mp4toannexb` / `hevc_mp4toannexb`), 
Feed packet by packet like a live stream:

| Input | hardware decoding (D3D12VA) | software decoding | The number of frames is consistent | D3D12 frames can be imported |
| --- | --- | --- | --- | --- |
| H.264 1080p (`loop/local/fixed_clips/test_h264_1080p.mp4`) | 900 frames / 0 failed | 900 frames / 0 failed | ✅ | ✅ |
| HEVC (`out/format-matrix/a3-hevc-aac.mp4`) | 252 frames / 0 failed | 252 frames / 0 failed | ✅ | ✅ |

The test has been added `scripts/gates/delivery.ps1`(Explicit SKIP when there is no local material, and it will pass without forging).

**Unverified**: H.264/HEVC (including in-band parameter set form), 10bit/HDR compression capture, AV1, VP9 of real capture card.
10bit compressed input will be downgraded to 8bit NV12 and a warning log written - the P010/HDR capture contract is not implemented this round.

## 7. Make it clear not to do it (with reasons)

| item | in conclusion | reason |
| --- | --- | --- |
| MJPEG parallel software decoding pool | Don't do it | A single worker has dropped 0 frames: 1080p60 0.37ms, 4K18 0.93ms, decoding capability far exceeds frame rate requirements; parallelism only improves throughput, does not reduce single frame delay, and also introduces out-of-order and CPU contention |
| `CODECAPI_AVLowLatencyMode` | void | It sets the system decoder (AVI Decompressor, etc.); the new link does not use the system decoder at all |
| 10bit/HDR compression capture | Don’t do it (record it truthfully) | Requires P010 capture contract + HDR color pipeline; this machine does not have a 10bit compression source to verify, and it cannot be used to obtain evidence. |

## 8. Known risks and boundaries

- `callback→Present` / `readAgeMs` The old and new windows have different calibers. Any reference must include a caliber description, otherwise it will be misleading;
- The D3D12VA path of H.264/HEVC has no evidence of real cards, only synthetic data; driver differences (sequence header form of UVC) may
  Causes rollback - the rollback chain (D3D12VA → software decoding → RGB32) has been implemented and logged;
- There is an unquantifiable difference of 0.4–3ms between 4K18 readAge and worker version (the number of samples is not equal);
- Frame pool fixed at 4 frames: 1080p 12.4MB, 4K 49.7MB system memory.

## 9. Reproduce the command

```
Build: out\build\veyra-build-x64-release.cmd
Tests: veyra_capture_color_tests.exe / veyra_repair_contract_tests.exe /
      veyra_capture_compressed_tests.exe [H.264/HEVC file]
Gate control: scripts\gates\delivery.ps1 -Root. -BuildDirectory out/build/audio-continuity-repair-20260915
MJPEG real machine 2 minutes: veyra.exe "capture:0:24:-1:0" --smoke-seconds 120 --no-nr --no-sr --no-fg (1080p60)
                   veyra.exe "capture:0:46:-1:0" --smoke-seconds 120 --no-nr --no-sr --no-fg   (4K18)
Color A/B: veyra_capture_color_probe.exe "capture:0:24:-1:0" out/color-ab/comp
          veyra_capture_color_probe.exe "capture:0:24:-1:0" out/color-ab/legacy --legacy-rgb
```
