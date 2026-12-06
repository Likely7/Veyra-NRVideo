# Capture card audio high latency troubleshooting and repair

User feedback: The same capture card works fine in OBS, but the Veyra audio delay is obvious. Without receiving feedback logs, enhancement settings, or actual latency measurements, it is impossible to conclude that a single root cause has been reproduced on their devices. Start of construction archive `checkpoint/capture-audio-latency-20260913`. Keeps a record of previous cache cleanups for the workspace.

## Identified implementation gaps

`CaptureCardSource` ConnectDirect directly on the audio output pin, IAMBufferNegotiation is not called.`NativeCaptureSink` The audio allocator only requires a minimum number of bytes for a PCM sample and does not provide a valid real-time block length requirement. The driver may deliver in chunks by its default, and batch waits may occur before the software receives the data.

libdshowcapture fixed commit for OBS `c13d4b7b0c66979396ba0a9060c9aafc15bb7b22`, `source/device.cpp` The SetAudioBuffering calls SuggestAllocatorProperties before connecting, and the default request is 10ms for ordinary devices; there are device compatibility exceptions. This is a reference to the public API calling method, and its implementation will not be copied this time.

- [OBS implementation](https://github.com/obsproject/libdshowcapture/blob/c13d4b7b0c66979396ba0a9060c9aafc15bb7b22/source/device.cpp)
- [Microsoft Buffer Negotiation](https://learn.microsoft.com/en-us/windows/win32/api/strmif/nf-strmif-iambuffernegotiation-suggestallocatorproperties): Must be called before connecting. The recommended value does not guarantee that the driver will comply.
- [Microsoft Live Sources](https://learn.microsoft.com/en-us/windows/win32/directshow/live-sources): Audio and video sources may have different buffering latencies; identical capture devices are not guaranteed to buffer equally.

WASAPI currently requests a 10ms shared event buffer, and the actual size is determined by the device; 1500ms automatic synchronization and 2000ms PCM are the upper limit, not a fixed insertion delay for each time. Automatic compensation is based on video presentation time/PTS and audio arrival mapping and cannot be used to eliminate the driver's wait before delivering PCM. Continue to retain the continuous resampling of normal playback, without overall rewriting synchronization due to unobtained log guesses.

## This scope

1. Before connecting audio, request a frame-aligned 10ms PCM block according to the negotiated format. If the driver does not support/reject it, the log will be cleared and the compatible connection will continue.
2. The audio receiver gives a consistent 10ms allocator requirement and records the actual allocator capacity; the video allocator is unchanged.
3. Record the actual received PCM block duration, callback interval and quantity, and output them at the same time as compensation, PCM queue, and output queue to distinguish slow capture delivery from software accumulation.
4. Use production receiver/COM negotiation testing, real WASAPI synthetic PCM regression and full build verification. A single test takes less than 300 seconds, does not preempt user equipment, and does not claim actual card acoustic verification.

## Verify records

To be added. This time there will be no new Release, no changes to the already released 1.0.0 assets, no modifications to the SDK or runtime.

## Actual results of this round

- First, only modify the 10ms requirement assertion of the product receiver. The old implementation tests 32 PASS / 1 FAIL, contract-before.log, and the failure point is the old cbBuffer=4 instead of 1920. It proves that there is a gap in the contract and cannot be faked to reappear in 500ms of a full card.
- Complete incremental build 100 steps passed: cmd.exe /c out\gpu-dis-build-all.cmd, build-after.log. Initially the cmd path using out/xxx.cmd was rejected as the command out, changed to Windows backslash and worked fine; no changes to the compiler or runtime.
- Use scripts/run-short-test.ps1 to package the product test, contract-after 38 PASS; cover missing upstream interface, successful request, compatible connection after driver rejection, frame alignment request of 48k16bit/32bit and 11025 sampling rate, actual COM memory allocator and PCM input. The mock returns 0x80004002/0x80004005/0, which are all true logs and are not physical driver verification.
- veyra_capture_audio_tests.exe --software-delay, 60s external upper limit, 16 PASS: 80/160/400/900ms software delay and 900ms common input offset, the latter is not repeatedly included in the compensation; manual/off, re-anchor, cut-off and queue boundary pass. There is an underrun count in mode off/manual negative value and deliberate current cutoff, and it is not claimed that there is no missing sound in all modes.
- --jitter, 30s external upper limit, 5 seconds real WASAPI synthesized PCM: additionalResets=0, additionalUnderruns=0, missing=0, p95SkewMs=29.4802, actual inputBlocks=500, inputBlockMs=10, inputIntervalMs=9.8056. Video latency alternates 30/35ms; this is not a speaker to screen measurement.
- --endpoint-loss, 30s external upper limit, PASS; reconnected 2 times, average software deviation 9.61721ms, no overflow/underrun.
- scripts/gates/delivery.ps1 -Root. -BuildDirectory out/remoteplay/product-repair: 23/23 PASS, 53.123279 seconds, logs/delivery/c7ecf48ee7ae44a99cc3eb6f971d61fc/result.json. Real NR Init/Create Feature18 result=0x1, handle is not empty, seh=0, including NVOF/4K/rendering and export check, not real card audio acceptance.
- Current EXE SHA256 B847BFAA3440548C8494DB5DE90280BAB76609DB5B5DECCFF3ABB0870C6DB89A; patched avcodec SHA256 is still 0710F0D87A7FFCC9F998F1A35D0500345F6C66EB9A5A39C51D60D293142BD84F.

The evidence is uniformly located at logs/capture-audio-latency-20260913/. Modify NativeCaptureSink(.h/.cpp), CaptureCardSource.cpp, CaptureAudioSession(.h/.cpp), CaptureColorContractTests.cpp, CaptureAudioTests.cpp and this record/WORKLOG; do not modify the actual audio compensation, resampling, rendering/FG scheduling. There are no SDK/runtime modifications or additions. Local fix only, no push or Release asset updates.

## Awaiting acceptance by feedback

Still missing are feedback logs, usage settings, audio sources, and acoustic measurements from source OBS/this program. Request 10ms is not equal to end-to-end 10ms, and each driver is not guaranteed to comply; the actual allocator capacity, inputBlockMs/inputIntervalMs and compensationMs/pcmMs/endpointMs/skewMs should be judged together. If the delay is still large after the small blocks have taken effect, the next step is to distinguish software compensation, PCM accumulation, output device fixed delay, and capture audio and video PTS differences according to the log. You cannot continue to blindly reduce the synchronization limit or stop the sound. The public 1.0.0 downloaded by the commenter does not yet contain this fix.

## Feedback log review (2026-09-13)

The user then provided the original veyra-app.log, SHA256 edf0252bb10494c9e5b4d9d74b653392e2f9ed88294f0f011144004ce2386409, with a total of 39,227 lines. Read-only analysis, raw logs do not go into Git. The summary is saved in logs/capture-audio-latency-20260913/user-log-analysis.json.

capture 1920x1080@60 YUY2, independent audio device index 4, RTX5090, including multiple enhancement parameters and sequence adjustments. Audio output 48000Hz/1056frames or 22ms. There are a total of 2040 synchronization samples from 12:59:19.892Z to 14:07:28.499Z: compensationMs are all 0; 1733 valid skewMs samples are -536.786 to -495.728ms, with a median of -519.634ms. Negative values indicate that the sound is lagging behind; 307 -999 are invalid clock occupancies and cannot be counted as 999ms delay. endpointMs maximum 22ms. The resets increase from 1 to 8540 from the beginning to the end, about 2 times/second; logs without ERROR level cannot be regarded as normal audio.

For example: PCM queue 0 in line 91, output 19.875ms, the sound is still behind 502.336ms; PCM queue 500ms in line 255; PCM 467.875ms/output 22ms/sound behind 501.051ms in line 274. The untruncated compensation of video mapping minus audio arrival mapping has a median of about -503.672ms, indicating that it is not an automatic additional delay that deliberately delays the sound by half a second. The explanation for chunk delivery/audio ingress timing being about half a second behind is highly consistent with missing buffer negotiation, with repeated re-anchoring being an additional symptom of the anomaly.

The log has no inputBlockMs, inputIntervalMs or capture-audio-buffer fields and belongs to the path before this repair; there is no record of each IMediaSample length/time or actual allocator, so it cannot be directly proved that the driver is indeed delivered in 500ms blocks, nor can differences in audio device selection or driver PTS be ruled out. The new 10ms negotiation fix addresses the main doubts; in the end, feedback still needs to be retested on the new version. If the small block delivery is confirmed but the negative deviation of about 500ms persists, continue to check the timestamp/device and re-anchor reasons, and do not claim that one fix has covered all anomalies.
