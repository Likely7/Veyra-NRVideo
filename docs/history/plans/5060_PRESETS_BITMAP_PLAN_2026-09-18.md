# 5060. Named color grading presets and graphic subtitle repairs

## Baseline and Range

- The user authorizes local repair, build acceptance, and shutdown after reporting; no publishing or pushing.
- baseline `050811b`, archive `checkpoint/pre-5060-presets-subtitles-20260918`. 
- Isolate branch `codex/5060-presets-subtitles-20260918`, the workspace inherits `E:/项目/Veyra/worktrees/frame-pacing-20260918`. 
- Build inheritance `E:/项目/Veyra/build/frame-pacing-20260918`;Place new evidence, logs, and temporary files separately `E:/项目/Veyra/{tests,logs,tmp}/5060-presets-subtitles-20260918`. 

## Implementation and acceptance

1. Compare the 5060 complete log with the UI capability/status flow to fix evident startup or status issues; do not use GPU usage to infer the cause of the frame limit. The native 5070 test does not pretend to be 5060 acceptance.
2. The color saving entrance provides naming, rename processing, failure feedback, and verification of disk persistence and reloading.
3. Reuse the FFmpeg graphic subtitle decoder and the existing FG post-subtitle layer, support position, transparency, time, screen clearing and switching, and the cache is bounded; verify the true decoding and display, and do not convert text into posing as graphic subtitles.
4. Build relevant targets and run targeted single tests, integration tests and actual GPU/interface verification. Log failures, unverified scopes, and available builds.

## Implementation results (2026-09-19 local time)

### 5060: Correct misclassification, retain undetermined reasons

User log `C:/Users/123/Desktop/5060 frame generation is limited, the graphics card takes up 5%.log` Both processing figures in the `sr=0 nr=0 fg=0 nvof=0`, the build count is zero, and there are no records of NGX initialization failures or user-enabled effects. Therefore, we cannot claim that this log proves that DLSS calls failed on the 5060, nor can we equate low usage with insufficient graphics card computing power.

2560x1440 YUY2 session nominal 60fps, actual about 40fps, frame by frame `PtsDiscontinuity`(reason10) Reset; 1920x1080 session actual ~60fps. The 25ms interval does not exceed the existing 41.67ms breakpoint threshold, and the old log is insufficient to distinguish the device discontinuity mark from the original timestamp anomaly. There is no attempt to ignore driver flags, falsify consecutive timestamps, or cancel real history resets.

- The status panel calculates the output target based on the actual capture rate, and distinguishes "insufficient input frame rate", "input timeline abnormality", "frame generation scheduling downshift" and "output not up to standard"; frame generation downshift is not reported when closing FG. The 4X with 40fps input and output 160fps no longer misjudges that the FG is limited because it does not reach the nominal 240fps.
- Added frequency limit `capture-discontinuity` Log, including driverFlag, clockBreak, original PTS, callback interval and sample time, for the user to reset the position.
- The baseline has only turned on frame generation and automatically turned on the repair of total enhancement/optical flow. This real UI return confirms that DLSS/XeSS can generate frames by selecting alone, and NR is not executed; repeated baseline repairs will not be counted as this new addition.
- **5060 The root cause of real cardia has not yet been fully determined, and it has not been claimed to have been cured. ** The only remote task in the next step: After the user explicitly selects DLSS4X in this build, it will reproduce and send back new logs; check the setting transaction and the reason for the new timeline, and then decide on device compatibility. The local 5070 result does not replace the 5060/616.92 acceptance.

### Name a color grading preset

The root cause is that the five buttons of Save/App/Delete/Export/Import overlap in the same position; actual testing also found that when the window is resized, the layout reads the old panel width, and the narrow window buttons will fall outside the visual area.

The column wrapping and current width layout of the two sets of toolbars have been fixed, and the name box has a "default name" placeholder. Saving requires a non-empty name, confirmation of overwriting with the same name, a pop-up with clear reasons for failure, and successful update of selected items and status. Entrance: Professional mode → Color correction → Fill in the name → Save as preset. Saved to the local data directory of the current application `color-looks.v1`;Natively built as `E:/项目/Veyra/build/frame-pacing-20260918/runtime_local/color-looks.v1`. 

### graphic subtitles

Reuse the existing FFmpeg PGS/DVD/DVB decoder and support MKV embedded bitmap subtitles; retain the author canvas, multiple rectangles, color palette, transparency, start and end time, and screen clear events. The subtitle layer is displayed behind the existing FG, zooming and panning with the video area; the subtitle menu follows the main/sub track selection.

The cache uses indexed color run data and shared immutable images, and continues to use asynchronous progressive loading; no new GPU pixel readback is added for normal video processing. FFmpeg is not recompiled/replaced, PS5 H.264 slice patch and dav1d dependencies remain.

Boundary: The upper limit of the cache is still 64MiB/120,000 cues for the full file. When the upper limit is reached, subsequent non-loading will be reported in the track notes; feature films in multiple graphics languages require subsequent on-demand cache modifications, and there is no guarantee that any number of tracks can be accommodated in the entire film. Bitmaps cannot be retyped through font/font size settings, and OCR cannot be added or burned subtitles can be exported. The user's real PGS long film has not been used for acceptance, and the three decoders have been verified using valid packaging samples.

## Actual acceptance

| examine | result |
| --- | --- |
| Release build, UI contract, ColorLookStore, LiveTiming, RepairContract | Passed; named saving, atomic writing, damaged file protection, and state misclassification regression all passed |
| Color UI smoke test | Save, apply, restore actual parameters, delete passed |
| Cross-process interface operations | 1180/900 pixel wide button hit, Chinese name saved, real exit and retrieval after restart |
| PGS/DVD/DVB decoding integration | Passed all three; time, clear screen, random/backward search, location, transparency and other checks |
| Graphics subtitle actual window | Pixel difference verification window/zoom/full screen two author positions, switches, timed screen clearing pass; screenshots are retained |
| Money Heist Text Return | All 32 tracks are available, 15720cue; asynchronous progressive results are available, the complete scan is about 10.1 seconds, not equal to the first frame waiting time |
| RTX5070 DLSS2X/4X/6X | 15 seconds each, the actual original frame increment is 358/358/360, the generated increment is 358/1074/1800, zero preview frame skipping; the media speed is about 0.996, clean exit |
| Cold start only opens the FG interface | Both DLSS and XeSS actual optical flow/generation is successful, NR is not executed |
| VC-007PRO 4K30 NV12 + NR Live 1080 + DLSS4X | Measured 15 seconds after 10 seconds of warm-up, 449 input, 1347 generated, zero capture dropped frames, normal exit |

GPU evidence: RTX5070/616.56, DLSS `Create result=0x1 (NVSDK_NGX_Result_Success), handle=non-null, seh=0`;Evaluate real count and frame-by-frame log see each `engine.log`. The monitor is 100Hz. The above is the number of application generation/submissions, not the number of physical screen refreshes.

Failure record: The first version of PGS package is missing `-copyts`, Convert to DVD/DVB `-fix_sub_duration`, causing the test sample time to change, and passed after correction. For cross-process editing testing `SetWindowTextW` No text written, use system marshaling instead `WM_SETTEXT` Passed later. first round capture `Run hr=0x800705AA`, zero input (FAIL, evidence retained); after normally closing the old version of Veyra window that was originally running, the retest with the same parameters passed, which is consistent with resource occupation conflicts, and the failure of this round was not passed off as a pass.

All relevant old delivery scripts have not been run (its fixed media/product path is still the old structure); this time running the above targeted build, CPU, GPU, interface and capture returns. No long-term stability, real 5060, 30/40 series or remote stutter reproduction acceptance has been done.

## Orders and Evidence

The working directory is the isolated source code, and all sub-processes TEMP/TMP are set to the tmp directory of this task. The actual executed command form is as follows, and both transcoding and test logs are retained:

```powershell
./scripts/build-isolated.ps1 -Root. -BuildDirectory 'E:/项目/Veyra/build/frame-pacing-20260918' -DependencyCache 'E:/项目/Veyra/build/frame-pacing-20260918/CMakeCache.txt' -TempDirectory 'E:/项目/Veyra/tmp/5060-presets-subtitles-20260918' -DisplayVersion 1.4.2beta -Targets veyra,veyra_color_look_tests,veyra_subtitle_loading_tests,veyra_bitmap_subtitle_tests,veyra_live_timing_tests,veyra_repair_contract_tests,veyra_ui_contract_tests
# Subsequent layout repairs will be done by building veyra, veyra_bitmap_subtitle_tests, veyra_presentation_pacing_tests
python scripts/tests/make-bitmap-subtitle-fixture.py E:/项目/Veyra/tests/5060-presets-subtitles-20260918/bitmap.sup
ffmpeg -hide_banner -y -copyts -f lavfi -i 'testsrc2=size=1280x720:rate=30:duration=9' -i bitmap.sup -map 0:v -map 1:s -c:v libx264 -preset ultrafast -crf 28 -c:s copy bitmap.mkv
ffmpeg -hide_banner -y -copyts -fix_sub_duration -i bitmap.mkv -map 0 -c:v copy -c:s dvdsub bitmap-dvd.mkv
# dvbsub is the same as above. The actual input/output is the absolute path under tests of this task.
veyra_bitmap_subtitle_tests.exe <bitmap/bitmap-dvd/bitmap-dvb.mkv>
veyra_subtitle_loading_tests.exe 'C:/Users/123/Desktop/Money.Heist.2019.S03E02.V2.1080p.NF.WEB-DL.H264.DDP5.1-LeagueNF.mkv'
veyra_ui_contract_tests.exe <Independent test directory for this task>
veyra_color_look_tests.exe <Independent test directory for this task>
veyra_live_timing_tests.exe
veyra_repair_contract_tests.exe
veyra.exe <visible-scene.mkv> --smoke-color --smoke-seconds 30
python scripts/acceptance/ui-bitmap-presets.py E:/项目/Veyra/build/frame-pacing-20260918 E:/项目/Veyra/tests/5060-presets-subtitles-20260918/ui E:/项目/Veyra/tests/5060-presets-subtitles-20260918/bitmap.mkv
veyra_presentation_pacing_tests.exe E:/项目/Veyra/tests/1.4.2beta/visible-scene.mkv <dlss2/4/6 evidence directory> -1 0 <2/4/6> 15 normal
veyra.exe E:/项目/Veyra/tests/1.4.2beta/visible-scene.mkv --smoke-fg-only --smoke-seconds 30
veyra_presentation_pacing_tests.exe capture <capture4-retry evidence directory> -1 0 4 15 capture-nr
```

- Runnable build:`E:/项目/Veyra/build/frame-pacing-20260918/veyra.exe`, the native runtime reference is retained; not a new portable release package.
- EXE SHA256: `05EB267EEE624538E02A8C452F4EA1D5B804DD884FCD1CD09B838F8E77BFED4E`. 
- Build/CPU/UI results:`E:/项目/Veyra/logs/5060-presets-subtitles-20260918`. 
- GPU log/CSV, bitmap samples, interface screenshots and `ui/result.json`: `E:/项目/Veyra/tests/5060-presets-subtitles-20260918`. 
- Only clean the invalid transcoding intermediate files for this task; keep available builds, valid samples, failure and success evidence. No user source log/movie files have been modified, no new packages, main merges, pushes or releases.

## Shut down and review the next day

2026-09-19 Check the Windows System log during the recovery task the next day: User32/1074 recorded this task at 00:08:18 `shutdown.exe` A shutdown is initiated, and the EventLog/6006 recording service stops at 00:08:25; the 6005 recording service starts again at 08:41:56. Shutdown script log exit=0, the authorized shutdown action has been performed, and the shutdown will not be repeated during automatic resumption.

Source code repair submission `4c41ffa`, delivery archive `checkpoint/5060-presets-subtitles-local-20260919`;The next day the workspace is clean and the EXE SHA256 is consistent with the above record. 5060 The original log is still 4419693 bytes and was last modified at 2026-09-18 20:35:12. No new build recurrence evidence has been received, and its root cause to-do cannot be closed or the entire goal can be marked as completed.
