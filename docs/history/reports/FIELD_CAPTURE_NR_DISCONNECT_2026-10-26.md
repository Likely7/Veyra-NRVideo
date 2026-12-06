# Capture disconnection diagnosis after external users turn on NR

The user provides logs(20).zip, describing the 60-frame capture. When NR is turned on, it disconnects in about one minute. If it is not enabled, it is normal. This round is only diagnostic, no product changes, no capture run, no user configuration changes; in order to symbolize the old dump, the diagnostic tool is compiled separately and the retained old object files are re-linked; 2.1.1 packaging is still suspended.

## in conclusion

The log confirms that there is a real capture stop/reconnect failure: audio and video no longer progress at the same time, the audio recovery and restart diagram returns 0x800701B1 (Win32 433 / ERROR_NO_SUCH_DEVICE), and there is a DirectShow EC_DEVICE_LOST notification. No evidence of NR Evaluate errors, D3D12 device removal, or video memory exhaustion was found. The capture callback completion/audio progress stop and subsequent recovery failure can be confirmed; the callback completion count cannot be frozen and the ejection driver does not call the callback. The callback may have entered and blocked in the software or GPU interface. **It is not yet possible to determine which of NR, optical flow, GPU load, and USB/driver triggered the initial flow stop. We cannot conclude that the "capture card connection is unstable". **

NR on is indeed adjacent to multiple stop-flow times, and the NR correlation cannot be ruled out based on this; however, there are counterexamples of similar stop-flow when NR is off and SR+NVOF is on. Therefore, "NR must be turned on before it will break" is not true; the counterexample that the same process has turned on NR before cannot further claim that NR has never been run will definitely appear.

## Device and log range

- RTX3080, dedicated video memory about 10GB; NR community-SF-RTX20-RTX50 / preset2 / performance=true, internal 1920×1080.
- The audio device is clearly MCS T911-HDMI (MCS 4K-T911), and the video USB VID_0BDA/PID_0911. It cannot be confused with the YUY2 problem of about 53fps on the previous RTX5090D.
- There are three logs in the package with 128,209 lines, covering multiple sessions on October 25/26. There is also a dump on October 23, which does not coincide with the time of this log.
- Both 4K60 NV12/YUY2 and 1080p requesting 165fps with about 240 callbacks/samples PTS. The number of callbacks is not the number of different content screens, nor is it the measured HDMI source signal frame rate. Don't treat all-inclusive as a fixed 60fps condition.

## Key timeline (original UTC)

### 4K60 NV12, NR+ optical flow

veyra-qml.old.log: 16:24:01.310 Figure initialization sr=0/nr=1/fg=0/nvof=1; 16:26:24.838 still received 60fps callback, the actual original frame processing was 47fps; after that, the audio and video counting stopped. PCM stalled occurred at 16:26:35.446, and restarting Run returned 0x800701B1.

This round stops video progress about 2 minutes and 24 seconds after enabling NR, and resumes printing audio at about 2 minutes and 34 seconds, not exactly 60 seconds to trigger. There are also sessions that stop after a few seconds and then stop after a few minutes. No evidence of "automatic disconnection at a one-minute timer" was found.

| Stable window for the same session | Callback to median FPS | Original frame completed FPS median | Median P95 readings during NR phase | Memory MiB |
|---|---:|---:|---:|---:|
| 16:22:00–16:23:50, all effects are off | 60.00 | 60 | 0ms | 1958 |
| 16:24:10–16:26:20, NR+NVOF | 60.00 | 47 | 13.954ms | 2437 |

The median reading of GPU ready P95 in NR+optical flow is 20.858ms. The processing side cannot keep up with 60fps; but the capture callback is still 60. The preview frame skipping caused by insufficient performance and the subsequent device stop flow are two different things. The various P95 items cannot be simply added together as end-to-end delays. The video memory budget is 9285MiB. The current reading does not support "exploding video memory causing disconnection".

### The round closest to "turn on NR and then cut it off after one minute"

veyra-qml.log line 25567: 12:47:54.309 Turn on NR+NVOF. Line 26148: 12:48:38.665 The last processing timing, callback 240.01, completion 56fps, NR P95 14.392ms. Then the audio inputBlocks stopped at 64428, and the video PTS also stopped. Line 26178: 12:48:49.106 PCM stalled; Line 26216: Run=0x800701B1; Line 26218: The control scheduling call takes 7359.955ms; Line 26222 starts the whole picture recovery, and the reconnection is not recorded until 13:21:16.214.

This round of video stopped progressing about 44 seconds after NR was enabled, and resumed error reporting about 55 seconds later. However, the input was 1920×1080, negotiation 165, and callback 240. This cannot be used as a strict recurrence of "fixed 60fps one minute interruption".

### Similar counterexample when NR is closed

Line 28085: 13:21:30.747 Figure sr=1/nr=0/fg=0/nvof=1. Line 30014: 13:23:47.526 callback 240.01, gpuNrP95=0, nr=0, SR about 6.780ms, Flow about 2.841ms; then the audio and video flow stops. Line 30043: 13:23:58.062 PCM stalled; Line 30081: Run=0x800701B1; Line 30083 control scheduling takes 7353.674ms. This round of NR is not being executed, but the same process has previously opened NR.

After reconnecting at 13:24:24, the effect was fully turned off until exiting at 14:11. The callback was about 240 for about 47 minutes and the completion was about 240. There was no audio stop and recovery. Both NR+NVOF and SR+NVOF have stopped flowing; all have a long steady state, which supports further separation of the effects of enhanced load and shared optical flow, but is not enough to directly declare NVOF or USB as the root cause.

## Confirmable issues and evidence gaps on the software side

The current corresponding source code EngineController calls CaptureCardSource::recoverAudio synchronously in the control/scheduling thread; AudioInputRecovery is triggered only after observing that the PCM packet count has made no progress for 3 seconds, not the volume. recoverAudio synchronizes Stop to share audio and video images, remove/reconnect audio, and then Run. Therefore, the log PCM stalled is printed after Stop returns. Its printing time cannot be regarded as the first stop time, nor can it be said that the recovery action caused the previous stop.

In this example, the control phase is blocked multiple times for about 7.35 seconds, which is consistent with the synchronization recovery process; the recovery process obviously amplifies the stuck seen by the user. After recovery, NO_SUCH_DEVICE indicates that the device filter in a certain picture is no longer available, and physical unplugging/power supply/cable problems cannot be determined based on this error alone.

EC_DEVICE_LOST=31 indicates that the device is removed or becomes available again. The current log only records the filter IUnknown pointer of lParam1, omitting lParam2, and cannot distinguish the two directions; detail=0x... is not a GPU error code or HRESULT. Microsoft requires that the old filter map be rebuilt after the device becomes available again. The audio partial reconstruction that retains the old videoFilter cannot be restored when the device has expired. [Microsoft event definition](https://learn.microsoft.com/en-us/windows/win32/directshow/ec-device-lost). Error 433 is also verified as ERROR_NO_SUCH_DEVICE by the native Windows SDK winerror.h.

The three logs totaled 26 PCM stop and recovery times, 25 Run=0x800701B1 times, and 17 device-lost notifications (not 17 independent physical plugging and unplugging times); 4 ERRORs were all old session clipboard failures. No NR failure or GPU device removal logs. Windows USB/Kernel-PnP/driver events and external application comparisons with the same conditions are not provided, and the initial triggering reasons cannot be further broken down.

## Positioning gaps and next steps for the first stoppage of flow

The current capture-callback log of SampleCB is printed after copying and publishing are completed, and received is also increased in the second half of the callback. There is a lack of entry/exit sequence numbers and phases being executed that are independent of the lock. So the completion count freeze has at least two explanations: the upstream is not called again; or the upstream is called but the callback is blocked in GetTime/GetPointer, graph clock, frame mutex, GPU fence query, or memory copy. Existing records are indistinguishable. Subsequent run errors cannot be used to backtrack to the fact that the first flow stop was triggered by a physical disconnection.

The static code found that SampleCB → writeCaptureFrame → selectCaptureUploadTarget → CaptureUploadFrame::gpuBusy will call ID3D12Fence::GetCompletedValue in the capture delivery thread, and the internal mutex of the frame will be held during query. This is a candidate coupling point that needs to be measured. There is no dump or timing evidence that it is blocking, and the GPU query cannot be declared as the root cause.

In the next round, priority should be given to creating fixed-point diagnostics that can be located once they are reproduced: independent atomic entrance/exit/stage heartbeats, saving thread snapshots before Stop/Run for the first time, recording the two parameters of the original DirectShow event and the corresponding filter identity, and collecting the USB/PnP events of the affected machine at the same time. The log records the before and after Stop/Run calls and the time taken. The solution has not yet been implemented, nor does it require users to take turns trying multiple switches first. The product code has not been modified in this round.

## Dump and recalculation

The dump header time is 2026-10-23T13:21:47Z, 212 modules, 55 threads, no ExceptionStream; the module path is F:/dlss5/Veyra-2.1.0-test-NVIDIA-win64-portable. This dump is earlier than the October 25th/26th log in the package. The logs at the same time cannot be aligned and cannot prove the latest stopped flow field.

The system DbgEng has been used to compile the read-only expansion tool, match the Windows PE timestamp/SizeOfImage in the dump and obtain the corresponding public PDB from the Microsoft symbol server. The application does not contain a PDB, but its PE status matches the official 2.1.0 NVIDIA donor. Use the reserved bilibili-2.1.0-20261019 object/library in E:/项目/Veyra/tmp/field-capture-nr-disconnect-20261026 to relink alone to generate MAP; do not run to generate EXE, and do not change the old build. The complete.text segment after relinking must be consistent with the matching original EXE byte by byte, and the SHA256 is b48bcd462af9d82aeee97b919fd90d5c033d38ea04dd7408edf09db56c35b71c before it can be used for function attribution; other resources/timestamps do not need to be the same.

Expansion results: The GUI thread is in the Qt event loop, the audio playback thread is in CaptureAudioSession::Impl::run → AudioRenderer::waitForEvent; the playlist/subtitle worker thread is waiting for the condition variable, and the capture related ksproxy/quartz thread is in event waiting. The SampleCB blocking stack that stopped the flow for the first time was not obtained at this moment. NVIDIA's private modules lack matching images, and some stacks cannot be reliably and completely expanded. This cannot be used to rule out problems on the GPU side, nor can ordinary wait stacks be used to prove deadlock. The old dump provides no attributable evidence for the latest outage.

Evidence: reports/field-capture-nr-disconnect-20261026/map-text-verification.json, dump-stacks-mapped.log, matching-images.json, symbols-download.json. The diagnostic tool compilation failed for the first time (class name conflict/missing header file), but passed after correction; the first re-link failed because MANIFEST:EMBED was missing, but succeeded after patching, and all related commands and logs were left in the tmp/reports directory. The product is not built/run/tested and diagnostic tool passes cannot be counted as product acceptance.

ZIP SHA256: 6ce6753f1b3d110da61998ba019410bda89c96dc0c29dcf03e2b929e25041f41. Copy and extract logs/dmp in E:/项目/Veyra/archives/field-capture-nr-disconnect-20261026, limit the path/decompression size, and do not execute the content.

Recalculation: python -B E:/项目/Veyra/reports/field-capture-nr-disconnect-20261026/analyze.py, successful; analysis.json contains statistics by window/pre-order status of 26 events/dump metadata, and evidence.txt has the original line number. There are no product code modifications, current product builds, or real card reproductions this time, and we cannot claim that the root cause has been located or fixed.

## User supplement: The same software package worked fine before

User confirmation: It was normal in the past few days, but abnormal in the last two days. The same software package has been used. This reduces the suspicion that "recent source code changes directly introduced this phenomenon". It does not rule out that existing software defects are triggered by new configuration/input/running status, nor does it prove that the hardware is damaged. It has not been verified that its EXE and alternative runtime library hashes are completely unchanged. The D3D12 device initialization record in the log on 25/26 in the fault package only has driver 32.0.16.2101. It lacks the previous normal driver, capture configuration and environmental evidence, and cannot claim that the driver has been updated recently. The follow-up focus will be on comparing the actual input format/frame rate, effect settings, driver/system and device events between normal and fault conditions.
