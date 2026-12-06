# True double super resolution: correction and delivery (2026-10-28)

> 2026-11-08 Extension: independent branch `claude/volume-dual-sr-20261108` DLSS SR/FSR has been added as the first or second algorithm. The latest implementation, applicable limitations and native acceptance are available at [VOLUME_DUAL_SR_2026-11-08.md](VOLUME_DUAL_SR_2026-11-08.md). The following RTX-only is the historical scope of the first delivery and cannot cover subsequent expansions; the new branch has not yet merged with main.

## User contract

Explicit correction from the user: Ordinary 8K super resolution continues to be available; dual super resolution must first complete the basic super resolution, then reduce its output resolution, and finally perform the second super resolution. Add a "dual super resolution" switch below the basic super resolution, and turn it on to expand the second setting. This instruction covers the previous single-layer "first down→super resolution→then downscale" and the final 4K limit; the old report only retains the diagnosis and verification facts at that time.

construction branch `codex/dual-sr-20261028`,starting point `67d0294`, archive `checkpoint/pre-dual-sr-20261028`. The same construction tree, the same build/run directory; no main, no push, no release. Without changing the actual configuration, SDK, model, DLL, driver or standalone capture branch, Lecram continues to be suspended.

## Actual links and interfaces

`Source image → Basic RTX video super resolution → Basic AI output → Linear light area downsampling → Second RTX video super resolution → Subsequent effects/output`. 

The basic target and quality remain the original fields. Added independent switches, second target, second quality; second size reduction provides 720/900/1080/1440p, and manual scaling of 50–90% of the first result. The second target provides 2K/4K/5K/6K/7K/8K. Maintain aspect ratio without forcing base SR reduction on already larger sources. The second input must be smaller than the first output and the second target; if there is no effective reduction, the basic processing is retained and the reason is displayed.

Lists and nodes share the SrStageEditor; double super resolution switches are placed under the basic target, motion source, and quality, and the second setting expands/collapses with the switch. After closing, the old first down/then down field will not be used to intervene in basic super resolution; it will not automatically change 8K to 4K. Currently, the dual function only supports RTX video super resolution. Other basic backends retain the original single path, and the interface clearly explains the reason for disabling it.

ResolutionPlan, fixed chain plan, actual GPU textures, state dimensions, and exports share the same contract. The first AI result has an independent RGBA8/FP16 texture, and the area downsampling reads its FP16 result; the second time does not re-read the original source. HDR first restores the existing agent after the first SR, then downsamples, performs the second SR and restores; it does not claim that the model is native HDR inference.

## SDK examples and failure correction

First real GPU test meets NGX `0xBAD00003 / FeatureAlreadyExists`, failure evidence is retained in `reports/dual-sr-20261028/gpu-create-key-before.json` and corresponding logs. The native SDK still reuses the creation key even if different creation sizes are passed in. Now create two instances first; when this return code is clearly received, the duplicate handle will not be obtained or released, the existing Feature will be reused, and Evaluate will be executed twice in the order of GPU commands. The two input/output texture and quality parameters are passed in separately, and only two counts are accumulated if they succeed twice. Other creation/evaluation errors still fail without normal scaling to disguise the second AI.

This machine is "one SDK Feature, two actual Evaluate" and cannot be written as two independent SDK instances. API contract refers to local nvsdk_ngx.h and [NVIDIA NGX document](https://docs.nvidia.com/ngx/latest/programming-guide/index.html), the runtime is not downloaded or modified.

## The boundary between video memory and the whole machine stuck

Undo previous 4K forced corrections, parameter changes during recovery, and underlying 4K interception. The dual map reads the WDDM budget before allocation, and texture estimation includes the first output; additionally reserve RTX SR 256MiB, 1GiB when NR is enabled, 128 bytes per working pixel when VFG is enabled, and leave a 20% margin of the available budget. If it is insufficient, the transaction will be rejected without changing the request resolution. This reservation is a conservative estimate and not a peak SDK memory measurement. Ordinary single paths maintain the original budget rules, and ordinary 8K access is not additionally tightened.

The fact that the original machine is stuck and dumped is still available [Old report](SR_STAGE_FREEZE_2026-10-28.md): Candidate address for driver/system drawing path blocking, abnormal restart, the specific root cause has not been confirmed. This round has not re-run the original dangerous combination of 8K final output + NR + VFG; budget protection and short testing cannot prove that the driver hangup has been cured.

## Save and export

- PresetStore v34, PresetLibrary v17, and ChainSession v12 save independent second settings; the old format continues to be read, and the old encoding is retained when the new field is not used. library/session usage`.dual-sr`Bypass the file, the bytes of the old file remain unchanged.
- Play mode switching, node detachment from singleton/restoration, and page reset all carry/reset the second setting; invalid field editing after closing for the second time does not trigger GPU reconstruction.
- A new field is added to the exported worker shared parameter layout, protocol 12→13, to prevent mismatched processes from interpreting the new layout. The same processing map is used for export, and source frames are not lost according to the preview policy.

## This round of verification and evidence

Build: Reuse `tmp/claude-sr-stage-20261028/build/build.py`, MSVC/Ninja concurrency 2, each time ≤900 seconds; all products and related tests are built. The test takes ≤300 seconds per process, the task has private data-dir/log/TEMP, and no real capture card is occupied.

| verify | actual results |
|---|---|
| EffectChain, PresetLibrary, RepairPreset | All exit 0; double size, 8K without truncation, close without rebuilding, round trip between old and new formats and old file protection |
| GPU dual processing | Evaluate twice per frame; the area average of the second input to the first FP16 result has a maximum difference of 1 8-bit quantization unit |
| GPU size | Basic 4K→1080p→Second 4K, Basic 8K→1080p→Second 4K, and the same creation key are processed twice. |
| HDR | Reduce the size after the first recovery, and output a limited value for the second time; non-native HDR model quality certification |
| Ordinary 8K | Double closed, the actual output is 7680×4320, the old first down/then down field does not change the result |
| Actual list/node UI | The switch defaults to collapse, expand the second setting, independent target/quality, close the recovery base; the second 8K actual output of the node; no QML creation/binding errors |
| actual export | 1080p→Basic 4K→1080p→Second 2K; H.264/NVENC, 4 source frames all encoded, ffprobe is 2560×1440/4 frames |
| QtQuick / Translation | 117 passed, 0 failed, 1 skipped; 2691 entries, 0 missing/placeholder |

The newly added 4K dual SR+NR+VFG 2X file combination was short tested for about 12 seconds, and the three effects were actually activated, maintaining two SRs and the requested 4K output; in the end, the local reading memory was 4054MiB, the WDDM budget was 11175MiB, and a total of 275 source frames were processed. This is a software readout of the RTX5070/1080p30 composite file, not the original dangerous 8K mix or real capture acceptance.

Retesting encountered old test assertions that still require retired`srOutput`Triggered reconstruction has been changed to check its non-intervention processing; repeated runs reuse the preset/bypass file that was intentionally damaged last time, causing the old format use case to fail. The runner changed to using the unique TEMP and fixture paths each time and all passed. Failure JSON/log remains as`cpu-recheck-before.*`, do not cover up failure. old`sr-stage-ui.qml`/`sr-stage-safety-ui.*`, `sr-stage-ab.py`and GPU `stage*`The mode is based on retired single-layer semantic assertions and has been deleted after review (Git history can be checked); see the "Review and Correction" at the end of the article for the current acceptance tools.

The original receipt of acceptance is at `E:/项目/Veyra/reports/dual-sr-20261028`, the GUI receipt is in `reports/codex-dual-sr-20261028`;Log correspondence `logs/`. If the SDK fails to be created for the first time, it will be retained and will not be overwritten with subsequent successes. Real interface screenshots `tests/codex-dual-sr-20261028/dual-controls.png`. 

Run directory reuse `E:/项目/Veyra/tests/claude-sr-stage-20261028/app`. EXE/QML is replaced with a new file, writing through the official donor hard link is prohibited; running dependencies are verified SHA-by-SHA. This directory is a local test build, and the official 2.1.1 release assets have not been updated. The final binary summary, protection check and test receipt are unified in this task FINAL.json.

The interactive test entrance is at `E:/项目/Veyra/tests/dual-sr-20261028/Start dual super resolution test.cmd`, use independent interactive-profile, turn off automatic recovery/preheating, and do not modify the original configuration. Avoid automatically restoring the user's previous high-load session when directly opening the shared running directory.

No long-term dynamic image quality, all graphics cards/drivers, real card inputs or original 8K NR/VFG combination acceptance has been carried out; there is no promise that dual super resolution will inevitably improve image quality or that there will be no defects.

## Review and correction (Claude, 2026-10-28)

After the user requested to review the above delivery, two remaining issues were corrected in this branch but were not submitted.

- Card summary: list super resolution cards are still spliced according to retired single-layer fields, as long as it is RTX video super resolution will be retained`srPrescale`Displayed as "1080p → 4K" (also displayed when double closed), and in retired`srOutput`When it is non-zero, "→ Source Size/xK" is displayed, but the second target and quality are not displayed. Now it is changed to display "Basic target → Reduce size → Second target · Quality Basic/Second" only when it is dual-enabled and RTX video super resolution, such as "RTX video super resolution · 4K→1080p→2K · Quality 1/2"; after it is turned off, it will be "RTX video super resolution · 4K · Quality 1". Delete the no longer used "Source Size" entry.
- Test Tool: Remove the above retired GPU `stage`/`stage-boundaries`/`stage-capabilities`/`stage-image`pattern and three old scripts.`veyra_sr_quality_tests`reserve`dual`, new:

| model | examine |
|---|---|
| `dual-restore` | SDR input and output are transparent; HDR 2560×1440→basic 4K→1080p→second 4K, both restores meet the restoration clamping bound for their respective bases:\|Output − Bilinear (Basic)\| ≤ 0.5×203/80+0.05; the basis of the second time is the area average of the first linear result |
| `dual-boundaries` | 4K source→Basic 4K→720p→Second 2K (output is smaller than the source), native NR of the same combination goes first; 2K source→Basic 4K→75% (2880×1620) non-integer reduction is consistent with the average CPU area |
| `dual-capabilities` | Quality 1–4 × 1080p source second 5K/6K/7K/8K, plus 720p reduced with 21:9, 24 groups in total, each group actually Evaluate twice |
| `sr-image` | A single picture is a real processed picture for A/B:`<dir> sr-image <input.png> <name> <quality0..4> <target> <lower\|off> <second target> <second quality> [video\|still\|capture]` |

`scripts/acceptance/dual-sr-ab.py`Replace the old A/B: Use the native 4K reference image to generate three sources: soft 4K, native 2K, and native 1080p, compare single and dual PSNR/SSIM, gradient sharpness, and SR stage median GPU time, and output 1:1 crop; dual use cases force checking of Evaluate twice per frame.`dual-sr-ui.qml`Add three card summary assertions,`sr-stage-ui.py`Pass the screenshot path to the fixture.

verify:`build.py`Reprogram product/i18n/test target,`stage_app.py`Replace the running directory EXE/QML with a new file. The product EXE and the test EXE are consistent in the build and running directories SHA by SHA. GPU `dual`, `dual-restore`(The first time is 1.2771, the second time is 1.2718, and the limit is 1.319),`dual-boundaries`(Non-integer reduction of maximum difference 1LSB),`dual-capabilities` 24/24 all exited 0; EffectChain, PresetLibrary, RepairPreset passed; QtQuick 117/0/1 skipped; i18n 0 failed,`extract.py --check`Missing 0 (2690 items). All 16 assertions in the real interface passed, no QML errors, screenshots`tests/claude-codex-review-20261028/dual-controls.png`. log`logs/claude-codex-review-20261028/`. 

Picture A/B (`reports/claude-codex-review-20261028/ab/gta-t780|gta-t95/`, GTA VI native 4K two frames, all quality 4, PSNR/SSIM is based on the original 4K as a reference):

| source | Way | t780 PSNR / SSIM / ms | t95 PSNR / SSIM / ms |
|---|---|---|---|
| Native 1080p | Double three times (no AI) | 45.82 / 0.9932 / – | 49.72 / 0.9919 / – |
| Native 1080p | Single → 4K | 43.38 / 0.9759 / 6.4 | 44.33 / 0.9721 / 6.2 |
| Native 1080p | Dual 4K→1080p→4K | 41.13 / 0.9673 / 13.4 | 41.80 / 0.9564 / 12.7 |
| Native 1080p | Dual 4K→1440p→4K | 42.43 / 0.9729 / 18.4 | 43.28 / 0.9653 / 17.5 |
| Native 2K | Double three times (no AI) | 48.63 / 0.9957 / – | 51.86 / 0.9941 / – |
| Native 2K | Single → 4K | 44.76 / 0.9805 / 12.6 | 45.74 / 0.9781 / 12.6 |
| Native 2K | Dual 4K→1080p→4K | 42.04 / 0.9701 / 21.4 | 42.93 / 0.9632 / 20.1 |
| Native 2K | Dual 4K→1440p→4K | 42.79 / 0.9741 / 23.0 | 43.68 / 0.9684 / 25.9 |
| Native 2K | Dual 8K→1440p→4K | 42.88 / 0.9738 / 24.3 | 43.61 / 0.9679 / 27.0 |
| Soft 4K | Not super resolution (input) | 41.65 / 0.9780 / – | 43.85 / 0.9744 / – |
| Soft 4K | Single original size | 40.91 / 0.9706 / 28.1 | 42.77 / 0.9664 / 27.9 |
| Soft 4K | Dual 4K→1080p→4K | 40.71 / 0.9640 / 32.6 | 42.23 / 0.9619 / 35.1 |
| Soft 4K | Dual 4K→1440p→4K | 40.12 / 0.9658 / 37.1 | 41.90 / 0.9616 / 40.1 |

In all groups of two frames, the PSNR/SSIM of double is lower than single. The gradient sharpness of all RTX outputs is higher than the reference; double is higher than the single shot except for the 1440p case of native 1080p t780 (0.00968, single 0.00973) (same group reference 0.00736, dual 1080p 0.01006). The GPU time of the SR stage is about 1.2–2.9 times that of a single pass. There are subtle differences in enlarging and cropping: the edges of road signs and window frames in dual 1080p are harder and the dark edges are more obvious, and the text is not clearer than single shot; dual 1440p is close to single shot. PSNR/SSIM favors unsharp results (not super resolution or bicubic higher than all RTX outputs), which only represents the fidelity to the original image, not a subjective image quality conclusion; only two frames, one game, stand-alone RTX 5070. Complete data is in the same directory`ab.json`. 

Additional comparison (same directory`extra.json`, same source and reference, quality 4): before the second time, it was closer to single shot but still lower when it was only reduced to 75%/90% (native 1080p t780 42.68/43.02, single shot 43.38), the second time was close to 4K original size restoration, SR stage 20.6–36.9ms. First exceed to 8K and then shrink back to 4K in the linear light accurate area. All four groups are higher than single shot (native 1080p t780 44.03/0.9799, t95 45.06/0.9766; native 2K t780 45.23/0.9835, t95 46.28/0.9809), the sharpness is closer to the reference, and the SR stage is only 1–3ms longer; after using floating-point USM to sharpen back to the single-shot sharpness, it is slightly lower than the single-shot. Using single floating point USM sharpening to the same sharpness as dual 1080p, the four sets of PSNR/SSIM are higher than dual (such as native 1080p t780 42.72/0.9743 vs. 41.13/0.9673). That is, on these materials, double approximates a high-overhead sharpening; "super resolution to higher and then shrink" is the only method tested that simultaneously improves fidelity, that is, the single-layer "then shrink" replaced by double, which`SrResolve`The path is still in the code. PIL's UnsharpMask discards small differences as integers below 100%. The first round of matching results based on this has been invalidated and floating point USM is used instead.

Not fixed: SR output in current plan is always equal to work size, EnhanceGraph's`SrResolve`Re-shrinking the path will not be executed but not deleted; EnhanceGraph size log (`three-step prescale=`) and some comments in EffectChain/EnhanceGraph still use the old three-stage statement. Ordinary 8K+NR+VFG is not protected according to user instructions, and the original dangerous combination is not re-run.

Follow-up: The user then chooses to make "super resolution to higher and then shrink" an option.`SrResolve`Re-enabled, logs and comments have been changed, see [Supersampling Options](SR_SUPERSAMPLE_2026-10-28.md). 
