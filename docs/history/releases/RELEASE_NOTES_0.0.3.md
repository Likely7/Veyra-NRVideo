# Veyra 0.0.3

## Chinese

### renew

- Added NR running version selection: NVIDIA original version is enabled by default, and can be switched to the RTX 40/50 community compatible experimental version included with the package without overwriting the DLL.
- The running version settings are saved with the preset; switching during playback will rebuild the enhancement pipeline, and the previous set of settings will be restored if it fails. Image processing and video export use the selected NR version.
- Added "Live Broadcast Compatible·Experimental" display switch, which is turned off by default; it can switch between standard and experimental exchange chains without detecting or relying on specific live broadcast software.
- Real-time processing status shows the applied NR version and display mode. Old presets are upgraded to default to native NR and standard display.
- Fixed an issue where some Chinese MSVC/Ninja environments could not track header file dependencies to avoid startup crashes caused by mixing different settings structures during incremental builds.
- Updated Chinese and English README, operating component instructions and OBS capture tutorial.

### Download and use

Ordinary users only need to download **Veyra-0.0.3-win64-portable.zip**, decompress it completely and run **Veyra.exe**. No need to install another SDK. FFmpeg-source.zip is the corresponding source code material for open source dependencies, and ordinary users do not need to download it.

OBS Please use "window capture" and explicitly set the capture mode to **Windows 10 (1903 and above)**. "Auto" may select BitBlt and only see the UI; switching the above method has restored the video in the feedback scene. The live streaming compatibility switch is not a substitute for proper capture.

### Validation boundaries

- The two NR running versions have been run on RTX5070; RTX40 real-machine verification is still to be completed, and the community version is not guaranteed to cover all graphics cards or drivers.
- The community NR is a modified version, and the Authenticode status is **HashMismatch**. The original version and the community version are stored independently; for file version, hash, source and uninstall method, please refer to the component documentation and manifest in the package.
- NR and DLSS frame generation belong to **community experimental/community experimental integration** and are not officially certified by the manufacturer or a complete native game integration. The software continues to allow users to replace the DLL themselves without setting a fixed hash boot lock.
- There is no promise to reduce NR time consumption, be compatible with all screen recording tools, long-term live broadcast stability, or generate frame capture rhythm. The overall layout adjustment of professional mode has not yet been implemented in this version.
- The preset is upgraded to v10; settings can be backed up before upgrading, and old software cannot read the new format preset.

## English

### Changes

- Added NR runtime selection: keep the NVIDIA original as default or select the bundled community RTX 40/50 experimental variant without replacing DLLs.
- Saved the selection in presets and propagated it to playback, image processing, and video export. Runtime changes rebuild the enhancement graph; failed changes restore the previous settings.
- Added an optional experimental broadcast presentation mode, off by default, without detecting a specific recording application.
- Added applied NR/runtime and presentation-mode status. Older presets migrate to the original NR runtime and standard presentation.
- Fixed MSVC/Ninja header-dependency detection on localized Windows installations, preventing stale object files and startup crashes after incremental builds.
- Updated bilingual documentation, component records, and OBS capture instructions.

### Download and Capture

Download **Veyra-0.0.3-win64-portable.zip**, extract it fully, and run **Veyra.exe**. No SDK installation is required. The separate FFmpeg-source.zip contains corresponding source material for the open-source dependency; it is not needed to run Veyra.

In OBS Window Capture, explicitly select **Windows 10 (1903 and up)**. Automatic can select BitBlt and capture only the controls. The experimental swapchain switch does not fix BitBlt capture.

### Limits

Both NR variants have been exercised on an RTX 5070; RTX 40 hardware validation remains pending. The community NR DLL is modified and reports **HashMismatch**, not a valid NVIDIA signature. See the included component documentation and manifests for identities, locations, and removal instructions. Runtime replacement remains permitted.

NR and DLSS frame generation are community-experimental integrations, not vendor certification. This release does not claim improved NR throughput, universal recorder compatibility, long-session streaming validation, or verified capture cadence for generated frames. The proposed Professional-mode layout redesign is not included. Presets now use schema v10; back up settings before upgrading if an older version must remain usable.
