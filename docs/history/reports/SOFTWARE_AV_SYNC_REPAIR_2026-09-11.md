# Software processing link audio/video synchronization repair

> 4060 feedback after 0.0.4 confirms that there is still audio stutter due to persistent underspeed; the two rounds of repairs and short tests in this article do not mean that the problem has been solved. Continue fixes for [Continuous Audio and Live Video Scheduling Scheme](../plans/REALTIME_AV_SCHEDULING_REPAIR_PLAN_2026-09-11.md) As of now, only plans have been formulated.

> Subsequent user acceptance found that the sound fluctuated with 30/35ms processing stutter. The short test below the first version only proves that the clock deviation is bounded, but does not prove that the audio is continuous. For the current repair, see "Audio Continuity Revision" at the end of the article. The first version cannot be regarded as user acceptance.

## This scope

Compensates for increased video wait for Veyra internal decoding, SR, NR, FG, GPU wait and render scheduling. The input audio and video delay common to the capture card is not included in the calculation; the physical delay from HDMI to the screen is not calculated, and the export is not modified.

## Checked issues

- The file starts WASAPI before the first valid video Present; seek, pause recovery, and settings reconstruction may also play sound first.
- File Overload pauses/resumes audio by leading 80ms/back 20ms only after the video thread has finished its GPU wait. This code doesn't work when the GPU or settings rebuild is blocked.
- capture automatic compensation button `Video Present host − Video PTS − Audio ingress mapping` Compute,can offset common input delays. But the compensation is cut off at 250ms; reconstruction and pause do not actively invalidate the old video mapping.
- The Present return is the moment of submission, there are currently no screen scans or speaker acoustic measurements, and no absolute physical synchronization is claimed.

## implement

1. File audio pre-decoding and WASAPI pre-filling are retained, but the device clock is stopped before the first frame is rendered. seek/set/pause to resume multiplexing video waiting state.
2. The audio thread stops itself based on the upper limit of PTS that can render video; even if the video thread is stuck in NR/FG or reconstruction, the sound cannot continue to travel far. The GPU ready frame allows the common clock to advance to this frame, and then allows the next frame interval after the actual presentation; no file source frames are lost, and no fixed delay is imposed based on the average GPU time consumption.
3. capture Automatic audio waits for the first valid video and new presentation after reset. The automatic compensation upper limit is expanded to 1500ms, the total PCM budget is 2000ms, and there is still a hard upper limit and over-limit status; the manual offset remains ±250ms. True input/output PTS determines compensation without capture card hardware delay.
4. Use real WASAPI to verify first frame/pause/seek/resume, latency changes, common input delay offset; Engine tests cover real NR/SR/FG, setup, pause and seek. Each test has an external timeout of no more than 300 seconds.

## state

The short test of the code and the machine is completed, and the user's actual listening and viewing acceptance is to be executed. root directory `Veyra.cmd` Start this build `out/build/x64-release/veyra.exe`. 

## Change files

- `src/engine/EngineController.cpp`: Common anchor point for first frame /seek/restore/set, GPU ready to rendered audio permission range; cancels 80/20ms post-mortem catch-up for video thread.
- `src/sink/WasapiAudioSink.cpp`, Corresponding header file: The audio thread executes the video wait independently, retaining the PCM and device clock; the recovery endpoint also retains the wait.
- `src/sink/CaptureAudioSession.cpp`, `src/source/CaptureCardSource.cpp` And the corresponding header file: invalidate the old rendering anchor point and expand the bounded automatic compensation range.
- `include/veyra/engine/EngineController.h`: Diagnosis of real video waiting times.
- `tests/integration/{AudioTimelineTests,CaptureAudioTests,LivePresentationTests}.cpp`:Return to real device clocks and actual product images.

## Actual verification (2026-09-11)

The following paths are relative to the project root directory; all logs are in the gitignore scope.

| examine | Actual command/key parameters | Results and evidence |
| --- | --- | --- |
| Release build | `powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Root <project absolute path> -Preset x64-release` | `logs/software-av-sync-20260911/build4.log` exit 0 |
| File Audio PCM / WASAPI | `scripts/run-short-test.ps1 -Exe out/build/x64-release/veyra_audio_timeline_tests.exe -Arguments logs/software-av-sync-20260911/audio-fixtures -TimeoutSeconds 60 -LogPrefix logs/software-av-sync-20260911/audio-timeline3` | 68 PASS, exit 0. The PCM clock does not run when the first frame waits for 350ms; the video covers 100ms and is deliberately blocked for another 350ms. The audio stops at 120ms and does not grow anymore; including first frame, settings, seek, pause recovery and device failure. |
| Real NR/SR/FG file playback | `scripts/run-short-test.ps1 -Exe out/build/x64-release/veyra_live_presentation_tests.exe -Arguments @(<test_av_1080p.mp4 absolute path>,<logs/software-av-sync-20260911/file-overload absolute path>,'--file-overload') -TimeoutSeconds 180 -LogPrefix logs/software-av-sync-20260911/file-overload` | 10 PASS, exit 0. RTX 5070, 1080 input, 4K super resolution/native NR/FG4; 100 source frames and FG4→2 rebuild/playing seek/pause seek/resume. The maximum observed audio lead during Present is 26.667ms. Actual Create Feature18 / DLSSG and Evaluate `0x1`, SEH 0; complete `file-overload/engine.log` |
| File endpoint recovery | Same as above test EXE, parameters `--file-endpoint`, log directory and prefix `file-endpoint`, external timeout 60s | 7 PASS, exit 0. Endpoints maintain a common clock when offline, reconnect, pause seek and resume passing |
| capture software delay | `scripts/run-short-test.ps1 -Exe out/build/x64-release/veyra_capture_audio_tests.exe -Arguments --software-delay -TimeoutSeconds 60 -LogPrefix logs/software-av-sync-20260911/capture-audio2` | 16 PASS, exit 0. Composite DirectShow style PTS + real WASAPI. Automatic 80/160/400/900ms; when the common input offset is 900ms, the software only adds 400.485ms for an additional 400ms, and 900.082ms for an additional 900ms. The average software deviation of automatic steady state is about 18–23ms; rebuild wait, manual/off, cut off, restart and 2000ms total queue hard upper limit passed |
| capture endpoint recovery | Same as above EXE, parameters `--endpoint-loss`, prefix `capture-endpoint`, external timeout 30s | exit 0, 2 endpoint opens, average software deviation 16.335ms, no overflow |
| Complete delivery for short test | Pass `run-short-test.ps1` Execute with 300s external timeout `powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/gates/delivery.ps1 -Root <project absolute path>` | 23 PASS, 48.892s; `logs/delivery/ab1cf0c67a174cc3845c0eb1336c1bae/result.json`. Contains actual NR/NVOF, native 4K, playback, graphics, NVENC H264/HEVC with audio tracks/frames/timestamps and cancellation. Export integrity gate unmodified |

`file-overload` Use the final endpoint to roll back to the pre-minor-fix build (build3); thereafter only fix the video wait limit to remain when there is no valid audio clock. The final build 4 has passed 68 audio, file endpoint recovery, capture synthesis and complete delivery without passing previous tests as the same EXE.

Final EXE SHA256:`CD4E5EDA37CEACE83C09D327E123A160A0AE814E84729C5D18BD9D4FA68548EE`. Original NR SHA256 is still `E16BCF15E16E13F527491CDF7845B2FE6521A738D8F7C9C721866A8496E1FC8E`; No runtime files have been changed.

## Failure and Correction

- `audio-timeline` / `audio-timeline2` exit 1: Add new check initial requirements `stalled < 120ms`, the real 100ms video license stopped at exactly 120ms on this WASAPI 22ms endpoint; the second observation after 350ms was still 120ms. and found that the wait mark was issued earlier than the actual Stop, which was changed to be issued after the pause. The acceptance is clearly within 30ms after the upper limit is covered and the clock does not increase thereafter (finally 120 → 120, passed), without pretending to be a zero error.
- First call without parameters `run-short-test.ps1` Empty `ArgumentList` Wrapper rejection; use test identification parameter instead `--software-delay`, no changes to the inspection script or product logic.
- `build2.log` exit 6: Relink the test EXE while the test is still running, and Windows returns LNK1104 file occupation. Execute build3/build4 sequentially after waiting for exit. Both exit 0; non-source code compilation error.

## Boundaries and next steps

- No verification of physical capture card audio/video recording controls, speaker-to-screen measurements, long-term drift, or XeSS internal rendering latency was performed. The current evidence is that the native WASAPI consumption clock and Present submission time are not guaranteed to have a fixed physical offset of zero for all sound cards/monitors.
- When GPU throughput continues to be insufficient, file audio will pause along with the screen; this fix eliminates persistent wandering and does not disguise overload as real-time playback. Real-time capture automatically compensates for up to 1500ms, and is clearly marked as limited if it exceeds the boundary; 2000ms is the upper limit of audio capacity, not a fixed wait for new additions.
- No SDK, DLL, model has been submitted or uploaded; no 0.0.3 Release has been pushed, released or rewritten.
- Next step: User uses this machine `Veyra.cmd`, use file playback and real capture to test the NR/super resolution/FG switch and synchronize it with the switched audio/video, and continue the calibration according to actual feedback.

## Audio continuity revision (2026-09-11, code and targeted regression completed)

- User log `logs/audio-jitter-20260911/user-session-before.log` Is a 4K30 file with XeSS and DLSS. XeSS has 33.3ms per real source frame, while the previous version's allowed range for audio was divided by 2, only 16.7ms; the SDK's internally generated frames will not call back to extend this range. Corrected to source frame interpolation, contrast mode is also not divided by hidden frame interpolation.
- Old file audio stops as soon as it reaches the permitted PTS, leaving no room for thread wake-up, sound card events, or GPU completion jitter. The new strategy maintains an explicit wait for first frame/seek/setup/pause; normal playback uses a 20ms dead zone, and the lead continues to exceed the dead zone for 100ms or reaches 80ms before rebuffering, and then resumes after catching up with the allowed range. This tolerance is an instantaneous software audio/video deviation budget, not compensation for the capture card hardware delay, nor is it a new fixed audio delay.
- Added 30fps + 5ms jitter test for real WASAPI, real PCM, covering real frames and explicit 2×/4× subframes. Check that the number of extra audio stops is 0, the clock continues to run at double speed, and there are no missing sounds filled with zeros; the pass condition is no longer just a small deviation in the Present time. Execute the old version first as a failure control and evidence `jitter-before`. 
- The existing continuous resampling path of capture does not use the frame-by-frame gate of the file; a similar jitter check is added, and if it passes, no irrelevant modifications will be made. The old normal low-latency and long-blocking tests retain synchronous bounded checking with the new tolerance requirements.

### Second round of actual evidence

Add new production files `include/veyra/sink/AudioVideoContinuity.h`,Depend on `WasapiAudioSink.cpp` The audio owner call;`EngineController.cpp` Corrected XeSS and contrast mode coverage intervals. There are no new video frame queues, fixed playback delays, or changes to the capture resampling algorithm.`AudioTimelineTests.cpp`, `CaptureAudioTests.cpp`, `LivePresentationTests.cpp` Added continuity and recovery after overload checks.

The build still uses the aforementioned `scripts/build.ps1`,final `logs/audio-jitter-20260911/build3.log` exit0. The following tests have passed `scripts/run-short-test.ps1` External timeout wrapper, output is saved separately in the listed prefix `.stdout.log/.stderr.log`; Well below 300s each time:

| test | EXE/Arguments/Timeout | result |
| --- | --- | --- |
| Continuity comparison between old and new | `veyra_audio_timeline_tests.exe`, `@('logs/audio-jitter-20260911/fixtures','--jitter')`, 60s | `jitter-before` exit1: 2×/4× each have an extra stopwatch, and the audio only advances 2964.25/2959.25ms within 3 seconds.`jitter-after` exit0, 15 PASS: 1×/2×/4× all 0 extra stopwatch, 0underrun; within about 3 seconds, the media progress is 2992.31/2999.12/2990.12ms respectively, maintaining one speed, and no silence is used to fill the gap. |
| Full audio return | `veyra_audio_timeline_tests.exe`, `@('logs/audio-jitter-20260911/full-audio-fixtures')`, 60s | `audio-full` exit0, 68 PASS; including first frame, seek, pause recovery, endpoint disconnection, long blocking and PCM timeline. During long blocking, the audio allowed by the 100ms video stops at 200ms and remains motionless, which is consistent with the 80ms hard lead threshold plus the range of the sound card event response. |
| Native 1080 NR+XeSS | `veyra_live_presentation_tests.exe`, `@(<30fps.mp4 absolute path>,<xess-continuity2 log directory absolute path>,'--file-continuity')`, 60s | 6 PASS, exit0, 100 real frames advance 3.33333 seconds / takes 3.33751 seconds; additional audio wait 0, end sampling deviation 1.167ms |
| Native 4K NR+XeSS | Same as above, enter`logs/audio-jitter-20260911/4k30fps.mp4`, directory/prefix`xess-native4k`, 60s | 6 PASS, exit0; log confirmation source/base/NR/flow are all 3840×2160. 100 real frames advance 3.33333 seconds/take 3.33008 seconds, extra audio wait 0, last deviation 0.896ms. NR P95 is about 24.24ms, GPU ready P95 is about 29.20ms; actual Feature18 Create `0x1`, SEH0, XeSS Init/PresentStatus `0`And actually generate the SDK generated frame |
| capture 30/35ms alternating | `veyra_capture_audio_tests.exe`, `--jitter`, 30s | `capture-jitter` exit0, 5 seconds to synthesize capture PTS + real WASAPI. After stabilization, the additional reset/underrun/missing are all 0, and the P95 software deviation is 24.997ms. Verification passed, the capture production algorithm has not been changed |
| Native 4K SR/NR/DLSS4 overload and recovery | `veyra_live_presentation_tests.exe`, `@(<test_av_1080p.mp4 absolute path>,<file-overload2 log directory absolute path>,'--file-overload')`, 180s | `file-overload2` exit0, 12 PASS; continuous overload maximum observation lead 96.667ms; FG reconstruction, play/pause seek and recovery passed. After restoring the configuration that can be processed in real time, the deviation is less than 35ms again, and the overload fixed offset is not retained |

30fps test input by native ffmpeg `testsrc2`+`sine`Generate 8 seconds H264/AAC (1920×1080, 3840×2160), evidence`fixture/fixture4k`; Did not read new user private materials or put test media into Git. First actual XeSS test`xess-continuity` exit1 must be retained: after the test exited, the GPU was still 90–93%/about 250W, and Magpie was running; NR completed P95 in 81.9ms. After the user replied "Disabled and can test", the GPU was 5%/37.5W before the test started, and then the above-mentioned native 1080 and 4K were executed, and both passed. This external contention does not change the identified Veyra frame-by-frame stalling and XeSS overlay bugs.

`file-overload`The first exit1: only "4 frames after reconstruction still require deviation <35ms" failed because it was still in a deliberately created continuous overload. Change this item to bounded 120ms based on the pre-defined continuity tolerance, and add an independent <35ms recovery check after turning off high-load configuration; reconstruction cannot be regarded as performance recovery, nor can the new 96.667ms overload deviation be promoted as zero deviation.

Final EXE SHA256:`93F9C4D7D596D833B7E3E347FBC225D77626810F42638E9B57BE88FBED949AC1`. root directory`Veyra.cmd`Start this build. Normal small jitter gives priority to keeping the sound continuous; continuous overload exceeding the throughput capacity still has a bounded wait, and there is no guarantee that no file frames will be lost at the same time, double the speed, audio/video synchronization and continuous sound. No real-card acoustic/screen recording comparison or long-term listening acceptance has been performed, and it has not been pushed or released.

This round of final delivery short test:`run-short-test.ps1` Executed with an external cap of 300s `powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/gates/delivery.ps1 -Root <project absolute path>`, `logs/delivery/c2d5b549af744590b66188aff1dd7cbc/result.json` The 23 PASS, 45.421s, and EXE hashes are consistent with the above. Includes actual NR/NVOF/native 4K/player as well as status quo image and NVENC audio and video export checks.`git diff --check`Passed; the newly added header files and documents are self-owned text, and no SDK, DLL, model or test media has entered the source code changes.
