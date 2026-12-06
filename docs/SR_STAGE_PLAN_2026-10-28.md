# Three-stage super resolution (single-layer) solution 2026-10-28

Status: **Already in branch`claude/sr-stage-20261028`Implemented, not merged**, results and deviations can be found in [Implementation Report](SR_STAGE_REPORT_2026-10-28.md). User 2026-10-28 requested "First implement a single layer and use RTX video super resolution test. The SR effect is very average. Write the solution first."

## 1. Goals and Scope

Expand the existing "one-step super resolution" into a single layer and three sections: ** first drops to → super resolution to → and then shrinks to **.

| scene | Source | Setting | actual size |
|---|---|---|---|
| Blurry 4K (old game/old movie enlarged master, PS5 low internal resolution output) | 3840×2160 | First downgrade 1080p · super resolution to 4K | 3840×2160 → 1920×1080 → VSR 3840×2160 |
| Same as above, retaining more original details | 3840×2160 | First downgrade 1440p · super resolution to 4K | → 2560×1440 → VSR 3840×2160 (1.5x) |
| Native 2K is still not clear enough (oversampled) | 2560×1440 | super resolution to 8K · Reduced to 4K | → VSR 7680×4320 (3x)→ Area reduced to 3840×2160 |
| Native 2K, downgrade first and then super resolution | 2560×1440 | First downgrade 1080p · super resolution to 4K | → 1920×1080 → VSR 3840×2160 |
| Blurry 4K + Oversampling | 3840×2160 | First downgrade 1080p · super resolution to 8K · Then reduce to 4K | → 1920×1080 → VSR 7680×4320 (4x)→ 3840×2160 |
| 21:9 | 3840×1600 | First downgrade 1080p · super resolution to 4K | → 1920×800 → VSR 3840×1600 |

- **At this stage, the backend only does RTX video super resolution (quality 1–4)**, as a user-specified test backend. DLSS SR/FSR needs to convert the optical flow motion vector to a size that is first reduced and then placed in the subsequent stage; when these two backends are selected, the two new settings are disabled and the reasons are stated, and they do not take effect silently.
- The default "first down: off / then down: no shrink" must be the same as the existing main (2.1.1) **pixel by pixel** (including compressed video original size repair, capture card original size skip).
- The data is designed as "Level 0", adding 2-3 layers later will not change the meaning of the saved format (see Section 8).
- Not included in this stage: detail-preserving mixing, automatic recognition of effective resolution, descale, multi-layer, DLSS/FSR three-stage.

## 2. Current Situation (Code Facts)

- `ResolutionPlan::make` (`include/veyra/pipeline/ResolutionPlan.h`): Only when the target frame is larger than the source frame, it will be enlarged.`base`= super resolution output = working size;`srApplied=sr&&base!=source`. 4K source + 4K target will not be enlarged.
- `GraphDescription.h:121-127`: RTX video super resolution still runs on **compressed video** at the original size (`nativeVideoRestore`); uncompressed capture source original size skipped (5090 log 57: 4K → 4K VSR about 8.7ms/frame).
- `EffectChain.cpp:537-550`: Link compile time SR step`processing=output=srExtent`, if the film source is equal to the target, the SR step will not be generated; SR directory`maxInstances=1`. 
- SR parameters are global items:`EnhancementSettings::srTarget/videoSrQuality/dlssSrModel` (`EnhancementSettings.h:339-341`), the node only has switches;`ChainGlobalSettings` (`EffectChain.h`) is saved with the list/node document; inactive items are`EnhancementSettings.h:421-422`Normalization (DLSS model precedent).
- VSR execute(`EnhanceGraph.cpp:2519-2534`): `ScaleBlit`Encode the SR input into`videoSrInput_`(R8G8B8A8, SDR mode 1/HDR proxy mode 3) → `VideoSrBackend::evaluate`(Rect/OutRect taken from texture size) → decode back`workRgba_`: For SDR`ScaleBlit`Mode-1, for HDR`HdrVideoSrRestore`(Bilinear takes HDR basemap and proxy input,`HdrRestore(base,Decode(proxy),Decode(proxyOut))`). Resources are in`EnhanceGraph.cpp:723`according to`srcW_×srcH_`/`workW_×workH_`create.
- `shaders/NrDownsample.hlsl`: The precise area (box) is reduced, supports non-integer ratios, and can be directly reused.
- Persistence: PresetStore is currently up to v32; PresetLibrary v15; ChainSession v10. The new version only writes when new fields are used, and changes the file suffix to allow the old version to continue reading its own files (existing rules).
- Interface: list mode`ProPage.qml:1313-1372`(super resolution algorithm/DLSS model/target size/motion source/mass), node mode`NodePage.qml`SR target at about 1539 lines.
- VSR size capability: The SDK 1.1 header file only has input/output rectangles and no capability table; the 2026-09-10 plan has recorded that "there is no capability table sufficient to promise arbitrary 8K output." **5K–8K output and magnification above 3x must be measured in practice. **

## 3. Design

### 3.1 Settings (Level 0)

```cpp
// ResolutionPlan.h - Append, do not change existing ID
enum class SrPrescale: uint32_t { Off, P720, P900, P1080, P1440, Manual=200 }; // Manual=100+percentage, 50..90
enum class SrOutput: uint32_t { Target, Source, Qhd, Uhd4K, Uhd5K, Uhd6K, Uhd7K }; // Target=2.1.1 behavior
```

- `EnhancementSettings`, `ChainGlobalSettings`Add to each`srPrescale=Off`, `srOutput=Target`, follow closely`srTarget`. Both are still trivially copyable, and worker shared memory is exported as usual (`ExportJobManager.cpp:54`static assertion).
- Check: Illegal enumeration rejection ("invalid SR prescale/output"). Normalization:`!sr`Or when the backend is not RTX video super resolution (quality 1–4), the two items enter the active settings with default values, and the saved values are retained-with`dlssSrModel`In the same way, the interface is disabled at the same time and the reason is written.

### 3.2 Size planning

`ResolutionPlan`New`srInput`(lower first),`srOutput`(VSR actual output),`base`Still the working size of the entire chain after SR:

1. `srInput=source`; When the first reduction takes effect, press the 16:9 height frame (720/900/1080/1440, the same ratio algorithm as the NR size file) or manually reduce the percentage and align it to an even number; if the result is not smaller than the source, **first reduction does not take effect**.
2. `srOutput`=put`srInput`Put the same proportion into the super resolution target box (only zoom in). When the first drop is closed, it is equal to the current`base`, guaranteed to return.
3. `base=srOutput`;The "shrink to" box is smaller than`srOutput`When you resize it, retract it into the frame proportionally, and take the "source size" directly.`source`. The frame is not smaller than`srOutput`Then **reduction will not take effect**.
4. `srApplied=sr&&srOutput!=srInput`. When it is lowered first and then no longer smaller than the target frame (such as manual 90% 4K with 2K target), the first lowering is regarded as not taking effect, and the entire segment is processed according to the existing rules (synonymous with "the target has been reached but not super resolution"), the status states the reason, and no error is reported to interrupt the playback. Invalid combinations of fixed heights are directly grayed out on the interface.
5. `nr/flow/fg/output`Keep the existing formula and use the new`base`shall prevail; the NR first (low delay) path remains unchanged: NR is still in the source size, and the first drop belongs to the SR step.

Link compilation`compileChainExecutionPlan`Use the same function instead: SR step`input=cursor`, `processing=srOutput`, `output=base`;The SR step is omitted only if "the first reduction is not effective and there is no enlargement and no further reduction".`ChainExecutionRequest`Add two items.`GraphDescription`Bundle`srInput/srOutput`write`EnhanceGraphDesc`; `nativeVideoRestore`It is only applicable when the first drop is not in effect. When the first drop is in effect, the capture card source is also executed (explicitly selected by the user).

### 3.3 GPU process (only change the VSR branch)

```text
SR input (source size, linear FP16)
  └─[First down] NrDownsample area reduction → srPrescaled_ (srInput, FP16)
      └─ ScaleBlit encoding (SDR=1 / HDR proxy=3) → videoSrInput_ (srInput, RGBA8)
          └─ VSR evaluate → videoSrOutput_ (srOutput, RGBA8)
              ├─ srOutput==base: Existing decoding / HdrVideoSrRestore (the base image uses srPrescaled_ instead)
              └─ srOutput>base: SrResolve - average by area weight after SR pixel decoding/HDR restoration → workRgba_ (base)
```

- New resources:`srPrescaled_`(only when falling first),`videoSrInput_`Change to`srInput`size,`videoSrOutput_`Change to`srOutput`Dimensions; New ComputePass:`srPrescalePass_`(Reuse`NrDownsample.dxil`, independent descriptor),`srResolvePass_`(new`SrResolve.hlsl`). 
- `SrResolve.hlsl`: Area weight is inherited`NrDownsample`precise algorithm; SDR decoding and HDR restoration are shared`VideoSrRestore.hlsli`, `HdrVideoSrRestore.hlsl`Change it to include it and the math remains unchanged (the output of the GPU test is consistent before and after the change). Fusion decoding + reduction, eliminating the need for 8K FP16 intermediate textures (253.1MiB).
- HDR: The basemap and proxy input used for restoration must be the same`srInput`Dimensions (linear basemap first lowered +`videoSrInput_`), otherwise the highlight restoration will be misplaced.
- All within the existing command list: no pixel readback, no pass-by-pass CPU wait;`GpuStage::Sr`Timing coverage: first down+encoding+VSR+decoding/then downscaling.
- `nrBeforeSr`/`sourcePostOutput_`The existing branch of the selected input (descriptor 18/4) is retained, and the one read down first is`srStageInput()`. 
- log:`[video-sr] selected quality=Q source=… prescale=… evaluate=… output=…`; If Create/Evaluate fails, the NGX error code and`FailedBackend::Sr`, if real-time reconfiguration fails, the old graph and parameters will be retained (existing applied/rollback).

### 3.4 Video memory (RGBA8=4B/pixel, FP16=8B/pixel)

| combination | new/change |
|---|---|
| 4K→Downgrade to 1080p→4K first | `srPrescaled_` 15.8MiB; `videoSrInput_` 31.6→7.9MiB; the rest remains unchanged |
| 2K→VSR 8K→reduced to 4K | `videoSrOutput_` 126.6MiB; NR/FG/output textures are all 4K, while the existing "target 8K" entire chain is 8K |
| Decrease first + then reduce to close. | Same as 2.1.1 |

### 3.5 Interface and status

Add two lines each to the list "super resolution" card and the node SR inspector, in the order in which they are processed:

- **Down first**: Off / 720p / 900p / 1080p / 1440p / Custom (50–90%). Tip: "When the video source itself is blurry, first reduce it and then use super resolution. VSR will make it easier to reconstruct; the original real details (such as native 4K HUD and subtitles) will be lost."
- ** Super resolution to **: The existing "target size" has been renamed, but the options remain unchanged; the prompt is added that "enable first and then reduce to the target size, it will also be executed when the source reaches the target."
- **Reduced to**: No reduction / source size / 2K / 4K / 5K / 6K / 7K, only options smaller than "super resolution to" are open. Tip: "Adjusting super resolution to a higher level and then shrinking back is equivalent to oversampling; 8K super resolution takes significantly more time."
- When the backend is not RTX video super resolution, two lines are disabled and write "Currently only RTX video super resolution is supported".
- Example card summary: "RTX video super resolution · 1080p→4K · Quality 3". The "actual size" line takes the plan that the engine has applied, for example:`3840×2160 → 1920×1080 → 3840×2160`, write the reason when it is not effective. No new refresh timer will be added, and the 33ms/250ms refresh will not be changed.
- `i18n/catalog.json`Supplement zh-TW/en/ja. Export dialog, recording,`PlayerUiFacade`Set the output size in the log to use the new plan (existing`srTarget`Contact: bridge `Export.cpp`/`Recording.cpp`/`Chain.cpp`, `QmlPlayerBridge_p.h`, `SettingsWindow.cpp`), ensuring that the display size = actual file size.

### 3.6 Persistence

- PresetStore v33, PresetLibrary v16 (globals), and ChainSession v11 each append two items at the end of the line; only write new versions and change suffixes for non-default values (such as`.sr-stage`), 2.1.1 continues to read its own old file; reading out of version/illegal value rejects and retains the original file.
- Real-time reconfiguration: Add two items to the reconstruction conditions (learn from the lesson of 2026-09-09 "Backend switching does not trigger reconstruction") to apply revision + actual`[video-sr]`Size log double confirmation.

## 4. Implementation steps (each step can be independently reviewed, constructed, and returned)

1. Settings/Sizing/Link Compilation/Verification and Normalization + Unit Testing.
2. Three storage formats + round trip, old version, illegal value testing.
3. GPU: resources, first drop,`SrResolve`/Share hlsli, VSR branches, logs + GPU testing.
4. Engine reconfiguration, bridge, QML two editors, i18n, export/recording size display + interface acceptance script.
5. Image quality A/B, performance/video memory actual measurement, report writing, WORKLOG and FINAL receipt.

Branch: from main `7b0b64b`New`claude/sr-stage-20261028`, and unmerged`claude/capture-fps-audio-20261027`Review separately; when the test package needs to be released together, merge it locally without pushing or releasing. product in`build/claude-screen-recording-20261022`and`tests|logs|tmp|reports/claude-sr-stage-20261028`. Single Agent, build concurrency 2/≤900 seconds, single test ≤300 seconds, private data-dir/TEMP.

## 5. Verification

| level | content | pass standard |
|---|---|---|
| Size measurement | All examples in Section 1; when first down/then down is turned off, all sources | All equal/match |
| settings/storage | Normalization under DLSS/FSR; illegal value; v33/v16/v11 round-trip; default value still writes the old version | Passed and original file retained |
| GPU correctness (extended`SrQualityTests`) | Actual Create/Evaluate, texture size, non-black and no NaN; first decrease/then decrease and compare with CPU area reference; HDR proxy path;`HdrVideoSrRestore`The output is consistent before and after changing include | The error is within the FP16/8bit quantization range; it is consistent pixel by pixel before and after changing include |
| Default return | When the function is turned off, the same frame output is consistent with the main construction pixel by pixel (SDR, HDR, compressed video original size repair, capture source skipping) | consistent |
| VSR capabilities | 1080p→4K, 1440p→4K, 1440p→8K, 1080p→8K, 720p→4K, 21:9 Quality 1–4 each | Record actual success/failure; disable the unsupported combination interface and write the reason, do not change to normal zoom |
| real time switching | During playback, first downgrade to 1080p→Off, then reduce to 4K | There are new applied and corresponding size logs every time, and rollback if failed |
| image quality A/B | See below | The user’s visual judgment shall prevail, and the numerical values are for reference only. |
| Performance/Video Memory | 4K60 file playback for 30 seconds: per combination`GpuStage::Sr`Median/P95, full frame GPU, memory peak; with/without real-time NR | Record; combinations that exceed the 60fps budget are explained in the prompts |

** image quality A/B**:
- This machine has`tests/nr-manual-scale-20261024/media/nr-4k30.mp4`yes`testsrc2`For composite images, only the size and correctness can be verified, but the image quality cannot be judged. The user is required to provide natural material: a "fuzzy 4K" (old game/old movie) and a native 2K; or use a capture card to record PS5 footage with the user's consent. In addition, FFmpeg installed in the system is used to generate a degraded version of "4K→1080p→4K+compression" from the clear 4K master, and the PSNR/SSIM is calculated using the master as a reference.
- Control group (VSR quality 4 and 2): Off; existing single step (4K original size restoration/2K→4K); first downgrade to 1440p→4K; first downgrade to 1080p→4K; first downgrade to 1080p→8K→4K; first downgrade to 1080p→8K→4K.
- Output: Lossless PNG of the same pause frame (three types of scenes: static details, text/HUD, and sports) + 10-second clip to see the time domain flicker; side-by-side 100%/200% cropping for the user to see. The PSNR may decrease and the perception becomes clearer, but the numerical value is not conclusive.

## 6. Risk and unverified boundaries

- VSR is trained for compressed video upscaling; whether "first down and then up" is better than existing 4K original size restoration depends on the source of the film. If A/B doesn’t see improvement, report it truthfully and don’t impose multiple levels.
- Downgrading first will lose the high-resolution details (native 4K HUD/subtitles/UI) that actually exist in the film source. This is unavoidable in the first stage, as stated in the prompt; in the second stage, it is solved with detail-preserving mixing.
- The linear light area average is consistent with NR; if the thin bright line thickens or the brightness shifts in A/B, the coding domain average is re-evaluated without adding a switch in advance.
- Whether 8K output and magnification above 4x can be run and how much time it takes are unknown; 8K VSR on the 5070 may exceed the 60fps budget and is only suitable for 30fps or export.
- The 1080p→4K VSR may be more economical than the current 4K→4K original size restoration (4 times less input). This is subject to actual testing and cannot be pre-claimed.
- The actual capture card test requires the user's consent before occupying the device; it does not claim that the capture scene is available before testing.

## 7. Follow-up stage (outside the scope of this article)

1. Detail-preserving blending: blends back the true details (HUD/text) of the original film according to local high-frequency energy; automatically identifies the effective resolution and recommends "lowering to first".
2. Descale: The known amplification core is inversely amplified with native resolution film sources (animations/some old films), and the license is checked before reusing mature open source implementations and recorded in THIRD_PARTY_NOTICES.
3. DLSS SR/FSR three-stage (motion vector press`srInput`conversion).
4. Multiple layers:`srLayers[]`(First reduce / super resolution to / and then reduce / backend / quality for each layer), layer 0 is the tile field this time, SR directory`maxInstances`Let go; for each layer added, first measure the time consumption and artifact accumulation before determining the upper limit.
