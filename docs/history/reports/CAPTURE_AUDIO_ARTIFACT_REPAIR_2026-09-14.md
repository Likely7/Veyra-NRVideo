# capture Audio popping and rustling repair record (2026-09-14)

> 2026-09-15 Re-examination: The user clearly denies the sound quality of the current candidate. The historical conclusions of step overshoot, cubic and block-level peak protection below cannot be used as proof of the root cause of user rustling or the success of the repair. The new review has shown that the compensation reset to zero reconstruction caused sample loss, and found that the peak protection release was wrong and the empty pull was wrongly faded in; however, the latest session protection/clipping/underrun counts of about 15 minutes are all 0, and the original continuous noise still needs to be positioned in the production chain waveform. by `CAPTURE_AUDIO_WAVEFORM_REPAIR_PLAN_2026-09-15.md` This is the current solution; no product modifications or new EXEs have been delivered in this round.

## in conclusion

The problem this time is not just "the volume is too loud". There are three internal risks in the capture audio link at the same time: the capture card media type is selected in enumeration order, and 44.1 kHz may be selected first; the actual WASAPI endpoint is about 22 ms, and the capture startup only prefills about 10 ms; when the real-time underload occurs, the old logic will directly stop and reset the renderer. Some devices may use PCM whose effective number of bits is smaller than the number of container bits, and the old path is not retained. `validBits`. 

The actual enumeration order for a native USB3 capture card is 44.1 kHz, 32 kHz, 22.05 kHz, 11.025 kHz, 8 kHz, with 48 kHz behind. Fixed selecting 48 kHz/16-bit instead of relying on enumeration order. for `WAVEFORMATEXTENSIBLE`, valid PCM bits may be left-justified in the container; Microsoft's structural description is in [official documentation](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/ksmedia/ns-ksmedia-waveformatextensible). 

## Modify content

- `AudioFormat.h` Added capture format sorting: give priority to native 48 kHz, and then sort by adjacent sampling rate, channel layout, standard integer PCM, and complete number of significant digits.
- `CaptureCardSource` Keep and record the channel mask, sampling rate, number of container bits, effective number of bits, and floating point flags, and output the final selected media type after the connection is successful.
- `CaptureAudioSession` reserve `validBits`, clear container low-bit filling for 16/32-bit PCM, and expand to S32 according to left-aligned rules for packed 24-bit; check non-finite values, clipping and abnormal filling after conversion and include them in the diagnostic status.
- capture WASAPI requests ~20 ms endpoint buffering and increases startup/re-anchor prefill to a maximum of 20 ms. This value is a safe window against scheduling jitter, not an end-to-end delay commitment.
- Brief underruns of the live path no longer write fake media silence frames, nor do they immediately `stopAndReset`;The endpoint remains muted and the media timeline is not advanced by composite frames. When input continues to be missing for about 30 ms, commit a limited fade, then clear the PCM, reset resampling/drift correction, and re-anchor.
- The status panel distinguishes the number of underloads, gap duration and actual inserted silence duration; the underload log is frequency limited based on the first/period/continuous fault.
- The integration test uses non-zero low-amplitude PCM, adding 5.1, 24-in-32 effective digits and real capture card audio status checks; the physical test sets the application gain to 0 to avoid changing the user's speaker listening experience.

## Actual verification

Build directory:`out/build/audio-artifact-repair-20260914`. 

Build command:

```powershell
& '.\scripts\build.ps1' -Root (Get-Location).Path -Preset x64-release `
  -BuildDirectory (Join-Path (Get-Location).Path 'out\build\audio-artifact-repair-20260914') `
  -FfmpegRoot 'C:\veyra-deps\ffmpeg-ps5-dav1d-installed'
```

Result: Full incremental build 29/29, subsequent physical test changes incremental 2/2, both exit 0. The first build was due to `CaptureAudioSession.h` Direct introduction `ks.h` and engineering `GUID_NULL` Macro failed due to include order conflict, changed to forward declaration `WavePcmFormat` Restore after; only existing FFmpeg/project compilation warnings, no new compilation errors.

Targeted results:

- `veyra_capture_audio_tests.exe`:exit 0; full synchronization, mode switching, graph reset, persistent underload recovery and stop cleaning pass. Sustained input glitch performs fade/reanchor after ~31 ms, real PCM received upon recovery.
- `veyra_capture_audio_tests.exe --jitter`:exit 0; 500 10 ms input blocks, appended reset/underrun is 0, p95 skew 26.29 ms, peak 0.0687, non-limited/clipping are both 0.
- `veyra_capture_audio_tests.exe --jitter --5.1`:exit 0; 500 10 ms 5.1 input blocks, appended reset/underrun to 0, p95 skew 23.74 ms, peak 0.0644, non-finite/clipping all 0.
- `veyra_multichannel_tests.exe logs/audio-artifact-repair-20260914-prefill20`: exit 0, `MULTICHANNEL checks=31 failures=0`; 24-in-32 conversion peaks around 0.25, with unusual padding and non-finite values of 0.
- `veyra_audio_timeline_tests.exe logs/audio-artifact-repair-20260914-prefill20 --jitter`: exit 0; 1x/2x/4x jitter magnification is 0 underrun, and the file audio is played continuously.
- `veyra_capture_tests.exe capture:0:0:0:0`:exit 0; Native USB3 Video + USB3 Digital Audio mute physical return passed. Finally selected 48 kHz/16-bit/16 valid bits, received 31 audio blocks in 2 seconds, input peak 0.01043, underrun 1 time/576 frames, inserted silence 0, and re-anchored 2 times. This result proves that the real link of this machine is running, but does not prove that the feedback capture card or all drivers are not underloaded.

Intermediate regression failure has also been fixed: the first real-time underrun scheme pushed the synthesized silence frame into the media timeline, causing two old timing stages to fail; changed to real-time `ReleaseBuffer(0)` Test recovery after complete capture of audio exit 0. The first physical audio assertion misjudged that the renderer was not running because the source-only test did not have a video rendering anchor point. In fact, there were 32 audio blocks; the test passed after switching to explicit audio clock mode.

## Boundaries and unfinished business

- The physical regression uses the local USB3 capture card, not the specific model of the feedback user; the new version log and unmuted listening test of the feedback user have not yet been obtained, so it cannot be claimed that the popping/rustling sound of all capture cards has been cured.
- The current short-term real-time underrun will produce a real silence gap, but the gap will no longer be faked as a media frame or a hard stop will be used to create a click; if the upstream continues to not send data, the product can only fade out and re-anchor, and cannot recover the lost audio out of thin air.
- The NVIDIA/NGX/DLSS runtime is not modified this time, nor is Create/Evaluate of the RTX runtime performed; this is an audio link fix, and native GPU results cannot be used in lieu of audio acceptance.
- No official portable packages or runtime files have been released, pushed, or replaced.

## Second troubleshooting: review after there is still sound in the actual measurement

### Confirmed legacy internal trigger points

Realign line by line `logs/veyra-app.log` Finally, confirm that the old version has a click/pop trigger chain that is not related to the original noise of the capture card:

```text
14:11:49.858  UI selector committed=true changed=true
14:11:49.859  video graph shutdown/rebuild
14:11:49.859  audio-fade submitted frames=240 realPcm=0
14:11:49.859  capture-audio-reset mode=0
```

In other words, when the user modifies the video settings, the old `EngineController` Will call the capture source `videoReset()`;Old implementation fades out, stops, clears PCM and re-anchors the still healthy audio renderer together. Long-term logs for the same period `underruns=0`, so this path cannot explain the constant rustling sound, but it is enough to explain the popping sound at the moment of setting switching. The previous misjudgment of this old log as "automatic clock bias re-anchoring" was inaccurate and has been corrected in this section.

### Second realization

- Called when the video graphics settings are rebuilt `videoReset(false)`, retaining the audio clock, PCM queue and renderer without interruption; pause/true audio interruption still works with a full reset.
- Recorded when the user actively modifies the audio sync mode or offset `capture-audio-sync ... reanchor=explicit-audio-setting`, performs bounded fade/reanchor so that audio settings are not invalidated by an isolated video reset.
- When the real-time endpoint recovers from a short idle, the first real PCM fades in by about 5 ms to avoid hard cutting back from any non-zero samples.
- Retained 5.1/24-in-32/non-finite and clipping diagnostics; did not treat test tolerance changes as sound quality fixes.

### Secondary verification results

The current build is still `out/build/audio-artifact-repair-20260914`. Final incremental build 29/29, test fixture change incremental 2/2, both exit 0. Latest regression results:

- `veyra_capture_audio_tests.exe`:exit 0; video image reset Maintaining audio clock, explicit audio sync settings, true PCM recovery after persistent input failure all pass.
- `veyra_capture_audio_tests.exe --jitter`:exit 0; 500 10 ms blocks, appended reset/underrun are all 0, p95 skew 20.4108 ms, non-finite/clipping is 0.
- `veyra_capture_audio_tests.exe --jitter --5.1`:exit 0; additional reset/underrun are both 0, p95 skew 20.8171 ms, non-limited value/clipping is 0.
- `veyra_multichannel_tests.exe logs/audio-artifact-repair-20260914-second-pass`:exit 0, 31 checks, 0 failed.
- `veyra_audio_timeline_tests.exe logs/audio-artifact-repair-20260914-second-pass --jitter`:exit 0; no underrun occurs for 1x/2x/4x file audio, and the video jitter does not stop continuous audio.
- Native USB3 capture card `veyra_capture_tests.exe capture:0:0:0:0`: exit 0; finally select 48 kHz/16-bit/16 valid bits, receive 31 audio blocks in 2 seconds, gain is 0, input peak 0.05127, record 2 times/1632 frame underrun, 0 frame software inserted silence, and 2 re-anchoring. It proves that the native DirectShow → Audio Session → WASAPI path can run, but it does not prove that the hearing sense of the feedback device is normal; this short test still has the risk of scheduling boundary.
- About 10 seconds of DirectShow raw recording from the same native capture card, bypassing Veyra: left and right channel peaks at about -41.27/-44.29 dBFS, RMS at about -55.95/-60.99 dBFS, no full-scale clipping, but measurable low-level source noise. This result only shows that the local input source has a noise floor and cannot be extrapolated to the feedback capture card, nor can it replace the loopback control at the Veyra output.

### Current conclusion and remaining closed loop

The internal bug that "switching video settings causes the audio to be hard restarted" has been located and isolated; however, users still hear rustling sounds in actual tests, and the current evidence is not enough to claim that the rustling sound has been fixed. Because we have not yet obtained the specific time point of the feedback in the new version of the program,`capture-audio-format`/`live-audio-sync`/`capture-audio-underrun` For logs and output recordings, you still need to distinguish: capture card noise floor, driver/USB scheduling underrun, Veyra output waveform processing, or speaker/line gain issues. RTX/NVIDIA runtime Create/Evaluate has not been executed; the official package has not been released, pushed, or replaced.

## Three troubleshooting: OBS comparison and sharp transient recurrence

The user added "No rustling on OBS with the same capture card, only sharp sounds on Veyra". This changes the judgment: the noise floor is no longer the main assumption and must be compared to Veyra's unique waveform processing. Added step/spike regression, no longer covering the audio link with only low amplitude sine.

### The real internal mechanism reproduced

`CaptureAudioSession` Unify capture PCM into 48 kHz `SwrContext`. libswresample's default Kaiser windowed sinc will overshoot at the transient edge, and the old code then hard-clips floats greater than 1.0 to [-1, 1]:

- 44.1 kHz input resampled to 48 kHz: Pre-fix step test with 30 clipped samples, peaking at 1.05091.
- Even if the input is already 48 kHz, as long as audio/video is automatically called synchronously `swr_set_compensation`, the same context will also enter effective variable speed resampling; the 48 kHz compensated transient test before repair has 32 clipped samples, with a peak value of 1.13351.

This is in good agreement with "OBS normal, Veyra gets scratchy/gritty on sharp sounds": steady state sine and low level sounds don't trigger overshoot, sharp edges trigger hard clipping. The current evidence is a repeatable reproduction of the synthesized waveforms within the software, not guesswork based on user descriptions.

### Three times of construction

Live capture of all `SwrContext` Unified settings `SWR_FILTER_TYPE_CUBIC`, not only set for non-48 kHz inputs; even if the current input is 48 kHz, subsequent drift compensation still uses a transient-safe filter. Unknown filters are not silently returned on failure, and the log is increased. `capture-audio-resampler inputRate/outputRate/filter/compensationSafe`. 

New `veyra_capture_audio_tests.exe --transient` and `--transient-comp`: Covers 44.1→48 kHz transients, and 48 kHz + automatic drift compensation transients respectively.

### final review

- The build command is still `scripts/build.ps1 -Preset x64-release -BuildDirectory out/build/audio-artifact-repair-20260914 -FfmpegRoot C:\veyra-deps\ffmpeg-ps5-dav1d-installed`;Final 29/29 exit 0.
- `--transient`: exit 0, peak value 0.999969, clipped=0, nonFinite=0.
- `--transient-comp`:exit 0, 48 kHz peak value during automatic compensation 0.999969, clipped=0, nonFinite=0.
- whole `veyra_capture_audio_tests.exe`:exit 0; Figure reset keeps audio clock, explicit sync settings, persists underloading heavy anchors and stops cleanup passes.
- `--jitter`: exit 0, append reset/underrun=0, p95 skew 20.6725 ms, clipped=0.
- `--jitter --5.1`: exit 0, append reset/underrun=0, p95 skew 20.7548 ms, clipped=0.
- `veyra_multichannel_tests.exe logs/audio-artifact-repair-20260914-final`: exit 0, 31 checks/0 failures; `veyra_audio_timeline_tests.exe ... --jitter`:exit 0, 1x/2x/4x continuous audio passing.
- Local USB3 real card: exit 0, 48 kHz/16-bit/16 valid bits actually selected, 32 audio blocks received, gain 0, peak 0.05359, underrun 1 time/576 frames, software inserted silence 0, re-anchor 2 times. It verifies the current native link and does not verify the final sound quality of the respondent's device.
- Standalone WASAPI 4-second harness: mix 48 kHz/2ch/32-bit, 0 underrun, clock drift 0.01 ms, Stop+Reset padding=0, exit 0.

### in conclusion

The transient artifact of "drift compensation kicking in default Kaiser overshoot, then hard clipped by Veyra" has been reproduced and fixed in the code; this is much stronger evidence than just seeing an underrun count of 0 before. However, feedback still needs to be confirmed by actual testing with the current build, because user devices may have independent USB underrun, input width or wiring issues. The current program path and remaining acceptance boundaries remain unchanged; RTX/NVIDIA runtime Create/Evaluate has not been executed, and the official package has not been released, pushed, or replaced.

## 2026-09-15 User retest negative cubic: withdraw the low-pass direction and change to peak protection

Actual listening tests by users confirmed that the last round of cubic solutions made the sound muffled and the rustling sound more obvious. This feedback refutes the conclusion that "changing to cubic is the fix": the previous round `clipped=0` It only proves that cubic suppresses the overshoot count, does not prove audio fidelity, and cannot be used as a basis for delivery. The previous section remains as historical troubleshooting evidence, but cubic is no longer the current implementation.

This round has started from `src/sink/CaptureAudioSession.cpp` Remove force `SWR_FILTER_TYPE_CUBIC` and corresponding `libavutil/opt.h` Depends on restoring libswresample's default Kaiser windowed sinc; when the input and output are both 48 kHz, the original identity path is maintained, and resampling is entered only when sample rate conversion or clock compensation actually occurs. For samples above 1.0 generated by Kaiser/compensation at sharp full-frame edges, the block-level shared gain protection is changed to: with 0.995 as the upper limit, the entire PCM is linearly scaled with release, without hard cropping of samples point by point, and without introducing low-pass;`CaptureAudioState.peakProtectedSamples` and whether frequency-limited logging protection is actually triggered,`clippedSamples` Only represents hard clipping that still occurs after protection.

Actual build command:

`powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Root "C:\Users\123\Desktop\Veyra DLSS Video Player" -Preset x64-release -BuildDirectory "out/build/audio-artifact-repair-20260914" -FfmpegRoot "C:\veyra-deps\ffmpeg-ps5-dav1d-installed"`

Final code build exit 0; subsequent test target incremental build exit 0. Serial regression results:

- `veyra_capture_audio_tests.exe --transient`: exit 0; 44.1→48 kHz sharp step `peak=1.05091`, `peakProtected=9582`, `clipped=0`, `nonFinite=0`. 
- `veyra_capture_audio_tests.exe --transient-comp`: exit 0; 48 kHz automatically compensates for sharp steps, actual log `peak=1.04561`, protection gain of approx. `0.951596`, `peakProtected=9570`, `clipped=0`. 
- `veyra_capture_audio_tests.exe --jitter`: exit 0; p95 skew `20.4106 ms`, `clipped=0`. 
- `veyra_capture_audio_tests.exe --jitter --5.1`: exit 0; p95 skew `20.3669 ms`, `clipped=0`. 
- `veyra_multichannel_tests.exe logs/audio-artifact-repair-20260914-corrected`: exit 0, `checks=31 failures=0`. 
- `veyra_capture_tests.exe capture:0:0:0:0`: exit 0; the actual USB3 capture card of this machine actually selects 48 kHz/16-bit/16 valid bits, audio block 31, underrun 1 time/576 frames, and the test gain is 0. It verifies the real DirectShow→Audio Session→WASAPI link and does not equal speaker hearing acceptance.

The current version still requires users to do A/B listening with unmuted real sharp sounds; no feedback device is executed this round, and no RTX runtime Create/Evaluate is executed. Only after the user confirms that the high frequencies have not become muffled and the sharp and rustling sounds have disappeared can this candidate repair be marked as audible.

## 2026-09-15 Further correction: truly restore identity without compensation, and repair the rebuild life cycle

After continuing to review, I found that the old `clearCorrection()` Even if incoming `swr_set_compensation(swr,0,0)`, will also make 48 kHz the same speed `SwrContext` Enter the mandatory resample flag; therefore the "48 kHz identity" was not fully established in the previous code. Currently changed to record `compensationActive`: This API is not called when there is no compensation; when the compensation ends, the anchor is underloaded, the synchronization is reset, or the anchor is significantly deviated, a new default context is created and taken over by the same RAII owner to restore the true native-rate identity. A previous rebuild test found that the old smart pointer still held the released context, and it was corrected before closing.

The final build command is the same as above, complete 29/29, exit 0. Final serial evidence:`--transient` exit 0 (peak 1.05091, peakProtected 9582, clipped 0); `--transient-comp` exit 0 (peak 1.13518, peakProtected 9570, clipped 0, re-anchor log clear `native-rate path restored`); `--jitter` exit 0 (p95 20.7114 ms); `--jitter --5.1` exit 0 (p95 20.4901 ms); `veyra_multichannel_tests.exe` `checks=31 failures=0`; `veyra_audio_timeline_tests.exe --jitter` 1x/2x/4x all pass; native `capture:0:0:0:0` exit 0, actual 48 kHz/16-bit/16 valid bits, 31 audio blocks, underrun 1 time/576 frames, gain 0, peak0.13455.

This time it is the current candidate build, and the path is still `out/build/audio-artifact-repair-20260914/veyra.exe`, file size 3,375,616 bytes, SHA-256 `A98B657FA5F66F5C2A3CD26ADBFE0051DDB7C8EA7DCFC7F5D8907909D57EA7FA`. Both the automated and local links passed, but the respondent's unmuted listening experience was still unfinished, and "the rustle has disappeared" cannot be written as fact.
