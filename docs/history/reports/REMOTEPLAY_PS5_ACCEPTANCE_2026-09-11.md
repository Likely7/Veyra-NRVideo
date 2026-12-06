# PS5 streaming actual machine acceptance

2026-09-12: Users have confirmed that there are no problems with connection, basic enhancement and this round of repair testing. For current restoration/evidence and uncovered scenes see [Construction Records](REMOTEPLAY_REPAIR_PROGRESS_2026-09-12.md). The PS5 panel supports viewing only and gyroscope calibration; when calibrating, lay the handle flat and return to the player, waiting for 120 stable samples. Only viewing requires reconnection, and there is no commitment to bypass PS5 account occupation rules.

development branch `agent/remoteplay-integration` A native beta version; not the released 0.0.4 portable package.

## Which program to open

Open directly `out/remoteplay/product-repair/veyra.exe`. This directory already has FFmpeg running dependencies and shaders, and NR/SR/FG inherits the existing native running components of the project. Do not drag the exe separately to another directory. You can also use the **Veyra PS5 Beta** shortcut on the desktop, which launches and closes initial NR/SR/FG from a blank screen, making it easier to accept the original stream first.

There is a **PS5** button next to the time information in the bottom column of daily mode; there is also a PS5 entrance on the left side of professional mode.

## First time pairing

1. The computer and PS5 are on the same LAN, and wired connections are preferred. On PS5, go to "Settings → System → Remote Play" to enable remote play.
2. Obtain the 8-digit pairing code from "Associated Device". Veyra clicks on the PS5, enters the console IP, or clicks "Find Console".
3. Enter **PSN Account ID** (numeric ID, or corresponding 8-byte Base64) and pairing code. Account ID is not a PSN nickname; if you are unclear, please refer to [chiaki-ng official configuration instructions](https://streetpea.github.io/chiaki-ng/setup/configuration/#registering-your-playstation) How to get PSN Login / Public Lookup in. This version does not have built-in PSN account login or public network relay. Paired hosts can be selected from the address drop-down box, and deleting the pairing will not stop the current streaming.
4. Select **1080p · 60 fps / H.264 · SDR / 15 Mbps** for the first time, and click "Pair and Save". Click "Connect and Watch" after success.
5. If the console requires a login PIN, fill out a separate login PIN field; it is different from the 8-digit pairing code.
6. Connection status/errors are displayed in the panel; "Disconnect" or player "Stop" ends streaming. Closing the settings panel will preserve playback.

Pairing information is stored in the current Windows user DPAPI encrypted `runtime_local/remoteplay/*.dat`(Compatible with previous single profile `runtime_local/remoteplay-profile.dat`). The same computer connects directly next time; copying the file to another computer/another Windows user does not replace re-pairing. Do not attach this file as a log.

## It is recommended to test in this order

| project | operate | observe |
| --- | --- | --- |
| basic connection | All enhanced, H.264 1080p60, play content with motion and sound | first frame, continuous picture, continuous sound, processing FPS |
| handle | Connect the DualSense via USB and click on the Veyra main window to bring it to the foreground | Buttons, dual joysticks, dual triggers, PS and touchpad clicks; cutting other windows should return to zero. |
| encoding format | After disconnecting, connect H.265, 720p, and 30fps respectively. | No black screen, no wrong display size, normal sound speed |
| Enhance | After passing the basics, turn on NR, super resolution, and 2X frame generation in sequence, and then turn them on in combination | The UI displays real processing/submission indicators; the sound is still played independently when under-speed is enhanced, and there is no backlog of compressed frames. |
| operate | Full screen, window zoom, professional mode, parameter reconstruction, reconnect after stopping | No crashes, history resets correctly, no persistent key presses |
| network recovery | Temporarily disconnect from the network and then restore it, manually reconnect if necessary | Error message/restore request, no infinite cache or no response |
| wake | After PS5 allows standby networking and wake-on-LAN, click "Wake up paired PS5" during standby | It only indicates that the request is sent, wait for the host to start before connecting again. |
| Record | Capturing Veyra using WGC window | There is video, not only UI; capturing rhythm requires actual measurement |

Each time you locate a problem, keep a single scene for no more than 5 minutes. If there is an error, please provide: H264/H265, 720/1080, 30/60, NR/SR/FG status, occurrence operation, and `logs/veyra-app.log`(The machine starts normally). Don't judge actual processing performance solely by target FPS.

## Verified and still unknown

Verified source code construction, offline true H264/H265 decoding, PCM and PTS, frame number wrapping, DPAPI, latest decoded frame mailbox, SDL initialization/defocus neutral, real panel local verification and existing player software gate. Without connecting to PS5, it cannot be claimed that pairing/network/real code stream/actual controller/real sound synchronization has been passed.

This version of Remote Play is **LAN PS5, SDR, 720p/1080p, 30/60fps, FFmpeg software decoding**. Enhancements still follow existing D3D12 graphics. The receiving time is not regarded as the PS5 native PTS: the relative time and audio/video fixed offset are local estimates and need to be calibrated on the actual machine. There's no promise of HDR, public PSN penetration, touchpad coordinates, gyroscope, microphone, or vibration/adaptive trigger backhaul. Rare Chiaki join failures are currently refusing to reuse/isolate the cleanup path, and no real join failure injection is done.
