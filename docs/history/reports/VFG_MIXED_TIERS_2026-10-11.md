# VFG hybrid gear and GPU lens switching judgment (2026-10-11, Claude)

## Authorization and Scope

- The user first asked to go online to investigate whether VFG can count subframes only once like DLSS/XeSS. After reading the research report `reports/vfg-deep-opt-20261011/scheme options.md` Later he replied: "Okay, let's do 1+2 first, create a save file and open a branch, and then do it directly. The mixed gears should be three levels, one high + medium, one high + low, and one medium + low. It is suitable for various models."
- This time, only the VFG backend, its call in the picture, the value range of the VFG quality settings (including interface, translation and status prompts), and the corresponding tests are changed. The default value remains "Medium"; DLSS/XeSS/FSR, NR/SR, runtime/model, driver and user configuration are unchanged. No merge/push/Release.
- The following rules are used: archive first and then open a branch; negative optimization will be returned directly; each test is only tested once.

## Archives and branches

- Label `checkpoint/pre-claude-vfg-mixed-20261011`, pointing to main 049902b.
- E drive `archives/claude-vfg-mixed-20261011/` There is `source-before.bundle`(verified) and `start.json`(Logged 55 working trees, 495 dirty files).
- branch `claude/vfg-mixed-20261011`, working tree `worktrees/vfg-mixed-20261011`. 
- Build:`py -3.11 -I E:/项目/Veyra/tmp/claude-vfg-mixed-20261011/build.py`. Reuse the CMake graph of vfg-next and the Codex object compiled for main 049902b (its 592 source file hashes have been checked one by one and are consistent with main), and only recode the changes and their containing closures.

## Basis (actual measurement during survey)

- Each subframe of VFG is a complete inference: 4K Medium takes about 3.55 ms per frame, the same for 2X, 4X, and 8X. Calling according to the official NVIDIA sample, changing the output for each picture, and calling the same picture repeatedly, the results are all the same, indicating that there is no cross-subframe buffering inside the SDK. There's no way the outside can make it "the heavy part only counts once."
- The product was originally on `AutomaticShotChangeDetectionEnabled=1`. This will make every time `NvVFX_Run` Wait for the GPU to finish running before returning: the host takes about 3.5 ms, and 0.13 ms after turning off. And the detection is redone on every subframe, which takes about 0.2 ms more GPU per frame.
- See details `reports/vfg-deep-opt-20261011/scheme options.md` as well as `logs/claude-vfg-deep-20261011/*.json`. 

## change

### 1. GPU lens switching judgment, replacing SDK built-in detection

- new shader `shaders/VfgShotChange.hlsl`: Use the A/B two encoding input buffers read by VFG itself, take 64×36 brightness points each, and calculate the 256-level histogram distance (L1/2) and normalized SAD. Thresholds and "flash does not count as toggle" rules vs. CPU paths `core::SceneCadenceAnalyzer` Exactly the same, the threshold is set by C++'s `Config` The default value is passed in.
- Each pair A/B is only in `capture()` Run once in the same command list (1 thread group) and not repeated with subframes. The result is written into a 64-bit flag.
- `copyOutput()` Use D3D12 prediction to select the copy source on the GPU: if there is no switching, copy the VFG output; if there is switching, copy the current input B. This is consistent with the behavior of the SDK's own detection. There is no readback in the whole process, the CPU does not wait, and there are no extra passes.
- All sources now have switch judgment. It turns out that Veyra's own judgment only runs on the path where the CPU has pictures (capture, software decoding), and hardware decoding can only rely on the SDK's own detection. original in tuli `ShotChange`(reset, drag, CPU decision switching) remains unchanged; reset the transmission `comparePrevious=false`. 
- SDK built-in detection is turned off. test switch `VEYRA_TEST_VFG_AUTO_SHOT_CHANGE=1` Restores old behavior (turn on SDK detection, skip GPU judgment) for A/B of the same EXE.

### 2. Mixed gear (vfgQuality 3–5)

| vfgQuality | name | The middle subframe | remaining subframes |
| --- | --- | --- | --- |
| 0 / 1 / 2 | low/medium/high | same model | same model |
| 3 | High School + Middle School | high | 中 |
| 4 | high+low | high | Low |
| 5 | Medium + Low | 中 | Low |

- Only one subframe of each pair of original frames uses the previous model: the even magnification is the one with t=1/2, and the odd magnification is the one immediately after the midpoint; 2X has only one subframe, so it is the previous one. The remaining subframes use the latter level. The basis is that the interpolation error is largest in the middle and becomes smaller closer to the real frame.
- Implementation: VfgBackend loads a second NvVFX instance (the latter model). The two instances share the same CUDA stream, so the CUDA work is still serial and the producer/completion fence remains unchanged. Each instance is bound only once per pair of inputs (`pairSerial`), the binding rules are consistent with NVIDIA samples.
- set up:`EnhancementSettings::vfgQuality` The legal range of is 0–5, and the auxiliary function is `vfgMixedQuality`, `vfgPrimaryMode`, `vfgSecondaryMode`, `vfgPrimarySubframe`. The "VFG Quality" drop-down of the bridge, list page and node page adds "High + Medium / High + Low / Medium + Low", and the prompt text is updated simultaneously; all four languages have been translated.
- Status prompt: The mixed file shows "VFG middle frame is about
- test image (`VEYRA_TEST_VFG_GPU_PROFILE`), the running time of the latter gear is recorded separately as `runSecond`. 
- Older version compatibility: 2.0.6 and earlier versions do not recognize 3–5. When opening a preset library or session containing mixed files, you will be prompted "The frame generation backend or magnification of the default library is invalid" and will refuse to overwrite the original file according to the existing logic, so the user default will not be erased.

## test

Native RTX 5070, driver 616.56, VFX SDK 1.3.0 (runtime library and 2.0.6 package `runtime/nvidia-vfg` byte-for-byte identical). Each test is run only once.

### Unit and GPU testing

- `veyra_vfg_settings_tests`: All 683 items passed. Overriding the save and restore of gears 0–5 in old settings banks, preset banks, and sessions, the mapping of gears to models, intermediate subframe numbers, and the illegal value 6 were rejected.
- `veyra_vfg_gpu_tests 1280 720 async`(Open D3D12 debugging layer): All 2425 items passed, the log is in `logs/claude-vfg-mixed-20261011/tests/vfg-gpu-async.log`. 
  - 6 stops × two formats (RGBA8, RGB10A2) × 2X–8X All pass original position, difference, reset, refresh and out-of-order subframe checks.
  - Each subframe in the mixed file is **bit by bit identical** to the corresponding single model output: the middle one is equal to the previous file, and the rest are equal to the next file. Note that the mixing itself introduces no additional distortion.
  - Undeclared hard switching (ShotChange is not set): All subframes are equal to B for 12 combinations, and the error is 0. The GPU judgment count is exactly 2 (one cut-in and one cut-out), and there are no misjudgments for normal and identical picture pairs. The SAD/histogram distance is 0.366/1.0 for the switched pair and 0.0028/0.016 for the normal pair.
- 720p Wall clock time for each group (including waiting, only looking at trends):

| files | 4X per group | 8X per group |
| --- | --- | --- |
| Low | 2.6 ms | 6.1 ms |
| 中 | 9.3 ms | 21.6 ms |
| high | 45.2 ms | 106.7 ms |
| High School + Middle School | 21.1 ms | 33.7 ms |
| high+low | 17.0 ms | 20.5 ms |
| Medium + Low | 4.9 ms | 8.6 ms |

### Player actual measurement (same EXE A/B)

condition:`tests/claude-vfg-mixed-20261011/harness/ab.py`, private copy, GTA 4K30 file (`GTAVI_An_Extended_Look_4K_Native.mp4`), 1 layer NR, VFG, test for 20 seconds, warm up for 8 seconds, turn on `VEYRA_TEST_VFG_GPU_PROFILE=1`. "Old" means using `VEYRA_TEST_VFG_AUTO_SHOT_CHANGE=1` Recovery SDK comes with detection. EXE 18298b93... (same sources and objects as current build 64a831bd..., just relinked).

4X (target 120 fps):

| | Submit frame rate | GPU usage | Run every time in the first gear | Run every time in the second gear | frame generation whole group p95 | Enhancement total time | Expired |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Old: Medium + SDK Detection | 120 | 60% | 3.66 ms | — | 12.62 ms | 19.39 ms | 0 |
| New: Medium | 120 | 58% | 3.24 ms | — | 11.45 ms | 18.19 ms | 0 |
| New: Medium + Low | 120 | 45% | 3.17 ms | 1.04 ms | 6.92 ms | 13.73 ms | 1 (cumulatively, a total of 2596 generated frames are presented) |
| New: High + Low | 120 | 82% | 16.09 ms | 1.05 ms | 19.80 ms | 26.75 ms | 0 |
| New: High + Middle | 120 (with skipping) | 95% | 16.03 ms | 3.25 ms | 24.29 ms | 31.34 ms | 22 (another 10 pairs were rejected, 25 were not generated, and 5 groups were downgraded) |
| Pure high (not tested, estimated based on actual measured sheets) | — | — | About 16 ms × 3 ≈ 48 ms, over 33 ms frame interval | | | | |

The two sets of High+Low/High+Medium use the current build EXE 64a831bd....

8X (targeting 240 fps; natively a load that older versions couldn’t reach):

| | Submit frame rate | GPU usage | Rejected original frame pair | No subframe generated | downshift group | Expired | frame generation whole group p95 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Old: Medium + SDK Detection | 210 | 98% | 95 | 810 | 135 | 3 | 29.9 ms |
| New: Medium | 228 | 98% | 38 | 336 | 56 | 1 | 27.2 ms |
| New: Medium + Low | **240** | **64%** | 0 | 0 | 0 | 0 | 13.2 ms |

- Video memory (full card peak): mid-range at 4X, about 6.27 GB, mid+low 6.65 GB, high+low 6.36 GB, high+mid 7.87 GB; mid-range 6.66–6.79 GB at 8X, mid+low 7.16 GB.
- Reference for gear selection of this machine (RTX 5070, 4K30 + NR): medium + low is still full frame at 8X; high + low is full frame at 4X with margin; high + medium is on the edge at 4X; pure medium is not enough to run at 8X (228/240); pure high cannot even do 4X. Cards below 5070 and 60fps sources require lower combinations, which this unit cannot verify.
- Evidence:`logs/claude-vfg-mixed-20261011/vfg/<label>/`(player.log, receipt.json, meters.json) and `summary.json`. 

### return

`tests/claude-vfg-mixed-20261011/harness/regress.py`, private running directory, donor package file-by-file check has not been changed. Results directory `logs/claude-vfg-mixed-20261011/vfgmix/tests-20261011-201448`, all 6 items passed:

- inactive: Save the VFG selection when the real player is closed, and press the selection to actually generate the frame generation after opening.
- chain, contracts passed.
- hdr: Contains the full range of Elgato chromaticity, indicating that the YUV shader of main has been compiled correctly.
- vfg-gpu-sync: Synchronous submission path for export, all 2425 items passed.
- vfg-settings passed.

## Unvalidated and borderline

- **Actual look and feel** of mixed files: Each subframe is the original output of the official model, but adjacent subframes are from different files, and fine textures, hair, and subtitle edges may have perceptible "breathing" or flickering. It requires the user to actually watch and judge, so it is left as an optional file, and the default is still "Medium".
- Only tested on RTX 5070. The time consumption and video memory of other graphics cards (especially 40 series and cards with 8 GB of video memory) have not been measured; the two gears with "high" need to load the high-end model at the same time.
- Only file playback (4K30) was tested, capture card and 60fps video sources were not tested, and actual playback of HDR was not tested (the 10-bit format is only covered in the GPU test).
- The GPU lens switching judgment has the same indicators and thresholds as the CPU path, but the sampling points come from the enhanced picture; the hardware decoding source was previously detected by the SDK, and the two may have different judgments on "soft switching" (fade in, fade out, etc.).
