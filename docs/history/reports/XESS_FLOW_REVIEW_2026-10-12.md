# XeSS turns on optical flow: Codex repair review and forward and backward consistency improvements (2026-10-12, Claude)

## Authorization and Scope

User: "You have no quota. Codex has completed the subsequent repair work, but the actual effect is average. You can review it to see if there is anything that can be optimized. Is it possible that the default optical flow is 1080p? Of course, Codex is still processing other tasks. Don't interrupt him, and don't affect each other."

- **Read only Codex results**: Branch `codex/xess-handoff-20261012`(f0fafdf), its build objects, receipts, and test packages are not modified.
- **Own position in this round**:
  - working tree `worktrees/xess-flow-tune-20261012`, branch `claude/xess-flow-tune-20261012`; 
  - The build, test, log, and report directories are unified into `{build,tests,logs,reports,tmp,archives}/claude-xess-tune-20261012`. 
- **Archive**: Tags `checkpoint/pre-claude-xess-tune-20261012`(f0fafdf), and `archives/claude-xess-tune-20261012/start.json` and `source-before.bundle`(verified).
- **Does not interfere with Codex**:
  - Screen capture, GUI and GPU timing scripts all check for other Veyra processes before starting. Codex run `veyra_capture_cadence_fg_tests`, `veyra_live_presentation_tests`, `veyra_qml_ui` Meanwhile, the script refuses to start and waits.
  - The hashes are checked before reading Codex objects and shaders during build; shaders are copied, not hard-linked.
- **Do not do**: Do not send sub-Agents; do not merge, push, or release.

## 1. Codex implementation review

- **Wiring is correct**, no functional defects found:
  - Resources, descriptors, state transitions, and barriers;
  - NVOF input role:`nvofInA_` is the previous frame,`nvofInB_` is the current frame;
  - Send zero motion when first frame and reset;
  - NR/SR still uses the verified optical flow;
  - The new work is included in the timing of the optical flow phase.
- **Limited effect, due to algorithm not wiring** (see Section 3).

## 2. Is "default optical flow 1080p" the reason: No

- **Product Default**: For 4K sources under real-time NR policy, the optical flow size is equal to the NR size 1920×1080 (`ResolutionPlan`). Each NVOF vector covers an 8×8 pixel block of the 4K picture.
- **Evidence 1, motion error** ("Windowless motion quality test" below, side running 80 px/frame, half resolution → full resolution, that is, 1080p equivalent → 4K equivalent in 1440p test):
  - Optical flow before repair: total EPE 4.69 → 4.47;
  - Codex version: 3.09 → 3.06;
  - This version actually gets worse at full resolution: the background is laterally shifted to reveal an area of 7.6 → 16.7 because the filled search radius is measured in optical flow pixels.
- **Evidence 2, XeSS actual measurement** (J0): Before repair, the optical flow was switched to full resolution, and the contour band error was 8.2148 → 8.1977, basically unchanged.
- **Price**: NVOF 1080p is about 0.84 ms, 4K is about 2.97 ms (09-08 actual measurement); and it will change the optical flow input used by NR.
- **Conclusion**: It is not recommended to change the default optical flow resolution.

## 3. Where is the remaining error?

Added windowless test `veyra_xess_motion_quality_tests`: 
- scene with `veyra_fg_xess_boundary_tests` same;
- Economic products `EnhanceGraph` Read the motion vectors sent back to XeSS and compare the EPE by region with the scene ground truth;
- No windows, no screen capture, can be done in parallel with Codex work.

Side running 80 px/frame, 1280×720 optical flow (unit: pixel EPE; the ratio of error >4 px is in brackets):

| area | before repair | Codex version |
| --- | ---: | ---: |
| silhouette near background | 6.42 | 3.09 |
| The characters have just been removed and the background is newly exposed | 73.7 (99%) | 38.5 (63%) |
| The character's own outline | 12.6 | 12.2 |
| distant background | 0.04 | 0.02 |

**Issue 1: Newly revealed background. ** FlowFill is only triggered when "color cost of best candidate > 0.06". On a smooth background, the wrong "person vector" is not costly:
- These pixels themselves do not trigger filling;
- They are also treated as "trusted pixels", spreading error vectors to nearby pixels of similar colors.

**Problem 2: Rapidly swinging limbs. ** All versions of the limb EPE are at 20–50 px, and the NVOF itself cannot keep up with the rotate plus stripe texture.

**XeSS sensitivity to various regions** (side run 80, actual interpolated frames, contour with MAE):

| A campaign for XeSS | Contour tape MAE | relative ideal vector |
| --- | ---: | ---: |
| ideal vector | 6.0076 | — |
| Ideal vector, exposed area set to zero | 7.5111 | +1.50 |
| Ideal vector, limbs set to zero | 7.2748 | +1.27 |

## 4. Improvement: NVOF forward and backward consistency determination exposed area

**practice**
- Only when XeSS + motion source "optical flow" + NVIDIA NVOF, let the NVOF output backward optical flow at the same time (`NV_OF_PRED_DIRECTION_BOTH`,existing `NvOfSession` already supported).
- FlowRefine's candidate selection is exactly the same as the Codex version (color cost). After selection, check the backward optical flow: the current pixel falls to the previous frame according to the selected vector, and then returns to the current frame according to the backward vector there. The deviation is recorded as the "forward and backward inconsistency".
- The newly exposed background has no consistent vectors:
  - The true vector falls on the character blocking it at the time;
  - The vector of the character falls on the background that has been removed.
- FlowFill rules:
  - Inconsistency > 2 optical flow pixels, or color cost > 0.06: padding;
  - Only pixels with inconsistency ≤ 0.5 and cost ≤ 0.06 can contribute vectors (consistent background, body P90 about 0.2);
  - Get vectors in adjacent pixels of the same color and consistency.

**scope of influence**
- Optical flow for NR/SR is unchanged byte-by-byte (Codex contract test check 160); other frame generation, AMD optical flow, GPU DIS, "auto" (zero motion) are unchanged.
- Test switch:`VEYRA_TEST_FLOW_CONSISTENCY=0` Restore Codex version;`VEYRA_TEST_FLOW_REFINE=0` Restore optical flow before restoration.

**Withdrawn or Unused Attempt** (same EXE, same scenario A/B)
- **Consistency participates in candidate selection**: dense vertical bars 9.7037 → 9.9149, negative return. Withdrawn and used only for judgment filling.
- **Fill the additional cost limit**: Just swap the exposure area error and limb error. withdraw.
- **Trigger threshold 4 or 8 px**: No difference from 2 px, leave 2.
- **Source threshold 2 or 0.25**: Basically consistent with 0.5, retain 0.5.

## 5. Results

### Motion error (no window, 1280×720 optical flow, pixel EPE)

| scene | Total EPE: Codex → This edition | Exposed area: Codex → This version | Background near the outline: Codex → this version | Character outline tape: Codex → this version |
| --- | --- | --- | --- | --- |
| Side running 27 | 1.92 → 1.87 | 27.8 → 3.1 | 2.13 → 0.87 | 9.43 → 14.10 |
| Side running 80 | 3.09 → 2.07 | 38.5 → 6.6 | 3.09 → 1.87 | 12.20 → 14.65 |
| Background shift 80 | 1.60 → 0.35 | 41.9 → 7.5 | 2.34 → 2.51 | 0.09 → 0.08 |
| Dense vertical strips 27 | 1.35 → 0.79 | 27.7 → 7.1 | 6.92 → 5.46 | 0.03 → 0.04 |

### XeSS actual interpolated frames (SDK only displays interpolated frames, desktop copy screen capture, 11 frame outlines with MAE8)

Conditions: RTX 5070, 2560×1440, XeSS 2X, NR/SR off. The numbers from the Codex version are reproduced bit by bit in this build.

| scene | before repair | Codex version | This edition | ideal vector | This version vs Codex |
| --- | ---: | ---: | ---: | ---: | ---: |
| Side running 27 | 6.8755 | 6.3781 | 6.4016 | 5.4667 | +0.37% |
| Side running 80 | 8.2148 | 7.4180 | 7.3042 | 6.0076 | −1.53% |
| Background shift 80 | 3.7651 | 3.0332 | **2.5901** | 2.0984 | **−14.61%** |
| Dense vertical strips 27 | 10.1397 | 9.7037 | 9.6196 | 4.8518 | −0.87% |

Pixel ratio with error >32 levels:
- Background shift 80 reduced from 2.72% to 2.51%;
- Dense vertical bars 27 dropped from 8.73% to 8.71%;
- Side run 27 increased from 7.96% to 8.88%, and side run 80 increased from 9.01% to 9.63%.

**Interpretation**
- **Character outline + high-speed traversing background** (the camera follows the character and the character basically does not move in the picture): This version is significantly improved, and the remaining gap with the ideal vector is reduced by 47%. The internal character error is also back from 0.0483 in the Codex version to 0.0002.
- **Side running scene**: The remaining error almost all comes from the limbs swinging at high speed. This version is 7.30, which is approximately equal to 7.27 of "ideal vector + zeroing the limbs". When the pixels on the limbs that are inconsistent forward and backward are filled, they may borrow the vector of another limb or the background, so the proportion of bad pixels increases slightly.
- **Dense Vertical Bars**: Ideal vector 4.85, two versions of optical flow about 9.6–9.7. According to the user's judgment, this is an optical flow aliasing and XeSS model problem and will not be dealt with in this round.

### Performance (RTX 5070)

**Unwindowed 4K** (4K source, NVOF 1920×1080, XeSS, no NR, 152 frame median):

| Version | Optical flow stage | whole picture |
| --- | ---: | ---: |
| before repair | 1.02 ms | 1.31 ms |
| Codex version | 1.52 ms | 1.81 ms |
| This edition | 2.27 ms | 2.57 ms |

**Real GUI** (GTA VI native 4K30, native NR one-tier 1080p, NVOF 1080p, XeSS 2X, normal GPU priority, same batch of source frames 300–840, 541 frames total):
- Optical flow stage: Codex version 1.53 ms → this version 2.26 ms (+0.72 ms);
- Whole image: 9.52 → 9.19 ms. The difference between this pair is within the fluctuation range of the two runs, and no speed improvement is claimed;
- Submission frame rate: both 60.

**Increment source**: Mainly because NVOF calculates the backward optical flow one more time on the optical flow dedicated hardware, which is consistent with the measured +0.67 ms in 09-08. Added two grid-size textures to video memory (~0.6 MB at 1080p optical flow).

## 6. Return

- **Codex Contract Test** `veyra_xess_motion_contract_tests`: 160 checks, 0 failures, D3D12 debug layer 0 errors. Covers first frame /reset/automatic mode to send zero motion, NR/SR optical flow byte-by-byte unchanged, reconstruction and release.
- **GUI life cycle** (Codex's ProbeXess copied as is, 52.6 s passed):
  - Coverage: start, seek, pause and resume, 2X→4X, zero motion, AMD optical flow ⇄ NVIDIA optical flow, frame generation off and on;
  - The log shows that all three motion paths occur (forward and backward, check optical flow, zero), and NVOF only uses two directions in the XeSS + optical flow branch.
- **Screen capture**: 11/11 frames in each of the four scenes, capture and D3D12 errors are both 0.

## 7. Local beta version

Location:`E:/项目/Veyra/tests/claude-xess-tune-20261012/delivery`. 
- The same EXE, the same settings (XeSS 2X, motion source optical flow, NVIDIA optical flow, original NR 1080p), two entrances:
  - `Start-XeSS-New.cmd`:This version;
  - `Start-XeSS-Codex.cmd`: Codex version.
- "Before repair" is changed by turning off the "Edge Shield" switch in the software (Section 9). The initial third entrance `Start-XeSS-Original.cmd` Removed.
- log:`logs/claude-xess-tune-20261012/manual/`. 
- Program SHA256, shader hash, full numbers and source files see `reports/claude-xess-tune-20261012/results.json`. 

## 8. Restrictions

- The improvement of the synthetic scene is not equal to the look and feel ratio of the real game, and is subject to the user's actual machine.
- **Extremities**: Needs stronger optical flow, such as being able to handle rotation or periodic textures, which is not done in this round.
- **Railrail**: It is a problem of optical flow aliasing and XeSS model, and will not be processed according to user requirements.
- This unit only has an RTX 5070. AMD, Intel graphics, long-term video memory, and screen end-to-end latency have not been verified.

## 9. Added: "Edge Shield" switch and AMD optical flow (same day)

User: "Does this fix only take effect on NV optical flow, or can AMD optical flow also be used? If it is not possible, add this optimization to AMD optical flow, and set this as an independent switch. Under the frame generation optical flow, give it a cool name."

**Answer**: The previous refinement of Codex and the forward and backward inspection of this version only take effect on NVIDIA NVOF; AMD optical flow and GPU DIS still use the original optical flow.

### Switch "Edge Aegis"

- **Location**:
  - List mode: frame generation page → "Optical Flow·Motion Estimation" → the line below "Optical Flow Algorithm";
  - Node mode: "Input · Optical Flow" card, under the optical flow algorithm.
- **Behavior**:
  - On by default; off means the optical flow before repair;
  - It only works when XeSS frame generation and motion source "optical flow" are used. At this time, switching will rebuild the processing map. Other combinations are not affected and will not be rebuilt because of it (`activeVideoSettings` Treat it as an inactive setting).
- **Save method**: Same as NR anti-flicker and audio synchronization, saved as a global control in the interface preference `qml-preferences.v1.json` of `edgeAegis`, resume after session on startup. The session and preset file formats will not be changed, and reading of older versions will not be affected.
- **Code link**:`EnhancementSettings::fgMotionRefine` → `GraphDescription` → `EnhanceGraphDesc::fgMotionRefine`, and the bridge attribute `edgeAegis`. 
- **Translation**: Traditional Chinese, English, Japanese. Only 4 items are appended this time; the catalog of this branch is not synchronized with the full extraction, so it is not run. `extract.py`. 

### AMD (FidelityFX) Optical Flow

**FlowRefine reads FidelityFX vector**
- Grid 8, whole pixels;
- Same thing as NvofDensify: outputs zero motion during warmup frames and scene change history.

**Exposed area detection: new `FlowClaim.hlsl`**

FidelityFX only counts one direction, no backward optical flow. Use a "claim" check instead, dispatched three times per frame:
- **Clear**;
- **Claim**: Each optical flow pixel claims the position of the previous frame where it fell. To sort by color cost, use `InterlockedMax`, the one with the lowest price wins;
- **Settlement**: Record the difference between the vector of each pixel and the claimed winner vector for use by FlowFill, the same threshold as NVIDIA's forward and backward difference (>2 to fill, ≤0.5 to lend).

Principle: No matter which vector the newly exposed background carries, the landing point will be occupied by other pixels with better matching:
- When it falls on the character, the character is still in place, completely matching himself;
- Drops on the removed background and is claimed by the pixels that now display that background.

In both cases its vector is different from the winner. Pixels in the same direction (rounding, scaling) have a difference of 0 and are not affected.

**Other**: Test switch `VEYRA_TEST_FLOW_CONSISTENCY=0` Also turn off AMD's claim check.

### result

**NVIDIA path unchanged**: Windowless motion error is bit-for-bit the same as before the change (run80: 2.07 total, 6.61 exposure).

**AMD windowless motion error** (background EPE exposed; before repair → refinement only → refinement + claim):

| scene | before repair | Only intensive practice | Refine + Claim |
| --- | ---: | ---: | ---: |
| run80 | 71.7 | 67.3 | 19.7 |
| run27 | 35.4 | 41.0 | 23.8 |
| orbit80 | 68.0 | 63.3 | 17.4 |

Dense vertical bars: FidelityFX’s own scene switching judgment is always triggered on this pattern, and all three paths have zero motion. This is the original behavior and has not been changed.

**AMD XeSS Actual Interpolated Frames** (outlined with MAE8; AMD ran 22 frames, first 10 frames warm up not scored, 11/11 frames per item, capture with D3D12 error 0):

| scene | before repair | Only intensive practice | Refine + Claim | Before relative repair |
| --- | ---: | ---: | ---: | ---: |
| Side running 27 | 7.5361 | 7.6048 | 7.2088 | −4.3% |
| Side running 80 | 8.2161 | 7.8578 | 7.2462 | −11.8% |
| Background shift 80 | 3.8166 | 3.2447 | 2.6991 | −29.3% |

The proportion of pixels with error >32 levels also decreased simultaneously: 9.89% → 9.02%, 2.99% → 2.38%.

**Cost** (Windowless 4K, 1080p optical flow, RTX 5070, 152 FPS median):
- AMD: Optical flow stage 0.41 → 0.91 (refinement only) → 1.01 ms (plus claim);
- NVIDIA: 1.03 → 1.58 → 2.29 ms. 

AMD's claim check is only about 0.1 ms longer, and NVIDIA's backward optical flow is about 0.7 ms longer.

**return**:
- Effect chain test: Added "Only takes effect when XeSS+optical flow, switch to rebuild, automatic mode does not rebuild";
- Preset Library, Codex Contract Test 160/0, Interface Contract (384 Layout Use Cases), Repair Contract 259/0, HDR Colors, Inactive Effects Editing 9/0, Real Video Settings Rebuild: All passed.

**GUI actual measurement** (GTA VI 4K30, XeSS 2X):
- Default on → NVOF forward and backward;
- Off → Verify optical flow;
- AMD Optical Flow + On → FidelityFX Claim;
- Return to NVIDIA on → off;
- After restarting, keep it "Off" and then turn on Write Back Preferences;
- See screenshot `reports/claude-xess-tune-20261012/edge-aegis-ui.png`. 

**Limitations**: AMD path runs FidelityFX Optical Flow on native RTX 5070, not verified on AMD graphics cards. Claim checking is weaker than NVIDIA's true backward optical flow: run80 exposed area left 19.7, NVIDIA 6.6.

