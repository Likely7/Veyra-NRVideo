# Super resolution reconstruction comparison of known 4K footage

Cycle77, baseline `3aa9c77`. This round only adds independent diagnostics and CMake target, and does not change the product default configuration or export integrity check. **The current DLSS SR reduces the spatial error in the two constructed samples, but increases the error change and maximum local error after motion alignment. It cannot be claimed to comprehensively improve image quality based on this. **

## Enter and compare contracts

`tests/integration/SrReconstructionTests.cpp` Generates a frame-by-frame accurate 3840×2160 RGB8 reference; first decodes sRGB to linear light, 2×2 box averaging, then encodes to 1920×1080 RGB8 input. The same input goes through the shared EnhanceGraph's ordinary linear bilinear scaling, DLSS SR, and recreated DLSS SR repeating groups in sequence. All group outputs are true 3840×2160 resources. The 24 rated source frames do not run NR/FG, and NVOF is actually executed; the shared graph initialization still creates NR/FG, and there is an FG warm-up Evaluate with frameId=0, which does not participate in this scoring.

24 frames per group, 60fps PTS, first frame reset only. Save the last output, last source input, and 4K reference PNG of each set; errors are calculated for all 24 frames, rather than replacing the last frame of the sequence. The complete pixel hash of the SR repeating group must be the same frame by frame. Each scene independent process sets a watchdog of 275 seconds.

- Scene 0: Checkerboard texture of four frequencies (square side length 4/8/16/32 output pixels), with the overall left shift of 4px per frame.
- Scene 1: The smooth periodic background moves 4px to the left every frame, and the foreground with fine texture moves 8px to the right every frame, creating coverage and exposure.
- Reconstruction MAE / PSNR / Maximum Error are all RGB8 encoded value measures, including starting frame; excluding alpha.
- temporalErrorMae8: Calculate the absolute mean of the difference between the current output error and the output error of the corresponding scene point in the previous frame. Correspondences are derived from tectonic movements and do not use the measured NVOF to evaluate themselves. Exclude points where out-of-bounds and foreground identities change. It is a temporal error metric for this sample, not a subjectively calibrated "flicker score".
- The motion in both scenes is integer input pixel translation, which is particularly beneficial for the temporal stability of ordinary spatial scaling; it does not represent natural footage, sub-pixel motion, compression, or all occlusions.

## Actual measurement results

| scene/path | RGB8 MAE ↓ | PSNR dB ↑ | Maximum error ↓ | Time error MAE8 ↓ |
|---|---:|---:|---:|---:|
| Multi-frequency checkerboard / normal zoom | 15.9795 | 19.0963 | 84 | 0.007202 |
| Multi-frequency chessboard / DLSS SR | 13.8156 | 20.3638 | 140 | 8.36538 |
| Move foreground / normal zoom | 1.92695 | 30.5818 | 64 | 0.006848 |
| Mobile Outlook / DLSS SR | 1.76538 | 30.8184 | 111 | 0.309143 |

SR repeating group pixels are accurately reproduced frame by frame. Each group SR Evaluate 24 (space group 0), NVOF23, reset1, NVOF failures0, D3D12 ERROR/CORRUPTION0. Actually running on native RTX, all groups exit0. Viewed non-black and structured moving foreground SR PNG.

- Scene 0:`logs/optimization-goal-20260908/sr-recon-final-0-b240e19c658c43d2bc06b06c4f4442ea/`, 17.030 seconds.
- Scenario 1:`logs/optimization-goal-20260908/sr-recon-final-1-42eb27fb292f4be0814b1e6d2c42de08/`, 19.956 seconds.
- per directory `stdout.log` Contains the actual Create/Evaluate and `SR_RECON` summary; summary`result.json` Record the exit code and time taken.

SR stage uses the existing GPU timestamp, skipping the first 4 frames and 20 samples each: the first round of scene 0 means 3.007ms/P95 3.285ms, the repeat round is 3.036/3.425ms; the first round of scene 1 is 2.981/3.387ms, and the repeat round is 3.005/3.253ms. This is just the SR stage, excluding NVOF/decoding/display, etc.; diagnosis includes frame-by-frame readback and waiting, which cannot be converted into normal player FPS or end-to-end delay, and 20 samples is not a long-term performance conclusion.

## Decisions and unfinished business

Keep the current optional SR, do not force replacement of user settings, and do not treat the 4K output tag as an image quality guarantee. Do not add the default depth model or overlay another super resolver. This experiment did not separate the influence of optical flow error from the historical processing of SR itself; the next step should be to check the control and natural materials of known motion guidance, and then decide on the specific modification method, which cannot be directly attributed to a single parameter.

RTX Video SDK was not found in local project and targeted Downloads filename searches and has not been plugged in or measured for revenue. The natural compression material, subjective image quality and SR/NR joint quality acceptance have not been completed. Phase7/Goal is still in progress.

Actual command:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Root "$PWD" -Preset x64-release
out/build/x64-release/veyra_sr_reconstruction_tests.exe <The only ignored log directory> 0
out/build/x64-release/veyra_sr_reconstruction_tests.exe <Another only ignored log directory> 1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/loop-gate.ps1 -Gate phase7
```

Build `logs/optimization-goal-20260908/build-cycle77-final.log` exit0. [Independent read-only review](REVIEW_SR_RECONSTRUCTION_2026-09-08.md)The access control has been approved, and only this special item is covered.
