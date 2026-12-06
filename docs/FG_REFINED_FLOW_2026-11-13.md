# DLSS / FSR / ANR frame generation access refined optical flow (2026-11-13, Claude)

- **Background**: Users reported that frame generation easily blurs out the UI, flickers the UI, and flickers the edges of the screen during high-speed motion. They chose "Add Fine Optical Flow First".
- **Branch vs. Baseline**: Branch `claude/fg-refined-flow-20261113`, based on main `3682f8a`. 
- **Directory**: working tree `worktrees/claude-fg-refined-flow-20261113`, build `build/claude-fg-refined-flow-20261113`(tag 2.1.5-refined-flow-test).
- **Status**: Not submitted, not merged into main, not pushed/published.

## What has been changed

### turn out to be

- XeSS uses renderer frame generation, and when "optical flow" is selected as the motion source, refined optical flow (Edge Shield) is used:
  - `FlowRefine`: Select the vector of adjacent 3×3 blocks that best matches the previous frame by pixel; NVOF comes with a forward and backward consistency check, and AMD optical flow uses `FlowClaim`. 
  - `FlowFill`: If the corresponding pixel cannot be found (the background exposed after being blocked), borrow the vector of adjacent trusted pixels.
- DLSS / FSR / ANR are in the picture frame generation, using block-by-block copying. `baseFlow_`; Out-of-bounds or high-cost vectors are cleared directly.

### Now

- **Enabled Scope**:`flowRefine_` Change to "XeSS renderer frame generation" or "in-image frame generation" to enable them, but only for backends that use optical flow motion; VFG comes with motion estimation, which is not involved.
- **Motion source**: Motion input of frame generation in the picture (`EnhanceGraph.cpp` (the one shared by DLSS, ANR, and FSR) is used instead when refinement is turned on. `fgBaseFlow_`. it is related to `baseFlow_` The units are the same (current → previous frame, working resolution pixels), and the respective scaling conventions of ANR and DLSS remain unchanged.
- **Set normalization**:`EnhancementSettings::activeVideoSettings` Reserved for all frame generations that use optical flow motion `fgMotionRefine`. XeSS still only takes effect when the motion source is "optical flow"; VFG and zero motion return to default.
- **In-place application check of the image**: The frame generation in the image also requires reconstruction when the "Edge Shield" changes, because the refinement comes with textures and calculation steps, and will change the direction configuration of the NVOF.
- **Log**: New `graph FG motion: refined NVOF (FlowRefine+FlowFill, forward-backward)` A type of record; XeSS still writes `present-sink FG motion: …`. 
- **interface**:
  - The prompt for "Edge Shield" on the list page is changed to "DLSS, FSR, ANR frame generation, and XeSS with 'optical flow' selected as the motion source takes effect"; the word "XeSS" is removed from the node page.
  - The lexicon of the four languages replaces two items in place without rearrangement.
- **Switches and Defaults**: The switch is still "Edge Shield" (`fgMotionRefine`), is enabled by default and is saved in the interface preferences as before.
- **test**:
  - `RepairFgTests` New `-hud` Measurement mode: Overlay a stationary stripe UI on top of a high-speed panning detail texture. Each generated frame outputs the UI area, the left and right 48-pixel edge bands, and the internal average absolute error. The benchmark is the parsed intermediate frame, and the content moved in at the edge also has accurate true values.
  - Added provider parameters `fsr`. 
  - No new passing threshold will be added.

## cost

- **Extra overhead for each pair of frame generation**: When using NVIDIA optical flow, refinement will turn on the forward and backward consistency checks, and NVOF will run one more reverse optical flow, plus the three calculation steps of Refine, Fill, and Adapt. It is estimated that each pair of frame generation takes about 1–1.5 ms more GPU, including `gpuFlowP95Ms`. This round only has synthetic testing, and there is no time-consuming part of actual testing.
- **Video Memory**: Approximately optical flow size × 13 bytes + working size × 4 bytes. Approximately 60 MB at 1080p optical flow, 4K output, factored into video memory budget estimate.

## verify

### Single test

| test | result |
|---|---|
| effects chain | 475 passed, including rewritten Edge Shield use cases: DLSS/XeSS/FSR/ANR/VFG five backends × optical flow/auto/zero motion |
| repair contract | 308 |
| VFG settings | 683 / 0 |
| Default | 629 |
| Scheduling | 179 |
| interface contract | 3 |
| QML quick test | 199 / 0 / 0 |
| translate | 2797 items, missing and placeholder issues are 0 |

- There were two failures when the QML quick test was run for the first time: one was that the export screenshot directory did not exist (a test environment problem); the other was `test_rendered_spring_text`, a menu spring assertion known to fail intermittently. After creating the directory, re-run everything and everything passed.

### GPU

use `veyra_repair_fg_tests`, 1920×1080, NVIDIA Optical Flow, native RTX 5070.

- **Regression**: DLSS 2X, DLSS 3X, ANR 2X, FSR 2X, and ANR precise motion 2X under real optical flow, the generated frames are all valid; use cases with the debugging layer turned on have 0 errors.
- **Pure Translation**: The error of ANR refined optical flow (0.743 for edges, 0.322 for inside) is almost equal to the exact motion (0.736 / 0.322).

`-hud` Measurement, 2X, mean absolute error (0–255), averaged over 10 generated frames:

| rear end | Edge zone: finishing / not finishing | UI Area: Refinement / Not Refinement | internal |
|---|---|---|---|
| ANR | **0.80** / 5.08 | 7.12 / 6.97 | 0.322 / 0.322 |
| FSR | **0.27** / 2.64 | 9.54 / 9.38 | 0.246 / 0.246 |
| DLSS | 1.40 / 1.40 | 0.84 / 0.84 | 0.66 / 0.66 |

### Conclusion and boundaries

- **Edge Flicker**: The edge error of ANR and FSR is reduced by 84–90%. It turns out that the out-of-bounds vector is cleared and the edge area is treated as static; the refinement retains the true motion.
- **DLSS is basically unchanged**: DLSS frame generation also has its own optical flow inside, and the vector we send has little impact on it. It also handled the UI well in this test.
- **The ambiguity of the static UI cannot be solved by refinement**: When surrounded by high-speed moving textures, the vectors inside and around the UI are biased. There is no correct zero vector in the 3×3 candidates, and the error increases slightly by about 2%. Additional UI automatic protection is required (directly compare the previous and next frames, determine static pixel motion, set it to zero and close it).
- **Not Covered**:
  - AMD FidelityFX optical flow (walk `FlowClaim`) did not run `-hud` Measurement.
  - The actual machine effect and the actual GPU time consumption need to be compared by the user through manual entry.

## document

- **Patch Script**:`E:/项目/Veyra/reports/claude-fg-refined-flow-20261113/`
  - `patch_refine.py`, `patch_refine2.py`, `patch_catalog.py`, `patch_test_hud.py`. 
- **Testing and staging script**: in the same directory
  - `stage_refine.py`, `cpu_qa.py`, `gpu_refine.py`. 
- **Result**: In the same directory `GPU.json`, `CPU-QA.json`, `STAGE.json`, `SHADERS-CHECK.json`. Shaders 88 all consistent with this build.
- **Test Copy**:`tests/claude-fg-refined-flow-20261113/app`. 
  - Hard-linked from the current main test program.
  - main program `fac1630c…`, the frame generation test program, the two QML files, and the lexicon are private copies.
- **Manual Entry**:`tests/claude-fg-refined-flow-20261113/Start refined optical flow test.cmd`, using the copied independent configuration.
