# Frame Generation / FSR / Dolby: Construction Status (2026-09-16)

For manual acceptance/continuation of construction. ** Merged into main(merge `24e7de7`); not pushed or published. **

- Save point (main):`693db07`, tag `checkpoint/pre-framegen-fsr-dolby-2026-09-16`
- Construction branch:`codex/framegen-fsr-dolby-20260916`
- Branch submission (key node):`35dd632` (DLSS 6X)→ `4124a9d` (XeSS MFG)→ `ef0fb50`(FSR probe)→ `27656a6`(FSR frame generation access)→ `950f46d`(FSR super resolution) → `9179449`/`aa168ab`(40 series unlocked)→ `4154733`/`3dd5add`(30 series unlocked)→ `ef016ba`(A-2 rhythm hook) → `56bb0f6`/`275c3f2`(Dolby decode/pass-through) → `015f8a4`(PS5+RGB24 fixed) → `d5f7383`. For a complete list see `git log`. 
- delivery short test: This branch passed 23/23 multiple times (early `89286afb…`/`c6b3294d…`/`9951994f…`, see the id later. `docs/WORKLOG.md`); branch tip latest `45aefe5dcbdc44f79ecba8167b83f1f0`, both in `logs/delivery/` Down
- plan:`docs/FRAMEGEN_FSR_DOLBY_PLAN_2026-09-16.md`
- Merged Archives: Former `checkpoint/pre-merge-framegen-20260916` (main `87ad4cd`), branch tip `checkpoint/framegen-fsr-dolby-branch-tip-20260916` (`ad7442d`),back `checkpoint/merged-framegen-20260916`

## 1. Completed and measured (can be directly accepted)

### 1. DLSS 6X (50 series native, B workflow)

- Change: Generate frame pool 3→5/parity (`kGeneratedPoolSlots=10`), `FrameBatch` 4→6, `interpolate` Upper limit 6, present SRV heap 8→12, DLSSG backend `multiFrameCount` Upper limit 3→5,`validate()` 1..6; Added **ability driven magnification**: UI according to runtime `MultiFrameCountMax` Only close /2X/3X/4X/6X, requests exceeding the upper limit will be `requestSettings` Explicitly reject and retain the original value. When the backend fails, **downgrade according to the upper limit and prompt** (no longer turn off the entire frame generation).
- Actual measurement (RTX 5070 / 616.56 / DLSSG 310.7.0.0):
  - `--fg-multiplier 6`: `FG capability available=true multiFrameMax=5`, `fg=1`, **445 real frames / 2215 generated frames** (5 frames per frame), exit 0.
  - Analog 40 series upper limit (`VEYRA_TEST_FG_MULTIFRAME_MAX=1`): `requested multiplier 4 exceeds GPU capability maxGeneratedFrames=1; applying 2X with frame generation kept`, 312 real frames / 310 generated frames, exit 0.
- test:`veyra_ui_contract_tests` PASS; `veyra_repair_contract_tests` 146 items 0 failed (added 5X/6X legal, 7X rejected);`veyra_repair_preset_tests` 48 sets of PASS;`scripts/gates/delivery.ps1` 23/23 PASS, 48.9 seconds (`logs/delivery/89286afbb28d4785925ae3772e0409c4`), EXE SHA256 `9B8EA46AECF7A95E99472B7A31D60F9B5B9D8008D7B6BE0966C261095FDD0263`. 

### 2. XeSS MFG unlocking (A workflow, 2X/3X/4X)

- Change: Added `include/veyra/gfx/XessMfgUnlock.h` + `src/gfx/XessMfgUnlock.cpp`, port OptiScaler (GPL-3.0,`70676c5f`)'s **five-byte patch** (U1–U5): only improves the in-process mapping and does not change the disk; verify the module identity (size + SHA-256 + PE TimeDateStamp/SizeOfImage) and each original byte before patching; verify all locations before writing, read back for verification after writing, and roll back if failed; **restore the original bytes** after the XeFG/XeLL context is destroyed.`XessPresenter` Loading now `xefgSwapChainGetProperties` / `xefgSwapChainSetNumInterpolatedFrames`, query the real upper limit and settings `init.maxInterpolatedFrames` and calls the setter; the UI only gives XeSS 3X/4X if "an audit version of the runtime exists or the session has been reported >2X".
- DLL audit (natively packaged) `runtime_local/intel/experimental/libxess_fg.dll`): 1.3.1.78 / 22,957,432 bytes / `EC5E0C65…AB27`; TimeDateStamp `0x69CB0F4D`, SizeOfImage `0x015ED000`;**U1–U5 all five raw bytes match**.
- Actual measurement (RTX 5070):`--fg-xess --fg-multiplier 4` → `maxInterpolatedFrames=3 unlockApplied=true => maxMultiplier=4`, `framesPresented=4`(4 frames per real frame), **563 real frames / 1677 generated frames**, exit 0, on exit `unlock rolled back 5/5 patch(es)`. 
- Attribution:`THIRD_PARTY_NOTICES.md` Structural references to OptiScaler (with fixed commits) and the Magpie fork have been registered under GPLv3 obligations.

### 3. Dolby bit stream capability detection (G-1)

- `CaptureCardSource` Compressed audio subtypes (AC-3 / E-AC-3(DD+) / DD+ Atmos / TrueHD-MLP / DTS series) are now classified and a per-device summary row is output.
- Actual measurement (refer to capture card USB3 Digital Audio):`device bitstream types=0 [none] pcmTypes=15` -- **This card does not provide any Dolby/DTS bitstream at the hardware layer**, so "support Atmos" is not accessible on the current device; to work with bitstream passthrough, you must first change to a capture device that supports bitstream (or switch to an HDMI passthrough link).

### 4. 40 series MFG front experimental switch (C-1)

- `VEYRA_TEST_FG_FORCE_MULTIPLIER=1`(Only for testing, the UI is not reachable): Bypass the rejection of "The request ratio exceeds the upper limit of the report", so that the 40 series machine can directly request 3X/4X, and observe whether the runtime library **really generates frames**, **duplicates frames**, or **black screen/fails**.
- Usage (on 4060 feedback machine):

```powershell
$env:VEYRA_TEST_FG_FORCE_MULTIPLIER='1'
.\veyra.exe --fg-multiplier 4 --smoke-seconds 15 <a local video>
# Look at the log: requested MFG multiplier unsupported / test-only FG multiplier forced above capability
# And [app] smoke frames=... generated=... and whether the picture is really smoother (repeated frames = double the number but no increase in motion)
```

### 5. AMD FSR frame generation access (E workflow, **completed and tested**)

The complete design, API sequence, failure modes and command list can be found in [AMD FSR Frame Generation Access Record](FSR_FRAMEGEN_INTEGRATION_2026-09-16.md). 

- New `FsrFgPresenter`: FidelityFX loader + proxy swap chain context + frame generation context +
  Per-frame prepare/configure/ frame interpolation dispatch + provider present callback (synthetic vs. real/generated frame count).
- `PresentSink`/`VideoPresenter`/`EnhanceGraph`/`EngineController`/Settings UI/Default schema v13 all access,
  command line switches `--fg-fsr`;Exports are explicitly rejected as in XeSS (exchange chain frame interpolation without encoder output contract).
- **Actual measurement (RTX 5070 / Provider 3.1.6+3.1.7)**:
  - 1080p: 226 real frames / **222 generated frames**, exit 0 (`logs/fsr/smoke-fsr-final.log`); 
  - 4K rendering (render 3840×2160 → display 1280×712): 559 real / **555 generated**, exit 0 (`logs/fsr/smoke-fsr-4k.log`); 
  - Set up transaction to continue frame generation after rebuilding:`using the retained AMD proxy swapchain`, exit 0 (`logs/fsr/smoke-fsr-rebuild2.log`); 
  - Regression: DLSS 6X 875 builds/177 true, XeSS 4X 639 builds/217 true, both exit 0;
  - `scripts/gates/delivery.ps1` PASS (`logs/delivery/4f387d93def9440f8fa9f7efe92d6bd3/result.json`). 
- **The upper limit is measured to be 2X**: When requesting 2 or 3 generated frames, the present callback still only receives 1 frame per real frame
   (`logs/fsr/probe-3x-20260916.log`, `probe-4x-20260916.log`). The engine and presets accordingly set the FSR magnification threshold to 2X,
  Exceed is rejected instead of "marked 4X but actually 2X".
- **Generate frames with real motion (E-1 threshold)**: Probe `motion` mode makes the white square move 40 pixels per frame, and reading back the frame interpolation target gets
  Center of box 1041.5, theoretical midpoint 1040.0 (real frame 1060, previous frame 1020) → not a duplicate frame nor an extrapolation frame
   (`logs/fsr/probe-motion.log`). The average submission interval of the same probe is 9.52ms, the maximum is 15.57ms, and <5ms is only 3/47.
   There are no bursts of bursts (provider submission rhythm, non-screen scan actual measurement).
- **Known constraints (tested)**: The provider is `ffxDestroyContext` If the real DXGI swap chain is not released, the same HWND cannot build another swap chain.
  The proxy swap chain therefore persists for the lifetime of the window (see Access Records section 4 for details).
- **Not verified**: FSR frame generation under AMD graphics card actual machine, HDR10 output, capture card real-time input; FSR 4.0.1 ML provider is not enumerated on this machine.

### 6. AMD FSR probe (E/F pre-evidence, submitted `ef0fb50`)

`tools/fsr_probe`(CMake target `veyra_fsr_probe`) loads the signed loader DLL of AMD FSR SDK 2.3.0, enumerates providers on a real D3D12 device and creates a frame generation proxy swap chain. Native NVIDIA RTX 5070 actual measurement results:

- `framegen-swapchain` 3.1.7, `framegen` 3.1.6 is enumerated to (the same version variant with real device);
- **`CreateContext(framegen swapchain for hwnd) = OK`** (returns non-empty context and proxy exchange chain),`DestroyContext = OK`; 
- 4.0.1(ML) **not enumerated** under these desc types - consistent with binning assumption of "4.x for AMD Support List", needs to be retested on AMD cards;
- Implementation constraints: The loader only discovers the provider when the directory where the DLL is located can be searched (the working directory is switched to `signedbin` only succeed; only `LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR` will get `NO_PROVIDER`/`ERROR_UNKNOWN_DESCTYPE`). Player integration must explicitly add the AMD DLL directory to the load search path.

Meaning: **FSR frame generation 3.1.x backend works on NVIDIA, API path verified with native evidence**; 4.0.x ML and other AMD cards verified. For detailed identity and calling sequence, please see [AMD FSR SDK 2.3.0 local implementation record](AMD_FSR_SDK_2.3.0_LOCAL.md). 

## 2. Not completed (need to make a decision tomorrow morning or continue construction)

| item | state | Description/Next step |
| --- | --- | --- |
| XeSS rhythm hook (A-2) | **Has been transplanted and tested (`9dd…`: See submission record)** | present thunk `0x25C0` Takeover + Provider Scheduler `0x21EE30`, only in >2X installation, exit rollback. 4K/30fps material 4X actual measurement:`refused=0`, the same burst internal spacing mean≈**8.303ms** (target 33.33/4=8.33ms), min≈8.14ms, max≈8.42ms, 339 real / 1005 generated, exit 0; 4X no scheduling occurs at all in the comparison with hook turned off. **UNPORTED**: Upstream timestamp/deadline layer and wall clock fallback. By the way, the bug of XeSS 2X silently returning to native rendering has been fixed (now 280 real / 276 generated) |
| Series 40 DLSS MFG Unlocked (C-2 Full Version) | **Achieved (`9179449` First edition + completed on 2026-09-16)** | Two MIT upstream merged ports:`ImDreamt/MFGAdaUnlock-RenoDx` two places `0x1b0` Architecture comparison rewrite, PTX midpoint correction (104 0.5 replacements + fatbin truncation to force JIT), 8 `dlfg_kernel` slot redirection;`dashdogy/RTX40MFG-Unlock` v1.3.3 count/index validator patch (v1.3.3 fixes the "stuck 2x" mechanism) + three-segment SHA-256 identity chain (source fatbin `5A8E0284…` → PTX `46C05996…` → **Rebuild fatbin `19FB3CD5…` Bit-by-bit consistent with upstream**) + sm120/sm89 field check. Rebuild fatbin hash as release gate: reject and rollback if inconsistent. This machine has passed all three scenarios: original apply/readBack/restored=1/1/1; tampering with fatbin 1 byte → clean rejection + complete rollback (also fixes the crash bug of writing read-only pages in the original rollback path); tampering with gate mode → preflight rejection. Series 50 6X paths are not affected (Ada exclusive gating). **Behavior not verified**: Whether 3X/4X/6X actually produces motion frames, Ada lacks hardware flip metering, whether it freezes, a 40 series real machine is required |
| Series 30 native DLSS-G (Route A) | **Achieved (2026-09-16,`4154733` + `3dd5add`)** | Start work with user authorization. Measured parsing of 310.7 of 69 fatbins (25 registry + 38 network + 6 auxiliary) with 200 pointer slots + 44 lea references; all rebuilt as sm_86 single-entry PTX (rejecting Ada/Blackwell proprietary constructs), temporal midpoint correction, ±1.25 GiB reachable allocation, private CUDA context prevalidation (native) `preflight=69/69`), 200+44+2 full release and rollback; architecture gate 0x1b0→0x170. Product access: Automatically applied before FG query (RTX 30 window only). When the provider reports that it is unavailable, it will be graced by the audit upper limit. probe full cycle `applied=1 readBack=1 restored=1`; delivery `548a606d…` PASS. **Unverified**: 30 series actual machine behavior (extra gate, quality, performance, stability), dashdogy self-described this route as "very early and experimental" |
| Series 30 FSR Alternative (B) | reserve | Veyra comes with AMD FidelityFX frame generation as an out-of-the-box path on the 30 series (AMD’s official FSR3 FG supports RTX 30+). **Not verified**: 30 series actual machine |
| FSR frame generation (E) | **Completed and tested (2X)** | See §1.5 above with [Access Record](FSR_FRAMEGEN_INTEGRATION_2026-09-16.md);4.0.1 ML requires AMD card retesting |
| FSR super resolution (F) | **Connected and tested (3.1.x)** | New branch in the SR stage in the figure + `videoSrQuality=5` Gear level; player 205–226 times dispatch 0 failed, AMD optical flow shape exit 0, same frame comparison average absolute difference 0.31/255; ** Relative image quality is slightly soft (gradient energy ratio 0.888) truthfully recorded**; 4.x ML requires AMD actual machine. See [FSR super resolution access record](../plans/FSR_UPSCALING_PLAN_2026-09-16.md) |
| Dolby pass-through/decoding (G-2) | **Decoding the bottom line has been implemented and verified locally (`56bb0f6`)** | FFmpeg decodes AC-3/E-AC-3 (including DD+ Atmos carrier)/DTS/DTS-HD, IEC 61937 de-frame; when no PCM is available, the capture end passes through the bit stream according to priority and decodes into the existing 5.1 pipeline. 6-channel and amplitude mapping verified natively with real AC-3/E-AC-3 bitstream. **Unverified**: Real bitstream capture card negotiation (native device does not provide bitstream), TrueHD/DTS-HD no real material |

### A-2 rhythm hook: completed preparation and survey conclusion

This round has implemented the detour infrastructure and verified it with single testing:

- New `include/veyra/ThunkHook.h` + `src/base/ThunkHook.cpp`: Oriented to "five-byte `E9 rel32` + 0xCC fills "jump thunk as a function-level hook. It will verify the thunk shape (non-thunk will be rejected directly, no guessing), allocate a page within the target ±2GB to put two absolute jump stubs (trampoline points back to the original target, entry points to the replacement function), read back the verification after patching, and restore according to the original bytes when removed. The replacement function can be at any address (not restricted by rel32).
- Single test (`veyra_repair_contract_tests`, now 154 items with 0 failures) coverage: thunk reaches the original function, hook is installed, replacement function is executed and forwarded by trampoline, restored after removal, non-thunk target is rejected.

upstream `XeFGPacing.h`(OptiScaler fixed commit `70676c5f`) has been surveyed and ready for direct transplantation in the next round:

| item | value |
| --- | --- |
| Present thunk | RVA `0x25C0` (`jmp 0x21F730`, followed by 11 bytes of 0xCC padding, which can be `ThunkHook` take over) |
| native present target | RVA `0x21F730` |
| Scheduling thunk | RVA `0x3100` (→ `0x21EE30`) |
| Calculate points every frame interval | RVA `0x220254` (`count=[r8+8]`, `div rcx`, result storage `r12`) |
| burst loop / last frame call | RVA `0x2202E8`(inside the loop);`0x220462`(Last frame, arg7=0, entry `0x220467`) |
| Current limiting block trigger conditions | RVA `0x220317`: `[rsi+0x340]!=0`, `[r8+8]>2`, `[r8+0x28]==0` |
| context offset | `LimiterEnabled=0x340`, `SchedEnable=0x341`, `BurstGate=0xC0`, `Ring=0x168`, `BurstLimiterField=0x28` |
| ring snapshot function | RVA `0x224CF0`(through `0x4DA0` call; call point `0x22023D..0x22024B`) |
| Upstream implementation key points | Need to reconstruct the parameters of present call (upstream uses 1500 byte helper `0x3F570`); global timing variables need to be managed according to context; hook callbacks must not throw exceptions or enlarge the allocation/synchronization log |

Conclusion (late update on 2026-09-16): The hook body has been transplanted according to the above coordinates and measured (`ef016ba`), 4X is the same as burst spacing mean 8.303ms, refused=0; the results are shown in §2 A-2 line above `docs/WORKLOG.md`. 

## 3. Acceptance Checklist (recommended order, updated late on 2026-09-16)

0. `git log --oneline -12` Confirm that the work has been merged in `main` (merge `24e7de7`, including all submissions of this branch); not pushed or released.
   Build `cmd.exe /c out\build\veyra-build-x64-release.cmd` exit 0; delivery short test PASS of branch tip (`logs/delivery/45aefe5dcbdc44f79ecba8167b83f1f0/result.json`). 
   EXE hash drifts with PE timestamp (no `/Brepro`), are not frozen here; final build/gate numbers end with `docs/WORKLOG.md` The top entry prevails.
   40 series unlocking and acceptance: running on 40 series machine `veyra.exe --fg-multiplier 4 --smoke-seconds 15 <video>`, 
   Expected `[ada-mfg] ... unlock applied=1 gates=2 descriptors=8 kernel=1` and `multiFrameMax=5`; 
   Dolby Acceptance: Run capture on a capture card that supports bitstream, and expect `capture-audio-bitstream` OK
   (Through `passthrough to receiver kind=...`, or decode back to PCM and display "Bitstream decoded to N channels").
1. **AMD FSR frame generation**:`out\build\audio-continuity-repair-20260915\veyra.exe --fg-fsr --smoke-seconds 10 <video>`, 
   Expect the log to appear `[fsr-fg] provider=3.1.6` and `using the retained AMD proxy swapchain`, end
   `generated ≈ frames`(2X) and exit 0; check whether "frame generation mode" appears in the settings `AMD FSR Frame Generation · 2X`. 
   Last live run: 284 real / 280 generated (`logs/fsr/smoke-fsr-final2.log`). 
2. DLSS 6X: `out\build\audio-continuity-repair-20260915\veyra.exe --fg-multiplier 6 --smoke-seconds 10 loop\local\fixed_clips\test_av_1080p.mp4`, read the log `maxMultiplier=6` and `generated ≈ 5×frames`;The frame generation drop-down should appear in the UI `6X · Five in-between frames`. 
3. XeSS 4X: `--fg-xess --fg-multiplier 4 --smoke-seconds 10 <video>`,look `unlock applied`, `framesPresented=4`, `pacing installed`, when exiting `rolled back 5/5`;Rhythm hook has been ported (`ef016ba`, § 2): 4K/30fps 4X, the actual measurement is the same as the burst spacing, mean 8.303ms, refused=0; please manually judge whether the look and feel is uniform.
4. 40 series: use `final-40x6x` The packaged EXE runs directly on the 4060 `--fg-multiplier 4`(or 6), confirm `[ada-mfg]` unlock line with true out-of-frame; no longer needed `VEYRA_TEST_FG_FORCE_MULTIPLIER`. 30 series `final-30x86` Series bags, see `[ampere-mfg]` Line and true out-of-frame.
5. Dolby: use `--smoke-seconds 10 <capture2:...>` Run once to confirm `capture-audio-bitstream` OK; the through path should appear `passthrough to receiver kind=...`, the fallback path should show the number of decoded channels.

## 4. Boundary Statement

- Merged main(merge `24e7de7`, tag `checkpoint/merged-framegen-20260916`); not pushed to the remote end; not published.
- on disk `libxess_fg.dll` Unmodified (the hash is consistent with the audit value); all runtime modifications are only in the process memory and will be restored upon exit.
- The delivery short test on the isolated branch passed on 23/23, but the **actual card 40 series, XeSS rhythm, FSR, and Dolby passthrough have not been verified** and are not described as completed capabilities to the outside world.
