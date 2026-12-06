# Veyra 2.0.0 - Local Stability Test Package

This package uses the official version number 2.0.0, starting from main `aafdeb061e45ae8cdaebfaf68e16c3d589771c05` Fully built; includes the current mainline QML interface, multi-language, export queue, multi-audio tracks/subtitles, PC and Xbox streaming, etc. The canceled Game Plus/RTSS adaptation changes have not been added and have not been released publicly.

## run

1. Completely unzip to a new writable directory and run **veyra_qml_ui.exe**. Do not overwrite old versions; no Qt, SDK or development tools installation is required.
2. First keep the enhancement effect turned off, confirm the picture and sound of the file or capture card, and then turn on NR, super resolution, and frame generation one by one.
3. The settings for this version are saved separately from the previous version. The pairing or login identities of PS5, PC, and Xbox cannot be distributed casually in the package; do not put your own configuration and account directory into the sharing package.

## Stability testing recommendations

Play continuously based on actual daily material, try all-off, NR, super resolution and common frame generation methods; repeatedly pause/continue, drag progress, switch to full screen, and change film sources. Pay attention to whether the video memory continues to increase, whether the audio/video gradually shifts, and whether the closed program can exit normally.

Retry the export queue, cancel and retry, MP4/MKV audio tracks and subtitles; capture card and PS5/PC/Xbox streaming need to be tested on the corresponding device. When an exception occurs, record the time, graphics card/driver, material specifications, and switch combinations and retain them. `logs/veyra-qml.log` and the same directory `veyra-crash-*.dmp`. Logs and dumps may contain local paths and are not automatically uploaded.

## known boundaries

- **RTSS / Game Plus injection compatibility issue has not been fixed. ** This machine has seen device loss when opening videos under RTSS; D3D11 interface control crashes under XeSS. Please turn off their injection into Veyra when testing this package; this does not mean that the adaptation is complete.
- According to historical feedback, the memory growth of RTX 4070S NR TDR and some 5060 Ti has not been fixed in this round. Passing the short-term test does not mean that it is stable for a long time, all graphics cards or all capture devices.
- Community NR, frame generation optimized kernels, 30/40 series compatibility, FSR 4 ML and streaming still retain their respective experimental boundaries. Version number 2.0.0 does not represent official NVIDIA/Intel/AMD/Microsoft certification.
- "Loaded" on the component page comes from the static manifest and is not a substitute for actually enabling the log. See document by document `release-runtime-manifest.json`; It is an audit list by the publisher and does not restrict users from replacing the runtime library by themselves.
- Comes with `veyra-source.zip` This is only a snapshot of the Veyra source code; the complete corresponding source code and construction materials for new dependencies still need to be completed before public distribution. There are no public uploads for this round.

Automatic regression and actual operation results are attached separately. `STABILITY_REPORT.md`. Items that are not tested will not be written as passed.

## This update: OBS compatibility and new icons

Settings → General and Appearance added "OBS game capture compatibility" (off by default). Modifications are saved immediately; when you need to switch the current drawing mode, "Need to restart the software" pops up, select "Yes" to exit normally and restart, select "No" to retain the current session and take effect next time it is started. Restarting will stop the current playback/streaming; when exporting, please wait until the export is completed before restarting.

Compatibility mode uses software-drawn UI, partial shading/blurring is simplified, and D3D12 video and NR/SR/FG maintain the original path. OBS game capture For video, please use Windows 10 (1903+) window capture to record the entire interface. Users have confirmed that the previous candidates are valid; the four enhancement combinations have passed a total of 720 zoom short tests, which does not mean that they are all stable in the long term or across hardware.

This package integrates new EXE icons with rounded corners and gradient black background and Qt window/taskbar icons. The source code is based on the above main plus local isolation repair, not an unmodified main snapshot. Not released publicly.
