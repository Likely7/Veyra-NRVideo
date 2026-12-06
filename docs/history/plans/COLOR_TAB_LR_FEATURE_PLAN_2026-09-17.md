# Color Tab (Adobe LR Feature Alignment + .cube LUT) Implementation · v4

Date: 2026-09-17 (v4: Color correction chain **all moved forward before all effects**, single fusion pass, can be completely turned off)
Status: **The plan is finalized; P1 is the only scope of authorization; T0/T1/T2a has been delivered, and construction will be carried out in the order of this version starting from T2b**

Locked decision (2026-09-17 user approval):

1. The original "default" page is deleted at the code level and no entry is left;`last-applied.v1` and `user-presets.v1` **Keep but no UI**;
2. Color presets support **save/name + import/export files** (delivered within P1);
3. **Lens blur will not be done** (it does not have a depth source, it will be cut directly without entering any stage);
4. **Only P1 will be done this time**, P2–P4 are not authorized; "Only show changed" is canceled and replaced with one-click restoration at the top.
5. **All color correction chains are moved forward** (Added on 2026-09-17): White balance/exposure/curves/HSL/black and white/grading/calibration/LUT all fall into
   **Before all effectors**, act directly on the source linear graph; **No redundant links will be added** - all merged into the same pass,
   If you want to do subsequent clarity/dehazing/sharpening/grain/vignetting, you must also do it in the same pass, and no new pass is allowed.
6. **Color chain can be completely closed**: Color page to main switch. The link **does not exist** when closed (no resources created, no dispatch,
   Do not change downstream sampling points) = zero overhead, for users who want ultra-low latency.
scope:

1. Delete the **Preset** page in the "Parameters and Presets" window (**code level deletion, leaving no entry**) and replace it with the **Color** tab;
2. Colors are organized according to the adjustment panel of Adobe Lightroom (compared to 15.5), **adjusted in the floating point linear domain, without 8-bit filters**;
3. Support import `.cube`(1D/3D), and allows users to **save/name color presets** for easy per-game switching;
4. HDR content is processed according to HDR standards (BT.2100 / BT.2408), rather than rigidly applying SDR parameters;
5. Incidentally modify the enhanced panel's **NR Protection Area → NR Culling Area + Feathering Slider** (currently unavailable).

Not in scope: AI Masks (Subject/Sky/People/Landscape), Brush/Depth Masks, Generative Removal and Content Aware Fixes, Content Credentials, ICC Soft Proofing/Gamut Warnings, Camera DCP Profile Library, Process Version.

---

## 0. Conclusion Summary

- It can achieve **functional alignment + parameter semantic alignment + professional-level look and feel**; it cannot achieve **pixel-by-pixel equal to Lightroom** (camera profiles, tone mapping, and AI models are all closed-source black boxes). Any suggestion of "exactly the same" is a lie.
- Color grading was run on **existing FP16 linear workmap** (`EnhanceGraph` The working texture would have been `R16G16B16A16_FLOAT`), so the "high precision" item **does not cost extra delay**; what does cost delay is the number of passes and the number of full-resolution reads and writes. Anti-color banding is implemented according to the three principles of "floating point link + high-precision LUT + output jitter".
- HDR is done according to the standard: linear light adjustment, PQ/HLG uses BT.2100 EOTF conversion, SDR reference white continues to use the existing **203 cd/m²** (BT.2408) contract in the code, and exports and recalculates/annotates MaxCLL / MaxFALL.
- The named preset is a **Color Appearance Preset** (with LUT reference) and does not restore the old enhancement parameter preset page.

---

## 1. Research results: Adobe Lightroom latest version benchmark (2026-09-17 actual reading official page)

Source (actual reading from browser, not second-hand paraphrase):

- `helpx.adobe.com/lightroom-classic/desktop/introduction-to-lightroom-classic/whats-new.html`(Page marked Last updated **Aug 4, 2026**)
- `.../process-and-develop-photos/image-tone-color.html`, `color-mixer.html`, `lens-blur.html`, `enhance-details.html`, `masking.html`
- Timeline cross-check: The Lightroom Queen "15.5" (2026-08-03), "15.0" (2025-10-28)

**Current versions: Lightroom Classic 15.5 (August 2026)**, Lightroom desktop 9.5 / mobile 11.5.

| Version | Color grading/editing related changes |
| --- | --- |
| 15.5 (2026-08) | Mask adds **Feather/Edge** refinement slider; crop opacity; Render to DNG |
| 15.4 (2026-06) | Improved subject selection accuracy; duplicate image detection; Faces panel |
| 15.3 (2026-04) | **Film-inspired preset group**; AI editing background execution; PSB |
| 15.2 (2026-02) | Edit in Firefly; WebP |
| 15.0 (2025-10) | **Point Color adds Variance**; Assisted Culling; Crop and zoom; Catalog upgrade |
| 14.4 / 14.2 | Enhance no longer forces new DNG; Distraction Removal; **Adaptive Profiles** |

Key points: **15.5’s color slider set is consistent with 14.x**. This year’s new additions focus on mask refinement, AI assistance, and presets, so there is no problem of "falling behind in versions" according to the LR organization panel.

---

## 2. Full list of LR adjustment functions → Our trade-offs (v2 update)

**Phase**: P1 = first version delivery, P2/P3/P4 = follow-up; "Don't do it" = make it clear that it will not be implemented and write down the reasons.

### 2.1 Profile/White Balance

| LR function | Our approach | Stage |
| --- | --- | --- |
| Camera Profiles, Adaptive Profiles, Profile Volume | No DCP/camera configuration file library; instead provide self-developed "rendering base" drop-down (none/neutral/film feel), assuming the responsibility of "setting the tone first" | P3 (optional) |
| Color temperature/hue, white balance preset, neutral gray straw, automatic | Do it all. White balance follows the CAT (Bradford/CAT16) adaptation matrix in the **scene linear** domain, not RGB gain; the scale is clearly marked as **relative values** (video/capture does not have camera as-shot semantics) | P1 |

### 2.2 Brightness/Color

| LR control | Our approach | Stage |
| --- | --- | --- |
| Auto, exposure, contrast, highlights, shadows, white, black | Do all 7 (linear domain exposure + smooth zoned tone curve); "auto" based on histogram analysis | P1 |
| Histogram + Alt crop preview | Do (GPU downsampling + low-frequency statistics readback, with per-channel cropping hints) | P1 |
| Vibrance, saturation | Single pass, done in a perceptual space that maintains brightness (see darktable `colorbalancergb`, with skin tone protection) | P1 |
| Texture, clarity, dehazing | **Merged into the same pass from the source** (local contrast/dehazing is completed in the same dispatch using neighborhood sampling), no new passes will be added; the side effects of dehazing on night scenes/highlight content will be separately accepted | P2 |

### 2.3 Curves/Color Mixer/Point Color

| LR control | Our approach | Stage |
| --- | --- | --- |
| Parametric curves (4 zones + 3 range splits), point curves (RGB + single channel), presets | Do it all. The curve is baked into **FP16, 1024 items 1D LUT** (per channel), GPU samples once, no 8-bit quantization | P1 |
| Targeting Alignment Tool (TAT) | Do | P2 |
| HSL three pages: Hue/Saturation/Brightness × 8 colors | Do it all, use overlapping smooth weights in the hue range to avoid hard edges and color bands | P1 |
| Color page (another grouping by color) | Another set of UI groupings with the same parameters, zero additional algorithm cost | P1 |
| Black and white color mixer (8 colors + auto + TAT) | Do it all, share hue weights with HSL | P1 |
| Point color: eyedropper, hue/saturation/lightness shift, **Variance**, range, visualization range | Make 6–8 sampling points, weighted by chromaticity distance; the "visualization range" is made into an overlay debugging layer | P2 |

### 2.4 Color Grading/Calibration/Effects/Details

| LR control | Our approach | Stage |
| --- | --- | --- |
| Color grading: shadows/midtones/highlights/global color wheel + blending + balance | All done (self-drawn color wheel + H/S/L value box) | P1 |
| Calibration: Shades (green-magenta), red/green/blue primary colors (hue/saturation) | Fully done (3×3 primary color matrix + shadow tint) | P1 |
| Effects: Grain (amount/size/roughness), Vignette (amount/midpoint/roundness/feather/highlight), cropped vignette | do (refer to darktable `grain` / `vignette`), press v4 **Incorporate into the source pass**; the particles will be reprocessed through NR/SR/frame generation from now on. The acceptance must be compared with the actual look and feel. If it does not meet the standards, it will be rolled back to not doing it. | P2 |
| Detail: Sharpen (Amount/Radius/Detail/Mask) | Do (USM + halo suppression + edge gradient mask), also merge into the source pass; the sharpness will be superimposed with NR/SR, and superposition acceptance is required | P2 |
| Details: Noise Removal (Brightness/Color, etc. 6 items) | Partially done: two levels of brightness/color real-time denoising; severe denoising continues to use the existing **DLSS-NR**, the UI is marked "AI denoising is borne by existing enhancements", and the LR model is not reversed | P2 |

### 2.5 Optics / Lens Blur / Mask / Repair

| LR function | Our approach | Stage |
| --- | --- | --- |
| Manual: distortion, vignette, edge removal (purple/green edge + quantity) | Do (Hue Keying + Edge Diffusion) | P3 |
| Lens Profile (auto-corrected by EXIF) | Only the file playback path is: EXIF lens → Lensfun (LGPL-3); ** capture card does not have EXIF, no false option is given** | P3 (optional) |
| Lens blur (bokeh shape, blur amount, cat's eye, enhancement, focus range, subject/point focus, visual depth, brush refinement) | **Don't do it** (2026-09-17 user decision): The prerequisite is deep inference, and the product currently does not have any depth sources (no DirectML/ONNX/TensorRT), it is not worth introducing a model for it | — |
| Linear Gradient/Radial Gradient Mask | DOCUMENTED, **UNAUTHORIZED** (Evaluated separately if needed) | Undecided |
| Brushes/Color Range/Brightness Range/Depth Range Mask | Not doing it yet | — |
| AI mask (subject/sky/background/landscape/object/person) | **Don’t do it**: Requires segmentation model + temporal consistency, the cost far exceeds the color grading itself | — |
| Repair/Clone, Content-Aware Removal, Generative Removal, Dust Removal/De-reflective | **Don’t do it**: Locally generated video frame-by-frame repair is unrealistic; the cloud solution conflicts with local player positioning | — |

### 2.6 Enhancement/HDR/Presets (modifications explicitly requested this time)

| project | in conclusion | Stage |
| --- | --- | --- |
| Denoise / Raw Details / Super Resolution | Already have corresponding capabilities (DLSS-NR / sharpening denoising / DLSS·RTX Video SR·FSR), the color page is only for entry and explanation | — |
| HDR editing and output | Do it according to the HDR standard (see §5), without using SDR semantics | P1 |
| Soft Proofing/Gamut Warning/ICC Print Simulation | Don't do P1–P3 (requires ICC engine with reference display semantics) | — |
| **Color Presets (user named, switch by game)** | **Do**: Save / Save as / Rename / Overwrite / Delete / Quick drop-down switch / **Export to file / Import from file**; content = full set of color parameters + referenced LUT (path + intensity + input space) | P1 (Core) |
| Original "Preset" page (NR/SR parameter preset) | **Code level deletion, leaving no entrance** (including the default drop-down of the main window daily mode, see §8) | P1 |
| History/Snapshot | Undo/Redo + "Hold to see original" + Single slot A/B snapshot; full history panel P3 | P1/P3 |
| Copy/paste color settings | Do | P1 |

### 2.7 .cube LUT

Specification points (Adobe Cube LUT Specification 1.0):`TITLE`, `LUT_1D_SIZE` / `LUT_3D_SIZE`, `DOMAIN_MIN`/`DOMAIN_MAX`(default 0/1),`#` Comments; data are 0–1 float triples; **First component (red) changes fastest in 3D data**; Common sizes 17/33/65.

Implementation requirements:

1. Supports 1D and 3D; size, domain, number of rows, and NaN are all checked. If unqualified **reject import and retain the original file**.
2. GPU side = `Texture3D`(**RGBA16F, not using 8 bits**) + **Tetrahedral interpolation** (precision first; 65³ can be degenerated to hardware trilinear to save bandwidth).
3. Single 65³ LUT ≈ 4.4 MB video memory; simultaneous loading limit of 8 + LRU cache; landing `runtime_local/luts/*.cube` + manifest (name, origin, size, SHA-256).
4. Controls: Intensity, input space (Cineon Log / sRGB display reference / PQ), enable switch; fixed order "After color grading, before grain".
5. only accept `.cube`; `.3dl/.mga/.look/.csp/HaldCLUT` Explicitly not supported.

---

## 3. UI design: color tab + accordion fold (v2 update)

### 3.1 Structure

- "Parameters and Presets" window tabs: **Enhancement/Motion/Color/Export** (the entire "Presets" page has been deleted).
- Color page = top toolbar + scrollable organ grouped list.
- **Top toolbar**: Color preset drop-down (+ save/save as/rename/delete/**export to file/import from file**), import LUT, **one-click restore (return to neutral, retain one undo opportunity)**, press and hold to view the original image, copy/paste color settings, undo/redo.
  - Press approval: **Cancel the "Only show changed" switch**; replace it with "One-click restore" at the top and "Reset this group" by right-clicking each group.

### 3.2 Grouping order (consistent with your screenshot)

1. Light 2. Color 3. Curves 4. Mixer (HSL/Color/Black and White) 5. Color Grading 6. Detail 7. Effects 8. Optics 9. Calibration 10. Point Color 11. LUT

### 3.3 Control specifications (aligned LR operating habits)

- **Group header**: left folding triangle + name; right **eye** = bypass for this group (grey = not enabled). Click to collapse/expand; right click = Reset group/Copy group.
- **Slider row**: label + value box (can be input) + slide rail; dragging takes effect in real time; **double-click to reset**; Alt+drag for refinement; direction key ±1 step;`Home` Return to neutral.
- **Color Wheel**: Self-drawn (GDI+), center drag = Hue/Saturation, H/S/L value boxes next to it.
- **Curve**: self-drawn grid + control point addition, deletion and drag + channel drop-down + "flatten curve".
- **LUT**: List (name/size/strength) + import + input space dropdown.
- **Status Memory**: Folding state, scroll position, and last used color preset are stored. `ui-preferences.v1`. 
- **Accessibility**: All Go `dip()`;Tab order is in visual order; each control is equipped with a human-language help text (followed by `installDialogHelp` style).

### 3.4 Color preset (newly added, switch by game)

- List + "Save current settings as default" (name ≤48 characters, if you have the same name, you need to confirm overwriting) + Save as + Rename + Delete.
- Default content: all color parameters + LUT reference (path + intensity + input space); **not including** NR/SR/frame generation and other enhancement parameters (that belong to equipment/image quality, not appearance).
- storage:`color-looks.v1`(Text format, bad files are retained and not overwritten); **Export/Import `.vpcolor`(P1 delivery)**, for sharing and backup.
- When switching presets, the graph will not be rebuilt or the capture will not be reconnected. Only the uniform and LUT resources will be updated.

---

## 4. Precision and color band: Why is it not a "filter" and will it reduce delay (new chapter)

### 4.1 Bad practice vs our approach

Bad practice (necessary saturation): Source → 8-bit sRGB → 8-bit LUT → 8-bit output, each step of quantization is cutting information.

Our approach:

1. **Full Link Floating Point**:`EnhanceGraph` The working texture is originally `R16G16B16A16_FLOAT`(Linear light), the color correction pass is done directly on this layer, **no 8-bit intermediate texture is added**.
2. **LUT High Precision**: Curve baked FP16/1024 item 1D LUT; 3D LUT with RGBA16F + tetrahedral interpolation; no 8-bit LUT used.
3. **The order of operations is learned based on color**: exposure/white balance is multiplied and divided in linear light; contrast/curve/grading is done in the display reference field or logarithmic field with a clear mounting field, and arithmetic is never performed directly on the PQ/HLG code value.
4. **Output jitter (dither)**: Add triangular jitter before 8-bit SDR rendering/export, turning quantization error into uncorrelated noise instead of color banding.
5. **Source color banding optional mitigation**: P2 adds optional "deband" filtering (gradient detection + low-amplitude noise, refer to libplacebo/mpv's deband). The UI and logs make it clear that it only alleviates, but does not repair, source quantization.

### 4.2 Will it significantly increase latency? --No; the cost comes from the number of passes, not the bit depth

- The working diagram is originally FP16 → "Adjust in linear floating point" **does not increase bandwidth**; changing to FP32 will only double the bandwidth.
- The real overhead is "one more read and write for each additional full-resolution pass". v4 decision: **Only one chain, only one pass**,
  Positioned before all effects, so it works at the **source resolution** (1080p source ≈ 1/4 pixel of a 4K working image).

| Add new job | Target elapsed time (RTX 5070) |
| --- | --- |
| Color pass (white balance/exposure/curve 1D LUT/HSL/black and white/grading/calibration/3D LUT, single dispatch) | 1080p source ≤ 0.15 ms; 4K source ≤ 0.35 ms |
| Histogram statistics (downsampling + readback every 200 ms) | ≈ 0 |
| **When turning off the main switch** | **0 ms (pass does not exist)** |

Relative to 4K60’s 16.6 ms, the fixed cost is about 0.9% for 1080p sources and about 2.1% for 4K sources. New `GpuStage::Grade` time, advance
`player-timing` / `capture-timing` log (with existing `gpuSrP95Ms` / `gpuNrP95Ms` tied); over budget press
3D LUT Tetrahedral → Hardware Trilinear → Turn off the sequential downgrade of LUT and write logs, **silent downgrade is not allowed**.

---

## 5. HDR is made according to HDR standard (v2 rewrite)

Current Status (Code Facts): The project already has an HDR contract - `MediaFileSource` / `ColorMetadata.h` Parse mastering, MaxCLL, MaxFALL;`HdrToneMap.h` Used **203 cd/m² (SDR Reference White for BT.2408)** with HLG 1000-nit reference display; preview differentiates between "Native HDR Bypass Display" and "HDR→SDR Enhanced". The color module must follow this contract.

### 5.1 Workspace and transformation

- Workspace: **Scene Linear + BT.2020 Primary Colors + FP16**, allowed above 1.0 (HDR highlights not clipped).
- HDR input: PQ uses BT.2100 EOTF (0.0001–10000 cd/m²), HLG uses BT.2100 OOTF (1000-nit reference display, system gamma); **First parse out the absolute brightness semantics and then perform linear operations**.
- Output: Press sink to re-encode back to PQ/HLG, or take the existing HDR→SDR path; write down the transfer function and peak source in the log at each step (continue to use `hdr-metadata` log style).

### 5.2 Definition of each control under HDR

| control group | How to use HDR |
| --- | --- |
| exposure | Linear light multiplier 2^EV, reference white/peak changes with metadata, does not change relative content |
| White balance/calibration | Linear light CAT / 3×3 primary color matrix, the scope is consistent with SDR |
| Contrast / Highlight / Shadow / White / Black | Make a partition curve in the **logarithmic domain or linear domain**, the reference point = SDR reference white 203 cd/m² and the content peak; do not add it directly to the PQ code value |
| curve | Explicitly mount domain: Default is "Logarithmic domain (Cineon/ACEScct style)", optional PQ domain; UI marks the current domain |
| Color Mixer/Point Color/Color Grading | Do it in a perceptual space that maintains brightness (OkLab or ICtCp, one is specified and programmed during implementation), and HDR color gamut mapping is processed according to BT.2408 graphics white and BT.2020 containers |
| LUT | Input space must be selected: **Cineon Log (default, Creator LUT)** / sRGB display reference (SDR content or SDR reference domain mode) / PQ; wrong combination is rejected and prompted, **Silent pressing of sRGB to set HDR is not allowed** |
| Grain/Vignette | After the linear domain is generated, it is normalized and superimposed according to the brightness to prevent the dark parts from being lifted up by the particles. |

### 5.3 Metadata and Export

- Color correction changes the peak value and content brightness distribution → When exporting, recalculate and write MaxCLL / MaxFALL** (test if possible); if the mastering peak value cannot be measured, retain the original value and mark it as "not updated", and silently writing static metadata that is inconsistent with the actual value is not allowed.
- Subtitles/OSD are graphic white (BT.2408 graphic white) and do not participate in color grading or grain/vignetting.
- Maintain the existing distinction: HDR native bypass display ≠ HDR → SDR enhancement; SDR results must not be passed off as HDR under any circumstances.

---

## 6. Technology insertion point/persistence

### 6.1 Insertion position (three entrances share one picture)

**v4 order (all moved forward, only one chain)**:

```
Source (capture card / file / picture)
  → Upload + YUV/package format → Linear FP16 (source resolution)
  → [Color pass] White balance · Exposure · Curve · HSL/Black and White · Color Grading · Calibration · 3D LUT ← The only color correction before the effector
  → SR (DLSS/RTX Video SR/FSR, optional)
  → NR (DLSS-NR, optional) → Residual synthesis
  → frame generation (DLSSG/XeSS/FSR, optional)
  → Zoom blit → Subtitle/OSD synthesis (not involved in color grading) → sink (preview/screenshot/export)
```

Reason (execute according to your judgment): The earlier the color correction is in contact with the original picture, the effect will be on the real source pixels, not those after NR reconstruction/SR amplification
pixels; at the same time, it is cheaper to do color grading at the source resolution. The price is written in §10: From now on, the effector will see a **image with appearance**.

**Master switch semantics**

- New `ColorSettings::enabled`(When T2b is implemented, the default is **Off**, which is consistent with the product strategy of "the first startup effect is all off"); it is automatically turned on when changing any color parameters (consistent with the interaction of the NR/super resolution switch), and the UI must display the status.
- When turned off: **no creation** of color pass resources, **no dispatch**, the input sampling points of downstream SR/NR point directly back to the uncolored linear graph → consistent with the link before this round pixel by pixel (one of the acceptance items), the overhead is 0.
- Turning on/off belongs to **Link Shape Change**: allows reconstruction of the graph (same level as NR/SR switch), but **changing the color parameters itself does not rebuild**,
  Only update uniform / LUT resources (`ColorSettings::enabled` yes `sameVideoConfiguration()` comparison item,
  The remaining color fields are excluded).
- The three entrances (preview/screenshot/export) share the same picture and the same pass; when exporting `enabled` Follow the current settings with parameters.

### 6.2 Setting up models and persistence

- New `struct ColorSettings`(White Balance/Light/Color/Curves/Mixer/B&W/Point Color/Grading/Detail/Effects/Optics/Calibration/LUT), merged `EnhancementSettings`. 
- Color field added `sameVideoConfiguration()` The **exclusion list**: only update uniform/LUT resources when changing color, **do not rebuild the image or reconnect the capture**.
- Placement:`color-settings.v1`(current) + `color-looks.v1`(named preset)+ `runtime_local/luts/` + manifest. 
- `PresetStore` schema v17 → v18 (end of line appended, old files readable); after the default page is deleted,`user-presets.v1` Read only for migrations, no more UI.

### 6.3 Open source transfer (implement AGENTS "If there is open source, just move it directly")

| source | license | use |
| --- | --- | --- |
| darktable | GPL-3.0 | `lut3d`(.cube analysis + tetrahedral interpolation),`colorbalancergb`, `filmicrgb`/`sigmoid`, `grain`, `vignette`, `cacorrect`, `shadhi` |
| libplacebo | LGPL-2.1+ | `pl_lut_parse_cube` Analytical comparison; deband reference |
| OpenColorIO | BSD-3-Clause | CUBE parsing and DOMAIN processing reference |
| Lensfun | LGPL-3.0 | Lens configuration file (file playback path only) |

Each write `THIRD_PARTY_NOTICES.md`(Warehouse, fixed commit, license, change files, instructions), it is forbidden to change the name without marking it.

---

## 7. Repairs made with this time: NR culling area + feathering (source code has been checked)

Current Facts:

- `ProtectionSettings::featherPixels` **Already exists** (default 2,`validate()` 0–32 allowed), presets are also serialized;
- Parabola is already in use:`shaders/NrResidualComposite.hlsl` inside `protection = smoothstep(0, featherPixels, edge)`, the unit is **working resolution pixels**;
- But the settings panel does not expose this value (only checkbox 206 "NR Protected Area", buttons 213 "Framed Area", 214 "Clear Area"), and the user only gets a 2 px transition - the equivalent of a hard edge on a 4K working image. So "the edge is too hard to use" is a fact.

Modification content:

1. Change name:`NR protected area` → **`NR rejection area`**(checkbox 206, count text `NR elimination area · n/4`, change the button to "frame selection/clear culling area", help 206/213/214 and `SettingHelp.h` Article 19).
2. Added **feathering slider**: 0–64 px (working resolution pixels), with "≈ screen height x.x%" displayed in real time next to it, the default value is 2 → **12 px**; the value box can be input, double-clicked to reset, and the arrow keys can be fine-tuned.
3. The help copy should write clear semantics: elimination area = **NR changes are eliminated/suppressed in this area, and the original image is retained**; only NR, super resolution and frame generation are not protected (consistent with the existing implementation).
4. Synchronous relaxation `validate()` to 64 (same field and same unit, default schema does not need to be migrated).
5. Acceptance: Feathering 0 / 12 / 64 under two working resolutions of 1080 and 4K. There are no hard edges in the three-speed comparison screenshots;`TiledImageProcessor` The tile overlap must be ≥ maximum feathering to avoid tile boundary piercing.

This item is an **independent small change** and can be accepted and packaged separately from the color page.

---

## 8. Deletion list of default page (code level deletion, no entry left)

1. `apps/veyra/SettingsWindow.cpp`: Default page full page (static 1105, drop-down 300, naming 301, button 310–315, static 1106),`refreshPresets()`, 300/301/310–315 branch in WM_COMMAND, setting window `store` use;
2. `apps/veyra/SettingsWindow.h`: `presetNames()` / `presetAt()` export interface;
3. `apps/veyra/ui/AppShell.cpp`:**Default drop-down for daily mode in main window `DailyPreset`**(The same is the default entry: Control + `refreshDailyPresets()` + WM_COMMAND branch + help text + layout slot) are deleted together;
4. `apps/veyra/ui/SettingHelp.h`:Help entry for id 301/310–314;
5. `apps/veyra/ui/AppShell.cpp` tab array `L"Default"` → `L"color"`; 
6. Default driven items in related smoke/contract tests (default schema round-trip tests are retained, but no longer driven from the UI).

Reserved but **no UI entrance** (2026-09-17 confirmed):`last-applied.v1`(Start automatically applying the last enhanced parameters),`user-presets.v1`(Read-only migration to prevent old user files from being accidentally deleted). These two items retain **behavior** and do not add or retain any interface controls or shortcut key entries.

---

## 9. Implementation and acceptance (v3: only P1 will be executed this time)

### P1 (first version delivered)

Color page framework (organ/roll/state memory), named color presets, white balance, light, color (vibrance/saturation), curves, color mixer (HSL + black and white + color page), color grading, calibration, LUT import (1D/3D + intensity + input space), one-click restore + hold to see original + copy/paste + undo redo, full floating point link + output jitter, HDR button §5. Code-level deletion, NR elimination area + feathering on the default page and daily default drop-down.

**P1 milestone disassembly (in order of independent acceptance)**

| milestone | content | independent acceptance point |
| --- | --- | --- |
| T0 | Delete default page + delete main window daily default drop-down + help/layout cleanup (§8 list) | There are no more default entries in the code; the old `user-presets.v1` / `last-applied.v1` Still able to read, behavior unchanged |
| T1 | NR culling area rename + feather slider (§7) | 1080/4K × Feathering 0/12/64 Contrast no hard edges; tile overlap ≥ Maximum Feathering |
| T2 | `ColorSettings` Data model + persistence (**completed, T2a**); single fusion pass on the source side + master switch + `gpuGradeP95Ms` (T2b) | Changing parameters does not reconstruct the graph;`gpuGradeP95Ms` ≤ 0.15 ms @1080p source / ≤ 0.35 ms @4K source; ribbon test passed; pixel-by-pixel consistent with the old link when the switch is turned off |
| T3 | Color page UI framework (organ folding, slider + value box, double-click reset, grouped eyes, one-click restore, state memory) | UI contract testing (hit/drag/keyboard/DPI/collapse memory) |
| T4 | Panel Fills: Light, Color, Curves, Mixer (HSL/Color/B&W), Color Grading, Calibration | Single shader test for each panel + real machine comparison screenshots |
| T5 | LUT import (verify/cache/manifest/input space) + color preset (save/name/switch/delete + `.vpcolor` Import and export) | Bad LUTs are rejected and the original files are retained; the default is remembered after reboot; the switch does not rebuild the image |
| T6 | HDR standard processing + metadata + three-entry consistency + full regression and delivery report | HDR PQ/HLG one round each; preview/screenshot/export pixels are consistent; old preset files are readable |

acceptance:

1. New GPU time consumption: 1080p source ≤ 0.15 ms, 4K source ≤ 0.35 ms (including histogram), given `gpuGradeP95Ms` compared to baseline;
1b. **When the main switch is turned off**: no dispatch/resource for color pass is generated, and the preview output is consistent with the construction "before this round" pixel by pixel (compare screenshot + frame hash);
1c. **Effect input change verification**: The same material, the same NR/SR/frame generation settings, compare the three levels of "no appearance/weak appearance/strong appearance (large curve + LUT)"
   Whether the NR is stable, whether there are new artifacts in the SR, and whether the frame generation is still continuous; if there is obvious degradation, the restrictions must be written clearly in the document and UI, and the default setting is not allowed to be the strongest;
2. Gradient sky test image (8-bit source + high intensity curve + LUT) **No new color band**: compared with ungraded, using 10-bit export for quantitative inspection (script + visual);
3. Preview/screenshot/export pixels under the same parameters are consistent within the tolerance;
4. Changing color parameters does not trigger image reconstruction or reconnection capture (log `revision` unchanged, no reset);
5. HDR: One round each of PQ and HLG materials. The MaxCLL / MaxFALL exported after linear domain color correction is consistent with the actual one; the wrong selection of the LUT input space will be rejected and a prompt will be given;
6. Color preset: save/name/switch/delete/memory after restart; switch to non-rebuild image;
7. NR culling area: feather 0/12/64 contrast + 1080/4K no hard edges; tile overlap ≥ max feathering;
8. The old default file (v17) is readable and will not be lost; there is no default entry in the settings window (including the daily mode drop-down).

### P2 / P3 / P4

- P2: Texture/Sharpness/Dehazing, Sharpen + Light denoising, Grain + Vignette, Spot Color, TAT, Histogram clipping hints, optional debanding filtering.
- P3: Optical manual three-piece set, Lensfun lens profiles (file path only), full history panel with named snapshots, preset file import/export.
- Canceled: Lens blur (no depth source, user decided not to do it on 2026-09-17).
- Unauthorized: Linear/radial gradient masks and other items beyond P1, please open new solutions if necessary.

---

## 10. Risks and clear don’ts

**risk**:

1. **The picture seen by the effector has been changed** (the biggest cost of v4): DLSS-NR / RTX Video SR / FSR / DLSSG are all trained on "natural pictures",
   Putting strong curves/strong LUTs in front of them may cause NR judgment changes, SR artifacts, and frame generation discontinuities. 1c acceptance item has been added to §9,
   And the main switch is turned off by default - in the worst case, the user can turn off color correction and return to today's picture.
2. Wrong mapping of LUTs on HDR (input space selection + rejecting wrong combinations + logging).
3. Curve/color wheel is a new self-drawn control and requires UI contract testing.
4. The look and feel is different from LR (both the documentation and UI state "semantic alignment, not pixel-by-pixel reproduction").

**Explicitly not done**: AI mask, brush/depth mask, generative removal and content recognition repair, content certificate, ICC soft proofing/gamut warning, camera DCP profile library, Process Version, and the canceled "Only show changed" this time.

---

## 11. Decision-making status and construction preparation

**Confirmed (2026-09-17)**

1. `last-applied.v1` / `user-presets.v1` Retain but no UI (no controls or shortcut key entries remain);
2. Color presets support saving/naming **+ importing/exporting files** (delivered within P1);
3. Lens blur **not done**;
4. This time only P1** (T0–T6) will be done, P2–P4 is not authorized; the color band filtering remains in the P2 list and is not authorized.
5. (v4 added) Color correction chain **all moved forward before all effects**, **single fusion pass, no new link**;
   The color page provides a **master switch**, when closed, the link does not exist and has zero overhead (2026-09-17 user command).

**Pre-start (according to project rules, do it before starting work)**

1. Construction is carried out in an isolated branch. A Git archive point (checkpoint branch) is established before starting work. P1 does not merge main during the whole process;
2. First implement T0 / T1 on the isolation branch (two independent small changes, each can be accepted first);
3. Updated for each completed milestone starting from T2 `docs/WORKLOG.md`(command, result, log path, failure and repair), unverified items should be written as "not executed";
4. After all is completed, it must be submitted for manual acceptance: only when the acceptance is passed can the main merge be allowed; release will be authorized separately.

**Current status (ending on 2026-09-17, replacing the "waiting to start" above)**: P1 is already in the isolation branch
`codex/color-tab-p1-20260917` Implementation completed, T0–T5 are all implemented, T6 except "Export recalculation MaxCLL/MaxFALL"
All done and evidence left behind. Item-by-item status, measurement data (color grading GPU cost A/B, three-entry PSNR), the actual data removed in this round
Defects and manual acceptance steps see `docs/COLOR_TAB_P1_DELIVERY_2026-09-17.md`;Execution flowchart `docs/WORKLOG.md`. 
**The branch has not been merged with main and has not been released**. It will be authorized separately after passing the manual acceptance.
