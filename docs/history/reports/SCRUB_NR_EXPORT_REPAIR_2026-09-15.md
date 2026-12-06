# Drag preview, NR parameters and export finishing repair

Date: 2026-09-15. Branch:`codex/user-issues-repair-20260915`; Baseline of this round `0b49279`. Local candidates only, not published.

## Conclusion and acceptance scope

| project | Confirmed issues | Processing this round | Acceptance and Limitations |
| --- | --- | --- | --- |
| Show screen while dragging | WM_HSCROLL explicitly ignores THUMBTRACK and only releases seek requests | SeekPreview retains an in-flight request and the latest pointer target; it continues to request the latest position after the previous frame is displayed, and it is overwritten to the precise target immediately after letting go. | Passed the automatic test of real 4K files, full-screen pause/play dragging and direction keys; refresh speed is limited by keyframe decoding and enabled enhancement time-consuming, and does not promise mouse-by-mouse events or 60fps preview |
| NR intensity 2, dark part is completely black | Extrapolation in linear light `base + 2*(NR-base)` Can become a negative number, and finally max(0) causes the details to return to zero | Use positive, tangent-continuous extension for enhancements beyond the original NR darkening endpoint; intensity 0 original, 0 to 1 normal blend, default 1 original endpoint maintained. HDR legal negative components are not cut off by SDR black | Passed GPU synthesis test and real NR parameter test; did not copy Magpie code or claim that the image quality is equivalent. Strengthening darkening will still make it darker, not changing intensity 2 to intensity 1 |
| Export fails 99% of the time | The old code mixed encoding finish/audio track/trailer results; the output is turned off and the error is not checked; the video package fails to write but still adds written; the verification/renaming error is not explained enough | Correctly count successfully written frames; separately record encapsulation ending, closed refresh, frame-by-frame verification, and MoveFileEx errors; display frame-by-frame verification progress; retain partial | Complete 3600 frames of valid video + name change lock test, damage to the last frame test passed. If the original file/log lacks feedback, the root cause cannot be determined, and the integrity check has not been cancelled. |
| Click Export and there will be no window | The button activation condition does not contain failed, but the click processing function returns silently when it encounters failed. | Export uses independent workers and applied parameters, allowing failed previews of existing frames to be initiated; other non-exportable states are clearly prompted; CommDlgExtendedError is recorded and given a default file name | The actual UI click observes "Save As" and the default file name, and there is no task when canceling. System pop-up errors from unknown machines still require new logs |

## NR parameter review layer by layer

SettingsWindow controls 100/101/102/103 submit model intensity, local light and shade, local structure, and skin texture respectively; 107 to 111 submit total/darken/brighten/color/luminance respectively. The floating point fields of the model were tested by NGX F32, and the style/auto mask/UI correction was tested by I32. No misconnected fields were found. Range: 0 to 1 for the first three items, skin type -1 automatic or 0 to 2, and 0 to 2 for the remaining five items. The order of residual constants is consistent with HLSL.

old `RepairParameterTests.cpp` After the default effect was changed to off, there was no setting `s.nr=true`, applySettings actually turns off NR. Therefore, the original test cannot continue to prove that the parameters have an effect. It is now explicitly enabled and requires 18 groups of 4 frames each and a total of 72 real evaluations.

Real test: Output changes were observed in intensity/tone/structure/style/autoMask and the five residual controls; no changes were observed in skin texture and UI correction on this synthetic material, and the unconfirmed flag continued. The unknown runtime library, actual face/UI material and Magpie same-frame comparison have not yet been verified.

The dark GPU independent fixture uses the original linearity of 0.10 and the NR result of 0.04. The old intensity 2 gets -0.02 and then returns to zero; the new result is 0.016, which remains positive and darker than the default result. 0/0.5/1 are still 0.10/0.07/0.04 respectively; the five controls 0/0.5/1/2 are tested one by one, and the neutral color will not cause color shift due to "color change". HDR default test retains (-0.2, 3, 0.75), zero residual/zero intensity retains the original image. There is no modification to the input gamma, output transfer, or overall contrast.

## Export verification

`FileSafetyTests -- export-lock-final` Holds a read-only file handle after the package is closed, allowing decoding and prohibiting rename. After the real decoding of 3600/3600 frames is successful, MoveFileEx returns to Windows32; "Verification passed, but saving the file name failed" must be reported. This proves a 99% save failure mechanism that cannot be reproduced by pretending to be a feedback provider.

`export-corrupt-output` Destroys the last video packet before verification; must fail and retain partial. Being able to be played by a player or re-encapsulated by MKV does not mean that every frame, timestamp and ending are complete. The current CFR frame number, timestamp and HDR format verification will continue to be retained. Existing target files are not overwritten, and the interface requires a new name.

## Actual Orders and Evidence

- Build:`cmd.exe /c out\build\veyra-build-x64-release.cmd`,log `logs/scrub-nr-export-build[-b/-c/-d/-e]-20260915.log`, both exit0. Use the existing patched FFmpeg, the running component is unchanged.
- `scripts/run-short-test.ps1 -Exe out/build/audio-continuity-repair-20260915/veyra_repair_shader_tests.exe -TimeoutSeconds 45 -LogPrefix logs/scrub-nr-shader-20260915`:exit0, dark/zero residual/HDR signed endpoint passed.
- Run with wrapper `veyra_repair_parameter_tests.exe`, 120 seconds upper limit,`logs/scrub-nr-parameters-20260915.stdout.log`:exit0, Evaluate 72 times; actual NGX creation/execution logs are retained.
- GUI: `veyra.exe <User 4K video> --no-nr --no-sr --no-fg --smoke-transport --smoke-seconds 24`, wrapper55 second upper limit. final `logs/scrub-transport-c-20260915.stdout.log` / `logs/scrub-transport-c-app-20260915.log` exit0. The first failure was that the test read the old snapshot before recovery; the second time the target was affected by the system mouse message, the test only sent synthetic coordinates but did not synchronize the real pointer. Modify the test to wait for the next snapshot and test pointer positioning, keep two failure logs, and do not delete the failure records.
- `veyra_file_safety_tests.exe export-lock-final loop/local/fixed_clips/test_av_1080p.mp4 logs/export-lock-20260915.mp4`, wrapper120 second upper limit: exit0,`logs/export-lock-20260915.stdout.log`. 
- correspond `export-corrupt-output` mode:exit0,`logs/export-corrupt-20260915.stdout.log`, the damage ended up being blocked.
- Use computer-use to actually open the professional export page, scroll to the button, click, and confirm "Save as",`test_av_1080p-Veyra.mp4`and save type. After canceling, the interface is restored and the export is not initiated.`logs/export-dialog-app-20260915.log`Record open/cancel.

## Unfinished items and next steps

The original files/export parameters/independent worker logs that reported 99% of the feedback failed have not yet been obtained; it cannot be claimed that the user's problem has been cured. NR requires users to retest the question materials. The previous fixed peak/color gamut cropping improvement from HDR to SDR is still in the scope of repair, and this round does not treat the shadow residual protection as an HDR mapping repair.

HDR follow-up has been reviewed [ITU-R BT.2390-6](https://www.itu.int/dms_pub/itu-r/opb/rep/R-REP-BT.2390-6-2019-PDF-E.pdf)EETF and YRGB methods and [BT.2446-1](https://www.itu.int/dms_pub/itu-r/opb/rep/R-REP-BT.2446-1-2021-PDF-E.pdf). The next implementation task is to replace the rough HDR to SDR curve and channel-by-channel cropping with an independent standard reference, analyze static peaks, keep the native HDR unchanged, and add color testing; known algorithm gaps cannot be permanently shelved on the grounds of "lack of problematic film sources". Native Dolby Vision, accurate timing within XeSS SDK, and acceptance of hardware that has not yet been received are still not pretending to be completed.
