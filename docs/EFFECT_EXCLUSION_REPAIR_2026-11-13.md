# Full effect culling repair (2026-11-13)

The starting point is local main 2271bc9. Users reported that two areas were drawn, the switch was turned on but had no effect, and they were clearly required to shut down after completion; there was no push/Release authorization.

## Reasons and changes

- manual.log records that the selection accepted=true, but EffectExclusion.dxil missing is repeatedly reported from 16:17 to 16:18. The Agent's private stage inherits the old package shaders but does not synchronize this build. This file is missing and PresentBlit_ps is still the old version. This is a delivery omission, not a user selection error. Two items have been replaced atomically, and all 88 build shaders are consistent SHA by SHA.
- After completing the files, GPU regression captured another ANR generated frame and did not restore the original image, with a regional average difference of 57.55/255. The ANR Vulkan bridge is generated when the command list is submitted, and the mask composition of the same list is performed in advance and subsequently overwritten. Only "ANR + full effect culling" is submitted for generation first, and then synthesized with the next list in the same queue; no CPU fence wait or unsourced frame window is added, and the remaining backend/closed mask paths remain unchanged.
- Added scripts/acceptance/sync-built-shaders.py, which only checks by default. Explicit --apply only allows for atomic replacement and avoids writing through hard links. Changes are rejected when the target app is running. This protection has been tested. The development guide requires that manual stages must also be used. The official package-qml-release.py is originally copied from build/shaders.

## This verification

The source/build is still located in worktrees/main-claude-anr-20261113 and build/codex-main-claude-anr-20261113 of E:/项目/Veyra; the task name of this round of logs/reports/tests/tmp/archives is codex-effect-exclusion-repair-20261113.

```powershell
py -3.11 -X utf8 -B -I scripts/acceptance/build-recording-handoff.py --task codex-effect-exclusion-repair-20261113 --root E:/项目/Veyra/worktrees/main-claude-anr-20261113 --build-dir E:/项目/Veyra/build/codex-main-claude-anr-20261113 --label 2.1.5-main-integration-test --jobs 2 veyra_repair_fg_tests veyra_qml_ui veyra_repair_contract_tests veyra_preset_library_tests
py -3.11 -X utf8 -B -I scripts/acceptance/sync-built-shaders.py --build-dir E:/项目/Veyra/build/codex-main-claude-anr-20261113 --app-dir E:/项目/Veyra/tests/codex-fg-quality-labels-20261113/app --apply --report E:/项目/Veyra/reports/codex-effect-exclusion-repair-20261113/SHADERS-APPLY.json
py -3.11 -X utf8 -B -I E:/项目/Veyra/reports/codex-effect-exclusion-repair-20261113/gpu.py
py -3.11 -X utf8 -B -I E:/项目/Veyra/reports/codex-effect-exclusion-repair-20261113/gpu.py --extra
py -3.11 -X utf8 -B -I E:/项目/Veyra/reports/codex-effect-exclusion-repair-20261113/ui.py
py -3.11 -X utf8 -B -I E:/项目/Veyra/reports/codex-effect-exclusion-repair-20261113/verify-export.py
```

- The final 4-target build took 28.4 seconds; after perfecting the fixture, the single target passed in 4.3 seconds. Contract 308/0, preset 629 approved; 2797 translation items missing/0 occupied.
- 11 groups of GPUs, 66 real/80 generated frames: rectangle/ellipse/feathering/size adaptation/SDR/PQ HDR/VFG3X/DLSS2X/ANR2X and 6X/NR+SR coexistence passed, D3D12 error 0. The independent non-effect image is the true value of the original image, the real B is restored to the original B, and the generated frame is restored to the original A; the average internal sampling difference is ≤0.424/255, the sampling difference outside the area is 0, and the corners of the elliptical frame remain enhanced. The feathered boundary uses an independent linear light mixing criterion, and the enhancement is indeed different from the original image.
- The real UI draws rectangle/ellipse, 39px feathering, start and stop, cut ANR, seek and export, and finally 0ERROR. GUI real ANR2X worker 60 source → 120 output; FFmpeg independently decodes 120 frames, PTS monotonic, source interpolation maximum difference is 0.333us; the average difference between the encoded sampling within the generated frame mask and the original A is 0.80–1.48/255, and there is still a 31.67/255 enhancement difference outside the area.
- The final program actually started/exited normally with 0, 0ERROR; the active app asset change protection refused to pass. 19 ANR originals and 104 QML module files are verified, and the running component/user configuration/default value/gold-red mark is maintained.

Failure receipts SHADERS-BEFORE, GPU-first, and GPU-before-anr-fix are retained. Initially, the HDR fixture only enabled HDR output but provided SDR input, which was correctly rejected by the product contract; it was changed to clear P010/PQ and passed. The first round of UI failed --export-out to enter directory selection and a createDIB error occurred, and only terminated this task instance; retained UI-first.json and logs/ui, added parameters/new configurations and retried with 0ERROR, failed to pass the failed round, and did not claim to cure the independent createDIB problem.

This round of XeSS only has real frame/mask resources in the image, and has not re-tested the frame UI superposition rhythm generated by the SDK; it has not tested other graphics cards or screen optical delays, and does not give new image quality ratings based on this.

## Delivery and Cleanup

The original entrance tests/codex-main-claude-anr-20261113/start main integration test.cmd remains unchanged, still points to tests/codex-fg-quality-labels-20261113/app and retains the original manual-profile. The new EXE SHA256 is 00b39a4f89ad4d12a55abbdbab558a589ceb012927c7c52e958e73155b8d171f; the old 3b5d20a3 single EXE archive archives this task, and there is no full project backup.

The temporary QA app retired 1779 files after checking the absolute path, no reparse, and no active process; the logical 1,087,848,888 bytes does not equal physical recycling. When the E disk was available, the measured increase was 46,112,768 bytes. Keep the current app/build, test source and necessary pictures/output videos/failure receipts/configurations. The evidence is that reports have the same tasks as CLEANUP.json, DEPLOY.json, EXPORT-INDEPENDENT.json, and FINAL.json. The source code is only the local main, not pushed/released; after the recording is completed, it is shut down normally according to the requirements of this round of users, and other applications are not forced to end.
