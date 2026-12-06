# 2026-09-12 Repaired version: Acceptance tomorrow

The automatic regression of the code and the machine has been completed, but has not been pushed or released. The PS5 basic connection and controller have been verified by users before; the new hardware decoding and freeze frame recovery in this round still need to be accepted by the real PS5. The original sporadic freeze has not been reproduced and its root cause cannot be claimed to have been proven or completely eliminated.

## Which version to open

Use desktop `Veyra PS5 beta.lnk`, pointing to this project `out/remoteplay/product-repair/veyra.exe`. The shortcut has removed smoke and disabled enhanced test parameters.

EXE SHA256: `7AA2452E05E6B423DB1C7A4D3D66B9C9D2BFE41262C337B8D70010EBE301E61A`. 

## Recommended test order

1. Open the 4K30 video that reproduced the problem before, native NR+2X. Check Actual Rendering and Request Target to confirm it is no longer locked at 30 for long periods of time. 60 cannot be guaranteed when the hardware really cannot handle it, but the sound should be continuous at double speed; the frame generation should be restored after the load is reduced.
2. Connect the PS5, first use "Auto (prioritize hardware decoding)" and confirm that the status panel actually shows D3D12VA. Compare CPU software decoding; you need to disconnect and reconnect after changing the decoding option.
3. Compare soft hardware decoding colors, test commonly used NR, SR, FG settings, pause, full screen, professional/daily switching, and handle operation of "Soul of Mount Yotei". No need to re-register saved hosts.
4. If the frame freezes again, observe the dead time of reception, decoding, and presentation, and give the recovery logic a few seconds. Keep this project `logs/veyra-app.log`, record the approximate time, parameters, and whether the sound and handle are normal. Do not send pairing credentials or configuration archives.

## How to see the data

- Actual Render: The frame rate of the actual rendered render, as distinguished from the frames where enhancement was completed but expired; not a physical scan measurement of the display.
- Software average latency and P95: the mean and 95% percentile of the same group of samples, it is normal for the values to be different. The phase times overlap and cannot be added directly.
- PS5 software latency begins when the full video sample arrives in the app, excluding previous console encoding, network transfers, and screen scans. Network RTT, full end-to-end latency, and FEC success rate are explicitly shown not measured when there is no reliable data.

## Completed and evidence

- File enhancement preprocessing uses bounded double batches to fix the problem that the generated frames always arrive after the deadline; if the speed is low, the frame generation work is first reduced, and then the preview opportunity is skipped according to the real timeline. Audio is not stopped, PCM is not lost, and the export is still fully processed.
- Standalone PS5 reception/decoding progress monitoring, bounded IDR recovery after stalling; true optional D3D12VA hardware decoding, automatic fallback and forced hardware decoding failure prompt.
- The status panel has been rearranged to display the actual rendering, each processing stage, and PS5 data; empty capture cards are no longer counted as PS5 input.
- Final unified gate:`scripts/gates/delivery.ps1 -Root $PWD -BuildDirectory out/remoteplay/product-repair -PlayerExe out/remoteplay/product-repair/veyra.exe`, passed in 45.29 seconds. result:`logs/delivery/82d949d48503403495e10de477ce70d8/result.json`, covering actual NR, NVOF, 4K, playback, picture, NVENC video and audio track export.
- 45 seconds 4K30 native NR+2X: 1284 original frame renderings, 1247 generated frame renderings, 5 generated frame expirations; the final segment is about 59 times/second, and the media time is about double the speed.`logs/ps5-final-native4k-long-runtime.log`. Not every footage or graphics card guarantees 60fps.
- Underspeed and original setting recovery, XeSS audio continuity, 400ms source discontinuity recovery, 240 frame EOF complete emptying, single frame EOF, and 3X regression all passed. evidence:`logs/ps5-final-file-overload2.stdout.log`, `logs/ps5-dynamic-recovery.stdout.log`, `logs/ps5-final-xess-continuity.stdout.log`, `logs/ps5-final-source-gap.stdout.log`, `logs/ps5-final-single-frame-runtime.log`, `logs/ps5-final-fg3-runtime.log`. 
- Native CTest 69/69, file source 23 items, rendering/scheduling/repair/UI/Remote Play boundary test passed. H.264/H.265 true hardware decoding YUV maximum difference for the same fragment is 0; PTS, color metadata, automatic fallback and forced hardware decoding error policies passed.`logs/ps5-final-native-ctest2.log`, `logs/ps5-final-media-source.stdout.log`, `logs/ps5-final-source-hardware.stdout.log`. 
- UI actual drawing screenshots, 20 mode switches, and 20 full-screen passes,`logs/ps5-final-ui-visible.log` directory with the same name. Black images of early hidden windows PrintWindow are not used as verification evidence.

The above hardware decoding verification uses local code streams and produces enhanced images. This round does not reconnect PS5 or capture card, nor does it measure physical audio/video deviation. For complete commands, failure records and implementation instructions, see [Execution Record](PS5_TELEMETRY_SCHEDULER_EXECUTION_2026-09-12.md). 

Git node:`959776f` independent progress;`8aa7200` File scheduling;`7843d21` hardware decoding/statistics/recovery budget;`3405717` hardware decoding failure strategy versus actual UI validation. Source code submissions do not contain SDKs, DLLs, models, or native test media.
