# Supersampling options: retraction after super resolution (2026-10-28)

## User contract

After the user saw the double super resolution review of pictures A/B, he chose to make "first super resolution to a higher resolution, and then accurately shrink the output size" as the basic super resolution option. Tree under construction`codex/dual-sr-20261028`Completed, the user then requested to merge directly into the local main (see FINAL receipt for submission and merge hash); no push, no release, no changes to the actual configuration, SDK, model, and driver, and Lecram is suspended. Dual super resolution is reserved and turned off by default.

For the basis, see [double super resolution review](DUAL_SR_PLAN_2026-10-28.md)"Review Correction" and "Additional Comparison": On the two-frame GTA VI native 4K, all groups of double super resolution are inferior to single-shot; first super-resolution to 8K and then retracted to 4K, the four groups are closer to the original image than single-shot, only about 1–3ms longer.

## Behavior

- Lists are shared with nodes`SrStageEditor`, add "Retract to after super resolution" under "Quality": Do not retract / source size / 2K / 4K / 5K / 6K / 7K, not retracted by default. The "target size" is now the intermediate size of the supersample.
- Only takes effect in single RTX video super resolution (quality 1–4, NVIDIA). When dual-enabled, this line is disabled but the selection is retained, and restored after dual-enabled; DLSS SR, FSR, and other graphics cards maintain the original single path.
- Link: Source → RTX video super resolution to target size → Linear light precise area retraction (HDR is restored by texel first and then averaged) → denoising, frame generation, color correction, and display all run according to the retracted size and do not run on 8K.
- Super resolution does not enlarge or retract when the size is not smaller than the super resolution result. The reason is explained below the actual size. Displayed during operation`1920x1080 → 7680x4320 → 3840x2160`;Card summary such as "RTX video super resolution · 8K→4K · Quality 1".
- Images, video files, capture and export share the same size contract.

## accomplish

- Field inheritance`srOutput`. PresetStore v33+, PresetLibrary v16+, and ChainSession v11+ have saved it and there is no format upgrade; the old single-layer preset has set "rescale to", and now presses supersampling to take effect.
- `runningSrOutput`restore return`srOutput`(Above conditions only);`activeVideoSettings`It is only retained during a single RTX video super resolution, so modifying it under dual startup or other backends will not rebuild the graph; the execution plan is also passed in. GPU reuses original`SrResolve`Retract pass.
- The exported worker shared layout remains unchanged, but the semantics of this field have changed, protocol 13→14, to prevent old workers from silently ignoring retraction.
- Video memory: Supersampled images follow the same WDDM budget access as dual images, texture estimation plus super resolution results RGBA8, SDK reservation (RTX 256MiB, NR enabled 1GiB, VFG 128B per working pixel), and 20% of the available budget is left; if it is insufficient, the transaction will be rejected and the requested size will not be changed. Ordinary single paths maintain the original rules. Reservations are conservative estimates, not SDK peak measurements.
- The log is changed to`supersample evaluate=WxH output=WxH`and`dual reduce=…`, no longer write "three-step"; related comments are synchronized.

## verify

Build:`py -3.11 -I -B E:/项目/Veyra/tmp/claude-sr-stage-20261028/build/build.py`, MSVC/Ninja concurrency 2; 10 products/test targets 134.0 seconds, 3 targets 2.0 seconds after changing the prompt text, all exited 0. The only new warning that appears is EnhanceGraph.cpp which already has C4189 (`st`/`dSize`), also appeared when the file was reorganized earlier.`stage_app.py`Replace the run directory EXE/QML with the new file.

Check script`tmp/claude-sr-supersample-20261028/checks.py cpu|qml|gpu|export`, the receipt is at`reports/claude-sr-supersample-20261028/`, the log is in`logs/`Directory with the same name:

| examine | result |
|---|---|
| EffectChain | 453 items passed, including 13 items of supersampling: 1080p→8K→4K, NR and frame generation in 4K, export/picture at the same size, return to the source size, non-integer 2K, do not retract and report when not zoomed in, double ignore reserved values, DLSS SR/FSR/other graphics cards do not take effect, only reconstruct in single RTX video super resolution |
| PresetLibrary / RepairPreset | 552 items passed; v33/v34 field round trip passed |
| GPU `supersample` | The average maximum difference in CPU area between SDR retraction and the 8K result of the same image is 1LSB; the maximum difference in HDR is 0.031, and the difference is 0; return to the 2560×1440 film source; 1080p→4K→2K; super resolution twice in dual mode and ignore the retained value. q2 2K→8K super resolution stage 5.57ms, with retraction 5.43ms |
| GPU `dual`/`dual-restore`/`dual-boundaries`/`dual-capabilities` | All passed, 24/24 |
| actual export | `sr-supersample` 3840×2160, `sr-supersample-2k` 2560×1440, `dual-sr` 2560×1440, H.264/NVENC 4 source frames and 4 encoded frames each (ffprobe); worker log`supersample evaluate=7680x4320 output=3840x2160` |
| QtQuick / Translation | 117 passed, 0 failed, 1 skipped; i18n 0 failed,`extract.py --check`Missing 0 (2698 items) |
| real interface | 21 assertions passed, no QML errors: list oversampled 8K→4K, closed back to 8K, disabled when double-on, nodes have the same control; the final oversampling 8K→4K+NR+VFG 2X took about 12 seconds, three effects actually ran, video memory 4029MiB/WDDM budget 11175MiB, super resolution P95 2.82ms (quality 1) |

screenshot:`tests/claude-sr-supersample-20261028/dual-controls-supersample.png`(oversampling) vs.`dual-controls.png`(double). The switching sequence of the interface test is first retracted, then double-closed, and finally changed to 8K. There is no 8K final output superimposed NR/VFG at any step.

## Picture A/B (in product picture, quality 4)

`scripts/acceptance/sr-ab.py --mode native`, GTA VI native 4K two frames; PSNR/SSIM uses the original 4K as a reference, and the time consumption is the median of the super resolution stage:

| source | Way | t780 PSNR / SSIM / ms | t95 PSNR / SSIM / ms |
|---|---|---|---|
| Native 1080p | Single → 4K | 43.38 / 0.9759 / 6.7 | 44.33 / 0.9721 / 6.6 |
| Native 1080p | Oversampling 8K→4K | **44.21 / 0.9799** / 7.9 | **45.27 / 0.9769** / 7.9 |
| Native 1080p | Dual 4K→1080p→4K | 41.13 / 0.9673 / 13.5 | 41.80 / 0.9564 / 13.5 |
| Native 2K | Single → 4K | 44.76 / 0.9805 / 11.7 | 45.74 / 0.9781 / 11.7 |
| Native 2K | Oversampling 8K→4K | **45.40 / 0.9835** / 12.9 | **46.52 / 0.9812** / 13.1 |
| Native 2K | Dual 4K→1080p→4K | 42.04 / 0.9701 / 18.6 | 42.93 / 0.9632 / 18.7 |
| Soft 4K | Not super resolution (input) | 41.65 / 0.9780 / – | 43.85 / 0.9744 / – |
| Soft 4K | Single original size | 40.91 / 0.9706 / 25.8 | 42.77 / 0.9664 / 26.1 |
| Soft 4K | Oversampling 8K→4K | 41.33 / 0.9729 / 26.4 | 43.53 / 0.9717 / 26.5 |

Oversampling is higher than single in all groups of two frames, and the sharpness is closer to the reference (native 1080p t780: reference 0.00736, single 0.00973, oversampling 0.00865). When zooming in, there are fewer dark edges on the edges of street signs than single, and significantly less than double. It's slightly softer than single-shot; after using floating-point sharpening to bring it back to single-shot sharpness, the value is slightly lower than single-shot, so it's a "more natural and closer to the original image" option, not "sharper". Soft 4K has the highest score even without super resolution. PSNR/SSIM only represents fidelity, not a subjective conclusion. Complete data and cropping in`reports/claude-sr-supersample-20261028/ab/`. 

## Not done and restricted

- Long-term playback, real card capture, and other graphics card/driver acceptance have not been done; oversampling + NR + VFG only has a short test of about 12 seconds (1080p30 file, quality 1).
- The dangerous combination of the original 8K final output + NR + VFG has not been rerun, and the root cause of the machine being stuck has not yet been confirmed.
- It has been merged into the local main and has not been pushed/released; it is up to the user to decide whether to cancel the double super resolution.`SrResolve`Now reused, it is no longer dead code.
- Only two frames, one game, standalone RTX 5070.
