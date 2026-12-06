# 2.2.3 Merge into local main (2026-11-29 night)

User request: Review, integrate and merge the NR and other fixes made by Google (Antigravity) and Codex since yesterday with Claude's fix into main, leaving a clean workspace. Integrate branch `claude/integrate-main-20261129`, working tree `worktrees/claude-223-stabilize-20261129`, build `build/claude-223-stabilize-20261129`. Not pushed, not released.

## merged branch

| branch | head | content |
|---|---|---|
| `claude/auto-config-20261129` | `87e6f532` | Google 2.2.3 revamp `06cac58c` (`feat/veyra-2.2.3-overhaul`) + Claude stabilization (`claude/223-stabilize-20261129`) + One-click adaptation/automatic configuration + 2.2.3 performance solution and two rounds of Fable 5.2 review and repair |
| `codex/nr-model-lab-20261129` | `8037f083` | Native NR adjustment and model laboratory: A 168-axis, B 86-axis, layer-by-layer image quality fine-tuning, NR before and after color correction, residual layer, NVIDIA optical flow grid 4/2/1, recipe, image/video export |
| `claude/perf-diagnostics-followup-20261128` | `6ad62171` | The content has already been checked into the stable branch, and only its work records will be merged this time. |

## unincorporated branches

- 11-26/27 Codex GitHub follow up on NVIDIA 1080i candidate fixes in the branch (`codex/github-interlace-*` etc.): The 1084-line padding of #316 increases the read frame P95 from 1.063 ms to 1.134 ms; the 1082-line candidate does not fix the chroma. Codex has decided to stay in the branch when doing the 2.2.2 integration (`docs/INTEGRATION_2.2.2.md`). The remaining commits of this batch of branches have been merged into main through GitHub.
- `claude/perf-diagnostics-20261127`: Codexed `19e11bcd` replace.
- Lecram Two Line, AverMedia Diagnostic Archives: Still on hold.

## Conflict handling principles

Community PR #325 "NR Overlay" brought in by Google revamp (Default v30, Session v25,`.nr-residual-stack` side file), and Codex’s "residual layer" are two sets of implementations of the same function. Codex's reader is already v30/v25 compatible on a field-by-field basis.

**Unified implementation using Codex. ** The format is v31/v26,`.nr-lab` files, old formats and files can still be read. Google’s data structure (`NrStackControls`, `nrStackStrengths`, `createStack`, `nrStackBases`) and its slider interface are all deleted.

**Remaining Google and Claude changes retained:**
- NR last layer direct writing video frame (constant 40/41)
- barrier batching
- AMD NR inference multiplexing
- Edge patching requires optical flow
- AMD optical flow half-resolution/pyramid reconstruction judgment
- Parameters that take effect in real time: HDR curve, DoVi, FSR sharpness, stabilizer, residual control
- Long path compact side files (PR #331)
- New additions to video memory estimation: video denoising, RIFE, edge patching
- Colloquial copywriting for NR interface

Processed item by item:

- **Downsampling + proxy coding fusion. ** A new one has been added on both sides. `NrDownsampleEncode.hlsl`, take the Codex version: first round according to FP16 and then encode the proxy, which is consistent with the original two-step path byte by byte. When the fusion channel cannot be built, go back two steps. The host code also follows the conditions of the Codex and only writes descriptors and dispatches when the channel exists. Our LDS half-precision packaging (`Lanczos2Reduce.hlsli`)reserve.
- **`NrResidualComposite.hlsl`. ** The Codex version has been ported with Google's direct writing encoding and Oklab stacking algorithm. Two additions are made based on it: 1:1 size direct fetch (2 reads instead of 8);`NrMapLab` The new signature of (the caller precomputes the cube root). Constant layouts are 0–39 native, 40/41 direct encoding, 42 onwards image quality fine-tuning, and `kNrFineTuneConstantOffset` consistent.
- **Remove or disable the true NR layer that is relied upon by the residual layer. ** The Codex version will play the fade-out animation first and then be rejected by the verification, and the card will stop in the transparent state. Instead, retain Google’s "If you are dependent, prompt directly and do not play animations". Depend on judgment and change to sum `validateChain` Consistent: Reject only if a later enabled residual layer is no longer preceded by a real layer. Google original will also reject it if there are other layers of reality in between. The prompt text uses the existing "residual layer requires an enabled real NR layer before the residual layer" in Codex.
- **Reset the residual layer. ** The layer is still a residual layer, only the overlay strength, change limit, detail overlay and change amount are restored to default. A node reset of Codex will turn it back to the real inference layer.
- **Residual layers do not show the "Anti-Flicker" group. ** The residual layer in the figure is not stabilized in the time domain.
- **The name is unified as "NR residual layer". ** The list button, effect list, and time-consuming details have all been changed, and 2 new translations in 10 languages have been added. "Overlay intensity" and "detail overlay" take the translation of Codex.
- **Export worker process shared memory version. ** Ours is 18, Codex is 19, and changed to 20 after merging.
- **test. ** Google's stacked unit tests are rewritten into Codex data structures; v30/v25 write tests are replaced by Codex's v31/v26 and old format migration tests; compact side file tests are retained.

## Build

CMake will silently discard it in console code page 936 `CMakeFiles/rules.ninja`, project script `scripts/acceptance/build-recording-handoff.py` It has been recorded here. This time the performance is the new target report `unknown build rule`. Change to first `chcp 65001` Call cmake again, see the script `tmp/claude-integrate-main-20261129/build.ps1` and `regen.ps1`. 

## Verification (RTX 5070, standalone; data in `tmp/claude-integrate-main-20261129`, `tests/claude-223-stabilize-20261129/runs`)

**Build and Static Check**
- Full build: 538 steps, 0 errors, 2 concurrency, 359 s.
- Glossary:`scripts/i18n/extract.py --check` There are 4062 entries in total, 9 languages, 0 missing translations, and 0 placeholder issues; another 13 old entries (Google overlay interface) that are no longer used by codes have been cleared.

**Unit test, all 21 groups passed**
- Original 18 groups + `veyra_nr_lab_recipe_tests`, `veyra_repair_preset_tests`, `veyra_frame_analysis_tests`(23 items).
- Use the 2.2.3 beta session sample saved by Codex to run the old format migration: v25 session, v30 default can restore the residual layer, the old file is not overwritten, 6 items.
- `veyra_nr_model_settings_tests` There is an assertion restored according to the current rules, the reason is:
  - For 8K, AMD, NR only exported scenes with optical flow, optical flow should be 1080p budget. The original assertion of main is 1080p.
  - Codex once changed main's current code (optical flow according to source size) to the source size. After merging, I followed Google's "Only NR uses optical flow when AMD optical flow follows NR", so it was changed back to 1080p.

**GPU shader test, all passed**
- `veyra_nr_downsample_encode_gpu_tests`, `veyra_nr_temporal_gpu_tests`, `veyra_repair_shader_tests`. 
- `veyra_nr_correction_gpu_tests`: 63 items each for FP32 and FP16, including "When the control is turned off, the output is consistent with the 2.2.2 official version of the shader."
- Two things were discovered and corrected during the merger process:
  - **Lanczos downsampling accuracy. ** The LDS half-precision packaging of Google Wave 7 will round the horizontal intermediate results to FP16, and the FP32 that does not meet the patch test requirements will be accurate to 1e-5 (the subsequent shadow failures are joint failures). Change back to single precision LDS. This change has no measured performance gain and may be one of the sources of the previous "fixed ΔE difference in NR output from 2.2.2".
  - **Regulate test stack overflow. ** We expanded the constant array to 42 for direct-write encoding, and the Codex is 56. After merging, 56 constants were written into an array of 42, and the test crashed (0xC0000409). Change back to Codex writing.

**Qt Quick interface test**
- 308 passed, 2 failed, 1 skipped.
- The 2 failed BeautyListDeletes also failed on the original 06cac58c build and were not introduced this time.
- The one item with more passing numbers is the new Model Lab interface test in Codex.

**Codex Model Lab Real Return**
- Run with the real NGX runtime library in the private run directory: 17 items for preview, 10 items for tiled large-scale images, and 60 items for NR before and after color correction, all passed.

**Real program (private running directory, probe injection)**

| scene | result |
|---|---|
| 4K files, effects all off | 30 frames, 0 errors |
| VFG High 2X | 1081 for all release, 0 rejection, 60 frames, desktop heartbeat minimum 265 frames |
| Single layer NR + residual layer | log `[nr-stack] layer=2 composite=3840x2160 baseLayer=1 bypass=false`; First layer marked "Dependent"; GPU ready P95 9.18 ms, about 0.2 ms more than single layer NR |
| User scenario: 4K, VFG high 3X, window | After 3X exceeded the budget, it was reduced to 2X (1826 pairs), 59–60 frames, and the desktop heartbeat was up to 18.8 ms, consistent with the stabilization branch |

Each of the above groups has 0 errors and 0 warnings.

**Default NR path comparison 2.2.2** (same 4K file, single layer NR 1080p)

| Version | GPU priority | Ready P95 Neutral | GPU usage |
|---|---|---|---|
| 2.2.2 Official version | real time | 8.68 ms | 20.3% |
| Merged version | real time | 7.95 ms | 19.7% |
| Merged version | High (now default) | 8.97 / 9.05 ms | 21.1 / 21.2% |

The merged version is not slow under the same priority, and the speedup mainly comes from NVIDIA optical flow and also follows the NR size. The approximately 1 ms extra for high priority is the cost of giving up the GPU to other programs.

## GPU usage display (#435)

2.2.3 Changes to D2: Change the reading to sum across processes according to a single engine node (luid/phys/eng/engtype) and take the busiest node, which is consistent with the task manager algorithm. The old algorithm added all nodes together by engine type.

Local verification method: capture interface readings at the same time (probe, every 0.5 s), PDH counter collected according to the same query (every 1 s, calculated offline according to the new and old algorithms respectively), and nvidia-smi.

| scene | interface | task manager algorithm | 2.2.2 Algorithm | nvidia-smi | Interface vs. Task Manager point-by-point difference (median/maximum) |
|---|---|---|---|---|---|
| All effects are off | 7.5% | 7.5% | 7.5% | 8.0% | 0 / 0.2 |
| VFG High 2X | 63.1% | 62.7% | 62.7% | 61.0% | 0.6 / 3.5 |
| Single layer NR | 21.1% | 21.1% | 21.1% | 21.0% | 0.1 / 1.2 |
| NR + residual layer | 22.2% | 22.2% | 22.2% | 22.5% | 0.2 / 1.4 |

There are 1 3D node and 6 Copy nodes on this 5070, and the busiest one is always the 3D node; the total copy engine is up to 7.7%, so the old algorithm is only 0.1 higher here. In #435, 4090 shows 95–100% when the full effect is turned off. This situation cannot be reproduced by this machine, and the reporter needs to confirm with a new version.

## Codex NR code review (subagent read-only review `8037f083`, not revised, left for follow-up)

No P0 (crashes, data corruption, security issues) found. The weight table 254 axes / 718 areas / indexes are checked by the script and there is no out-of-bounds. Other versions or tampered DLLs will fall back to the original weight due to hash mismatch. No writing to disk, no changes to DLL files.

**P1 (conditional, frequency needs to be confirmed by actual measurement): The isolation state will not be lifted. ** `DlssNrRuntimeAdapter.cpp:852–866`: The module whose weight has been changed is `FreeLibrary` If it is still mapped (for example, the overlay holds a reference), it will be permanently isolated.
- After `load()` (`:493–502`) Even the original weights refused to be loaded, and NR was eventually turned off, but the interface prompted "Original weights have been used".
- After the module is unmapped,`:601` All recipes are still rejected and ~260 MB memory pages are retained until reboot.
- Only possible if Model Labs is enabled.

**P2: **
1. When only DLAA uses optical flow, the selected NVIDIA optical flow grid does not take effect.`prepareNvofGrid` exist `dlaa_` Run it before filling it out (`EnhanceGraph.cpp:929` / `:543`). 
2. The hash is recalculated on the engine thread every time the Model Lab slider is released: 276 MB DLL + 148 MB resource (twice) + two full copies. Author log ~150–400 ms, may be longer on slow machines.
3. The recipe only checks the axis ID and |v| ≤ 1024, not checked according to the range of each axis (`NrModelLabSettings.h:29,85`, `NrEditingCodec.h:37–54`). Out-of-bounds values can be loaded, and then each map construction will fail and the original weight will be rolled back.
4. `replaceModel` (`:74–83`) has no capacity check and currently relies on the caller to ensure safety.
5. When processing extremely large images into blocks, super resolution, frame generation, RTX video HDR and beautification will be silently removed (`TiledImageProcessor.cpp:29–35`); In the past, turning on super resolution would clearly report an error.
6. New wait condition for pause/picture screenshot may keep save request after interface 30 second timeout (`EngineController.cpp:2550–2556` / `Export.cpp:77`). 
7. `sameSnapshot` Don't compare `activeNvidiaFlowGrid`, the display of the actual grid may not refresh (`PlayerUiFacade.cpp:64`). 
8. Applying an old preset without model lab data will clear the current recipe (`EffectChain.cpp:723`). 

## Still unresolved (not related to this merger, previous records will be used)

The longest pause for hot switching is about 10 s; the capture card initialization pause; U2 (1:1 RTX video super resolution repair will still be deleted) to be determined by the user; the items that have not been done in the performance plan (A3/B9/C4/D5, independent present thread, etc.) see `docs/PERF_IMPL_2.2.3_2026-11-29.md`. 
