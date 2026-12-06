# Fixed streaming real machine feedback (2026-10-01, beta 4)

Source: Dual-machine tester’s chat records after actual testing using beta 2 (PC streaming),`veyra-qml.log`(two copies) and a crash dump `veyra-crash-20261001-131137-4772.dmp`. 
User requirements: The code rate is fully extended and can be customized; check stutter; check "dissatisfaction after turning on light flow" and anti-flicker; the screen is paused; repair it. branch `codex/xbox-20261001`. 

## 1. The picture is choppy/the frame rate cannot be improved (the root cause has been found and fixed)

**Evidence**: moonlight-common-c reported 685 times during PC streaming `Video decode unit queue overflow`(The decoding queue is full of 15 frames, discard and ask for key frames again),
The engine is only getting 15–48 frames per second, and the read frame has been queued for 100–280 ms (`readAgeMs`). The engine's own GPU time is only 2–4 ms and is not a bottleneck;
`mailboxOverwritten=0` The explanation is that the decoding thread output is slow.

**Root cause**: FFmpeg in this project comes with both libdav1d and native AV1 decoders.`avcodec_find_decoder(AV1)` What is returned is **libdav1d** (only the software path).
Therefore, the first frame after "D3D12VA opened successfully" is actually a software frame, which is judged as not importable and returns to single-threaded software decoding. The tester chose AV1 (`formats=0x1000`). 

**Recurrence**(`tools/stream_decode_bench`, native RTX 5070, 150 Mbps CBR noise test stream, 60 fps cadence):

| flow | before repair | After repair |
|---|---|---|
| AV1 1080p | Software 25.4 ms/frame, 39 fps | d3d12va, 0.4 ms commit, 60 fps |
| AV1 4K | Software 35.9 ms/frame, 27.5 fps | d3d12va, 60 fps |
| HEVC 4K | D3D12VA reported an error after the first picture ("hardware accelerator failed", and then texture creation failed) | d3d11va, 60 fps |
| H.264 4K | d3d12va 60 fps | constant |

The failure of D3D12VA in HEVC 4K also occurs on the FFmpeg 8.1.1 that comes with the system; file playback has already caused HEVC to use D3D11VA (`docs/DIAG_HEVC_D3D12VA_AND_EXPORT_CFR_2026-09-17.md`). 

**Fix** (only effective for streaming source, capture card path remains unchanged):
- `FFmpegVideoDecoder::setPreferNativeAv1Hardware`: Use native when hardware is opened `av1` Decoder (with hwaccel).
- `CaptureCompressedDecoder::setStreamProfile(true)`(Moonlight, Xbox call): AV1/H.264 → D3D12VA; HEVC → D3D11VA (independent device, shared texture for images);
  When the hardware fails before the first picture (the graphics card does not support this encoding), it automatically switches to software decoding; the software decodes to multiple low-latency threads.
- The Moonlight source gives the texture view of the D3D11VA picture to the graph (the same entry as the file playback).
- Software decoding is still a last resort: 25–45 ms per frame at 150 Mbps, which is not enough to keep up with 60 frames, and the statistics overlay will say "software decoding".

## 2. Code rate (changed)

- Default bitrate 150 Mbps (originally "auto": 1080p60 ~20, 4K60 ~80). Change the setting to a slider, any 5–500 Mbps (multiples of 5).
  The "auto" saved in the old settings will be processed according to the new default of 150 when being read in. By default, 500 is not set directly: high bit rates in wireless networks will cause packet loss, but will cause packet loss; wired Gigabit can be set to 300–500 by itself.
- When the host screen is simple (desktop, still), the actual output of the encoder is far below the upper limit, which is normal. Statistics overlay (Ctrl+Alt+Shift+S) now displays **actual received bitrate** and frame rate/decoding rate
  (Previously, these two frame rate fields were not calculated and always displayed "-"); the log contains one line every 10 seconds. `[moonlight] stream ...`, including backend, frame rate, code rate, and time consumption of each segment.

## 3. Pairing: I have to pair again for the second time, but still can’t connect after pairing (fixed)

**Root cause**: Sunshine only reports "paired" in HTTPS requests with client certificates, and normal HTTP always reports 0. LAN auto-discovery and "manual add" detection use HTTP without certificate.
The software treats this 0 as true, changes the paired host to "unpaired" and saves it. If the user tries to pair the same certificate again, duplicate records will appear on the host. After that, the connection cannot be made, and the user can only delete and re-match on the host.

**repair**:`ServerInfo::pairStatusKnown` --Only the answer of HTTPS (or the host explicitly rejects our certificate) will change the pairing status; when detecting a known host, bring the saved certificate and use HTTPS;
When clicking "Pairing", first confirm with the saved certificate. If the host still trusts us, no PIN will be required. When starting, the host clearly does not recognize us and it will be marked as unpaired. Change the simulated host to be the same as Sunshine (HTTP always PairStatus 0),
Added new tests "The rediscovered host is still paired" and "No need to re-pair when the host is still trusted" (model test 42 → 47 items, passed 3 times in a row).
**Testers who have already had problems**: Delete the old Veyra client on the Sunshine webpage of the host, delete the host on this machine, and pair it again.

## 4. Crash on exit (dump analysis, possible reasons fixed)

Dump: Engine thread on exit `D3D12Core.dll+0xD285` read `0x7FFD4F73F710` Failure occurs after "device context shutdown complete",
This address does not belong to any loaded module and falls exactly within the NVIDIA user mode driver `nvwgf2umx.dll` In the gap after that - typical "callback into the unloaded DLL".
(Use /MAP to relink the same code from beta 2 so that the.text section is the same byte-for-byte as in the package to restore the stack:`EngineController::run → ~D3D12DeviceContext → … → D3D12`. )
This session has been switched to NVIDIA Reflex 6 times,`ReflexSession` Every time you restart and exit `NvAPI_Unload + FreeLibrary(nvapi64.dll)`, and the driver will also use nvapi's device status when the device is finally released.
**Fix**: nvapi64.dll is fixed in the process after being loaded once (`GET_MODULE_HANDLE_EX_FLAG_PIN`), no longer uninstall; turning off Reflex only turns off sleep mode.
Without debugger symbols and driver PDB, we cannot be 100% sure. Please continue to collect crash dumps for the next package.

## 5. "1440p only has 52 frames after turning on light streaming" and anti-flicker (Troubleshooting conclusion: not a regression)

Logs (RTX 5060 Ti, 4K capture, NR internal processing 1440p): NR itself ~15 ms, NVIDIA optical flow ~2.5 ms, residual/anti-flicker ~0.7 ms, color ~1.2 ms, total ~20 ms,
Budget of 16.7 ms per frame over 60 frames → 51–52 frames. Turning off optical flow lasted about 17 ms, barely 57–60 frames, but the anti-flicker lost motion compensation and the flicker came back - consistent with what the tester saw.
NR internal at 1080p: NR 9 ms + optical flow 2 ms, stable 60 fps.
Comparison with 1.4.4: The resolution plan (optical flow follows NR internal dimensions) and NVOF session code are exactly the same as 1.4.4; 1.4.4 always runs optical flow as long as NR is turned on, no switch.
So "it used to be able to run at full speed even with optical flow by default" is probably because NR used to use 1080p internally. Recommendation: Use NR 1080p for 4K capture of 5060 Ti; or change the optical flow backend to AMD FidelityFX (1080p only takes 0.5 ms in the log).

## 6. After playing for a period of time, the frame dropped to 10 frames (not located, diagnosis has been added)

05:53 That time: no settings changed, all GPU stages gradually slowed down simultaneously (NR 13→33 ms, Color 1.1→7.5 ms, Optical Flow 3→8 ms), like the graphics card was underclocked or the video memory was squeezed into system memory.
The memory usage of that process increased from 0.3 GB to 9.5 GB each time the settings were changed. This machine made two sets of reproductions using 4K files (switching optical flow on and off 20 times; switching to full screen 40 times before rebuilding),
Each rebuild is only about 2 MB more, not a massive increase. Now every second when capturing/streaming `[frame-rate]` line record `vramMiB`/`budgetMiB`, you can see whether it is video memory the next time it appears.
Ask the tester to take a look at both the graphics card temperature and frequency (Task Manager or GPU-Z) when they show up.

## Not processed

- There is a question about the mouse in the chat screenshot. The resolution of the screenshot is too low to see clearly, so the tester needs to repeat it.
- There is no real Sunshine/Xbox console, and the above streaming repair is only verified on the local decoding benchmark and simulated console; the HEVC D3D11VA streaming path is not seen on the real machine.

## verify

- `veyra_stream_decode_bench`: The four streams in the above table, all 60 fps and no rollback after repair (`tests/stream-fix-20261001/`). 
- Unit tests: Moonlight protocol 134, model 47 (×3), Xbox 72, effect chain, easing, preset, repair 243, qml data - all passed.
- PC streaming dialog end-to-end (emulated host) pass; screenshot `tests/stream-fix-20261001/ui-demo/05-settings.png`(bitrate slider).
  Use PrintWindow instead to take screenshots to avoid being blocked by other windows.
