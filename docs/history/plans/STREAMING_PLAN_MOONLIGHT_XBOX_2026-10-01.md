# Moonlight and Xbox streaming access solution (Research + Design, 2026-10-01)

> Status: **Just research and plans, no code has been written, and no host, host account or host device has been connected. ** Information comes from public warehouses and web pages (source at the end of the article). All numbers in third-party blogs are marked with "third-party statement" and are not actual measurements on this machine.
> Readers decide three things: which to do first, how to arrange the pages, and whether to risk their Xbox account. See Section 9.

## 0. Conclusion

| | Moonlight (PC streaming) | Xbox streaming |
|---|---|---|
| Can it be accessed? | **Effective and smooth*. The protocol is mature, the core library is C, GPLv3, and is licensed under the same license as the software | **It can be done, but the risk is high and unstable**. There is no official open protocol, it all relies on community reverse engineering. |
| Host side | The user's computer installs Sunshine (open source, GPLv3) | The Xbox console itself does not need to be installed, but the remote function must be turned on |
| Delay | Third-party LAN statement: 5–15 ms; the software can achieve "directly into the processing chain after decoding" | Go to WebRTC, the delay depends on the implementation, and there is no reliable data |
| video encoding | H.264 / HEVC / AV1, including 10-bit HDR | The current open source implementation only handles H.264 (High profile first) |
| Log in | LAN PIN pairing without touching any account | To log in to a Microsoft account, there is no official third-party login channel. |
| suggestion | **Do it first**, make an appointment for a complete vertical function | **Moonlight will be evaluated after completion**, and a small feasibility verification will be done first. |

The most important product judgment: Most people use capture cards to play consoles, and the capture card path has achieved an internal delay of about 1 ms. The value of Xbox streaming is "no capture card", not "lower latency". The value of Moonlight is more tangible: computer games (including 4K60) are streamed to another computer, and the images enter the existing processing chain of the software, using the same set of effects as the capture card and PS5 streaming.

**Scope description (corrected by user on 2026-10-01): Only the "streaming core" (protocol, decoding, audio, input, host and game selection interface) is connected. NR / SR / frame generation / color correction are the same processing chain as the software currently has. The switches, default values (frame generation is off by default), presets, and delay prompts all use the existing interface. There are no additional presets or switches for streaming. **

## 1. Moonlight/Sunshine Survey

### 1.1 What is it

- **Moonlight** is an open source client of the NVIDIA GameStream protocol; after GameStream was discontinued, the community made an open source host client **Sunshine**, which said that the same set of protocols supports NVIDIA/AMD/Intel encoders.
- Core library **moonlight-common-c**: C implementation of GameStream protocol, **GPL-3.0**; comes with ENet branch (reliable UDP control channel) and nanors (FEC error correction). The README specifically warns that you cannot connect to other ENets in the system, otherwise even the new version of the host will crash.
- Official client **moonlight-qt**: C++/Qt, **GPL-3.0**. The same as the software is Qt, in the directory `app/backend` Has all the logic for pairing, discovery, host lists (`nvhttp.cpp` 19.5 KB, `nvpairingmanager.cpp` 13.6 KB, `computermanager.cpp` 36.5 KB etc.),`app/streaming` It's conversation, audio and video, input.
- Sunshine 2026-05 has a new version (Vulkan encoding, etc.), and there are community branches (such as foundation-sunshine) that enhance HDR and AMD encoding. Compatibility is estimated by "saying the same protocol" and needs to be verified one by one before implementation.

### 1.2 Library interface (read from `Limelight.h`)

- start up:`LiStartConnection(server information, streaming configuration, connection callback, video callback, audio callback, ...)`, synchronous execution, non-thread safety; available `LiInterruptConnection` Interrupt.
- Video callback `submitDecodeUnit` What is given is **Annex-B code stream** (SPS/PPS/VPS/image data buffer chain). Each unit has: frame number, frame type (IDR/P),`frameHostProcessingLatency`(Host processing delay, 0.1 ms units),`receiveTimeUs`, `enqueueTimeUs`, `presentationTimeUs`, RTP timestamps, HDR flags and color spaces. If it cannot be decoded, it returns `DR_NEED_IDR` Request keyframes.
- There is **Pull Mode** (`CAPABILITY_PULL_RENDERER`: `LiWaitForNextVideoFrame` / `LiCompleteVideoFrame`): The rendering thread takes the latest frame by itself, without the need for another layer of queue in the library. Also `CAPABILITY_DIRECT_SUBMIT`(Submit directly in the receiving thread, requiring the callback not to block).
- Encoding format bits: H.264, H.264 4:4:4, HEVC Main / Main10 / 4:4:4, AV1 Main8 / Main10 / 4:4:4.
- Streaming configuration: width and height frame rate, bit rate, packet size, remote or not, audio channel,`supportedVideoFormats`, color space and range, encryption switch.
- Input: mouse relative/absolute, keyboard, up to 16 controllers (Sunshine 15), controller arrival event (with type and ability bits), gyroscope/acceleration, touch, stylus; vibration, trigger, LED, adaptive trigger returned through connection callback.
- statistics:`LiGetEstimatedRttInfo`(round trip time),`LiGetRTPVideoStats` / `LiGetRTPAudioStats`(Packet loss and error correction counts), HDR metadata.
- **Things the library doesn't do**: pairing, host discovery,`/serverinfo` `/launch` `/resume` `/cancel` These HTTP(S) calls. These are in the moonlight-qt backend and require OpenSSL (certificate, RSA, AES).

### 1.3 Delay

- Third-party statement: LAN 5–15 ms (host capture + encoding + network + decoding), compared to Parsec 10–20 ms, and Steam remote play 10–25 ms; hardware decoding can reduce decoding from about 8 ms to about 2 ms. **These are not actual measurements on this machine. **
- Host-side encoding (NVENC/AMF/QSV) takes about a few milliseconds, and network (wired) takes about 1–2 ms. These two pieces of software cannot control it. What the software can manage is: queuing, decoding, uploading, processing chain, and presentation after receiving.

### 1.4 Matching points with software

1. **Decoding can be reused directly**:`CaptureCompressedDecoder` I have used D3D12VA to decode H.264/HEVC/AV1/VP9. If it fails, I fall back to the software; the input is Annex-B. The decoded GPU surface goes directly into the processing chain with no CPU copy.
2. **Session structure has ready-made templates**: for PS5 `RemotePlaySessionSource`(Background thread, telemetry, audio WASAPI, disconnection recovery), the new source class is written accordingly.
3. **Built with ready-made templates**:`VEYRA_ENABLE_REMOTEPLAY` + `cmake/VeyraRemotePlay.cmake`(Fixed version third-party source code + source verification script). The PS5 set already comes with OpenSSL and Opus, and the encryption and audio decoding required by Moonlight are all there.
4. **There are ready-made templates for the handle layer**:`ControllerInput`(SDL3). The current semantics is to press the PS button, and a layer of universal mapping needs to be added.
5. **License**: GPLv3 can be directly ported to GPLv3, and the obligations are the same as before: record the source repository item by item, fixed commits, changes, and write in `THIRD_PARTY_NOTICES.md`. 

## 2. Xbox Research

### 2.1 Official and open source status

- Microsoft has not opened up the Xbox Remote Play protocol. The existing third-party clients are all reverse engineered, and the same set is called xHome (home streaming)/xCloud (cloud gaming).
- Main open source projects:
  - **Greenlight** (unknownskl, MIT, TypeScript, Electron-like desktop programs): wrapper `xbox-xcloud-player`. 
  - **xbox-xcloud-player** (same author,`package.json` Writing MIT, but GitHub did not recognize the LICENSE file; **Confirm with the author before copying the code**): WebRTC client library, dependent on the browser `RTCPeerConnection`. 
  - **Kite** (Rust + Tauri, MIT): Windows client, WebRTC is still in WebView, use Insertable Streams to take out the encoded video and hand it to Rust for recording. Its own technical documentation and README are contradictory (the documentation says no input is made, but the README says it is), so it can only be used as a clue.
  - **XStreaming** (mobile), **blacklight** (Tauri + Svelte), **GreenOvercast**, etc.
- None of these projects are native (non-browser) WebRTC implementations, and all borrow WebRTC from browser engines.

### 2.2 Points of Agreement (from the above project)

1. Login chain: Microsoft OAuth → Xbox Live token → XSTS token (`gssv` Audience) → Request Header `XBL3.0 x=user hash; token`. 
2. Signaling goes to **Microsoft Server** (even on the same LAN):`GET /v2/login/user` column host;`POST /v5/sessions/home/{serverId}/play` Establish a session and return SDP offer;`/sdp` return answer;`/ice` Exchange candidates.
3. Media uses WebRTC (ICE point-to-point or relay): one video, one audio, plus **4 data channels**:`input`(handle/keyboard),`control`, `message`, `chat`. 
4. Video encoding:`xbox-xcloud-player` The encoding preference only handles H.264 (High first, followed by Baseline) plus VP8/VP9, **no HEVC/AV1 processing**. This is just a preference of this library, it does not mean that the host does not support others.
5. Resolution Frame Rate: General description is for home streaming up to 1080p60 (not an actual test for these projects).
6. Host requirements: Turn on the remote function in the settings; select "Instant On" in sleep mode to wake up; use uplink from the external network to about 15 Mbps, and NAT is best open.

### 2.3 Three issues that must be faced squarely

- **No compliance channel for login**. Kite requires each user to register their own application in Azure (log in with device code), and the project does not have a shared client ID; its description does not mention account risks. Another approach is to use the client ID of Microsoft's own app (I have not verified Greenlight's approach). Both are not ideal: the former has a high user threshold, and the latter has account/terms risks. **This is the first hurdle of whether Xbox can do it. **
- **Protocols are subject to change** and are completely beyond our control. Once Microsoft changes it, the functions will break, and there will be no official notification channels.
- **Terms**: Each project only states "Not affiliated with Microsoft, limited to your own account and host, and abides by the Microsoft Service Agreement." There is no legal evaluation, and I won't do either. Products can only be marked with "Experimental Features/Unofficial", and it is your responsibility to decide whether to release it.

## 3. Plan selection

### 3.1 First Moonlight, then Xbox

Reason: Moonlight has low risk, clear benefits, and can be verified in a closed-loop manner; if the two issues of "login + protocol stability" of Xbox are not solved first, no matter how much you do, it may be in vain. Xbox only does a small feasibility verification (Section 8 X0) and passes the project approval.

### 3.2 Don’t refactor the PS5 streaming code all at once

The PS5 path has been stabilized and the streaming type is tied to `RemotePlayConnectDesc` superior. For the new protocol, **write another parallel session source**, copy this pattern first, and then evaluate and extract the public "streaming session" interface after Moonlight is stable. Avoid messing with a proven PS5 for the sake of neatness.

## 4. Moonlight technical design

### 4.1 Modules

```
src/moonlight/
  MoonlightHttp HTTP(S) calls: serverinfo / pair / applist / launch / resume / cancel
  MoonlightPairing PIN pairing, client certificate (ported from moonlight-qt’s nvhttp/nvpairingmanager)
  MoonlightDiscovery mDNS (_nvstream._tcp) + hand-filled IP
  MoonlightSession encapsulates LiStartConnection, callbacks, and statistics
  MoonlightSource implements IFrameSource (like RemotePlaySessionSource)
  MoonlightInput controller/keyboard and mouse → Li* input function
third_party/moonlight-common-c (fixed commit + ENet + nanors, with source verification script)
cmake/VeyraMoonlight.cmake, option VEYRA_ENABLE_MOONLIGHT
```

### 4.2 Data flow and threads

```
Sunshine ──UDP──▶ moonlight-common-c ──Annex-B──▶ Receive thread (not blocking)
   ▲ │ Latest frame mailbox (capacity 1)
   │ Input (ENet) ▼
MoonlightInput ◀── Input thread (≥250 Hz) Decoding thread: D3D12VA (existing decoder)
                                                        │ GPU surface, 0 CPU copies
                                                        ▼
                                           EnhanceGraph (NR/SR/ frame generation, can be turned off)──▶ Presentation
Audio: Opus multi-channel decoding ──▶ WASAPI (10 ms buffering, following capture path experience)
```

### 4.3 Low-latency design (using the experience of these rounds)

1. **Every frame is decoded immediately, dropped frames are placed "after decoding"**. It is cheap to discard the decoded surface; discarding P frames at the code stream layer will interrupt the reference chain and force the host to resend key frames (`DR_NEED_IDR`), a dropped frame becomes an image quality impact.
2. ** dropped frames are not marked with "discontinuous"**. Lessons learned from these rounds of investigation: Marking dropped frames as timeline breakpoints will reset the entire history of NR/frame generation. Only actual decoding errors or stream gaps are considered breakpoints.
3. **Priority to use pull mode** (`LiWaitForNextVideoFrame`), the engine thread gets the latest frame by itself, and there is no more queue in the library.
4. **The "decoding completed" GPU fence directly wakes up the engine thread** (This time the capture path has already done this. It currently only takes effect for physical capture and needs to be expanded to streaming).
5. **Effects are not part of the streaming connection**: The streaming is just a new source, and the decoded picture enters the processing chain in the same way as the capture card and PS5. The processing chain's switches, default values (frame generation is off by default), presets, and delay prompts all follow the existing interface and are not set separately for streaming. The only thing that needs to be ensured for access is that the source does not add additional queuing, and the delay behavior of the processing chain is consistent with the capture card path.
6. **Delayed decomposition panel**: Host processing (given by the library `frameHostProcessingLatency`) + network + receive queuing + decoding + software processing + rendering. This is also the basis for acceptance.

### 4.3.1 Acceptance criteria

The same host, the same resolution frame rate encoding, compared to the official moonlight-qt: **The median of the software "received rendering" is not higher than it + 1 ms (when the processing chain is fully turned off)**. The rationality of this number must be confirmed after actual measurement of S2.

### 4.4 HDR and encoding

- HEVC Main10/AV1 10-bit PQ takes the hardware decoding of the P010 surface, into existing HDR contracts (PS5 `H265Hdr` There are precedents). **The software decoding path currently only outputs 8-bit NV12**, so HDR requires hardware decoding. If hardware decoding fails, it must be clearly prompted, and it is not silently reduced to SDR to pretend to be normal.
- Host HDR status `setHdrMode` callback and `LiGetHdrMetadata`;To check the relationship with Windows HDR switch.
- First do H.264/HEVC, AV1 and HDR and put them on S5.
- **4K60**: `STREAM_CONFIGURATION` Direct transmission of wide and high frame rates, the protocol has no fixed upper limit, and the official Moonlight provides 4K and 60/120 fps options. Whether it can actually run fully depends on the host encoder, network bandwidth and local decoding; the time consuming of local 4K60 HEVC/AV1 hardware decoding has not been measured, and it is actually measured in S2. The overhead of moving a 4K image into the processing chain is the same as a 4K capture card and is not a streaming-specific issue.

### 4.5 Input

- **handle**: SDL3 reading, **independent input thread** (existing `ControllerInput` The SDL call is in the interface thread, and the streaming must be more frequent and stable);`LiSendControllerArrivalEvent` Declaring the ability, the vibration/trigger is returned to the handle by the connection callback. The gyroscope must be explicitly requested by the host.
- **Keyboard and Mouse**: Use Raw Input to read relative to the mouse in capture mode; the video window in the QML window is transparent, and the input is taken from the side of the main window. During capture, the software's own shortcut keys will conflict with the game, so it is agreed that only a set of reserved keys with modifier keys will be retained during capture (follow the Moonlight habit: Ctrl+Alt+Shift+Z to release the mouse, Ctrl+Alt+Shift+Q to exit streaming), F11, Home, Alt, etc. are all handed over to the game; they will be restored after releasing the capture.
- The full-screen "Home Quick Adjustment Panel" is also available during streaming (when releasing capture), which is a unique advantage of the software: adjust NR/SR while playing.

### 4.6 Security and storage

- The client certificate, private key and host key generated by pairing: DPAPI encryption is stored in `%LOCALAPPDATA%\Veyra\moonlight`, the same principle as PS5 credentials; keys, PINs, and certificates must not appear in the logs.
- Only automatically discovered on the LAN; verify the format when manually filling in the address (following the PS5's `validHost` ideas).
- Remote (external network) streaming will not be done yet; the library has `streamingRemotely` switch, left to S6.

### 4.7 Engine Access Point

- `IFrameSource` Direct implementation;`SourceReadStatus::Waiting` Used for "no new frames yet".
- `EngineController::run(..., remoteRequest)` existing `isRemote` The branch is written according to PS5, either expanded to "streaming source", or a parallel branch is added; **Decided after evaluation, no decision will be made during the planning stage**.
- Several capture-related latency optimizations in the engine (fence wake-up, backpressure) are currently only effective for physical capture, and you need to check which ones should take effect for streaming one by one.

## 5. Xbox technical design (only after X0 is passed)

### 5.1 Three approaches

| | A Embedded web page engine + get encoded frame | B native libdatachannel | C native libwebrtc |
|---|---|---|---|
| practice | Use WebView2 / QtWebEngine to run the ready-made JS protocol library, use Insertable Streams to read out the encoded video frames, and throw them to the software's own hardware decoding to prevent the browser from decoding | Use C++17's lightweight WebRTC library to collect RTP, do jitter buffering and keyframe requests by yourself | Use Google's complete WebRTC stack and inject your own decoder |
| advantage | Quickest prototype; protocol details are all in ready-made JS | The delay is the most controllable, the package is small, and it is most suitable for the processing chain. | Jitter buffering, bandwidth estimation, and packet loss recovery are all ready-made |
| shortcoming | One more layer of browser runtime and cross-process transmission; one hop in JS adds uncontrollable delay | Lack of bandwidth estimation and jitter buffering, you have to write it yourself; interoperability with Microsoft servers is unknown; ** License MPL-2.0 (I wrote it from memory, please check before use) ** | Heavy in size and build on Windows |
| judge | Used for feasibility verification of X0 | **First choice for mass production, provided X0 proves interoperability** | B backup in case of failure |

- Ready-made data point (third party): Another open source desktop streaming project takes about 33 ms for browser decoding (about 50 ms total), and the native client in its roadmap is designed to suppress this period. This shows that browser decoding is indeed a major source of delay, and approach A must bypass browser decoding.
- After decoding (hardware decoding → processing chain), it is exactly the same as Moonlight and shares the same set of implementations.

### 5.2 Questions to be answered in X0 feasibility verification (without writing product code)

1. Login: Is there a way to avoid using Microsoft’s first-party client ID, and without requiring ordinary users to register Azure applications themselves? (If not, stop.)
2. Interoperability: Can Plan B (libdatachannel) complete the SDP/ICE/DTLS/SCTP handshake with Microsoft's signaling and WebRTC endpoints and receive video.
3. Encoding: What encoding, resolution, and bit rate are actually negotiated.
4. Latency: The time it takes from receiving the RTP to drawing, compared with approach A.
5. Stable: key frame request, disconnection and reconnection, host wake-up.

**X0 requires your presence**: Use your own Microsoft account and Xbox console, and you will authorize and operate the login; I will not log in for you, and I will not touch the account token.

### 5.3 Input and account storage

- The handle package format is from `xbox-xcloud-player` The input channel code is read (MIT, confirm permission first); it also uses an independent input thread.
- The token is encrypted and saved using DPAPI, and the logs are desensitized; "log out and clear" is provided.

## 6. Front-end solution

### 6.1 General principles

- Use the existing design language of the software:`VPage`, `VCard`, `DLayer` dialog box,`VRow`/`VSelect`/`VSeg`/`VSwitch` set line,`PerfOrbs`; **No new controls** unless necessary (host card and game card are two new components).
- The "settings" before streaming are separated from the "watching" during streaming: settings are done in the page/dialog box; once connected, you will immediately enter the existing playback page (minimalist/professional/node can be used), without creating a new playback interface.
- The wireframe above is a **layout representation**, not the final color matching and size.

### 6.2 Pages and processes

**①Home** (`HomePage.qml`)
- Source cards are now 4 (open video, capture card, PS5 stream, screen capture), 164 px wide in a row. Add two to make six, totaling about 1044 px, which can fit within the 1280 window. The narrow window can be changed to two lines.
- New cards: **PC Streaming** (subtitle displays "N consoles saved" or "Sunshine Console"); **Xbox Streaming** (labeled "Experimental", only displayed after turning on "Experimental Features" in settings).
- Another way: synthesize a "Game Streaming" card, click it and select PS5 / PC / Xbox. The advantage is that the homepage is clean, but the disadvantage is that the existing entrance of PS5 is changed. **The default recommendation is to add a card and leave PS5 untouched**, see Section 9.
- The line "continue from last time" already exists `lastSource`, add `moonlight` Type, click to directly reconnect to the last console and game.

**② PC streaming page** (new page, three columns, corresponding to wireframe 2)
- **Left column host list**: automatic discovery + manual IP. One card per host: name, address, status point (online/unpaired/busy/offline). Operations: pair, delete, refresh.
- **Pairing dialog**: The software generates a 4-digit PIN and displays it, prompting "Go to the pairing page of the host's Sunshine web page (local port 47990) to enter this PIN"; automatically closes if pairing is successful, and gives an actionable reason if it fails.
- **Middle Column Game Grid**: After selecting the host, pull out the game list and display the cover (reusing the existing thumbnail service); the running game is marked with "Running", and the operations include "Continue" and "Exit Game". The first item is always "Desktop".
- **Right column Streaming settings**: Only the core parameters of streaming are displayed - resolution and frame rate (listed gears, including 4K 60), bit rate (default automatic, can be adjusted manually), encoding (automatic / H.264 / HEVC / AV1), HDR, audio channel (stereo / 5.1 / 7.1), handle (button mapping, viewing only). The effect device is not here. After connecting it, use the existing page of the software to adjust it. A main button at the bottom "Start Streaming".
- Settings are saved separately by host.
- When using it for the first time and without a host, the main area displays a three-step guide on "How to install Sunshine" with an official website link; the software is not bundled with Sunshine.

**③ Streaming** (reused playback page, corresponding to wireframe 3)
- **TOP CAPSULE**(`TopDock`) has one more delay capsule when streaming: round trip time, packet loss rate, mouse capture status and release key.
- **Professional/List Mode** has an additional "streaming delay decomposition" in the time-consuming area: host/network/receiving/decoding/software processing, a colored segmented bar plus each millisecond (the values in the wireframe are just for illustration).
- **Control Bar**(`CineBar`) New: Disconnect, exit the game on the console, release the mouse. Disconnecting and exiting are two different actions. The copy should clearly state "the game continues to run after disconnecting".
- The full-screen Home quick adjustment panel is still available.

**④ Added "Streaming" group to the settings page**
Default presets, statistics display default switches, keep keys, clear all pairings and certificates.

**⑤Xbox Dialog** (after X0)
Login status → Host list (including power status, wake button) → Resolution/Bit rate/Controller → Connection. A prompt "Unofficial experimental function, only for your own account and host" is fixed at the top.

### 6.3 Bridge interface (inherited `ps5*` way of writing)

```
veyra.moonlight status object: hosts, active, busy, status, stats
moonlightScan() / moonlightAddHost(addr)
moonlightPair(hostId) → PIN text / result signal
moonlightApps(hostId) → game list
moonlightConnect(hostId, appId, options) / moonlightDisconnect(quitApp)
moonlightSet(key, value) settings are saved by host
moonlightForget(hostId)
```

### 6.4 Testing

- QML component testing (with existing `tst_components.qml` Same path): host card status, pairing dialog process, game grid "running", settings row.
- recorded with `serverinfo` / `applist` XML firmware does network-less unit testing of protocol parsing and pairing.
- Real screenshot inspection (as in these rounds, compare the wireframes screen by page).

## 7. Risks and unknowns

| risk | Influence | deal with |
|---|---|---|
| Sunshine branches have inconsistent extensions to the protocol | Some hosts cannot connect or lack functions. | Take the official Sunshine as the baseline, and make separate compatibility lists for other branches. |
| Input capture conflicts with software shortcut keys | Triggered by mistake or cannot be pressed | Reserve key scheme + respond to software shortcuts only when capturing is released |
| HDR path depends on hardware decoding | Some graphics cards cannot stream HDR | Clear reminder, no silent downgrade |
| D3D12VA HEVC/AV1 support varies by graphics card | Some graphics cards only support H.264 | Choose according to ability and inform |
| How to sign in with Xbox | Maybe the whole thing is shut down | X0 Verify first, if it doesn’t work, don’t do it. |
| Xbox agreement changed by Microsoft | Function fails at any time | Mark the experimental function and state it in the version |
| This machine only has one RTX 5070 | Other graphics cards (decoding, HDR) have not been tested | If it is actually marked "Not Inspected", it will be accepted by the cardholder. |
| I can't authenticate without the user present | Actual streaming, Xbox login | Items explicitly listed as requiring user presence |

## 8. Phased plan

The workload is expressed in relative sizes (S is small, M is medium, and L is large). The specific number of weeks is not written because it depends on the problems encountered in the verification.

### Moonlight

| Stage | content | Delivery and acceptance | need user |
|---|---|---|---|
| **S0** Preparation | Define the scope; fix the submission of moonlight-common-c and moonlight-qt; check each dependent license; write a NOTICES draft; prepare a Sunshine host (it can be a local loopback of your computer) | Decision Checklist Validation; Source Verification Script | **Agree to download and install Sunshine** (The download requires your authorization) |
| **S1** Protocol layer (M) | Ported HTTP/pairing/discovery; firmware single test | Passed all single tests without network; successfully paired with the local Sunshine and listed games | Enter your PIN on the Sunshine web page |
| **S2** Sessions and Screens (L) | Session sources, decoding, audio, telemetry, engine access | When the processing chain is fully closed, delay comparison moonlight-qt (section 4.3.1); delay decomposition log | None (local loopback is sufficient) |
| **S3** Input (M) | Controller, keyboard and mouse capture, key retention, vibration | The controller/keyboard and mouse can be controlled under local loopback; the input thread frequency is measured | You are present to operate the input |
| **S4** Front End (M–L) | Home card, PC streaming page, pairing dialog, settings, streaming UI | QML test passed; screen-by-screen screenshots compared with wireframes | You confirm the layout |
| **S5** Quality (M) | HDR, AV1, 4K60 actual measurement, packet loss and reconnection, sleep recovery, 1 hour stability | All actual measurement records; untested items are listed truthfully | It's better to have a second computer or a different graphics card |
| **S6** optional | External network streaming | — | — |

### Xbox

| Stage | content | determination |
|---|---|---|
| **X0** Feasibility Verification (S–M) | Five questions in Section 5.2; a one-time verification process that does not enter the product | If either of the login scheme and libdatachannel interoperability fails, stop and report truthfully. |
| **X1+** | Native session, input, front end (according to X0 conclusion, front end corresponds to Chapter 6.2 ⑤) | Establish another project |

## 9. Things you need to decide

1. **Order**: Do you agree to do Moonlight first and Xbox only do X0 verification?
2. **Homepage**: Add cards (6, immobile PS5), or combine into a "game streaming" card? My default recommendation is to add cards.
3. **Sunshine**: S0 I want to download and install Sunshine for local loopback testing. Do you agree with my download? (I wouldn’t download it myself.)
4. **Xbox Risk**: Do you accept "unofficial, relying on reverse protocols, and undetermined login methods" as a prerequisite for project establishment? And X0 requires you to operate it with your own account and host. Do you accept it?
5. **license**:`xbox-xcloud-player` The LICENSE file is missing. Did you contact the author to confirm before using the code? (Only required after X0 passes.)

## 10. Source

- moonlight-common-c: https://github.com/moonlight-stream/moonlight-common-c; interface header file `Limelight.h`(Read on 2026-10-01)
- moonlight-qt source code structure: https://github.com/moonlight-stream/moonlight-qt
- Sunshine (LizardByte): https://app.lizardbyte.dev/Sunshine/; community branch foundation-sunshine: https://github.com/AlkaidLab/foundation-sunshine
- Greenlight: https://github.com/unknownskl/greenlight; xbox-xcloud-player: https://github.com/unknownskl/xbox-xcloud-player
- Kite: https://github.com/DRHATL95/kite (including AZURE_SETUP.md, TECHNICAL_DETAILS.md)
- Xbox Remote Play General Instructions (Third Party): https://www.digitalcitizen.life/how-xbox-remote-play-works-and-why-it-feels-different-from-cloud-gaming/
- Comparison of libdatachannel and libWebRTC: https://tensorworks.com.au/blog/a-brief-comparison-of-libdatachannel-and-libwebrtc/
- Delayed splitting of native streaming projects (third party): https://github.com/jrf63/desktop-streaming
- Reference implementation within the software:`src/source/RemotePlaySessionSource.cpp`, `src/remoteplay/ControllerInput.cpp`, `cmake/VeyraRemotePlay.cmake`, `qml/Veyra/HomePage.qml`, `qml/Veyra/DialogHost.qml`(PS5 dialog box)
