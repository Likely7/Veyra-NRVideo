# PS5 controller control (capture card screen + remote play only transmits the controller) implementation record 2026-10-14 (Claude)

See [PS5_CAPTURE_CONTROL_QML_PLAN_2026-10-14.md for the plan](../plans/PS5_CAPTURE_CONTROL_QML_PLAN_2026-10-14.md). The user’s decision: "Let’s start with plan A!".
There is no reply to the other two pending items, so follow the recommendations in the plan:

- "Also forward handles in the background" is off by default;
- continue to do `claude/fg-gpu-home-20261014` , submissions are grouped individually and can be picked out when needed.

The evidence is `logs/claude-fg-gpu-home-20261014/`. 

## usage

1. Pair it once in "PS5 Streaming" (if you have already paired it, you can skip it).
2. Open the "capture card" and open "Control PS5 with Remote Play" in the "PS5 Controller Control" section.
   - PS5 console: shares pairing and current selection with "PS5 Streaming";
   - The handle is also forwarded in the background: it is recommended to turn it on when streaming again;
   - Controller: Whoever presses the button uses it, and displays the current controller name and whether there is a gyroscope;
   - Login PIN: Only appears when requested by PS5.
3. Click "Connect and Start": Capture card draws pictures, connects to PS5 at the same time, and only transfers the controller.
   - Dial switch in capture: Connect or disconnect PS5 immediately without reconnecting capture card;
   - Change the capture format and reconnect, and automatically reconnect if the signal is disconnected: PS5 controller control is continuous;
   - "Disconnect": both stop together;
   - Open File, Screen Capture, PS5 Streaming, PC Streaming, Xbox: PS5 Controller Control Stops First. PS5 only allows one remote play connection at a time, and PS5 streaming will wait for it to shut down before connecting again (up to 10 seconds);
   - After failure, click "Reconnect" or turn the switch off once.
4. Then stream to the handheld device: use Sunshine / Apollo, etc. to push the screen of this computer. The handheld controller is turned into a virtual controller on the computer through the streaming software, and Veyra reads it and forwards it to PS5.
   - Remember to turn on the "audio monitoring" of the capture card so that the streaming software can receive the sound;
   - Only virtual DS4 has a gyroscope and touchpad.

In the PS5 streaming dialog box, a line "Use capture card" is added under "Watch Only", and the button opens the capture card settings.
The homepage "capture card" card displays the "PS5 controller" label when the switch is on.

## accomplish

**Backend (ported from PR #7, fixed as per protocol section 4)**

- `RemotePlayConnectDesc.controlOnly` → `RemotePlaySource::discardMedia_` → `ChiakiBackend::start(..., discardMedia)`. 
- **Return true after the video callback is counted (accept and discard). **
  - PR #7 returns false. read `chiaki-msvc-stage/lib/src/videoreceiver.c`:false will make `frame_index_prev_complete` Stop, every frame from the next frame `stream_connection_send_corrupt_frame`, write two warnings per frame.
- **Audio hangs on the receiver of an empty callback, not without hanging. **
  - The original plan was "No Opus reception". Read before implementing `audioreceiver.c`:No `frame_cb` When the receiver returns before releasing the buffer, every audio frame is leaked.
  - Now that the callback is idle, Chiaki releases the buffer as usual; the Opus decoder is not initialized and no decoding is performed.
- `enable_dualsense = !viewOnly || discardMedia`. 
- `RemotePlaySessionSource` Control dedicated loops:
  - There is no decoder, WASAPI, or progress monitoring thread;
  - The handle is sent every 4 ms, and the high-precision wait timer is used to wait (`Sleep(1)` About 15.6 ms at default timing accuracy);
  - If the number of keep-alive video callbacks increases, the progress will be fed `StreamRecovery`;Session failure (QUIT) will be handled directly as failure without waiting for 30 seconds;
  - Keep login PIN, RP_IN_USE 10/20/40 seconds back off, reconnect prompt ("PS5 controller control interrupted, reconnecting (n/3)...");
  - New `alive()`, `failed()`. 
- Keep-alive archive 720p · 30fps · H.264 · 5 Mbps, only used for this connection, does not write back the paired archive.

**engine**

- `startRemoteControl` / `stopRemoteControl` Posted to a dedicated control thread (last requested), the interface thread never waits for the host.
  - The control thread first closes the old session and then opens a new session;
  - The session object is also retained if the connection fails, and the status brings out the reason.
- `open()`: PS5 controller control will stop when using a non-capture card path; it will not stop when the capture card is reopened.
- `openRemotePlay`: Stop the control first, and wait for the control thread to finish shutting down in the streaming task (up to 10 seconds, the stop key can interrupt).
- `openMoonlight`, `openXbox`, `startExport`: Stop control first.
- Destruction: first notify the control thread to terminate, wait up to 8 seconds after the main thread ends, and end the process according to the existing watchdog exit method after timeout.
- `remotePlayController/Feedback/LoginPin`: If there is a PS5 streaming, it will be streamed, otherwise it will be controlled by the PS5 controller.
- `remoteControlStatus()`: Whether it is starting, whether it is alive, whether it is connected, whether a PIN is required, whether it is reconnecting, failure reason, keep-alive fps;
  `remoteControlRequested()` It is a lightweight query for the 8 ms handle timer.

**handle**

- `ControllerInput::setFollowLastPressed`: Open all handles, whoever presses the button will read.
  - When switching, turn off the vibration and trigger effects and gyroscope of the old controller, and clear the touch and gyroscope status;
  - Only switches when "has focus or allows background";
  - After the current handle is unplugged, another open handle will be read instead;
  - When following is turned off, only the current handle is retained and the behavior is the same as before.
- `Capabilities.name`:Current handle name.
- **Shared controller reference count (old bug fixed by Shunshu)**: PS5 streaming, PC streaming, Xbox and PS5 controller control share a controller reader.
  - It turns out that each source's timer directly `stop()`;When switching sources, the timer of the old source may turn off the handle just opened by the new source.
  - Now every source `acquirePad` / `releasePad`, stops only after the last release; turns on follow only when PS5 controller control is in use.

**Bridges and Interfaces**

- `ps5Control` Attributes: available, switch, background, status (off / starting / connected / pin / recovering / failed / nopair), reason, keep alive fps, controller name, gyroscope.
- `ps5ControlSet("enabled" | "background", bool)`:Preference `ps5CaptureControl` / `ps5ControlBackground`. 
- `ps5ControlRestart()`;Login PIN inherited `ps5SendLoginPin`. 
- Start time:
  - `startCaptureSession` Start when the capture card is opened, parallel to the opening of the capture card;
  - When the PS5 is streaming, it is not started here: the stream still occupies the quota, and will be started by polling after the capture card is displayed;
  - The switch is turned on while the capture card is still open, and is also activated by polling after the picture is drawn;
  - Failed sessions remain "requested" and polling will not reconnect repeatedly.
- When changing consoles (either dialog box), the running PS5 controller controls switch to the new console.
- Only Playing / Paused counts as the capture card is playing: after "disconnect", the capture task is still during disassembly. `running` (Stopping), 
  Polling once connected the PS5 controller control after 35 ms (GUI test found that this has been fixed).
- Test switch (recognize only `VEYRA_TEST_` prefix):
  - `VEYRA_TEST_PS5_CONTROL_HOST`: Use a fake pair to connect to this address, do not read the saved pair at all, and only use 192.0.2.1 for testing (RFC 5737 document address, not routable);
  - `VEYRA_TEST_PS5_CONTROL_STATE`: Only the displayed status is changed, used to intercept the status that cannot be reached when there is no host;
  - `VEYRA_TEST_PS5_CONTROL_ANY_SOURCE`: Any video source being broadcast is treated as a capture card, and the complete start/fail/reconnect/disconnect process can be run without connecting to a capture card.
- Copywriting: Added 38 new Traditional Chinese/English/Japanese translations; conveniently completed the 5 translations left by the latency-min branch to display synchronization status.
  `scripts/i18n/extract.py --check`: Missing 0, Placeholder problem 0.

## test

| project | result | evidence |
|---|---|---|
| All target builds | Passed (70 seconds); no warnings for new code, existing warnings only come from MSVC `<utility>` and FFmpeg header files, the same as the previous build | `build-20261014-222329` |
| Remote Play Boundary Testing | Passed: Illegal host rejected ×3, after failure to control dedicated session `alive=false`, handle queue and defocus clearing | `tests-ps5control/boundarydefault.log` |
| 200 times to control private connections/closes | Pass | `boundary--control-stress.log` |
| Whoever presses the button uses it (two SDL virtual controllers) | Passed: Press B to read B, press A to read A, no switching without focus, unplug A to read B, turn off follow and do not switch. | `boundary--follow.log` |
| Original virtual controller test | Pass | `boundary--virtual.log` |
| UI contract, repair | Passed (384 layout use cases; 259/0) | `tests-ps5control/` |

GUI (`tmp/claude-fg-gpu-home-20261014/ps5c_gui.py`;Every time 192.0.2.1 is set, the real pairing saved by this machine is only read and displayed, not used for connection):

| scene | result | evidence |
|---|---|---|
| Switch off/on, not playing | One line when closed; host (shared pairing), "not connected", background forwarding, handle "-", description after opening | `ps5c-dialog-234905` |
| Open during play → Fail → Reconnect → Disconnect | The session is established 3 ms after the switch (interface threads are not equal); Chiaki connection times out after 5 s, "Stopped" + "Reconnect" button + reason (termination code 2 / error 2002); reconnection displays "Connecting"; after disconnection, it returns to "Not Connected" and no longer automatically reconnects | `ps5c-live-235225`(before repair `ps5c-live-234918` 35 ms after being disconnected and reconnected) |
| PIN required / Connected (forced to show) | PIN row with submit button, "PIN required"; "Connected" green label, background forwarding open | `ps5c-pin-234950`, `ps5c-connected-235004` |
| PS5 streaming dialog | "View only" line below "Screen with capture card" + "capture card settings" | `ps5c-ps5dialog-235326` |
| Home page | Capture card "PS5 Controller" label on the upper right side of the card | `ps5c-home-235337` |
| English | The partition text wraps normally; the button changes to "Pair..." | `ps5c-en-235714`(Second photo) |
| Exit while connecting | The session is canceled (cancelled=true), it takes about 0.26 s from shutdown to process exit, exit code 0 | `ps5c-exit-235457` |

return(`tests-ps5c-235848`, `ps5c-*-23*/00*`): 

- Repair 259/0, UI contract, realtime preview 0 failed;
- Rhythm 4 items (6X playback v-sync, screen XeSS, screen DLSS 4X, lifecycle) all passed;
- `veyra_screen_capture_tests` The same 5 HDR desktop RGB color checks failed (the original code also failed).

Test package r6:`tests/claude-fg-gpu-home-20261014/Veyra-2.0.7-test-r6-NVIDIA`(commit a7d8598,EXE `eeec127d…`, 
receipt `reports/claude-fg-gpu-home-20261014/package-r6.json`). Smoke: Professional/Node two page exit code 0, no QML issues, ~60 fps.

## Not done/to be verified

- There is no real PS5 to test: the actual bit rate of the keep-alive screen, whether HDMI output maintains the original resolution/HDR/120Hz during remote play, controller delay, login PIN, and RP_IN_USE backoff can only be tested by users or feedback providers.
- The real ViGEm virtual controller is not connected to test "whoever presses the button can use it", and the SDL virtual controller is used.
- `LivePresentationTests` The PS5 use case connects to real pairings that have been saved on the unit and is not running.
- DualSense haptic audio is not forwarded when multiple controllers are connected at the same time (original limitation: only one controller is required).
