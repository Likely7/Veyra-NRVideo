# NR first low-latency preview and hover instructions

Authorized by user 2026-09-12. Start of construction archive:`checkpoint/pre-nr-before-sr-2026-09-12`. The current implementation is complete and passes the following native checks and is not released.

## Behavior

A new "Low Latency Mode·Experimental" is added under the NR processing gear on the professional enhancement page, which is turned off by default. Only when NR and super resolution are actually enabled at the same time does the order change when zooming in:

- Default: Source Color→SR→NR→Residual/Guard→FG→Display.
- Turn on: Source Color→NR→Source Size Residual/Protection→SR→FG→Display.

Optical flow is still estimated from the source picture and adapted separately according to NR and final output size; it is not estimated again from the processed picture. NR native files use this stage source size, and real-time files are still subject to the 1080 internal processing upper limit. The output is still the selected 2K/4K/8K upper limit; it is not interpolation and amplification first and then lying about super resolution. RGBA16F linear residual is sent to DLSS SR; RTX Video SR uses existing explicit encoding/decoding conversion. Sharing SR calls, NR/FG and rendering loops, there is no pixel readback during normal playback.

Switching will drain old tasks and rebuild dependent sizes/descriptors/history, a short pause is normal. Only preview the change order; image and video export maintain the default complete route. The control base image is scaled for the source image in the NR advance path and is not claimed to be independent without NR super resolution control. Without super resolution zoom in or with NR off, the low latency selection does not change the actual route.

Image quality/delayed returns are not guaranteed. Especially when the real-time 1080 NR file has been used originally, the benefit may be small; errors in low-size NR may be amplified by SR. Smearing/edge artifacts are not the same thing as actually showing tearing. There is no claim to achieve native integrated image quality for the game.

Preset format 11 adds a lowLatency field; old versions 1–10 are turned off by default and set to false by default; saved user presets can remember the selection.

## Hover description

Professionally set buttons, drop-downs, value boxes and sliders provide specific instructions through SettingHelp.h, covering NR, SR, optical flow, frame generation, audio, protected areas, model parameters, presets, export, etc. Commonly used enhancement/playback settings and capture and PS5 connection panels on the main interface are also explained. The small dark floating window triggers in about 550ms and disappears in 15 seconds; the slider is included to prompt registration. The tone is relaxed, but the experimental and unproven parameters, SDK limitations and value ranges are clearly stated, and "maximum" is not pretended to be the best.

## Code and evidence

- EnhancementSettings/ResolutionPlan/EnhanceGraphDesc adds optional order; EngineController is responsible for initialization, setting up transactions, and synchronizing plans when the stream size changes.
- EnhanceGraph reuses the runSr logic, NR input and residual are bound according to the source size, and the output is synthesized and changed to the SR result; the default route is retained.
- SettingsWindow, AppShell, CapturePanel, RemotePlayPanel and SettingHelp.h provide switches, prompts and registration.
- PresetStore v11 and migration return; RepairContractTests increases preview/export size boundaries; LivePresentationTests increases `--nr-first` Real GPU verification.

Build:`out/remoteplay/build-extra-delay.cmd`, final record `logs/nr-first-final2-build.log`. 90 contracts passed,`logs/nr-first-contract.log`. The default complete field roundtrip and 42 groups of old backends were migrated.`logs/nr-first-presets-final.log`;earlier test still asserted write to version 10 and failed, updated to expect 11 and retained `logs/nr-first-presets.log`. 

Actual RTX5070 test:`veyra_live_presentation_tests.exe logs/ps5-p1-1080p30-long.mp4 logs/nr-first-integration --nr-first`, 9 items exit0: NR first RTX Video SR+FG, actual NR source size, 4K PNG, change to DLSS SR, seek, turn off low latency and restore 4K native NR, stop.`logs/nr-first-integration/engine.log` Clearly record pipeline-order and actual Evaluate; RTX Video SR stage sample P95 is about 2.03ms and NR is about 5.88ms, which is not used as a conclusion on end-to-end delay. The actual 3840×2160 output PNG has been viewed, not a black image, and only diagnostic saves allow readback.

unified return `scripts/gates/delivery.ps1 -Root $PWD -BuildDirectory out/remoteplay/product-repair -PlayerExe out/remoteplay/product-repair/veyra.exe` 48.25 seconds PASS,`logs/delivery/2cb7655434ef4cf6a5d71dfad282a8e4/result.json`: Default NR/NVOF/GBV/Color/Playback/Picture/Video Audio Track export is passed. After that, only the route update and status copy when streaming dynamic sizes were added, and the final reconstruction and UI check passed; the old gate hash was not used to pretend to be the final EXE hash.

UI inspection `out/remoteplay/test-low-help.ps1` pass,`logs/nr-first-help-ui.log`: Low-latency controls exist and are turned off by default, tooltip windows exist, and switching between original mode/full screen/PS5 panel and fine panel is passed. No screenshots were taken of each prompt one by one; no real PS5, capture card, new route 8K or long-term image quality comparison was done. The next step in this round is the user's actual low-latency switch A/B acceptance, and no SDK/DLL will be released or uploaded.

## Hover registration fix (2026-09-12)
User testing found no explanation. The old test only confirmed that the window existed, but did not verify registration or actual popup; the current environment's full TOOLINFOW size was rejected and the number of tools was 0. Switch to compatible V2 size, nested controls directly parent windows and static text, and log failures. Finally, the actual mouse hover low-latency control, the number of tools is 103, the floating window is visible, and the Chinese screenshot has been checked. Build logs/hover-final-build.log; hover logs/hover-visible-final.log and hover-visible.png; see WORKLOG same-day repair record for details. Not screenshots of all settings one by one.
