# Veyra 2.1.1 update report

This version summarizes the functions and fixes completed by Claude and Codex after the release of 2.1.0. The focus is on post-processing recording, picture rotation, NR size control, as well as capture, frame generation, display and interface links.

## Interface drawing and default super resolution model

- Incorporate software rendering settings: The interface uses software rendering by default, Settings → Compatible with switchable software/GPU rendering, it will take effect after restart; video decoding, enhancement and rendering continue to use the GPU.
- The automatic compatibility rules of OBS and monitoring software are retained, and the settings page displays the current actual drawing method and switching prompts.
- The default super resolution model is adjusted to RTX video super resolution (high quality); the first launch will keep the effect off. Model selections that have been saved will continue to be retained, and AMD/Intel will continue to use the available FSR defaults.

## Recorded and processed images and sounds

- A new entrance for real-time recording of processed images is added, which supports starting countdown, canceling and stopping saving; the recording directly takes the processing result of the player.
- Fixed the asynchronous status and resource release of recording start/stop, the audio and video work queue is bounded, and the encoder and file are correctly ended when stopped.
- Repair the life cycle connection between recording and audio playback, and retain the original sound state of the player.

## Screen rotation and window adaptation

- Minimalist and professional modes add a rotating button, turning it 90° clockwise each time, reusing the same operation in the full screen.
- The playback preview, horizontal and vertical ratio, minimalist window size and mouse coordinates are adapted synchronously with the direction; switching modes, pausing and jumping retain the direction.
- Fixed the problem of the minimalist window repeatedly returning to the horizontal screen ratio after rotation, and the button layout was adapted simultaneously.

## NR manual scaling and video export

- The internal processing resolution of NR has been added to "manual", 25%-100%, 1% step. Each layer can be adjusted independently, and the list and nodes are shared.
- Submit after the slider is released, support keyboard/numeric input, save presets and sessions, and reduce repeated reconstruction of the processing map when dragging.
- Access the community export size patch to fix the issue where video export is forced to restore the native NR size. Both fixed file and manual percentage are executed according to the selected value.
- NR internal size and final encoding size are managed separately: taking the NVIDIA path as an example, select 1080p or 50% NR for 4K video, NR is processed as 1920×1080, and the final export is still at the selected 4K size.
- Fixed multi-layer size and export preset freezing, tasks use the configuration snapshot at startup, and subsequent adjustments to the playback interface take effect.

## Frame generation, refresh rate and HDR status query

- Move the refresh rate/VRR driver query out of the playback thread to fix the periodic blocking and scheduling missed deadlines caused by this synchronous query.
- Refresh rate, VRR and HDR are changed to shared event-triggered queries, cached by monitor, duplicate requests merged, and updated when screen switching and display changes.
- The "Signal" area in the lower left corner of professional mode displays the refresh rate, HDR and VRR in a unified manner, and provides a manual refresh button.
- Fixed the problem of HDR image reconstruction waiting for expired cache; the existing cache is used immediately and updated in the background, and the cache recovery after query failure is corrected.

## AMD enhancements and anti-aliasing

- Fixed an issue where after AMD turns off FSR super resolution, the processing status may still re-enable super resolution.
- Fixed path being rejected by initialization check when NR is enabled for AMD native HDR content. NR is performed through SDR linear proxy, and then the enhancement result is restored to the original HDR base, retaining highlight and color information.
- Adjust list mode anti-aliasing order: perform AA after NR group when NR is enabled to avoid subsequent NR reconstruction overwriting edge processing.

## capture receives and NR closes the life cycle

- Fixed the problem of capture video reception failing to return prepared samples with missing timestamps; legitimate samples with missing timestamps will be skipped after confirmation, and subsequent valid samples will continue to be processed according to the real timestamps.
- Add frequency-limited capture delivery/time stamp diagnostics to facilitate checking of input status.
- Correct the NVAPI module life cycle when switching and closing NR, reuse system modules to avoid conflicts caused by image-by-image uninstallation; improve the shutdown phase log.

## Menu, screenshot, full screen and shortcut keys

- Fix the text position jumping when the menu and drop-down box are opened for the first time: complete the layout before opening and retain the original pop-up animation.
- Screenshot notifications show the real file path after the actual save is complete, and HDR screenshots correctly report JXR format.
- Fixed the window size recovery and minimalist layout jump when maximizing → full screen → exiting.
- Fixed the competition between the playlist and the main window for Esc/Delete/Enter, and unified the key ownership of full-screen exit and control bar lock.
- Simultaneous interface description and translation in Simplified Chinese, Traditional Chinese, English and Japanese.

## Download and upgrade

Download the NVIDIA or AMD complete package according to the actual graphics card used, and run`veyra_qml_ui.exe`. You can choose the following methods to upgrade from 2.1.0. Exit the software and back up user data before operation:

- **In-situ overwriting**: Overwrite the files in the new package of the same graphics card type to the directory where the old version of the EXE is located, retain the original data folder, and continue to use the original settings. When decompressing, make sure the files are placed in the original program directory, rather than in a new directory.
- **Change directories with the computer**: In the old version, open "Settings→About→User Data→Open Directory", and after exiting the software, change the entire`user-data-2.0.0`Copy the folder to the new version`runtime_local`directory. The default full path is`runtime_local/user-data-2.0.0/`. Only migrate this data folder to avoid mixing the old runtime library into the new version.

The configuration is saved with the software directory by default; the new directory will use its own data directory when run for the first time. Use custom`--data-dir`When starting parameters, the path displayed in the software shall prevail.

- [NVIDIA Complete Package](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.1.1/Veyra-2.1.1-NVIDIA-win64-portable.zip)
- [AMD Complete Package](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.1.1/Veyra-2.1.1-AMD-win64-portable.zip)
- [Source code corresponding to applications and dependencies](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.1.1-sources)

This release is a 2.1.1 complete package rebuilt after integrating software drawing and RTX video super resolution default options, Windows file version 2.1.1.0. The manifest retains a record of the package, and the official release time is based on this page.

## Checksum component

Completed 13 sets of directional regression, QML117 passed; a total of four sets of decompression and start-up playback checks for the two packages of software interface/D3D12 interface passed, and the ZIP file passed item-by-item hashing and integrity verification.

The running components and models continue to use the 2.1.0 controlled donor, and the source, version, hash, license and experimental/community tags are retained along with the package. Veyra is an independent open source project, and community experimental components do not represent official certification from GPU manufacturers. AMD NR is suitable for RX9000 and corresponding HIP operating environment.

The SHA256 check value of the downloaded file can be found on the GitHub Release page.

Thanks to the community for providing NR export size patches and usage feedback, and thanks to users who continue to support the project.

## English — Changes since 2.1.0

- Default the interface to software drawing with an optional GPU setting and restart confirmation; video stays on the GPU. New SR selections use RTX Video SR high, while saved selections and AMD/Intel FSR defaults are preserved. Effects remain off at first launch.
- Record the processed picture and player audio, with countdown/cancel controls, bounded asynchronous start/stop and encoder/file finalization.
- Rotate the playback view by90° in Cinema/Professional/fullscreen, with matching aspect ratio, window layout and pointer coordinates.
- Per-layer manual NR processing scale:25–100%,1% steps, saved with presets/sessions. Video export now honors fixed and percentage NR sizes while retaining the selected encoded output dimensions.
- Move display-driver queries off the playback thread. Refresh rate, VRR and HDR share an event-driven cached service and a refresh button in the signal panel.
- Correct HDR-cache waits/recovery, AMD FSR-off state, and AMD native-HDR NR initialization through an SDR-linear proxy with HDR reconstruction.
- Apply List-mode AA after the NR group; acknowledge timestamp-less capture preparation samples without rejecting subsequent delivery; retain system NVAPI across NR teardown.
- Settle popup layouts before opening, preserve the existing animation, report actual saved screenshot paths/formats, restore maximized/fullscreen geometry and scope playlist keys correctly.
- Update all four interface languages.13 targeted regression groups,117 QML tests and four extracted-package startup/playback checks passed.

For2.1.0 upgrades, close Veyra and back up user data first. You can overlay the matching GPU package into the existing executable directory, preserving its data folder. When installing into a new directory on the same PC, copy the old runtime_local/user-data-2.0.0 folder to the same location in the new package; Settings→About→User data opens the actual location. Copy only that data folder to retain the new runtimes. Runtime versions/licenses and community-experimental labels are retained from the audited2.1.0 distribution. The2.1.1 ZIPs are rebuilt with the interface-renderer and SR-default changes; embedded manifests describe their packaging time.

## Support & feedback / Support & feedback

<p align="center">
  <a href="https://discord.gg/c9aREyMj8"><img src="https://img.shields.io/badge/Discord-Join%20Community-5865F2?style=for-the-badge&logo=discord&logoColor=white" alt="Join Veyra on Discord" height="36"></a>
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
  <img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/main/docs/images/community/group-7-20261020.png" alt="Veyra Communication Group 7" width="220">
</p>

Left: WeChat sponsorship (voluntary, does not affect functionality); right: communication group. The group code is marked in the picture and is valid before **2026-10-27**. Please check the warehouse for updates when it expires.

Left: optional donation; right: community group. QR valid before 2026-10-27.

[Veyra Software Knowledge Base / Knowledge base](https://qcnv4i7tnd7l.feishu.cn/wiki/space/7688258025282358221?ccm_open_type=lark_wiki_spaceLink&open_tab_from=wiki_home): A collection of usage documents for four group chats, covering software and capture card FAQs.

## Download verification / SHA256

| complete package | SHA256 |
|---|---|
| NVIDIA | `31a4f9acf34b01c5bfc43d8af5c8de14232089f0b99a9e213a9a7c659c6a0277` |
| AMD | `b78b8a0ceec9d677821432c847684e5caac7005910cd44173725c83e255c5226` |
