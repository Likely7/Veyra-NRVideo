# Complete the FSR individual optical flow repair planned by Claude (2026-10-12)

Users asked about the FSR bug and Claude's other work was completed. Rechecking the latest chat and its approved docs/JELLY_FIX_PLAN_2026-10-12.md, the initialization omission of FSR is clearly within the original plan. It was an omission to exclude this item when I first took over; previously f468dfb only completed the XeSS part, and the entire plan cannot be said to be completed.

Keep checkpoint/xess-handoff-complete-20261012, its source-after.bundle, and all old receipts. Continuing codex/xess-handoff-20261012, this round of independent products E:/项目/Veyra/{archives,build,tmp,tests,logs,reports}/fsr-flow-followup-20261012; start.json records f468dfb, main, initial immutable baseline and bundle/final receipt hash. 61 Old Tree/509 Dirty file protection continues. No Agent, main merge, push, Release or shutdown.

## Minimal fixes and verification

1. Add three real consumption use cases of product-only, auto-only, and zero-only to the original FG boundary diagnosis. NR/SR/standalone are all turned off, and there is no need to inject motion textures. Assert the actual number of NVOF executions and retain the original J0 product to force standalone comparison.
2. Building the above test with the f468dfb product object, the old path is reproduced: FSR generates 9 frames, but NVOF does 0, contract check fails; D3D12 error 0. The exit 1 of before in logs/fsr-flow-followup-20261012/tests-20261012-115656/receipt.json is an expected failure and cannot be written as the old product passes.
3. The in-graph FG consumer condition of initNvof is supplemented with Fsr/Fsr4, and explicit zero motion is not created, VFG is not created, and stillImage/noFeatures boundaries are retained. Only the FSR paths that originally require optical flow actually initialize the existing backend, without applying XeSS refinements to the FSR or changing the default selection.
4. Build joint XeSS/FSR native GUI; verify FSR optical flow/auto/zero motion against old standalone, XeSS contract, setup rebuild and FSR individual enable/toggle/seek of actual GUI. Real-card results for AMD/Intel graphics cards and FSR4 ML cannot be extrapolated from the native RTX5070.
5. Record the command/result, check that the original main, old tree, original test version and running components have not changed, submit and bundle locally, and deliver the joint test entrance. The acceptance of the real game look and feel still awaits users; delayed research and XeSS model railing issues are still on hold.

## Implementation results

The root cause is that initNvof only recognizes DLSS for the frame generation consumer in the graph and misses Fsr/Fsr4. When NR/SR is turned off and there is no independent optical flow request, although FSR generates frames, it actually gets zero motion. The original J0 product fixture forced enableNvofStandalone, so it bypassed the consumer condition defect. The fix is to only add the original FSR enumeration to existing creation conditions; explicit Zero, VFG, stillImage/noFeatures boundaries are retained, and FSR does not use XeSS-specific FlowRefine/FlowFill.

The existing motion source rules are maintained: FSR Automatic in the engine originally required optical flow; this time, this original rule actually takes effect. The QML attribute fgMotionSource only accepts 0/1 and maps Automatic to a valid zero motion or optical flow state; no UI "automatic" option is added, and the zero motion rules of XeSS Automatic are not changed.

The following relative product paths are based on E:/项目/Veyra. The actual command prefix is C:/Users/123/AppData/Local/Programs/Python/Python311/python.exe -X utf8 -B -I; the script is at tmp/fsr-flow-followup-20261012, and all single tests are under 300 seconds.

| Order/Receipt | result |
| --- | --- |
| build-before.py; logs/.../before-build/receipt.json | 4.11 seconds, new consumption test using f468dfb product graph object link; does not overwrite old builds |
| test.py before; logs/.../tests-20261012-115656/receipt.json | Old product expected failure: generated=9, evaluated=8, NVOF=0, D3D12 error 0 |
| build.py; logs/.../build-20261012-115740/receipt.json | 40.7 seconds, 4 dependent closure objects reorganized, 16 EXE links; reused verified objects, non-clean full project build |
| configure.py; logs/.../configure-20261012-115841/receipt.json | Complete CMake configuration successful, 35.7 seconds; Qt Quick private interface not introduced |
| test.py flow auto zero standalone xess contracts hdr video; logs/.../tests-20261012-115841/receipt.json | All 8 groups passed; longest GTA6 settings rebuild 43.62 seconds |
| gui.py; logs/.../gui-20261012-120643/receipt.json | Real GTA6 4K30, NR/SR fully off, FSR3.1 2X, 30.8 seconds; NVOF/seek/zero motion/AMD optical flow/frame generation switch/restore NVOF passed, about 60 submitted fps |
| launchers.py; reports/.../launchers.json | Two actual CMD entries read configuration, start and exit in 9.77/9.47 seconds; probe deletion, Main.qml recovery |

FSR3.1 consumption test of native RTX5070:

| Path (NR/SR off) | NVOF actual execution | Generate/score frames | Contour tape MAE8 |
| --- | ---: | ---: | ---: |
| Old products have explicit optical flow, independent optical flow is turned off | 0 | 9/8 | 10.5214 |
| After repair, explicit optical flow and independent optical flow are turned off. | 9 | 9/8 | 2.0412 |
| After repair, the engine Automatic, independent optical flow is turned off | 9 | 9/8 | 2.0411 |
| Explicit Zero after fix, independent optical flow turned off | 0 | 9/8 | 10.5214 |
| Original J0 forced independent optical flow control | 9 | 9/8 | 2.0411 |

All fixed FSR group debug errors 0, real frame not enhanced MAE=0. XeSS contract remains at 160 checks, 6 changed frame pairs, 0 failures/debug errors; Color/HDR/Settings rebuild regression passes. These synthetic errors are evidence that motion input was actually used and cannot be expressed as a percentage reduction in real game jelly. FSR turning on optical flow alone now actually consumes optical flow GPU time, which is the cost of recovering selected features from false zero motion; there is no measured or claimed speedup for this round.

## Dense vertical bar regression

Completing the original Claude plan for a dense vertical bar horizontal shift comparison: Add a bars scene in the diagnostic test. The upper three-quarters are vertical bars with a spacing of 22px/width 4px, and a horizontal shift of 27px/source frame. The foreground characters are still. The unique texture corners are reserved below to determine which frame pair the screen capture belongs to; the quality score only covers the upper vertical bar area to prevent periodic textures from confusing frame identities. No changes to the product algorithm or original run/orbit scenarios.

rebuild-boundary.py final receipt logs/.../boundary-build-20261012-121135/receipt.json (4.12 seconds), only rebuild/link diagnostic exe, product and remaining 15 exe hashes maintained. bars.py receipt logs/.../bars-20261012-121146/receipt.json: The old/new optical flow of the same EXE fully scores 11/11 intermediate frames respectively, matchedReal=0, D3D12/capture error 0. The MAE8 of the character outline zone in the vertical strip area is 10.1397→9.7037, and the far background is 12.4370→10.2953. There is no negative gain in this group; there are still model errors, and it is not claimed that the railing problem has been repaired.

## Failure fixtures and validation boundaries

- gui-20261012-120042 writes the backend string as fsr, the actual API requires fsr3; gui-20261012-120259 also writes the QML motion source that only accepts 0/1 as 2. Both fixtures failed to retain. The complete GUI passes after being corrected according to the real API; Automatic is verified by the above engine test and does not pretend that the GUI has this option.
- The pure periodic picture of bars-20261012-121021 cannot reliably pass the nearest neighbor matching of the original whole picture, and only 1/11 target frames, exit1, are recognized. Retention failed; after adding an independent aperiodic matching area, the full 11/11, original 12 MAE identity threshold and zero capture errors are still required, and are not relaxed to allow partial frames to pass. The scoring area excludes matching auxiliary areas. Eventually both old/new comparisons are re-executed.
- This machine is actually verified to be NVIDIA RTX5070, FSR3.1 and the AMD optical flow provider that can run on this card. Code coverage for Fsr4 initialization enumeration, but no AMD/Intel graphics or FSR4 ML real card acceptance; no extrapolation of compatibility. The original XeSS overhead/image quality numbers still correspond to their standalone tests, with no reruns and unmodified performance A/Bs.
- Default GPU priority, 33ms statistics/about 250ms status update, running components and real user configuration are maintained; there is no new readback/frame-by-frame waiting for normal playback. The real game look and feel, long-term video memory and screen end-to-end latency have not been tested. Research on railing model issues and delays is still on hold as requested by users.

## local delivery

Federation GUI is E:/项目/Veyra/tests/fsr-flow-followup-20261012/app, version 2.0.6-xess-fsr-fix-test-20261012, SHA256 02d10c603da2a49c3bb2a352b3f741c241626d959baba97d482c594fddb342c6.

- Start-XeSS-FSR-Test.cmd: independent configuration, XeSS2X/explicit optical flow/NVOF, original NR layer internal 1080; continue to do real game look and feel testing.
- Start-FSR-Only-Test.cmd: Another independent configuration, NR/SR fully off, FSR3.1 2X/explicit optical flow/NVOF; verify this defect.

There is no new runtime compressed package; the old XeSS test directory, launcher, all original receipts/bundle and 61 old trees/509 dirty files remain. seal.py verifies the build input, current EXE/QML/running component, receipt and scope item by item; reports/fsr-flow-followup-20261012/final.json records the final local submission, incremental source code bundle, checkpoint and protection results. Not main merged, pushed, released, or shut down.
