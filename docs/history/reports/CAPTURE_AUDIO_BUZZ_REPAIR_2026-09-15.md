# Capture card sizzles with music: recording location and repair

## Scope and current situation

The user explicitly authorizes the connection of the current USB3 Video / USB3 Digital Audio capture card for recording, and the PS5 keeps the music on. Streaming does not report the same noise. This round gives priority to capture audio, and pauses HDR → SDR follow-up work; no game operation, no publishing. branch `codex/user-issues-repair-20260915`, pre-submit `f7bc4eb`. 

## root cause evidence

1. DirectShow actually negotiates 48000 Hz / 16-bit / two-channel, 10 ms (480 frame) callback. Record the original PCM, continuous SWR output, queue pull and PCM sent to WASAPI respectively; finally, use Windows **specified process** loopback to record the current test Veyra, and no other programs/microphones are recorded.
2. Recording without effects: After conversion, it is consistent sample by sample after aligning with pull 463 frame. In enhanced recording, the pull is consistent sample-by-sample with the PCM fed to WASAPI after activating the 240 frame volume fade. The input is not excessively clipped; this evidence cannot be used to claim that the user hears no noise.
3. The original controller only adjusts based on audio PTS and video target deviation `swr_set_compensation`, negative compensation continuously shortens the audio. When the target is lower than the scheduling buffer required for real-time playback, the original 20 ms safety margin is exhausted, and only about 478~479 frames can be submitted in each 10 ms period. drive `IAudioClock` Can be stopped on micro-exhaustion, the old underrun count is still 0; continuous PCM files don't see the gaps that Windows actually inserted.
4. Independent recording before repair `logs/audio-buzz-loopback-before-20260915.loopback.f32`: 5 to 20 seconds, a total of 96 breaks where the amplitude of the previous frame exceeds 0.002, and then the two channels suddenly become zero at the same time; 129 two-channel zero frames. The fractures are concentrated at the same 480-frame period boundary. Padding=0 is all observed for 1902 writes 1 second after startup.

This shows that a definite software defect of the current actual machine is **synchronization control exhausting the playback buffer causing periodic gaps**, which cannot be solved by limiting the music amplitude, nor can it be eliminated by swresample alone offline testing. The music content of different recordings is not exactly the same, and the peak/RMS difference is not regarded as the amount of sound quality improvement.

## Revise

- `include/veyra/sink/CaptureAudioDsp.h`: `captureSafeCorrectionPpm` Combine clock requests with actual audio headroom constraints; the headroom includes unconverted input, software PCM, and endpoint actual queuing, following the existing boot safety window (native 20 ms). When the reserve is insufficient, negative compensation is limited and replenished smoothly; catch-up is still allowed when there is excess. Safety limits cover downward velocity slopes in a timely manner without rebuilding the FIR, without losing PCM, and without adding block-by-block AGC.
- `src/sink/CaptureAudioSession.cpp`: Access reserve constraints, records `capture-audio-reserve` of real queue values, minimum reserves, throttling status, and ppm. Do not use this scheduling reserve as additional video processing time.
- `tests/integration/AudioWaveformTests.cpp`: Added persistent impossible advance target, low reserve recovery, surplus time catch-up and forward slope tests; original actual FFmpeg waveform continuity test retained.
- `include/veyra/diagnostics/CapturePcmRecording.h`, `AudioPcmSource.h`, `WasapiAudioSink.cpp`: Explicit environment variables `VEYRA_DIAGNOSTIC_CAPTURE_PCM_PREFIX`(absolute path) to enable capture source segmentation diagnosis; the memory limit is 20 seconds, and it will be dropped to disk after closing. No recording by default. The output tap uses its own staging memory after a successful ReleaseBuffer and never accesses the released WASAPI pointer. A separate warning will be given if the record fails to be saved, and it will not be pretended to have been saved.

## Verification performed

- `cmd.exe /c out\build\veyra-build-x64-release.cmd`: The recording version and the repaired version were successfully constructed. log `logs/audio-buzz-record-build-b-20260915.log`, `logs/audio-buzz-fix-build-20260915.log`. The construction of the last diagnostic-only save check is shown in the subsequent records.
- `scripts/run-short-test.ps1 -Exe out/build/audio-continuity-repair-20260915/veyra_audio_waveform_tests.exe -TimeoutSeconds 60`: `logs/audio-buzz-waveform-20260915.stdout.log`, 51 checks / 0 failures. 
- Run with wrapper `veyra_capture_audio_tests.exe`, 60 second upper limit:`logs/audio-buzz-sync-regression-20260915.stdout.log`, exit 0. Really silent WASAPI with sync mode switching, 80/160/400/900 ms targets, origin time offset, video reconstruction, true input stutter recovery and capacity capping; no fake physical VRR acceptance.
- Real machine before and after enhancement: Veyra parameters `capture:0:0:0 --nr --no-sr --fg --smoke-seconds 32`;Single process loopback for 28 seconds, the upper layer only terminates its own test process after the process times out. Actual NR/NVOF/FG log retention.
- Successful sample after repair `logs/audio-buzz-loopback-after-b-20260915.*`: 5~20 seconds above-mentioned break **0**, two-channel zero frame **0**; 1899 times of writing padding=0 after 1 second of startup **0**, the minimum padding is 168 frames, and the median is 486 frames. After the gain fades in, the pull/render PCM is still consistent sample by sample. The actual reserve in the log is about 20 ms, without passing the test by stopping the sound or turning off the boost.

## Failure and boundaries

- First round of post-fix testing `audio-buzz-loopback-after-20260915` The device is occupied by another copy of Veyra by the user, DirectShow Run returns `0x800705AA`, the recording is empty; **passes will not be counted**. After the user closes the program, independent re-run after-b succeeds and the user program is not forced to close.
- Initial tool misuse of old test name/FFmpeg DirectShow alternative name, cmd forward slash path, have been corrected; failure log retained.
- This unit has confirmed and eliminated the periodic gaps, but the user still needs to listen to confirm whether all noise is covered. Windows process loopback is not an acoustic measurement of headphones/speakers, nor does it represent full acceptance of other model capture cards.
- The old underrun count cannot reliably measure extremely short drive-down gaps, and the current run does not fake missing frame counts. Use independent recording and actual padding as evidence, and add reserve logs for positioning.
- The specified process loopback uses the official Windows public API, based on: https://learn.microsoft.com/en-us/samples/microsoft/windows-classic-samples/applicationloopbackaudio-sample/. local tools `out/audio-process-loopback.cpp` For diagnostic use only, does not come in app or carrying case.

## final build and delivery

final build `logs/audio-buzz-final-build-20260915.log` exit 0. implement `powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/gates/delivery.ps1 -Root . -BuildDirectory out/build/audio-continuity-repair-20260915`, 46.48 seconds exit 0:`logs/delivery/3c3099c2022d4272a439d63b3062363b/result.json`. Covers actual NR/NVOF, native 4K, playback/control/image, H.264/HEVC 4K 2X export and audio tracks; the gate's generic capture tag does not replace this round of independent real card recording evidence.

Repeatable recording analysis:`python scripts/diagnostics/capture-pcm-audit.py logs/audio-buzz-loopback-before-20260915`, after-b is the same as the command to replace the prefix. The JSON results are `logs/audio-buzz-before-audit-20260915.json`, `logs/audio-buzz-after-audit-20260915.json`. 

candidate `out/build/audio-continuity-repair-20260915/veyra.exe`, SHA256 `912FECDF30FE385BC33F1A6272EF8DF8E695B43F1D76F650AC2B521422CEBF93`. Start the portal `out/start-user-issues-candidate.cmd`, do not modify other desktop entries. The running components, user configuration, and version numbers remain unchanged; they are not released.

Continuous drift:`scripts/run-short-test.ps1 -Exe out/build/audio-continuity-repair-20260915/veyra_capture_audio_tests.exe -Arguments @('--drift-slow') -TimeoutSeconds 150`, `logs/audio-buzz-drift-slow-20260915.stdout.log` exit 0. 120 second synthetic input clock 0.1% slower, actually muted WASAPI; absolute value of time difference P95=4.279 ms, missing=0, start-only reset=1, queue high buffer level 89.646 ms, steady state underrun=0. This value is the software clock difference, not the acoustic end-to-end delay.

## The only subsequent task

Submit the user's hearing acceptance. There is no further expansion of color or export capabilities in this round.
