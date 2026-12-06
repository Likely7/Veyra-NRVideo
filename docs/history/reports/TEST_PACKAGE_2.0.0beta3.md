# Veyra 2.0.0 beta 3 (PC streaming + Xbox streaming) test instructions

This package adds **PC streaming** and **Xbox streaming** based on 2.0.0 beta (see the end of the article). PC streaming: Stream the screen of another computer (the host with Sunshine installed) to this computer for playback.
Then leave it to the software's own denoising, super resolution, frame generation and color correction. **This is the first time to connect. I have only done offline testing without a real host.
Testers with two computers please focus on verification. **The rest of the functions are the same as 2.0.0 beta, see the same directory `RELEASE_NOTES.md`. 

The new interface program is `veyra_qml_ui.exe`, the entire folder can be copied to another computer for operation, and the settings and logs are all in this folder.
Host list, settings and pairing identity present for PC streaming `%LOCALAPPDATA%\Veyra\moonlight\`(Identity files are encrypted using Windows DPAPI).

## Preparation (two computers)

1. **Computer being streamed (host)**: Install [Sunshine](https://app.lizardbyte.dev/Sunshine)(This software does not come with it, nor can it be downloaded for you).
   The graphics card needs to be capable of hardware encoding (NVIDIA / AMD / Intel are all acceptable). On the Sunshine webpage (`https://Host IP:47990`), confirm that there is a "Desktop" or game entry.
2. **Playing computer (local machine)**: The two computers are on the same LAN, preferably wired. The host firewall allows Sunshine (handled by default during installation).
3. Open this software → Home page **"PC Streaming"** card (or source menu on the professional/node page → PC Streaming...).

## Test steps

1. The host should automatically appear in the list (if not, fill in its IP in "Manual Add"). The status is "Unpaired".
2. Click "Pair": the software displays a 4-digit PIN; go to the host's Sunshine webpage → **PIN** page, enter this PIN and submit. After success, a game list appears.
3. Select "Desktop" or a game and click "Start Streaming". Start with the default settings (1080p · 60 fps · Auto bitrate · Auto encoding).
4. After connecting: whether the screen appears, whether the sound is normal, whether the keyboard and mouse are effective on the host (the keyboard and mouse will be automatically handed over to the host after connecting), whether the controller is available, and whether the vibration of the controller is returned.
5. When the keyboard and mouse are occupied by the host: **Ctrl+Alt+Shift+Z to release**, click the screen to re-capture, **Ctrl+Alt+Shift+Q to disconnect**, **Ctrl+Alt+Shift+S** to show/hide the statistics floating layer.
6. Open NR / super resolution / frame generation on the professional page to see if the streaming picture can be enhanced normally (frame generation is off by default and can be turned on by you like other video sources).
7. Try again: 4K · 60 fps (the bit rate is adjusted to above 80 Mbps), HEVC, HDR (the host monitor needs to turn on HDR, and the encoding is HEVC or AV1), 5.1 channel, disconnect and then "continue" the same game.
8. Deliberately unplug the network cable in the LAN for a few seconds and then reconnect it to see if an error is reported and whether it can be reconnected (**The reconnection has not been done yet. It is expected that "Connection Interrupted" will be reported, please record the phenomenon**).

## Please focus on recording

- Can it be connected? How many seconds does it take from clicking "Start Streaming" to the screen appearing?
- Latency experience (mouse movement in the screen, key press response); count the milliseconds of each "host/round trip/receiving/queuing/decoding" in the floating layer;
- Whether 4K60 is stable, and whether the number of FEC "unrecovered" packets and dropped frames continues to grow;
- Whether the HDR color is correct (compared with the host screen);
- Any crashes, freezes, screen distortion, or intermittent sound.

## Please include when giving feedback

- Host: graphics card model, Sunshine version, encoder (see Sunshine web page); local machine: graphics card, driver, Windows version;
- `logs\veyra-qml.log`(After a problem occurs, exit the software first and then copy, search `moonlight`); 
- Statistics floating layer screenshot or screen recording.

## Known facts and limitations

- **No streaming verified on real Sunshine**: Connection, picture, sound, input, HDR, 4K60 are all unknown, which is what this test is about.
  Only protocol parsing, pairing, interface flow and input conversion were verified offline.
- The device name is reported to the host as "Veyra"; if a host refuses to pair or displays abnormally in its paired list, please tell me the host software and version.
- Not done: automatic reconnection after disconnection, gyroscope and touchpad, multi-handle, trigger vibration, game cover image, Windows key/Alt+Tab capture (these are still owned by the system).
- Decoding uses hardware (D3D12VA); if it is not supported, it will fall back to software decoding. Software decoding only outputs 8 bits. HDR requires hardware decoding.
- AV1 is only used if you explicitly select it; Auto only chooses between HEVC and H.264.
- "Let host switch to streaming resolution" is off by default: the host maintains its own resolution and the screen is scaled by the host.
- The frame generation optimized kernel and community NR runtime are still experimental components, see the 2.0.0 beta description; they are for internal testing only, please do not share them externally.


---

# Xbox Streaming (unofficial, experimental)

Click **"Xbox Streaming"** on the homepage (or source menu → Xbox Streaming...). What is being streamed is **your own** Xbox console, and the image is also handed over to the software's denoising/super resolution/frame generation/color grading.

**Unofficial**: Connects to Microsoft's streaming services in the same way as open source clients such as Greenlight. It is not affiliated with Microsoft; Microsoft may change it at any time and cause it to become invalid. Account risks are borne by the user (you have confirmed your acceptance).

## Prepare

1. Host: Log in with your account; turn on "Enable Remote Function" in **Settings → Device and Connection → Remote Function**; select "Sleep" (instant start) for the power mode to be woken up remotely.
2. It is best that the local machine and the host are on the same LAN (wired is better). A computer with a proxy/accelerator/TUN turned on is also ok. The software has already solved a connection problem caused by this type of network card; if you still can't connect, try turning off the proxy and trying to connect again.

## step

1. Click "Login": the dialog box displays a login code. Open **microsoft.com/link** on your phone or browser, enter the login code, and log in with your Xbox (Microsoft) account. The software cannot see your password; the login information is encrypted and stored locally, and "log out" will delete it.
2. After logging in, the hosts under the account (model, power status) are automatically listed. Select one and click "Start Streaming". The host will wake up when sleeping, and it may take more than ten seconds.
3. After connecting: picture, sound, controller (the computer controller is regarded as the host controller by default), vibration. Ctrl+Alt+Shift+S Show statistics (round trip, decoding, bit rate, dropped frames).
4. Open NR / super resolution / frame generation on the professional page to see if the picture can be enhanced normally.

## Please record and give feedback

- Whether the login is successful; whether the host can be listed; how many seconds it takes from "Start Streaming" to the screen;
- Picture resolution (the first row of statistics floating layer), bit rate, and latency experience; whether the handle and vibration are normal;
- The original text of any error message, crash, or freeze.
- log:`logs\veyra-qml.log`,search `xbox`. When unable to connect, use environment variables `VEYRA_XBOX_RTC_DEBUG=1` Start it once (detailed network log, including local area network address, you can check it yourself before sending it to me).

## What is known

- **Never tested on real accounts and hosts**: Except for the step "Microsoft can give the login code normally", every step after logging in is the first time to see a real machine. This is exactly what was tested this time.
- Only H.264 is negotiated (refer to client practice), usually up to 1080p60, image quality is not as good as PC streaming.
- Not supported: keyboard and mouse, multi-handle, voice chat, cloud gaming (xCloud).
- Disconnection will not automatically reconnect and you need to restart.
