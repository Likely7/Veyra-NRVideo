# Character edge jelly when XeSS turns on optical flow: Repair plan (2026-10-12, Claude)

## Authorization and Scope

- The user has finished reading J0 (`docs/JELLY_J0_2026-10-12.md`) and then reply "Okay, write a plan and start work." Then he corrected: "It should be a problem with the xess model. Users reported that it would be much better if the optical flow was turned off, so don't worry about that. Just fix it with the optical flow turned on."
- **When only selecting "optical flow" as the motion source** the motion vector handed to frame generation:
  - XeSS present side frame generation (primary goal);
  - By the way, we will fix the defect that "optical flow is not created at all when only FSR frame generation is turned on", which is the same as "optical flow is turned on but not used".
- **No changes**:
  - XeSS "auto" still gives zero vector;
  - The problem of vertical lines on railings is judged by the user as belonging to the XeSS model itself and will not be dealt with;
  - DLSS (it doesn't read vectors), VFG;
  - The optical flow used by NR/super resolution still retains the original verification (project rules: low-confidence vectors handed to NGX must be attenuated);
  - Runtime library, model, driver, default settings, user configuration.
- Rules apply:
  - Archive:`checkpoint/pre-claude-jelly-20261012` (main), `checkpoint/pre-claude-jelly-fix-20261012`(branch head 7fe3ea6), and `archives/claude-jelly-20261012/`(Including `branch-before-fix.bundle`); 
  - exist `claude/jelly-20261012` implementation;
  - The same EXE uses the test switch to do A/B, and the negative optimization is withdrawn on the spot;
  - Each test is run only once;
  - No merge, no push, no release.

## Basis (J0 actual measurement, XeSS side running scenario, contour band error)

| motion input | Medium 27 px/frame | High speed 80 px/frame |
| --- | --- | --- |
| Product optical flow (current situation "optical flow") | 6.88 | 8.21 |
| Product optical flow, turn off pixel-by-pixel clearing | 6.43 | 7.56 |
| Ideal vector (upper limit reference) | 5.47 | 6.01 |

The remaining gap comes from the motion boundary:
- An 8×8 square vector spans between the character and the background;
- The newly exposed background is cleared, or gets the wrong vector.

Finer NVOF grids, full-resolution optical flow, and quality files are all ineffective, so new processing steps need to be added.

## design

After NVOF and before handing it over to XeSS, add a branch only for frame generation.

1. **Vector selection per pixel** (new shader `FlowRefine.hlsl`, optical flow resolution):
   - Each optical flow pixel selects one from the vectors of itself and the surrounding 3×3 NVOF grids: use a 3×3 brightness block to compare the corresponding positions of the current frame and the previous frame, and take the smallest difference;
   - The vector that is biased towards its own grid in case of a draw;
   - Do not clear it and note the minimum cost.
2. **Occlusion Fill** (new shader `FlowFill.hlsl`): 
   - The pixels whose minimum cost still exceeds the threshold indicate that none of the candidates are suitable, usually the background exposed after the character moves away;
   - Find the "matching and closest current color" pixel in 8 directions and a distance of 2-48 pixels, and use its vector to replace the error vector or 0.
3. Use existing `FlowAdapt` Zoomed in to frame generation resolution as motion input to the XeSS present side. NR, super resolution, and DLSS still use the original `baseFlow`. 
4. Only enabled when the following conditions are met: XeSS frame generation + motion source "optical flow" + NVIDIA optical flow backend. AMD optical flow and GPU DIS maintain the original path. test switch `VEYRA_TEST_FLOW_REFINE=0` Restore old behavior for A/B of same EXE.
5. FSR: `EnhanceGraph::initNvof` The creation conditions are supplemented by FSR frame generation. Whether FSR also uses refined vectors will be determined based on actual measurements.

## acceptance

- XeSS side running medium speed, high speed (`veyra_fg_xess_boundary_tests`, each type is run only once):
  - The contour band error of the new path must be lower than the old optical flow, and the goal is to clearly approximate the ideal vector;
  - Distant background errors cannot be worsened.
- A comparison is made on the railing scene (dense vertical bars moving horizontally): the new path is no worse than the old optical flow.
- GPU overhead: same EXE, 4K playback, XeSS plus optical flow, recording GPU ready time before and after switching. The target increases within about 1 ms on the RTX 5070.
- FSR: When only FSR frame generation is turned on and "optical flow" is selected, the log shows that NVOF is actually executed.
- Regressions: Zero bugs in the D3D12 debug layer following the relevant regressions built into the merge (links, renderings, contracts, etc.).
- Delivery: Local beta version for users to watch side running and high-speed footage in real games; write WORKLOG and AGENTS records at the same time.

## risk

- Refinement of brightness matching of optical flow-dependent input maps. You may choose the wrong image for dark areas, strong noise, and repetitive textures; there is a draw bias and a cost threshold to protect you.
- The improvement in synthetic scenes does not equal the same level in real games, and ultimately depends on the user’s perception of the actual game.
