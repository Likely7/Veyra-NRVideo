# External user 4K60 about 30 frames log diagnosis (2026-10-26)

User provided `logs (2).zip`, requesting investigation into dissatisfaction with the performance of the same capture card 4K60. This round is only for reading logs and checking existing code; there is no product modification, capture running, user configuration modification or packaging.

## Conclusion and evidence

There are two superimposed phenomena: the 4K original capture delivered about 53fps; the user also turned on 60→30 active frame extraction, so the processing was about 26fps. The entire package of logs cannot be summarized as "the graphics card can only run 30 frames", nor can it be said that the USB bandwidth is insufficient.

The following values are the median log readings per second within the specified steady-state window, and the time is log UTC; the submitted FPS is not equal to the actual displayed FPS on the physical screen.

| October 26 UTC window | Actual capture input | Setting | Callback FPS | Complete original frame FPS | Show commit FPS |
|---|---|---|---:|---:|---:|
| 12:35–12:41 | 3840×2160 YUY2 | Native 4K NR + 2X frame generation, no 60→30 | 53.08 | 53 | 106 |
| 12:42–12:43 | 1920×1080 YUY2 | SR to 4K + native 4K NR + 2X frame generation | 60.00 | 60 | 120 |
| 13:01:45–13:03:15 | 3840×2160 YUY2 | SR/NR/FG are all off, 60→30 on | 53.10 | 26 | 26 |
| 13:13–13:19:20 | 3840×2160 YUY2 | SR/NR/FG are all off, 60→30 | 53.10 | 53 | 53 |

The record of stable 60fps is 1080p input, which cannot be called 4K60 on this machine. The old log is also about 53fps for a long time on October 24th, which shows that it is not an accidental drop due to a certain setting switch on October 26th.

### About 26 frames in is explicitly setting the behavior

Current log line 23389: revision21 `requested60To30=true active=true`; Line 25670: revision31 is still true. Lines 26271–26272 simultaneously record callback 53.11, completion 26, submission 26, and GPU NR/FG are all 0. Half of 53 is about 26.5, which is consistent with active frame extraction. When 2X frame generation is turned on, the same input can be represented by approximately 26 original frames and 53 submitted frames. The logs prove that this setting is in effect and cannot be inferred that the user left it on at all times of the complaint.

### About 53 frames occur in the capture delivery session before enhancement

Current log 29303 lines connect 3840×2160, nominal60, upstream subtype `0x32595559`(YUY2); 29313 line picture is `sr=0 nr=0 fg=0 nvof=0`. Lines 36903–36905: callback 53.11, original frame 53, submission 53, GPU ready P95 0.248ms, scheduling wait 0, slotWaits0; line 36904 deduplicates observed54/kept54/repeats0. This sampling period was not de-halved, and there was no evidence of undercomputation of NR/FG.

The 36920-line frame callback interval is 18.817ms, while the PTS step is 16.672ms and the statement duration is 16.667ms. The median callback FPS of the last 378 second-level records is 53.10; the median arrivalDelta of the 168 sampled callbacks is 18.831ms, which is approximately equal to 53.1fps. This entry is measured before processing the graph, but it still belongs to Veyra/DirectShow interaction. This cannot be used to rule out the capture reception implementation of this software based on this alone.

The callback will copy/convert the original image synchronously,`entryToLockMs`It also includes copying the work done before and cannot be treated as a pure mutex wait. final section `entryToCopiedMs`The sampling median is 1.938ms, the early period is 0.768ms, and both callback periods are about 53fps; 1.938ms cannot be directly regarded as all the root causes found. Compare code `src/source/CaptureCardSource.cpp` SampleCB and metrics, the latter calculates callbackFps based on the actual callback arrival time, without filling in the declared 60fps.

### Other findings and evidence boundaries

- The GPU is RTX5090D and the dedicated video memory is about 32GB. At 4K NR, the median P95 reading in the NR stage is about 8.12ms. It is still about 53 after turning off all enhancements, so the main limitation during these periods is not NR performance.
- YUY2 has 16,588,800 bytes per frame, and the original pixel load at 60fps is approximately 995.3MB/s (7.96Gb/s, excluding bus protocol overhead). USB link/shared controller/driver delivery is worth checking; the logs do not have actual USB negotiation speeds, topologies, cables, or other application comparisons, and cannot be used to declare insufficient bandwidth, nor to require the purchase of hardware based on this.
- Driver refused to reduce buffer: requested 3, actual 10. The timestamp age occasionally reaches several seconds, and increases as the actual callback rate is slower than the PTS; this diagnostic value cannot be directly regarded as proof of real screen delay or "10 buffers are backlogged for several seconds".
- There was a DirectShow disconnection/reconnection, and there was also a brief stutter and MJPEG decoding underspeed period. All instantaneous low frames cannot be attributed to 60 → 30. 1440p60 inputs a callback of 60 and completes about 57. There is also an independent processing side underspeed.
- After de-restarting, static/duplicate content has a record of actively reducing the number of processing times; the final stable dynamic 4K segment has no obvious de-duplication, and 53 cannot be attributed to de-duplication.
- The original log only confirms the USB device VID_0BDA/PID_0911, without a friendly model string; "Same model as the user" comes from the user's statement, and the model/firmware has not been independently verified.`2.0.0 data directory`It is a copy of the data directory and cannot be used to identify the actual software version; no verifiable EXE version/submission has been obtained in the package.

## Next minimal verification

1. Turn off 60→30, deduplication, all enhancements and frame generation on the external user machine, use a clear motion 60fps signal, select 3840×2160 YUY2 60, and run Veyra alone to record callback FPS.
2. Exit Veyra and run another capture software with exactly the same input, YUY2, resolution and frame rate. You cannot use the default MJPEG or 1080p as a comparison. Check the actual delivered frame number/time or recording timestamp, don't just look at "60" in the device settings.
3. If both are about 53, check the host USB negotiation/controller sharing, cable, capture driver and card firmware first; if only Veyra is about 53, continue to check callback synchronization copy/conversion, DirectShow image delivery and buffer negotiation. If the format list does provide native NV12, then compare NV12. It cannot be assumed that the device must provide it.

## Original evidence and recalculation

- ZIP SHA256: `f9c486fbb344161db1d3b7ad536f1404a07c9de4267fa388e1c195eb747d9caa`. 
- Original files and safe extraction:`E:/项目/Veyra/archives/field-capture-4k60-20261026/`; 2 logs, a total of 149746 lines. Only the log is extracted and the output path and size are checked; the contents of the package are not executed.
- Recalculation command:`python E:/项目/Veyra/reports/field-capture-4k60-20261026/analyze.py`. 
- statistics:`E:/项目/Veyra/reports/field-capture-4k60-20261026/analysis.json`; Excerpt with original line number: same directory`evidence.txt`. 
- The command completed successfully. There are no product changes this time, and no build/performance acceptance will be run; there will be no real card reproduction or another software A/B, and no declaration of root cause repair or 4K60 acceptance passing.
