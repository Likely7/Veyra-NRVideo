# Single-layer three-stage super resolution takeover record (2026-10-28)

> **Subsequent correction on the same day**: This article’s single-layer "first down → super resolution → then shrink" is now history. The current implementation is basic SR → reduce the first AI result → second SR, ordinary 8K does not impose 4K restrictions, see [True Dual SR](DUAL_SR_PLAN_2026-10-28.md). The old verification only proves that it was implemented at that time, and does not mean that the current chain has been verified.

> Subsequent users encountered machine freezes in the final 8K output + NR + VFG combination; this record only retains the short test facts at that time and cannot be used as a basis for the stability of the combination. The current test directory has been updated to the protective version. For evidence, restrictions and verification, please see [Subsequent records of the whole machine stuck.](SR_STAGE_FREEZE_2026-10-28.md). 

Users requested to take over Claude's unfinished super resolution function. Have read the dialogue and field changes, and completed according to the last confirmed range: **Single layer, RTX video super resolution, first reduced to → super resolution to → and then reduced to **. There is no expansion of this round into multiple layers, multiple AI inferences, DLSS/FSR three-stage or detailed mixing. branch `claude/sr-stage-20261028`, baseline `7b0b64b`; Main will not be merged, pushed, or released in this round.

## Function and use

- Super resolution cards for professional lists and super resolution nodes for node mode are shared. `SrStageEditor.qml`. 
- Decrease first: off, 720p, 900p, 1080p, 1440p, or manual 50–90% (slider 5% step, release to submit); processed according to the source ratio.
- super resolution: retain 2K, 4K, 5K, 6K, 7K, 8K targets. Re-reduction: no reduction, source size, 2K to 7K; reasons for invalid size combinations are given.
- Two examples: blur 4K → first reduce to 1080p → RTX video super resolution 4K; native 2K → RTX video super resolution 8K → then reduce to 4K.
- The interface shows the actual applied dimensions; two new parameters are passed for presets, mode sessions, and independent exports. The non-RTX video super resolution backend disables two lines and retains the saved value for switching back.
- By default, first drop, then shrink, the original single-step rule is maintained. The new feature will lose native detail that was filtered in the first downstage; there is no guarantee of improvement in HUD, subtitles or clear 4K footage.

## What Claude has done

Settings and size planning, processing image resources and GPU passes, preset formats, bridging/QML, translation, image A/B and the first round of testing have been written, but have not yet been submitted and completed. The original plan and original test report are retained in [Program](SR_STAGE_PLAN_2026-10-28.md), [Claude Implementation Report](SR_STAGE_REPORT_2026-10-28.md). The original reported GPU time consumption and PSNR/SSIM were Claude's data at the time and cannot be regarded as independent performance measurements of this round.

Save the 33 modified files and binary patches before taking over by SHA to `E:/项目/Veyra/archives/codex-sr-stage-handoff-20261028/claude-uncommitted.zip`, reviewed item by item. start tag `checkpoint/pre-codex-sr-stage-handoff-20261028`. Other branches and user data remain unchanged.

## Take over the repair

1. **The connection between NR first and reduced output**: The old global verification requires that the NR size does not exceed the final working size. The new process can finally output the 4K source to 2K, but the advanced NR is still processed in 4K; therefore, the legal combination is rejected. Added real GPU boundary test to reproduce first `invalid NR extent`, cultivation base press `desc.nrFullExtent(0)` Verification, without reducing NR resolution and without bypassing each layer size verification. After repair, 6 frames of the same combination were actually processed through.
2. **Export Process Protocol**:`EnhancementSettings`The additional fields change the shared memory layout, and the independent export protocol is upgraded from 11 to 12 to prevent old workers from interpreting new parameters according to the old layout. Real D3D12 NVENC export verifying freeze values, actual SR dimensions and full framerate.
3. Supplemented the GPU test of 24 RTX video super resolution size/quality combinations, NR first, final size smaller than the source, non-integer area retraction; real interface acceptance coverage node mode.

The first expansion of the interface test mistakenly believed that entering node mode would bring in the SR of the list; the product contract actually entered an empty graph for the first time. The failure receipt has been retained, and the corrected test fixture passed first `addEffect("sr")` Retest after adding nodes, and do not modify the empty graph behavior of the product. The first time only the clearly identified test process of this round is terminated, and the user software is not stopped.

## This round of verification

Reuse `E:/项目/Veyra/build/claude-screen-recording-20261022`, MSVC/Ninja concurrency 2, each build ≤900 seconds; test each process ≤300 seconds. Main commands:

```text
python E:/项目/Veyra/tmp/claude-sr-stage-20261028/build/build.py veyra_qml_ui veyra_sr_quality_tests veyra_export_workflow_tests
python scripts/acceptance/sr-stage-ui.py --task codex-sr-stage-handoff-20261028
python scripts/i18n/extract.py --check
```

The remaining directed tests are conducted by `reports/codex-sr-stage-handoff-20261028/run.py` Start; the exact parameters, exit code, and time consumption are in the same directory as JSON, and the logs are in `logs/codex-sr-stage-handoff-20261028`. 

| examine | Results of this round |
|---|---|
| EffectChain, RepairPreset, PresetLibrary, RepairContract, UI i18n, QtQuick | Six groups exited 0; contract 272 items 0 failed, 0 translations were missing |
| `stage-boundaries` | Failed before repair, exited 0 after repair; source 4K first native NR/final 2K, and non-integer retraction actual processing passed |
| `stage` | SDR first decreases the area reference, SDR/HDR then decreases, HDR basemap/brightness check exits to 0 |
| `stage-capabilities` | 24 combinations passed: Quality 1–4, 5K/6K/7K/8K per step, 4K decompressed, 720p→4K, 21:9 |
| Original single-step SR integration test | Exit 0, covering original size video repair, quality difference, pre-color grading, DLSS and FSR paths |
| Independent export | Two real NVENC tasks each have 4 source frames/4 encoded frames; the outputs are 2560×1440 and 3840×2160 respectively, independently checked by ffprobe |
| actual interface | List/node operations, manual scaling, invalid item prompts, backend switching, shutdown recovery; see FINAL.json for the final receipt |

The first four groups of GPU runners use the same stdout log name. The first few groups of stdout are overwritten by the subsequent groups; the exit code/end mark of each group is retained in `gpu.json`, each group of independent GPU event logs still corresponds to the tests directory. The runner has switched to using case serial numbers and does not rerun tests to fill in old output.

## Delivery and boundaries

Shared test run directory:`E:/项目/Veyra/tests/claude-sr-stage-20261028/app`, which can be run `veyra_qml_ui.exe`;When replacing EXE/QML in this round, create a new file first to avoid writing through the official donor hard link. Finally, confirm that the running directory component is consistent with the donor manifest, and the Main.qml injected by the test has been restored.

This round does not occupy the capture card or connect to a real host. The video memory peak value, long-term dynamic image quality, end-to-end delay, main binary pixel-by-pixel comparison have not been redone, and it has not been expanded to support full graphics cards. Claude Pictures A/B show some 2K→8K→4K cropping that is slightly over-sharpened; this is a limited sample and cannot promise that all old games/movies will be sharper. The loss of native HUD details caused by first drop remains clear.

Final machine receipt:`E:/项目/Veyra/reports/codex-sr-stage-handoff-20261028/FINAL.json`. The current official 2.1.1 package and GitHub Release remain unchanged.
