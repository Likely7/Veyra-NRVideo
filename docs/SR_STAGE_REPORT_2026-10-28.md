# Three-stage super resolution (single layer) implementation report 2026-10-28

> This article retains the implementation and testing records of the Claude phase. Boundary repair, independent export and final acceptance after Codex took over [takeover record]](SR_STAGE_HANDOFF_2026-10-28.md), based on this record and the corresponding FINAL receipt as the current delivery basis.

According to [plan](SR_STAGE_PLAN_2026-10-28.md). The user replies "Just test with pictures, this is native 4K", which means they agree to implement the plan and test with pictures. branch`claude/sr-stage-20261028`, baseline main `7b0b64b`; Not merged, not pushed, not released.

## 1. What did you do?

Super resolution cards (list mode) and super resolution nodes (node mode) share new components`SrStageEditor.qml`: **First reduce to → super resolution to → and then reduce to **, and there is also an "actual size" line to display the size being used by the engine.

| Setting | Options | storage |
|---|---|---|
| first drop to | Off / 720p / 900p / 1080p / 1440p / Manual 50–90% | `SrPrescale`,manual=100+percent |
| super resolution to | Original "target size", 2K–8K unchanged | `SrTarget` |
| Then shrink to | Unreduced / Source size / 2K / 4K / 5K / 6K / 7K | `SrOutput` |

- size:`srStageExtents` (`ResolutionPlan.h`) uniformly gives "first drop then / SR result / step output". When it is lowered first and then can no longer be enlarged, or when the frame is not smaller than the SR result, the step "does not take effect" and the reason will be written on the interface, and no error will be reported.`ResolutionPlan`New`srInput/srOutput`;SR step of link compilation`processing`=SR result,`output`=reduced size.
- Only runs in RTX video super resolution (quality 1–4, NVIDIA):`runningSrPrescale/Output`Give off values for other backends/graphics cards;`activeVideoSettings`It is also normalized, so changing these two items under DLSS/FSR will not reconstruct the image; two lines of the interface are disabled and write "Currently only RTX video super resolution is supported", and the bridge also refuses to write.
- GPU (`EnhanceGraph.cpp` VSR branch): first drop multiplexing`NrDownsample.dxil`Exact area reduction (linear light) to`srPrescaled_`; `videoSrInput_/videoSrOutput_`Allocate by first reducing size/SR result size; then reduce using new`SrResolve.hlsl`, first decode (SDR) or HDR restore SR pixel by pixel, and then write the working texture equally by area weight, without allocating 8K FP16 intermediate texture. The basemap used for HDR restoration is the same as the proxy input and is downsized first. All in the original command list, no readback, no CPU waiting;`GpuStage::Sr`Timing includes first falling and then shrinking.
- The original rules such as capture card original size skipping and compressed video original size restoration remain unchanged when "first drop off/no shrink"; after turning on first drop, the capture source and static images are also executed (explicitly selected by the user).
- reconstruction:`requiresGraphRebuild`New items have been added to engine size comparisons; logs`[video-sr] selected ... three-step prescale=WxH evaluate=WxH`. 
- Storage: PresetStore v33, preset library v16, mode session v11, only new versions are written when new items are used; new libraries/sessions are written`.sr-stage`Bypass files, old files retained for 2.1.1 rollback.
- i18n: 15 new pieces of copy to complete Traditional Chinese/English/Japanese,`extract.py --check`Missing 0.

Differences from the scheme:`HdrVideoSrRestore.hlsl`unchanged,`SrResolve.hlsl`Use directly`HdrColor.hlsli`of`HdrRestore`And it comes with the same bilinear sampling to avoid changing the existing HDR path; the correctness of HDR is proved by the comparison in Section 3 below.

## 2. Build

`tmp/claude-sr-stage-20261028/build/build.py` (vcvars64, `--parallel 2`, ≤900 seconds): unit test target 35.9 seconds;`veyra_qml_ui`+SR/contract/i18n test 216.4 seconds; remaining increments pass. Run directory`tests/claude-sr-stage-20261028/app`Depend on`stage_app.py`Hard link 2.1.1 test donor, then write the EXE, test EXE and`SrResolve.dxil`(The rest of the shaders are the same as donor SHA-by-SHA), DLL/models are checked SHA-by-SHA.

## 3. Test results (all passed)

| test | result |
|---|---|
| `veyra_effect_chain_tests` | All passed, including 40 new three-stage items: 7 sources × 6 when closed, consistent with the original formula; 14 size examples; link steps; description to maintain single step under DLSS/FSR/non-NVIDIA; export/still image/capture; verification, normalization, reconstruction, global item round-trip |
| `veyra_repair_preset_tests` | v21 (default still version)/v33 round trip; v33 illegally downgrades the entire file first and rejects it and the original file is retained |
| `veyra_preset_library_tests` | 13 new items added: library v16, session v11 bypass file, original file bytes unchanged, import and export, illegal value atomic rejection |
| `veyra_repair_contract_tests` | 272 items 0 failed |
| `veyra_ui_i18n_tests` | 0 failed |
| `veyra_qml_quick_tests` | 117 passed / 0 failed / 1 skipped |
| `veyra_sr_quality_tests stage`(Real RTX video super resolution) | See below |
| `veyra_sr_quality_tests`(original single-step regression) | Original size restoration, quality file, pre-color grading, DLSS/FSR all passed |
| `veyra_live_presentation_tests --settings-rebuild` / `--inactive-effects` | 21 PASSes / 9 edits, 0 failures (GTA VI native 4K video) |
| `veyra_effect_slot_regression_tests` | 12 use cases all exit 0 |
| `scripts/acceptance/sr-stage-ui.py`(real program) | 15 passed, no QML errors |

GPU test (synthetic screen, readback only in test):

- When super resolution is not turned on, the input and output conversion is lossless (maximum difference is 0), and the A/B baseline is credible.
- First drop: the VSR input after 4K→1080p is on average consistent with the CPU linear light area, the maximum difference of q1/q4 is 1 LSB, and 0 exceeds 1.
- SDR re-scaled: 2K→8K→4K output is consistent with the "CPU area average of the 8K results in the same figure", with a maximum difference of 1 LSB.
- HDR Rescale (P010 PQ input, scRGB output): Area average consistent with 8K restoration, 0 out of tolerance.
- HDR first down:`HdrRestore`The result will only be within the range of ±1.27 of the base map; the single-step relative to the full-size base map has a maximum of 1.199, the first-step relative to the "first-drop base map bilinear sampling" has a maximum of 1.276 (tolerance 1.319), and the average brightness ratio is 0.998. If you misuse the full-size basemap, the thin highlights will exceed this range.

Interface acceptance (4K30 composite video, VSR quality 3): Switch through the control itself to first downgrade 1080p, super resolution to 8K, then reduce to 4K, manual 75%, the actual size is as follows`3840x2160 → 1920x1080 → 3840x2160`, `… → 7680x4320 → 3840x2160`, `3840x2160 → 2880x1620 → 7680x4320 → 3840x2160`. new every time`[video-sr] selected`(True Reconstruction). When the 2K target is used, the 1440p option is grayed out, and after manual setting, it displays "Downgrade first but not effective". Switching to FSR two lines disabled, bridge rejects writes. Resume single step after closing. Sessions are written as v11`.sr-stage`, the original file is retained.

## 4. Picture A/B (RTX video super resolution quality 4, RTX 5070)

Material: The user attachment is actually a 2000×1125, 69KB webp (the chat transmission is compressed, not the native 4K original image); for reference comparison, the local native 4K natural video used before in the project is used`GTAVI_An_Extended_Look_4K_Native.mp4`, extract two frames of lossless PNG at t=780 seconds (city+HUD minimap) and t=95 seconds (character/metal/texture) for reference. Degradation: blurry 4K = area reduced to 1080p → JPEG q70 → bicubic replacement to 4K; native 2K = Lanczos reduced to 2560×1440. PSNR/SSIM is calculated by brightness versus reference; "sharpness" is the gradient mean (reference t780 is 0.00736, t95 is 0.00601), anything exceeding the reference is probably oversharp/halo.

| scene/method | t780 PSNR / SSIM / Sharpness | t95 PSNR / SSIM / Sharpness | SR takes time |
|---|---|---|---|
| Blush 4K: Not super resolution | 41.65 / 0.9780 / 0.0062 | 43.85 / 0.9744 / 0.0031 | – |
| Paste 4K: existing single step (4K full size restoration) | 40.91 / 0.9706 / 0.0090 | 42.77 / 0.9664 / 0.0063 | 23.1 ms |
| Paste 4K: First downgrade to 1440p → 4K | 40.49 / 0.9668 / 0.0093 | 42.24 / 0.9626 / 0.0066 | 10.5 ms |
| Paste 4K: First downgrade to 1080p → 4K | 40.96 / 0.9659 / 0.0094 | 42.56 / 0.9638 / 0.0069 | 6.0 ms |
| Paste 4K: First downgrade to 1080p→8K→4K | 40.98 / 0.9695 / 0.0083 | 42.53 / 0.9646 / 0.0057 | 7.2 ms |
| Native 2K: Bicubic upscaling | 48.63 / 0.9957 / 0.0068 | 51.86 / 0.9941 / 0.0048 | – |
| Native 2K: Existing single-step 2K→4K | 44.76 / 0.9805 / 0.0095 | 45.74 / 0.9781 / 0.0071 | 10.5 ms |
| Native 2K: 2K→8K→4K | **45.40 / 0.9835** / 0.0085 | **46.52 / 0.9812** / 0.0062 | 11.5 ms |
| Native 2K: Downgrade to 1080p→4K first | 42.57 / 0.9757 / 0.0093 | 44.54 / 0.9731 / 0.0068 | 6.0 ms |

Conclusion (two frames, results can be reproduced):

- **Native 2K wants to be more clear: 2K → 8K → 4K. On both frames, the PSNR and SSIM are higher than the existing single-step, the sharpness is closer to the original image**, and the 1:1 look and feel is more natural; the single-step is obviously too sharp.
- **Fuzzy 4K: The three-stage method is basically the same as the existing single-stage in terms of objective scores** (the PSNR of 1080p→8K→4K is slightly higher and the SSIM is slightly lower). The main benefit is that the overhead is reduced to 1/3–1/4 (23 ms→6–7 ms). The difference in look and feel requires the user to judge by looking at the cropped image.
- The PSNR of all AI super resolutions is lower than bicubic/non-super resolution, which is the norm for reconstructing detail-like methods, and the numerical values are not the final conclusion.
- **Known limitations are quantified**: Paste the original clear mini-map back to the blurry screen (simulating PS5 "blurry screen, HUD native 4K"), the PSNR in the HUD area is 44.19 dB in a single step, first reduced and then 35.0–36.6 dB; the text is still readable but the edges change. This is exactly what the second phase of Detail Preserving Blending is about.
- User attachment (2000×1125 enlarged to blurry 4K, no reference): First downgrade to 1080p → 4K 6.7 ms, the current single step is 26.4 ms; the compression blocks are significantly reduced and the edges are cleaner, but this image is compressed too heavily and the real detail difference cannot be seen.

Pictures and data:`reports/claude-sr-stage-20261028/ab/{gta-t780,gta-t95,attachment-soft4k}/` (`ab.json`, `hud-case.json`, 100% cropping of each group and`zoom-*.png` 1:1 contrast); input/output PNG in`tests/claude-sr-stage-20261028/ab/`. 

## 5. Performance (RTX 5070,`GpuStage::Sr`Median, including coding/first reduction/then reduction)

| Condition | Existing single step | three-stage |
|---|---|---|
| 4K composite picture q1 | 6.2 ms (4K→4K) | 1.64 ms (1080p→4K) |
| 4K composite picture q4 | 25.1 ms | 6.8 ms |
| 2K→8K q2: The entire chain is 8K / then reduced to 4K | 4.85 ms | 4.60 ms (subsequent NR/frame generation by 4K) |

The original size restoration of 4K source footage at quality 4 takes about 23–26 ms per frame, which exceeds the 60fps budget; it first downgrades to 1080p and then takes 6–7 ms.

## 6. Unvalidation and boundaries

- The user's own native 4K original image is not used for reference comparison (the attachment is compressed to 2000×1125); it can be used after getting the original image path.`scripts/acceptance/sr-stage-ab.py --mode native`Run directly (this script has been retired with single-layer mode, see double super resolution comparison`scripts/acceptance/dual-sr-ab.py`). 
- The peak memory value has not been measured, and the numbers in the scheme in Section 3.4 are texture size calculations.
- There is no pixel-by-pixel comparison with the main build; when closed, the code path only has more descriptor slots, which are covered by the original single-step regression test.
- Not tested with capture card (it will occupy the equipment and requires user consent); not tested on 5K–7K targets and 4x or above magnifications other than 1080p→8K (6x, etc.). Native VSR works fine at 3x/4x output 8K.
- DLSS SR/FSR three-stage, multi-layer, detail-preserving mixing, and descale are not implemented (from the second stage).
