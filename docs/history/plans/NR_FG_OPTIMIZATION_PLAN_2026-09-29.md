# NR / frame generation optimized construction plan (2026-09-29)

Research basis:`DLSSNR_UPDATE_RESEARCH_PLAN_2026-09-29.md`(Upstream item-by-item comparison). This document is an execution plan; it needs to be confirmed by the user before starting work.

## 0. User decision and scope

| item | Decide |
| --- | --- |
| Duplicate frame skip NR | **Don't do it**. NeuralScreen was done and then deleted (`a0371ca5`: No one has measured the benefits) |
| Reduce NR resolution | Existing (six levels per floor), not included |
| Lecram (310.8.Lecram, Series 50) | **To be tested**. Files are provided for download by users (see §6) |
| Independent Present Queue | Do it, the premise is to first detect that there is indeed a wait |
| Magpie three-level anti-flicker | Do, after output stabilizer (stage 6) |
| NeuralScreen other software optimization | Incorporate into stage 4 item by item comparison |
| SR/FG rose 310.9.1 | Do, single item (stage 7) |
| DLSSG-Transfusion public part | Do, depend on stage 7 (stage 8) |
| SF-v2 | Conditional: Users are required to provide files, and 30/40 series real machines are required (Phase 9) |

Constraints are inherited:
- Construction in isolated worktree; original checkout, main, 1.4.4, user configuration and shared remoteplay directory will not be changed.
- A single test should take no more than 300 seconds, and a build should not take more than 900 seconds; the same reason can be repaired at most twice, and the results will not be falsified.
- Does not connect to the user's PS5; does not open or query when the capture card is occupied by 1.4.4; test mute.
- Do not submit, do not publish; Runtime Pack changes must be authorized separately.

## 1. Phase 1: Baseline measurement (no code changes)

Purpose: Provide "before change" data for each subsequent item, and items with no profit will be removed directly.

- Machine: Native RTX 5070. The clip is p001.mp4, 1080p real-time file. Test the following configurations in sequence:
  - (a) Only open NR single layer;
  - (b) NR + DLSS FG 2x; 
  - (c) NR + XeSS FG 2x; 
  - (d) NR two layers.
- index:
  - GPU time P50/P95 for each NR Evaluate (inherit the existing gpuTimer log);
  - Overall card power consumption and GPU usage (inherited from `compare-releases` nvidia-smi sampling and clipping methods);
  - Source frame rate, preview frame skip number;
  - Present wait: each real frame starts from `presentationReadyFence` The length of time between satisfaction and the call to Present. If the existing logs are not enough, only diagnostic logs will be added without changing the behavior.
- Each configuration was run for 30 seconds, alternating AB-BA for two rounds, excluding temperature and frequency drift.
- output:`tests/nr-fg-opt-20260929/baseline/`, and a summary table.

## 2. Stage 2: Lecram A/B (waiting for user to provide files)

- 2.1 Identity Registration: Records SHA-256, size, file version, signing status of zips and DLLs (expected to be Unsigned or HashMismatch).
  - The zip must be consistent with the digest published by GitHub. **If inconsistent, stop immediately**.
  - Unzip to `runtime_local/nvidia/nr-lecram/`(gitignore, does not cover the original version and community version).
- 2.2 **Don’t change the code first** for comparison: copy a test candidate package and put Lecram into the candidate package’s own `nr-community/` directory, use `--nr-community` Compared with the original version (`--nr-original`) and the current community version (984BEE0F). Only touch this test copy.
  - The measurement method is the same as stage 1, plus the same frame comparison: fixed pause frame screenshot, difference map and PSNR calculation.
  - Stability: Create/Evaluate result code, 300 times Evaluate without error, can be restored after changing size/switching NR/slicing layers.
- 2.3 Judgment:
  - Lecram's GPU time or power consumption is **5%+** better than the original, with no significant picture degradation or failure before entering 2.4.
  - Otherwise, the data will only be recorded in WORKLOG without access.
- 2.4 Access (do it after passing the judgment):
  - `NrRuntime` Enumeration added `Lecram`, the name is "community-RTX50-Lecram" and the directory is `nr-lecram`. 
  - Synchronous modification:`EnhanceGraph.cpp:1115`, `DlssNrRuntimeAdapter.cpp:412` allowed paths,`EnhancementSettings.h` Two verifications, default storage, QML running version drop-down box, LiveStatusPanel copywriting,`stage-runtime.ps1`(optional), portable-smoke use case.
  - The UI is marked "Community Experimental Edition · RTX 50 only"; this option is not available on non-50 series cards and the reason is given.
  - **Default value remains unchanged**, still NVIDIA original.
  - This item does not exist in the old configuration, and the original value will be retained during migration.

## 3. Phase 3: Standalone Present Queue Expansion

status quo(`src/engine/VideoPresenter.cpp:28-37`): only **DLSS FG** paths (`fgEnabled && !xess && !fsr`) to create an independent `presentationQueue_`, and connect them with producer/consumer fences. **Only NR (not FG), XeSS FG, FSR FG** These three paths are still present on the main direct queue, and the real frames will be queued behind the executing NR.

- 3.1 Entry conditions: Stage 1 detects Present wait P95 ≥ 2ms for pure NR or XeSS path. If it cannot be achieved, it will not be changed, and only the data will be recorded.
- 3.2 First change the pure NR path:
  - Reuse existing DLSS FG `presentationQueue_`, `presentationRing_` With the fence contract, the judgment condition is extended to "not open FG";
  - Shared texture inheritance `presentationReadyFence` and `presentationSubmitted` The waiting chain;
  - No new frame-by-frame CPU wait is added.
- 3.3 XeSS / FSR: 
  - These two providers hold their own queues, and the interface requires the swapchain to be consistent with the queue that generates the frame, which poses a higher risk;
  - Only after the pure NR path has achieved benefits will it be individually evaluated whether it is feasible; **no forced changes** will be made.
- 3.4 Acceptance:
  - Present waits for P95 to drop, but the source frame rate does not drop;
  - Frame order is correct, existing FG scheduling/recovery regression passes;
  - There are no black frames or freezes in switching NR, changing size, pausing and resuming, and switching sources;
  - D3D12 debug layer zero errors.

## 4. Phase 4: Defect verification (refer to similar problems that have just been repaired in other projects)

| item | source | Status check | action |
| --- | --- | --- | --- |
| Architecture camouflage scope | sdli 0.3.4, video2dlssnr 1.4.1 (disguised as passed to SR causing 30 series crash) | Read code: NR cloaking only works on the import table of the selected NR DLL (`DlssNrRuntimeAdapter.cpp:131`); FG camouflage only in `VEYRA_TEST_NVAPI_SPOOF_ARCH` Install in diagnostic mode (`EnhanceGraph.cpp:885-899`), the normal 30 system path retains the real architecture | Add a unit assertion: "FG does not install camouflage in normal mode; NR camouflage does not change the import table of the SR module." Conclusion written in WORKLOG |
| FG kernel slot after rebuild | sdli 0.3.5 (using the wrong optimized kernel after reconstruction) | AmpereMfgUnlock changes the fatbin slot of dlssg in the process memory and exists according to the module life cycle. | Check: when the FG feature is destroyed and rebuilt (change magnification, size, recovery), whether the patch is consistent, whether it will be installed repeatedly, and whether the release is only executed once. Mechanism testing can be done on 5070 (it should be no-op when not taking the 30 series path); the real effect requires a 30 series real machine |
| Capture must be reset after pause | NeuralScreen `5a8f94c4`(The flag was cleared in advance and the reset did not occur) | Required reading `EngineController.cpp` The capture stall / pause path | Add assertion test: After capture is paused and resumed, the NR time domain history and FG slot are indeed reset, and the reset in the log corresponds to the actual action. |
| Unused NR layers need to be released | NeuralScreen `25180371`, OptiScaler v0.8.5 (leaked 3.6GB) | Multi-layer NR now has layer deletion and resize functions | Regression test: layer 4 → layer 1, resize 12 times, process memory (DXGI QueryVideoMemoryInfo) returned to baseline ±100MB |
| Pipeline paused on NR shutdown | NeuralScreen `a0be63f9` | Veyra does not create NR feature when turning off NR | Just check: there are no NR related dispatch and video memory residues when NR is turned off. If it is already available, it will be recorded as "already available" |
| Scene switching is determined on the GPU | NeuralScreen `6c8657b6`(Save one capture round trip per frame, NR +3.3%) | Veyra's scene-cut needs to be checked to determine whether there is a CPU round trip or readback | If there is a round trip, it will be changed to GPU judgment, and the result will be left in the GPU or delayed by one frame to read 4 bytes; if not, it will be recorded as available. |
| merge commit | NeuralScreen `67483252`(Grayscale processing is carried out in the capture command list, only submitted once and waited once) | It is necessary to check whether the color conversion from capture to image is submitted separately. | Count the number of ExecuteCommandLists and fence waits in each frame, and merge those that can be merged |
| Large block allocation per frame, useless calculations | NeuralScreen `facdd182`(33MB allocated per frame; optical flow that no one reads is calculated) | It is necessary to check whether Veyra has temporary allocation for each frame and whether the optical flow is still calculated when it is not needed. | Per-frame allocations are counted using phase 1 logs; optical flow is only counted when required for NR time domain/FG/protection zones |

## 5. Stage 5: Output Stabilizer (anti-flicker, off by default)

- Reference: Output stabilizer of DLSS5-Feeder 1.17/1.18 (only refer to publicly described behavior; if you need to quote code after license verification, attribute it in notices).
- Algorithm (independent implementation):
  - Each output pixel calculates a 3×3 brightness box of the source image, and compares it relatively poorly with the "anchor point" (the box when the pixel was last determined to have changed);
  - If the difference is less than the tolerance, the input is considered unchanged:`out = lerp(nr, prevOut, holdStrength)`; 
  - The difference is greater than the tolerance: use it directly `nr` and update the anchor point;
  - No reprojection is done.
- Implementation: New `shaders/NrHold.hlsl` and `src/pipeline/NrHoldPass.cpp`, placed after the last layer of NR (and residual composite) and before SR/FG. The independent version of each layer will be discussed later.
  - Resources: Two textures, the output and anchor point of the previous frame, the size is consistent with the working size.
  - When encountering seek, scene switching, PTS breakpoint, resize, cut source, pause and resume, it will be reset together with the existing history.
- set up:`nrHoldStrength`(0–1, 0 means off, default 0),`nrHoldTolerance`. Enter settings, default storage (new version number, old configuration defaults to 0) and the NR advanced area of ProPage.
- acceptance:
  - Synthetic test: adding small frame-by-frame perturbations to still images, the output frame-by-frame difference drops significantly; moving blocks do not smear (edge error does not exceed when turned off);
  - Realistic clips: GPU overhead 1080p < 0.3ms;
  - D3D12 Zero Error; output at intensity 0 is the same bit by bit as off.

## 5A. Stage 6: Magpie Anti-Flicker Level 3

- Source: SAOG0721/Magpie `3841698` (GPLv3): `DLSSNRTemporalShader.h`, `DLSSNRTemporal.cpp`, `include/DLSSNRTemporalState.h`, `DLSSNR_AI_Filter.hlsl`, `tests/DLSSNRTemporalTests.cpp`. Annotate sources, commits, and changes in THIRD_PARTY_NOTICES on a file-by-file basis.
- Add three levels to the existing "optical flow accumulation":
  - **Static Accumulation**: Only smooth static areas;
  - **Optical flow accumulation+**: 60ms onset, 180ms release, rejection of corrections in the opposite direction;
  - **Low-frequency time domain reconstruction**: The half-resolution residual is filtered in the time domain to retain the high frequency of the current frame.
- Anti-flicker changed to mutually exclusive options: None / Static / Optical Flow / Optical Flow+ / Low Frequency. The output stabilizer of stage 5 can be turned on at the same time, in the order of "time domain first, stabilizer last".
- By the way, two problems discovered in the previous audit were fixed:
  - `NrTemporal.hlsl` The zero correction gate will bypass the history and divide "no correction" and "protected area" into two masks;
  - `NrTemporalPass` Only clamp frameMs to 1..250, and the timestamp breakpoint must be independently determined and reset.
- Ported upstream test cases: signed residuals, switching variance, motion/reset/rejection, limited HDR values, detail preservation, odd dimensions. Real implementation on D3D12 instead.
- Performance: Follow the 10×10 halo optimization and rerun the previous set of tests with P95 lateness 46ms. Each gear must not be significantly degraded (lateness P95 < 5ms), otherwise the gear will not be online.

## 5B. Phase 7: SR/FG upgrade to 310.9.1

- File: NVIDIA official DLSS SDK 310.9.1 (github.com/NVIDIA/DLSS, official signature). Downloaded by the user and placed in `third_party_local/nvidia/DLSS_SDK_310.9.1/`, register identity according to AGENTS rules.
- change:
  - `stage-runtime.ps1` pinned identities, including the pinned SHA of dlssg;
  - Our 40-series frame generation patch (AdaMfgUnlock: architecture comparison, midpoint PTX, counting gate) and 30-series patch (AmpereMfgUnlock: 69 fatbin / 200 pointer slots / gate) are both bound to a byte identity of 310.7 and must be relocated as per 310.9.1; compare dashdogy v1.3.3 (already supports 310.9.1) and DLSSG-Transfusion pattern;
  - NvapiArchSpoof's wrapper RVA (310.7 is 0x1670) also needs to be relocated.
- Refuse to install the patch when the identity does not match, return 2x, no guessing.
- acceptance:
  - 5070: SR/FG native path regression (FG 2x–6x, recovery, switch backend), image quality and frame rate not less than 310.7;
  - 40/30 series patch: Structural verification (pattern hit count, PTX reconstruction hash, rollback) can only be done on 5070. The real effect requires a 40/30 series real machine;
  - 310.7 remains as a fallback option until the actual machine acceptance is passed.

## 5C. Phase 8: DLSSG-Transfusion public part (depends on phase 7)

- Source: SilyNoMeta/DLSSG-Transfusion (MIT, based on TonyJoaca v1.4.5). Private PTX is not public and is not used.
- Portable parts:
  - `Kernel_BlendCandidatesFused` mergewrite(`st.global.v2.u32`), consistent bit by bit, about -4% for 30 series 1080p;
  - valid-warp protection strategy;
  - UI assist: HUD, translucent panel reorganization on generated frames. This makes sense for the game HUD in the capture screen, but Veyra does not have the UI information provided by the game engine, and needs to be evaluated first to see if it works on the video/capture input.
- "Blackwell Kernel Ported to 89/86" is the core of it and is different from our existing patch approach. First compare the image quality and time consumption of the two on the 40/30 system (requires a real machine), and do not replace them directly.
- Acceptance: Bit-by-bit consistency (compared to no optimization), mechanism testing on 5070; revenue data requires 30/40 series real machines.

## 5D. Phase 9: SF-v2 (Conditional)

- Requires user download `nvngx_dlssnr_310.8.SF-v2.zip`(rhi-repo, Wan2GP records zip SHA-256 as `1DA35941894994EB087E017577829E492454E9BAE3A6A9397027069CEB74955C`). 
- The 5070 can only test "can load, no errors, and the difference between the 50 series and the original version"; its value is in the 30/40 series, and it needs to be tested by someone with the corresponding card to decide whether to replace the current 30 series version (DCC0) and 40 series version (984BEE0F).
- The access method is the same as Lecram: independent directory, new running version option, no change to the default.

## 6. Lecram file (please download by yourself)

- Address: https://github.com/RankFTW/rhi-repo/releases/download/dlssnr-310.8.Lecram/nvngx_dlssnr_310.8.Lecram.zip
- Size: 116,658,260 bytes
- SHA-256 published by GitHub:`ddb64e5545ba3f217c32555d2eb8fdfe76b9510d2256f13e8a5ecb1a9650ca54`
- This is a community-modified, unsigned NVIDIA runtime library intended for native R&D testing only. Just tell me the path after downloading, and I will verify the hash and then decompress it.

## 7. Sequence and Delivery
1. Phase 1 Baseline;
2. Stage 4 defect checking (in parallel with 1, does not occupy the GPU);
3. Stage 2 Lecram (after documents are in place);
4. Phase 3 independent Present queue (depends on phase 1 data);
5. Stage 5 output stabilizer;
6. Stage 6 Magpie anti-flicker three levels;
7. Phase 7 SR/FG 310.9.1 (after SDK files are in place);
8. Phase 8 DLSSG-Transfusion public part;
9. Stage 9 SF-v2 (after files and 30/40 series actual machines are available).

At the end of each stage, the WORKLOG and the result area of this file are updated, the candidate package path and EXE SHA are reported, and untested items are listed (30/40 series real machine, capture card, PS5).

## 8. Results area

### Phase 1 baseline (2026-09-29, case 341/342)

Test conditions:
- RTX 5070; old Win32 smoke program currently compiled from source (same engine as QML interface), Veyra.exe SHA `a5e6340b…dc8a`; 
- p001 remove audio track version, 4K60 H.264 input,`--realtime` 1080p internal processing, no SR enabled;
- The order of the two rounds is ABCD / DCBA; for each item, the median of P95 per second after the 6th second is taken, and the power consumption is taken as the median of the stable segment.

| Configuration | NR P95 ms | Optical flow ms | FG batch ms | GPU complete P95 ms | Power consumption W | Occupied % | Frame rate | Generated frames | Late P95 ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| A original NR (r2) | 6.41 | 1.20 | — | 10.26 | 141.7 | 45 | 61 | 0 | 0.76 |
| A Original NR (r1, first boot) | 7.03 | 1.31 | — | 10.71 | 149.9 | 52 | 60 | 0 | 0.83 |
| B original + DLSS FG 2x | 6.58–7.15 | 1.21–1.33 | 2.84–3.06 | 12.6–13.4 | 175.4–180.7 | 62–69 | 60 | 1799–1804 | 0.75–0.86 |
| C Original + XeSS FG 2x | 6.44–6.51 | 1.27–1.29 | - (internal to provider) | 11.3–11.4 | 171.3–172.5 | 61–62 | 60 | 1790 | 1.27–1.30 |
| D Community Edition NR | 6.38–6.40 | 1.18 | — | 10.24–10.25 | 140.7–141.5 | 44–45 | 60 | 0 | 0.74–0.77 |

in conclusion:
- **Community version (984BEE0F) is the same as the original on 5070**: NR takes 6.4ms and consumes about 141W, the difference is within the noise.
- NR is ~6.4ms per frame at 1080p, accounting for ~38% of the 60fps frame budget (16.7ms). DLSS FG 2x adds about 3ms additional GPU and about 35W; XeSS FG 2x adds about +30W.
- **The first run of each boot is on the high side**: A is 0.6ms longer and 8W more on r1 than r2, and B is also on the high side on r1. Therefore, the Lecram comparison must first run a warm-up and discard it. Each version must alternate for at least three rounds, and a 5% judgment threshold (about 0.3ms) can be trusted.
- **Present waiting**: The late P95 of each configuration under file playback is 0.74–1.3ms, and there is no queue like NeuralScreen of about 13ms. There is no direct indicator of "waiting before Present" in the existing logs. In stage 3, this diagnosis must be added first and tested on the real-time capture path (after the capture card is empty). According to the current data, the entry condition of stage 3 (≥2ms) is not met under file playback.
- Not tested: two-layer NR (smoke has no command line entry), capture card / PS5 real-time path.

### Phase 1 baseline: native 4K pressurized (user specified, case 343/344)

Users pointed out that 1080p was stress-free and switched to `GTAVI_An_Extended_Look_4K_Native.mp4`: 
- Intercept 60–240 seconds, copy the video stream as it is and remove the audio track, 4K30 H.264, about 70.6Mbps;
- use `--native`(NR runs at full 4K);
- The order of the two rounds is A (preheating and discarding) ABCD / A (preheating and discarding) DCBA.

| Configuration | NR P95 ms | Optical flow ms | FG batch ms | GPU complete P95 ms | Power consumption W | Occupied % | Frame rate | Generated frames | Late P95 ms | Video memory MiB |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| A Original NR | 23.16–23.25 | 3.36 | — | 29.0 | 219.5–220.7 | 73–74 | 30 | 0 | 0.79–0.85 | about 3800 |
| B original + DLSS FG 2x | 23.42–23.48 | 3.36–3.40 | 2.88–2.91 | 32.3–32.4 | 235.7–236.8 | 83 | 30 | 900 | 0.81–0.82 | About 4670 |
| C Original + XeSS FG 2x | 23.42–24.75 | 3.47 | - (internal to provider) | 30.5–31.8 | 233.9–235.5 | 82–87 | 30 | 890 | 1.40–1.47 | about 4400 |
| D Community Edition NR | 23.21–24.22 | 3.37 | — | 29.0–29.9 | 220.2–222.0 | 74–77 | 30 | 0 | 0.82–0.84 | About 3850 |

in conclusion:
- Native 4K NR is about 23.2ms per frame, which is 3.6 times faster than 1080p and takes up 70% of the 30fps budget (33.3ms). After turning on DLSS FG 2x, the GPU completed P95 in 32.4ms, which is only about 1ms away from the upper limit of 33.3ms. If you switch to a 4K60 source, or add a layer of NR, frames will inevitably drop.
- There is still no difference between the community version and the original version.
- All configurations have no preview frame skipping, no expired generated frames, late P95 ≤1.5ms. Still can't see the Present queue during file playback.
- **Single run fluctuation is about 1ms** (23.4 vs. 24.8 for C, 23.2 vs. 24.2 for D), about 4–5%. Therefore, Lecram's comparison requires at least three alternating rounds and removes the warm-up run, otherwise the 5% difference cannot be distinguished. **Lecram comparison uses this set of native 4K conditions. **

### Phase 2 Lecram A/B (2026-09-29, case 345–349)

**File Identity** (User downloads "Update File" to desktop, copies to `E:/项目/Veyra/downloads/nr-fg-opt-20260929/`, the original desktop remains unchanged):

| document | Check |
| --- | --- |
| `nvngx_dlssnr_310.8.Lecram.zip` | SHA `ddb64e55…ca54`, consistent with GitHub digest |
| in Lecram `nvngx_dlssnr.dll` | 165,840,496 bytes, **File version 310.8.3.0**, SHA `F95FEB54…9FCC`, signature HashMismatch (NVIDIA certificate, content has been modified) |
| `nvngx_dlssnr_310.8.SF-v2.zip` | SHA `1da35941…955c`, consistent with GitHub digest |
| in SF-v2 `nvngx_dlssnr.dll` | 165,830,144 bytes, version 310.8.SF.0, SHA `6EB209E7…3927`(Consistent with Wan2GP documentation), NotSigned |
| `DLSS-310.9.1.zip` | SHA `c2ada58c…a062`(GitHub does not publish digests for source code packages) |
| rel in SDK `nvngx_dlss.dll` / `nvngx_dlssg.dll` | 310.9.1.0, NVIDIA Signature Valid; SHA of dlssg `FF6E90EB…0B82`, consistent with NeuralScreen v2.1.8 manifest |

**Byte differences from the original**: Lecram changed `.data` Segment 16,238,717 bytes (this segment holds the GPU kernel) and `.text` Section 25 bytes; where model weights are located `.rsrc` The extents are only 4 bytes apart. The modification method of community version 984BEE0F is the same (`.data` 13.5M bytes).

**Performance** (native 4K, GTA6 4K30, NR only; three rounds of alternating AALD / ALDA / ADAL, the first item of the first round is discarded as a warm-up; log confirmation L from `app-lecram/.../nr-community` load):

| Version | Count | NR P95 ms (sequential) | average | GPU completed ms | Power consumption W (sequential) | Average W | Occupied % |
| --- | ---: | --- | ---: | ---: | --- | ---: | ---: |
| A Original | 5 | 24.83 / 24.28 / 23.95 / 24.41 / 23.46 | 24.18 | 29.75 | 220.7 / 220.3 / 221.5 / 221.2 / 221.5 | 221.0 | 73.8 |
| L Lecram | 3 | 23.92 / 22.99 / 23.95 | **23.62 (-2.3%)** | 29.02 | 216.2 / 215.8 / 217.1 | **216.3 (-4.7W, -2.1%)** | 71.2 |
| D Community Edition | 3 | 24.40 / 24.28 / 24.24 | 24.31 | 29.73 | 220.8 / 220.9 / 222.5 | 221.4 | 74.3 |

- Power consumption: Lecram's three times are all lower than the original's five times, and the direction is stable. The time-consuming interval overlaps with the original version, and the mean difference is 0.56ms.
- All run with exit 0, failed=false, 30fps, no frame skipping, no ERROR; the video memory is the same as the original version (about 3.9GB).

**Screen**(`lecram_image.py`, case 349): 
- Same offline NR probe, same segment of 1080p GTA6 frames (24 frames from 2nd second, time domain off), only replacing the NR DLL.
- The original version is **byte-for-byte identical** to Lecram's base/raw/filtered three-way output (the file hashes are both `a9e271e0…`). 
- Control: The NR output does change relative to the input (average difference 0.0044, 27.8% of pixels change more than 2/255), indicating that the comparison is valid.
- D3D12 debug layer zero errors.

**Judgment**: Lecram is a pure kernel optimization with **bit-by-bit consistent graphics**, which is about 2.3% faster and saves about 4.7W under 5070 native 4K. **If the 5% threshold in §2.3 is not reached**, the plan will not be automatically connected and it will be left to the user to decide.

Untested: Lecram + FG combination, 1080p real-time, long-term stability (this time a total of about 3×30 seconds plus 24 frames offline).

### Stage 2.4 Access: Lecram replaces the default location (user: "Direct access, replaces the original file", case 350–359)

- **Method**: Lecram directly occupies the default location `runtime/experimental/nvngx_dlssnr.dll`(formerly "NVIDIA original"), no new enumeration items are added.
  - The graphics of the 50 series are the same bit by bit, just faster; the 30/40 series are already in the Community Edition/Ampere Edition position and will not be affected.
  - NVIDIA's original E16BCF15 remains in the 1.4.4 release package and download directory as a fallback.
- **change**:
  - `scripts/stage-runtime.ps1`:Change the source to gitignore `third_party_local/nvidia/dlssnr-310.8.Lecram/`, fixed identity is F95FEB54/310.8.3.0/HashMismatch, list synchronization.
  - `scripts/package-portable.ps1`:Default NR entry changed to same identity.
  - `scripts/stage-ui-migration.ps1`: New `-NrDefaultRuntime`(Verify identity; copy runtime instead of link; rewrite manifest entry; write version in numeric format).
  - Old Win32 copy:`SettingsWindow.cpp`(Change the drop-down box to "Default · Lecram Optimized · RTX 50"),`LiveStatusPanel.h`, `SettingHelp.h`. 
  - `QmlPlayerBridge::componentList`: In the compatibility list `fileVersion` / `authenticode` field and display the directory. Fixed the issue where component page version and signature were always empty.
  - AGENTS.md (top decisions and binary identity segments), THIRD_PARTY_NOTICES.md.
  - Range baseline j:`scope-baseline-j.json`, SHA `11fa7ab3…a9bc`. 
  - The internal log id remains `NVIDIA-original`, because the acceptance script relies on it; the log also prints the actual path.
- **verify**:
  - 350 build exit 0.
  - 353 `stage-runtime.ps1` Install Lecram and write out the list (351/352 failed: once the Chinese path passed by bash was garbled, and once I wrote a bad backslash in the source path, which has been corrected).
  - 354 Assembling a new interface candidate package with new parameters `tests/nr-fg-opt-20260929/candidate-lecram` (EXE `3fe153bf…d7ad`); The original DLL of the 1.4.4 release package is still E16BCF15 and has not been changed.
  - 356 Five page load check 0 error.
  - 357 Read the component list in the new running interface: the default NR displays "310.8.3.0 · HashMismatch · runtime/experimental", and the three NR files are distinguished by directory (CL_PASS).
  - 359 Recompiled smoke program loads Lecram in default location (log path confirmed), native 4K GTA6:

| Configuration | NR P95 ms | GPU complete P95 ms | Power consumption W | Frame rate / generated frames |
| --- | ---: | ---: | ---: | --- |
| Open NR only (twice) | 22.54 / 22.53 | 28.55 / 28.48 | 217.0 / 216.3 | 30 / 0 |
| NR + DLSS FG 2x | 22.81 | **31.04** (original baseline 32.3–32.4) | **231.8** (Original 235.7–236.8) | 30 / 898 |

  The margin increases from about 1ms to about 2.3ms when frame generation is on. The temperature and period of this operation are different from the baseline. This set of numbers is only for functional confirmation after access, and does not make precise revenue conclusions.

### User decision (2026-09-29): SR/FG will not be upgraded; RTX30 position will be replaced by SF-v2 (case 360–369)

- **Phase 7 (SR/FG upgrade to 310.9.1) canceled**: Avoid 30/40 series frame generation patch failure. SDK files are kept in `third_party_local/nvidia/DLSS_SDK_310.9.1/`, not connected. Phase 8 (DLSSG-Transfusion) depends on phase 7 and is put aside altogether.
- **Byte comparison (SF-v2 vs. NeuralScreen DCC0)**:
  - DCC0 only changed the kernel (`.data`) and 19 bytes `.text`, `.rsrc` The model area is exactly the same as the original;
  - SF-v2 changed `.data`, 25 bytes `.text`,as well as `.rsrc` Approximately 142 million bytes in;
  - SF-v2 with Lecram `.text` Identical, from the same revision line;
  - Version number: SF-v2 has the string "310.8.SF.0" and the number 310.8.2.0.
- **Compatibility layer**: The original RTX30 compatibility layer changed Ampere to Blackwell (0x1B0), which was designed for DCC0 (it puts the core that Ampere can run in the Blackwell position). SF-v2 itself lets go of the graphics card check and selects the 20/30 FP16 route according to the real architecture. If it continues to change the report, it will select a kernel that Ampere cannot run.
  - New `nrRuntimeNeedsAmpereRewrite`: 310.8.2 and above will not be rewritten, 310.8.0 / 310.8.1 will maintain the original behavior, and unknown new versions will be rewritten by default;
  - `installAmpereCompatibility` Read the version from VS_FIXEDFILEINFO of the loaded DLL itself (without adding a new link library), and record the log.
- **Change file**:`NrArchitecturePolicy.h`, `DlssNrRuntimeAdapter.cpp`, `RepairPresetTests.cpp`(5 version assertions),`package-portable.ps1`(nr-ampere entry changed to SF-v2 identity starting from 2.0.0),`stage-ui-migration.ps1`(New `-NrAmpereRuntime`, two locations share identity verification), three old Win32 copywriting, AGENTS, notices. range baseline k (`4a867a35…`). 
- **verify**:
  - 360/365 build exit 0; 361 unit test exit 0.
  - 363 on 5070 `--nr-ampere` Running SF-v2: logs are "runtime version 310.8.2.0" and "architecture rewrite not installed", NR 23.5–24.6ms, 30fps, failed=false at native 4K.
  - 364 same-frame offline comparison: **SF-v2’s NR output on 5070 is byte-for-byte identical to the NVIDIA original**, debugErrors=0. so `.rsrc` The changes only apply to the FP16 route of the 20/30 series.
  - 366 candidate packages `tests/nr-fg-opt-20260929/candidate-nr-runtimes` (EXE `fad030d7…`, default location Lecram, 30 series location SF-v2); 368 Load check 0 error; 369 Component page shows two substitutions (CL_PASS).
  - The nr-ampere of the 1.4.4 release package is still DCC0DC24.
- **Unverified**: Whether SF-v2 on the RTX 30 real card can establish NR, what is the performance and picture. This machine does not have 30 series cards.

## 2026-09-30 User decision: The frame generation runtime library is upgraded to 310.9.1, and the DLSSG-Transfusion patch is used instead.

- **Background**: On 2026-09-29, it was decided not to upgrade to 310.9.1 (for fear that the 30/40 frame generation patch would become invalid). Users upgraded after seeing Transfusion’s optimized kernel.
  And accept the risk that these kernels are "unauthorized by both authors" ("We are also in a gray area now... we can take them and use them").
- **Replace frame generation DLL only**: SR (`nvngx_dlss.dll`) remains fixed at 310.7;`nvngx_dlssg.dll` Change to official 310.9.1
   (`FF6E90EB…170B82`, 7,460,976 bytes, Authenticode Valid/NVIDIA, source `third_party_local/nvidia/DLSS_SDK_310.9.1`). 
  310.The frame generation runtime of 7 is retained and can be rolled back.
- ** frame generation patch source**: 310.7 `AdaMfgUnlock` / `AmpereMfgUnlock`(dashdogy/RTX40MFG-Unlock series) does not work with 310.9.1,
  Change to `src/ngx/DlssgTransfusion.cpp` Processing before NGX initialization: architecture threshold 0x1b0→0x190/0x170,
  `GetGPUArchitecture` and `*_GetFeatureRequirements` Ada immediate, provider count/index validator,
  Blackwell kernel fatbin rebuild and container in-place redirection, DL1/DL2 network kernel replacement, output image kernel replacement, valid-warp quality policy.
  310.The old modules for 7 remain in the source code and will only be loaded when the runtime is 310.7.
- **Optimized Kernels**: 29 `.ptx` Provided with the package as a runtime file (`runtime/experimental/dlssg-kernels`), do not enter the source code Git;
  Deletion only turns off optimization and does not affect playback. For source and authorization status, see `THIRD_PARTY_NOTICES.md`. 

### Native acceptance (RTX 5070, driver 32.0.16.1656; run log `E:/项目/Veyra/tests/fg-3109-20260930/runs`)

| use case | result |
| --- | --- |
| 408 | 310.9.1 Unpatched baseline: 55 frames all distinct,`sequenceHash=0x3039202C86BADB9F`, submit+wait median 1.043 ms |
| 415 | 310.7 Runtime library baseline: **Same hash**, which proves that the output of the two versions of provider is consistent and is more effective across versions. |
| 416 / 431–433 | Fully patched: 16 descriptor redirects, 31 container in-place redirects, 144 writes, 27 network + 2 image cores; hashing `0x2055B062C57E7690`(Three times consistent) |
| 421 / 434 | About optimizing the kernel:`optimized=false`, hashing back to baseline |
| 422 | Off Blackwell Kernel:`descriptors=8`(just rewrite scatter), hashing back to baseline |
| 423 | Off quality strategy: hashing back to baseline |
| 441 / 442 | FG true value harness (translation/direction/cut scene): **PASS** before and after patching, the blend indicators of the two versions are the same item by item. |
| 450 / 451 | Product 60fps Smoke (FG 2X, SR 310.7 + FG 310.9.1): 2400+ frames generated,`failed=false`, patch application and rollback `restored=true` |

- **Open issue (should not be considered completed)**: When the valid-warp quality policy and the optimized kernel are in effect **at the same time**, the synthetic sequence hash is different from the baseline;
  Each term individually is consistent bit by bit with the baseline. The truth harness passes for both configurations, but this is neither a proof of bit-wise equality nor an image quality conclusion.
  Next criterion (not yet executed): use `--capture-dir` Grab two versions of the generated frames and compare the values to determine whether it is an anti-tearing/anti-smearing change in the target.
  Or is it the difference brought about by the 50 series running the Ada path.
- **Unverified**: Patch and multi-frame generation on RTX 40/RTX 30 real card; this machine only has 5070 and only takes the Ada path.
- **Release**: No submission, no push, no release; Runtime Pack and Release still require separate authorization.
