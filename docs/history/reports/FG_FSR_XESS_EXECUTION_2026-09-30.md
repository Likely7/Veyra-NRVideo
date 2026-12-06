# XeSS / FSR 3.1 / FSR 4 frame generation implementation plan (2026-09-30)

## Authorization, baselines and boundaries

User authorization for this round: "Okay, let's start troubleshooting and repairing, and add FSR3 FSR4 write execution plan." This round of implementation begins, overriding the history freeze of the UI/bridge/settings/graph/FG/Present contacts required for these features. The PS5 connection has been restored by user confirmation and is not included in this round of failures.

- Workspace:`E:/项目/Veyra/worktrees/p0-p1-r53-20260927`;branch:`codex/fg-fsr-xess-20260930`; Git starting point:`53a2d31c6b34f74b7b6d2953ee2caaec63d44e1d`. 
- File-by-file preservation of changes made by the user:`E:/项目/Veyra/archives/fg-fsr-xess-20260930-start/source/`, 169 modified or untracked files; save original differences and status. Do not copy SDK/runtime/build project.
- Immutable scope baseline: same directory `scope-baseline.json`, 1091 file hashes, SHA256 `c871f25fe503e30aeae3f63234c920a7574edf65da8d1643ec29e94b173d8a11`. The extended range saves the baseline without changing the original hash.
- This round does not modify the old desktop checkout, original beta, main, old Win32 UI, NR/SR algorithm, capture/decoding/audio clock. No commit / tag / merge / push / Release / authorization to send messages on behalf of others, and no sub-Agents are sent.
- Maximum 300 seconds for each test and 900 seconds for builds. The same failure can be repaired with evidence at most twice; no new evidence for 20 minutes stops the path and leaves the status.

## Confirmed facts and undecided issues

| question | current evidence | deal with |
| --- | --- | --- |
| QML does not have FSR FG entry | bridge only recognizes `dlss` / `xess`, list and node selectors also only have two items | Added independent FSR 3.1 / FSR 4 items, the settings are consistent with the default round trip |
| FSR requires rebuilding the player after exiting | `PresentSink` The FSR proxy is retained, but the XeSS branch clears the swap chain and takes the creation path; old tests also have evidence that the HWND cannot be rebuilt after the FSR proxy is destroyed | Prioritize verification of SDK independent output path, FSR no longer takes over HWND; no secondary monitor, second video window or hidden presentation window is created |
| AMD users XeSS only 2× | The graphics card model, client version, failure mode, and user log are missing; the current provider identity and five unlock offsets are consistent with the existing port. | Separate UI Caps, Module Identity, Patch Transactions, SDK Create/Init/SetNum, Real SDK Generation Report; No Blame on AMD First |
| FSR initialization log may report wrong version | Modern code treats the first item of the version enumeration as the selected version, creating an unfixed algorithm version | Query the version ID, explicitly select 3.1 or 4.0, and then query the actual provider after creation; the 3.1 fallback must not be marked as FSR 4 |
| FSR 4 Enter Contract Gap | Now prepare is earlier than configure; camera basis vectors are all zero; transfer is hard-coded to sRGB | Press Configure → PrepareV2 → Generate; stabilize the virtual camera base; declare SDR / scRGB / PQ respectively. Video estimation guidance does not pretend to be native game input |

FSR 3.1 is an API/hardware compliant cross-vendor path, first batch 2×. FSR 4 ML FG Official Windows support for RX 9000; cannot be said to be supported by all AMD cards. XeSS non-Intel official is 2×, Veyra 3×/4× is an in-process experimental unlock with fixed identity. NVIDIA FSR 4 ML FG has no verified mature Windows implementation and is not supported in this round. FSR super resolution and FSR frame generation are counted separately.

## Implementation sequence and threshold

1. **Archiving and fault baselines. ** Save source code, branches, component identities, original beta hashes; review existing FSR / XeSS contacts. Establish this round of isolation logs and test configurations without using user configuration.
2. **Independent FSR GPU output verification. ** Following the AMD SDK API, use `FFX_FRAMEGENERATION_FLAG_NO_SWAPCHAIN_CONTEXT_NOTIFY`, the caller provides command list and output texture; mandatory 3.1 provider, verifies intermediate frames with real motion map and readback. Read back only for testing. If the interface fails, keep the log and re-evaluate the specific alternative contacts, and do not use black frames or return codes as a substitute for output acceptance.
3. **Access to shared processing diagram. ** FSR 3.1/4 reuse existing A/B history, bounded FrameBatch, GPU fence, generated texture lease and PresentationScheduler. Only an intermediate frame is generated; reset seed does not effectively generate frames; subtitles/OSD are still after FG. No new play loops are added, no fences such as passing the CPU are not passed one by one, and no audio or source PTS are changed.
4. **FSR version and entry. ** Retain the serialized enum value and add FSR 4 request; FSR 3.1 is forced to correspond to the provider ID, and FSR 4 is only started when the provider is actually available. On failure, restore the previous set of settings and clarify the reason, and do not silently claim that ML takes effect. The default format needs to be able to express the new value, while the old version remains readable.
5. **XeSS 4× troubleshooting and fixing. ** Fix the actual discovered cap/transaction/initialization issues; logs include graphics card/driver, request ratio, provider identity, unlock and pacing installation status, and SDK actual cap/status. 2× does not apply patch; 3×/4× does not change disk DLL. Keep playing after failure and give a diagnosable error.
6. **Real switching and regression. ** Same process and video HWND continuous switching off / FSR 3.1 / XeSS 2× / XeSS 4× / DLSS 2×; records identity, PTS, valid generation number, resources and failure code. Override pause-resume, seek, zoom/resize, node/list, preset save-restore, runtime missing/unsupported rollback, and DLSS legacy behavior.
7. **Delivery status. ** Report code, build, actual testing and untested cards; give this round of candidate paths and the only remaining threshold, do not change the original beta, and will not release.

## Acceptance definition

- FSR 3.1: The selected provider is actually called, the motion output exists and is not a black image/original frame is copied, and the mark is not valid until the GPU completes; intermediate PTS is generated and submitted through the existing rendering path.
- Hot switch: Same PID / HWND, no restart, no additional monitor, no new hidden video window; original frame continues to advance; failed request atomic recovery, no continuous black screen.
- XeSS: 2× / 3× / 4× visible and submittable; SDK generated reports match the request. AMD user-specific failures can only be said to have been located if there is corresponding evidence for the same model or its logs.
- FSR 4: Provider selection and unsupported negative examples are verified locally; the actual output, color, performance and continuous switching of RX 9000 must be accepted by the actual card. If the card is missing, it will not be forged and passed, and the FSR 3.1 results of the RTX 5070 will not be applied to the ML FG.
- submitted FPS / provider report only represents software submission or SDK report, and does not represent panel scan frame number or screen end-to-end latency.
- At the end, the scope baseline and the original beta hash are checked file by file; the new SDK/runtime/model does not enter source code version control.

## Fixed sources and licenses

- AMD FidelityFX SDK 2.3.0: `GPUOpen-LibrariesAndSDKs/FidelityFX-SDK`, fixed commit `60f4ea81909200d8542eca14dccb2628b763a9a3`. Key interfaces:`ffx_framegeneration.h`;Independent configure contract:`framegeneration/fsr3/internal/ffx_provider_fsr3framegeneration.cpp`. MIT/SDK comes with license, notices reserved. Reuse API with existing adapters without rewriting AMD algorithms.
- Existing XeSS unlocked ports:`Coldwood1026/OptiScalerDp4aUnlock` Original fixed commit `70676c5f`(original OptiScaler name), GPL-3.0; this round of comparison upstream `9eea95bba9fda7121f214d2eba358423be598d7e` of five offsets. Inherit the fixed runtime identity and transaction rollback; modify the itemized record `THIRD_PARTY_NOTICES.md`. 
- Auxiliary reference for version selection: OptiScaler `45a2001303ddff632e279f77aef85ceede5832cb`, GPL-3.0, `FSRFG_Dx12.cpp` The version ID of the /Configure-before-Prepare API to use. If you copy specific source code, you must add attribution.
- Official documentation: [AMD FSR SDK](https://gpuopen.com/amd-fsr-sdk/), [FSR ML Frame Interpolation](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/blob/60f4ea81909200d8542eca14dccb2628b763a9a3/Kits/FidelityFX/docs/techniques/frame-interpolation-ml.md), [Intel XeSS FG](https://github.com/intel/xess/blob/main/doc/xess_fg_developer_guide_english.md). 

## Products of this round

unified prefix `fg-fsr-xess-20260930`: `E:/项目/Veyra/build/`, `tests/`, `logs/`, `tmp/`, `archives/`. Candidates belong to local verification and are not covered `test-packages/2.0.0beta`. TEMP / TMP is only configured for this wheel process.

## Execution record

### Current delivery

2026-09-30: The local construction, construction and targeted acceptance of items 1–6 have been completed; item 7 records this round of candidates. FSR 3.1 hotswap fix is already live. The entry, settings, provider selection and rollback of FSR 4 ML have been implemented, **RX 9000 actual generation has not been verified**; the XeSS 2× restriction of the AMD reporter has not obtained its model/log, and it cannot be said that the root cause of the user has been located.

- Candidates:`E:/项目/Veyra/tests/fg-fsr-xess-20260930/candidate/veyra_qml_ui.exe`, SHA256 `25439d59af47813b7fadad7b4e3b3c839acc7531414a8613d9d86f6730b7d8a8`. 
- Build:`E:/项目/Veyra/build/fg-fsr-xess-20260930`, VS 2022 / MSVC 14.44 / C++20 / Release / Qt 6.8.3; FFmpeg will be used `C:/veyra-deps/ffmpeg-ps5-dav1d-installed` Patch version of the PS5 slice.
- This is a test staging that relies on the local approved runtime path, including test programs; it is not a new portable package and does not cover Claude's `2.0.0beta`. 
- Final incremental source code and list:`E:/项目/Veyra/archives/fg-fsr-xess-20260930-final/`;Review of candidate status and protection items:`E:/项目/Veyra/logs/fg-fsr-xess-20260930/final-audit.json`. 

### Implementation and actual bug fixes

1. `FsrFgPresenter` Changed to an independent effect context, without HWND / swapchain context; the shared graph generates textures, and continues to use bounded FrameBatch / slot lease / GPU consumer fence / rendering scheduling. delete `PresentSink` Old FSR retained proxy contact. The same video window is switched normally without creating a secondary monitor, a second video window or a hidden video window.
2. FSR explicitly enumerates and locks the algorithm ID, and checks the real provider after creation; returns natively `3.1.6` / `0xF600000000C01006`. FSR 4 Request Requirements `4.0.*` ML provider, reject if no match, do not mark 3.1 as FSR 4. Configure → PrepareV2 → Generate sequence, stable virtual camera base and input transfer are connected; video estimation depth / motion preserves experimental boundaries.
3. `Fsr4 = 3` Keep existing enum values, lists/nodes each have four entries; FSR 3.1 / 4 are limited to 2×. Provider text, node label, and running status bar display FSR/DLSS separately. Legacy preset writes v25 when necessary; old format is readable; preset library and two-mode session save/reopen pass.
4. The investigation found that the preset library only verifies the node chain, and illegal FSR 4× can write presets. Now verify the FG backend / multiplier combination. If rejected, keep the file transaction as it is; the real failure case will pass after being repaired.
5. XeSS fixes the undefined behavior of the mismatch log using two temporary string iterators, and adds unlock specific results; it follows the five audited in-process patches and does not modify the disk DLL. QML provides 2 / 3 / 4× based on selected backend/audited components/actual SDK caps, node draft consistent with list configuration.
6. The first recurrence of real UI acceptance: FSR 3.1 has been restored after the engine rejected FSR 4, but the pending settings and selectors of the facade are still FSR 4. Now `requestSettings` Return the exact revision within the same lock, the facade only restores the FG field when the request is rejected; the bridge synchronizes the FG status of the two modes, and other fields to be applied are retained. After the repair, retest the UI and restart the defaults and pass.
7. Export follows the original non-DLSS FG replacement behavior;`VideoExportJob` Only incorporates new FSR 4 enum into the same existing checks, does not claim support for FSR 3.1/4 offline frame generation export. There are no changes to NR/SR algorithms, audio clocks, capture, decoding, old Win32 or shaders this round.

### Actual measurement results

This machine is RTX 5070 (driver `32.0.16.1656`) and AMD Radeon(TM) Graphics (`32.0.21043.5001`). AMD core graphics validation cannot be extrapolated to pass for all Radeon or RX 9000; the machine has a virtual display device, but it is not used as an FSR repair point this round.

| verify | final result | Evidence catalog (unified in `E:/项目/Veyra/logs/fg-fsr-xess-20260930/`) |
| --- | --- | --- |
| Product + Targeted Test Target Build | exit 0; Final status copywriting fix has been entered as a candidate | `build-status-label-final.log` |
| Standalone FSR Real Motion Map, NVIDIA/AMD | 39 / 39 middle position output each, average centroid error 0 px; 3 context creation/destroy each, D3D12 debugErrors=0 | `gpu-final/fsr-independent-*.log` |
| Continuous switching of the same process/HWND/device | NVIDIA 18 cycles, 774 frames generated; AMD 15 cycles, 660 frames generated; with FSR 3.1 / XeSS 2, 4× / off, NVIDIA with DLSS in addition; reset, resize, FSR 4 rejection and FSR 3.1 re-enable all pass, debugErrors=0 | `gpu-final/fsr-switch-*.log` |
| Existing DLSS rendering | 4× / 6× / 4× three cycles, consumer fence and real pixel check passed | `gpu-final/dlss-presentation.log` |
| Settings, chains, presets and sessions | Four exit 0; contract 207 checks / 0 failures; FSR 3.1 / 4 round trip, illegal 4× rejection, list/node session all passed | `unit-rollback/summary.json` |
| QML data, animations and components | Three items exit 0 | `qml-r2/summary.json` |
| Final real QML product | live PID 12820, 67.36 s, exit 0 / FG_UI_PASS; restore PID 9152, 3.69 s, exit 0 / FG_UI_RESTORE_PASS | `ui-final/summary.json` |
| Missing FSR runtime negative example, NVIDIA/AMD | Two expected exit 1, the log clearly shows load failed; no false frames, debugErrors=0 | `missing-runtime/summary.json` |

Real interface using 4K30 video, NR/SR off: FSR 3.1 2× ~60 submitted fps; XeSS 2/3/4× ~60/90/120; DLSS 4× ~120. Covers FSR→XeSS→DLSS→FSR, illegal FSR 4×, unsupported FSR 4 ML rollback, seek / resize / resume after pause, node addition, standalone mode configuration, triple preset save and process restart. The above is the software submission rate and SDK report, without measuring the screen end-to-end delay.

XeSS generated textures are in the SDK private render queue, switching the test read-only caller holding the real input and independently verifying the SDK generation count; **not reading the input back when XeSS generates pixel proofs**. FSR/DLSS also reads the generated/rendered output owned by the actual caller. GPU→CPU readback is for testing only and does not enter the normal player link.

### Failure evidence and repair

- First build found C array `.size()`(C2228) and enum / unsigned comparison (C4389); use fixed pool slot constants and explicit conversions instead. The corresponding failed build log is retained, and the final build exits 0.
- `unit-final` Two new illegal FSR 4× preset assertion failures were added to fix the preset library verification gap;`unit-r2` / `unit-rollback` pass.
- `qml-final` The data test lacks the required scratch parameter, which is an error in the runner call;`qml-r2` After passing in the independent path, the three items pass.
- The first six cross-queue errors in the AMD switching test all occurred when the test read the XeSS proxy backbuffer; the diagnostic rerun located the readback of input 10 / 35. Instead, read the caller's real input according to the resource ownership contract of the SDK private queue, retaining the SDK generation count verification;`gpu-final` Both cards have debugErrors=0. The production link was not modified to cover up the error.
- `ui/live.log` It was first discovered that facade rollback was inconsistent;`ui-r2` Passed after repair; after final status bar FSR label repair and adding assertion,`ui-final` Pass again. The failure log is not deleted.

### Reproducible commands and scope control

Run in this round's workspace `python -B scripts/acceptance/fg-fsr-xess-control.py guard`. Tested with the same script `unit` / `qml` / `gpu` / `ui` subcommand,`--out` A new E disk directory must be given; the upper limit is 300 s for each test and 210 s for each UI process. UI fragment only injects disposable staging and finally restores Main.qml; use independent `--data-dir`, does not change the user configuration.

The build command is `cmake --build E:/项目/Veyra/build/fg-fsr-xess-20260930 --target veyra_qml_ui veyra_qml_data_tests veyra_qml_easing_tests veyra_qml_quick_tests veyra_repair_contract_tests veyra_repair_preset_tests veyra_effect_chain_tests veyra_preset_library_tests veyra_fsr_dispatch_tests veyra_fsr_switch_tests veyra_fg_presentation_tests --parallel 6`,Depend on `E:/项目/Veyra/tmp/fg-fsr-xess-20260930/build-player.cmd` Call VS vcvars; the child process TEMP / TMP points to the same task tmp, and the build limit is 900 s.

Keep original `scope-baseline.json`. After discovering the specific necessary contacts, add immutable extensions before modification: b (preset/targeted test/UI fragment), c (export existing behavior compatibility), d (facade after real UI failure), all inherit the original hash; finally d SHA256 `dd0791c996344ea9f0cf8f516e84b5086dd8810eedbf36c7b400a1707dc90bfc`. guard compares the original hash of all non-ignored source code with the authorization allowlist, not just the Git HEAD difference; HEAD and main are not advanced.

Two histories are not run `fsr_probe` Target (old relative SDK header path to working tree is missing); this round of new standalone GPU testing with production targets using explicit absolute paths to approved SDKs has been built/run. Old probes do not serve as evidence of passing.

### Acceptance still to be completed

- **FSR 4 ML:** RX 9000 + suitable for driving the actual provider of the real card, generating output/image quality, HDR, performance and continuous switching; this machine only verifies and does not support negative examples.
- **AMD Feedback XeSS:** Get their GPU model/driver, client version, actual `libxess_fg.dll` Identity and Create/Init/SetNum logs, distinguish UI only 2×, unlock mismatch or SDK rejection; native AMD 4× cannot be reproduced by replacing this user.
- **Extended stability:** HDR real-screen color, long-term operation and physical display/latency, this round of short testing has not proven it. The missing runtime library has been verified as an independent backend negative example, and the rollback of the missing runtime library under the real UI has not been separately retested.
- **2.0.0 Total Delivery:** This round does not replace the P6 full candidate product matrix, P7 official candidate package/configuration upgrade rollback/license and source code list; deletion of old Win32, merge/push/release still requires corresponding explicit authorization. The P3/P4/P5 or NR results of different historical candidates cannot be directly combined into the overall acceptance of this candidate.
