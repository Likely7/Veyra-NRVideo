# Color Page P1 Delivery Report (2026-09-17)

Isolate branch:`codex/color-tab-p1-20260917`(**main is not merged, not released**, waiting for manual acceptance)
Save point:`checkpoint/color-p1-archive-20260917` (= `65e69b3`)
plan:`docs/COLOR_TAB_LR_FEATURE_PLAN_2026-09-17.md` (v4)
Execution record:`docs/WORKLOG.md`(Press T0→T6 one by one, including commands and failure repairs)

---

## 1. Delivery content

| milestone | state | evidence |
| --- | --- | --- |
| T0 Delete default page/daily default entry | Finish | Code level deletion;`veyra_ui_contract_tests` exit 0 |
| T1 NR culling area rename + feathering | Finish | Cull area feathering 0..64;`--smoke-settings` Step assertion feathering to the engine |
| T2a `ColorSettings` + schema v18 | Finish | `veyra_repair_preset_tests` All passed (including v17 migration use cases) |
| T2b source single fusion color pass + master switch | Finish | GPU contract 10 items (off switch/neutral byte by byte equal to old link) |
| T3 color page UI framework | Finish | Organ folding + slider/value box + one-click restore/undo + folding position `ui-preferences.v1` v4 |
| T4 Panel Fill (Light/Color/Curves/Mixer/Grading/Calibration) | Finish | 23 CPU Baked Assertions + GPU Step-by-Step Behavior |
| T5 LUT (.cube) import + named color presets + `.vpcolor` | Finish | `veyra_color_lut_tests` / `veyra_color_look_tests` / Smoke Test Steps 51–57 |
| T6 HDR standard processing | **Partially Complete** | Linear domain grading + LUT input space rejection GPU verified; MaxCLL/MaxFALL recalculation **not done** (see §5) |
| T6 three-entry consistency | Finish | `scripts/acceptance/color-three-entry-consistency.ps1` PASS (§4) |
| T6 full return and delivery report | Finish | §6 + this document |

Link (v4):`Source → Linear FP16 → [Color: White Balance/Calibration 3×3 + Exposure + Log Curve + Mixer + Grading + 3D LUT] → SR → NR → Residual → frame generation → blit → Subtitles → sink`. 
Color correction and ingest are integrated in the same dispatch. When the main switch is turned off, there is no table creation, no sampling, and zero overhead.

## 2. The real defects that were easily fixed in this round (all caught during the acceptance process, not a test to make you lose your temper)

1. **Loading `.cube` There will be a probability of crash** (serious):`EnhanceGraph` Use the log after the LUT is successfully loaded
   `std::string(lutNameString().begin(), lutNameString().end())`, two calls return** two different temporary
   wstring**, the interval length is a garbage value → out-of-bounds read → `0xC0000409` fail-fast. GPU contract crashed 2–3 times out of 8 times.
   Changed to one-time UTF-8 conversion. **Any user who selects a LUT in the color page may be affected, which is the most valuable fix this round. **
2. **`.cube` Uploaded staging line spacing does not meet D3D12's 256-byte alignment** (LUT sizes other than multiples of 16
   --2/3/17/33 All of these) → Now align by 256 and write line by line.
3. **Export (video) and large image export (image) do not apply color correction at all**:`VideoExportJob` / `EngineControllerImage`
   structure `EnhanceGraphDesc` Time is lost `color` Field, preview has color correction, export does not. Three-entry consistency acceptance is directly captured
   (Before the modification, screenshot-vs-export was only 19.50 dB, and after the modification, it was 49.29 dB).
4. **The default drop-down and LUT drop-down of the color page are always empty**: Used `SendDlgItemMessageW(window,…)`, while the control hangs on
   scroll panel `body` On, message silence failed,`CB_GETCURSEL` Return -1.
5. **The selected items will be cleared after saving the preset**:`refreshColourLooks()` Fixed reset to "(no preset selected)", click on it immediately after saving
   "Apply" must fail; now the item just written is automatically selected after saving/importing.
6. **`ui-preferences.v1` v3 cannot be read back** (write 6, read 5) + NR The range of the inspector for the elimination area was written incorrectly (fixed at T1).

## 3. Color grading GPU cost (solution requirements `gpuGradeP95Ms` + baseline comparison)

Fusion dispatch cannot be used for color grading on the GPU alone (to separate timestamps, a second dispatch must be split, which violates v4 "single fusion pass").
So using **the same material, the same session, only switching the main switch** A/B, the amount `GpuStage::Color`(= Conversion + Color Correction) p95:

Order:`veyra.exe <clip> --smoke-seconds 20 [--color-grade=1.0]`, take the 8/7 sampling points after stabilization.

| material | closure | +1 EV | Difference | program budget | in conclusion |
| --- | --- | --- | --- | --- | --- |
| 1920×1080 60fps | 0.034 ms | 0.175 ms | **+0.141 ms** | ≤0.15 ms | Pass |
| 3840×2160 30fps | 0.308 ms | 0.639 ms | **+0.331 ms** | ≤0.35 ms | Pass |

Original log:`logs/color/grade-ab/{1080p,2160p}-{off,on}.log`. 
The conclusion is based on reality: this is the increment of the same dispatch, not an independent pass;`player-timing` Therefore no new
`gpuGradeP95Ms` Field, instead give comparative data in this article and WORKLOG.

## 4. Three-entry consistency (preview/screenshot/export)

`scripts/acceptance/color-three-entry-consistency.ps1`(Static pattern, four-wheel operation: screenshot off/on, export off/on):

| index | numerical value | threshold | result |
| --- | --- | --- | --- |
| Screenshot vs exported frame (with color correction on) | **49.29 dB** | ≥36 dB | Pass |
| Screenshot vs Export Frame (Color Off) | **50.30 dB** | ≥36 dB | Pass |
| Differences before and after color correction (screenshot path) | 19.66 dB | <30 dB = visible to naked eye | Pass |
| Differences before and after color correction (export path) | 18.43 dB | <30 dB = visible to naked eye | Pass |

Result JSON:`logs/color/three-entry/ec292b53eb8048648f8887911f50a52d/result.json`. 
The preview itself (the output pixels of the image) is given by `veyra_color_grade_gpu_tests` Assert byte by byte; screenshots go to the same sink.

## 5. HDR and unfinished items

Completed (`veyra_hdr_color_tests`, independent BT.2390 reference implementation):

- **+1 EV = scene linear × 2, and occurs before tone mapping**:`linearError=0.0012` (PQ)/`1.04e-05`(HLG), threshold 0.014;
- **LUT input space does not match and must be rejected**: HDR content selected as sRGB and SDR content selected as PQ will be rejected (`colorLutNotice()` Not empty,
  pixels are consistent byte-for-pixel with no LUT), and pass `colorStatus` Visible in the status panel, not just writing logs.

**Static metadata exported by HDR (partially completed, implemented according to the cover terms of plan §5.3)**

Done: HDR export will write the **MaxCLL / MaxFALL of the source file into MP4 as it is `clli` box**(go
`videoStream->codecpar->coded_side_data`, dropped by FFmpeg movenc), write an extra line when color grading is enabled
`[color-export] … carried over from the source and NOT recomputed … (marked as not updated)` warn.
Evidence (the machine is actually running, the commands and results are in the WORKLOG):

- Source (SEI written in x265):`maxCLL=1000 maxFALL=400`; 
- Export:`side_data_type="Content light level metadata", max_content=1000, max_average=400`, 
  Also retain PQ/BT.2020/HEVC Main10;
- Export with color correction: same metadata + warnings, and the footage is indeed color graded (same frame exported without color correction, PSNR 5.39 dB).

**Incomplete (list truthfully, do not pretend to pass)**

1. **"Recalculate" MaxCLL / MaxFALL** when exporting: a two-pass process that requires "running the full-film histogram before writing the header"
   (Add mastering-display `mdcv` box), this round only did the trick of "bring it as it is + clearly mark it as not updated", and there was no recalculation.
2. ~~Group eyes (per group bypass), point curve editor, black and white mixer switch~~ -- **Completed in "Professional UI Rework"**
   (See §5.1): The group bypass is true bypass (the group is treated as neutral during baking, and the value is retained), and it has been verified at the pixel level;
   Curves is the real editor (Grid/Drag Points/Channels/Flat); the black and white mixer hangs in the "Correction" dropdown of the mixer.
3. Preset export `.vpcolor` Only the parameters and LUT **file name** are included, without the LUT file body (you need to copy it yourself when changing the device) `.cube`). 
4. The interaction between driver overlay (NVIDIA App AI frame interpolation) and color correction has not been measured.

### 5.1 Professional UI rework (newly added after user feedback on 2026-09-17, five batches)

Users reported that "it's all sliders, no classification, and difficult to use". Based on this, the color page was redone based on the Lightroom/Professional Color Panel:

1. **Gradient track + numerical text**: color temperature (blue↔yellow), hue (green↔magenta), vibrance/saturation (blue→green→yellow→red),
   The hue row (rainbow) uses a gradient track; the left label, right value, and lower track of each row; the slider** double-click to reset/Home reset/Alt drag to refine**;
2. **Press and hold to see the original image/copy/paste/undo/redo**: Press and hold to see the original image and use "neutral color correction" (without rebuilding the pipeline),
   Undo stack 32 steps, no history is written during dragging, release and press one line;
3. **Color grading four-color wheel**: self-painted hue/saturation disc + brightness bar + `H/S/L` Readings, 2×2 grid;
4. **Color Mixer Professional Layout**: "Correction" drop-down (Hue/Saturation/Brightness/Black and White) + 8 color point bars, only showing the slider for the selected color system at a time
   (Select "Black and White", which is the black and white color mixer switch);
5. **True Curve Editor**: Grid canvas + draggable control points + RGB/R/G/B channels + flattening, preview and baking are from the same source;
6. **Group eyes bypass** (true bypass, schema v19) + panel default width 320 → 392.

smoke assertion (all exit 0): gradient color track/reset/undo process,`colour wheel drag hue=120.1 saturation=79.8`, 
`luminance bar=-50.0`, `double-click reset pass=true`, `mixer mode=3 blackWhiteAsked=1 applied=1`, 
`curve point added count=3 x=0.50 y=0.75 pass=true`, `curve flatten ... pass=true`, 
`section eye bypass pass=true mask=1` → `restore pass=true mask=0`; 
GPU: `bypassing the bright group renders exactly like the ungraded reference`(byte by byte);
screenshot:`logs/color/ui-preview-wheels2.png`, `ui-preview-mixer.png`, `ui-preview-curve4.png`, `ui-preview-eyes2.png`. 

**Options not yet done**: Further polishing of partition icons, font size and spacing.

## 6. Return and Gate

- `scripts/gates/delivery.ps1`(Rerun again on the final code after UI rework) → **DELIVERY SHORT GATE PASS**
   (`logs/delivery/e41b66176a824c2990bbe28f845cb369/result.json`, including `color-page`, `player-sync`, 
  `controls` etc. use cases);
- 52 test programs were run individually one by one: **45 exit 0**; 7 were not executed due to the need for real hardware/materials or runtime library placement strategies.
   (`capture_tests` capture card,`live_presentation_tests`/`ps5_*`/`hw_import_image` PS5 materials,
  `nr_ampere_tests` quilt `nr-adapter` The "Allow staging/experimental directory only" policy denies,
  `wasapi_input_tests` real endpoint - its `--offline` branch passed);
- Color specialties:`veyra_color_grade_tests`(23 items),`veyra_color_grade_gpu_tests`(passed 8 times in a row),
  `veyra_color_lut_tests`, `veyra_color_look_tests`, `veyra_hdr_color_tests`, 
  `veyra_ui_contract_tests`, `veyra_repair_preset_tests`, `veyra_repair_contract_tests` (191/0). 

## 7. Manual acceptance suggestions (click again in this order)

1. Open any video → Professional mode → **Color** page: Turn on the main switch, drag exposure/contrast/saturation, and watch the picture change instantly;
2. **Curve** group pulls a point, **Color Grading** turns a color wheel, **Calibration** changes a slider;
3. One-click restore → Undo restore (should return to the value before restore);
4. Save a named preset → change values → select it in list → apply (should be restored); export `.vpcolor` → delete → import(should come back);
5. LUT group: Import one `.cube` → Select it → Adjust the intensity → Change the input space (there will be a rejection prompt if you choose the wrong one);
5b. **Eye**: Click the eye on the right side of the group title. This group should be invalidated immediately on the screen (the value is still there), then click Restore;
5c. **Color Wheel/Curve**: drag the four color wheels for color grading and double-click to reset; add points/drag points/double-click to delete points/flatten the curve canvas;
5d. **Color Mixer**: Switch the correction pull-down to "Black and White", the screen will turn to monochrome, and the slider below will change when selecting different colors on the 8-color point bar;
6. **Turn off the main switch**: The picture should be exactly the same as before color correction (delay back to zero overhead);
7. Export a video (with color correction) → Compare the appearance with the preview/screenshot;
8. HDR material (PQ/HLG): After color grading, the brightness should be increased normally without dead white or color inversion.

Main can be merged only after the acceptance is passed; authorization is required for release.
