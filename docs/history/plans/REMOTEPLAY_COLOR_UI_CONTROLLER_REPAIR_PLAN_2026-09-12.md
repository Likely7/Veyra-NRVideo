# PS5 actual machine feedback repair plan (2026-09-12)

## goals and boundaries

Users have tested and confirmed that the LAN connection, USB basic handle and tested NR/SR/FG combination are available, and the subjective latency is better than its capture card; this is not an acceptance of all formats/all abnormal paths. Users in this round are required to investigate and write plans first, without publishing or automatically entering into code construction. The latest requirements upgrade gyroscopes, full touchpads and DualSense effects to game functions that must be processed, replacing the delivery boundary of the old document that "advanced controllers are not within the scope of this round". The user's priority is retained to choose the direction of direct connection of the controller to the PS5, but this does not exempt the computer from necessary input support or falsely claim that coexistence with the same account has been passed.

Baseline 9c683fc, working tree starts clean. This time we will only update the document; we will not stop the current stream, change the PSN account/agent/firewall, or ask for the rental account password. Source code SDK/runtime isolation rules continue; local Git archives of major construction nodes, single test <=300 seconds.

## Identified code issues

### 1. Animations and handles reuse WM_TIMER ID 2 (highest priority)

apps/veyra/ui/AppShell.cpp: 
- Line 139 switchMode is mode animation SetTimer(mainWindow,2,16).
- Line 323 RemotePlay is connected to the handle SetTimer(mainWindow,2,8).
- The handle wp==2 branch in line 355 returns early, and the animation wp==2 branch in line 357 is not reachable in the RemotePlay build; the animation timer may be turned off even when there is no streaming.
- Line 60 endTransition unconditional KillTimer(mainWindow,2). It is called for full screen line 77, WM_SIZE line 286, and DPI update, so these operations will stop handle polling at the same time.
- The redrawing of the status area in line 392 is based on!transition.running; the animation cannot be sampled normally and the refresh will be stopped.

The above is to identify conflicts that can explain the common cause of the user's three related symptoms. The previous round only mentioned "front-end focus judgment" which was incomplete; focus was reserved as a second layer of inspection and could no longer be used as the sole reason. Whether the button background/remnants in the screenshots are all caused by this conflict still requires visual re-testing.

Fix: centralized declaration of non-duplicate Telemetry/Transition/Controller timer IDs; each timer starts/stops independently; endTransition can only clean up the animation; the problem cannot be covered up by resident unbounded polling or full-window high-speed redrawing. Check SetTimer return value. Overrides normal player animation when there is no RemotePlay session, and RemotePlay ON/OFF builds must be compiled.

### 2. PS5 input FPS uses capture card statistics

Line 70 of EngineController.cpp RemotePlay marks capture=true to reuse live scheduling; line 857 still fills in the snapshot from captureStats.callbackFps, etc.; line 390 of AppShell.cpp capture branch directly displays captureFps. RemotePlay has its own source owner and is not connected to the capture card callback count. Entering 0.0 cannot be repaired by redrawing.

Fix: Provide unified but source-clear diagnostic snapshots for different live sources, use real network video AU/decoded frame counts to calculate reception/decoding rates respectively, processing and effective generation continue to use existing GPU completion indicators. The statistics window does not display "Sampling", and the target 60 cannot be used to replace the measurement. Keep the difference between decoded mailbox discarding, scheduling skipping and network loss. Network reception, software processing, and end-to-end latency cannot be confused with one number.

### 3. DualSense currently only supports basic input and does not have complete game functions.

ControllerInput.cpp only reads normal buttons/sticks/triggers and Touchpad buttons; no gyro or accelerometer is enabled/read, no contacts are read. ChiakiBackend.cpp submitController only maps buttons/axes/triggers, and touch and motion remain idle. The event processing default ignores handle feedback and does not send the vibration/trigger/tactile feedback returned by the host to the device. SDL_FlushEvents are not suitable for future implementations that require preserving sensor time series and contact edges.

This is a missing implementation, not that the user USB cable or a certain game does not support it.

## Graying out: known links and hypotheses to be falsified

The real log logs/veyra-app.log is about 17:11–17:13 UTC. The record range=1 assumed=false, matrix=2 assumed=false, transfer=2 assumed=false, that is, Limited/BT709/BT709. RemotePlaySource.cpp first provides fallback, resolveFrameColor overwrites it after decoding, and EnhanceGraph.cpp parses it again. YuvToLinearRgb.hlsl contains 16–235/224 range conversion and BT709 inverse curve; PresentBlit.hlsl selects sRGB output encoding by constant. From this it cannot be asserted that "Limited expansion was forgotten", nor can it be proven that the actual image color is correct.

Check order:
1. Baseline: The same PS5 still dark/grayscale/white UI screen; record H264/H265, Windows HDR/monitor mode, software parameters, first turn off NR/SR/FG. Keep the same codec/resolution/display when comparing chiaki-ng and Veyra to avoid contention between two streaming sessions at the same time. PS5 HDMI output is also affected by TV HDR/game mode and cannot be used as the only pixel benchmark.
2. Audit original AVFrame color fields, format/bitdepth/linesize, upload plane, GPU constants, actual present output format/color space, alpha and compositing path. The log clearly clarifies "code stream signaling" and "fallback assumption"; it locates the first deviation of black level, white level and middle gray level segment by segment.
3. Construct Limited and Full grayscale/color block H264/H265 fixtures to verify black and white endpoints, near black levels, mid-grey, BT601/709 matrix, U/V order and chroma sampling. Check if there is a second range conversion from RGB/YUV420 to uploaded texture.
4. Focus on checking the display intention of BT709 inverse OETF → linear → sRGB encoding. This is not a natural constant transformation and will change the midtone; it is necessary to clarify the contract between video display EOTF (including BT1886/gamma and display environment) and enhanced workspace. After comparing the display results of mature players, we decided to fix it. We cannot directly change the BT709 mark to sRGB globally.
5. Check the swapchain color space and alpha of normal/live broadcast compatible, window/full screen; the video area must be opaque, free and pure black, and should not be mixed with frosted glass/background color.
6. After passing the basics, sequentially NR/SR/FG and combination, check the color consistency and repeated encoding of Parity encode/decode, SR output, FG original frame/generated frame.

Disable Saturation/Blackening/Increase Contrast as default patches. It is necessary to only capture a small number of intermediate frames in isolation diagnosis and store them in the ignored directory; normal playback must not introduce GPU readback or fence wait for each frame. If you repair the public color layer, files, pictures, capture, and export all need to be returned in a targeted manner, and you cannot just repair the PS5.

## Two routes for the handle

### A. Complete DualSense on PC (must do)

- The extended product ControllerState has a clear contact life cycle (two-finger ID/down/move/up) and gyro/accel/orientation with time; the matching unit and coordinate system are defined according to the fixed chiaki controller, and the original value of the sensor cannot be directly inserted into different unit fields.
- Use SDL3 capability detection and sensor enable API; use SDL_GetGamepadTouchpadFinger for contacts, and 0..1 coordinates are mapped and clamped according to the upstream DualSense convention. Clicks and slides are independent, and finger lifts must be sent without randomly rebuilding the contact ID.
- Gyro/accel performs coordinate conversion and static offset calibration, and implements verification sampling dt, fusion, normalization, and reconnection reset according to the upstream motion/orientation; it does not do "gyro simulation right joystick" to pretend to be native action input.
- The owner thread maintains the sequence of protocol calls; the UI input/private input owner only publishes controlled snapshots or bounded events. GPU underspeed cannot block control. Necessary events must not be unconditionally eaten by FlushEvents.
- Host feedback classification access: normal rumble, adaptive trigger effect, DualSense delicate touch. Normal SDL rumble is not full haptics. Check the fixed upstream Windows implementation, SDL3 interface/HID report and tactile audio endpoint, and then select the reuse and adaptation method; USB is first, Bluetooth is listed separately for capabilities and tests, and equivalence is not automatically promised.
- Enables independent restricted feedback queues and device matching; cannot mix tactile PCM into user speakers. Clear the keys/contacts/vibrations/triggers, anti-jamming keys and residual resistance when the device is pulled out, stopped, out of focus/control released; clear the out of focus strategy and window ownership, and prohibit full-screen misjudgments.
- At least one touchpad sliding/two-finger use case, a gyro action game, and a tactile/adaptive trigger use case were measured; the game content is operated by the user, and count increment cannot be used to replace the real effect.

### B. The controller is directly connected to PS5 and Veyra only receives audio/video (first verify user preference)

Added "Computer controller control/viewing only" clear option; viewing only turns off computer device takeover and valid input forwarding, releases the pressed input before switching, but keeps the protocol required to keep alive. It cannot be claimed that there is a universal "video-only bypass account occupation" protocol switch.

First verify the coexistence of streaming with the same account and local controller; if the host system does not allow it, then list the independent streaming account/local game account plan and actual restrictions, and operate after the user chooses. It cannot be promised that the rental account can be realized without any account conditions, authorization will not be changed, and login will not be taken over. If the direct connection solution is successful, the haptics/touchpad/gyroscope will be handled natively by PS5; it is still necessary to verify whether game input, audio/video, pause/reconnect and account switching will stop streaming.

## Phased implementation and acceptance

| node | Work | Must verify | Local Git node |
| --- | --- | --- | --- |
| 1 | Detach timer, repair PS5 diagnosis, mode redraw and full screen control | 20 consecutive daily/professional switches, 20 full-screen/window switches; resize/DPI/minimize recovery; timers do not stop each other, statistics window updates, original player animation does not roll back; actual USB input continues | UI/input lifecycle |
| 2 | Color evidence capture with minimal root cause remediation | There are benchmarks for black and white grayscale and color block errors; comparison with the same code stream; no enhancement and separation of enhancements; does not affect other sources and exports | color correctness |
| 3 | gyro + two-finger touch for complete link, viewing verification only | Data direction/unit/edge/disconnect release test, available in actual games; only watch to see if it is feasible and record it truthfully | full input |
| 4 | Vibration, triggers, haptics and USB/Bluetooth capabilities | True device feedback, correct device routing, no mixing of speakers, no blocking of sound and video; unplug and reconnect and stop clearing | controller feedback |
| 5 | Comprehensive recovery and documentation | User enhanced combination, UI operation, network interruption, sleep wake-up and reconnection; user's actual machine confirmation one by one | local acceptance |

Each offline test takes <=300 seconds, and the typical UI short test is 30-60 seconds; color modification-related shader testing, ON/OFF construction and necessary delivery. After success, the entire set of GPU tests will be repeated without any purpose. Log/error codes are required for thread life cycle failures, and silent false success is not allowed. Find the real 192.168.6.232 response evidence for host repair and do not overturn it repeatedly.

## Delivery caliber and follow-up

Completion criteria include the complete handle path of the user's new request, and overall completion cannot be declared with "Basic Connection Successful". The gray image is currently observed by users and there are suspicious curve links, but no root cause conclusion has been obtained; timer conflicts are defects determined by static code. No new device controls/image capture or product modifications are currently being made. Hardware decoding/public network/HDR is not a prerequisite for this round; if the software decoding performance is satisfactory, the color and game functions should be preserved first. The built-in acquisition process for Account ID is reserved for further processing, and a password cannot be required to obtain rental account information.

## 2026-09-12 Execution Conclusion

This program has entered into restoration and completed this round of delivery, not just planning. timer, true rate, PS5 display curve, two-finger/motion input, feedback, calibration and view-only implementation and testing, see [Construction Record](../reports/REMOTEPLAY_REPAIR_PROGRESS_2026-09-12.md). The user feedback is "Okay, I tested it and there is no problem"; the hardware coverage boundary is retained according to the construction record and cannot be extended to the acceptance of all equipment. The words "not yet modified/to be started" in the old paragraph only indicate the time of troubleshooting. Not published.

## Reference and reuse boundaries

- Locally fixed chiaki submitted 0e16950165f06e5c3291537c2eeba6e852be7120's gui/src/streamsession.cpp, controller implementation and lib/include/chiaki/controller.h/session.h. Keep the AGPL/OpenSSL exception and attribution when reusing, and do not copy the Qt window/second set of playback loops.
- https://wiki.libsdl.org/SDL3/SDL_GetGamepadSensorData
- https://wiki.libsdl.org/SDL3/SDL_GetGamepadTouchpadFinger
- https://streetpea.github.io/chiaki-ng/setup/controlling/

Online documents are used for API verification and do not prove that the native device/firmware capabilities have passed. The final code, test commands, logs, failures and remaining boundaries must be synchronized with the WORKLOG and this file.
