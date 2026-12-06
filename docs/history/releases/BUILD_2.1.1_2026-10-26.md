# Veyra 2.1.1 local complete package for testing

This package uses Release configuration, and the application displays version 2.1.1 and PE file/product version 2.1.1.0. Built from the currently completed capture review branch, it is not equivalent to being merged into main or published on GitHub.

## Major changes since 2.1.0

- Post-processing real-time recording and audio life cycle fixes; AMD's status of turning off super resolution is fixed.
- Minimalist/professional mode 90° screen rotation is adapted to the preview layout; rotation is the current preview capability, and there is no new recording/export rotation commitment.
- Each layer of NR internal processing resolution has a new 25%–100% manual ratio; video export supports fixed/percentage internal size, and the final export size maintains the selected output size.
- Fixed frame generation path synchronization display status query blocking; VRR/refresh rate/HDR changed to shared event-triggered query, and the signal area provided a refresh entrance. HDR has no cache waiting limit of 100ms, and recovery is allowed on failure.
- List mode spatial anti-aliasing is moved to the NR group to prevent subsequent NR from covering the AA effect; there are actual changes in offline same-frame GPU verification, and the effect varies depending on the material.
- Screenshot prompts to wait for actual encoding to complete, HDR screenshot reports real JXR path; full screen/maximized recovery and playlist focus fixes.
- #67 NR/NVAPI closes the life cycle; capture card without timestamp preparation sample will be skipped after normal confirmation, no failure will be returned to the driver, and PTS will not be forged.
- Complete the layout before the menu is opened for the first time, and fix text position jumping; retain the original pop-up animation of 2.0.7, and do not introduce fade-in and fade-out replacement.
- AMD's native HDR and NR are restored to the HDR base after being enhanced by SDR linear proxy; the model still infers according to the SDR contract and does not claim the model's native HDR. The performance and stability of the actual RX9000 card are yet to be tested.

## Test method

Select the complete ZIP corresponding to the graphics card, completely unzip it to a new directory, and run veyra_qml_ui.exe. Don't just replace the old package EXE. The old package can be retained for comparison; the program will still read the original user settings. This round of packaging/automatic acceptance uses independent configuration and does not change the user settings.

Prioritize the return of NR/anti-aliasing switch, NR internal scaling and video export, with audio recording, full-screen recovery, rotation and HDR screenshots. If you encounter an abnormal capture frame rate, first turn off 60→30, deduplication and enhancement, and check the real input FPS; the displayed FPS submitted is not the actual displayed FPS on the physical screen.

## known boundaries

- The external user's 4K YUY2 problem of about 53fps and about 26fps after turning on 60 → 30 is only diagnosed in this round, and the root cause is not repaired.
- The first cause of audio and video stoppage after T911/RTX3080 is enhanced has not yet been determined; this package does not include the fix for this problem or the first stoppage diagnosis instrumentation, so it cannot be claimed to have been solved.
- Problems with the CV710 built-in audio monitoring card screen and 3090 shutdown still need to be retested by the original user's machine; passing the acceptance test of this machine does not replace the original hardware.
- This machine does not have RX9000, AMD package startup/content inspection is not equivalent to AMD NR actual inference verification. Long-term graphics memory growth has not yet been declared a cure.
- There is no new verification in this round of actual card performance in which VRR takes effect, screen end-to-end delay, and all effects are turned on at the same time. Lecram native link access is still suspended.
- The running components continue to use the original 2.1.0 controlled donor; community/experimental tags, licenses and hashes are retained, and the list is not locked for users to replace the compatible runtime library by themselves.

Build script scripts/acceptance/build-recording-handoff.py, resume task codex-build-2.1.1-resume-20261026, reuse build/claude-screen-recording-20261022, parameter --reconfigure --label 2.1.1 --jobs 2. The packaging and verification scripts scripts/acceptance/package-2.1.1.py and stage/seal/cold are all passed to --task codex-build-2.1.1-resume-20261026.

The current evidence is written to E:/项目/Veyra/{logs,reports}/codex-build-2.1.1-resume-20261026 and delivered to E:/项目/Veyra/test-packages/codex-build-2.1.1-resume-20261026. The specific build/test receipt and package SHA are subject to DELIVERY.json and FINAL.json. This article does not state in advance that the checks that have not yet been executed have passed. For completed repair acceptance, see also CAPTURE_REVIEW_REPORT_2026-10-26.md, CAPTURE_AUDIO_MAIN_REPORT_2026-10-25.md and MENU_AMD_HDR_REPORT_2026-10-26.md. The old suspended stage will not be delivered this time.
