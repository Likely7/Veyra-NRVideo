# Small aircraft (RTSS/MSI Afterburner OSD) adaptation (2026-10-03)

> 2026-10-04 Correction: According to the actual FileVersion/ProductVersion and SHA256 verification of RTSS.exe, the original 7.3.7 version record in this article is inaccurate; the current user installation and previous test copies are both 7.3.5.28314 (84E6E439...6736). This round also found that the old test only exited the main RTSS and missed the subloader, causing users to receive false prompts; see RTSS_RESTART_LOOP_PLAN_2026-10-04.md for details. This article corrects the version and cleans up the record, and does not claim to have re-completed all the old tests of this article.

User requirements: MSI small aircraft's RTSS monitoring will always crash or display abnormally when superimposed on Veyra; changing the interface to D3D11 / D3D12 does not solve the problem (the interface has a value, the playback window has a value, and the interface does not require a value); at the same time, ensure that OBS capture and OBS compatibility mode capture are normal.

branch `claude/rtss-compat-20261003`(2.0.1 candidate based on Codex `15a0e39`), workspace `E:/项目/Veyra/worktrees/rtss-compat-20261003`, build `build/rtss-compat-20261003`, test evidence `tests/rtss-20261003`. Native RTSS 7.3.5.28314 + MSI Afterburner, OBS 32.1.2 portable copy (`tmp/obs-test/obs`, does not touch user OBS configuration), RTX 5070.

## Recurrence and root causes

The native Afterburner is not equipped with an OSD item. The test uses the shared memory interface of the RTSS SDK to write a line of OSD text (the same way as Afterburner writes OSD.`rtss_osd.py`, released on exit).

| condition | result |
|---|---|
| 2.0.1 candidate (interface D3D12) + RTSS injection, OSD no content | normal |
| Same as above, OSD has content, open the video | The GPU device is removed about 0.4 seconds after the video starts (`0x887A002B` ACCESS_DENIED), the screen freezes |
| Interface D3D11 (`VEYRA_UI_RHI=d3d11`) | Not removed; but the interface's own swap chain also draws OSD (320 FPS of the home page display interface), which is the "two values" the user said; it crashes when the field has XeSS frame generation |
| Interface software drawing (OBS compatibility mode path) | Not removed; OSD only on video; no OSD on homepage |
| Interface DirectComposition / OpenGL / Vulkan | Still removed or OSD ran to the interface (NVIDIA moved GL/Vulkan to DXGI interoperability, which is still the second D3D12 exchange chain) |
| RTSS process configuration `RestrictMultipleSwapChains=1`(Temporary file, deleted after testing) | Not removed, but the OSD is locked on the frame-first interface swap chain, and the video has no OSD |
| `RTSSHooksProfileOverride=EnableOSD,0` | Without removal, OSD will not be drawn in Veyra |

Disassemble the Present hook of RTSSHooks64: first `GetDesc().OutputWindow`, skip it if the window is not visible; remember the "current swap chain" under D3D12, and rebuild its OSD renderer when a swap chain is used to output frames. The two D3D12 swap chains of interface and video alternately output frames → repeatedly rebuild → device removal.`RTSSHooksProfileOverride` environment variables (`name,value[,name,value...]`) only accepts about 25 items such as EnableOSD, AppDetectionLevel, PositionX/Y, ZoomRatio, etc., and cannot be controlled by the exchange chain.

## change

- `gfx::rivaTunerRunning()`: `RTSSSharedMemoryV2` exists and is signed as `RTSS` It is regarded as a small aircraft operating.
- On startup (`main.cpp`, before Qt was created): Settings → **Monitoring software compatibility** is "automatic" (default) and the small aircraft is running → interface changes to software drawing (same path as OBS compatibility mode; video, NR/SR/frame generation is still native D3D12). RTSS only sees the video swap chain, and OSD only draws on the video.`VEYRA_UI_RHI` Does not switch automatically when specified explicitly.
- When the interface is drawn with GPU (D3D12), set the `RTSSHooksProfileOverride=EnableOSD,0`: For small aircraft that are started later, or when the user sets compatibility to "off", RTSS will not draw the OSD in Veyra and will no longer bring down the device. This variable is cleared when the software draws (it will also be cleared when inheritance is restarted).
- A small aircraft is detected during operation and injected later (GPU interface, compatibility is set to automatic): Click "Small aircraft detected (RTSS)", and you can restart with one click to switch to compatible drawing.
- OBS game capture and small aircraft are injected at the same time: only prompt once (preference `obsRivaTunerHintShown`), indicating that "Use Microsoft Detours API hooking" is checked for veyra_qml_ui.exe in RTSS, or OBS uses window capture instead.
- A new line "Monitoring software compatible with automatic/off" is added to the settings page, and the prompt changes with the status; the RTSS suggestion text after a crash/device loss is changed to point to this setting. Four languages translated.
- test hook `VEYRA_TEST_IGNORE_RTSS=1`: When starting, it is treated as a small aircraft and is not running (testing the "post-start" path).

## Verify (native RTSS running, OSD has content)

| project | result |
|---|---|
| automatic:`overlay-stress.qml`(Play → NR+SR → DLSS frame generation → Full screen → XeSS → FSR3 → Window → Professional page → Home page) | The whole process is normal and no device is removed; the OSD is only on the video, and there is no OSD on the homepage/professional page interface. |
| Close: same process, interface D3D12 | The whole process is normal, no device is removed; there is no OSD in Veyra |
| Start after the small plane (`VEYRA_TEST_IGNORE_RTSS=1`): Interface D3D12 is injected during playback | No freezing, a restart prompt pops up, and the video continues |
| inherit `EnableOSD,0` Restart to software drawing | The variable is cleared and the OSD appears on the video normally. |
| OBS window capture (WGC) + small aircraft | 6/6 frames with picture, including OSD on video |
| OBS game capture, not affected by RTSS (`AppDetectionLevel,0`): GPU interface/OBS compatibility mode | 6/6, 6/6 frames are video images |
| OBS game capture + small plane (default hook) | 0/6; **The minimum D3D12 window program is also 0/4**, it is a common conflict between RTSS 7.3.5.28314 and OBS 32.1.2 on D3D12, and the 2.0.1 candidate before the change is also 0/6 |
| Same as above, RTSS process configuration `UseDetours=1`(Temporary file, deleted after testing) | Minimal program 4/4; Veyra 6/6 frames for video, no device removed |
| Single test | i18n, qml-data, ui-contract passed; Qt Quick 29/29 |
| CPU (plays 1080p30) | The GPU interface is about 6–16%, the software interface is about 6–13%; the homepage software interface is about 4–25% (the homepage animation is redrawn by the CPU) |

## limit

- Software drawing interface: MultiEffect effects such as homepage icon halo and background gradient are simplified (same as OBS compatibility mode).
- To open OBS game capture with Small Plane, the user needs to open the Detours hook for Veyra in RTSS (or use window capture); Veyra does not change the configuration files of Small Plane and OBS.
- Other overlays such as GamePP are not verified on this machine; you can manually turn on "OBS Game Capture Compatible" and use the same software drawing interface.
- Not verified on AMD/Intel graphics cards, other RTSS versions.
