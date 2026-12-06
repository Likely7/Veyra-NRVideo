# Veyra 1.4.3

This version summarizes fixes since the release of 1.4.2. The latest test package has been accepted by users; only effective fixes are retained, and failed or unprofitable scheduling experiments have been rolled back.

## frame generation and frame synchronization

- Fixed the issue where the DLSS/XeSS switch automatically bounces back, and the higher magnification after XeSS 2X is blocked by the old capability cache; the original settings are restored after the switch fails, and the interface no longer pretends that the application is successful.
- Corrected XeLL mark cycle, motion/reset and rendering resource life cycle to improve XeSS running and switching stability.
- Corrected scheduling cost statistics: initialization samples do not pollute the steady-state budget, CPU time blocking Present is no longer counted as GPU cost repeatedly; real-time rendering phase and window capture frame interval are adjusted.
- Fixed GPU completion fence ownership, first generated frame deadline and queued work accounting, improved recovery after budget rejection; file playback uses bounded catch-up.
- The magnification selected by the user is retained and is not automatically changed to a low magnification; there is no new fixed 35/50ms wait. Missed rendering opportunities may still occur when overloaded.
- XeSS vertical synchronization is presented by the proxy swap chain; no additional wait is superimposed when frame synchronization is turned off. DLSS vertical synchronization no longer relies on the availability of the Max Queuing API.
- Add independent XeSS commit statistics; capture FPS uses the recent window instead to avoid long-term averages from covering up the current status.

## Windows, color palette and operations

- Fixed the freeze/crash caused by Win32 callback stack exhaustion when dragging the corner of the window; merged cross-screen DPI font and layout refresh to avoid repeated nesting of synchronization messages.
- A new single-item restore icon is added to the parameter slider; uncommitted values for NR, feathering, and color correction are no longer overwritten by refresh. If the restore fails, the input is retained; if the restore fails, only the draft of the corresponding item is cleared.
- Hold V while viewing the original painting while bypassing the color correction.
- The up and down arrow keys adjust the volume, and the daily mode screen and volume control support the scroll wheel to adjust the volume; the professional mode screen scroll wheel retains zooming and does not grab the edit box keys.

## subtitle

- The repair subtitle button turns off when clicked on; the settings panel can continuously adjust parameters such as style and delay.
- Added target number of lines: 2 lines by default, optional automatic or 1–8 lines, scaling based on the complete text measurement, and not discarding content after the third line directly.
- Fixed the top/middle/bottom arrangement, centering and style cache of multiple groups of subtitles, retaining ASS explicit positioning; upgraded and migrated old settings.

## capture, decoding and screenshots

- When audio samples lack valid DirectShow timestamps, a backup clock is established based on the real number of samples; PCM and compressed audio reception are separated and reconnected on encoding changes.
- When device mode enumeration fails, try to drive the current format to improve compatibility of some capture devices. The actual card effect of GC551/GC573 is still waiting for feedback.
- The compressed capture queue remains bounded; cleans the decoding reference chain after inter-frame encoding overflow and waits for keyframes to avoid continued use of corrupted references.
- Fix decoded frame identity, same packet retransmission after FFmpeg EAGAIN, output PTS/color metadata pairing and B-frame reordering; release missing D3D11 Context4 reference.
- Fix unreasonable bitwise equality rejection condition in NR + RTX Video HDR screenshots, retain floating point HDR data checks and atomic saves.
- Fix header file dependency parsing in MSVC Chinese environment to avoid incremental builds mixing in old ABI objects.

RTX Video HDR, window/screen capture, PS5, graphics subtitles and original export capabilities are retained. NVIDIA FSR4 experiment remains withdrawn. The enhanced running component identity is the same as 1.4.2. It is an experimental integration and does not represent manufacturer certification. All enhancements are turned off by default on first launch; package does not include personal configuration, credentials or test media.

## Verification and known issues

There are native targeted returns for window scaling, compositing DPI changes, parameter drafting, subtitles, frame generation switching, decoding and portable packages. The latest window repair package has received user feedback that "there is no problem"; this machine only has one physical display and does not pass the synthetic DPI check as a real dual-screen acceptance. RTX5070 results do not represent all models, drivers or capture cards.

**Fixed uniform rendering of 6X still unresolved. ** Recent comparison of native RTX5070, native 4K60 material, NR1080, 4K output is about 295–303 commits/second, still about 16.8ms long interval; actual SR is bypassed by native 4K, not an additional super resolution load problem. Can't claim stable 360fps or no stutter based on this. 2X/4X Targeted Short Test ~120/240 commits/second. Software submission FPS does not equal screen refresh or optical latency.

The actual under-speed of GC573 RGB, the fluctuation of power consumption of some devices, the user perception of YUY2 50fps and the difference in definition with PotPlayer have not been fully determined/accepted by real cards. This version fixes the identified software defects and does not claim that all these feedbacks have been cured.

## Download / English Summary

Download **Veyra-1.4.3-win64-portable.zip**, extract to a new folder and run Veyra.exe. **Veyra-1.4.3-source.zip** includes application source plus the unchanged patched FFmpeg and RemotePlay dependency source archives. SHA-256 files accompany both downloads.

This release repairs DLSS/XeSS switching and scheduling accounting, GPU completion synchronization, resize crashes and DPI refresh, parameter reset/draft handling, subtitle dialogs/layout, capture audio/decoder handling, and NR + RTX Video HDR screenshot rejection. Selected multipliers are retained with no added fixed 35/50ms wait. Rejected experiments are excluded. Fixed 6X can still present unevenly; submitted FPS is not physical refresh. GC551/GC573 and all GPU/driver combinations are not claimed validated.

## Support and feedback

If this project helps you, you can invite the author for a cup of coffee (scanning the code on WeChat is completely voluntary and does not affect any functions); if you have any questions or want to get the beta version as soon as possible, please join the group.

<p align="center">
  <img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v1.4.0/docs/images/1.4.0/donate-wechat.jpg" alt="WeChat Sponsored" width="220">
  &nbsp;&nbsp;&nbsp;&nbsp;
  <img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v1.4.2/docs/images/1.4.2/community-group.png" alt="Veyra communication group / bug feedback / beta version" width="220">
</p>
<p align="center"><small>Left: WeChat sponsorship Right: Veyra communication group (bug feedback and beta version release)</small></p>
