# Xbox Streaming (Unofficial) Execution Log

branch `codex/xbox-20261001`(from `codex/moonlight-20261001` Out now, the beta package comes with both PC streaming and Xbox). User 2026-10-01 decision: Use Greenlight’s solution, log in directly with an Xbox/Microsoft account, and accept the account risks.

**How to do it**: According to the Greenlight (MIT) protocol, native C++ implementation, without embedding the browser.
- Login: Microsoft device code (a code is displayed on the screen, and the user logs in with his own account at microsoft.com/link; the software does not touch the password), borrowing the client identity of the xbox.com web version `1f907974-…`, the same as Greenlight’s current approach. followed by Xbox Live User Token → XSTS (gssv) → xhome streaming token; only refresh token is saved, DPAPI encrypted in `%LOCALAPPDATA%/Veyra/xbox`. 
- Session:`/v6/servers/home` list hosts,`/v5/sessions/home/play` Create a session and poll the status,`ReadyToConnect` When transferring tokens using MSAL `/connect`, then exchange SDP and ICE (signaling goes to Microsoft server), and then keep alive every 30 seconds.
- Media: libdatachannel (MPL-2.0) accepts H.264 and Opus; four data channels chat / control / input / message; handshake, authorization, handle binary package, vibration report, key frame request and Greenlight player. The decoding and subsequent processing chain is the same as Moonlight and PS5.
- **Unofficial**: Microsoft can change the agreement or block this client identity at any time.

## Stage

| Stage | content | state |
|---|---|---|
| X1 | Dependencies (libdatachannel, etc. via vcpkg), login, session API, WebRTC sessions and protocols | Completed, offline 72 items passed |
| X2 | Engine source, decoding, audio, handle and vibration | The code is completed, compiled and passed, and has not been connected to a real machine. |
| X3 | Front end: homepage card, Xbox dialog box (login code, host list), statistics | Completed, check with screenshot; no real account logged in |
| X4 | beta 3 has been packaged; user’s own account and host actual test | Waiting for users |

## X1 record

- Dependencies: copy `remoteplay-installed` for `C:/veyra-deps/xbox-installed`, only libdatachannel[srtp] is installed in the copy (the same copy of OpenSSL 3.6.4), and the original tree used by PS5/Moonlight remains unchanged. See version and command `scripts/xbox/dependency-lock.json`. 
- **Environmental issue discovered and fixed**: Native IPv6 loopback (`::1`) UDP is blocked (there is a TUN proxy network card of 198.18.0.1). libjuice uses "localhost" to bind the socket of the wake-up thread, which is resolved into `::1`, the wake-up packet is lost silently, and the ICE check will not start until the 60-second timeout. Use overlay port to patch a line and change it to 127.0.0.1 (`scripts/xbox/vcpkg-overlay/libjuice/ipv4-interrupt.diff`). User machines with proxy/TUN enabled will also have this problem, so this is a product fix, not just a test fix.
- HTTPS uses WinHTTP (system certificate and proxy settings) that comes with Windows, and does not use OpenSSL to manage its own CA.
- Offline verification (`veyra_xbox_tests`, 72 items, stable running 3 times in a row):
  - Protocol: Binary layout of input reports (including reference to the weirdness of the client writing "virtual physics" as big endian), SDL controller to Xbox frame mapping, vibration and server screen size parsing.
  - Session API: Reply with scripted fake service, verify request path/headers/body and parse (204 retry, error details, Teredo address restoration IPv4, as per RFC 4380 example).
  - Login chain: device code, waiting/slowing down, successful saving (no clear text refresh token in the file), retention after restart, streaming token and default area, transfer token, automatic refresh after expiration and saving the rotated refresh token, logging out if the refresh is rejected, Chinese description of XErr.
  - WebRTC: The second local libdatachannel node acts as the host and implements real ICE/DTLS/SCTP/RTP: the names and protocols of the four channels, handshakes and authorizations, client metadata and handle reports byte by byte, fragmented IDR access units restored to Annex-B byte by byte, Opus as is, vibration and screen size callbacks, keyframe requests.
- **UNVERIFIED**: Any interaction with Microsoft servers or a real Xbox. The fake service and local "host" are written according to Greenlight's protocol understanding, and only prove that the client is self-consistent and the local WebRTC link is available.
- Debug switch: environment variables `VEYRA_XBOX_RTC_DEBUG=1` Open the detailed log and candidate address log of libdatachannel (for field troubleshooting).

## X2/X3 records

- `XboxSessionSource`(Engine source): Sign in to streaming service → `play` → Polling status (`ReadyToConnect` Time transfer token) → WebRTC → handshake; H.264 enters shared hardware decoding (failure to fall back to software decoding), wait for key frames/SPS before decoding, and request key frames when decoding errors or backlogs (at most once every 500 ms); the video queue has a maximum of 8 access units, and the oldest is discarded if exceeded (low latency first). Opus Stereo 48 kHz into the same audio session as the capture card. 30 seconds keep-alive; when the session ends, the background thread notifies the server of the end without blocking the engine.
- Handle: Read SDL every 4 ms, changes are sent immediately, and a heartbeat is sent at least every 33 ms (refer to the client's practice); when disconnected, a fully released frame is sent. Vibration stops automatically for the reported duration.
- engine:`openXbox`, in the snapshot `xboxActive`/`xbox`; `isStream` Now includes Xbox; PS5, Moonlight paths remain unchanged.
- Front-end: 6 cards on the homepage (Xbox streaming, marked "Account Login · Experiment"), professional page/node page source menu plus "Xbox Streaming..."; Xbox dialog box: fixed "unofficial" prompt at the top, login (large login code + open microsoft.com/link), console list (model and power status), controller switch; "Continue last" supports Xbox; statistics floating layer supports both PC and Xbox (Ctrl+Alt+Shift+S).
- verify:
  - There is only one no-account check for Microsoft's real services: use the same client identity of the product to request the device login code, and Microsoft will issue the code normally (8 digits, microsoft.com/link, valid for 900 seconds).
  - Screenshot of home page and Xbox dialog box (not logged in):`tests/xbox-20261001/ui-shots-r1`. 
  - Rerunning the Moonlight end-to-end interface check on this build passed (`tests/xbox-20261001/moonlight-regression`). 
  - All unit tests passed (Xbox 72, Moonlight protocol 134, model 42, legacy UI/effects/fixes/preset tests).
- **Unverified (you need to be yourself)**: Log in with a real account, list hosts, real streaming (picture, sound, controller, vibration, delay). There is no out-of-the-box HEVC/high bitrate negotiation: the reference client only negotiates H.264, usually up to 1080p60.

## Beta 3

- `E:/项目/Veyra/test-packages/2.0.0beta3-20261001/`(catalogue and zip, approx. 409 MB), PC streaming + Xbox streaming. In-package player SHA256 `59D449FDA351B522C8E637F95DC5C38B64094B8D4DE660C8709F6B0ED0103630`. illustrate `docs/TEST_PACKAGE_2.0.0beta3.md`(Inside the bag `Test instructions.md`). 
- Launching from the package directory and opening the Xbox dialog did smoke (no errors). Not pushed, not tagged, not merged into main.
