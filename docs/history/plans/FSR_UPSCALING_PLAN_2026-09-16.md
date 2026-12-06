# AMD FSR super resolution (F workflow): access records and measured conclusions (isolated branch)

**Has been connected to the product and tested. ** branch `codex/framegen-fsr-dolby-20260916`;2026-09-16 Merged into main(merge `24e7de7`); not pushed or published.

Status overview:

| item | state | evidence |
| --- | --- | --- |
| FSR 3.1.5 super resolution SR stage in the access map (1080p→4K) | **AVAILABLE** | The player actually ran 205–226 dispatches, 0 failures; quality probe 19/19 (`logs/fsr/smoke-fsrsr.log`, `logs/fsr/q-fsrsr-diag.log`) |
| Non-NVIDIA path shape (AMD FFX optical flow + FSR super resolution) | **Native verification** | `--flow-amd --video-sr 5`: 226 dispatches, 0 failures, exit 0 (`logs/fsr/smoke-fsrsr-amdflow.log`) |
| Correctness of output content | **verify** | Same frame index=45, same NR settings, 4K comparison: average absolute difference **0.31/255**, average brightness 115.98 vs 116.03 (`tools/image_check/compare_sr.ps1`) |
| relative image quality | **Didn’t win, recorded truthfully** | In the same comparison, the gradient energy is 0.563 (through scaling) vs 0.500 (FSR SR), the ratio is 0.888 → FSR is slightly softer in this clip |
| AMD Card FSR 4.1 | **Not available** | Only 3.1.5 / 2.3.4 is enumerated on NVIDIA. 4.x will be released separately after re-testing on AMD's real machine. |

## 1. Direct answers to user questions

> "Can FSR super resolution also be added? Can N card be used?"

**It works, and this unit has proven it with evidence** (RTX 5070 / 616.56):

| question | Actual measurement results | log |
| --- | --- | --- |
| Can N card run FSR super resolution? | able.`CreateContext(upscale)` OK, `Dispatch(1280×720 → 2560×1440)` OK, the readback is a real image: mean 127.33, dynamic range 0–255, 15 gray levels, correct board phase | `logs/fsr/upscale-probe.log` |
| Which FSR version is on the N card? | **Only 3.1.5 and 2.3.4 are enumerated**; the 4.x(ML) provider does not appear at all on NVIDIA | Same as above |
| So how should I write the N card classification? | N card = FSR 3.1.x (super resolution), 4.1 ML can only be used after actual testing of AMD cards. | — |

tool:`tools/fsr_upscale_probe`(CMake target `veyra_fsr_upscale_probe`), the method is to upload
64-pixel checkerboard + horizontal gradient → FSR magnification 2 times → read back the verification content (it will pass if it is not "run through without error").

## 2. Access method (implemented)

`include/veyra/gfx/FsrSrBackend.h` + `src/gfx/FsrSrBackend.cpp` Encapsulates FidelityFX super resolution context and frame-by-frame dispatch;
`EnhanceGraph::runSr()` As the **new first branch**(`fsrSrEnabled() && haveFlow`) write directly `workRgba_`, 
Frames with no valid motion fall back to pass-through scaling rather than guessing;`EnhanceGraph::initFsrSr()` Responsible for creating,
`initNgxFeatures()` The NGX core is no longer required when only FSR super resolution is enabled for the session (this is a prerequisite for it to run on non-NVIDIA cards).

Engine/UI side:`videoSrQuality = 5` (`engine::kVideoSrFsr`, vendor neutral) as the new gear,
"AMD FSR super resolution · 3.1.x (N card available)" appears in the settings. Non-NVIDIA normalization no longer turns off this file.
After the graph is created, if `fsrSrRequested() && !fsrSrEnabled()` Can walk already `FailedBackend::Sr` Restore (close file and prompt),
Will not turn silent into passthrough. Command line:`--video-sr 5`(for testing `--flow-amd` / `--flow-gpudis` Switch optical flow backend).

Original SR stage structure (for comparison):

1. `videoSrBackend_`:RTX video super resolution (`videoSrQuality` 1–4), input `videoSrInput_`(SR size RGBA8)→
   `videoSrOutput_`(working size RGBA8) → backfill `workRgba_`; 
2. `srBackend_`: DLSS SR (`videoSrQuality=0`),enter `srcRgba_` + `nrZeroDepth_` +
   `baseFlow_`(working resolution pixel motion) → write directly `workRgba_`; 
3. No time to leave `blitPass_` Pass-through scaling.

FSR super resolution should be accessed as the **3rd backend**, the semantics are closest to the DLSS SR branch, and the required input is:

| FSR input | Veyra existing resources | Remark |
| --- | --- | --- |
| color (rendering resolution) | `srcRgba_` | FP16 linear, better than R8/FP16 required by FSR |
| depth (rendering resolution, optional) | Passive resolution depth | At this stage, a constant depth is passed; SR does not rely on it for reconstruction, it only affects the quality of edge processing, and must be marked truthfully. |
| motionVectors (rendering resolution, pixels) | source resolution optical flow (`flowTex_` On the current image, it is the source resolution pixel movement) | Symbols need to be confirmed according to FSR convention (see Section 3) |
| output (display resolution) | `workRgba_` | Directly as output, eliminating the backfill pass |
| jitterOffset | 0 (the content itself has no jitter) | No fake jitter; the price is that the accumulation of details is not as good as the native game |
| preExposure | 1.0 | Our color is already a linear working domain |
| sharpness / enableSharpening | 0/false (default off) | Consistent with existing SR behavior, avoids double sharpening |

Context life cycle: SR context is created once at the maximum rendering/display size (`maxRenderSize = source resolution`, 
`maxUpscaleSize = working resolution`), if the window/resolution changes, use the existing rebuild path to rebuild;
`reset` Directly reuse existing reset semantics (open/seek/scene cut/setting switching).

Minimal changes to be made on the engine/UI side:`videoSrQuality` Now 0–4 are all NVIDIA backends and need to be added
"FSR super resolution" option (N card runs at 3.1.5, AMD card runs at 4.1 and needs to be released after actual testing on AMD machines),
and let go `gd.enableSr = plan.srApplied && nvidiaAdapter` This non-NVIDIA hard gating
(Only released for FSR backend, DLSS/RTX video super resolution continues to be only for NVIDIA).

## 3. Restrictions and points that have not yet been verified (must be kept truthfully)

1. **Symbol convention checked**: FSR3 upscaler `ffx_fsr3upscaler_reproject.h` Here is
   `fReprojectedHrUv = fHrUv + fMotionVector`(previous = current + mv), with Veyra's
   current→previous agrees to pass in the same direction → `motionVectorScale = (1,1)`, pixel unit, without adding negative sign.
2. **The cost of constant depth**: There is no source resolution depth, only constant far depth can be transmitted; edge/occlusion processing is weaker than the game's native path,
   Neither this article nor the UI claims to be equivalent to native.
3. **HDR not supported**:`hdrOutput` At this time, the FSR super resolution file **takes the initiative not to create** (the log states the reason), and does not make unverified transfer function guesses.
4. **The flow needs to be the same size as the source**: If the real-time file reduces the NR/optical flow to be smaller than the source (for example, the 1440p source uses 1080 optical flow),
   The current implementation does not go to FSR super resolution (fallback directly to pass-through) because FSR expects motion vectors at the render size.
   To support it, you must first add motion vector resampling, and you can't pass it by.
5. **No win for image quality**: The measured FSR for this clip is 3.1.5 which is slightly softer than pass-through scaling (gradient energy 0.888 ratio).
   The next step is to sharpen the RCAS that comes with FSR (`enableSharpening`) made optional and A/B,
   and retesting with real footage rather than synthetic test footage; until then, no promotion of "clearer" is allowed.
6. **AMD card 4.1**: The native enumeration is less than 4.x provider, any statement that "4.1 AI super resolution is supported" must wait for AMD's actual machine.
7. **GPU-based validation not applicable**:`--diag` GBV does not complete on FidelityFX super resolution dispatch
   (Independent probe `tools/fsr_upscale_probe --diag` Hanging before dispatch indicates the interaction between the verification layer and the provider),
   Therefore, the quality probe in the FSR super resolution file will explicitly skip GBV, retain the debug layer and print a warning, and will not pretend to run through it.

## 4. Belonging

The same set of runtime libraries as frame generation (AMD FidelityFX SDK 2.3.0, MIT), see the local directory and gitignore rules.
[AMD FSR frame generation access record](../reports/FSR_FRAMEGEN_INTEGRATION_2026-09-16.md) Section 7.
