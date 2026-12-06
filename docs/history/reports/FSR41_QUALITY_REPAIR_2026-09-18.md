# FSR4 image quality fails with HDR preview status

## Final state: user terminates and rolls back

The user later authorized compilation and not packaging, so he continued to verify the size and layout modification; then he clearly requested "Stop, FSR4.1 will be rolled back". This time, the UI, provider, format adaptation and experimental scripts were withdrawn according to the final decision. Descriptions such as "not compiled" below only represent the previous stage, and do not mean that there will be no subsequent compilation. The study is no longer continued and the HDR status prompt remains independent.

Before cancellation, the candidate had undergone GPU verification of 1080p/1440p/4K and real videos on RTX 5070; the fixed pattern 4K MAE dropped from 16.34 to 11.73, but texture overshoot, brightness error and overall image quality issues pointed out by users cannot be judged as passed based on this. The candidate has not received user image quality acceptance and has not been released; RTX 30/40 has not been tested.

Historical evidence:`E:/项目/Veyra/tests/fsr41-quality-20260918`; Candidate log:`E:/项目/Veyra/logs/fsr41-nvidia-20260918/quality-final-build.log`. External candidate providers and withdrawn test packages are only retained as historical products, and they are no longer loaded by the current program. The rollback result is based on the latest WORKLOG record.

## current conclusion

After users tried the interface test package, they clearly reported that FSR4 "obviously blurred and details were lost", and this round of image quality acceptance failed. User requests no longer build; no new DLLs, EXEs, or test packages are generated. Existing APIs, non-empty images, and continuous running results are retained as calling/stability evidence and cannot be considered image quality acceptance.

Workspace:`E:/项目/Veyra/worktrees/fsr41-nvidia-20260918`, branch `codex/fsr41-nvidia-20260918`. Previously unsubmitted UI access modifications will be retained and will not be merged or published.

## Confirmed FSR Dimensional Defects

upstream `int3rrobang/fsr4-int8-reverse-engineering` fixed commit `88635b94083965a7c3b5f64e099808b8ba2ce576`; This round of query GitHub HEAD is still submitted for this purpose. The source code is in `E:/项目/Veyra/deps/fsr41-nvidia-20260918`. 

- `bench/tools/build_411_dll.py`: The middle work size is fixed at 960x540, the output work class is fixed at 1920x1080, and 17 tensor sizes are generated from this.
- `bench/provider411/provider.h`:scratch fixed at 20,880,256 bytes.
- `bench/provider411/provider.cpp`: The middle layer uses a fixed dispatch number of manifests.
- `bench/shaders/reimpl411/pass0_post.hlsl`: Constants such as line spacing 15392 and border 961/541 are fixed. Other layers also contain fixed offsets and layouts.
- `bench/provider411/frame.cpp`: The output size, header constants and dispatch of PRE/POST are variable, but the above intermediate calculation layout is not changed synchronously.
- upstream `docs/PROVIDER_411_INTEGRATION.md` Clearly state that P4.8 only modifies the header size, tensor and intermediate dispatch are still fixed; different work classes need to be re-derived or corresponding capture verification.

Veyra hands the actual 4K output size to this provider and cannot assume that the model supports 4K based on the success returned. This is a definite size fit notch. **It cannot be further inferred that the input must have been scaled down to 540p, nor can it be assumed that this explains the entire blur. ** This round only adds diagnostic logs for non-1080p requests. It is not pretending to be an algorithm fix, and there is no new loading access control.

## Supplementary examination of existing images

Execution (not built):

```powershell
./tools/image_check/compare_sr.ps1 -Reference E:/项目/Veyra/tests/fsr41-nvidia-20260918/media-baseline/fsr-frame.png -Candidate E:/项目/Veyra/tests/fsr41-nvidia-20260918/media-fsr4/fsr-frame.png
```

The same video frame, output 1920x1080: average brightness 21.27 / 21.03, brightness MAE 0.40 / 255, script edge gradient 2.100 / 2.045, ratio 0.974. This script gradient takes the blue channel, which is only a local sharpness clue, not an image quality score; adding noise or sharpening can also improve it. Single frame results cannot replace the user's dynamic experience.

Already `tests/fsr41-nvidia-20260918/4k/fsr-frame.png` Uneven edge disturbances are visible on the chessboard; the original test still passes, indicating that the threshold is insufficient.`Fsr41VideoTests` For movies, it is only required that the maximum value of brightness is greater than the minimum value. The MAE threshold for composite images is also too wide and cannot bear the acceptance of detail preservation.

## Repair route and acceptance

1. First go back to the model layout matching 720p -> 1080p, fix the same PTS and output size, and compare it with the unenhanced, existing FSR3 and FSR4; separate the size error and the loss of timing details.
2. Derive tensor dimensions, scratch offset/spacing, dispatch and shader variants for all layers, with unified support for target output. Prioritize the use of upstream host/selector implementations with clear permissions; some layers currently only have fixed official containers, and cannot be declared universal by just changing a few width and height constants. The blocking scheme requires independent overlapping areas, motion coordinates and historical verification, and cannot be assumed to be directly seamlessly spliced.
3. Check color space, motion units/symbols, reprojection, and historical weights after dimensions are consistent. The existing zero jitter, estimated optical flow, constant depth, and fixed exposure are video input limitations; this round has not confirmed which of them causes blur. Do not falsely report non-existent jitter samples to real videos.
4. Check detail preservation, smearing, and flickering at the same size using text, hairline, texture, motion occlusion, and cutaway sequences; verify center/corner separately. The indicator can only be assisted and cannot be released with non-empty images, sharpened gradients or success counters.

**FSR4 image quality has not been fixed yet. **Full model size fix and timing A/B require subsequent implementation, build and verification with real GPU images. This round follows the no-build requirement and does not re-mark existing packages as fixes.

## Actual behavior of HDR and source code modifications

`EnhancementSettings::useHdrPreview` Requires HDR display to be enabled;`EnhanceGraphDesc::convertVideoHdr` HDR output required. Therefore, in an SDR display environment, the preview does not perform TrueHDR conversion at all and retains SDR; it does not convert to HDR first and then map it back. HDR off-screen export is an independent output path and does not rely on monitor support.

SDR monitors don't offer the peak brightness and dynamic range of true HDR. HDR appearing gray is usually a sign that the PQ/color space is misinterpreted or lacks correct tone mapping, and is not a sign of successful functionality.

Source code added `PlayerSnapshot::videoHdrStatus`, provided by the engine's actual processing graph status; the settings page displays running, SDR preview unconverted, native HDR without conversion, closed or waiting states under the RTX Video HDR switch. Independent of potentially long LUT warnings, leave two lines and move the slider down to avoid overlapping states and parameters. **It has not been compiled and the new interface has not been verified. The current test window will not get this modification. **

## This round of verification and products

Perform source code reading, upstream HEAD query, visual/numeric comparison of existing PNGs,`git diff --check`. No new Create/Evaluate, GPU regressions, builds, or packaging; no new binaries, SDKs, models, or images coming to Git. New diagnostic logs will be generated when compiling and running in the future, and there are no forged running logs in this round.

Existing UI packages are still located in `E:/项目/Veyra/test-packages/fsr41-ui-20260918`, the existing evidence is located at `E:/项目/Veyra/{logs,tests}/fsr41-ui-20260918` and `E:/项目/Veyra/{logs,tests}/fsr41-nvidia-20260918`;Reserved to reproduce failure, no additional intermediate package is created in this round. The next task is to fix the model size contract and establish dynamic image quality A/B, which cannot continue as a passed candidate for delivery.
