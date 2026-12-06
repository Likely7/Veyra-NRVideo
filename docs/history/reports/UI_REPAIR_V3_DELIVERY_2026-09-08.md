# UI fix v3 and real desktop frosted glass - 2026-09-08

Submit this round from local `b6b251d` Fixed issues that users reproduced one by one, and finally adopted Windows Desktop Acrylic. The previous in-app color gradient did not meet user requirements and has been deleted. The control area truly reveals the blurred color of the desktop or other windows below, while the video area is opaque and pure black when no media is opened.

Currently still in Phase 7 / Global `needs_review`. This report is limited scope UI software repair evidence and does not change the old stage records; user real card, long-term stability and public distribution have not yet been passed. latest build `logs/ui-repair-v3/build16.log` exit0, EXE SHA256 `B1892C51E8AFC27D7223E271D48D93107C34CAA96BC4014DFF6F45FDE0D7BF74`. 

## actual changes

- Window: Remove the system white frame when clicking on the custom edge; the player fills the monitor in full screen, hiding the professional panel, and the bottom control bar and mouse are hidden after about 1.6 seconds of no operation, and can be recalled by moving; exit and restore the original window.
- Daily mode: The video occupies the top part, leaving only the bottom playback, progress, source, subtitles, volume and mode entry; fine parameters and export are retained in professional mode.
- Switching: 240 milliseconds to expand/collapse, can be reversed midway; retains the same video host, source and settings version, delaying swapchain reconstruction of intermediate sizes.
- Professional panel: Fixed status area and scrolling parameters are cropped using independent parent windows; controls are buffered and drawn in a unified manner, status text is only updated when it changes, and instruments are refreshed at low frequency.
- NR / SR: The professional switch immediately initiates an independent transaction and is not blocked by invalid value drafts; turning on a single item can restore the total enhancement at the same time and roll back if it fails; retain the overlapping parameter draft when the total enhancement transaction is in progress.
- SR size: share the proportional and even-sized 3840×2160 boundary planning, 4:3 results in 2880×2160; the same rules for image saving and video export. Fixed the problem that "turn off enhancement immediately after saving the SR image" will lose the timing of the save request.
- Materials: Desktop background synthesized via DWM system material, foreground using explicit premultiplied BGRA DIB. Text, icons, sliders, buttons and native EDIT no longer have opaque black backgrounds. Native input, selection, scrolling, and IME messages continue to be delegated to system edit controls.
- An empty screen does not contain a title, prompt, or colored background. Video pixels do not participate in desktop blur; desktop textures are turned off for full screen. The diagnostic parent panel also uses the same background. The standalone capture settings dialog box is still the normal dark color.

Desktop Acrylic use `DWMWA_SYSTEMBACKDROP_TYPE=DWMSBT_TRANSIENTWINDOW`, rather than just sampling the wallpaper's Mica; transparent client areas use the correct alpha. Minimum support for Windows 11 build22621, system transparency/high contrast policy may make it fallback. The software does not change system settings, nor does it read desktop pixels. [Microsoft Material Description](https://learn.microsoft.com/en-us/windows/win32/api/dwmapi/ne-dwmapi-dwm_systembackdrop_type), [Customized window alpha drawing instructions](https://learn.microsoft.com/en-us/windows/win32/dwm/customframe). 

## Modify files

| document | use |
| --- | --- |
| `apps/veyra/ui/AppShell.cpp` | Window borders, full screen, layout, transaction connection and material access |
| `apps/veyra/ui/GlassMaterial.h` | DWM Desktop Acrylic, alpha DIB and card materials |
| `apps/veyra/ui/Theme.h` | Transparent controls, text fallback, edit box input and drawing |
| `apps/veyra/ui/WorkspaceChrome.h` | Instrument and workbench text drawing |
| `apps/veyra/ui/WorkspaceTransition.h` | Reversible expansion animation |
| `apps/veyra/SettingsWindow.cpp/.h` | Scroll cropping, switch and value drafting, application feedback |
| `apps/veyra/TelemetryWindow.cpp` | Diagnosing parent background consistency |
| `include/veyra/pipeline/ResolutionPlan.h` | Proportional SR output dimensions |
| `src/engine/EngineController.cpp` | Atomic fetching order for image saving and setting requests |
| `src/engine/VideoExportJob.cpp` | Export plans using shared dimensions |
| `src/engine/VideoPresenter.cpp` | Buffer size and viewport mapping during animation |
| `apps/veyra/ui/UiRepairChecks.h`, `tests/unit/UiContractTests.cpp` | Native events, transactions, layout and size checks |
| `scripts/acceptance/ui-repair-v3.ps1`, `scripts/acceptance/ui-dual-mode.ps1` | Each time the acceptance is entered within 300 seconds |
| `tests/integration/DesktopBackdropFixture.cpp` | Independent red and blue back window visual test with automatic exit in 180 seconds |
| `docs/USER_GUIDE.md`, this report, review report,`docs/WORKLOG.md`, `docs/DELIVERY_STATUS.md`, `loop/STATE.json`, `loop/EVIDENCE.md`, `loop/JOURNAL.md` | Operations, real evidence and recovery points |

## Build and test

Actual running command (limited to 300 seconds per call):

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Root . -Preset x64-release
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/acceptance/ui-repair-v3.ps1 -Root .
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/acceptance/ui-dual-mode.ps1 -Root . -Case all
```

Special final results:`logs/ui-repair-v3/3fb66a3472264eb4abc1fc61917839a8/result.json`, 11 items PASS, 81.001 seconds. True triggering of native NR/SR BM_CLICK, NaN draft retention, main enhanced conflict protection, saving 2880×2160 images, window cropping/full screen, and 2880×2160 video export and decoding. Using native RTX5070 with fixed NVIDIA runtime; not just compiling.

The running log includes:`snippet CreateFeature id=18 result=0x1 (NVSDK_NGX_Result_Success)`, NR/FG Evaluate `result=0x1`, SR output 2880×2160,`image-save saved extent=2880x2160 revision=6`. The reject path is explicitly `settings-test` Injecting "test-only reject NR-disable transaction... no driver failure" is not the actual driver error.

Dual mode finally returns:`logs/ui-dual-mode/13e2d933fe66477797a71b32612af303/result.json`, 15 sub-checks for PASS, 141.187 seconds; including settings/status, 40 switches each during playback and pause, enhancement master switch and failure rollback, actual volume gain/mute, background export and decoding of frozen parameters, job cancellation, and no orphan process exit.

| Final build16 scene | Switch P95 40 times | maximum value |
| --- | --- | --- |
| play | 8.191ms | 9.963ms |
| pause | 8.633ms | 9.173ms |
| Export simultaneously | 8.481ms | 8.506ms |

There were 442 actual submissions during the playback switching period, epoch was always 1, the maximum submission interval was 18.1116ms, and there was no feature creation, history reset or re-source. GDI12→12, handles721→721, PrivateBytes1729171456→1729171456. The above refers to the time-consuming of software submission and UI commands, and does not pretend to display the scan rate or full animation frame rate.

Repair v2 full set:`logs/repair-v2/joint-f3c40457ea02481c87dfce0739f51c74/result.json`, 18 items of PASS, the total sub-process timing is 70.478 seconds; the accumulated history is retained at 558.1472326 seconds, and the accumulated time is not regarded as a single upper limit. Native 4K current contract supplementary testing:`logs/ui-dual-mode/4k-719b7f3002fa42b88abbad8ba0262137/result.json`, 23 items PASS, 13.751 seconds. Both still use the same final EXE, the command is as follows:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/acceptance/repair-v2.ps1 -Root . -Case all
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/acceptance/ui-4k-regression.ps1 -Root .
```

The independent read-only review has been fixed through this round of restrictions. For details, please see [Review Record]](REVIEW_UI_REPAIR_V3_2026-09-08.md). 

## real visual evidence

Use this project's independent test window as the real desktop content behind the player. It changes between red and blue every 30 seconds and exits at 180 seconds; Veyra does not read its image.

- `logs/ui-repair-v3/desktop-red-final.jpg` and `desktop-blue-final.jpg`: In the same idle player, the control area changes from red to blue with the real back window, blurring the edge of the chessboard, and the video area remains black.
- `logs/ui-repair-v3/video-red-final.jpg`: The real synthetic video is presented normally, the bilingual subtitles are clear, and the panel material is not stained.
- The above three pictures are from build14; the final build16 retains the same main material path, and then only adds theme failure fallback, editing redraw messages and testing observation timing. 40 switching PASS of build14: P95 7.860ms / max10.280ms, GDI12→12, handles721→721.
- The actual keyboard input of 0.75 in the native value box, Shift+End selection and cursor have been checked. The real Chinese IME candidate combination process has not been verified, and Unicode input will not be used as IME acceptance.

The final build16 actual window also checked the daily bottom layout, F11 entry/exit, control bar and mouse automatic hiding, professional expansion, Ctrl+A and value 0.75 input/copy/paste, parameter scrolling and diagnostic background; log `logs/ui-repair-v3/final-visual.app.log`. screenshot:

- `logs/ui-repair-v3/acrylic-daily-final.jpg`
- `logs/ui-repair-v3/acrylic-professional-final.jpg`
- `logs/ui-repair-v3/acrylic-fullscreen-hidden-final.jpg`
- `logs/ui-repair-v3/acrylic-scroll-final.jpg`
- `logs/ui-repair-v3/acrylic-diagnostics-final.jpg`

The full screen DWM log is actually `apiAccepted=false fullscreen=true video=opaque`, resume after exiting `apiAccepted=true fullscreen=false`. The preview is a synthetic media test that automatically exits in 200 seconds and does not write the user default configuration.

## Failure records and repair basis

1. Build1/2 and build9 had link failures due to the old Veyra occupying the EXE; they were rebuilt successfully after ending the idle preview normally. The early mixing of DeferWindowPos of different parent windows resulted in missing parameters and the batch of parent windows was split.
2. The first v3 image save regression failed: there is a race condition between the save request and the setting switch, the request has been taken out in the same lock, save the current real output first, and then apply the new settings. The subsequent special storage size verification passed.
3. `logs/ui-dual-mode/3844e92179114c289d7a076a22dcf2c8/result.json` FAIL is retained throughout the round; the first six scenes are passed, and the background export is not completed within the original 14-second window due to the cold start time. Only the export/cancel/exit job scenario is changed to 30 seconds, and 30 seconds are used to synthesize audio and video; all assertions and the single 300-second upper limit remain unchanged. The previous supplementary tests of export/cancel/exit all passed.
4. In-app simulated glass was rejected by users; its switching P95 22.117ms also exceeded the 16ms threshold (`f342c983cfe24d83b282daa04719e9a9` FAIL). This implementation has been removed and changed to system desktop composition without relaxing performance thresholds.
5. Build12 GDI+ LONG parameter overload ambiguity compilation failed, build13 succeeded after correcting the explicit Rect parameter. Build 14 removes the timer and redisplays the residual path of the empty prompt.
6. The read-only review found that the raw-GDI text destroyed the alpha after the cache HTHEME was invalidated; build 15 added WM_THEMECHANGED invalidation processing and coverage mask rollback, and supplemented the paste/undo/scroll/IME redraw of the native editor.
7. `logs/ui-repair-v3/bfc72bf143ad42a2aa4e6c185e038432/result.json` Leave FAIL. The rollback rebuild took about 1.4 seconds, and the old test timed from 500ms on click to checking the checkbox for the 250ms timer update only about 34ms after the rollback ended. Build16 changes to a bounded wait of 500ms after the rollback is completed, without changing the assertion. The final log actually captures `appliedNR=true desiredNR=true checkboxNR=false draftPreserved=true`, then `checkboxNR=true draftPreserved=true`, prove that the old failure is to observe the timing, not covering the draft.
8. This round of protected merge gate:`logs/delivery/04388a82e2424d4a8f8832daa4db83db/result.json` 36.Assert FAIL after 690 seconds at old frame 23. The current CFR contract has 12 source frames 2X including the tail frame occupying 24 frames; build8 current contract supplementary test `logs/ui-dual-mode/4k-ececc320b3744d409757c49585976c58/result.json` 23 Check PASS/14.417 seconds (H264/HEVC native 4K, 120fps, 0.2 seconds, AAC, decoded). The protection script and assertions have not been changed, and supplementary testing does not replace Phase gate passing.

## Boundaries and next steps

The capture stream has not been enabled in this round, and the actual card video/audio/disconnect/motion delay is still subject to user acceptance; true multi-screen DPI, long-term stability, physical scan rate, complete SR4K+4X performance and IME candidates have not passed this round of certification. The global status is still `needs_review`, public distribution of proprietary binaries remains `distribution_blocked`. The root directory/running directory NR and addon SHA256 all match the specified identity, the hashes of the 7 protected files have not changed, and the test videos deleted by the user have not been restored.

Next unique task: User starts from `Veyra.cmd` Start, accept this version of real frosted glass to interact with the player, and then do the real card experience acceptance according to the original contract. Only local Git archives are made; this interactive repair does not perform historical one-time shutdown requests.
