# Veyra frame generation / super resolution / Dolby implementation plan (2026-09-16)

This document is a complete rewrite and replaces `docs/XESSMFG_DLSS6X_DOLBY_PLAN_2026-09-15.md`(Old files are deleted on the same day).

> **Implementation results (late update on 2026-09-16; merged into main, merge `24e7de7`; not pushed, not published)**
>
> | Workflow | result | evidence |
> | --- | --- | --- |
> | A XeSS MFG (2X/3X/4X) | **Completed**(`4124a9d`) | 4X real run 1677 generated/563 real, 5/5 rollback on exit |
> | A-2 XeSS rhythm hook | **Transplanted and tested** (`ef016ba`): present thunk + provider scheduler takeover, only >2X install, exit rollback; upstream timestamp/wall clock layer not ported | 4K/30fps 4X: same burst spacing mean 8.303ms (target 8.33), refused=0, 339 real/1005 generated, exit 0; status document §2 |
> | B DLSS 6X | **Completed**(`35dd632`) | 6X real running 2215 generated/445 real |
> | C-2 40 Series Ada Unlocked | **Achieved**(`9179449` + `aa168ab`): Architecture comparison rewrite + PTX midpoint correction + 8-slot redirection + count/index validator + three-stage SHA-256 gate | Native structure/anti-tampering/full rollback; **3X/4X real frame behavior is pending for 40 series real machine** (`final-40x6x` Package has been shipped) |
> | D 30 series native DLSS-G | **Achieved**(`4154733` + `3dd5add`): 69 fatbin→sm_86, 200 pointer slot + 44 lea + 2 gate full release/rollback, private CUDA preflight | probe full cycle applied/readBack/restored=1; **30 is because the actual machine behavior has not been verified** (`final-30x86` Series package has been released) |
> | E AMD FSR frame generation | **Completed and tested 2X** (`27656a6`…`0d3c073`): Real motion, rhythm, 4K geometry, settings reconstruction, telemetry evidence; 4.0.1 ML requires AMD real machine | `docs/FSR_FRAMEGEN_INTEGRATION_2026-09-16.md` |
> | F FSR super resolution | **Has been connected to the product and tested (3.1.x)**: The content is correct, non-NVIDIA shapes can be run; the relative image quality is slightly soft and has been truthfully recorded; 4.x ML requires an AMD actual machine | `docs/FSR_UPSCALING_PLAN_2026-09-16.md` |
> | G-1 Dolby bitstream detection | **Completed** (The native capture card does not provide bit stream; the SPDIF endpoint is measured to support AC-3/DTS) | Status Document §1.3 |
> | G-2 Dolby Decode + Passthrough | **Both paths have been implemented**: decode AC-3/E-AC-3(DD+)/DTS back to 5.1 PCM without PCM (`56bb0f6`) + bit stream is passed through to the power amplifier/sound bar (`275c3f2`) | Decoding: Native true AC-3/E-AC-3 six-channel verification; Passthrough: SPDIF exclusive carrier write-through 245760 bytes. **Real bit stream capture card end-to-end not verified** |
>
> See the itemized acceptance checklist and final build/test results `docs/FRAMEGEN_FSR_DOLBY_STATUS_2026-09-16.md`(This table is synchronized with its §2; see its §3 for the acceptance operation sequence).

## 0. The decision has been made (will not be discussed again)

| # | decision making | Notes |
| --- | --- | --- |
| 1 | **If there is a mature open source implementation, just move it over and transform it without reinventing the wheel** | has been written `AGENTS.md` First user decision; obligation to indicate source/fixed commit/license/changes item by item |
| 2 | **XeSS MFG takes the unlocking path** | Porting OptiScaler `XeFGUnlock`/`XeFGPacing`(Adapted version via Magpie fork), 2X/3X/4X; non-Intel cards must be unlocked + cadence correction |
| 3 | **DLSS frame generation is dynamically multiplied according to the graphics card's capabilities** | The 50 series is native to 6X; the 40 series is officially 2X, transplanted and unlocked to 3X/4X/6X; the 30 series MFG is impossible (the kernel is missing), you can only get the native 2X or FSR frame generation |
| 4 | **40 series unlocking must not affect 50 series** | User condition authorization: "If you don't know how, you can do it casually"; see §3.C Six Hard Guarantees |
| 5 | **AMD frame generation must be done, give priority to using the new version** | Pick up first `AMD FSR Frame Generation 4.0.1`(ML, SDK 2.3.0), unsupported graphics cards fallback to native SDK 1.1.4 for 3.1.x |
| 6 | **FSR super resolution is divided by graphics card** | AMD cards run on FSR 4.1 (ML); N cards run on FSR 2 / FSR 3.1; N cards running FSR4 currently have no available solutions and are included in the watch list |
| 7 | **Dolby takes the best one** | Bit stream pass-through (DD+/TrueHD → power amplifier) is mainly used, and FFmpeg is decoded into 5.1/7.1 PCM for cover. |
| 8 | **Only in-process modifications are allowed for NVIDIA/Intel runtime libraries** | No disk modification, no re-signing, no identity disguise; if it fails, the ability will be disabled and there will be no silent downgrade. |

## 1. Final ability matrix (by graphics card)

Label meaning:`official` = Manufacturer native support;`transplant` = Directly move the community open source implementation;`rollback` = downgrade when the previous one is unavailable;`—` = Not applicable. All "portable" capabilities must be marked as experimental on the interface.

| GPU | DLSS frame generation | DLSS super resolution | XeSS super resolution/frame generation | FSR super resolution | FSR frame generation | driver level frame generation |
| --- | --- | --- | --- | --- | --- | --- |
| NVIDIA 50 series (Blackwell) | **Official 2X/3X/4X/6X** | official | Official 2X; **Ported** 3X/4X | 2 / 3.1 | 3.1 (4.0 depending on support) | NVIDIA App AI frame interpolation (support list shall prevail) |
| NVIDIA 40 series (Ada) | Official 2X; **Port Unlocked** 3X/4X/6X | official | Official 2X; **Ported** 3X/4X | 2 / 3.1 | 3.1 (4.0 depending on support) | Same as above |
| NVIDIA 30 series (Ampere) | **No MFG**;`transplant` Native 2X (sm86) or use FSR frame generation instead | official | Official 2X; **Ported** 3X/4X | 2 / 3.1 | 3.1 | Same as above (support list shall prevail) |
| NVIDIA 20 series (Turing) | No native; FSR frame generation can be used instead (dlssg-to-fsr3 route) | official | Official 2X | 2 / 3.1 | 3.1 | Same as above |
| AMD RDNA4 | — | — | XeSS super resolution: DP4a fallback (to be verified); XeSS frame generation: to be verified | **Official 4.1 (ML)** + 2/3.1 | **Official 4.0 (ML)** + 3.1 | AFMF (driver layer, not implemented by us) |
| AMD RDNA3 | — | — | Same as above (to be verified) | **Official 4.1** (SDK 2.3.0 onwards) + 2/3.1 | 4.0 (depending on support) + 3.1 | AFMF |
| AMD RDNA2/1 | — | — | XeSS super resolution: DP4a fallback (to be verified) | 2 / 3.1 | 3.1 | AFMF (by AMD support list) |
| Intel Arc | — | — | Official (including manufacturer MFG) | 2 / 3.1 | 3.1 (depending on support) | — |

## 2. Porting source and license list

| ability | upstream | license | how do we use |
| --- | --- | --- | --- |
| XeSS MFG Unlocked + Rhythm | `Coldwood1026/OptiScaler`(Fixed commit `70676c5f037c8c26f1ec355b250a72303cd268da`)of `XeFGUnlock.h` / `XeFGPacing.h` | GPL-3.0 | Directly transplant patches and rhythm logic |
| XeSS MFG engineered packaging | `SAOG0721/Magpie` (`experimental`)of `XeSSFGCompatibility.h` / `XeSSFGPatchTransaction.h` / `XeSSFGPacing.h` / `XeSSFGTiming.h` / `XeSSFGPresenter.cpp` | GPL-3.0 | Directly adopt its structure and life cycle design, and replace the module identity with the DLL included in our package |
| 40 Series DLSS MFG Unlocked | `ImDreamt/MFGAdaUnlock-RenoDx` | MIT | Directly port the two architecture comparison patches + kernel midpoint correction + force software flip metering; deprecate its ReShade/Detours host |
| 40 Series Multiplier/Ability Strategy Reference | `dashdogy/RTX40MFG-Unlock` | MIT | Refer to its magnification and capacity control and Dynamic ideas |
| 30 series native 2X | `sdli1995/dlssg_for_sm86`(Manager Reference `BUNNY-19C/DLSSG-30s-manager`) | MIT | Directly transplant the agent and configuration ideas (if the project is approved) |
| FSR frame generation 3.1.x | local `third_party_local/amd/FidelityFX-SDK` 1.1.4 (`ffx_frameinterpolation`) | AMD FidelityFX Licensing | direct access |
| FSR frame generation 4.0.x (ML) / super resolution 4.1 | AMD FSR SDK **2.3.0** (`AMD FSR Frame Generation 4.0.1`, `AMD FSR Upscaling 4.1.1`) | AMD FSR SDK Licensing | New SDK needs to be downloaded and registered; publishing with DLL is a scope change |
| FSR4 on NVIDIA Observations | `int3rrobang/fsr4-int8-reverse-engineering` | MIT | **Observation only**, transplantable when mature (see §3.F for details) |
| AMD optical flow handling reference | `SAOG0721/Magpie` of `AmdOpticalFlowProvider.cpp` / `HalfResOpticalFlow.cpp` | GPL-3.0 | Refer to its method of "estimating optical flow and feeding FG" (we already have AMD optical flow backend) |

Veyra itself is GPLv3 and compatible with the GPL-3.0/MIT sources above. All transplants must be written `THIRD_PARTY_NOTICES.md`, and provided with the source code/corresponding source code package.

## 3. Workflow

### A. XeSS MFG (unlock path, 2X/3X/4X)

- Target: Open 2X/3X/4X for non-Intel cards (including NVIDIA); Intel adopts SDK native; default 2X; 5X–8X are not in the first batch.
- Prerequisite fact: We included it in the package `libxess_fg.dll` = 1.3.1.78 / 22,957,432 bytes / SHA-256 `EC5E0C65E075570C6EDE72618BB666D0BE0C2E10B2EA9762C0FE8CB8E375AB27`, locked in the same copy as Magpie;`dumpbin /exports` Confirm exported `xefgSwapChainSetNumInterpolatedFrames`. 
- Our current three shortcomings:`XessPresenter.cpp:82` Write to death `maxInterpolatedFrames=1`; The setter is never called; the capability query uses the extended API and passes 1, resulting in logs `maxInterpolations=1` Is the request value read back.
- Access: transplant four upstream files → module identity verification (path + hash + PE identification + original bytes) → transaction installation (before the first XeFG context is created) → session exit recovery; when the request exceeds the actual limit, an error will be reported clearly and no silent downgrade will be performed.
- Verification: SDK synthetic test (45 submissions, 2/3/4 times the number of complete frames respectively); failed injection (wrong hash/wrong offset/partial write); real window 2→3→4→2 combined with DLSS NR; RTSS and other overlay coexistence records (upstream has `FAST_FAIL_GUARD_ICALL_CHECK_FAILURE` Records, listed as known risks); display layer requires ETW/PresentMon or shooting sampling.

### B. DLSS 6X (50 series native)

- Prerequisite facts: included in the package `nvngx_dlssg.dll` 310.7.0.0; native RTX 5070 reports `MultiFrameCountMax=5`(=6X); RTX 4060 reports 1 (=2X).
- change:`DlssFgBackend` Upper limit 3→`min(max,5)`; `FrameBatch` 4→6, `interpolate()` Upper limit 4→6; spawn pool 3/parity→5/parity (`generatedLeases_`/`genFrame_` 6→10); `VideoPresenter` SRV heap 8→12 + slot mapping;`validate()` 1..6; UI plus 6X; default v10→v11 migration; scheduling/admission/deadline time and export path are recalculated based on 5 generated frames.
- **Ability-driven UI (must do)**: Upper limit = `min(reported value,5)+1`; 40 series/earlier will only give Close/2X, 3X/4X/6X will be grayed out and state the reason; reporting 0 or query failure will only give Close/2X; the user's selection exceeds the upper limit → explicitly reject and retain the original value, **No more "FG will be turned off after selection"** (current behavior).
- Verification: Interpolation table 1..6; limit injection (upper limit =1 and =0); 50 series real machine 6X image quality/delay/video memory/long time; 40 series make up for a 2X upper limit regression.

### C. DLSS MFG Unlocked (40 Series Ada)

- Mechanism (publicly stated by upstream):`nvngx_dlssg.dll` inside `DLSSGInstanceManager::PopulateParameters` Use the NVAPI schema id with `0x1b0`(Blackwell) Comparison determines "report 5 or 1", the second comparison driver of the same constant is actually generated; **Both places must be changed**, otherwise the option will appear but the screen will be black. NGX verifies the snippet signature when loading, and **can only change the memory**. Only unlocking the number of frames will result in repeated midpoint frames (compiled to death in the kernel) `0.5`), kernel PTX midpoint correction must be done. Ada has no hardware flip metering and must force a software fallback.
- Access: direct transplantation `MFGAdaUnlock-RenoDx`(MIT) three-piece set and offset positioning method; the module identity is changed to 310.7.0.0 that comes with our package; ReShade/Detours is not introduced.
- **Does not affect the six hard guarantees of the 50 series** (fulfilment of user condition authorization):
  1. Separation by architecture: only Ada and `MultiFrameCountMax` Only enter the patch path when it is lower than the request; Blackwell uses native query and **does not touch the memory**;
  2. Parameters do not cross architectures: Ada only needs "forced software flip metering", 50 series has hardware flip metering, **never apply**; the two sets of patch sets are defined separately;
  3. Only the process image is modified: the driver, system DRS, other processes, and other Veyra instances are not affected; it disappears upon exit, and the disk hash remains unchanged;
  4. Identity verification prefix: path + SHA-256 + PE identification + target byte must be completely matched to install; if not matched → do not install, fall back to 2X;
  5. Can be rolled back: session ends/switch backend/switch back to 2X/recover and read back verification when exiting; recovery fails → stop new FG session and prompt to restart;
  6. The acceptance must include a 50-series comparison: the same build as on the 50-series confirms that the patch path has not been entered, the native 3X/4X/6X remains unchanged, and the memory bytes before and after the session are consistent.
- Verification: The generated frame must carry real motion (comparison before and after midpoint correction); black screen/freeze/abnormal exit must be rolled back; offsets and kernel patches must be individually audited and archived for our Release's DLL.

### D. 30 series (native 2X, optional)

- MFG not possible: DLSS 4 snippet without sm_80/sm_86 machine code (PTX sm_89×70, PTX sm_120×31, cubin sm_89×31), PTX only forward compatible → module load failed; community evaluation redirected and abandoned due to insufficient Ampere FP16 tensor throughput.
- Optional path: transplant `dlssg_for_sm86`(MIT) Take **native 2X** (~+700–770 MiB of 4K video memory); or use FSR frame generation instead (workflow E).
- Before starting the project, you need to confirm whether you accept the introduction of another DLSSG runtime identity (Release scope change).

### E. AMD frame generation (AMD FSR Frame Generation)

- Naming clarification: **FSR 3 / FSR 4 is the super resolution version number**; frame generation is called **AMD FSR Frame Generation** (formerly known as FSR 3 Frame Generation, called Frame Interpolation in the SDK). AFMF is the AMD driver layer frame generation and is outside our scope.
- Version strategy (user: "If there is a new one, use the new one"): Prioritize **SDK 2.3.0 `AMD FSR Frame Generation 4.0.1`(ML) **; Unsupported graphics cards fall back to 3.1.x of local SDK 1.1.4; the interface displays the actual effective version.
- Access: new `FrameGenerationBackend::Fsr`, parallel to DLSS/XeSS; multiplexed `FrameBatch` / `PresentationScheduler`;Manage resources and tags according to the SDK's Swapchain contract (medium access volume).
- Realistic magnification: The official design is "1 generated frame per real frame" (2X). Whether higher magnification is supported is subject to the SDK document and actual measurement, and 4X/6X is not promised to the outside world.
- Verification: real motion (non-repeating frames), uniform rhythm within the batch, homologous image quality and latency comparison with DLSS/XeSS FG, at least one card each from NVIDIA and AMD.

### F. FSR super resolution (by graphics card)

- **AMD card**: FSR 4.1 (ML, SDK 2.3.0) + FSR 2/3.1; the official support list of FSR 4.1 is RDNA4, and RDNA3 independent graphics is also supported starting from SDK 2.3.0.
- **N card**: FSR 2 / FSR 3.1 (non-ML, compute implementation, available on all cards), as the third super resolution path to compare with DLSS/XeSS; **FSR 4.1** is not open.
- **Current status of N stuck running FSR4 (verified on 2026-09-16, conclusion: no available solution yet)**:
  - `optiscaler/OptiScaler`(11047★) README clarifies: FSR 4.X *officially RDNA4 and RDNA3 dGPUs only*;
  - Only for N cards `int3rrobang/fsr4-int8-reverse-engineering`(MIT, 0★) for **Research Preview**: Reverse INT8 path, target Turing, rewrite 11 4.1.1 kernels; offline byte consistent, end-to-end only "user visual report of one machine", readme *do not ship this*, and no AMD binaries;
  - The reason is "to be redone" rather than "unlocked": ML model + AMD packaged kernel already uses RDNA AI instructions, and changing the platform means reimplementing the kernel/quantization/scheduling.
  - **Tracking Strategy**: Included in the watch list; when a "portable, reproducible, non-research preview" implementation or official AMD cross-vendor support appears, port directly according to decision #1.

### G. Dolby (pass-through priority, decoding at all costs)

- Preliminary facts: The 23 media types on the native capture card audio side are all 2-channel PCM (no AC-3/E-AC-3/TrueHD/DTS bitstream); our code only accepts PCM now; PS5 streaming audio is Opus and has nothing to do with this workflow.
- Effect sorting: ① **Bitstream passthrough** (DD+/TrueHD is given to the amplifier as it is, true Atmos, zero loss) ② FFmpeg `eac3/ac3/truehd` Decoded to 5.1/7.1 PCM (object layer lost) ③ No software Atmos object rendering.
- Design: Device capability detection (record all subtypes) → capture side accepts compression subtypes and does not parse/decode/resample → output side WASAPI exclusive negotiation `IEC61937_DOLBY_DIGITAL_PLUS(_ATMOS)` / `_DOLBY_DIGITAL` / `_DOLBY_MLP` Wait → Fallback to decoding mode on failure; pass-through mode bypasses all DSP (volume is controlled by the amplifier); UI provides "Audio Mode: Pass-through/Decoding/Off" and displays the actual negotiated format.
- Compliance: Do not write "Supports Dolby Atmos", only "Dolby Digital+ bitstream passthrough (including Atmos)" and "Decode to 5.1/7.1 PCM".
- Verification: The bit stream needs to be passed through the capture device + Atmos amplifier (user-side hardware, the current device does not have it); the software side must first perform subtype analysis, format negotiation, and dry-run on failure fallback.

## 4. Delivery sequence and acceptance threshold

| Stage | content | threshold |
| --- | --- | --- |
| A-1 | XeSS capability query correction + patch manager + five offset audits | Offset audit script, failed injection, no UI changes |
| C-1 | 40 series pre-experiments (submit directly `multiFrameCount=2/3`, no patch written) | Determine whether the gate is "capability reporting" or "generation internal" and form a conclusion document |
| B-1 | DLSS 6X structural expansion + capability driven magnification UI | Interpolation/batch/pool/SRV expansion + upper limit injection test + 50 series real machine 6X |
| C-2 | Ada MFG Unlocked (Portable Three-Piece Set) | Real movement verification + 50 series comparison (six guarantees are verified one by one) |
| A-2 | XeSS rhythm hook + UI magnification + statistics | 2→3→4→2 continuity + overlay coexistence record |
| E-1 | Introducing AMD FSR SDK 2.3.0, connecting to 4.0.x ML frame generation (fallback to 3.1.x) | Real movement + rhythm + dual manufacturer comparison |
| F-1 | FSR super resolution (AMD 4.1 / N Card 2, 3.1) | Compare with DLSS/XeSS in the same picture; FSR4 option does not appear on N card |
| D-1 | 30 series native 2X (optional, need to authorize the runtime identity first) | To be determined after independent project establishment |
| G-1 | Dolby bitstream detection + pass-through skeleton | Device capabilities are displayed truthfully; devices without bit streams are displayed as "not supported" |
| G-2 | Dolby decoding in-depth + format negotiation + UI audio mode | FFmpeg decoder confirmation + fallback path |

Each stage is delivered according to project discipline: construction + this time related automatic/manual inspection + `docs/WORKLOG.md` Record command/result/log path/failure and repair; unexecuted items are clearly written as "not executed".

## 5. Rely on user/external to-do

1. **AMD FSR SDK 2.3.0**: Download, drop `third_party_local`, register source version and hash (new local SDK).
2. **40 series real card**: C-1/C-2 requires a 40 series card for actual testing (user feedback machine RTX 4060 will be given priority if available).
3. **Dolby Hardware**: Bit stream pass-through requires a capture device that supports bit stream output + Atmos amplifier/sound wall.
4. **Release Scope**: Whether FidelityFX runtime DLL, ML model, and another DLSSG identity enter Release, they all require separate authorization.


## 6. Appendix A: Key evidence and upstream details (check here directly during construction)

### A.1 XeSS MFG: Five upstream patches (OptiScaler, fixed commit `70676c5f`)

| code name | Location | Original instruction → modified | effect |
| --- | --- | --- | --- |
| U1 | `0x20DA4F` | `jne → jmp` | Frame number parsing no longer falls back 2X due to "XeLL too old for MFG" |
| U2 | `0x1A5DE4` | `je → jmp` | `Settings::mfgAllowed()` Hengzhen, prevent model 17/18 downgrade |
| U3 | `0x1A517D` | `mov ebx,3 → N` | Raise the default frame interpolation limit |
| U4 | `0x1A45C2` | `mov [rdi+0x16c],1 → N` | The provider no longer pins the override value to 1 when it is determined to be unavailable |
| U5 | `0x20973B` | `mov eax,1 → N` | let `xefgSwapChainGetProperties` Report the true upper limit |

Another rhythm hook is needed: redirect `0x25C0` the present thunk (upstream `XeFGPacing.h`), press each generated frame in burst `duration/multiplier` Spread out; otherwise >2X will be in a string out of order.

### A.2 Series 40 DLSS MFG: Upstream mechanism details

- `NVSDK_NGX_GetGPUArchitecture` Hardcoded minimum architecture `mov eax,0x190`(Ada, 40 series can pass it).
- `DLSSGInstanceManager::PopulateParameters` Use the NVAPI schema id with `0x1b0`(Blackwell) comparison determines whether the reported maximum number of spawned frames is 5 or 1; the second comparison of the same constant drives the real spawning capabilities - both must be changed.
- **NGX verifies snippet's Authenticode signature when loading**: Changing bytes on the disk will cause frame generation to disappear, and only memory patching is possible.
- Compiled to death in kernel `0.5` Mixing weights → 4X will produce three frames with the same midpoint; must rewrite PTX weights and resend fatbin (upstream `TemporalFix`). 
- Ada has no hardware flip metering and must be forced `ForceFlipMeteringOff`(Software rollback).
- Evidence that the 30 series is not feasible: the fatbin of DLSS 4 snippet only has PTX sm_89 ×70, PTX sm_120 ×31, cubin sm_89 ×31, and no sm_80/sm_86.
- Community Project Quick Facts:`dashdogy/RTX40MFG-Unlock`(MIT, 923★, up to 6x + Dynamic),`ImDreamt/MFGAdaUnlock-RenoDx`(MIT, 57★, memory patch + midpoint correction),`ShyVortex/dlss-unlocked` (MIT, 474★), `Nukem9/dlssg-to-fsr3`(4985★, 20/30 series replacement route),`sdli1995/dlssg_for_sm86`(30 series native 2X).

### A.3 Local measured evidence (read-only certificate during writing plan)

- The window title in capture card mode used to be a 776 string:`Veyra — capture2:…`(Already provided by `cd3e829` The fix, not relevant to this article, is documented here to avoid confusion).
- `MultiFrameCountMax`: RTX 5070 = **5** (6X available); RTX 4060 = **1** (2X); 4 more NGX records are 0 (query failed/non-NVIDIA path).
- `libxess_fg.dll`:1.3.1.78 / 22,957,432 bytes / SHA-256 `EC5E0C65E075570C6EDE72618BB666D0BE0C2E10B2EA9762C0FE8CB8E375AB27`; 115 entries in our diary `maxInterpolations=1` All are the results of "passing 1 and reading back", not the real upper limit.
- capture card audio: all 23 media types `subtype=0x00000001`(PCM), up to 2 channels, 8k–96k, without any Dolby/DTS bitstream type.

### A.4 The location of the local code we need to change (construction index)

| Location | status quo | plan |
| --- | --- | --- |
| `src/gfx/XessPresenter.cpp:82` | `init.maxInterpolatedFrames=1` Write to death | Set according to the request magnification, and use the simple version API to check the real upper limit |
| `src/gfx/XessPresenter.cpp:60-70` | not loaded `xefgSwapChainSetNumInterpolatedFrames` | Load and call when magnification changes |
| `src/ngx/DlssFgBackend.cpp:227` | `multiFrameCount>3` reject | relax to `min(max,5)` |
| `src/pipeline/EnhanceGraph.cpp:395` | `fgMultiplier>4` reject | Relax to 6 and verify based on capabilities |
| `include/veyra/pipeline/FrameBatch.h` | `std::array<BatchFrame,4>`, `interpolate` ban `n>4` | Expand to 6 |
| `include/veyra/pipeline/EnhanceGraph.h:325` | `generatedLeases_[6]`(3 photos per parity) | Expand to 10 (5 cards per parity) |
| `src/engine/VideoPresenter.cpp:17` | 8 SRV piles (2 real + 6 gen) | Expand to 12 |
| `apps/veyra/SettingsWindow.cpp:66/94/118` | XeSS rate limit 2, DLSS limit 4 | Dynamically give according to ability Close/2X/3X/4X/6X |
| `include/veyra/engine/EnhancementSettings.h` | `multiplier` 1..4 | 1..6 + default v11 migration |

## 7. Make it clear that there is no commitment

- It does not promise that the image quality/latency after unlocking will be better than 2X; it does not promise that all 40 series/other cards can achieve 6X.
- Series 30 and earlier do not commit to DLSS multiframes (missing kernel is a hard fact).
- N Cards do not commit to FSR 4.1 (no implementation is currently available).
- There is no promise that the FSR frame generation can reach 4X/6X (the official design is 2X, and the magnification is subject to the upper limit of the actual measurement).
- Atmos is not promised on the current capture card (bitstreaming is not provided by the hardware).
