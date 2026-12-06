Windows video player and capture card enhancement tool. **1.4.1 focuses on fixing RTX 30/40 DLSS frame generation and the problem of "limited frame generation" after continuous operation. **

download **`Veyra-1.4.1-win64-portable.zip`**, run after complete decompression `Veyra.exe`. The other two ZIPs rely on the corresponding source code, and ordinary users do not need to download them.

## Key repairs

- **RTX 30/40 up to 6X DLSS frame generation **: Fixed issues with not being able to open, requesting high magnification but returning to 2X, and **RTX 3060 freezing after opening**. Fixed compatibility initialization, network selection, resource handling and exception detection exit.
- **Frame generation is limited after running for a period of time**: Fix statistics, queue waiting and recovery scheduling errors to avoid long-term frame generation when the graphics card is not fully loaded; simultaneously fix the batch array, timing and resource handover of 6X.
- **RTX 50 keeps native path**. Affected users have reported that the latest test package is available; 30/40 compatibility unlocking is still a community experimental function, and it is not claimed that all models and driver combinations have been verified.

## User actual test screenshots

**RTX 4070: 4K IMAX footage, DLSS 6X, NR/SR off. ** The software shows submission at 360.0 fps, the current status is normal.

<p align="center"><img src="https://github.com/Likely7/Veyra-NRVideo/releases/download/v1.4.1/rtx4070-dlss6x-imax.png" alt="RTX 4070: IMAX footage and DLSS 6X settings" width="900"></p>

**RTX 4070: Task manager and playback status are on the same screen. **Screenshot shows GPU 64%, DLSS 6X, software shows submission 360.0 fps.

<p align="center"><img src="https://github.com/Likely7/Veyra-NRVideo/releases/download/v1.4.1/rtx4070-dlss6x-gpu.png" alt="RTX 4070: DLSS 6X playback and GPU status" width="900"></p>

**RTX 5070: 4K in/out, 1080p internal NR processing with DLSS 6X. **Screenshot shows GPU 61%, software shows submission 180.0 fps, current status is normal.

<p align="center"><img src="https://github.com/Likely7/Veyra-NRVideo/releases/download/v1.4.1/rtx5070-nr-dlss6x.png" alt="RTX 5070: NR running simultaneously with DLSS 6X" width="900"></p>

The above are actual measured screenshots provided by users; the frame rate is the software's "display submission" reading and does not represent the physical refresh rate of the monitor, nor is it a performance commitment for all materials and settings.

## Other updates

- MKV **Main/subtitles are optional, and the embedded audio track can be switched**, and the export follows the selected audio track; large multi-subtitle files are changed to a single background scan, optimizing the opening speed and dragging positioning.
- Fixes: **NR/SR and other settings are lost after restarting**, dragging gets stuck when starting enhancement, and playback of silent videos becomes slower after underspeeding.
- Prevent automatic screensaver and hibernation during playback; restore the system to normal policy after pausing or stopping.
- Fixed rendering buffer index inconsistency when opening NR first and then XeSS.
- Fixed an audio output failure that triggered an erroneous restart of the entire capture graph and a sudden stutter on the screen; improved AVerMedia audio device positioning, initialization timing, and diagnosis.
- Fix **NVENC version compatibility and export error return**; cancel the export qualification access control and complete frame-by-frame recheck of the entire film, and the encoding and encapsulation is completed to end. Preserve VFR time intervals, HDR auto-select HEVC Main10, and fix 6X resource capacity and cancel export cleanup.
- Integrated color grouping collapse, preset save row and bottom setting status improvements.

Complete changes, testing and boundaries: [1.4.1 Update Notes](https://github.com/Likely7/Veyra-NRVideo/blob/v1.4.1/docs/RELEASE_NOTES_1.4.1.md). 

High-resolution full enhancement is still limited by the single-frame processing budget, and this time we do not promise full frame rate for all settings. The 6X interpolated position error on some synthetic patterns still needs improvement. Each model of AVerMedia 5.1 and AMD/Intel combinations still require corresponding hardware verification. Experimental running components do not represent manufacturer certification; the original DLL identity, license and source code separation method are maintained.

## English

**Fixes RTX 30/40 DLSS FG up to 6X, RTX 3060 freezes on enabling FG, and persistent FG limitation during sustained playback.** RTX 50 keeps its native path. Affected users report successful testing; compatibility unlocks remain community experimental.

Also fixes embedded subtitle/audio selection, large-MKV startup and seeking, saved settings, sleep prevention, NR/XeSS presentation, capture audio recovery and AverMedia initialization. Export corrects NVENC ABI compatibility, preserves variable timing/selected audio, removes qualification gates and the final full-file decode, and handles HDR through HEVC Main10.

Download the portable ZIP. The other two archives provide corresponding dependency source. See the full notes for testing and remaining limitations.

## Support and feedback

If this project helps you, you can invite the author for a cup of coffee (scanning the code on WeChat is completely voluntary and does not affect any functions); if you have any questions or want to get the beta version as soon as possible, please join the group.

<p align="center">
  <img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v1.4.0/docs/images/1.4.0/donate-wechat.jpg" alt="WeChat Sponsored" width="220">
  &nbsp;&nbsp;&nbsp;&nbsp;
  <img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v1.4.0/docs/images/1.4.0/community-group.jpg" alt="Veyra communication group / bug feedback / beta version" width="220">
</p>
<p align="center"><small>Left: WeChat sponsorship Right: Veyra communication group (bug feedback and beta version release)</small></p>
