# DLSS NR / frame generation upstream update research and optimization plan (second edition)

Date: 2026-09-29. Status: **Only researching and writing solutions, no binaries downloaded, no code changes**.

User requirements:
- The NR and frame generation capabilities of the 30/40/50 series are all imported from GitHub community projects. Check their updates one by one after we connect them (updates are optimizations).
- Users have confirmed to do: **Duplicate frame skipping NR**, **Separate GPU queues for NR and display**.
- "Reduce NR resolution" already exists (six internal dimensions per layer) and is no longer listed as a new item. Keep looking for the rest.

The original rules of AGENTS prohibit "looking for sneaky versions of updates online". This time, only the public release instructions, submission records and manifests will be viewed according to the user's explicit request; any DLL still requires the user to provide files and authorize them one by one.

## 1. The upstream we connect to is the latest version

| use | Upstream projects | The version we docked | Latest now | Updates and our relationship |
| --- | --- | --- | --- | --- |
| Series 30 NR (runtime library and calling method reference) | perseval-BLR/NeuralScreen (formerly DLSS5-NeuralScreen) | `8098ccf` (1.8.2, 09-13) | **v2.1.8** (09-27), ahead of **408 commits** | NR DLL **not changed**: v2.1.8 in the list `nvngx_dlssnr.dll` still `dcc0dc24…`, the same as our Ampere version. What's updated is the software layer (see §3), where the RTX30 NR is still marked "Unverified" in their listings |
| 40/50 Series NR Community DLL | Magpie’s DLL package (source: RenoDX `310.8.0-RTX40`, i.e. Uncle Burrito's Ada patch) | `984BEE0F…` | There is no new version of the file with the same name | The DLL package from Magpie 0.6.7 has a new **SF-v2** version |
| NR DLL release source | RankFTW/rhi-repo (RenoDX runtime image) | — | 08-27 `310.8.0` → 08-30 `310.8.0-RTX40`, `310.8.SF`, `310.8.SF-v2` → **09-24 `310.8.Lecram`** | After we docked, there was only one more NR DLL: **Lecram**. The community calls it "optimized for RTX50" and DLSS5-Feeder has switched to it by default; **No public time or power consumption data** |
| 20/30/40 series NR patch | dev-camo/dlssnr-patcher, dlssnr-ada-patcher (GPL-2.0, it is a source code patcher, not a binary) | Not used | Not updated since 09-03 | You can **locally generate** the Ada/Ampere version from the official original version without downloading the DLL modified by others. Can be used as a "reproducible" source in the future |
| SF series NR (ShortFuse) | SF-v2 DLL + "RenoDX DLSS SF" plugin | Not used | DLL stopped at SF-v2 on 08-30; plugin updated all the way to 26.0928 (09-29) | The SF version has patched RTX40 and added the **FP16 route** for RTX20/30 (the old version uses FP8 simulation on the 30 series and is almost unusable). The plug-in is ReShade add-on. The source code is not disclosed and cannot be used. |
| 40 series frame generation unlocked | dashdogy/RTX40MFG-Unlock | `33b4183` (v1.3.3) | v1.3.3-hotfix.2 (09-18), 3 commits ahead | Checked the diff: only the game overlay, menu and log have been changed, **patch mode and GPU load have not been changed**, which has nothing to do with us |
| 40 series frame generation unlocked | ImDreamt/MFGAdaUnlock-RenoDx | `a8aa0d9` | same commit | no updates |
| 30 series frame generation | sdli1995/dlssg_for_sm86 (reference only, not transplanted because there is no source code) | — | 0.3.5 (09-19), the author states that "the kernel has reached the actual optimal level, and will only be modified for compatibility in the future." | 0.3.4 Fix: **Mirroring architecture camouflage to DLSS's own model will cause the 30 series to crash**; 0.3.5 Fix: **FG feature uses the wrong optimization kernel after rebuilding** |
| 20/30/40 series frame generation (new) | **SilyNoMeta/DLSSG-Transfusion** (MIT, fork from TonyJoaca/DLSSG-Transfusion) | Not docked | v1.4.5.3 (09-29) | Subsequent development of sm86 has been moved here. The method is to recompile the 310.9.1 Blackwell kernel and run it on 86/89/75 ("Transfusion"). There are two other image quality fixes: generated frame detail restoration, double shadows. **Optimized kernel** Actual measurement (3070 Ti notebook, 1080p): public part 2.33→2.23ms (2x), full version about 2.3→1.6ms (2x) |
| Magpie mainline | SAOG0721/Magpie experimental | `3841698` | still `3841698`(No submission after 09-14) | There are no new commits on NR in the active forks. |
| Official SR/FG | NVIDIA DLSS SDK | 310.7.0 | **310.9.1** (09-08) | Official signed document. **Note**: Our Ada/Ampere frame generation patch is bound to the fatbin identity of 310.7. When upgrading dlssg, you must redo the patch identity at the same time (DLSSG-Transfusion and dashdogy both support 310.9.1, which can be compared) |

Question to answer - Is there a "better energy efficient NR DLL":
- 50 series: only **Lecram**, whether there is any improvement can only be tested on 5070.
- 30 series: The FP16 route of **SF-v2** is more suitable in principle than the NeuralScreen version (DCC0) we are currently using, but it needs to be verified on a 30 series actual machine.
- Series 40: SF-v2 also contains the Ada patch. It is related to our current `984BEE0F` Whoever is faster can only be tested in practice.

## 2. The user has confirmed to do

### A. Repeated frame skipping NR
- Reference: Magpie 0.6.8 `4c644f0`(duplicate frame filtering) and `b6752e0`(Duplicate frames should not clear the temporal history).
- **Counterexamples to note**: NeuralScreen's `a0371ca5` Removed their "still frame skipping" on the grounds that it is turned off by default and no one has measured the benefits. So we have to measure the benefits first and then decide on the default value.
- practice:
  - File playback: with decoded repeated frames/PTS information.
  - capture card, screen, PS5: Compare the current frame with the previous frame on the GPU, and use prediction to decide whether to execute Evaluate; when the coverage is not available, it falls back to the 4-byte flag of the N-1 frame (this is not a pixel readback).
- When skipping, the previous frame NR output is reused: the history is unclear, the real PTS is not changed, and the "number of skips" is recorded separately in the statistics; export and single frame processing do not skip.
- acceptance:
  - In the scenario of 30fps game/60Hz capture, the number of NR Evaluate times is approximately halved, and the power consumption is measured.
  - There are no new flickers or stutters for both stills and motion.

### B. NR separate GPU queue from display
- Reference: NeuralScreen `0ebb1b32` /PR #127 (v2.1.5). When Present and NR share the queue, the real frame must be queued behind the running NR, and the waiting time is about 13ms; after being disassembled, in the FG 2x + NR scenario, the waiting time is reduced to less than 1ms, and the source frame rate is increased by 5–19%.
- First test: How long does it take for each real frame to wait from "displayable" to Present when recording FG + NR. There is indeed a wait to change.
- Modification: Use independent direct queues for display and Present, and use fence to synchronize with the NR queue. **Does not introduce frame-by-frame CPU wait**, complies with AGENTS discipline.
- Acceptance: The waiting time P95 decreases, the source frame rate does not decrease, and the picture sequence is correct; both the FG switch and the recovery path return.

## 3. Newly found and recommended optimizations

### Runtime library
- C1 **Lecram A/B Test (50 Series)**: You provide the file and put it in a separate `runtime_local/nvidia/nr-lecram/`, compare the same clip with the original and 984BEE0F: GPU time, power consumption, frame rate, and same-frame difference graph for each Evaluate. Only add runtime selection if the data is better.
- C2 **SF-v2 candidate (20/30/40 series)**: Same as above; the 30 series part is for actual testing by people with 30 series cards, and is not replaced by the 5070 results.
- C3 **SR/FG upgrade to 310.9.1**: The identity of the Ada/Ampere frame generation patch needs to be redone at the same time, refer to the dashdogy and DLSSG-Transfusion patterns for 310.9.1. The workload is large and it is an independent project.

### frame generation (30/40 series)
- C4 **Public optimization of DLSSG-Transfusion** (MIT, portable):
  - `Kernel_BlendCandidatesFused` Merged writes, bit-by-bit consistent, about -4%;
  - "valid-warp" protection;
  - UI assist (HUD on generated frame, translucent panel fix), useful for game HUD in capture screen.
  - Private PTX (~-30%) is not public and cannot be used.
- C5 **Check whether the two types of defects exposed by sdli 0.3.4 / 0.3.5 exist on our side**:
  - Whether our NvapiArchSpoof only works on NR (video2dlssnr 1.4.1 also fixed the same "camouflage range is too large causing 30 series SR to crash");
  - AmpereMfgUnlock Will the old kernel slot be used after the FG feature is rebuilt?

### Anti-flicker
- C6 **Output Stabilizer** (DLSS5-Feeder 1.17/1.18):
  - Add a compute pass after Evaluate: compare the 3×3 neighborhood of the source image with the anchor point. The area where the input has not changed retains the output of the previous frame, and if it changes, use the new result.
  - No reprojection, no smearing; off by default, parameters are strength and tolerance.
- C7 **Magpie 0.6.8 three levels of anti-flicker**: static accumulation, optical flow accumulation+, and low-frequency time domain reconstruction. The source code is GPLv3, from `3841698` Migrate and fix notices; rerun the last temporal performance degradation test.

### Performance and stability (software layer optimization of NeuralScreen 2.x)
- C8 scene switching is determined on the GPU, no longer a round trip capture per frame (NR +3.3%).
- C8 grayscale processing goes into the same command list of capture, and only submits and waits once.
- C8 fixes the allocation of 33MB per frame and stops the optical flow calculation that no one reads.
- The entire pipeline is paused when C8 NR is turned off.
- C8 unused NR passes are released in time (corresponding to our multi-layer NR).
- After C8 capture is paused, the NR/FG history must be reset (their bug is that the flag bit is cleared in advance).

  The above is a point-by-point comparison of Veyra's current situation: some are only recorded as "already available", and those that are missing will be changed.
- C9 multi-layer NR video memory recycling regression when changing size/number of layers (refer to OptiScaler 3.6GB leak repair).

## 4. Suggested order
1. Baseline measurements: 5070, the same clip, each NR version, FG switch, measuring GPU time, power consumption, waiting time, and repeated frame ratio. The capture card will be tested again when you have it free.
2. A Duplicate Frame Skip NR.
3. B independent Present queue.
4. C5 defect check and C8 item-by-item comparison (small changes, low risk).
5. C6 outputs the stabilizer, then C7.
6. C1/C2 will do A/B after you provide the DLL; C3 and C4 are independent items.

Each step of the test takes no more than 300 seconds, and the results are written to the WORKLOG. Not submitted, not published, unless otherwise authorized by you.

## 5. Source
- NeuralScreen: `runtime-manifest.json`(v2.1.8), commit `0ebb1b32`, `a0371ca5`, `6c8657b6`, `67483252`, `facdd182`, `a0be63f9`, `25180371`, `5a8f94c4`
- RankFTW/rhi-repo release list (NR DLL: 310.8.0/310.8.0-RTX40/SF/SF-v2/Lecram)
- dashdogy/RTX40MFG-Unlock `33b4183...HEAD` diff; ImDreamt/MFGAdaUnlock-RenoDx
- sdli1995/dlssg_for_sm86 0.3.4/0.3.5; SilyNoMeta/DLSSG-Transfusion README, docs/OPTIMIZED-KERNELS.md, docs/PUBLIC-SOURCE.md
- dev-camo/dlssnr-patcher, dlssnr-ada-patcher; ShyVortex/dlss-unlocked NR-v0.9.32
- jlrouzies-fr/DLSS5-Feeder 1.17–1.18; SAOG0721/Magpie v0.6.8; NVIDIA/DLSS v310.9.1
