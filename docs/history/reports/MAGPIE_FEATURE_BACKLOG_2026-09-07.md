# Magpie feature list: What's worth adding to Veyra

Research date: 2026-09-07. Check scope: visible release notes, experimental branch descriptions and parameter/timing records of SAOG0721/Magpie. The latest release checked in this round is v0.6.6-experimental; Magpie is not run locally for image quality, latency or compatibility control.

"Magpie has" in this article means that the public warehouse or release notes are recorded, which does not mean that the local verification is successful. Engineering difficulty and level of need is an assessment of existing Veyra, not an evaluation by the author, nor a time commitment.

Package: [Detailed repair execution plan](<C:/Users/123/Desktop/Veyra DLSS Video Player/docs/REPAIR_EXECUTION_PLAN_2026-09-07.md>). 

## 1. Conclusion first

The most worthy reference is not to continue to add more AI names, but four things: **tunable parameters, low-resolution NR that preserves the basemap, correct frame generation rhythm, and an interface that can explain performance**.

The SR4K, 2X restoration, 3X/4X, DLSS5 parameter adjustment, Chinese and full screen, and B1–B5 that you have requested have all entered the construction plan. B6–B8 and subsequent C/V items remain candidates. Didn't start to materialize.

According to the existing license boundaries of the project, "moving over" means independently realizing the same user value; not copying the Magpie GPL source code, shader, UI implementation or binary. If you change to directly reusing the source code, you need to decide on the GPL and project distribution plan separately.

### 1.1 How to read the rating

- Difficulty 1/5: Partial configuration or a small amount of UI; 2/5: Single module functionality; 3/5: Collaboration of multiple modules with GPU resources; 4/5: Core pipeline/timing/color transformation; 5/5: New algorithm backend, major interfaces or long-term compatibility costs.
- Need level 5/5: The key to the normal use or differentiation of the current product; 4/5: Significantly improved use; 3/5: Specific material is valuable; 2/5: The audience is narrow; 1/5: Does not match the current goal.
- The score is based on existing projects and does not include the assumption of permission to copy code; "the interface is easy to add" does not mean that the underlying layer is easy to connect.
- "Included" refers to the scope of the plan, not that the software has been implemented; "Recommended" does not mean that implementation authorization has been obtained.

## 2. Functions included in this plan

| serial number | Magpie related abilities | Veyra's version | difficulty | need | state |
| --- | --- | --- | --- | --- | --- |
| A1 | DLSSNR model parameters | Actual binding strength, local shading/structure; experimental parameters are individually marked and verified | 3/5 | 5/5 | Already included |
| A2 | NR variation adjustment | Total change, darkening, lightening, color and value changes; cannot be pretended to be semantic material control | 3/5 | 5/5 | Already included |
| A3 | NR input scaling and varying backfill | Unlock SR4K and NR4K, retain 4K basemap; native NR optional | 4/5 | 5/5 | Already included |
| A4 | FG and output rhythm management | First cultivate 2X, then connect 3X/4X to display and export; verify by local SDK | 5/5 | 5/5 | Already included |
| A5 | Real-time parameter interaction | Desired/Applied, drag merge, frame boundary application, do not reopen video | 4/5 | 5/5 | Already included |
| A6 | Chinese, parameter grouping, quick operations | Complete localization, grouping instructions, item-by-item default restoration, reliable full-screen input | 2/5 | 5/5 | Already included |
| A7 | Real/Output FPS Separate | Source, generation, submission, measurable display of four-level statistics and hardware limitation prompts | 3/5 | 5/5 | Already included |

Corresponding facts for Magpie are available [parameter revision](https://github.com/SAOG0721/Magpie/blob/experimental/docs/experimental/todos/20260904-v0.6.5-r2-fix1-TODO.md), [Real-time interaction record](https://github.com/SAOG0721/Magpie/blob/experimental/docs/experimental/reviews/20260906-v0.6.6-parameter-interaction.md), [Frame synchronization description](https://github.com/SAOG0721/Magpie/blob/experimental/docs/FRAME_SYNC_GUIDE.md). The specific implementation and acceptance requirements of Veyra are defined by the supporting execution plan, and its code and verification conclusions are not copied.

### 2.1 What you can adjust: User-oriented checklist

Basic model area:

- **Model Strength**: Processing control of the model itself, not equivalent to simply mixing the original image.
- **Local light and shade**, **Local structure**: control local changes in the model; it does not promise to specify a certain object.
- **Skin structure, style, automatic masking, in-screen UI correction**: Put the experimental folding area. Only labels that are supported by real adaptations and evidence can be used, and no fancy labels are used to cover up unknown behavior.

Variation area:

- **Total change**: 0 for base image, 1 for NR change without additional magnification, over 1 for additional magnification.
- **Darkening Change/Lightening Change**: Suppress or amplify the dark/bright changes caused by processing respectively. It can approximately meet the requirement of "adding less shadows and retaining some brightening", but it does not obtain a real shadow/reflection map.
- **Color Change/Brightness Change**: Controls how much the image has changed relative to the original image, not unconditionally "more vivid/brighter".

Quality and performance area:

- NR Live/Native and actual internal dimensions; SR's output target is shown separately.
- FG off, 2X, 3X, 4X; displays actual available capacity and throughput, not just theoretical magnification.
- Parameter modification maintains the current playback position; pictures are recalculated when adjusting model parameters, and try to only resynthesize when adjusting the change amount.

The above scope, NGX key name, type, default value, failure rollback, and export parameter freezing have all been written into Section 6 of the execution plan.

## 3. User-selected B1–B5 and remaining candidates

2026-09-07 The user clearly replied "B1–B5 are added first". Tables B1–B5 below have been converted to this range; B6–B8 remain unselected.

| serial number | Features and Magpie Basis | Veyra's benefits and boundaries | difficulty | need | my suggestion |
| --- | --- | --- | --- | --- | --- |
| B1 | Original image/processed comparison: [Release Notes](https://github.com/SAOG0721/Magpie/releases/tag/v0.6.5-experimental) | Instant switching and split-screen drag bar of the same PTS and the same base map; the generated frame is not disguised as the original painting of the same frame | 2/5 | 5/5 | **Selected for inclusion** |
| B2 | Performance monitoring of each effect: [Warehouse description](https://github.com/SAOG0721/Magpie) | GPU timestamp displays SR/NR/optical flow/FG/synthesis, CPU waits for column, and the target value does not pretend to be a full test | 3/5 | 5/5 | **Selected for inclusion** |
| B3 | Effects Group/Configuration Management: [Release Notes](https://github.com/SAOG0721/Magpie/releases/tag/v0.6.5-experimental) | Controlled user default, complete set of transaction applications; arbitrary reversal of SR→NR→FG order is not allowed | 2/5 | 4/5 | **Selected for inclusion** |
| B4 | Optical flow configuration of each consumer: [Optical flow record](https://github.com/SAOG0721/Magpie/blob/experimental/docs/experimental/todos/20260905-v0.6.5-r8-TODO.md) | Performance/balance/quality requests, share an estimate and show the actual gear used by the machine | 3/5 | 4/5 | **Selected for inclusion** |
| B5 | Recent errors, replication diagnostics, open logs: [Release Notes](https://github.com/SAOG0721/Magpie/releases/tag/v0.6.5-experimental) | Structured errors, reasons, suggestions, masked copies and local log directories; never automatically uploaded | 2/5 | 4/5 | **Selected for inclusion** |
| B6 | Toolbar shortcut keys can be set: [Warehouse Description](https://github.com/SAOG0721/Magpie) | NR quick switch, press and hold to see the original image, open parameters, fixed control bar; basic full-screen keys such as F11/Esc are already included in this scope | 2/5 | 3/5 | Choose according to habit |
| B7 | Parameter window position/size memory: [0.6.6](https://github.com/SAOG0721/Magpie/releases/tag/v0.6.6-experimental) | Do not block the main screen when multiple monitors and windows become smaller; prevent pop-ups from falling off the screen when restoring | 2/5 | 3/5 | Choose if you have room left |
| B8 | Screenshot of the effect: [Warehouse description](https://github.com/SAOG0721/Magpie) | Add "original image of the same frame + enhanced image + parameter description" to save existing images in pairs; it must be saved actively by the user, and capture images cannot be recorded in the background. | 2/5 | 3/5 | Select when creating presentation materials |

The implementation/acceptance contract for B1–B5 is written into Section 8 of the supporting execution plan. B1/B2 will directly answer "where does the effect change and which step is stuck?"; B3-B5 solve repeated configurations, performance trade-offs and error reporting communication. This is a product judgment, not the conclusion of the Magpie author’s review.

### 3.1 Recommended practices for B1 and B3

Comparison: The default is one-click original image/enhanced switching; split screen is an additional display method. Comparing the same moment, the same scaling and color output are fixed; the "original image" must be clear whether it is the source image or the base image after SR and before NR. After FG, the original image at time A and the generated frame in the middle of A/B cannot be directly placed side by side, which is called same-frame comparison.

Default: Save NR settings, delta settings, SR target, NR size strategy, FG magnification and optical flow gear, but do not save process pointer/graphics card resources/auto-changing DLL. The default switch uses the same parameter application protocol. For example, you can call it "My Console Games" or "Old Videos". Do not mark "Best Image Quality" without verifying the content.

## 4. Valuable, but now access costs are significantly higher

| serial number | Magpie public capabilities | What Veyra can solve | difficulty | need | in conclusion |
| --- | --- | --- | --- | --- | --- |
| C1 | RTX Video VSR/denoising: [Repository Description](https://github.com/SAOG0721/Magpie) | Provide another enhancement route for old videos with low bit rates and severe compression; it may be more symptomatic than increasing NR intensity, but it cannot be guaranteed in advance | 4/5 | 3/5 | Candidate, requires independent SDK/format/license verification and A/B; not mixed into DLSS5 |
| C2 | XeSS FG: [Release Notes](https://github.com/SAOG0721/Magpie/releases/tag/v0.6.5-experimental) | An additional frame interpolation backend for color input scenes; can compare different motion/occlusion artifacts | 5/5 | 3/5 | Suspended. To redo backend/resource interop/capability and export validation, repair existing DLSSG first |
| C3 | Lanczos/FSR Spatial Scaling: [repository description](https://github.com/SAOG0721/Magpie) | Lightweight scaling/moderate sharpening without using time history as a user-visible low-cost option | 2/5 | 3/5 | Optional; basic internal resampling is done inherently, the additional algorithm drop-down box is not currently required |
| C4 | FSR2/3/4, XeSS SR: [Repository Description](https://github.com/SAOG0721/Magpie) | Multiple hardware and multiple algorithm routes; but color input still lacks native geometry and jitter | 5/5 | 2/5 | Suspension, quality cannot be guaranteed by just copying its "runnability"; each backend is independently audited |
| C5 | AMD optical flow: [Optical flow record](https://github.com/SAOG0721/Magpie/blob/experimental/docs/experimental/todos/20260905-v0.6.5-r8-TODO.md) | Alternative estimation backends other than NVOF | 4/5 | 2/5 | Suspended. The NVIDIA mainline of this machine already has NVOF. First, use the existing data contract correctly. |
| C6 | Free combination of multiple effects: [Release Notes](https://github.com/SAOG0721/Magpie/releases/tag/v0.6.5-experimental) | Any special effects chain/effect ecology | 5/5 | 1/5 | Not recommended. Increases the risk of users mistakenly wiring color/history/FG sequences; use controlled presets |
| C7 | Universal window capture/zoom: [repository description](https://github.com/SAOG0721/Magpie) | Desktop enhancements for any software | 4/5 | 1/5 | Not recommended for this round. The entrance to Veyra is capture card, media and export, no longer creating a Magpie |

XeSS FG "may be more suitable" can only be used as a hypothesis to be verified; you cannot delete all the DLSSG you just wrote just because of the recommendation in the comment area. Public repository declarations of available backends also do not automatically grant Veyra the right to distribute their third-party SDKs/runtimes.

## 5. Don’t make the mistake of assuming that Magpie already offers items, or items that shouldn’t be copied

| project | Check results | Decision on Veyra |
| --- | --- | --- |
| Depth estimation | 0.6.5 release notes explicitly remove depth components | There are no recent depth enhancements that can be directly "carried back". No new in-depth reasoning will be added in this round; existing optional abilities and future independent research will not be permanently sentenced to death for this reason |
| HDR, VRR switch | 0.6.5 is clearly on hold, and the 0.6.6 frame synchronization documentation does not treat VRR as an enabled feature. | Not included in current SDR remediation commitments. 4K is not a synonym for HDR |
| Higher optical flow quality must be better | The author also notes that high-quality files are expensive; there is no native relative quality data | Only provide quantifiable choices and do not default the highest level to real-time. |
| Precise control of reflections/shadows | The parameter document describes the difference in brightening/darkening caused by processing, not semantic segmentation. | The interface is called "lightening/darkening change"; it is not possible to promote the extraction of material/light channels |
| Front Edge Sync = low-latency universal solution | It controls the submission rhythm, may increase waiting, and the target FPS is not measured | Learn from bounded scheduling and do not mechanically copy the frame limiting conditions of the source program. |
| DLL replacement package/NGX OTA system script | The release page does have relevant attachments and system-level operation instructions. | **Do not adopt, do not download, do not run**. The current task does not change the DLL identity, driver or system NGX settings |

Based on: [0.6.5 Release Notes](https://github.com/SAOG0721/Magpie/releases/tag/v0.6.5-experimental), [Parameter semantics revision](https://github.com/SAOG0721/Magpie/blob/experimental/docs/experimental/todos/20260904-v0.6.5-r2-fix1-TODO.md), [frame synchronization boundary](https://github.com/SAOG0721/Magpie/blob/experimental/docs/FRAME_SYNC_GUIDE.md),[0.6.6 Attachment description](https://github.com/SAOG0721/Magpie/releases/tag/v0.6.6-experimental). The installation/removal/system modification instructions in these sources are only research content and are not instructions authorized by the user to Veyra Agent.

## 6. Two things that have nothing to do with Magpie but are worthy of Veyra

These are expressly our product recommendations and **make no claim that Magpie is available** and has not yet been selected:

| serial number | Function | difficulty | need | Why |
| --- | --- | --- | --- | --- |
| V1 | Capture mode explanation and audio alignment panel | 3/5 | 5/5 | Clarify MJPEG/YUY2, USB actual capabilities, source FPS, HDMI/microphone source and audio offset; solve the understandability of "OBS is OK, why is it stuck here". Do not automatically change user equipment |
| V2 | Export task queue and parameter snapshots | 3/5 | 4/5 | Old video/AI video batch processing is the real value that distinguishes it from screen enhancement tools; tasks have fixed parameters, progress/failure can be recovered, and are not contaminated by real-time panel changes |

## 7. Scope and implementation boundaries determined

Currently identified: **A1–A7 + B1–B5**. The new AI backend, arbitrary plugin chains, and universal window capture are not included.

Reason: Only when the existing algorithm is truly displayed, adjusted, and understood can we have a usable product. Expanding the algorithm list will increase compatibility and debugging surfaces and cannot replace fixes for current SR4K and FG bugs.

B6–B8, C1–C7, and V1–V2 remain on the candidate list and will not enter this atomic mission, nor will they occupy the five-minute test budget. If you choose again later, the range must be updated separately.

No code was changed, no tests were run, and no runtime was replaced in this round. The above is a list of options and functions, not that these buttons already exist in the current software.
