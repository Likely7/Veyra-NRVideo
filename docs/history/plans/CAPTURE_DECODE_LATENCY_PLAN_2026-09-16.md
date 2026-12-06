# capture decoding and delay: final architecture implementation (2026-09-16)

Status: **Under construction** (2026-09-16 night: N4/N3/N1 have been completed and obtained their respective certificates, N2 has been rolled back after the attempt - measured negative income, see WORKLOG;
The compression and decoding link is to be started; see the progress for each item
WORKLOG corresponding entries and annotations in this article). Contains two parts: ①Compression format
(MJPEG/H.264/HEVC) decoding architecture; ② N1–N4 optimization of native formats (YUY2/NV12/RGB...). The goal is to achieve a structure
"Low latency + top-level effects + N/A/I full coverage of three companies", no staging or multiple sets of transition forms in parallel.

> **The only authoritative version (2026-09-16 late unification)**: Isolated branch old version `1028ddb` Rebuilt version with main `8a681d0`
> The contents of have been merged into this version (actual measurement basis/module list/construction sequence/acceptance form of the branch + §8–§10 native link of main).
> From now on, only this document will be maintained; it has been merged into main with the branch on 2026-09-16 (merge `24e7de7`), the old version of main is replaced by this version.
>
> **Adjacent restoration (not part of the construction of this plan, but interacts with this plan)**:
> - RGB24 capture direction fix (branch `015f8a4`, main `87ad4cd`): Directly connect to RGB DIB and negotiate top-down first.
>   In addition, a manual "flip screen up and down" switch is added. N1 wants to rewrite the same `copyCaptureSample`, the direction contract is a hard constraint (see §8 N1).
>   This machine does not have an RGB24 device, and actual machine confirmation can only be done by the affected users (see `[capture] DIB top-down request` log).
> - PS5 streaming first frame aborted fix (branch `015f8a4`): `2ffb5c7` The dangling else regression has nothing to do with delayed links.

## 1. Actual measurement basis (native RTX 5070 + AMD core display + USB3 capture card)

| fact | number | source |
| --- | --- | --- |
| Our software segment (1080p60 native, no enhancement) | **2.640 ms** (=0.16 frames) | Real card `[capture-timing]` |
| Our software segment (1080p60 MJPEG, no enhancement) | 4.121 ms (CPU 2.16ms/frame) | Real card |
| 4K (card capped at 18fps) MJPEG per frame CPU | 7.04 ms | Real card |
| 4K MJPEG software decoding (multi-threading invalid, entropy decoding serial) | 7.2 ms/frame (single thread 8.0) | ffmpeg benchmark |
| 4K MJPEG with NVDEC (frame-preserving GPU) | **2.97 ms/frame** | `-hwaccel cuda -hwaccel_output_format cuda` |
| 4K MJPEG with D3D11VA | 7.34 ms/frame (= software decoding fallback) | Tongzuo |
| Enhancement cost (60fps real card) | NR+SR +10.5ms; restart frame generation +4.4ms | Real card |
| Card side A/V relative offset | Video is ≈46ms later than audio (YUY2 is the same as MJPEG) | `[live-audio-sync] skewMs` |
| D3D12 decoding capability probe | N card: H264/HEVC/HEVC10/AV1/VP9 + **MJPEG_420**; A card core display: only H264/HEVC/AV1/VP9, **MJPEG is not supported at all** | `veyra_decode_profile_probe.exe` |
| OBS same card configuration | `format: YUY2`, `buffering: disabled`, `hardware decode` switch | OBS log |
| 4K capture callback: YUY2 row copy (16.6MB) | 0.89 ms/frame | Microbenchmark (native) |
| 4K capture callback: BGR24→BGR0 pixel by pixel | **3.88 ms/frame** | microbenchmark |
| 4K capture callback: UYVY→YUY2 pixel by pixel | **2.22 ms/frame** | microbenchmark |
| 4K capture callback: RGB565→BGR0 pixel by pixel | **8.41 ms/frame** | microbenchmark |
| 4K comparison: single 16.6MB memcpy | 0.70 ms | microbenchmark |

The complete investigation process, A/B method and all raw numbers can be found in [ capture Delay Investigation Report](../reports/CAPTURE_LATENCY_INVESTIGATION_2026-09-16.md). 

Conclusion: **H.264/HEVC/AV1 can rely on system hardware decoding and all three companies take advantage of it; MJPEG cannot support hardware decoding and we must solve it ourselves. **

## 2. Final architecture (compressed format)

```
capture card → UVC driver sample
  ├─ Native format YUY2/NV12/P010/RGB24/RGB32 → Existing native path (§8 N1–N4 processing)
  ├─ H.264 / HEVC / AV1 (including 10bit) → FFmpeg D3D12VA decoding (reuse our existing D3D12 device/queue)
  │ → Unlock the AV_PIX_FMT_D3D12 texture → Hardware entry of the image (already exists and is used for file playback)
  └─ MJPEG → Self-developed "frame-level parallel software decoding" (Each frame of MJPEG is independent, and multiple frames can be parallelized)
           → NV12 Frame → Figure Existing Software Entry
                                   ↓
        Unification: explicit color contracts (BT.601/709/2020, full/limited, PQ/HLG)
              → GPU chroma/conversion → NR/ super resolution / frame generation → rendering (vsync=0 + tearing)
```

**Complete removal**: System Decoder → Force RGB32 → SampleGrabber → NullRenderer This compatibility path (completed on 2026-09-16:
The compression family uses its own decoding by default; the RGB32 path is reserved for fallback/diagnosis and is automatically enabled when any level fails).

### Why is this possible (not a pie)

1. **The picture already has hardware texture entry**:`EnhanceGraph` support `AV_PIX_FMT_D3D12` enter(`hardwareInputFrames_`), D3D12VA for file playback takes this path - the capture compressed stream reuses the same entrance, **no need for a new zero-copy pipeline**.
2. **FFmpeg is wrapped with our D3D12 device**:`FFmpegVideoDecoder::openD3D12VA()` use `AVD3D12VADeviceContext` Package our device/queue; the capture side reuses the same set.
3. **The required decoding package is already included in the build**:`CONFIG_H264/HEVC/AV1/VP9_D3D12VA_HWACCEL=YES`; **No** MJPEG encapsulation → corresponds to "two implementations".
4. **Capability Probe is ready** to confirm support surface on any machine (Intel ready).

## 3. Module-level change list

| module | What to change | Key points |
| --- | --- | --- |
| `src/source/CaptureCardSource.cpp/.h` | ①Format classification: native/compressed two families; ②The compressed format is changed to `ConnectDirect(device pin → our sink)`,no longer `RenderStream`+RGB32; ③ Adjust the **video** output pin `IAMBufferNegotiation::SuggestAllocatorProperties`(Now only audio is done); ④ Parse the sequence header in the H.264/HEVC media type as `extradata` | Compression type is no longer required `captureMediaLayout`;Record actual `cBuffers/cbBuffer` |
| `src/source/NativeCaptureSink.cpp/.h` | Accept compressed media types (do not parse pixel layout), and hand the sample payload + timestamp to the upper queue | Maintain "borrow sample + return immediately", the compressed sample must be **copied** (the size is only tens to hundreds of KB, much smaller than one frame of uncompressed data) |
| New `src/source/CaptureDecodeQueue.cpp/.h` | Bounded queue + worker thread pool: compress samples → decode → output frames | MJPEG pooled parallel (2–4 way); H.264/HEVC/AV1 goes FFmpeg D3D12VA (single or 2 way); **drop old frames** when downstream is slow (consistent with existing mailbox semantics) |
| New `src/source/CaptureDecoder.cpp/.h` | Backend selection + fallback:`D3D12VA (format support) → parallel software decoding → single-threaded software decoding`;MJPEG directly uses parallel software decoding | For ability determination `ID3D12VideoDevice::CheckFeatureSupport`(Reuse probe logic, take commission `decodeProfilesAvailable()`) |
| `src/media/FFmpegVideoDecoder.*` | Extract the reusable "D3D12VA session" (device/queue/pool parameters) for capture decoding reuse | Does not change file playback behavior;`extra_hw_frames` Give 2–3 by worst delay |
| `src/engine/EngineController.cpp` | The capture branch is connected to a new entrance; the frames in the compression path are directly D3D12 textures, and the native path remains unchanged; new diagnostic fields (decodeBackend, decoding time per frame, queue depth) | existing `[capture-timing]` Increase `decodeMs`, `queueDepth`, `backend=` |
| `apps/veyra/ui/CapturePanel.cpp` | The format list is sorted by "Latency Cost" and marked: native (lowest)/card encoding (+1~3 frames)/system decoding required (higher); "CPU decoding required" prompt is displayed | 4K60 and give a suggestion when selecting the compression format |
| `apps/veyra/SettingsWindow.cpp` | Added "Device Buffering: Auto/Minimum/Driver Default" gear | Default=Auto (cBuffers selected by resolution) |
| `tests/integration/CaptureSourceTests.cpp` | New: compression format direct connection successful, backend selection and fallback, buffer negotiation value, parallel software decoding throughput | You can skip the real machine (if there is no card, follow the existing agreement) |

## 4. Construction sequence (single sequence, not phased plan)

1. **Abilities and Contracts**: Draw `decodeProfilesAvailable()`(Probe Logic) + Define the "Decode Output Frame" contract (D3D12 texture or NV12 CPU frame).
2. **Compressed sample direct connection**: compression format changed `ConnectDirect`, `NativeCaptureSink` Accepts compression type and copies payload; logs subtype and number of bytes.
3. **H.264/HEVC/AV1 backend**: Reuse FFmpeg D3D12VA, and the extracted texture map has the existing hardware entrance; first ensure that "the picture can be produced and the color is correct".
4. **MJPEG parallel software decoding**: thread pool + bounded queue + discard old frames; output NV12 through existing software entry.
5. **Buffer Negotiation + UI**: Video pin negotiation, buffering gear, format sorting annotation.
6. **Native format copy and merge**: The sink writes directly into the image transfer buffer (save a full frame copy).
7. **Cleaning and Acceptance**: No longer taking the RGB32 compatible path by default; run complete access control + real machine comparison.

> Progress (end of work late at night on 2026-09-16): ① **Completed** (Decoding backend selection/fallback and output frame contract are `CaptureCompressedDecoder`, 
> (Including hardware frames that can be imported for verification); ②**Completed** (all compression families are directly connected to the compression sink, the payload is copied into the bounded queue, and MJPEG is verified on a real machine);
> ③**Completed** (H.264/HEVC/AV1/VP9 uses D3D12VA, the first frame cannot be imported and automatically falls back to software decoding; for synthesis verification, see report §6, the real card has not been verified);
> ④**Don’t do it** (Parallel software decoding pool: a single worker has dropped 0 frames and the throughput far exceeds the demand. Parallel only improves the throughput but does not reduce the single frame delay. For the reason, see report §7);
> ⑤ (=N4) **Completed**; ⑥ (=N2) **Rewind after trying (actual measured negative income, see WORKLOG)**; ⑦**Partially completed** (RGB32 is no longer used by default,
> Reserved for fallback/diagnostics; delivery access has been included in decode testing). Full report:`docs/CAPTURE_MPEG_CHAIN_REPAIR_2026-09-16.md`. 

## 5. Acceptance indicators (quantifiable, if not achieved, it is not completed)

**Testable on this machine (RTX 5070 + this USB3 card)**

| index | Target |
| --- | --- |
| 1080p60 native, no enhancement | callback→Present ≤ **3 ms** (current status 2.64, no rollback allowed) |
| 1080p60 MJPEG | callback→Present ≤ **3.5 ms** (current situation 4.12) |
| 4K (highest possible frame rate) MJPEG | CPU ≤ **3 ms** per frame (current 7.0+) |
| 4K MJPEG 4K60 extrapolation | CPU ≤ 3 ms per frame and `readAgeMs` ≤ 1 frame,`callbackFps` ≥ Nominal 98% (**No backlog**) |
| H.264/HEVC | Decoding on GPU: CPU ≤1 ms per frame, pixel-by-pixel difference between color and software decoding ≤2 code |
| color consistency | Same picture: Compression path output and "software decoding reference" pixel-by-pixel difference ≤ threshold (RGB32 path for comparison) |
| rollback | If any level fails, it will be automatically downgraded and flow will continue; the log will indicate the backend. |
| access control | Repaired 181 contract items, delivery short test, preset/UI contract all passed; capture/export existing behavior will not return |

**Must be a real machine (this machine cannot be replaced)**: See §10.

## 6. Risks and Countermeasures

| risk | Countermeasures |
| --- | --- |
| AMD requires **reference-only allocations** (probe flags given) | The decoding frame pool is created according to this constraint; if the initialization fails, a clear log is recorded and the parallel software decoding is rolled back. |
| The card's MJPEG may be **4:2:2** (N cards only have hardware decoding 4:2:0) | Don’t bet on hardware decoding: MJPEG will always use parallel software decoding; if it is confirmed to be 4:2:0, then enable D3D12 MJPEG acceleration |
| UVC's H.264 media type sequence header has different positions/forms | Support both `MPEG2VIDEOINFO`(SPS/PPS) and sampled in-band SPS/PPS; parsing failure → fallback to software decoding and recorded |
| Parallel software decoding and NR/SR grab CPU | The default number of threads = min(4, number of cores-2), the occupation can be seen in the diagnosis; GPU side business is not affected |
| Driver/code stream compatibility causes decoding failure | Three-level fallback (D3D12VA → parallel software decoding → single-threaded software decoding), any level failure will continue to flow |
| Buffering to minimum causes dropped frames | Gear system (automatic/minimum/drive default), default automatic; dropped frames are counted `captureDropped` and displayed in the UI |
| color return | Introducing "software decoding reference frame" as a control test; the color contract continues to use the existing explicit parsing, and no new implicit conversions are added |

## 7. Make it clear what not to do (boundary)

- Export link unchanged (NVENC/MF, code rate, CFR logic).
- Unmoved NR/SR/ frame generation algorithm and its scheduling.
- The file playback path is not changed (D3D12VA file decoding is only "extracted and reused" without changing its behavior).
- No new third-party binary dependencies are introduced (reuse the approved FFmpeg build capabilities; if NVDEC direct connection is required in the future, it will be approved separately).
- Not claiming "overall latency X ms": Inside the card, DWM, The three segments of the display are not within our control. We can only draw conclusions based on end-to-end measurements on real machines.

## 8. Native link (uncompressed format) optimization: N1–N4 all implemented

The native format does not go through the decoder, but currently does two heavy tasks in the capture callback thread, and there are 5 packaging formats that are pixel-by-pixel CPU
Transform** (see §1 Microbenchmarks for baselines).

> **Progress (late 2026-09-16)**: N4 ✅ (Video pin buffer negotiation + three-level settings + requested/actual logs; native UVC card driver ignores suggestions, labels truthfully) / N3 ✅ (sort + delay gear + one-time prompt) / N1 ✅ (GPU unpacking; 4K callback cost RGB24 1.12ms, RGB565 0.83ms, UYVY 0.64ms, all meet the standards;`--capture-cpu-unpack` Can be rolled back) / N2 ✖ Roll back after trying (write directly to the image upload buffer, the function is available but the net loss of 1080p/4K is ~0.85ms, the reason is shown in WORKLOG; the code has been removed as a whole). See the sections of WORKLOG 2026-09-16 for evidence.

### N1: Pixel-by-pixel conversion moved from CPU to GPU

- **change**:`copyCaptureSample` For UYVY/YVYU/BGR24/RGB555/RGB565, only do "row-by-row raw byte copy";
  `EnhanceGraph` The portal accepts these packed layouts; the shader uses a uniform variant with a packing constant,
  keep existing `Yuy2ToLinear`/`RgbToLinear` Behavior.
- **Direction Contract (Hard)**: Changed this time `copyCaptureSample` Also responsible for the RGB24 direction fix on 2026-09-16:
  RGB DIB according to the negotiated `biHeight` The symbol determines the flip, and the manual "flip of the screen up and down" takes effect according to the sample (YUV flips together with the chromaticity row).
  N1 is only allowed to remove the pixel-by-pixel conversion, and is not allowed to change the direction determination and transmission; after completion
  `veyra_capture_color_tests.exe` The direction assertion (bottom-up reads the last line / top-down passes / manually flips the pair
  Both inputs are inverted / NV12 chroma row following) must continue to pass through,`--capture-flip` Smoke testing must continue with exit 0.
- **acceptance**:
  - 4K RGB565 capture callback per frame **≤1.2 ms** (currently 8.41); 4K BGR24 **≤1.5 ms** (currently 3.88);
    4K UYVY **≤1.2 ms** (currently 2.22); 4K YUY2 does not fall back ≤1.0 ms;
  - Color: Each format is compared with the old CPU path pixel by pixel, the average error is ≤1, the maximum is ≤2 code (synthetic color card + real signal once each);
  - 720p/1080p/4K 60 seconds each:`captureDropped=0`, no flower screen;
  - Provides a diagnostic switch for "switch back to CPU conversion".

### N2: Two copies are merged into one

- **change**:`EnhanceGraph` exposed `acquireIngressBuffer(parity)` / `commitIngressFrame(parity,pitch,format,pts)`; 
  `NativeCaptureSink` Write directly into the image's upload buffer; retain the old mailbox path when there is no image context.
- **acceptance**:
  - 4K YUY2 full link per frame CPU **≤1.0 ms** (now 1.186); 4K RGB32 **≤2.0 ms** (now about 2.4);
  - Wait for the parity's fence before writing; debug assertion + log proof never write to buffer "being read by GPU";
  - 5 minutes of continuous 4K60 + 3 resolution switches + 2 pause/resume: no tearing/distortion,`captureDropped` no higher than the old path;
  - If it fails, it will automatically fall back to the old path and log it.

### N3: Format sorting and delayed annotation

- **Change**: Recommended order `NV12/P010 < YUY2 < RGB24 < RGB32 < UYVY/YVYU/BGR24/RGB555/RGB565`, 
  The compression format is always ranked after the native one; each item is marked with "Latency gear: low/medium/high" and "Whether CPU unpacking is required"; a one-time prompt will be given if the high-cost mode is selected.
- **acceptance**:
  - Automated assertion: When the same device provides both YUY2 and RGB565, the recommendation list ranks YUY2 first;
  - **Formats that the user has remembered take precedence over recommendations** (does not override user selection);
  - Prompt appears when selecting 4K60+ compression format (can be turned off).

### N4: Video pin buffer negotiation + interface gear

- **Change**: Two direct paths are added in `ConnectDirect` Before adjusting the video output pin
  `IAMBufferNegotiation::SuggestAllocatorProperties`(advisory); log record requested/actual
  `cBuffers/cbBuffer`;Setting item "Device Buffering: Auto/Minimum/Driver Default" (default is automatic).
- **acceptance**:
  - The log appears actual `cBuffers/cbBuffer`(Not at all now);
  - On cards that support negotiation `cBuffers` Downgrade from driver default (common 3) to **≤2** and give `readAgeMs` change;
  - 1080p60 YUY2 `readAgeMs` Target **≤0.6 ms** (currently about 1.0);
  - If the driver ignores it, it will write "Negotiation is not effective" and ** shall not be included in the income **;
  - `captureDropped` Automatically returns to "Auto" when the old path exceeds 1.5 times.

### 8.1 Native link construction sequence

N4 → N3 → N1 → N2 (N4/N3 are cheap and immediately testable; N1 requires changing the shader and entry format; N2 is the highest risk and is put last).

### 8.2 General acceptance of native links (hard)

1. **Latency must be lower than now**: The same machine, the same card, the same signal, run 3 times for 60 seconds each before/after the change.
   At least two of the following indicators** improved ≥5% and none regressed >3%**:`callback→Present P95`, each frame capture callback CPU,
   `readAgeMs`, `captureDropped`. If all four items of a card have not changed (for example, pure YUY2 and the driver does not respond to negotiation),
   **Truthfully report "the card has no income"** and do not write unvalidated items into the income.
2. **Pixel-by-pixel format must improve significantly**: RGB565/UYVY/BGR24 capture callback cost per frame relative to §1 baseline
   **At least 50% reduction** (see N1 for target).
3. **Color and direction zero regression**: N1 The pixel-by-pixel difference between each format and the old path is ≤2 code; P010 (HDR) path is not affected;
   The RGB DIB direction contract (see N1) asserts all.
4. **Stability**: 4K60 for 30 consecutive minutes (including 3 resolution switches, 2 pauses/resumes), no screen blur, no dropped frames spikes,
   RSS growth ≤50 MB, no handle leaks.
5. **Access Control**: 181 restoration contracts,`delivery.ps1` All short tests and preset/UI contracts have been passed; there is no regression in the capture/export/picture path.
6. **Reversible**: N1 and N2 are switched independently. If there is a problem, you can switch back to the old path without changing the version.

### 8.3 Native link real device requirements

This ¥30 card only offers YUY2/MJPEG, **no UYVY/BGR24/RGB555/RGB565** → N1’s positive yield cannot be authenticated natively.
Two paths: ① Find a card that can output these formats (the low-bandwidth mode of many USB3.0 cards is UYVY/RGB565) and run before/after modification;
② Use synthetic samples to feed when you can’t get the card `copyCaptureSample` Do pixel-by-pixel comparison + micro-benchmarks with shaders and make this clear in the report
Marking "not verified on the real card" shall not be written as accepted.

## 9. Compatible with three graphics cards (actual test + to be tested)

| ability | NVIDIA | AMD | Intel |
| --- | --- | --- | --- |
| H264/HEVC/AV1 D3D12 hardware decoding | ✅ Actual measurement tier2 | ✅ Measured tier2 (ref-only alloc) | Awaiting probe confirmation |
| MJPEG D3D12 hardware decoding | ✅ 4:2:0 only | ❌ | no bet |
| MJPEG self-developed parallel software decoding | ✅ | ✅ | ✅ |
| Native format N1–N4 | ✅ | ✅ | ✅ |

## 10. Must be verified by real device

1. Intel graphics card running `veyra_decode_profile_probe.exe`(read-only), confirm D3D12 decoding support;
2. A true 4K30/4K60 card: MJPEG sampling format (4:2:0/4:2:2), cost per frame before/after modification, frame drop rate;
3. Cards capable of outputting UYVY/BGR24/RGB565: N1 before/after modification (otherwise only synthetic samples can be used for verification);
4. Camera end-to-end (240fps shooting host screen + monitor): before/after modification + OBS/PotPlayer comparison under the same conditions;
5. Card capable of outputting RGB24/BGR24 (adjacent fix `015f8a4`/`87ad4cd` The actual machine acceptance can be done in the same round as item 3):
   confirm `[capture] DIB top-down request … accepted=0/1` with the screen direction; if accepted=0 it is still inverted,
   Check the "Flip the screen up and down" box on the panel.
