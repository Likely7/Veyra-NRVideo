# Xbox transport: V1 native and V2 enhanced (Chromium/WebView2)

Xbox home streaming offers two selectable transports (Transport Engine in the Xbox
dialog, persisted; default **V2 enhanced version**):

- **V1 original** - the native libdatachannel session (`XboxSessionSource`):
  in-process WebRTC, Veyra's own NACK/reordering/keyframe recovery, native
  keyboard/mouse reports, and controller-only sessions alongside capture cards
  (`controlOnly`). Slightly lower latency on a clean network.
- **V2 enhanced version** - the same receive stack as the reference clients
  (XStreaming / Greenlight): the forked `xstreaming-player` (MIT) runs inside
  an offscreen WebView2. Chromium's libwebrtc owns NACK, the jitter buffer and
  reordering; an `RTCRtpScriptTransform` exports the reassembled encoded frames
  before decoding. Stronger loss/jitter handling on real home networks.

Both engines share the decoder/audio/enhancement chain, the leased D3D11VA
decode path (`CaptureCompressedDecoder::HardwareMode::D3D11Retained`), and the
streaming profile (1080p HQ tier, public STUN, full Teredo expansion, optional
1080p/1440p stream resolution). The dialog keeps: account, console list,
gamepad forwarding, stream resolution, transport engine, bitrate cap
(0 = console decides), the software-decode compatibility switch, the unified
D3D11VA hardware-decode switch, and an optional custom TURN relay.

## V2 critical implementation note

The encoded transform **must be attached to the transceiver receiver before
`createOffer`/`setLocalDescription`** (see `index.ts` `bind`). A transform set
at `ontrack` (after negotiation) is silently bypassed on real-console SDP —
frames go straight to the decoder and `reader.read()` never resolves
(Chromium bug w3c/webrtc-encoded-transform#314 / chromium 467247265). The
export worker uses `self.postMessage` (no transferred MessagePort).

## What the transport does — and what it does not touch

- Video: the exported H.264 access units are complete Annex-B (4-byte start
  codes; keyframes carry in-band SPS/PPS/IDR — verified on WebView2 142). They
  feed the shared `CaptureCompressedDecoder` (D3D12VA, optional leased D3D11VA
  via `D3D11Retained`, software fallback) with no conversion. Super resolution,
  frame generation and rendering are untouched.
- Audio: complete Opus packets → `opus_decode_float` → `CaptureAudioSession`.
- Signalling: `Account`/`StreamApi` xHome provisioning, SDP/ICE exchange
  (including full Teredo expansion), keepalive with lease renewal, and
  reconnect budget. The player does no signalling; C++ relays offer/answer/ICE
  over WebView2 WebMessages on a dedicated worker (the STA callbacks never
  block).
- Controller: `ControllerState` (including keyboard-to-gamepad `MappedController`
  blending) → the player's InputFrame convention (the exact inverse of
  `gamepadFromController`, Y axis flipped; pinned by
  `veyra_xbox_web_gamepad_tests`). Rumble returns through the same
  `ControllerFeedback` slot. Capture-side controller-only sessions stay on V1
  (`XboxSessionSource`).
- Keyframes: the player's Control channel pulses `videoKeyframeRequested`
  every 5 s as the reference client does; decode recovery additionally sends
  an explicit `{type:'keyframe'}` request through the host.

## Architecture

```
Xbox console ⇄ WebRTC ⇄ Chromium (WebView2, invisible)
                          │ RTCRtpScriptTransform (worker, inline blob)
                          │ complete Annex-B AU / Opus, base64 JSON WebMessage
                          ▼
                     WebView2Host (own STA thread + message pump)
                          │ callbacks (non-blocking; signalling queued to a worker)
                          ▼
                     XboxWebSource : IXboxSource
                          │ shared frame queue / decoder / audio / feedback
                          ▼
                     EngineController → EnhanceGraph (SR/FG) → presenter
```

- `veyra_xbox_web` (`cmake/VeyraXboxWeb.cmake`): `WebView2Host.cpp` + the
  player bundle embedded as a plain byte array at build time
  (`VeyraXboxWebEmbed.cmake`; no Qt runtime dependency). The WebView2 SDK is
  `unofficial-webview2` (static loader — no DLL ships; the Evergreen runtime
  must be installed, standard on Windows 11).
- `XboxWebSource.cpp` lives in `veyra_sources` (it needs the shared decoder).
- `veyra_xbox_protocol` keeps the services (WinHTTP + nlohmann-json) **and**
  the V1 native session (`WebRtcSession.cpp`, `VideoLossRecovery.cpp`), so
  libdatachannel remains a dependency for the selectable V1 engine and
  capture-side controller sessions. V2 adds no libdatachannel usage of its own.
- Build switch: `-DVEYRA_ENABLE_XBOX=ON`.
- Player source: `xstreaming-player/` (MIT fork). Build with `npm run build`,
  stage `dist/assets/veyra-xbox-player.js` into
  `resources/xbox-player/`. Dev override: set `VEYRA_XBOX_PLAYER_JS` to a
  bundle path to load it from disk.
- User data: `%LOCALAPPDATA%/Veyra/xbox-webview2`.
