# Moonlight (PC streaming) access execution record

plan:`docs/STREAMING_PLAN_MOONLIGHT_XBOX_2026-10-01.md`. branch `codex/moonlight-20261001`(from `main` `09392c4` out). For scope and authorization, see `AGENTS.md` Article 2026-10-01.

**Boundary (clarified by user 2026-10-01)**: Only the streaming core (protocol, decoding, audio, input, host and game selection interface) is connected. NR / SR / frame generation / color grading follows the same existing processing chain, and the switch and default value (frame generation is originally off by default) are not set separately for streaming. The Moonlight protocol itself supports 4K60, and the actual upper limit depends on the host encoder, network and local decoding.

**Authentication Boundary**: I do not install, connect to Sunshine or any hosts. The "passed" below only refers to offline testing (simulated host, firmware, known answer test); interoperability with the real Sunshine, 4K60, delay, motion picture, controller keyboard and mouse must be verified by testers with dual machines, and it cannot be said to be passed before it is verified.

## Stage

| Stage | content | state |
|---|---|---|
| S0 | Dependency fixed (`scripts/moonlight/dependency-lock.json` + verification script), CMake switches, permission records | Finish |
| S1 | Protocol layer (Qt agnostic): XML, encryption, HTTP(S), host requests, pairing, identity store | Completed, 69 offline tests passed |
| S2 | Conversation source:`LiStartConnection`, video decoding, audio, telemetry, engine access | The code is completed (S2a), only compilation and offline checking have been done, and no host has been connected. |
| S3 | Input: controller, keyboard and mouse capture, reserved keys | The code is completed, the conversion logic has offline testing (130 items), and the host has not been connected; the access interface is in S4 |
| S4 | Front-end: Home page card, PC streaming dialog box, pairing, settings, streaming statistics | Completed (dialog form), verified end-to-end with the fake host, and has not been connected to the real host. |
| S5 | Quality: HDR, AV1, packet loss and reconnection, stability | Not started |

## S0/S1 records

**Dependencies** (all transplanted/used according to GPL-3.0, recorded in `THIRD_PARTY_NOTICES.md`)
- moonlight-common-c `f900dd47…`, including enet `aca87840…`, nanors `b1e3c22c…`;Before building by `verify-moonlight-stage.py` Checksums, commit numbers or undocumented changes will reject the build.
- moonlight-qt `8369d1a0…`: For transplantation reference only. Its own common-c submodule pointer `478e79b9…` Can no longer be obtained from the upstream (`not our ref`), but the moonlight-qt code already uses our fixed version of the new interface (`MODIFIER_EXTENDED`, `LI_CTYPE_STEAM`, `LiSendControllerTouchEvent2`), both are matched.
- The build dependencies come from the existing vcpkg static tree: OpenSSL 3.6.4, Opus; no third-party binaries are added.

**Design Decision**
1. The protocol layer does not require Qt or curl: the existing curl is provided by Chiaki (system TLS does not support client certificates). Directly use OpenSSL to write a very small HTTP(S) client (Winsock non-blocking + deadline + cancellation flag), which can be tested offline, and the engine library remains Qt-independent.
2. Certificate pinning: After the handshake and before any request is issued, the server certificate is compared with the certificate saved during pairing. If it does not match, it will be rejected (`TransportError::Kind::Tls`); refuse to send HTTPS when there is no fixed certificate.
3. `serverinfo` The logic is copied from moonlight-qt: if there is a fixed certificate, HTTPS will be used first, and in case of 401 or TLS failure, it will fall back to HTTP; if it is not paired, only HTTP will be used and the HTTPS port will be taken.
4. Five steps for pairing, press moonlight-qt `NvPairingManager` Migration (salt + PIN → AES-128 key, SHA-256 since generation 7, before SHA-1); failed paths are notified to the host `unpair`;Cancellation will not leave a half-complete pairing.
5. Client identity (RSA-2048 self-signed certificate + private key + unique id) is encrypted with DPAPI and stored in `%LOCALAPPDATA%\Veyra\moonlight\`, atomic writing; private keys are not entered in the log.
6. Device name `Veyra`(moonlight-qt uses historical legacy `roth`) so that Sunshine can recognize it in the list of paired clients. **This is different from the upstream, please pay attention when real machines communicate**; if any host refuses, change it back to constant `kDeviceName`. 
7. The parser is a read-only small XML reader, limited to 1 MB with 32 levels of nesting, supporting only five predefined entities and numeric character references.

**Verification (Offline)**
- `veyra_moonlight_protocol_tests`: 69 items passed, 10 consecutive runs without failure. Coverage: XML parsing and malformed input, entities and empty headers, status codes (including GFE special cases); AES-128 known answers (FIPS-197), SHA-256/SHA-1 known answers, signature verification; identity creation and DPAPI access (no clear text private key in the file, damaged files are rejected); a simulated host (implementing five-step pairing on the host side, TLS two-way certificate, three HTTP framing): pairing successful, error PIN, host busy, cancellation while waiting for PIN, fallback after host forgets pairing, server certificate does not match fixed certificate rejected, startup request parameters (mode, rikey, big-endian int32 of rikeyid, HDR, fps special case of GFE), boxed image, connection rejected.
- Mutation verification: If the signature in step 4 of the pairing is deliberately altered, the test will immediately report 4 failures; all will pass after recovery.
- Build:`veyra_moonlight_protocol` (`/W4 /WX`)and `veyra_moonlight_common_c`(including ENet, nanors) are compiled and passed.
- **The simulated host and the client come from the same protocol understanding**, so it proves that the client is self-consistent and safe from bad data, but does not prove interoperability with the real Sunshine.

**Issues found in the test itself**: On Windows, a rejected connection at the loopback port sometimes takes about 2 seconds to report an error, which may collide with the 2-second timeout and report as Timeout; the corresponding test has accepted Connect and Timeout at the same time.

## S2a logging (session source and engine access)

- `MoonlightSessionSource` (`IFrameSource`): `connect()` Launch/resume first, then `LiStartConnection`, failure will be cleaned up by the library itself; pull rendering (`LiWaitForNextVideoFrame` / `LiCompleteVideoFrame`) is processed by a decoding thread, reusing the capture card's `CaptureCompressedDecoder`(D3D12VA hardware decoding, failure to fall back to software decoding NV12); dropped frames are placed after decoding, and the skipped frames are recorded in the Drop flag of the next frame, which is the same convention as the PS5 source.
- Opus Polyphonic Sutra `CaptureAudioSession`, gain and audio/video synchronization follow the settings of the capture card.
- engine:`openMoonlight()`, `snapshot()` bring `moonlightActive` and `MoonlightStats`; `isStream`(The "real-time source" judgment shared by capture card, PS5, and Moonlight) replaced the original scattered `isCapture || isRemote` Branch, PS5 and capture path behavior unchanged.
- Bit rate and encoding selection (`StreamConfig.h`, pure function, tested): The default code rate table is taken from moonlight-qt, 1080p60=20 Mbps, 4K60=80 Mbps; HDR only provides 10-bit format; AV1 is only automatically provided when hardware decoding is known.
- Build traps (resolved): ① Moonlight target must be placed `CMAKE_MSVC_RUNTIME_LIBRARY`(static CRT) after setting, otherwise when linking with a Qt target `msvcprt`/`libcpmt` Repeated definition; ② with Moonlight `veyra_qml_ui` Link lines exceed response file threshold,`link.exe` Read response file according to ANSI,`E:\Projects` The Qt library path under cannot be opened. Native build `C:eyra-deps\qt-veyra`(directory connection pointing to Qt) as a prefix; this is the local environment and does not enter the warehouse.
- verify:`veyra_moonlight_protocol_tests` 87 adopted; entire `veyra_qml_ui` Link successful;`veyra_qml_data_tests`, `veyra_qml_easing_tests`, `veyra_ui_contract_tests`, `veyra_effect_chain_tests`, `veyra_repair_contract_tests`, `veyra_preset_library_tests` pass.
- **Unverified**: Any real streaming (connection, decoding, audio, HDR, packet loss recovery); the decoding pipeline has not been tested offline yet;`connect()` The engine thread will be blocked until the startup is completed, and the first frame will wait up to 20 seconds; software decoding is only reduced to 8 bits, and HDR requires hardware decoding; handle vibration and input are implemented empty (S3); disconnection and reconnection are not performed (S5).

## S3 records (input)

- Controller: Use the SDL controller read used by PS5 (`ControllerInput`), `moonlight::mapPad` Convert to GameStream frame: map by position (South key = A), invert the joystick Y (SDL down is positive, host up is positive; -32768 does not overflow), trigger 0–255; only sent when the state changes, out of focus or device lost, send all zeros to release. There is only controller No. 1; it sends an arrival event (Xbox type, analog trigger + vibration) before sending for the first time, and the old console can still work if it returns "not supported".
- Rumble: The rumble callback of the host is saved,`takeFeedback()` Leave it to SDL; since the host only notifies on changes, SDL's shock has a duration, and non-zero values are resent every 2 seconds.
- Keyboard and mouse:`moonlight::InputRouter` Convert window messages into host events (Win32 virtual key code is added to 0x8000; Shift/Ctrl/Alt presses the scan code and extended bits; closes the Num Lock keypad navigation key and presses the keypad key to send; character messages and Alt menus are swallowed; long press repetitions are handled by the host itself).`MoonlightInputCapture`(Qt) Use the native event filter to take over before Qt, use the original relative displacement of the mouse, the cursor is hidden and limited to the window, defocus is automatically released and allows the host to release all keys, mouse buttons and handles.
- Reserved keys: Ctrl+Alt+Shift+Z releases capture, +Q ends streaming, +S toggle statistics; these keys are not sent to the host.
- Uncaught: Windows key, Alt+Tab, Ctrl+Alt+Del are still owned by the system (the Moonlight client uses low-level hooks, so we won’t use them here).
- Not included: gyroscope and touchpad, battery status, trigger vibration, handle exit key combination, multi-handle.
- Send everything `libMutex` Check next `streaming`,and `LiStopConnection` There will be no overlap.

## S4 logging (frontend)

- Entrance: The homepage is changed to 5 source cards (narrow window automatically wraps), and a "PC Streaming" card is added; "PC Streaming..." is added to the source menu of the professional page/node page; "Continue last" supports PC streaming.
- **The form is different from the draft**: Make the same dialog box as PS5 and capture card (`DialogHost.qml` of `moonlight`, width 760), instead of a new page; the content is the same: host list (automatic discovery + hand-filled IP, status point, pairing, deletion) → PIN box → Game grid (running mark, exit game) → Streaming core settings (resolution, frame rate, bit rate, encoding, HDR, audio channel, controller, automatic capture of keyboard and mouse, let the host switch resolution, the host will sound at the same time, press host to save). There is no game cover image (text card).
- `MoonlightModel`(Qt, independent small library): All network operations are in the working thread, the interface is not blocked; the host and settings are stored `%LOCALAPPDATA%/Veyra/moonlight/hosts.json`(Only public certificates; private keys in DPAPI-protected `client.identity`). LAN discovery uses Windows’ built-in DNS-SD (`_nvstream._tcp`). If there are other games running on the console, it will not end automatically and the user will be asked to click "Exit Game".
- During streaming: Ctrl+Alt+Shift+S displays the statistical floating layer (resolution/encoding/hardware decoding, host time consumption, round trip, reception, queuing, decoding, FEC and dropped frames, capture status); click on the screen to re-capture the keyboard and mouse; disconnecting does not end the game on the host.
- Verification (offline, fake host):`veyra_moonlight_model_tests` 42 items (adding host, pairing, game list, setting verification and persistence, rejecting another game while running, rejecting HDR and H.264 conflicts, resuming a running game, retaining after restart, host forgetting pairing, deleting); testing found and fixed two real flaws (JSON iterator used two temporary objects, read tags that had been removed after startup).`scripts/moonlight/ui-demo.py` Use the fake host process to drive the real interface: add a host, pair (the PIN displayed on the interface is given to the fake host), game list, change settings, initiate streaming, and finally RTSP is rejected, the interface gives actionable reasons for the failure; the application self-reports `MLTEST_PASS`, step by step screenshots in `tests/moonlight-20261001/ui-demo-r5`. 
- **Unverified**: Real Sunshine interoperability, any real picture/audio/HDR/4K60, actual effect of controller keyboard and mouse, automatic discovery of LAN (only verified to start and stop without crashing),`veyra_qml_quick_tests`(Run not staged).

## Beta package

- 2026-10-01 Build native test package `E:/项目/Veyra/test-packages/2.0.0beta2-moonlight-20261001/`(Directory and zip, approximately 408 MB;`scripts/moonlight/make-beta.py` Generate new player from 2026-09-30 candidate runtime layout; see instructions `docs/TEST_PACKAGE_2.0.0beta2_moonlight.md`). In-package player SHA256 `03C12063F51505C3AD29F406442B0F0A96FF5A50408D51DC300130D79098AC32`. It only started the smoke, but did not connect to the real host; it was not pushed, tagged, or merged into main.

## Next step

S3 input (controller, keyboard and mouse, reserved keys) and S4 frontend (bridge interface, host and application list, pairing dialog, streaming page and settings).
