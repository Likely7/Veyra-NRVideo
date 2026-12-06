# Common operations on bottom bar and delivery of frosted glass selector

Baseline local commit:`97ccd19`. It is still in **Phase 7 / needs_review**; this time the UI scope required by users has been completed, and the overall product access control, real card acceptance and distribution boundaries will not change due to this UI update.

Final procedure:`out/build/x64-release/veyra.exe`, SHA256: 

`7EEA31511FFA649F3E6B0829F5D1D3A5D454010167A70137786D4430F71E9514`

## final act

- The daily bottom bar directly displays open, capture card, recent files, total enhancement, SR, stop/play, volume, subtitles, full screen, professional mode, minimize and close. Put the file name and time on the top line. Delete the gear menu entry; the narrow window closes some text and retains all operations. 720px Actual inspection shows no overlap and the SR text is complete.
- The icon uses Lucide, 24 uses are mapped to 23 SVGs, and the line width and round head vector are drawn uniformly. Fixed upstream version `a537cb6eb323b885f4c60baf3cec1a995982d167`, the original files remain with the full ISC/Feather MIT license. No fonts, downloads or additional icon libraries are required to run the program.
- The subtitles share the dark Desktop Acrylic pop-up layer with all in-app drop-down boxes: rounded corners, thin edges, orange current value and check, arrow keys/first and last keys, Enter, Esc, forward and reverse Tab, scroll, external close and focus recovery. Preserves native LISTBOX accessible names and COMBOBOX notification contracts. Asynchronous refresh or synchronous notification cancellation/destroy will not submit invalidation options.
- The bottom bar SR shares setting processing with the professional panel; after the total enhancement is turned off, the SR display is turned off. Click SR to restore the total enhancement. Illegal value drafts do not block the switch and will not be submitted.
- Preserve the real desktop frosted glass and opaque video. When the media is not opened, the video area is completely black; professional expansion animation, video full screen and original playback/export processing remain the original contract. The outer frames of the Windows file dialog box and the independent capture settings window still use the system/normal dark interface, and their drop-down selections have shared the new pop-up layer.

## Modify files

- `apps/veyra/ui/AppShell.cpp`: Bottom column, professional source column, shared SR routing, subtitle pop-up layer, unique HWND layout batch.
- `apps/veyra/ui/Theme.h`, `PopupSelector.h`, `TransportLayout.h`, `LucideIcons.h`: Control drawing, spring layer behavior, responsive layout and vector paths.
- `assets/icons/lucide/*`, `scripts/generate-lucide-icons.py`, `THIRD_PARTY_NOTICES.md`: Fixed source SVG, license, file identity and rebuildable generator. Generator development depends on fonttools4.64.0; this dependency is not brought into the player.
- `tests/unit/UiContractTests.cpp`, `tests/integration/PopupSelectorTests.cpp`, `apps/veyra/ui/UiRepairChecks.h`, `CMakeLists.txt`, `scripts/acceptance/ui-controls-v4.ps1`: Narrow layout, 14 scenes native elastic layer interaction, actual bottom bar buttons and SR recovery check.
- This report, independent review records, usage guide, WORKLOG, DELIVERY_STATUS and loop records: actual results and continuation status.

## Actual commands and results

Each test call is less than 300 seconds; the cumulative test time is not the upper limit for a single round.

| Order | Results and evidence |
| --- | --- |
| `powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Root . -Preset x64-release` | The final build was successful,`logs/ui-controls-v4/build-final.log`.  |
| `powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/acceptance/ui-controls-v4.ps1 -Root .` | Final EXE, 1.312 seconds PASS: fixed icon/license identity, various width layouts, 14 native elastic layer interaction scenes.`logs/ui-controls-v4/b03d18f21e404b7a9106c133ea05395f/result.json`.  |
| `powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/acceptance/ui-dual-mode.ps1 -Root . -Case switch` | The final EXE, 15.008 seconds PASS, 40 mode switches.`logs/ui-dual-mode/e0a09d4eef9541edb9607853133bae26/result.json`.  |
| `veyra.exe --smoke-seconds 25 --nr --no-sr --no-fg --smoke-repair-ui logs/ui-repair-v3/cabd46022aa244d2a521bea6807773fd/aspect-4x3.png` | Final EXE, 25.858 seconds, exit0: actual native NR/SR click, NaN draft, total enhancement, all controls in the bottom bar visible and non-overlapping, scrolling and full screen. The absolute path of the media in the actual command is quoted, see`logs/ui-controls-v4/native-sr-final.json`and`.app.log`.  |
| `powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/acceptance/ui-repair-v3.ps1 -Root .` | EXE before final 12DIP typesetting fine-tuning `AAEF44C6…795E5F1`, 80.91 seconds, 11 command PASS, including picture/video SR, failed rollback and 2880×2160 export decoding.`logs/ui-repair-v3/cabd46022aa244d2a521bea6807773fd/result.json`.  |
| `powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/acceptance/ui-dual-mode.ps1 -Root . -Case all` | The same EXE before fine-tuning the layout, 141.503 seconds, 15 command PASS, including switch/pause, main switch and rollback, volume, freeze settings export, cancel and exit.`logs/ui-dual-mode/abe2b4a697e344a3aa6a8825081a196c/result.json`.  |

Instead of just compiling: the native NVIDIA experimental runtime is actually executed. final`native-sr-final.app.log`Record `CreateFeature id=18 result=0x1 (NVSDK_NGX_Result_Success) handle=non-null seh=0`; SR `Evaluate #1 result=0x1`;Finish `failed=false nrEvaluated=5`. The bottom bar SR resumes synchronization with the professional switch, and the NaN draft retains the assertion as true. The video and export evidence are respectively in the above-mentioned 80.91 seconds special and 141.503 seconds full set of logs; the static pictures do not pretend to be video/NVOF or capture card actual measurement.

## Actual window check

Use Computer Use to operate real programs and do not use web page models to replace native windows. Check the bottom bar entrance, 720px narrowing, professional panel, subtitles and NR gear elastic layer, direction key highlighting, Enter to confirm and Esc to cancel.

- `logs/ui-controls-v4/daily-final.jpg`: Final EXE, wide window bottom bar.
- `logs/ui-controls-v4/daily-720-final.jpg`: Final EXE, 720px window, SR fully readable.
- `logs/ui-controls-v4/subtitle-popup.jpg`, `professional-selector.jpg`: Screenshots of the elastic layer built in the same way earlier in this round; subsequent changes were to cancel/focus behavior and SR width. These two cannot be marked as final EXE screenshots.
- `logs/ui-controls-v4/visual-delivery.app.log`: In the final actual window, the subtitle pop-up layer is opened and canceled, and the 180-second preview will exit normally; the preview does not save user preferences.

## Failure, Review, and Residual Boundaries

Keep early failure logs: A mismatch in the IDC_ARROW type of a non-Unicode test target has been changed to a clear wide character resource; the link failure caused by the preview occupying the EXE was solved by normal shutdown/rebuilding after the limited-time preview; the first actual layout lacked a new button because HIDE/SHOW was repeated in the same batch; the elastic layer Tab test initially failed because the test window was hidden by STARTUPINFO, and the original assertion passed after the test fixture was explicitly displayed; the SR omission of 720px has been fixed by adding 12DIP width. Unchanged assertions are self-released.

[Independent read-only review](REVIEW_UI_CONTROLS_V4_2026-09-08.md)After checking the source code, license and real 14 scene results, P0/P1/P2 was not found to be closed within the limited range. The final 12DIP layout adjustment will be tested by the main Agent and reviewed by the actual window.

The seven protection files are all the same as the existing baselines, see`logs/ui-controls-v4/protected-after.json`;Two specified binaries match staged NR hashes. There is no protection for access control, SDK, runtime, or user-deleted media. No uploading, publishing or packaging. The capture stream is not enabled in this round; real card, long-term stability, and multi-screen physical DPI/IME candidates and distribution still use the existing unaccepted boundaries, and the old delivery gate failure has not been eliminated by this UI test.

Next unique task: User starts from`Veyra.cmd`Accept the new direct operation bottom bar and unified selector, and complete the actual card experience acceptance according to the original contract.
