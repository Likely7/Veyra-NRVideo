# PS5 Target Mode Construction Progress

## Current conclusion (2026-09-12, node two)

After receiving a request for a live test of "Soul of Mount Yotei", a user responded: "It's okay, I tested it and there was no problem." It is recorded that the actual machine acceptance of this round of users has passed, and it is not inferred that Bluetooth/multi-device/only viewing account coexistence has passed item by item. The to-do list of node one below is the current status; the records of node two at the end of this section take precedence. Not published, not pushed.

Baseline plan submission 325b9e9, tag checkpoint/ps5-full-repair-2026-09-12. User-specified "Soul of Mount Yotei" actual test. The target is still active and has not been published.

## Node one is realized

- AppShell timer independent number 1/2/3: telemetry, animation, handle. endTransition no longer closes the handle; SetTimer failure is logged.
- RemotePlaySessionSource's real AU/decoded count and one-second rate window, the UI displays receiving/decoding respectively, and the window is not full and displays sampling. decoded mailbox coverage is separate from enqueue discarding.
- SDL gyro(rad/s)/accel(g), two-finger ID/position/finger lift; Chiaki orientation tracker is used for posture, finite/time breakpoint check. The current state sampling is still 8ms, and the extremely short contact edges, sensor time series and calibration are to be continued.
- enable_dualsense is enabled, rumble/trigger/motion-reset/raw haptics callbacks are fed back to the input owner via bounded feedback; SDL normal vibration, DualSense trigger report and four-channel haptics are output respectively. 3kHz dual-channel tactile rearrangement to four channels (the first two channels are muted), SDL converts device frequency; only the only handle and the only four-channel Wireless Controller/DualSense endpoint are automatically routed, caching 100ms. Multi-device mapping, Chinese endpoint naming and Bluetooth capabilities still need to be improved.
- A watch-only option is added to the PS5 panel, and reconnection will take effect; the computer device will not be read, no valid input will be sent, and the protocol will be retained. Whether the host account and the local controller can coexist still needs to be verified on the actual machine.
- PS5 independent displayReferred709 intention: retain the code stream BT709 mark, use the ideal black level BT1886 EOTF for linear, and then use the original sRGB presentation. Other sources keep the old behavior by default. Map BT709 to BT1886 according to libplacebo pl_transfer_from_av, and specify EOTF!= OETF: https://raw.githubusercontent.com/haasn/libplacebo/master/src/include/libplacebo/utils/libav_internal.h. The GPU numerical value does not prove that user graying has been completely resolved.

## actual evidence

All logs are in the project logs directory, and a single test should not exceed 300 seconds.

- build-product.cmd: ps5-ui-input-build.log, ps5-full-input-build.log, ps5-controller-test-build.log passed. The first feedback build leaked ControllerFeedback pre-declaration failed; ps5-feedback-build-retry.log passed after completion.
- scripts/remoteplay/test-ui.ps1: 20 real mode animations completed, 20 full-screen switches, two panel switches and local error pairing rejection; ps5-controller-final-ui/. There is no blank UI test pretending to be a real stream.
- run-short-test.ps1, 30 seconds, boundary --virtual: real SDL virtual device two-finger life cycle, sensor unit, defocus zero/rumble release, feedback capacity passed; ps5-controller-virtual.stdout.log. No virtual input is sent to PS5.
- The boundary default and H264/H265 source regression pass: ps5-controller-boundary/source.stdout.log.
- native CTest69/69, 0.48 seconds: ps5-controller-ctest.log.
- Yuy2ColorTests --remote-yuv: Real D3D12 and Presenter read back, Limited/Full multiplied by BT601/709 grayscale/color block, maximum error is 1 8bit code value, present error is 0, 4/4 passes; ps5-color-gpu2.stdout.log. Original YUY2 regression passed: ps5-existing-color-gpu.stdout.log. Read back only in test.
- Delivery passes in 47.45 seconds: logs/delivery/fb3cd22c85c9418ca7c2a37bb43e8e27/result.json, including real NR/NVOF/playback/export.
- exe SHA256: 750548CD479ADD7346E8D4BA683A579F8A843352F0545B48BDE23A618572961E. Since then, only the color test fixture has added color blocks, and the product exe has not changed.
- RemotePlay OFF increment 23 steps passed: ps5-controller-off-build.log; command script out/remoteplay/audit-20260911/build-off-check.cmd.

## Still to be completed

Real game feedback, only viewing host direct connection, USB/Bluetooth unplugging and full effects routing, gyro static offset calibration, touch short edge and sensor event sampling, device capability display, same-origin visual comparison, pause and network recovery. It cannot be claimed that all handle functions are passed on the actual machine. The user has received a test request and needs to open a new beta version for testing; it has not been released.

The UI has been passed but the complete controller still needs the above closure. In subsequent modifications, do not mistakenly mark unaccepted items based on this page. External SDK/runtime is not included in Git.

## Node 2: Input events, calibration and delivery archives

- SDL events retain two-finger down/move/up, 16 bounded contact queues; press/lift within the same UI sample are transmitted in batches. Actions are independent of touch buttons.
- gyro/accel uses SDL event time with batches of up to 16 items; Chiaki skips duplicate timestamps to prevent repeated integration of the same snapshot. Time breakpoint reset posture. The units are still rad/s and g.
- Gyroscope calibration is added to the PS5 panel: timing starts after returning to the player, 120 stable samples are used to estimate the static offset; motion samples are cleared and accumulated, and the original value is retained after a 10-second timeout. Change equipment to clean and calibrate. Ability status shows sensor, touchpad, trigger path, and true haptic endpoint on status; just viewing no longer prompts the computer controller to take effect.
- UI to decode owner no longer only covers the latest ControllerState: 16-item bounded queue retains edge and sensor batches, 4ms sending opportunity, 100ms expiration limit. Out of focus/disconnection uses independent inputActive state to immediately clear the queue action; normal finger raising will not be misjudged as out of focus. If overflow occurs, it will be released first and then the latest status will be sent, and a warning will be recorded.
- Fixed an issue where repeated initialization of the SDL audio subsystem caused the reference count to accumulate when the controller was reconnected.
- The final calibration timeout correction only changes the calibration timing starting point after the user's actual test version; the final binary is automatically returned and does not pretend that the user has retested the binary.

### Actual execution of this node

The command scripts are all in out/remoteplay/audit-20260911 (ignore the directory); the test uses the 30-second single-item upper limit of scripts/run-short-test.ps1.

- build-product.cmd -> logs/ps5-input-accepted-build.log: Success. Previously, LNK1104 occurred in ps5-input-events/queue/calibration-build because the running veyra.exe was locked; after closing the window of the completed test normally, the link was successful and there was no forced kill.
- build-native-source.cmd -> logs/ps5-input-accepted-native-build.log: 20/20; build-off-check.cmd -> logs/ps5-input-accepted-off-build.log: Success.
- boundary default/--virtual -> logs/ps5-input-accepted-boundary.stdout.log, ps5-input-accepted-virtual.stdout.log:exit0. Covers input cross-thread edges, out-of-focus clearing, expiration/capacity, two-finger touch, sensor unit and static calibration, feedback capacity; virtual input does not connect to PS5.
- ctest --test-dir out/remoteplay/audit-20260911/native-source-repair --output-on-failure --timeout 30 -> logs/ps5-input-accepted-ctest.log: 69/69, 0.50 seconds.
- veyra_remoteplay_source_tests (single, reorder.h264, hevc three fixtures) -> logs/ps5-input-accepted-source.stdout.log: exit0.
- scripts/remoteplay/test-ui.ps1 -> logs/ps5-input-accepted-ui: 20 mode animations and 20 full-screen switches, panel switches and invalid pairings were rejected, and the screenshot review layout was normal.
- Final out/remoteplay/product-repair/veyra.exe SHA256: BCF9A2E98BD0E5553FE9A9772FEAC7F4226360A41127B4A573C3B5E4ACF3B86A.
- This node has no color changes/GPU enhancements. Node 1’s real D3D12 color fixture and 47.45 second delivery evidence are still kept separately, and there is no repeated running or impersonation of the current real machine for item-by-item verification.

### Validation boundaries

The user confirmed that there was no problem with this test. This round of repairs is delivered at the end; unreported scenarios will not be listed as passed. Bluetooth complete tactility, multi-controllers and multi-audio endpoints, Chinese endpoint naming, viewing only the same account/second account coexistence, network interruption/sleep recovery and homologous visual quantitative comparison still need to be verified by the corresponding device/scenario. Currently Haptics only automatically selects unique controllers and quadraphonic endpoints with unique matching names; ambiguity does not automatically route and cannot promise multi-device or Bluetooth vs. USB equivalence. The only follow-up priority task: If the user recurs the problem in other connection methods, make corresponding capability adaptation according to the device and log; do not re-change the accepted link, and do not automatically release it.
