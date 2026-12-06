# Screen capture frame rate, capture dialogue and subsequent direction (2026-10-27)

Claude, mission `claude-capture-fps-audio-20261027`. branch `claude/capture-fps-audio-20261027` from main `7b0b64b` issue, submit `6376564`(screen capture),`75444b3`(capture audio) and this document. No merge into main, no push, release or packaging. The user's own Veyra is always running, without stopping it and without occupying the capture card. The evidence is `E:/项目/Veyra/reports/claude-capture-fps-audio-20261027`, the log is in `logs/claude-capture-fps-audio-20261027`. 

## 1. Screen capture 60 frames only 55 frames (log 67)

### in conclusion

The reason is in Windows' WGC and has nothing to do with the game and Veyra's processing chain. Starting from Windows 11 24H2, WGC sessions default to 16 ms `MinUpdateInterval`: The synthesized frame less than 16 ms from the previous frame will be discarded directly. On a 165 Hz monitor, the next composite after 16 ms is not until 18.18 ms (3 refresh cycles), so a 60 frame window will only receive 165/3 = 55 frames. This limitation also makes the 120 FPS cap useless. Veyra has never set this property before.

### evidence

- **Log 67**: RTX 5090 D v2, 164.991 Hz, HDR on, no VRR. 6 different window targets, all capped at 55.0 fps receive rate (179 out of 330 statistical windows at exactly 55). The measured frame intervals at reset were all 1, 2, 3 times 18.18 ms, and not once the 12.12 ms that 60 frames should have at 165 Hz. Veyra's own speed limiter does not drop frames in steady state (`dropped` The count remains unchanged).
- **Native Probe**(`scripts/acceptance/wgc-rate-probe.cpp`, 320 Hz HDR, source window strictly 60.00 fps):

  | Minimum update interval | Unoccluded | Occluded (equivalent to game mode) |
  | --- | --- | --- |
  | Default 16 ms | 54.3–55.1 | 52.5–53.9 |
  | 1 ms | 60.2 | 60.3 |
  | 7.333 ms (corrected value) | 60.2 | 60.2 |

  Another comparison is the "60fps capped + in-game v-sync" source, which on its own is only 53.3 fps. This is another reason on one side of the game and has nothing to do with this question.

- **Real program end-to-end**(`scripts/acceptance/screen-capture-rate.py`, private configuration, window mode, no effects):

  | program | 60 Maximum: Receive/Process | 120 cap: receive/process |
  | --- | --- | --- |
  | 2.1.1 Official version | 53.55 / 53.55 | 53.72 / 53.72 |
  | After repair | 60.0 / 60.0 | 59.99 / 59.99 |

### Revise(`src/source/ScreenCaptureSource.cpp`)

1. **SET MINIMUM UPDATE INTERVAL**: Each WGC session (open, freeze window restart, refresh rate change when following monitor) is set to "half the upper limit interval minus 1 ms", with a minimum of 1 ms. On any refresh rate grid, for sources that do not exceed the upper limit, two adjacent compositions are separated by at least half the upper limit interval, so not a single frame is lost. Frames exceeding the upper limit are still removed by the original cumulative limiter. If the system does not have this attribute, no changes will be made.
2. **Relaxed rate limiter tolerance**: Originally only frames that were within 0.5 ms earlier than the deadline were accepted. When the desktop is busy, the composite timestamp is a refresh cycle or two late, and the next frame arrives on time, resulting in a 60-frame window that only processes 58.1 frames under the 60-cap limit. Now accepts frames up to a quarter interval earlier, fixed to 60.0. The cumulative period still ensures that the average frame rate does not exceed the upper limit (checked with simulation).
3. **Cache HDR check once per second**: This check originally created a new DXGI factory every time and traversed all outputs. The median time on the engine thread was 0.43 ms, and the longest time was 21.8 ms. The factory is now cached, only if `IsCurrent()` Recheck if it fails (display configuration or HDR switch changes) or if the monitor is replaced.

### return

`veyra_screen_capture_tests` The pass/fail items are exactly the same before and after modification. The 6 failed items are all color checks: HDR is turned on on the native desktop, and the pure red bar tested becomes (255,110,115) after HDR tone mapping. Building with unmodified main also fails.

### Not verified

- User's 165 Hz machine, as well as Real Game and Game Mode (expected increase from 55 to 60).
- Older versions of Windows without this property: The behavior remains unchanged.
- There are no changes to the DXGI compatibility method.

## 2. The protagonist’s dialogue is very light, and the same is true in OBS (Log 68)

### in conclusion

The audio delivered to Windows by KUHAIMI G50 is only two-channel (DirectShow only provides 2ch/1ch PCM). Veyra receives FL/FR and outputs it as it is without downmixing. When the PS5 is set to Linear PCM, the PS5 will send 5.1/7.1 LPCM as long as the EDID of the capture card (or the device it loops out of) declares multichannel support. This card only takes HDMI channels 1 and 2, and the center channel (the protagonist's dialogue and cutscene lines are here) is lost before entering the computer, so the same is true in OBS.

Veyra's "forced PCM" only determines how to interpret the captured data, and cannot change how many channels the PS5 sends, so it is useless.

### Revise(`75444b3`)

When the PS5 is set to "Bitstream (Dolby/DTS)", 5.1 with the center channel will be inserted into this two-channel "PCM" in the form of IEC 61937. The universal DirectShow channel originally only did detection, recorded a log, and then played the bitstream as noise. Only AVerMedia dedicated channels are decoded.

Now added for any 16-bit stereo PCM pin `PcmCarrierRouter`(Reusing already tested `AverMediaAudioCarrier`): 

- True PCM takes the original path and the timestamp remains unchanged.
- After detecting the bitstream, decode AC3/E-AC-3/DTS, switch the session to floating point format with channel mask, and mix in the mid-range by −3 dB when downmixing on the render side.
- The bit stream disappears for 4 seconds and then switches back to PCM.
- When data similar to a synchronization word occasionally appears in PCM, it will be released if there is no second packet within 0.3 seconds.
- "Force PCM" mode is not affected at all.

The unit test uses real AC3 5.1 encoding: decoding mask 0x60F, there is a signal in the center channel, not a single carrier byte is sent for playback as PCM, and returns to PCM after 4 seconds, and the misjudgment is released. In addition, the following tests have passed:

- `veyra_avermedia_carrier_tests`:39363 items.
- AVerMedia Vendor Channel: 65+7 items.
- Transparent transmission: 26+8+8 items.
- IEC probe test.
- capture audio integration test (silent output).

### How to give feedback to users

1. **Preferred (also valid in OBS)**: Let PS5 only send two channels.
   - Select "Stereo/TV Speakers" for in-game audio output.
   - PS5 Settings→Sound→Audio Output: Confirm that the HDMI device type is "TV"; if there is an option for the number of channels, select 2 channels. The current menu of PS5 cannot be verified online, and the actual menu shall prevail.
   - If the capture card loop-out is connected to a power amplifier or soundbar, unplug the loop-out first and try: PS5 will send 5.1/7.1 according to the capabilities of the loop-out device.
2. **Only applies to new builds of Veyra (not available in 2.1.1 official version)**:
   - Change the PS5's "Audio Format (Priority)" to "Bitstream (Dolby)" and the Veyra's "Dolby/DTS Bitstream" to "Auto", then reconnect capture.
   - The level of the Windows recording device "HDMI (KUHAIMI G50)" must be exactly 0 dB: this card 100% corresponds to +30 dB, which destroys the bitstream. Also turn off audio enhancement.
   - The premise is that the capture card will upload the bit stream as it is. If it becomes silent or noisy, it means the card does not support it. Change it back to linear PCM and follow item 1.

### Not verified

- It has not been tested on PS5 and capture card because the device cannot be occupied.
- Whether G50 transmits IEC 61937 as it is can only be tested by the user.

## 3. Follow-up direction (only research, no action)

### Effect candidate

Existing effects include: color correction, super resolution (RTX VSR / DLSS SR K/L/M / FSR / XeSS), NR, protection, video HDR, frame generation, anti-aliasing, and beauty. Sharpening only exists for RCAS inside the FSR; there is no debanding, graining, CRT/black frame insertion and dialogue enhancement.

| candidate | value | cost/risk | Open source implementations that can be referenced (check each item before license access) |
| --- | --- | --- | --- |
| remove ribbon | After converting 8-bit capture and compressed streams to HDR or NR for comparison, the color bands in the sky and dark parts are most obvious. | Low; 4K next time lightweight computing | libplacebo deband (LGPL-2.1+) |
| Independent sharpening (RCAS/CAS) | The "sharpness" often requested by users is also valid for VSR/NR output | Very low; RCAS code is already in the FSR backend | FidelityFX CAS/RCAS (MIT) |
| CRT beam simulation/black frame insertion | The dynamic clarity of the 60 frame source on the 240/320 Hz screen is greatly improved, which is exactly the same as the capture of old games. | Medium; subframes need to be output according to the refresh rate, mutually exclusive with frame generation and VRR; non-integer multiple effects such as 165 Hz are discounted; flickering is required | Blur Busters CRT Beam Simulator (MIT) |
| Retro Scanline/CRT Mask | Old game users like it | Medium; shader transplantation plus parameter interface | libretro crt-guest-advanced, etc. (mostly GPL, need to confirm "or higher version") |
| Dialogue enhancement (audio) | After decoding 5.1, the downmix ratio of the mid-range is adjusted; the pure stereo source is used to enhance the vocal frequency band of the middle channel, directly responding to the feedback of item 2. | Low; swr mid-mixing coefficient plus a slider | FFmpeg swresample |
| Chroma reconstruction | NV12/4:2:0 capture has clearer colored text and UI edges | 中 | mpv CfL / KrigBilateral shader |
| film grain | Masks NR’s "plasticky feel" and residual color banding | Low | Can be written by oneself |

It is recommended to do the first two items and dialogue enhancement (1–2 days each, with confirmed benefits) before evaluating CRT beam simulation.

### How else can I adjust DLSS 5 (NR)?

Following the research of 2026-10-26 Lecram v11.9 (`reports/claude-lecram-v119-20261026/RESEARCH.md`). 

- **Can be done without changing the runtime library**:
  1. Character face protection: First use material with human faces to verify "automatic masking + skin texture".
  2. Local shading is relaxed from 0–1 to 0–2.
  3. Use Veyra's own shaders for "fine-tuned NR effects": separate scaling by shadows/midtones/highlights, separation of large ranges from details, dark/light halo suppression, maximum brightening/darkening/discoloration caps.
  4. try it `DLSSNR.MaskBlendMode` value.
- **Performance side**: There are internal proportions, content deduplication, 60→30, and number of layers. Also available is per-layer GPU timing hints, and skipping NR when the frame is still.
- **Separate authorization required**: RTX 50 uses the 310.9.16 NR runtime officially signed by NVIDIA.
- **Not done**: Change the model weight in the "Model Lab" because the NVIDIA runtime library needs to be changed.

### DLSS 4.5 Ray Reconstruction (RR): Access is not recommended

- **Input conditions not met**: The latest public SDK is 310.9.16 (2026-10-16), and RR's Transformer mode (Preset F) was added in 310.9.1. The required inputs for RR per frame are diffuse/specular albedo, normal, roughness, depth, motion vector (see native 310.7 header `nvsdk_ngx_helpers_dlssd.h`, the new version has not changed this), optional inputs include hit distance, light direction, etc. These are only available inside the game engine. The videos and captures Veyra got were only final pixels.
- **There is no point in using fake data**: If the albedo is filled in the original image, normal tiling, roughness and depth are filled with constants, RR will become a more expensive time super resolution that runs outside the training distribution, with the risk of smearing and over-smoothing, and will not be better than the already connected DLSS 4.5 super resolution (L/M) plus NR.
- **The goal of "cleaner and more detailed"**: It is assumed by NR on the final picture, and super resolution is assumed by L/M of DLSS 4.5, both of which are already in the software.

in accordance with:

- GitHub NVIDIA/DLSS releases API (310.5.0 adds super resolution L/M; 310.6.0 adds frame generation 5x/6x; 310.9.1 adds RR Preset F; 310.9.16 only fixes bugs).
- Native DLSS SDK 310.7 header files.
- Project history documentation `docs/history/plans/DLSS45_SR_PLAN_2026-10-11.md`. 

## 4. Screenshot F7, Record F8

- Default shortcut key: screenshot changed from Ctrl+S to F7, new "Start/Stop Recording" F8 added. Both can be changed in Settings → Shortcut keys. The saved custom keys remain unchanged; if another function in the old configuration has already occupied F7/F8, that function will retain the original key, and the new function will not be bound, and "Not Set" will be displayed.
- In game mode, the keyboard focus is on the game, so the game mode keyboard hook takes over: the captured game or Veyra takes effect when it is in the foreground and swallows this key; other programs do not intercept it when they are in the foreground. If you want to use F7/F8 for PC games, just change the key in settings.
- Conflict: Veyra’s existing shortcut keys and reserved keys, NVIDIA overlays (Alt+F1/F9/F10), Steam (F12), AMD (Ctrl+Shift+...), and OBS do not use F7/F8 by default. In many notebooks, F7/F8 are media keys by default and need to be used in conjunction with Fn.
- verify:
  - `veyra_game_passthrough_tests` 0 Failure: Added F7/F8 trigger, release pairing, and other program release checks; the original panel/exit key under the real hook works as usual under the new four-slot package.
  - Interface Contract, Translation, QtQuick (117 passed, 1 skipped) Passed.
  - `scripts/acceptance/shortcut-defaults.py`: The new default under private configuration is F7/F8; when the full screen is occupied by F8, the full screen will retain F8 and the recording will be empty; both lines on the settings page are present and there is no QML error.
  - No keystrokes are injected into the real program for end-to-end screenshot/recording.

## 5. 60→30 Take the first copy; capture driver buffer (2026-10-28)

### 60→30 Take the first copy of each screen

- **Issue**: 30 FPS game appears twice per frame in 60 Hz capture. The original 60→30 only takes every other sample according to time; if the phase falls on the second copy, each frame will enter the GPU 16.7 ms later.
- **Modified method**: In 60→30 mode, also open the whole frame comparison existing in the capture callback (`PictureCompare.h`). The engine only reads the picture number calculated by the callback, and the engine thread does not perform additional comparison of the entire frame.`CaptureHalfRate` When "the same frame as the previous sample" is taken three times in a row, the next sample (the first part of the new frame) is taken, and the subsequent grid continues from here. 60-frame games will not repeat, and games with irregular frame rates will not fetch the second copy three times in a row, so the frame fetching results in these two cases are consistent with the original frame-by-frame. When there is no frame number (CPU decoded frames such as MJPG, hardware frames), the behavior remains unchanged.
- **Unit Test**:
  - When the 30-frame content falls on the second copy, it only moves once, without losing the picture, and it is still 30 frames per second.
  - Do not move when already on the first copy.
  - The frame fetching of 60-frame content and 45-frame content is the same as the original frame-by-frame.
- **Real card (MCS 4K-T911, 1440p60 P010, 30-frame game running on PS5, user-configured read-only copy)**: The first 4 frames are all taken from the second copy and moved; after about 23 seconds, only 19 of the 702 reserved frames are the second copy (2.7%). The game occasionally loses pace and causes the phase to flip, and it will move back within 3 frames, a total of 5 times in the whole process. When the PS5 was stuck in a still frame last time around, each sample was the same as the previous one, there was no new frame to move to, so no moving was done, which is the correct behavior.

### capture driver buffer

- **Recommended buffer count is ignored**:`IAMBufferNegotiation` It is recommended to use 1/3, but the actual number of drivers is 10. The T911 was tested with both probe and Veyra, and the G50 was measured using field logs.
- **Buffer count is not a source of latency**: probe(`scripts/acceptance/dshow-latency-probe.cpp`, the results are shown in `reports/.../dshow-latency-probe.txt`) shows that the delivery interval is stable (P50 16.67–16.79 ms, P95 ≤16.86 ms, and there is no 4 ms interval connected to two frames). The driver completes frame by frame, and frames are not queued in these 10 buffers, so even if the driver accepts fewer buffers, the latency will not decrease.
- **T911 The timestamp semantics of each format are different**:
  - NV12 and MJPG are timestamped when delivered, the "driver delay" is about 0, and there is no in-card delay.
  - The timestamp of P010 1440p60 is set early. Veyra actually measured that it takes about 77 ms from the timestamp to the callback to stabilize. In one round (PS5 still) P010 only sent 59.54 frames, but the timestamp was 59.99 frames, and the delay accumulated all the way to over 250 ms.
  - P010 1440p60 transfers 663 MB per second, NV12 is 332 MB.
- **Conclusion**: There is no switch on the software side that reduces driver latency. It is more reliable to use NV12 for SDR signals, but whether it is really faster than P010 requires using a mobile phone to shoot 240-frame slow-motion TV and capture images at the same time for comparison, which cannot be measured in the software.

### Not verified

- capture card end-to-end (glass-to-glass) latency.
- Real latency difference between NV12 and P010.
- 60→30 How much earlier does the moved picture actually arrive (theoretically each picture is 16.7 ms earlier, no optical method is used to measure it).
