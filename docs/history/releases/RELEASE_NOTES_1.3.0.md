# Veyra 1.3.0

This integration fixes the player, capture audio, color and frame generation after the release of 1.2.0. All enhancements are still turned off by default when starting for the first time, and settings that have been explicitly saved will continue to be retained.

## Player and operations

- Added AV1 software decoding (dav1d) to improve MOV/ProRes and other file playback; file hardware decoding first frame failure can be safely rolled back. Fixed the problem of black screen for some MOVs due to negative audio timestamps.
- Optimize the dragging progress bar: retain the latest target to avoid bouncing back to the old position first; continuously request preview during the dragging process, and do not need to wait for letting go before updating. Actual response is still affected by keyframe spacing, decoding and enhancement speed.
- The progress bar can be dragged in full screen, and the left and right arrow keys can be used to move forward/backward for 10 seconds; the control occlusion, hit range and focus issues have been fixed.
- Reduce video area redraw flicker; normal window size changes avoid unnecessary rebuilding of the entire enhancement chain.

## capture and sound

- Remember the last video device, capture format, audio endpoint, and color selection; restore by stable device ID.
- After capture attempts to reconnect to the same device after disconnection, check the format and reset the processing history; add independent recovery of audio endpoints. The unplugging and plugging behavior of different device drivers still needs to be verified on the actual machine.
- Supports explicit selection of DirectShow audio, capture device built-in audio, or WASAPI recording endpoint.
- Fixed some of the reasons why automatic synchronization was biased by abnormal timestamps, startup backlog, and increasing audio delay during playback; the VRR correlation stated by the user will not be directly regarded as a confirmed root cause.
- Fixed resampling continuity, PCM format parsing and endpoint recovery; fixed the problem of automatic synchronization gradually depleting the audio playback reserve, causing rustling/sizzling sounds along with the music. The real recording comparison of this machine has eliminated the reproduced gaps, which does not mean that all capture cards have been accepted.

## Color and Enhancement

- Fixed color changes caused by SDR input/output curve mismatch when enhancement is turned off, handled by explicit range, matrix and transfer.
- HDR to SDR conversion improves brightness mapping and color gamut compression: PQ gives priority to using valid MaxCLL or master peak, and explicitly falls back when missing; reducing color shifts caused by hard cropping of RGB channels by channels. Converting HDR to SDR does not mean lossless preservation of HDR.
- Fixed the problem that BT.2020 NCL input mistakenly enters the conversion path that only supports BT.601/709, and some exported color metadata issues.
- NR internal processing adds 480p, 720p, 900p, and 1440p, retaining 1080p and native; reducing NR size does not mean reducing super resolution, frame generation, and output size at the same time.
- Fixed the issue where the residual extrapolation of dark parts is excessively blackened when the NR intensity is higher than 1.

## frame generation, performance and recovery

- Fixed the problem that directly selecting frame generation in the fully closed state does not take effect and NR must be turned on first.
- Fixed issues with real-time frame generation clock drift, CPU polling delays being incorrectly factored into the GPU budget, and unstable recovery.
- Real-time DLSS multi-frame generation is submitted based on subframe readiness to avoid waiting for the entire batch to end after the first frame is completed, and then being expired. This machine is compared with the setting 3X: 420 generated frames expired 32 seconds before the repair, 14050 valid generated frames 120 seconds after the repair were all submitted, expired 0, and the stable segment showed submission of 180fps. This data does not represent all graphics card performance or screen scan measurements.
- The frame rate on the right is unified as display submission; the detailed panel distinguishes processing output, original frame/generated frame submission and expired discarding to avoid processing output of 180fps covering up insufficient output.
- Fix GPU timing sample consumption and stage aggregation. The precise GPU time consumption within XeSS is still unmeasurable, and the total enhancement time consumption clearly does not include this part.
- Improved attribution and degradation of NR/SR/FG/optical flow faults; basic playback can be restored and retried in the same session after XeSS presentation failure.
- Fixed the problem of legitimate swap chain mode being mistakenly rejected, and the problem of directly entering the error when ResizeBuffers is temporarily occupied, involving OBS capture and PS5 connection initialization path. The feedback device still needs to be retested.

## Export

- Fixed the issue where the pop-up window where no location is selected when clicking Export in some states.
- Improve error handling and logs for export end count, package closing, verification, and file renaming to facilitate locating 99% failures; do not claim to have cured all original file failures not provided by the feedback provider.
- H.264/HEVC video export and HEVC Main10 HDR export are retained; there are no new AV1 or ProRes encoding exports.

## Support borders and downloads

download `Veyra-1.3.0-win64-portable.zip`, decompress and run Veyra.exe. The other two source ZIPs rely on the corresponding source code, and ordinary users do not need to download them.

Full Dolby Vision RPU/enhancement layer output, Atmos object rendering, or Dolby/DTS stream passthrough are not yet available. Some DV files are only played with explicitly compatible base layers. NR/SR does not claim model native HDR inference when using HDR base preservation and SDR proxy. The specific performance of RTX30/40, different HDR screens, OBS, PS5 and capture devices may still be different. Smooth Motion continues to be managed by the NVIDIA App, and the software provides startup guidance.

## English

Veyra 1.3.0 integrates fixes since 1.2.0:

- AV1 playback through dav1d, improved MOV/ProRes compatibility, safe initial hardware-decoder fallback, and a fix for MOV black screens caused by negative audio timestamps.
- Latest-target seeking and previews while dragging; fullscreen seek controls and left/right 10-second shortcuts; reduced repaint flicker and unnecessary graph rebuilds.
- Remembered capture devices/formats/audio/color settings; same-device reconnect and independent audio recovery; explicit DirectShow/embedded/WASAPI audio selection.
- Capture synchronization, startup backlog, continuous resampling, PCM-format and playback-reserve fixes. A reproduced music-correlated crackle was eliminated in local recording comparisons; this is not universal hardware acceptance.
- Correct SDR code-value handling, metadata-aware HDR-to-SDR luminance mapping and gamut compression, BT.2020 NCL handling, and export color metadata fixes.
- NR internal 480p/720p/900p/1440p options alongside 1080p/native; fixed excessive shadow darkening above strength 1.
- Standalone FG activation, live clock/budget recovery, per-subframe readiness for live DLSS MFG, clearer submitted-versus-produced FPS, timing collection and backend recovery fixes.
- More resilient swapchain negotiation/resize for capture hooks and PS5 initialization; export-dialog and finalization diagnostics improvements.

Download the portable ZIP; the two dependency-source ZIPs are for developers. Enhancements remain off on fresh installs. Full Dolby Vision, Atmos rendering, Dolby/DTS passthrough, AV1/ProRes export and precise internal XeSS FG timing are not added. Hardware-specific limits remain. Runtime identities are unchanged; FFmpeg now includes dav1d and retains the PS5 H.264 slice patch.
