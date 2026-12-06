# Veyra 1.0.0

## Chinese

### Download and use

Download **Veyra-1.0.0-win64-portable.zip**, unzip it completely, and double-click **Veyra.exe**. No need to install SDK or development tools. The remaining Source code packages do not need to be downloaded to run the software.

To upgrade, please exit the old version and extract it to a new directory. Enhanced presets can be copied from the old directory `runtime_local/*.v1` and `veyra.ini`; PS5 pairing is saved in the current Windows user’s encrypted data directory and does not need to be moved again.

### This update

- Replace the transparent logo and complete the EXE, taskbar and window icons.
- A new "Screenshot" is added at the top of the professional mode: save the current enhanced complete picture as a PNG with one click, and the location is under the system "Pictures" folder `Veyra Screenshots`. Does not include toolbars, contrast views, or window zoom crops; native HDR screenshots are not supported yet.
- Integrated PS5 streaming, capture card and video playback fixes. Fixed some PS5 H.264 hardware decoding only displaying thin bars and hardware decoding frame resource multiplexing issues; improved chroma sampling and amplification display, and retained compatible sampling options.
- Improved PS5 streaming freeze frame detection and limited number of reconnections, and fixed an issue where audio clock drift caused sound compensation to continue to increase.
- Fixed the issue where DLSS frame generation was not output effectively in some scenarios and the GPU time-consuming indicator failed when overloaded.
- Unified status panel caliber: the main curve shows the total enhancement processing time, and the extra picture delay estimate is moved to fine diagnosis. Neither is a measured key-to-screen delay.
- Fixed the frame reference failure and crash when the video is near the end and the processing cannot keep up; the input of sudden size changes is explicitly stopped to avoid crossing the boundary.
- Corrupted videos no longer report success after exporting incomplete results. Export closing is checked for completeness and can be canceled, which may require additional time.
- Added switchable **GPU DIS · FAST experimental optical flow**, the default is still NVIDIA NVOF. It's not guaranteed to be faster, and the native RTX 5070's 1080p composite test was significantly slower than NVOF, reserved for comparison.

### Use reminders and boundaries

- The PS5 and the computer are connected to the same LAN, and the Account ID and eight-digit code are used for pairing for the first time; subsequently, the saved console is selected. When connecting the handle to the computer, USB takes priority. The input is up to 1080p, 2K/4K/8K is the local super resolution target; the requested bit rate is not equal to the actual sent bit rate from the host.
- OBS window capture Please select **Windows 10 (1903 and above)** manually, do not rely on automatic/BitBlt.
- Experimental features marked in NR, DLSS FG, XeSS, GPU DIS, PSN login, and HDR remain experimental. 1.0.0 is the app version number and does not imply manufacturer certification or that all device/game combinations have been verified.
- Video export does not retain embedded subtitles yet; do not allow multiple software instances to export to the same target file at the same time. Multiple graphics cards, Bluetooth devices, true HDR screens and long-term streaming still need to be continuously verified.
- Runtime components allow users to replace DLLs. Community NR is a modified version, and the signature status is `HashMismatch`; is not a valid signed original.

The seven existing enhanced runtime files are used, and the source code is separated from the runtime components. The package manifest lists the source, version, size, SHA256, signature, and license; it is a release record, not a DLL replacement lock. The corresponding source code, patches and build instructions for FFmpeg and streaming dependencies are provided as additional source code assets, and ordinary users do not need to download them.

## English

Download **Veyra-1.0.0-win64-portable.zip**, extract it completely and run **Veyra.exe**. No SDK or development tools are required. Source archives are optional for ordinary users.

### Changes

- New transparent logo and executable, taskbar and window icons.
- Added **Screenshot** to the Professional toolbar. Saves the latest processed full-resolution image as PNG under **Pictures / Veyra Screenshots**, without application UI, comparison overlays or window zoom/cropping. Native HDR screenshots are not supported yet.
- Fixed PS5 H.264 hardware decoding that displayed only a thin strip, and corrected reuse of hardware-frame resources. Improved chroma reconstruction and scaling, with a compatibility option retained.
- Improved stream-stall detection and bounded reconnection. Fixed audio-clock drift that could cause compensation to grow during play.
- Fixed ineffective DLSS frame generation in some scenarios and missing GPU timings under overload.
- The main chart now shows total enhancement GPU processing time; estimated extra picture delay is listed separately in detailed diagnostics. Neither is measured button-to-screen latency.
- Fixed an end-of-file crash under processing overload. Midstream size changes now stop explicitly rather than writing outside allocated resources.
- Corrupted input no longer produces a false successful export. Export completion validates integrity and can take extra time; cancellation is supported.
- Added experimental **GPU DIS · FAST** optical flow. NVIDIA NVOF remains the default. This implementation was substantially slower than NVOF on our RTX 5070 in a 1080p synthetic test; it is available for comparisons, not advertised as a performance upgrade.

### Notes

Close the previous version before extracting to a new directory. Enhancement presets may be copied from `runtime_local/*.v1` and `veyra.ini`; encrypted PS5 pairing remains in the Windows user profile.

PS5 streaming uses the local network and supports input up to 1080p; higher resolutions are local upscaling targets. Connect the controller to the PC, preferably via USB. Requested bitrate is not guaranteed received bitrate. For OBS Window Capture, explicitly select **Windows 10 (1903 and up)**.

Experimental enhancement, PSN and HDR features remain experimental in application version 1.0.0. This release is not vendor certification. Embedded subtitles are not preserved in video exports; avoid concurrent exports from multiple instances to the same target. Multi-GPU, Bluetooth, physical HDR displays and long sessions are not comprehensively validated.

The seven existing enhancement runtime files are retained. DLL replacement remains allowed; the community NR file has `HashMismatch` signature status. The package includes component provenance, hashes and applicable licenses. Matching FFmpeg and streaming dependency source, patches and build instructions are supplied separately; no proprietary SDK/runtime is added to source Git.
