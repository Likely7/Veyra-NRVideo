# Veyra 2.0.0 beta 7 test instructions

Based on beta 6, this package incorporates all the fixes from 10-01 to 10-02 and a new export page. The program is still `veyra_qml_ui.exe`, the entire folder can be copied to another computer for operation, and the settings and logs are all in this folder (`logs\veyra-qml.log`). 

## Export page (new)

- On the left is the export queue: you can add multiple files at one time (you can also drag them in), and they will not be exported immediately after being added; you can click on the file to preview, individually set the clip in/out points and the tracks to be retained; you can delete individual items, clear them, and drag them to sort. Click "Start Export" to export one by one in order.
- Encapsulation is optional **MP4/MKV**, video encoding is still H.264/HEVC. Audio tracks and embedded subtitles are **all kept** by default, but can also be manually selected by file.
  - MKV can retain more: ASS style subtitles and fonts, PGS picture subtitles, TrueHD and other audio tracks.
  - When "All" is selected, tracks that cannot fit in the current package will be skipped and noted in the queue (for example, MP4 cannot fit PGS picture subtitles; picture subtitles can only be retained in the entire film during editing); manually selected tracks that cannot fit will report an error directly and will not be quietly discarded. When all audio tracks are skipped, it will prompt "The exported video will have no sound."
- After canceling the export, you can start it again directly (originally, an error will be reported when exporting again after canceling).
- If the entire batch is successful, a beep will sound, which can be turned off on the export page.
- When the window is small, the export page is divided into three tabs: "File/Preview/Settings", and the settings bar no longer exceeds the window.

## Other modifications

- **Small Plane (RTSS)/Game Plus + XeSS frame generation crash**: The interface is switched to Direct3D 12 for drawing (same as 1.4.4, there is only D3D12 in the process), Removed "use DLSS/FSR instead if they are detected" protection as requested. **The author does not own these two software, You need to test whether it will no longer crash. Please post if it crashes `logs` Dump inside.
- **OBS game capture only captures the interface**: The interface no longer keeps redrawing when it is static.
- **Hover prompt is blocked by the screen**: Fixed (professional page, minimalist/full-screen playback bar).
- **List mode NR master switch**: The switch in the NR card title bar closes/restores all NR layers with one click.
- **Values can be entered manually on the slider**: Double-click the slider (or press Enter after selecting it) to pop up the input box.
- **Multi-layer NR**: The time consumption of the professional page is displayed in rows according to "NR Nth layer".
- **Playback**: Click the screen to pause/continue (double-click to still be in full screen); ← → change to 5 seconds; capture card and streaming can also be paused (stopped at the current screen, the device is not disconnected), and resumed when continued.
- **Minimalist Play Bar**: Dragging the progress bar no longer drags the window; added a "load source" icon (folder); added a hidden button.
- ** Capture card "Device Frame Rate" is not saved after being changed**: Fixed.
- **The capture delay is higher than 1.4.4**: When vertical synchronization is turned on, the display queue is fixed at 1 frame.
- **Frame generation does not work when "original painting/enhanced contrast" is turned on**: This is the design (only real frames can be used for comparison). Now it will prompt and the status shows "Comparing · Frame generation paused". Turn off the comparison and automatically resume.
- **Video memory is used more and more, and finally there are only a few frames left**: The root cause has not been found yet. The new version will automatically recycle and write logs when the video memory increases for no reason (search `vram-watch`). Please post a log when you encounter it; if NVIDIA Smooth Motion is turned on, please try turning off the software first.
- **Load budget turns red**: 4K input super resolution to 8K and then superimpose denoising, one frame will exceed 60 frames (about 17 ms on RTX 5090). When 4K inputs super resolution 8K, it is recommended to turn off denoising, or reduce the super resolution target to 6K / 4K.
- A subtitle/audio track button is added to the professional page; the window can be dragged in the blank space at the top of the page; the mouse is centered on the screen when using multiple screens; the capture card audio monitoring selection will be saved; the N card cannot select FSR4 ML frame generation (only supports AMD RX 9000); the crash with video dragged to the secondary screen with different scaling has been fixed; the reason why the host returns when the Xbox connection fails is displayed.

Detailed records are included in the package. `docs/UI_FIELD_FIXES_2026-10-01.md` and `docs/EXPORT_PAGE_EXECUTION_2026-10-02.md`. 

## Known issues

- When changing the frame generation method, optical flow algorithm and other parameters, the screen freezes for about 1.7 seconds (the sound does not stop), which is not a crash.
- Video memory issues, coexistence of small planes and game Plus, and high latency for some GC573 users are all waiting for log confirmation.

---

# Veyra 2.0.0 beta 6 (PC streaming + Xbox streaming + Magewell low latency) test instructions

## Beta 6 modifications (based on beta 5 trial feedback)

- **Minimalist mode play bar**: Press and hold the blank space of the play bar to drag the window.
- **When in full screen, click "Professional Mode" on the top bar**: Now it will exit full screen and enter the professional page (it didn't respond before).
- **Pro mode GPU phase elapsed time bar jumping back and forth (0 / 5.8 / 0 / 5.8) **: Fixed, the bar is now displayed stably.
- **Load budget**: Change to "the proportion of the enhancement chain time taken to one frame" (for example: 30 frames of video with NR on 3.8 ms → 11%). It turns out that what is displayed is whether the output frame rate reaches the standard. It is always 100% without frame drops.
- **Opening the capture card first and then connecting to the PS5 seems to be stuck**: During the connection, the last frame of the capture card is no longer retained, but a black background and "Connecting to PS5" are displayed. The log shows that the PS5 console did not respond for 20 seconds; if it often fails to connect, please send the log.
- **Nothing is opened in minimalist mode**: Click on the screen to pop up the source menu.
- **Vertical screen video/vertical screen window capture, window exceeds the screen**: The height of the window no longer exceeds the screen, and the window becomes narrower when it cannot fit; switching back to the horizontal screen source or leaving the minimalist mode will restore the width.

- **Magewell's low latency is only 20 to 30 frames, the input timeline is abnormal, and the frame generation is unstable**: Low latency is actually started, but the original ordinary capture is still running in the background at the same time, and the two channels of 4K data compete for the capture card bandwidth, and both dropped to about 28 frames.
  Now low-latency will stop normal capture after outgoing frames (when the audio is selected as WASAPI endpoint or no audio is required); low-latency will automatically switch back to normal capture if it stops unexpectedly. **Magewell users please select audio as the WASAPI endpoint of the capture card**, test the frame rate and delay again, and log search `magewell`. 
- **Computers with GamePP installed**: GamePP's frame number display/filter will be injected into this software, resulting in failure to change the window size, the taskbar appearing at the bottom of the full screen, "video initialization failed" after changing settings, and crash during windowing.
  When the software detects it, a prompt will pop up. Please turn off the frame rate display/filter for Veyra in Yugajia, or exit Yugajia.
- **When changing the frame generation method, optical flow algorithm and other parameters, the screen will stop for a second or two (the sound will not stop)**: This is the reconstruction processing chain, which currently takes about 1.7 seconds and has not been optimized yet; it is not a crash.
- **GC573 capture delay**: The new version of the log records how old the frame is when the driver crosses the frame every 10 seconds (search `capture-driver-age`). Please send a log in the same format to GC573 users with high latency and normal latency.

Detailed records are included in the package. `docs/UI_FIELD_FIXES_2026-10-01.md`. 

---

## New in beta 5: Magewell Pro Capture low latency mode

- A new **Mageway Low Latency Mode** switch is added to the "Device" in the capture card dialog box. Only Magewell **Pro Capture (PCIe built-in card)** can be used; the card switches of the USB Capture series and other brands are gray.
- Principle: The capture card starts transmitting to the computer after receiving 64 lines, and the entire frame arrives earlier. Magewell official data: 1080p60 saves about 5 ms, 4K60 saves about 15 ms.
- Usage: Select the Rovi device → select NV12 as the format (YUY2, P010, RGB32 is also acceptable) → turn on the switch → click "Connect and Start". The line below the switch will display "Low latency capture · One frame from the beginning of the card to the complete memory x ms".
- Magewell's runtime library has been placed in the package (`runtime\magewell\LibMWCapture.dll`), there is no need to install an additional SDK; the Magewell driver needs to be installed as usual.
- If the low-latency startup fails, it will automatically return to normal capture, the screen will not be interrupted, and the reason will be written on that line.
- **The author does not have a Melowell card, and this function has never been used on a real card. ** Please ask Pro Capture friends to test: whether the picture can be produced, whether the color is correct, the delay feeling before and after switching, whether the audio/video is synchronized, and whether it is stable for a long time;
  log `logs\veyra-qml.log` search `magewell` Send it to me.

Modifications for beta 4 are shown below.

---


## Modifications of beta 4 relative to beta 3 (based on feedback from dual-machine testing)

- **PC streaming is choppy and the frame rate cannot be improved**: The root cause is that when selecting AV1, single-threaded software decoding is actually being used (25–36 ms per frame, which cannot keep up with 60 frames, and the decoding queue overflows repeatedly).
  Now AV1 / H.264 uses D3D12 hardware decoding, and HEVC uses D3D11 hardware decoding (originally HEVC 4K hardware decoding will fail). Native 150 Mbps test streams 1080p/4K were both stable at 60fps.
- **Bit rate**: Default is 150 Mbps, change to slider in settings, 5-500 Mbps can be adjusted at will. Wired Gigabit can be pulled up to 300–500; wireless stutter can be lowered.
  When the host screen is simple, the actual bit rate will be far lower than the upper limit. This is the normal behavior of the encoder. Statistics overlay (Ctrl+Alt+Shift+S) now displays **actual bitrate** and capture/decode frame rate.
- **Re-pairing is required for the second time, but the connection cannot be made after configuration**: The software takes the host's "not paired" when it is discovered on the LAN seriously (Sunshine always responds to queries without a certificate) seriously. Fixed.
  **Computers that have already encountered this problem**: First delete the old Veyra from the paired list on the Sunshine web page of the host, then delete the host locally and re-pair it, so that it will not be lost again in the future.
- **Occasional crash on exit**: Dump pointing to NVIDIA Reflex unloading nvapi on shutdown, has been changed to no longer unload it. If it still crashes, please continue posting. `veyra-crash-*.dmp`. 
- **Only 52 frames in 1440p after turning on light streaming**: I checked it, it’s not a new bug. NR internal 1440p on RTX 5060 Ti takes about 15 ms alone, and optical flow adds 2.5 ms, exceeding 16.7 ms at 60 frames;
  1.4.4 Optical flow is always run when NR is turned on. It is recommended to use 1080p for NR internal resolution (NR 9 ms + optical flow 2 ms, stable at 60), or replace the optical flow backend with AMD (about 0.5 ms).
- **After playing for a while, it dropped to 10 frames**: Not yet positioned. The log now records video memory usage every second; when it appears again, please note the time, check the video card temperature and frequency, and log concurrently.
- There is a question about **mouse** in the chat screenshot. The picture is too small to see clearly. Please describe it again.

Detailed investigation records are included in the package. `docs/STREAM_FIELD_FIXES_2026-10-01.md`. 

---


This pack (same as beta 3) builds on the 2.0.0 beta by adding **PC streaming** and **Xbox streaming** (see end of article). PC streaming: Stream the screen of another computer (the host with Sunshine installed) to this computer for playback.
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
3. Select "Desktop" or a game and click "Start Streaming". Start with the default settings (1080p · 60 fps · 150 Mbps · Autoencode).
4. After connecting: whether the screen appears, whether the sound is normal, whether the keyboard and mouse are effective on the host (the keyboard and mouse will be automatically handed over to the host after connecting), whether the controller is available, and whether the vibration of the controller is returned.
5. When the keyboard and mouse are occupied by the host: **Ctrl+Alt+Shift+Z to release**, click the screen to re-capture, **Ctrl+Alt+Shift+Q to disconnect**, **Ctrl+Alt+Shift+S** to show/hide the statistics floating layer.
6. Open NR / super resolution / frame generation on the professional page to see if the streaming picture can be enhanced normally (frame generation is off by default and can be turned on by you like other video sources).
7. Try again: 4K · 60 fps, HEVC, AV1, HDR (the host monitor needs to turn on HDR, and select HEVC or AV1 for encoding), 5.1 channel, disconnect and then "continue" the same game.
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
- Hardware is used for decoding (AV1/H.264 uses D3D12VA, HEVC uses D3D11VA); when the graphics card does not support the encoding, it automatically returns to software decoding, but software decoding cannot keep up with 60 frames at high bit rates and only outputs 8 bits. HDR requires hardware decoding.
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
