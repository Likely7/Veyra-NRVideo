# SR exercise guidance controlled control

Cycle78, baseline `8fc00d4`. Following the [4K reconstruction experiment](SR_RECONSTRUCTION_2026-09-08.md) of both scenes and all inputs, color, depth, SR parameters, zero jitter, history reset, replaces SR motion input alone. **Accurate tectonic motion improves the SR error for both samples, but still does not eliminate the temporal stability gap with ordinary spatial scaling; all zeroing motion is not a correct fix. **

## diagnostic boundaries

`EnhanceGraphDesc.srMotionProbe` Borrow resources for diagnostics which are empty by default and only test assignments. Verify that SR is enabled, the resources belong to the same D3D12 device, working extent, RG16F, single mip/slice/sample, and readable; the three negative controls of wrong size, format, and closed SR must be rejected before successfully initializing the normal group. Normal product entry does not set it.

The resource only replaces the Evaluate motion of SR, and the NR/FG path remains unchanged. Tests synchronously upload and restore NON_PIXEL_SHADER_RESOURCE before source frame submission, holding onto graph drain/shutdown; these uploads, waits, and pixel readbacks do not enter normal playback/export. The construction motion is current→previous, and the unit is output pixel: background +4x, foreground -8x; RG16F corresponds to half bit mode 0x4400 / 0xc800, y=0. Write 0 for first frame, out-of-bounds and front and rear background identity change positions. Zero vectors do not guarantee that model history is safely excluded.

Modes: 0 normal scaling; 1 existing SR+estimated motion; 2 repeating mode 1; 3 accurately constructed motion; 4 zero motion; 5 inverting effective motion direction; 6 repeating mode 3; 7 existing estimated motion but off `validateMotion`, retaining the original NVOF cost rules, instead of unconditionally trusting all vectors.

Each group of 24 frames is truly 1920×1080→3840×2160, SR24 (space group 0), NVOF23, reset1; the complete pixel hash of the two types of repeated groups is exactly the same frame by frame. The 24 scoring frames do not run NR/FG, but the shared graph initialization still creates these features and performs an FG warm-up that does not participate in scoring.

## index

Only frame4–23 are counted below, and the first 4 frames are skipped; the first correspondence of the time error still comes from frame3. The observation window, called a skipped start frame, does not prove that the model has converged or reached steady state. The raw metrics for a full 24 frames still print as `SR_RECON`. The unit and known motion alignment and occlusion elimination methods are the same as the previous experiment.

| Scene / SR Sports | MAE8 ↓ | Time error MAE8 ↓ |
|---|---:|---:|
| Checkerboard/Normal Zoom | 15.9796 | 0.007211 |
| Checkerboard/Existing estimate | 12.8635 | 7.77054 |
| chessboard / accurate construction | 12.7557 | 4.39519 |
| Chessboard / Zero Movement | 36.0011 | 3.47346 |
| Chessboard/Reverse Movement | 39.8038 | 8.57094 |
| Checkerboard/Turn off filtering | 12.8615 | 7.13306 |
| Move foreground / normal zoom | 1.92688 | 0.006755 |
| Mobile Prospects/Existing Estimates | 1.73715 | 0.227132 |
| Moving Outlook/Accurate Construction | 1.56788 | 0.144580 |
| Mobile Outlook/Zero Movement | 6.06699 | 0.752772 |
| Moving foreground / reverse movement | 3.04345 | 0.998255 |
| Move foreground / turn off filtering | 1.71319 | 0.221763 |

The improvement in accurate motion proves that the current SR actually responds to motion and also shows that estimated motion is one of the influencing factors. However, the constructed scene has a priori real correspondence, and ordinary videos do not have this information; this diagnostic resource cannot be connected to normal playback and disguised as "accurate motion has been achieved". The remaining time error cannot be directly attributed to a parameter that has not been independently verified.

Although zero motion in the chessboard scene reduces the time error, it significantly increases the spatial error, indicating that only optimizing a single time indicator will select the wrong solution. Periodic textures, integer displacements favor spatial scaling; conclusions do not generalize to natural video, subpixel motion, or subjective image quality rankings. Do not default to adding new depth models, switching SR, or claiming that existing motion filtering is better across the board.

## Commands and Records

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Root "$PWD" -Preset x64-release
out/build/x64-release/veyra_sr_reconstruction_tests.exe <only directory to ignore> 0
out/build/x64-release/veyra_sr_reconstruction_tests.exe <Another unique ignored directory> 1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/loop-gate.ps1 -Gate phase7
```

Build log `logs/optimization-goal-20260908/build-cycle78-legacy.log` exit0. Each process is started hiddenly and uses a 275-second watchdog.

Initial 7 groups/scenario:`sr-motion-0-022d569e0cf84219ae6e3961b0731294`44.835 seconds,`sr-motion-1-673362e8dc004b22b0b9f479e3931bfa`49.665 seconds; Scenario 1 after adding resource negative control `sr-motion-contract-0d6e2bc37bbb4b169b3860fe2312ecdc`49.659 seconds, both exit0/debug0 and the indicator reappears. The path prefixes are all `logs/optimization-goal-20260908/`. The three expected graph contract error logs for negative comparison do not mean that the GPU execution failed.

Final 8 groups/scenarios:`sr-motion-final-0-978ea39fa951411f9a3f9d82f2239c41`48.652 seconds,`sr-motion-final-1-f755274a89804bd19d4da245b3a712b2`55.509 seconds, both exit0. Turning filtering off scored slightly better than current filtering in both samples; there is no sufficient evidence to remove filtering by default, and cross-checking with natural footage and false motion scenes is needed. Accurate movement still has room for improvement compared to the two.

Access control and independent review to be completed. The export integrity check remains unchanged; Phase7/Goal is still in progress, and the next step is to test the effect of filtering on natural footage and select specific fixes based on evidence.
