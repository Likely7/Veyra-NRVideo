# 1.4.2 Publish execution records

## Scope and Authorization

2026-09-19 Users requested to fix the full-screen prompt, repackage and release GitHub 1.4.2. The update report focuses on RTX Video HDR and frame synchronization. Integrating the current modifications of codex/screen-capture-20260919 and its ancestor isolation feature, NVIDIA FSR4 has been withdrawn. Remote user README update 5034212 is also retained.

The new group QR code and HDR comparison pictures are provided by this user and can be found in docs/images/1.4.2/community-group.png and rtx-video-hdr-comparison.jpg respectively. The original sponsored image has not been changed, width=220 for each of the two images. The screenshot of the new group itself indicates that the QR code is valid until September 26, after which the user will need to provide a new code.

For the identity and license of the TrueHDR original, see RUNTIME_COMPONENTS_1.4.2.md, which is packaged and verified file by file; other components are used, excluding SDK, models, credentials, logs, PDB or test media. User images are explicitly authorized document assets.

## Repair and verification

- AppShell.cpp: Full screen switching TTM_POP clears the pop-up prompt, TTM_ACTIVATE disables during full screen, exit recovery.
- delivery.ps1: Explicit OutputDirectory/FixtureRoot, the old quality probe uses relative output paths to avoid narrow path damage to the Chinese directory; does not change the test passing conditions.
- Build: scripts/build-isolated.ps1 -Root. -BuildDirectory E:/项目/Veyra/build/screen-capture-20260919 -DependencyCache E:/项目/Veyra/build/frame-pacing-20260918/CMakeCache.txt -TempDirectory E:/项目/Veyra/tmp/release-1.4.2-20260919 -DisplayVersion 1.4.2 -Targets veyra,veyra_quality_probe,veyra_capture_compressed_tests. exit0.
- Real GUI: Open visible-scene.mkv, professional mode F11 full screen for more than 30 seconds, the screen is normal, the control bar is hidden and the prompts are not left; Escape restores the window. The Not Viewed Window Alone prompt appears again.
- The delivery software short test passed in 59.587 seconds, runId be6d0f26d06442b8adae925f15157a57, and the result is located in E:/项目/Veyra/tests/release-1.4.2-20260919/delivery/. Native 4K NR/NVOF, playback synchronization, controls, pictures and H.264/HEVC including audio track export passed; compression capture special clear SKIP (lack of specified test materials), will not be counted as capture acceptance.
- Newly compiled veyra_video_hdr_tests, run-short-test.ps1 -Arguments 6,1,0 -TimeoutSeconds 60: pass=1, TrueHDR Create/Evaluate result=0x1 seh=0, NR=12, SR=12, generatedBatches=10. RTX5070/616.56, non-physical HDR display measurement.
- Official packaging: scripts/package-portable.ps1 -Root. -Version 1.4.2 -OutputDirectory E:/项目/Veyra/releases/1.4.2 -BuildDirectory E:/项目/Veyra/build/screen-capture-20260919 -DependencyRoot <main checkout>. 120 files were hashed and read back one by one, and the QR codes were each 220 wide.
- The first delivery failure was because the quality probe relied on runtime_local/config in the working directory; the second image saving failure was because the old probe had a narrow Unicode path. The running configuration has been isolated and corrected with relative output paths. Failure logs are retained and will not be used as evidence of product passing.

The passing evidence of seven groups of UI, device FPS, WGC/DXGI, NR/DLSS4X and portable package in this previous round can be found in UI_CAPTURE_RATE_1.4.2_2026-09-19.md. 30/40 HDR, Feedback 5060, VC-007PRO device frame limit and PS5 are not implemented this round.

## Products and current status

Build directory E:/项目/Veyra/build/screen-capture-20260919.
This time logs/tests/tmp is located in the subdirectory of E:/项目/Veyra/ corresponding to release-1.4.2-20260919.
The official package is planned to be located at E:/项目/Veyra/releases/1.4.2, including a portable package, corresponding source code and SHA256.
All seven sets of official package portable-smoke passed, the command scripts/acceptance/portable-smoke.ps1 -PackageDirectory E:/项目/Veyra/verify/1.4.2/Veyra-1.4.2-win64-portable -InputFile E:/项目/Veyra/tests/1.4.2beta/visible-scene.mkv -OutputDirectory E:/项目/Veyra/tests/release-1.4.2-20260919/portable-smoke-CaseSeconds 7. Limiting PATH and temporarily closing the manifest can still load the dependencies in the package, and the actual screenshot content is normal. Portable ZIP 472315996 bytes, SHA256 6C425177854DECD1FC4ED0D5BBECEFECE114AD28B72C638D7A5786CFC3210890.

The local publishing acceptance is completed, and main/v1.4.2 is to be pushed and assets uploaded; the remote records after publishing are appended to the WORKLOG.
