# Current project status

Updated on 2026-12-05. [Veyra 2.2.4](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.4) Officially released with NVIDIA and AMD installers, portable version and Ed25519 signature online update index. [Full update notes](RELEASE_NOTES_2.2.4.md) · [Corresponding source code](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.4-sources). 

[2.2.3 Historical releases](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.3) · [Full update](RELEASE_NOTES_2.2.3.md) · [Corresponding source code](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.3-sources). 

[2.2.2 Historical releases](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.2) · [Full update](RELEASE_NOTES_2.2.2.md) · [Build Record](BUILD_2.2.2.md). 

[2.2.1 Historical releases](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.1) · [Build Record](BUILD_2.2.1.md). 

[2.2.0 Historical Releases](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.0) · [2.2.0 corresponding source code and construction](BUILD_2.2.0.md). 

## 2.2.3 (under development, local main, unreleased version)

- 2026-12-02 (isolated branch `antigravity/amd-vfg-20261202`, not combined `main`, unreleased version): Added **AMD exclusive VFG (DirectML + HLSL) frame generation backend** (`FrameGenerationBackend::AmdVfg` / `"amdvfg"` / `pipeline::VfgAmdDmlBackend`), the independent open source upstream has been pushed to `https://github.com/Likely7/NV-VFG-Turbo` (`792213e`). **Strict isolation rules (no mixing)**:`AmdVfg` AMD graphics cards only (`0x1002`) using, NVIDIA graphics card (`0x10DE`) continues to monopolize native CUDA VFG (`FrameGenerationBackend::Vfg`), Layer 5 hard gating prohibits cross-vendor routing or fallback. Dual-card isolation and end-to-end playback have been verified on RTX 5070 + AMD Radeon 2-CU core display machine (AMD RX 7000/9000 independent display real-time frame rate to be tested). See [AMD VFG Integration Record for details](AMD_VFG_DML_2026-12-02.md). 
- 2026-12-01: beta1–beta4, deep performance, GPU/super resolution optimization, interface refresh and Codex 12-01 fixes have been prepared for review before release and merged into main, and the NR fine-tuning workbench dragging problem has been fixed. [Prepare notes before publishing](RELEASE_PREP_2.2.3_2026-12-01.md)(Including matters to be decided and unmeasured range).
- Incorporate Antigravity's 2.2.3 transformation, Claude's stabilization repair (implemented according to Codex handover), capture card one-click adaptation and professional mode automatic configuration, 2.2.3 performance solution (two rounds of Fable 5.2 review), and Codex's native NR adjustment and model laboratory (A/B weight axis, layer-by-layer image quality fine-tuning, NR before and after color grading, NR residual layer, NVIDIA Optical flow mesh, recipe and export). For integration trade-offs, verification and GPU usage checks, see [Integration Record](MAIN_INTEGRATION_2.2.3_2026-11-29.md). 
- Sub-record: [Stabilization](STABILIZATION_2.2.3_2026-11-29.md) · [One-click adaptation / automatic configuration](AUTO_CONFIG_2026-11-29.md) · [Performance Plan](PERF_PLAN_2.2.3_2026-11-29.md) ·[Performance plan implementation](PERF_IMPL_2.2.3_2026-11-29.md). 
- Still to be processed: hot switching pauses for up to about 10 seconds, capture card initialization pause, U2 (1:1 RTX video super resolution repair) pending, and review follow-up items for Codex NR code in the integration record.

## 2.2.2

Integration of PS5 dual-button and "default" files, crosshair and subtitle anti-smearing, full-effect HUD protection, real-time translation position and color palette, capture driver blocking isolation, in-app update progress and later restart. Antigravity's startup diagnostics and portable packaging fixes have been mained locally, and portable updates and rollbacks will be retained during integration. Claude's included optical flow, playback, recording, low-latency, and display fixes follow the existing mainline history.

2.2.2 incorporates Lanczos-2 AA minification, #258 smart super resolution, Claude performance diagnostics, recent capture and streaming fixes, SDK updates, and Antigravity startup and packaging fixes. [Integration records since 2.2.1 compared with 1440p60 NV12 real card](INTEGRATION_2.2.2.md) ·[Work log](WORKLOG.md)

## 2.2.0

- The November 20th community fix covers export continuation and file recovery, hardware decoding fallback, subtitle fonts, Xbox audio clock, PS5 controller, Moonlight pairing and virtual camera. #203 Real-time translation is available in "Settings → Playback → Real-time Translation Settings" and the subtitles menu in professional mode. Native models and CPU runtimes are downloaded on demand. For the construction and acceptance scope, see [Work Log](WORKLOG.md). 

- capture card frame, automatic deduplication and 60→30, capture popping and empty compressed frames, VFG/FSR/XeSS stability. Screen capture drag and crop, recording segments, full screen home time, RTP/UDP multicast and network live broadcast time shifting. See [ capture and live recording](CAPTURE_AND_LIVE_PLAN_2026-11-19.md). 
- Claude's all-source high-quality scaling, interface layout and five new languages, frame generation cadence fixes, adaptive magnification, HUD locking, NVENC two-pass encoding with AQ, frame generation output caps and CUDA cache fixes. See [Zoom Record](PRESENT_SCALING_2026-11-18.md)and [frame generation and recording record](PUSHFPS_PORTS_2026-11-19.md). 
- Open "capture card → How to choose capture format?" to read the built-in guide. First select the pixel format and input color, and then set 60-frame capture, deduplication, VFG and super resolution according to the original post.
- [Mageway low latency capture](MAGEWELL_LOW_LATENCY_2026-11-19.md)and [Portable ZIP update with signed manifest](PORTABLE_UPDATE_PLAN_2026-11-19.md)All have been integrated into the source code. The release package has a built-in official update public key to verify the signature list in GitHub Release.
- The distribution provides NVIDIA and AMD installers, portable versions. The Windows installer has not been configured for Authenticode publisher signing. The build, regression and hardware data below are from the respective versions noted.

## PS5 SDR brightness fix

Source-side BT.1886 decoding/sRGB encoding mismatch has been corrected: SDR retains RGB code values, and 8-bit fallback is handled separately from PQ/HDR. Complete construction, actual software hardware decoding and GPU color/file/capture/HDR regression passed; the old strategy’s four-group GPU error was 13/255, the new strategy did not exceed 1/255, and the image rendering error was 0. Current private program `E:/项目/Veyra/tests/codex-ps5-sdr-code-values-20261119/app/veyra_qml_ui.exe`. [Validation and Boundaries](PS5_SDR_CODE_VALUES_2026-11-19.md);The real PS5 same scene has not been retested yet. This round of local main leads the remote end, and the source code is not repaired to pretend that the existing download package has been updated.

## Main line

Only source code:`E:/项目/Veyra/worktrees/main-claude-anr-20261113`, branch`main`. 

After virtual camera Codex processing, the full-resolution output and Claude protocol 2/ordered frame delivery/consumer frame rate/OBS beat repair have been integrated into the main, and the product is submitted.`740534e`. Previously, NR/SR/frame generation, AMD AMF FRC, RX9000 FSR4 fallback, instant playback/F9/microphone, capture monitoring and recording decoupling, browser full-screen XeSS stuck, full-effect elimination editing, sunset theme and startup music repairs have all been fixed in main; old branches have not been merged repeatedly.

The construction and regression results of this round can be found in [Mainline Integration Record](MAIN_INTEGRATION_2026-11-18.md), the plan is shown in [this round plan](MAIN_INTEGRATION_PLAN_2026-11-18.md), the product is located at`E:/项目/Veyra/{build,tests,logs,reports,tmp}/codex-main-integration-20261118`. The full text of the old status is in [History Archive](history/reports/CURRENT_STATUS_before_main_2026-11-18.md), where "latest/not yet main/unreleased" only describes that time.

## Eight community PRs

Consolidation records for November 18 are retained for historical purposes. November 19th [Community PR Integration](COMMUNITY_PRS_2026-11-19.md)Bilibili's exclusive playback, account and expansion logic have been removed, while universal direct links and Dolby Vision have been retained.

#140/#133/#127/#115/#99/#96/#75 retain the original head merge, #136 adopt pure source code (the original DLL/LIB history does not enter the mainline). For the adaptation and evidence of universal browser playback bridge, Dolby Vision, Korean, 300% volume, Xbox/PS5/Elgato/screenshot and Linux OBS filter, see [Record of this round](PR_INTEGRATION_2026-11-18.md). Current build `E:/项目/Veyra/build/codex-pr-integration-20261118/app`, the private test program is located in the same task tests/app; the GitHub integration results are recorded in WORKLOG/FINAL.json. The old mainline integration receipt is still retained as pre-procedural evidence.

## virtual camera

- Enable next to recording, select Veyra Virtual Camera in the live broadcast software; output the complete picture after processing, the size is independent of the software window.
- The default frame rate automatically follows the consumer, and 30/60/120 can be used as the upper limit; 30FPS sources recommend 2X or 4X with 60FPS live broadcast, and the inherent fast and slow alternation of 3X from 90→60 cannot be eliminated.
- When system components expire, the settings page prompts "Update components"; installation requires personal confirmation of the Windows administrator interface. The old protocol module will not read the new protocol. The administrator OBS needs to update the installed system components and restart the consumer.
- SDR NV12/709 local output; HDR converts to SDR at this boundary. The camera only contains video, and the audio is captured separately; the frames generated by the XeSS display end are not included in the camera output in the picture.
- [implementation contract](VIRTUAL_CAMERA_PLAN_2026-11-17.md) · [Claude Rhythm Restoration and Historical Measurement](VIRTUAL_CAMERA_CADENCE_2026-11-17.md). Historical RTX5070 short tests are not equivalent to acceptance of other GPUs, real live broadcasts or optical delays.

## Releases and Reserves

For existing public 2.1.9 issuance records, see [Issuance Execution](RELEASE_2.1.9_EXECUTION_2026-11-15.md);The release of two virtual camera add-on packages/corresponding source codes on November 17th is recorded in [WORKLOG](WORKLOG.md). The GitHub main and v2.2.0 tags contain community integrations, installers, and update notes for this version from November 19th to 20th.

Lecram's two lines continue to be suspended; AverMedia has not completed diagnosis, and Veyra's native audio driver prototype is still isolated and retained. For the recovery method of completed branches, see [Branch Archives]](BRANCH_ARCHIVE.md). Dirty work tree, dependencies, user configuration, official ZIP and license corresponding source code protection.

Follow-up tasks start from [development and verification](DEVELOPMENT.md)Enter. The hardware/actual card/other consumer untested boundaries are subject to the specific records of this round, and early "passed" will not be regarded as the result of this round.
