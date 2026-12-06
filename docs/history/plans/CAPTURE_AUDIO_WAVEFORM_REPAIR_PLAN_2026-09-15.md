# Capture audio rustling: Reexamining the closed-loop approach with waveforms

Date: 2026-09-15. Status: **Known defect fixes have been implemented, and the final special return has been passed; the real fire/whistle listening experience has not been accepted**.

> §1–5 below remain as they were at the time of first review. The current implementation and verification are subject to §6 at the end of the article. Do not generalize known defect fixes to persistent rustling noises that have been cured.

This round of users reported that there was still rustling in the fire and when whistling to call horses, and the OBS was normal. They requested that the prequel Luna changes be re-examined and a plan given. The old "start fix" cannot be extended to this unsolicited blind change. Currently, only offline diagnostic scripts, solutions and work records are added; EXE is not replaced, published, or runtime is not changed.

## 1. Conclusion and level of evidence

1. The preface directly identifies "the synthetic full-scale step will overshoot" as the root cause of user rustling, but the evidence is not established. Sharp pitches do not equate to close to digital full scale; full scale steps can trigger clipping, which does not prove that real whistles/fires trigger the same mechanism.
2. cubic has been withdrawn and the current default Kaiser path is still denied by users. You cannot continue to low-pass, press the block to automatically lower the volume, or turn `clipped=0` When fidelity acceptance.
3. The current code has three identifiable flaws/risks: peak protection gain jumps and release errors; destroying resamplers with a history of delay when compensation is reset to zero; and software pulling empty equals device staccato and triggers fade-ins. The first two have offline numerical counterexamples, and the third has code and WASAPI contract basis. **These are not proven explanations for all the persistent rustling. **
4. Actual libswresample offline testing with fixed compensation found no significant high frequency spurious distortion. The current focus should be on the differences between dynamic clock control, block splicing/endpoint submission and capture negotiation and OBS, rather than changing the filter to bet on the listening experience.
5. The missing decisive evidence is: the waveforms of the same problematic sound at four locations: original input, conversion, final submission and system playback. Get the stage where the extra distortion first appears and modify that stage.

## 2. Current build and real usage logs

Review build:`out/build/audio-artifact-repair-20260914/veyra.exe`. 

SHA256: `A98B657FA5F66F5C2A3CD26ADBFE0051DDB7C8EA7DCFC7F5D8907909D57EA7FA`. No recompilation/replacement in this round. All existing uncommitted changes are retained, including MOV negative AAC PTS fixes and capture device enumeration changes.

`logs/veyra-app.log` The latest complete capture session starts from line 26036, 2026-09-14 16:09:11Z to 16:24:13Z, that is, local September 15th 00:09–00:24:

- Configure 48 kHz/S16/stereo, valid bits 16, volume 1; explicitly logged `default-kaiser-or-identity` and `native-rate path restored`. It can be proved that the current repair path is used, but the old log does not record the complete EXE hash, and does not pretend to be a byte-by-byte matching proof.
- 448 items `live-audio-sync`, accumulated throughout the process `peakProtected=0 clipped=0 underruns=0`, the final converted peak value is 0.95073;`resets=1`. 
- `native-rate path restored` 5 times in total, finally at 16:10:18.894Z. they are not counted `resets`, so old `resets=1` There is no proof that the resampler was not rebuilt.
- The latter segment continues to be non-zero `correctionPpm`, for example, the last bar is -1243.0, and the software compensation time of 0ms does not mean turning off the speed change. The final block interval is 10.019ms and the block duration is 10ms.
- The log does not have the exact moment of whistle/fire marked by the user, nor does it output the PCM. Therefore, a certain state of the session cannot be forcibly bound to a certain listening experience.

This log has disproven value for the candidate reasons: the new peak protection and the empty fade-in were not triggered in this session. These two issues cannot be used to explain the continuous noise throughout this session; five early reconstructions cannot explain the problem that still occurs more than ten minutes later.

## 3. Pre-code review

### 3.1 Block-level peak protection is not about "preserving waveform and spectrum"

Location:`src/sink/CaptureAudioSession.cpp:204–215`. 

- Gain transient across the block when attacking, with no continuous envelope at block boundaries.
- For releasing branches `min(1, gain+0.05)`, rather than being constrained by current security goals. For consecutive blocks with the same peak value of 1.05, the gain switches back and forth between 0.947619 and 0.997619; after the second block is protected, the peak value is still 1.0475, and then real hard clipping occurs.
- When the next peak value is lower than 0.995, the reserved value will not be multiplied at all. `peakGuardGain`, immediately returns to 1; the so-called release state has no practical application.
- The comment "never hard-clips" is followed by `std::clamp(sample,-1,1)` contradiction. Local constant scaling does not mean that the entire time-varying signal spectrum remains unchanged.
- index `inputPeak` lie in `swr_convert` After and before protection, instead of capturing the original input peak, the UI and diagnostic naming need to be corrected.

### 3.2 Compensation reset to zero cannot directly change the context

Location:`src/sink/CaptureAudioSession.cpp:102–110, 332–338`. 

`delta==0` and has entered into compensation,`clearCorrection()` No drain, no connection, directly release the old `SwrContext`, discard the filtering history and content to be output. It also zeroes out filter error and gain states, confusing "temporary zero correction" with "session breakpoints".

This round directly calls the DLL of the application directory FFmpeg 9.0.1, using -1250ppm, 0.5 amplitude continuous 4kHz sine, and setting the compensation to zero at 1 second. Compare "retain context, only cancel compensation" and "destroy and rebuild":

- The old context still has 16 input frames of delay; after the final drain, the reconstructed branch has 17 fewer output frames.
- First sample after boundary: retained as -0.496447, reconstructed as +0.325928.
- The maximum difference 48 frames after the boundary is 0.871988.

This is an offline waveform counter-example of an actual library, not a full player or real card listening test. Phase deviation and sample loss are more important than the 0.35ms duration itself.

FFmpeg `swr_set_compensation(s,0,0)` When the resampler is not created, resampling will be forced to be initialized. This pre-order discovery is true. But the correct boundary is "choose a good strategy for the first time, and keep the history after it becomes active." It does not mean that every time the compensation is reset to zero, it switches back to pass-through. [FFmpeg API description](https://ffmpeg.org/doxygen/trunk/group__lswr.html). The source code of this machine is checked separately. `C:/veyra-deps/ffmpeg-ps5-slices-source/libswresample/swresample.c:909` and `resample.c` Compensation implementation; actual execution evidence shall be subject to the application DLL.

### 3.3 Empty pull does not mean that the device has stopped sound

Location:`src/sink/WasapiAudioSink.cpp:401–460`; `include/veyra/sink/AudioGain.h:25`. 

current `got==0` The underload is accumulated and the next PCM set is faded in 5ms; there is no confirmation whether the device queue is exhausted.`padding` Is a valid frame that has yet to be played, not a silent frame, see [Microsoft Contract](https://learn.microsoft.com/en-us/windows/win32/api/audioclient/nf-audioclient-iaudioclient-getcurrentpadding). 

For example, there are still 480 frames/10ms when pulling empty, and the next callback arrives before exhaustion. It can be played continuously, but the gain will be changed to 1/240 (about -47.6dB) at the beginning of the new block and then raised back. It can create an artificial volume gap. Check only `padding==0` It is not enough: the actual device clock, the final submission end point and the actual writing time should be combined to distinguish seamless connections and real holes; if the records are insufficient, indicate unknown.

In addition, the writable capacity `avail` Accumulating "missing frames" double-counts unfilled gaps, and this count cannot be interpreted directly as the duration of acoustic loss.

### 3.4 Dynamic synchronization is still a candidate to be verified and cannot be directly sentenced to death.

Location:`src/sink/CaptureAudioSession.cpp:252–258, 321–339`; `ArrivalClockMapping.h`. 

Currently, the audio/video phase difference is updated and variable every 250ms, the error smoothing is 0.75/0.25, the maximum is ±5000ppm, the maximum change is 250ppm each time, and there is no stable dead zone; the audio input mapping takes the minimum value of the 2-second window, and the video delay takes the latest presentation value. It may mix rendering jitter, fixed safety buffer deviation, into real device frequency differences. Non-zero compensation is not an error in itself, the independent capture/playback clocks may inherently need correction.

This round of fixed -1250ppm, 1/4/8/16kHz, 0.5 amplitude S16 test: the sample-by-sample error between the native same-speed conversion and S16/32768 is 0; after fixed compensation and fitting the actual output frequency, the residuals are about -100.53/-100.96/-105.82/-112.71dBFS respectively, and the amplitude is about 0.5. No dynamic controllers, WASAPI, system APOs or real inputs included. **So there is no evidence that defaulting to the Kaiser itself necessarily causes audible rustling. **

The initial analysis only used theoretical frequency fitting, which resulted in high residual errors; a review found that the FFmpeg integer step size caused the small frequency difference, so it was changed to fit the actual frequency, and the frequency deviation cannot be mistakenly reported as noise.

[FFmpeg resampling package of upstream OBS](https://github.com/obsproject/obs-studio/blob/master/libobs/media-io/audio-resampler-ffmpeg.c)Also calls libswresample. It is only used as an interface/behavior reference, and the code is not copied; the OBS version installed by the user is not audited, and all OBS monitoring strategies are not directly moved into Veyra.

### 3.5 Why are old tests missed?

- `--transient` Give 44100Hz full-scale rectangular pulse, only check the count; there is no video anchor point, the default auto mode does not start the playback endpoint.
- `--transient-comp` It is a full-frame platform, and the supply is cut off for 150ms before the end. The final compensation state may have been reset; the output spectrum, block boundaries, or accumulated dropped frames are not checked.
- Set gain to 0 for both and physics regression. Silencing itself can be used for safe automated testing, but output verification must be intercepted before muting, which is not done in existing tests.
- `--jitter` The same small block of sine is repeated cyclically with non-continuous phases; only the time deviation/count is checked, the waveform is not checked, and high-frequency fidelity cannot be accepted.
- Passed format, 5.1, recovery, and sync checks still have value, but coverage must be narrowed to the letter.

## 4. Implementation sequence (repair will begin upon user request)

### P0: Fix failure and observable evidence first

1. The current code/EXE identity is fixed and the original package is retained; only the candidate build directory is created locally and the files being tested by the user are not overwritten.
2. Add bounded diagnostic taps that are turned off by default on the shared production chain: A original callback PCM (format/number of frames/PTS), B after resampling, C after volume/channel mapping, before WASAPI submission; synchronously record each compensation value, context epoch, delayed sample, pull number, padding, device clock and write frame sequence number. The audio thread only writes to the pre-allocated memory ring, and the disk is dropped in the background within a limited time. When full, the disk is clearly marked for diagnostic drop, and playback is not blocked. Only the user-selected capture source is recorded, no microphones are recorded in the background or other program sounds are saved.
3. The continuous PCM captured at the same time is replayed in the automatic fixture, running the current production chain, fixed compensation chain and short-term same-speed baseline respectively. Cannot rely on two game random flames to have the same waveform; the original recording and output remain gitignore.
4. If necessary, the user can explicitly initiate playback and compare the D system output. When recording OBS, compare monitoring or recording, output device, sampling rate, channel/filter/gain, to avoid mixing OBS recording files with Veyra's different output devices. Only monitor one channel at a time to avoid overlapping of two channels, but it does not presuppose that the user has made this mistake.

Diversion criteria: A is abnormal → check negotiation/callback/dynamic format, cross-validate with the same input as OBS; A is clean B is abnormal → convert/compensate; B is abnormal C is abnormal → gain/downmix/buffer; C is clean D is abnormal → endpoint submission, system format conversion/APO/clock. At any stage, the peak value cannot be used to replace the waveform.

### P1: Remove proven new distortion, univariate verification

1. Undo the block-level peak guard; keep the default high-quality resampling, no cubic change, no denoising/low-pass. Limited floating-point samples retain internal margins, and exception NaN/Inf protection is retained; if the real output proves that there is overload, a verifiable output margin strategy after final volume/downmixing is independently designed, and the problem is not covered up by unlabeled AGC.
2. A consecutive audio epoch maintains the same resampling history. The automatic mode prepares continuous resampling paths in the prefill stage to avoid the first cut-in or zero-out cut-out during playback; the activated context zero-out only updates the correction, without rebuilding, drain interruption, or secretly losing PCM. Real device reconnection/PTS breakpoint only makes reset and reanchor clear; manual mode switching still retains explicit semantics.
3. When it is empty and the endpoint can still play data continuously, the subsequent volume will not be changed and the acoustic gap will not be recorded as having occurred. Will `emptyPull`, actual/confirmable device gap, software zero-fill frame separation. Only limited fade-in can be done after a real interruption, and no volume hole can be created for "de-popping".
4. Keep independent device audio enumeration, validBits parsing, 20ms prefilling, video image reconstruction without restarting healthy audio, MOV legal negative PTS repair, and no full file rollback.

### P2: Fix dynamic synchronization based on evidence instead of permanently turning off synchronization

1. Separate "fixed software delay target" and "capture -output hardware frequency difference". Fixed delays are handled by prefilling and stable anchor points; frequency differences are estimated using a longer window of accumulated actual audio frames, effective PTS, and output clock trends, and the pitch cannot be directly adjusted with a single GPU/Present glitch.
2. Only adjust the controller after the P0 comparison is confirmed: delay target deburring/stabilization dead zone, frequency difference estimation smoothing, speed ratio continuous and bounded, record each actual request. The window/dead zone/upper limit must be determined through waveform and ±1000ppm tests. You cannot just change 5000 to 100 and deliver it.
3. Do not consider "turning off automatic synchronization" as the final fix: the short-term same-speed baseline is only used for causal comparison, and the long-term maintenance of independent clock correction, queue upper limit, and true PTS; do not rely on losing PCM, inserting pseudo-mute, infinite buffering, or video underspeed to slow down the sound.

### P3: New delivery threshold

| scene | Must verify |
| --- | --- |
| Continuous phase 1/4/8/16kHz, multiple levels below full scale | The same-speed conversion is correct sample by sample; after deducting the actual necessary speed change, there is no additional obvious spurious/frequency response dip; the low pass switch cannot be relied on. |
| Compensation positive → zero → negative, round trip around zero, fixed compensation for a long time | Bounded and continuous history, frame/delay closure; no context switching loss, no block boundary spikes |
| 5/10/20ms blocks and different boundary phases | Swapping blocks of the same PCM does not change the result (allows correct resampling rounding), no block-level gain modulation |
| Empty pull but padding is not exhausted; real delayed callback and interruption | The former has no fade/mute/acoustic gaps; the latter counts accurately, controls recovery, and does not falsely report gap duration. |
| Realistic whistles, fires and broadband noise/multitones/transients | A/B/C/D determines the first distortion position; same material, same output device, matching volume and OBS listening test consistency verification |
| ±1000ppm 120 seconds each, video 30/35ms jitter with large delay step | The synchronization error and queue are bounded, and no ordinary jitter triggers reset; the existing synchronization threshold is not relaxed, and a single time does not exceed 300 seconds. |
| Stereo/5.1, packed24/24-in32, 44.1→48, output 44.1/48/96 (when equipment is available) | The format and channel position are correct, and it is not overloaded after downmixing; the unavailable device flag is not implemented. |
| File audio track contains legal negative PTS, PS5 shared renderer, pause/reconnect | No regression on first frame deadlocks, known recoveries, or other entry sounds; RTX enhanced testing reports separately |

Specific fidelity benchmark: fit the actual frequency after excluding the attack/tail of the fixed-ratio sine, the residual does not degrade by more than 3dB relative to the continuous reference of the same library, the 1–16kHz steady-state amplitude deviates ≤0.1dB relative to the reference; the uncompensated integer to floating point conversion at the same speed is consistent with direct normalization. Dynamic speed changes must be compared according to actual sampling trajectories, and fixed sine frequencies cannot be used to misjudge normal frequency deviations. The compensation for zeroing and discarding the frame to be output must be 0; when there is no real interruption, the new fade-in must be 0. The above is the threshold to be implemented, not the acceptance result this time.

## 5. Actual commands and products of this round

Environment Python3.11, numpy2.4.3. Execute (exit code 0):

```powershell
python scripts/diagnostics/audio-waveform-audit.py --dll-dir out/build/audio-artifact-repair-20260914 > logs/audio-waveform-audit-20260915/offline-dsp.json
```

The script calls the actual application directory `avutil-61.dll`, `swresample-7.dll`, the hash matches the selected patched FFmpeg prefix; only the in-memory synthetic data test is performed, and the speaker or capture device is not turned on. Peak protection/fade-in cases are explicitly marked as code arithmetic models and do not pretend to be production library integration.

FFmpeg DLL SHA256 respectively `C46EE9C04E8DADA7BEB4AEEE12F93A5D147D758E990F204141AA163D427B9688`, `A6A6876291DFA42E5609261DF2212038A2C7536EFCA0372E3899E12F8073B339`. 

Not yet implemented: this round of product construction, production chain tap/loopback, user fire/whistle recording comparison, real card listening test, new synchronization controller, RTX Create/Evaluate. No DLL, SDK, version number, or published assets have been changed. There is no external reviewer acceptance.

The next only task: P0 - Add controlled waveform evidence and replay regression to the current failed production chain. First find the location where additional distortion first occurs, then implement P1/P2 item by item and accept according to P3.

## 6. Implementation after users request to fix known defects first (2026-09-15)

In this round, the three identified defects were implemented according to "fix the current problems first" and the dynamic synchronization controller was not adjusted based on unverified assumptions. User audio is not automatically recorded, and the complete original/converted/submitted three taps and real game material source control have not yet been implemented; through offline waveform control of the shared production DSP, actual WASAPI controlled air pull, and existing product integration regression, P1 is closed first.

### actual modification

- Add new share `CaptureAudioDsp.h/.cpp`. `CaptureRateCorrection` Prepare for resampling before prefilling new epochs in automatic mode; positive/zero/negative compensation only updates the same context throughout the entire continuous epoch. Resetting to zero does not destroy, does not clear the filter history, and does not reset the controller error. Only true input breakpoints/endpoint recovery/explicit sync resets still follow the original reset path.
- `CaptureAudioSession` Removed block-level peak guard and finite value hard clipping in the transition stage.`inspectCapturePcm` Only clean up NaN/Inf, record converted peaks and samples that exceed unity; final gain/channel processing is still in the renderer. Finite floating point overshoot no longer incorrectly equates to clipping. Keep old status fields compatible with calls,`peakProtectedSamples/clippedSamples` The conversion paths are no longer added here, and they are not accepted for fidelity.
- `LiveAudioGapTracker` The observable gap is confirmed based on the fact that padding is zero and the consumed position of the device exceeds the submitted end point; it is counted according to the newly added clock frame difference, and the writable capacity is not accumulated repeatedly. A continuous gap is only counted as one event; when judging session recovery, new gap frames will be looked at at the same time to maintain 30ms continuous interruption recovery. Fade-in is not triggered when an empty pull still has devices queued for PCM.
- New `emptyPulls` and `recoveryFades`, the sync log explicitly lists `convertedPeak`, `overRange`;The UI changes "Input Peak/Protect" to "Conversion Peak/Super Full Scale". Device clock sampling is still a non-physical acoustic measurement and cannot drive layer zero glitch based on the zero count commitment.
- Device audio enumeration, validBits/packed24 parsing, 20ms prefilling, video image reset isolation, MOV negative AAC starting point repair are retained; the existing synchronization upper limit/test tolerance is not adjusted, and the DLL or SDK is not changed.

### Verification and build performed

New `tests/integration/AudioWaveformTests.cpp`, the link is the same DSP implementation and application FFmpeg as the product. Covering 44.1/48kHz, 2/6 channels, 1/4/8/16kHz, positive and negative compensation, 480/127 frame blocking; all consistent with the output number that retains historical reference, with a maximum sample-by-sample error of 0. When the reverse fault control reintroduces the filter history reset, refer to frame 96001, and the error branch is frame 95935, which can be detected by testing. Limited super unity, NaN/Inf, correct application of subsequent volume, and gap status checks totaled 43 passes.

Another real WASAPI use case to prefill the PCM in the pause endpoint and then make an empty pull: Actual `emptyPulls=1 gaps=0 fades=0`, the PCM still fades in correctly when submitted again. The endpoint is paused with volume 0, the speaker is not played, and this test is not considered acoustic acceptance.

The first round of new builds is lacking due to new tests `<string>` Compilation failed (C2039/to_string); the build was successful after completion. Then use the existing PS5 dependency configuration to re-enable RemotePlay, and the complete 326/326 build is successful, avoiding the use of pre-order audio candidates. `VEYRA_ENABLE_REMOTEPLAY=OFF`; Finally, the actual endpoint use case increment 2/2 was successfully added. The original candidate directory is not overwritten.

Build directory:`out/build/audio-continuity-repair-20260915`. Complete command:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Root 'C:\Users\123\Desktop\Veyra DLSS Video Player' -Preset x64-release -BuildDirectory 'C:\Users\123\Desktop\Veyra DLSS Video Player\out\build\audio-continuity-repair-20260915' -FfmpegRoot C:\veyra-deps\ffmpeg-ps5-dav1d-installed -RemotePlay -ChiakiCheckout C:\veyra-deps\chiaki-source -ChiakiStage 'C:\Users\123\Desktop\Veyra DLSS Video Player\out\remoteplay\chiaki-msvc-stage' -RemotePlayPrefixPath C:\veyra-deps\remoteplay-installed\x64-windows-static -ProtocPath C:\veyra-deps\remoteplay-installed\x64-windows\tools\protobuf\protoc.exe -PkgConfigPath C:\veyra-deps\vcpkg\downloads\tools\msys2\3e71d1f8e22ab23f\mingw64\bin\pkg-config.exe
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/diagnostics/test-audio-continuity.ps1 -BuildDirectory out/build/audio-continuity-repair-20260915
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/diagnostics/test-audio-continuity.ps1 -BuildDirectory out/build/audio-continuity-repair-20260915 -DriftOnly
```

The first set of 11 independent processes all exit0: offline waveforms, actual queue pull, capture baseline sync/mode switching/recovery, stereo jitter, 5.1 jitter, 44.1k and compensated transient floating point margin, endpoint fault injection recovery, multi-channel 31 items, full file audio timeline, file jitter. Each use case has an independent time limit, up to 120 seconds; drift use cases each have a time limit of 150 seconds, and there is no concurrent contention for endpoints. Transient still only verifies the conversion margin and does not compromise the sound quality of the card.

Build and regression logs:`logs/audio-continuity-repair-20260915/`, the first set of summary `results.json`, waveform evidence `waveform.stdout.log`, actual endpoint evidence `queued-empty-pull.stdout.log`. The local original NR hash review is still approved E16BCF...FC8E; the running components have not been modified. The drift and final delivery status will be discussed below.

### The second disconnection boundary discovered and corrected by the confrontation review

Although the first set of tests all returned 0, a review of the input outage log found that emptyPulls increased, the device clock did not cross the last submitted frame, and recovery was not triggered; the old baseline test also switched the synchronization mode during recovery, and the explicit mode reset covered up this missed detection. In this round, the passing of this group was not directly regarded as the final acceptance.

New `--endpoint-gap`: Real WASAPI prefills 240 frames, volume 0, no input to the playback endpoint for 80ms, pumps 8 times, and then restores PCM. The first version that relies only on clock frame differences actually fails:`emptyPulls=8 gaps=0 fades=0`,evidence `true-gap-before.stdout.log`. 

Revised to a dual-evidence strategy: when there is a gap in the device clock energy, it is still counted according to the real frame difference; for a device whose clock stops at the end of the queue, confirm that the endpoint is empty twice in a row and the interval is at least one real frame difference. `GetDevicePeriod` Later it was decided that the flow would continue to be cut off. Queued PCM is still there, short empty observation or explicit pause is not triggered; wall clock waiting is not faked as missing frames of the tested device, single column `clockStalledGaps`,log `clockMeasuredMissingFrames=unknown`, the UI makes it clear that the duration of this type of disconnection has not been measured. Continuous empty pull can still advance the recovery observation for 30ms to avoid losing the qualification for recovery after the gap is recorded only once.

Real use cases after revision `emptyPulls=8 gaps=1 fades=1`, and the queue is still empty `emptyPulls=1 gaps=0 fades=0`. Offline waveform 47/47 passed after adding 4 new status assertions. The baseline test was changed to maintain the same auto mode before and after cutting off the flow, and asserted that re-anchoring was completed before resuming input; the final log was clear `PASS persistent dry input recovers without a sync setting change`. 

The final behavior is constructed as `build-verified.log`, increment 34/34 succeeds; all returns in `logs/audio-continuity-repair-20260915/final/` Re-execute without replacing the results of the previous version. first time `cmd /c` The path using forward slashes was rejected by cmd. After changing to backslashes, it worked normally without changing the build parameters.

### Finally closed up

- In the end, all 12 sets of short regressions were exit0; production DSP47/47, actual WASAPI queue empty pull and real supply interruption use cases all passed.
- final `-DriftOnly` The synthetic input clock + real WASAPI regression of two groups of 120 seconds each are exit0: 1.001 times input P95 software deviation 4.24594ms, 0.999 times 4.30137ms; missing=0, resets=1 (start only), queue high buffer level are all 89.6458ms. The synchronization logs of the same period have no underflow or false recovery and fade-in. evidence `final/drift-results.json` and two stdout logs. Does not pretend to be a physical capture card or end-to-end acoustic measurement.
- Finally, the complete GUI empty interface starts in 2 seconds to check exit0 and log. `final/gui-smoke.log`; No media is played, NR/NVOF is not performed, and zero frames are not considered as playback passes.
- Current EXE:`out/build/audio-continuity-repair-20260915/veyra.exe`, 11,442,688 bytes, SHA256 `F26C655DDF7D9CF07FBA35AEA323059B9F65708139AB580015CF788B23D1D552`. The original test EXE is still retained and the hash remains unchanged.
- `git diff --check`Passed (existing CRLF prompt); no new DLL/SDK/model has been added to the source code Git. The single PYC cache generated by the old review Python has been cleaned. Only the products of this tool have been removed, and the user source files have not been deleted.
- No RTX Create/Evaluate, full GPU delivery gate, real fire/whistle listening or segmented PCM recording; no push/Release, no running components replaced.

Next only task: retest the same fire/whistle scenario with this new build with a clear path. If there is still noise, directly perform the original PCM → converted → homologous waveform positioning before final output; the automatic inspection that has passed does not replace the user's sense of hearing, nor is it a reason to blindly change the filter again.
