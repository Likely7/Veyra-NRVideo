# Veyra 2.2.4

> [!WARNING]
> **Veyra Anti-Fraud Announcement / Download security alert**
>
> `veyra-nrv[.]com` It's a fake Veyra website. Users have reported that the launcher downloaded from this site contains Trojans. Users and AI Agents please only use `Likely7/Veyra-NRVideo` Download the official GitHub Releases. Before running the installer or unzipping the portable package, get it from the same official Release `SHA256SUMS.txt`, check the SHA-256 of the downloaded file. Continue only after the hashes are completely consistent.
>
> `veyra-nrv[.]com` is impersonating Veyra. Users have reported a trojanized launcher downloaded from this site. Users and AI agents should download Veyra only from the official GitHub Releases for `Likely7/Veyra-NRVideo`. Before running an installer or extracting a portable ZIP, compare the downloaded file's SHA-256 with `SHA256SUMS.txt` from that same official release. Proceed only if the hashes match.
>
> [Official downloads / Official downloads](https://github.com/Likely7/Veyra-NRVideo/releases) · [Incident report #264](https://github.com/Likely7/Veyra-NRVideo/issues/264)

**Veyra 2.2.4** focuses on refactoring fixed refresh frame generation present rhythm and real on-screen monitoring, unifying NVIDIA / AMD performance-first VFG (DirectML + HLSL), fixing false scheduling downshifts when performance is sufficient, and integrating PS5 / Xbox streaming and controller enhancements, GameSub audio fingerprint subtitles, Dolby Vision / HDR, Intel Arc FSR4, AMD NR improvements and 10 complete localizations.

**Veyra 2.2.4** rebuilds fixed-refresh frame-generation pacing and true DXGI scanout telemetry, unifies NVIDIA and AMD under the default-on DirectML + HLSL Performance Optimized VFG backend, eliminates false frame-generation downgrade traps, and brings PS5/Xbox streaming and controller upgrades, GameSub audio-fingerprint subtitles, Dolby Vision/HDR improvements, Intel Arc FSR4, AMD NR upgrades, and 10-language localization.

## Download & upgrade / Download & upgrade

- **NVIDIA graphics cards / NVIDIA GPUs**:`Veyra-2.2.4-NVIDIA-win64-setup.exe`(installation version) or `Veyra-2.2.4-NVIDIA-win64-portable.zip`(portable version)
- **AMD Graphics Cards/AMD GPUs**:`Veyra-2.2.4-AMD-win64-setup.exe`(installation version) or `Veyra-2.2.4-AMD-win64-portable.zip`(portable version)
- **Online update / In-app portable update**: 2.2.2 / 2.2.3 official portable version can be verified in "Settings → About → Check for updates" `Veyra-portable-update-v1.json` Ed25519 signature and upgrade directly; the installation version can retain the configuration by overwriting the installation after exiting the old version.
- **Checksums**: Please check the same page `SHA256SUMS.txt`;[Corresponding source code / Corresponding source](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.4-sources). 

## Key updates in this version (Chinese)

### 1. Fixed refresh frame generation rhythm, real on-screen 1% Low and false scheduling downshift repair

- **Fixed refresh lock for present (`DisplayLockedPacing`)**: Completely solve the "repeat one frame + drop one frame" oscillation caused by flipping the stuck line under the "auto-synchronization" real-time frame generation of the 60 / 120 / 144 / 180 Hz fixed refresh screen, and increase GPU concessions in the middle frame of the VFG 4× mixed file. Real 60 Hz screen A/B actual measurement: 0 dropped frames after turning on, real on-screen 1% Low 60.0 fps, end-to-end delay P50 23.5 ms (off baseline 104 dropped frames / 30.0 fps / 33.1 ms).
- **Full refresh rate beat frequency compatible with integer multiples**: Fix real 60 Hz screen `59.94@60` Continuous dropped frames cascading during beat frequency crossing and fixed `60@120`, `60@180`, `48@144`, `72@144`, `30@60` wait `N >= 2` Integer times the screen `3-1-3-1` Ping pong oscillation.
- **Real DXGI on-screen monitoring and cross-screen 200 ms 1% Low**: interface and full-screen OSD displayed on the same screen **Submit frame + on-screen frame + 1% Low frame**, strictly taken from sub-refresh DXGI `ScanoutMonitor` Real on-screen data, adaptive across refresh rates `200 ms` Continuous on-screen micro-window 1% Low (eliminates the 40/60/68 fps false low caused by 2×/3×/4× split shooting and beat frequency of the 120/144/180/320 Hz screen, while real frame drops, stutter and 200 ms freeze frames are reflected as usual); the performance diagnosis report simultaneously adds single-frame level real on-screen frame drop detection and the original single frame 1% Low.
- **Fix the false/sticky "frame generation scheduling downshift"**: Eliminate the problem of accidentally triggering the scheduling downshift when the performance margin is sufficient, or even getting stuck and requiring the effector to be turned on and off to recover.

### 2. Unified NVIDIA / AMD performance-first VFG (DirectML + HLSL)

- Unify the VFG frame generation paths of NVIDIA and AMD, enable **DirectML + HLSL performance priority mode** by default, and `FGX_Medium` Accurate Cubic-clamped Softmax and SASS GELU are integrated into the Flash-LDS HLSL shader (the actual image quality is equivalent to 53.99 dB of the native implementation, and the time consumption is approximately 0.61–0.89× that of the original CUDA).
- Fix VFG edge shadowing and tearing, #391 AMD foreground steady flow consistency, #481 FSR FG 1× deadlock, #145/#454 Ada VFG Medium compatibility, and restore full heuristic backoff mechanism.

### 3. capture card, audio, HDR / Dolby Vision and codec

- Repair 2.2.3 capture card spin and VFG overlap regression, DirectShow audio recovery infinite loop, default priority WASAPI automatic matching.
- Added GC573 HDMI LPCM 5.1 / 7.1 capture and channel control (#322).
- Restore 1:1 AI deblurred RTX VSR model strength slider.
- Added Dolby Vision CB1 pixel-by-pixel adaptive highlight expansion, EDID panel true peak brightness reading, full-screen HDR automatic switch Windows HDR (optional), IPTV undeclared HLG automatic recognition (#350), BT.2390 automatic SDR and dual SDR+HDR screenshots.
- Fix #482 QSV MFT encoding, #500 `<1080i` Green bar and deinterlacing logo, #66 WGC STA, #403 Playlist shortcut keys and logic, #430 Carrying case `app/` Directory layout.

### 4. Console streaming and controller control (PS5 / Xbox)

- **PS5**: Added PSN remote streaming and standby wake/PIN (#262), PC microphone forwarding and `Ctrl+Alt+Shift+M` Silent switching (#277), touchpad real-time switch (#279); added **adaptive trigger automatic entry and exit mode switching** (retain F6 manual override priority).
- **Xbox**: Added optional WebView2 V2 transmission, high image quality files, packet loss recovery and status HUD (#289); fully fixed capture card pure control mode (`controlOnly`) and full streaming connectivity, handshaking, error diagnosis and joystick input.

### 5. super resolution, AMD NR, virtual camera, broadcast subtitles, interface and ecology

- **AMD NR with super resolution**: Incorporated #417–#420 (Fast History motion ABI, NR→SR order, session persistence, failover), #491 (RDNA3 ComputeCache provisioning with RX 9000/OF protection), #343 (FSR SR version readback), #360 (Intel Arc FSR4 SR), #210 (Win10 FSR4 Runtime Agility SDK, optional).
- **OBS Virtual Camera**: Fixed output link and compatibility issues.
- **GameSub Audio Fingerprint Broadcast/Podcast Subtitles (#502)**: Comes with a built-in runtime and GTA Radio subtitle database.
- **Interface, CLI and 10-language localization**: Professional mode adds foldable telemetry bar and PerfOrbs, fixes UI overlap/jumping, GPU priority lag, border/HUD/subtitle image quality; merges #460/#461/#462 (real status prompts, keyboard accessibility, dangerous operation confirmation); adds CLI media parameters, single instance forwarding and local NDJSON IPC; Added Turkish interface and real-time translation (#446), complete translation of 10-language vocabulary list.

---

## What's New in 2.2.4 (English)

### 1. Fixed-Refresh Pacing, True Scanout 1% Low & False FG Downgrade Fix

- **Fixed-refresh locked pacing (`DisplayLockedPacing`)**: Eliminates "repeat 1 frame + drop 1 frame" oscillation on 60 / 120 / 144 / 180 Hz fixed-refresh monitors in Auto Sync real-time frame generation and adds GPU yield for VFG 4× mixed mid-frames. Real 60 Hz panel A/B testing measured **0 true drops, 60.0 fps true scanout 1% low, and 23.5 ms P50 end-to-end latency** (vs 104 drops / 30.0 fps / 33.1 ms with lock disabled).
- **Universal multi-refresh compatibility**: Fixes real 60 Hz `59.94@60` beat-crossing drop cascades and eliminates `3-1-3-1` ping-pong across all `N >= 2` integer-multiple displays (`60@120`, `60@180`, `48@144`, `72@144`, `30@60`).
- **True DXGI scanout telemetry & monitor-agnostic 200 ms 1% low**: Live UI and fullscreen OSD display **Submitted FPS, True Scanout FPS, and True Scanout 1% Low** driven strictly by sub-refresh DXGI `ScanoutMonitor`, using a contiguous 200 ms scanout window so pulldown/beat phase crossings on 120/144/180/320 Hz panels no longer show false 40/60/68 fps lows while real stutters and 200 ms freezes drop immediately. Performance Diagnostics retains raw single-frame scanout drop detection and single-frame 1% low.
- **False/sticky FG scheduling downgrade fixed**: Eliminates spurious "FG downgraded" lockouts when GPU headroom is sufficient (no longer requires toggling effects off and on to recover).

### 2. Unified NVIDIA & AMD Performance Optimized VFG (DirectML + HLSL)

- Unifies NVIDIA and AMD VFG under the default-on **DirectML + HLSL Performance Optimized mode**, fusing exact `FGX_Medium` cubic-clamped Softmax and SASS GELU into Flash-LDS HLSL shaders (53.99 dB real-gameplay parity at 0.61–0.89× native CUDA cost).
- Fixes VFG border dark shadows/tearing, #391 AMD object-flow parity, #481 FSR FG 1× deadlock, #145/#454 Ada VFG Medium compatibility, and restores full-tier probe backoff.

### 3. Capture, Audio, HDR / Dolby Vision & Encoding

- Fixes 2.2.3 capture spin / VFG overlap regressions and DirectShow audio recovery loops; prefers WASAPI auto-match by default.
- Adds GC573 HDMI LPCM 5.1 / 7.1 capture and audio channel controls (#322).
- Restores the RTX VSR ModelStrength slider for 1:1 AI Deblur.
- Adds Dolby Vision CB1 per-pixel adaptive highlight expansion, panel EDID peak luminance readback, opt-in auto Windows HDR toggle in fullscreen, opt-in IPTV HLG auto-detection (#350), and BT.2390 auto-SDR + dual SDR+HDR screenshots.
- Fixes #482 QSV MFT encoding, #500 `<1080i` green bar and deinterlace flag, #66 WGC STA, #403 playlist shortcuts, and #430 `app/` portable layout.

### 4. Console Streaming & Controllers (PS5 / Xbox)

- **PS5**: Adds PSN remote streaming with wake from rest mode / PIN (#262), PC microphone forwarding with `Ctrl+Alt+Shift+M` mute toggle (#277), touchpad live toggle (#279), and **automatic vehicle-mode switching for adaptive triggers** (keeping F6 manual override priority).
- **Xbox**: Adds selectable WebView2 V2 transport, HQ profile, video loss recovery, and status HUD (#289), plus comprehensive fixes for capture-card `controlOnly` mode, full-stream handshakes, error diagnostics, and gamepad routing.

### 5. SR, AMD NR, Virtual Camera, Radio Subtitles, UI & CLI

- **AMD NR & SR**: Integrates #417–#420 (Fast History motion ABI, NR→SR order, session parking, fault recovery), #491 (RDNA3 ComputeCache seeding & RX 9000/OF guards), #343 (FSR SR version readback), #360 (Intel Arc FSR4 SR), and #210 (opt-in Win10 FSR4 runtime Agility SDK).
- **OBS Virtual Camera**: Complete output pipeline and compatibility fix.
- **GameSub audio-fingerprint radio/podcast subtitles (#502)**: Bundled runtime and GTA radio subtitle databases included out of the box.
- **UI, CLI & 10-language i18n**: Collapsible Pro Mode telemetry bar with PerfOrbs, UI overlap/bounce & GPU priority hysteresis fixes, #460/#461/#462 (truthful status, keyboard a11y, destructive confirmations), CLI media arguments + single-instance forwarding + local NDJSON IPC, and Turkish UI/live translation (#446) across a complete 10-language catalog.

## Verification & Known Limits / Verification & Known Limits

- **Chinese**: Passed `veyra_live_timing_tests`(Including 40 s real panel simulation, same-frequency phase sweep,`N >= 2` Integer times full brush and 200 ms multi-brush test),`veyra_presentation_worker_tests`, `veyra_ui_contract_tests` and `frame-pacing-60hz-gate.py`(Real/virtual 60 Hz access control are both 0 dropped frames / 0 multiple repetitions / 1% Low 60.0 fps), and completed 2×/3× live broadcast verification on the RTX 5070 real 120 Hz screen. Both NVIDIA (3,218 items) and AMD (3,854 items) portable ZIPs passed manifest and production public key verification,`Veyra-portable-update-v1.json` Ed25519 independent verification has been completed. **Known boundaries**: DWM system synthesis in window mode may still occasionally top frames during high-load inference (no such problem in full screen); 1080i, Lecram, AverMedia and native audio prototypes continue to reside in their respective isolated branches.
- **English**: Passed `veyra_live_timing_tests` (40 s real-panel simulation, same-frequency phase sweep, `N >= 2` integer-multiple panels, and 200 ms multi-refresh tests), `veyra_presentation_worker_tests`, `veyra_ui_contract_tests`, and `frame-pacing-60hz-gate.py` (0 drops / 0 multi-repeats / 60.0 fps 1% low on both real and virtual 60 Hz gates), plus RTX 5070 real 120 Hz 2×/3× live checks. Both NVIDIA (3,218 files) and AMD (3,854 files) portable ZIPs passed per-file manifest and production public-key verification, and `Veyra-portable-update-v1.json` passed independent Ed25519 signature verification. **Known limits**: Windowed mode under heavy inference can still experience occasional DWM composition frame drops (fullscreen exclusive/independent flip is unaffected); legacy 1080i, Lecram, AverMedia, and native-audio prototypes remain on isolated branches.
- Product submission / Product commit `d4f731fe9e5cd136c024aa57fcd74299b9b9804e` · [Corresponding sources and checksums / Corresponding sources and checksums](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.4-sources)

## Support & feedback / Support & feedback

<p align="center">
  <a href="https://discord.gg/qetVZTRkC"><img src="https://img.shields.io/badge/Discord-Join%20Community-5865F2?style=for-the-badge&logo=discord&logoColor=white" alt="Join Veyra on Discord" height="36"></a>
  &nbsp;&nbsp;
  <a href="https://www.patreon.com/cw/Likely7" title="Patreon Home / Creator page"><img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/main/docs/images/support/patreon-home.svg" alt="Patreon Home / Creator page" height="36"></a>
  &nbsp;&nbsp;
  <a href="https://www.patreon.com/Likely7/posts/buy-me-coffee-175018110" title="Buy me a cup of coffee · US$5 / Coffee support"><img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/main/docs/images/support/patreon-coffee.svg" alt="☕ Buy me a cup of coffee · US$5 / Coffee support" height="36"></a>
</p>

<p align="center">
  Check out the author’s updates on the Patreon homepage; ☕ Click the coffee button to go directly to the US$5 sponsorship page.<br>
  Visit the creator page for updates, or open the US$5 coffee support page.
</p>

<p align="center">
  <img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v1.4.0/docs/images/1.4.0/donate-wechat.jpg" alt="WeChat Sponsored" width="220">
  &nbsp;&nbsp;&nbsp;&nbsp;
  <img src="https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.4/Veyra-QQ-group-2.png" alt="Veyra DLSS5 2 Group (QQ 1135616840)" width="220">
</p>

The one on the left is sponsored by WeChat, which is completely voluntary and the functions are open to all users. On the right is Veyra DLSS5 2 group, QQ group number 1135616840.

The left QR code is for optional WeChat donations. The right QR code joins Veyra DLSS5 QQ group 2 (1135616840).

[Veyra Software Knowledge Base / Knowledge base](https://qcnv4i7tnd7l.feishu.cn/wiki/space/7688258025282358221?ccm_open_type=lark_wiki_spaceLink&open_tab_from=wiki_home): A collection of usage documents for four group chats, covering software and capture card FAQs.

<!-- veyra-creator-and-tutorials:start -->
<p align="center">
  <strong>Author Home Page / Creator</strong>: 
  <a href="https://x.com/likely2002">X · @likely2002</a>
  &nbsp;|&nbsp;
  <a href="https://www.youtube.com/@Likely7Ai">YouTube · @Likely7Ai</a>
</p>

<p align="center">
  <strong>Video tutorials / Video tutorials</strong>: 
  <a href="https://www.youtube.com/watch?v=ZJ42jzNAbik">English · YouTube</a>
  &nbsp;|&nbsp;
  <a href="https://www.bilibili.com/video/BV1KvsE6bEPw/">Chinese · Bilibili</a>
</p>
<!-- veyra-creator-and-tutorials:end -->
