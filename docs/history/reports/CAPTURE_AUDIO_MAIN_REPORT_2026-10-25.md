# Capture audio card screen troubleshooting and recent feature integration

This round only integrates the local main, and the official release is still 2.1.0; it has not been pushed or released. Construction started from 207555b, #67 was submitted by merge to retain the original history of 6199212; other recent functions retain the original submission. See the exact main/source/package identity `E:/项目/Veyra/reports/capture-audio-main-20261025/` of integration-audit.json, update-package.json and FINAL.json. The main line entrance is still the E disk construction tree, and the old desktop and other working trees are not covered.

## CV710 Logging and Repair Boundaries

There is only veyra-qml.log in RAR, the original SHA256 is 809F6301DFD05977A3E8668728897A3BBF2AC0D05B967DECE770A3F48B834FCD, and it is stored in archives/capture-audio-main-20261025. The log is 3080Ti, AVerMedia U3/CV710, 1080p59.94 YUY2. About 60fps when monitoring is turned off; after enabling the built-in PCM48k/16bit/stereo of the same device, the audio lasts for 299 blocks and the video reception count is 0. The default/system clock cannot be restored after three rotations. The first non-timestamped sample of the audio also causes the host/stream clock to switch and reset; this does not prove that it is blocking the video, nor does it identify average input instability as the cause.

Confirmed source code defect: Two native video delivery callbacks return GetTime's VFW_E_SAMPLE_TIME_NOT_SET directly to the producer as failure. Not setting a timestamp is a legal sample state, and the stream producer may stop subsequent videos after Receive fails. Now only S_OK is returned for this clear status and skipped, no frame is generated, and PTS is not repaired; real errors continue to be returned. A valid start but no stop still retains the real start. Add the missing/recovery logs of the first 3 video Receives and frequency limiters to distinguish between drivers that are never called and samples that are rejected before processing.

This is a reproduced receiving contract error fix, **not the confirmed root cause of CV710 field/original card acceptance passed**. There is no original CV710/3080Ti machine; the next capture-video-delivery/capture-video-time of the original card log can verify this assumption. If there is still no video delivery, do not continue to blindly guess the clock or forcefully modify the driver/buffer. There are no changes to the 10ms audio negotiation, drivers, runtime libraries or models.

Based on: [Microsoft IMediaSample::GetTime](https://learn.microsoft.com/en-us/windows/win32/api/strmif/nf-strmif-imediasample-gettime) Distinguish between VFW_E_SAMPLE_TIME_NOT_SET and VFW_S_NO_STOP_TIME; [libdshowcapture receiving path](https://github.com/obsproject/libdshowcapture/blob/master/source/device.cpp) No user callback is sent to the original data with missing timestamp. This is a contract reference, third-party implementations are not copied.

## Additional corrections to the full-screen exit patch

Completely archive the uncommitted patches, 7 files and hashes of the original main-merge-20261002, and the original tree remains unchanged. The top restore calls the existing toggleFullscreen in full screen, retaining the window/maximized state before entering. Nodes are merged with Esc repeatedly, hidden pages do not grab keys, and professional protected drawing and full-screen Esc are mutually exclusive.

The original patch to be merged is incomplete: only playlistWindow.active disables the main Esc; real testing confirms that hidden playlists may still have active=true. Just adding visible is still not enough to correctly express tool window focus. Finally, the playlist Esc/Delete/Return is placed in its own FocusScope/Keys path. ShortcutOverride prevents the main Esc from grabbing keys; the main full-screen Esc is scheduled uniformly. This simultaneously covers three states: hidden, shown but out of focus, and shown with focus.

## Integrated scope

- Recording lifecycle/sound taken over by Claude, AMD super resolution shutdown fixed.
- Minimalist/professional share 90° screen rotation and presentation/coordinates that adjust with the screen.
- NR manual 25%–100% per layer, save/copy/node/preset compatible.
- fg1 background VRR query, retain budget/alarm/real PTS.
- Video NR exports fixed file and manual percentage, the final output size remains unchanged, the image is completely processed, and AMD budget is retained.
- #67 Process-level System32 NVAPI retention and paired shutdown logs.
- This round of capture has no timestamp preparation sample repair and the above full screen/Esc repair.

Lecram is still suspended; historical branches such as old FSR4/NVIDIA experiments are not mixed in. Cleanup/dependency migration documents are retained with the original submission, and the historical directory will not be deleted again.

## Validation and Limitations

Reuse build/claude-screen-recording-20261022, script build-recording-handoff.py, label 2.1.0-int1, -j2, each build <=900 seconds; all test processes <=300 seconds. All 9 goals passed: capture color/native reception 285 items (real DirectShow allocator/IMediaSample reproduces missing timestamp HRESULT, subsequent timestamp recovery, true errors are still propagated), NVAPI concurrency/module fixation, Repair272, UI384 layout, EffectChain1008 combination, asynchronous display query, NR model full 76% and storage, real WASAPI audio, QtQuick 115 items.

Real engine running: SF performance/old model/original switching are all actually inferred and the graph is saved; NR is turned on and stopped for 157.685ms. The same process is turned on again and NR is turned on and stopped. The NGX Shutdown1 pair is successful. Passed by not pretending to be the original 3090/616.92. After integration, the real worker exports 4K/37%+NVOF again, NR creates 1420x798, HEVC outputs 3840x2160 for a total of 6 frames, and ffprobe fully decodes it.

The native KUHAIMI G50 explicitly requests 2560x1440p60 NV12, and the independent HDMI audio 48k short reception check passes: configure does not start, real frame/52 block audio after Run, producer continues when reader holds frame, mailbox is bounded/Drop reset. This test only takes about 1.2 seconds, including the driver startup period, and prints callbackFps10.003; **You cannot use it to claim that steady-state 60fps or CV710 built-in audio has been restored**. The previous 39 seconds 2K60 frame generation A/B evidence of fg1 is still the evidence submitted before.

computer-use native input: software UI professional F11/Esc, top restore, minimalist exit; GPU D3D11 UI F11/Esc; clearly confirm switching to actual node mode, then test Ctrl+L lock/Esc, maximize window → full screen → Esc to restore. Pause and exit screen retention. Log native-software-final/native-gpu-final/native-gpu-node. The playlist three-state button is covered by the real QML window and the actual focus QWindow event test. There is no fully protected drawing/connection combination, real CV710, HDR/long-term or screen optical delay acceptance, and no guarantee that it will be bug-free.

Failed retention: The first command mistakenly wrote the test target nr_model_policy, Ninja did not start compilation, and corrected it to existing nr_model_settings; the initial full-screen fixture failed to pass QQuickView to the QML Window type, and subsequent QTest buttons and active flags could not represent the real focus, and repeated failures resulted in true retention. The final fixture uses an independent QML Window, waits for QGuiApplication::focusWindow, and sends Qt events to the actual focus window; Windows platform 115 passed. offscreen cannot be used to prove this type of native activation/key ownership. The new test auxiliary class does not enter the product binary. Runtime library 177 SHA entries maintained, credentials/real configuration not copied.

Order:`python -X utf8 -B -I scripts/acceptance/capture-audio-main.py prepare|contracts|quick|gpu`, native launch uses independent mode; the original logs of build/failure/run are all in this task logs. Finally, check the HEAD/status, full-screen original dirty file hash and old refs of 100 other working trees, and merge main with normal fast forward; keep isolated branches and checkpoints without force/push/Release.
