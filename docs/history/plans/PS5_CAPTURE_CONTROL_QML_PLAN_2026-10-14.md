# PS5 controller control + capture card screen: 2.0.x adaptation plan 2026-10-14 (Claude)

> Status: **Implemented according to plan A** (User: "Let's start plan A!"), the implementation record can be found in [PS5_CAPTURE_CONTROL_2026-10-14.md](../reports/PS5_CAPTURE_CONTROL_2026-10-14.md). 
> One correction during implementation: Audio cannot be "received without hanging" (Chiaki will leak every audio frame when there is no callback), instead hang the callback. The plan at that time is retained below.

User's original words: "Look at PR7, it can only stream the controller to the computer, and still use the capture card for output. Why do you need this function? Some people want to process the screen on the computer first.
Then stream it to a handheld device or other computer again to play on ps5, so that you can control ps5 games through your computer. However, I don’t know how to design this setting UI better.
You should think about it and see how to adapt it, because this is the ancient version of PR."

## 1. PR #7 Status

- [Likely7/Veyra-NRVideo#7](https://github.com/Likely7/Veyra-NRVideo/pull/7), branch `codex/ps5-capture-control-20260922`, 2026-09-22. 
  - Status OPEN,`CONFLICTING`. 
  - baseline `05998da`(1.4.3), 525 commits behind the current code.
- The changes are divided into two parts:
  - **Interface** (about 2/3): changed to the old Win32 interface `apps/veyra` (`RemotePlayPanel`, `CaptureConfigBlock`, `CapturePanel`, `AppShell`). 
    2.0.x releases the QML interface `veyra_qml_ui`, this part is no longer needed and needs to be redesigned.
  - **Backend** (about 1/3):`RemotePlayConnectDesc.controlOnly`, `ChiakiBackend` discard media,`RemotePlaySessionSource` Control dedicated loop,
    `EngineController` Bypass session.
    - From PR baseline to now (`git diff --stat 05998da HEAD`): 
      - `ChiakiBackend`, `RemotePlaySessionSource`, `ControllerInput`, `ProductBoundaryTests` No changes;
      - `RemotePlaySource.cpp` Only 2 more lines;
      - `EngineController` About 1700 lines changed (Moonlight, Xbox, engine watchdog, etc.), this part needs to be rewritten.
    - The first few can be transplanted directly, but several of them must be modified, see Section 4.
- The PR itself states that "the real PS5 + capture card combination link has not been accepted."

## 2. Two uses, the same link

| use | link |
|---|---|
| A. Original PR: Play next to the computer | PS5 → HDMI → capture card → Veyra (4K/HDR original + enhanced); controller on computer → Veyra → PS5 remote play (only transfer controller) → PS5 |
| B. This time’s requirement: stream to handheld device/other computers | PS5 → capture card → Veyra processing → Sunshine / Apollo, etc. are streamed to the handheld console; handheld controller → virtual controller created by the streaming software on the computer → Veyra → PS5 remote play → PS5 |

B has three more problems than A, none of which are addressed by PR #7:

1. **Focus**: Handles are now forwarded only if Veyra is the foreground window (`ControllerInput::poll(focused)`, sending the empty handle out of focus).
   - When streaming again, the focus may be taken away by the streaming software, notifications or other windows, and the handheld device loses control.
   - A "background also forward" switch is needed.
2. **Multiple Handles**: Now only the first found handle is used (`SDL_GetGamepads` first).
   - When a controller is already plugged into the computer, the virtual controller created by the streaming software will be ignored, and the handheld buttons will not respond.
   - It needs to be "whoever presses the button can use it". Virtual controllers and real Xbox controllers often have the same name in SDL. Selecting by name is unreliable, so no drop-down selection is made.
3. **Sound**: When streaming again, the sound goes to the capture card; if the "audio monitoring" in the capture card dialog box is not turned on, there will be no sound from the handheld device. There should be prompts on the interface.

## 3. Interface solution

### Option A (recommended): Add the "PS5 controller control" section to the capture card dialog box

The image source is still the capture card, and PS5 remote play is only used as a controller channel. This is consistent with the actual structure of the engine: the capture card is the only source of footage, and the PS5 is the bypass.

When closed there is only one line:

- **Control PS5 with Remote Play** (Switch)
  - Note: The picture and sound come from the capture card, and the controller input is sent to the console via PS5 remote play.
  - Purpose: When streaming the processed images to a handheld console or other computers, use the controller there to play PS5.

Open and expand:

- **PS5 Console**: Paired console dropdown (shares the same selection as "PS5 Streaming") + connection status label + "Pair..." button (opens the PS5 dialog).
  If there is no pairing, it will display "Pair once in "PS5 Streaming"" and "Go to pairing".
- **Also forward handles in the background** (switch, default off).
  - Note: It is recommended to turn it on when re-streaming. Veyra will continue to forward even if Veyra is not in the foreground.
  - Risk warning: When you use other programs on this computer after opening it, the controller will also operate the PS5.
- **Handle**: only displayed, no selection allowed. "Whoever presses the button will use it", showing the current controller name and gyroscope/touchpad capabilities.
- **Login PIN**: Only appears when requested by PS5.
- **Status line**: Connected · Keep alive screen 30 fps (discarded upon receipt) / Connecting / Reconnecting (1/3) / Reason for failure.
- **Fixed Notes**:
  - PS5 will still send a 720p 30fps, about 5 Mbps keep-alive screen, and the unit will discard it after receiving it;
  - PS5 only allows one remote play connection at a time;
  - Remember to turn on "Audio Monitoring" above when streaming again.

Behavior:

- Dial the switch in capture to immediately connect or disconnect the PS5 without reconnecting the capture card.
- "Connect and start": The capture card and PS5 control are launched together. The failure to connect to the PS5 does not affect the rendering, only the reason is displayed.
- "Disconnect": Stop both.
- Open files, screen captures, PS5 streaming, PC streaming, Xbox: Stop PS5 control first.
- "Continue the last capture": Restore all captures when the switch is on.
- Capture card PS5 control continues due to format change or signal disconnection and reconnection.

The PS5 streaming dialog box only adds one guide:

- A line "Use capture card for the screen?" with a button "Open capture card settings";
- Note: When the PS5's HDMI is connected to a capture card, you can only use remote play to transfer to the controller, and use the capture card's original picture (can be 4K/HDR) for the screen, which is also convenient for streaming to the handheld device.

The capture card on the home page: displays a small label "PS5 Controller" when the switch is on (optional).

### Solution B: Add "Screen Source" to the PS5 streaming dialog box

Idea for PR #7: Add "Screen Source: PS5 Streaming" at the top of the PS5 dialog box | capture card".

- After selecting "capture card":
  - "Streaming (reconnection takes effect)" group is hidden;
  - Replaced with a one-line capture card summary (device · 1080p60 NV12) and a "capture card settings..." button;
  - Add "the handle is also forwarded in the background".
- "Connect" opens the capture according to the saved capture card settings, and connects to the PS5 control at the same time.

Reasons not recommended:

- The capture card device/format needs to jump to another dialog box to change.
- Disconnect and continue are divided into two dialog boxes.
- The PS5 dialog box, which already has 5 sections, will be longer.
- It's unclear whether the "Continue from last time" on the homepage records "PS5" or "capture card".

PR #7 The method of embedding all capture card settings into the PS5 panel (window 709 → 1100 dip) is easy to embed in QML, but the two dialog boxes together are too long, so it is not recommended.

## 4. Backend transplantation: what should be copied and what must be changed

copy:

- `RemotePlayConnectDesc.controlOnly`, `RemotePlaySource::discardMedia_` → `ChiakiBackend::start(..., discardMedia)`. 
- `enable_dualsense = !viewOnly || discardMedia`: The control mode forces a handle channel.
- `RemotePlaySessionSource` Control dedicated loop:
  - No decoder, no WASAPI;
  - Feed with "number of keepalive video callbacks received" `StreamRecovery`, will not be sentenced to death by 30 seconds of no decoded frames;
  - Retain login PIN, RP_IN_USE 10/20/40 second backoff,`alive_` logo.
- Keep-alive archive 720p · 30fps · H.264 · 5 Mbps, does not write to the paired archive.
- `ProductBoundaryTests::controlOnlyBoundary`, `--control-stress`. 

Must change:

1. **PR's dropped frames method will cause Chiaki to report a "bad frame" to PS5 once every frame** (read `chiaki-msvc-stage/lib/src/videoreceiver.c` confirm).
   - PR lets the video callback return `false` to discard. Chiaki’s take on this:
     - Marked as failure, no reference frame is added;
     - `frame_index_prev_complete` Not moving forward;
     - The next frame will be judged as "missing frame/bad frame" and call `stream_connection_send_corrupt_frame` Send to host;
     - Write 2 more warnings per frame (`upstreamWarnings`, `assemblyErrors` keeps rising).
   - The result is about 30 bad frame reports per second, which may cause the host to replenish keyframes repeatedly and possibly degrade the quality.
   - Change the law:
     - Return after video callback count `true`(Receive it and throw it away), Chiaki maintains reference frames normally and does not send bad frame reports;
     - Audio does not hang on Opus reception (no `chiaki_session_set_audio_sink`), even decoding is omitted;
     - Vibration, adaptive triggers, haptics, and event paths remain unchanged.
2. **PR Close session synchronously on interface thread**:`open()`, `openRemotePlayCapture()`, `stopRemotePlayControl()` directly `retire->close()`. 
   - `close()` You have to wait for Chiaki to stop/join. If the network is not good, the interface will be stuck.
   - Change it to a dedicated control thread in the engine, close the old one and open the new one in order according to "the last request shall prevail", and the interface thread only delivers the request.
   - Wait for this thread to close old sessions before starting PS5 streaming: PS5 only has one remote play slot.
   - There is an upper limit to wait during destruction, and the engine's existing method of exiting the watchdog is used.
3. **PR makes the capture card wait until the PS5 is connected before drawing**.
   - `connect()` only represents `chiaki_session_start` Success, the actual network, pairing, and RP_IN_USE failures all happen asynchronously later, so this "Connect to PS5 first" can't stop anything, but instead makes the screen suffer from the PS5.
   - The two are now independent: the capture card is open as usual, and the PS5 control reports another status.
4. **PR relies on "the capture path strings are the same" to decide to retain the control session**. Changing the format in QML is a new path, which will accidentally kill the control session.
   - Change to explicit management of the bridge layer: when the capture session is there, the control is there; it will not stop until the source is changed or disconnected.
5. **New (no PR)**:
   - `ControllerInput` "Whoever presses the button will use it": open all controllers, switch when receiving a button other than the current controller, and clear the touch/gyro status when switching;
   - Background forwarding: bridge layer `focused || background forwarding` pass to `poll`/`feedback`; 
   - Control state interface `remoteControlStatus()`: Status, keep-alive fps, reconnection, failure reason, whether to require PIN.

## 5. 2.0.x Change List

| layer | document | content |
|---|---|---|
| rear end | `include/veyra/source/RemotePlaySource.h`, `src/source/RemotePlaySource.cpp` | `controlOnly` → `discardMedia_` |
| rear end | `include/veyra/remoteplay/ChiakiBackend.h`, `src/remoteplay/ChiakiBackend.cpp` | `start(..., discardMedia)`: Receive and throw away, do not hang up the audio |
| rear end | `include/veyra/source/RemotePlaySessionSource.h`, `src/source/RemotePlaySessionSource.cpp` | Control dedicated loop,`alive_` |
| engine | `include/veyra/engine/EngineController.h`, `src/engine/EngineController.cpp` | control thread,`startRemoteControl` / `stopRemoteControl` / `remoteControlStatus`, controller and PIN routing, waiting list before streaming |
| Input | `include/veyra/remoteplay/ControllerInput.h`, `src/remoteplay/ControllerInput.cpp` | Whoever presses the button will use the current handle name. |
| bridging | `include/veyra/ui/QmlPlayerBridge.h`, `src/ui/QmlPlayerBridge.cpp` | `ps5Control` Properties, switch methods, preferences `ps5CaptureControl` / `ps5ControlBackground`, capture start/stop and handle timer conditions when starting/stopping and changing sources. |
| interface | `qml/Veyra/DialogHost.qml`(capture card, PS5 two dialog boxes), optional `HomePage.qml` | Partitioning and booting for scenario A |
| copywriting | `i18n/catalog.json` | Simplified Chinese/Traditional Chinese/English/Japanese |
| test | `tests/remoteplay/ProductBoundaryTests.cpp`, UI contract, dialog box screenshot | See section 6 |

Not ported: PR's Win32 interface (`RemotePlayPanel`, `CaptureConfigBlock`, `CapturePanel`, `AppShell`), and two commits unrelated to this feature
(VS2026 IDE startup repair, settings page scroll bar).

## 6. Verification

What this machine can do (software side):

- Control private sessions: rogue host repeatedly connects/closes 200 times without leakage (PR's `--control-stress`); the semantics of the handle queue remain unchanged; out of focus, empty.
- Dropped frames method: Add an entry that is only used in testing, confirm that the video callback returns "received" in drop mode, the count is increased, and it does not enter the decoding queue.
- Engine: Control thread opens/closes/changes host/destructs interface thread without stuck (GUI heartbeat log); waits for the old control session to be closed before starting PS5 streaming.
- Controller: When the machine is connected to a real controller + a virtual controller, press the button to switch the current controller (tested when ViGEm is present; without it, only single controller will be measured without regression).
- Interface: Capture card dialog box on/off/no pairing/requires PIN four status screenshots; PS5 dialog box guide line; UI contract; Chinese, English and Japanese copy length.

Only real machines can confirm (requires user or human feedback testing):

- Whether the HDMI output maintains the original resolution, HDR, and 120Hz during PS5 remote play (prerequisite for PR, no one has tested it yet);
- The actual bit rate of the keep-alive screen and whether the host is stable;
- Controller delay: two types: direct connection to the local controller and via Sunshine virtual controller;
- Login PIN, RP_IN_USE retreat, disconnect and reconnect;
- The vibration and gyroscope of the handheld device when playing through the streaming software (only the virtual DS4 has a gyroscope and touchpad, but the virtual Xbox controller does not).

## 7. Wait for the user’s decision

1. Should I use option A for the interface (capture card plus partition, recommended) or option B (select the screen source in the PS5 dialog box).
2. "Also forward the controller in the background" is off by default (recommended to avoid accidentally operating the PS5 while doing other things on the computer), or on by default when turning on the PS5 controller control.
3. Do it in the current branch `claude/fg-gpu-home-20261014` on a separate branch (e.g. `claude/ps5-capture-control-20261014`, based on main).
