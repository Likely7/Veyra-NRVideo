# 1.4.2 UI and capture device frame rate acceptance

## scope

branch `codex/screen-capture-20260919`, working tree baseline `12238df`. Keeping previous screen capture, P010 HDR, XeSS drag fallback and all isolation fixes, build display version 1.4.2. Only make local test packages, do not merge main, do not push, do not publish.

- AppShell.cpp: Recently opened and originally opened at y=316 on PS5, move the most recently opened to 372, restore the PS5 click entry.
- Theme.h / PopupSelector.h / SettingsWindow.cpp: Native heat tracking and self-drawing competition are changed to unified buffer drawing, and repeated selected values are no longer redrawn; scrolling containers are combined to draw and refresh sub-controls, and the same row of the popup list is repeatedly hovered without invalidate.
- CapturePanel.cpp / CapturePreferenceStore.h: Device frame rate digital input, 0 default, decimal, reconnection application and v3 persistence; v1/v2 configuration default frame rate is 0.
- CaptureCardSource.h/.cpp / CaptureFrameRate.h / EngineController.cpp: URI carries frame rate, AvgTimePerFrame negotiation of DirectShow VIDEOINFOHEADER/2, checking actual media type after connection, specific error feedback and reconnection retention parameters.
- UiContractTests.cpp / PopupSelectorTests.cpp / CaptureSourceTests.cpp: Illegal values, old configuration migration, hover redraw and device actual callback frame rate regression.
- package-portable.ps1: Complete window capture upstream MIT license.

## Frame rate boundary

Input range is 1–1000 FPS, 0 inherits the selected format. Range is not a commitment of equipment capabilities. Accept about 0.11% difference to be compatible with nominal gears such as 30/29.97. The driver clearly reports an error when rejecting or returning other media frame rates, and does not increase the software dropped frames rate limit.

The device media type is still the value reported by the driver, and each driver cannot be guaranteed to execute honestly; the log also has the actual callback rate for verification. Native virtual device capture verification is not proof of physical capture card support. When exactly 60 → 30 and the game repeats each frame twice, uniform sampling can usually obtain continuous independent frames; when 50 → 30, variable frame rate or game rhythm is unstable, 112233 cannot be guaranteed to become 123. There is no new screen deduplication or forged timestamps.

## Actual verification

product:`E:/项目/Veyra/{build/screen-capture-20260919,logs/ui-1.4.2-20260919,tests/ui-1.4.2-20260919,tmp/ui-1.4.2-20260919}`. 

Build:`scripts/build-isolated.ps1 -Root. -BuildDirectory E:/项目/Veyra/build/screen-capture-20260919 -DependencyCache E:/项目/Veyra/build/frame-pacing-20260918/CMakeCache.txt -TempDirectory E:/项目/Veyra/tmp/ui-1.4.2-20260919-DisplayVersion 1.4.2`, target veyra, veyra_ui_contract_tests, veyra_capture_tests, veyra_popup_selector_tests. build1/2/3 all exit0.

The tests are all executed through scripts/run-short-test.ps1, with a single time limit of 60 seconds and a screen engine of 120 seconds:

| test | actual results |
| --- | --- |
| UI contracts (prefs2) | exit0, including old v1/v2 configuration, frame rate saving and illegal value checking |
| PopupSelector --test | exit0, case0–14; repeated hovering does not redraw, click to submit correctly |
| Capture --list | WebcastMate/OBS virtual camera only; VC-007PRO not connected |
| Capture --rate-test capture:1:0:-1?fps=30 30 | exit0; Actual receipt before/after reconnection is 29.981/29.989 FPS, PTS is monotonic |
| Capture --rate-test capture:1:0:-1?fps=40 40 | exit0; 39.796/40.156 FPS, PTS monotonic |
| Capture --rate-test capture:1:0:-1 0 | exit0; default 59.956/60.202 FPS, PTS monotonic |
| ScreenCapture --engine | exit0, failures=0; including WGC/DXGI real RGB, automatic 100Hz, life cycle, NR+DLSS4X and stop release |

The last actual NR CreateFeature18=0x1, seh=0, 584 source frames entering processing, 1752 FG execution, 1455 generated frames rendering, 294 generated frames expired; does not declare zero dropped frames or screen end full 4X.

Computer Use visual inspection: PS5 is separated from the most recently opened, the PS5 panel can be opened; no residual ghosting is found when setting continuous scrolling and SR pull-down on/off, and the frame rate input and all capture settings are displayed completely. Static screenshots cannot prove that all machines are flicker-free, and users still need to observe them after delivery.

Test error: The first time rate30 used the old capture URI, the actual 29.78FPS passed but the reconnection failed because production reconnection only supports stable device identity. Fixed test assembly using product makeCapturePath to pass after retesting. The first time the GUI is started, the non-existent --log parameter is passed in, which is regarded as the media path; then the correct --smoke-empty --smoke-seconds 240 --smoke-view pro is used to restart and pass.

## Deliverables and outstanding items

Target package:`E:/项目/Veyra/test-packages/1.4.2/Veyra-1.4.2-test-win64-portable.zip` corresponding to `Veyra-1.4.2-test-source.zip`. The runtime library inherits the approved identity and retains the corresponding source code, license and double QR code of patched FFmpeg and RemotePlay.

Portable package generated, 467110278 bytes, SHA256 `23E4427065B36AE94D9FA118A0441DA12F5017D3EAB8047E8DB87A183826BD7E`. The 114 files in the compressed package passed the verification by reading back the manifest; the width of the two images in the area is supported = 220.`scripts/acceptance/portable-smoke.ps1` All seven groups passed, including default effects all off, basic playback, original/community SR+NR+FG, video SR and Ampere NR; it only proves that these runtime libraries are executed on the local 5070 and does not represent 30/40 hardware acceptance. Actual output screenshot checked. See you in the log `portable-smoke.log`, the results are shown in tests with the same task.`portable-smoke/result.json`. 

The feedbacker 5060, RTX30/40 real machine, VC-007PRO hardware frame rate negotiation and physical HDR display have not been implemented. No NVIDIA/Intel running components were replaced in this round. The next step is for the user to verify whether 30/40 FPS is acceptable and the game rhythm with a real card.
