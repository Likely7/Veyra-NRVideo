# Veyra 0.0.2

## Download and use

Download **Veyra-0.0.2-win64-portable.zip**, unzip it completely, and run **Veyra.exe**. No need to install additional SDK or development tools. Supports Windows 11 x64; NVIDIA enhancements need to be compatible with RTX graphics cards and drivers, and the main verification device is RTX 5070.

Please use the new directory when upgrading. Migrate old versions `runtime_local/*.v1` and `veyra.ini` Set the file and do not overwrite the new version of the DLL directory. The source code compressed package is not runnable software.

`Veyra-0.0.2-FFmpeg-source.zip` It is the source code and construction data of open source dependencies, and ordinary users do not need to download it.`.sha256` The file is used to voluntarily check the download integrity and does not restrict the software from loading the replaced DLL.

## This update

- Added XeSS 2X preview frame generation option to complement the included XeSS / XeLL running components; DLSS still provides 2X/3X/4X.
- Added 2K and 8K super resolution targets, retaining 4K and aspect ratio; added AMD FidelityFX optical flow option, excluding AMD NR.
- Added an option to process 60fps capture according to 30fps content to reduce repeated processing before enhancement.
- Improve real processing output, effective frame generation, present submission statistics, and centrally display the total software delay and time consumption of each link.
- Capture uses single-GPU thread scheduling, bounded queue and expired frame generation filtering; existing output is still advanced when the input is temporarily cut off.
- Fixed unnecessary source clock waiting when the real card turns off frame generation to avoid extra display waiting caused by late first callback.
- Improved capture audio drift compensation, device recovery and switching fade; fixed file audio endpoint disconnection, pause and seek recovery.
- Fixed professional panel visibility, compact window layout, scrolling and some DPI/drawing issues.
- Removed FRUC backend and components; old defaults migrated to current DLSS/XeSS format.
- EXE adds 0.0.2 version information; running components are placed independently by directory. Allow users to replace DLLs by themselves, no longer using fixed hash/signature locks; the manifest records the original version of this release.

## boundary

NR and DLSS frame generation are **community experimental/community experimental integration** and do not represent official cooperation, certification or support from NVIDIA. Replacing a DLL does not guarantee compatibility; the program still checks the interface and initialization results. XeSS is for preview only, AMD NR, HDR and AV1/ProRes exports are not provided. Native high-resolution NR and high-magnification frame generation can still be overloaded, and software timing does not equal physical display latency.

Local builds and targeted software regressions do not mean that all graphics cards, drivers, capture cards, and long-term stability have been accepted. No homologous physical latency comparison with other players has been completed.

Instructions for use: [Chinese](https://github.com/Likely7/Veyra-NRVideo/blob/main/README.md) / [English](https://github.com/Likely7/Veyra-NRVideo/blob/main/README_EN.md). See the package for components, versions, hashes and uninstall methods. `docs/RUNTIME_COMPONENTS_0.0.2.md` and component list. After exiting, delete the decompression directory to uninstall.

## English

Download **Veyra-0.0.2-win64-portable.zip**, extract everything, and run **Veyra.exe**. No SDK or development tools are needed. Requires Windows 11 x64; NVIDIA enhancement needs compatible RTX hardware and drivers. The main validation GPU is an RTX 5070. Extract upgrades into a new folder and migrate only your settings, not old runtime directories.

### Changes

- XeSS 2X preview frame generation with bundled XeSS / XeLL runtimes; DLSS retains 2X / 3X / 4X.
- 1440p and 8K upscaling targets alongside 4K, with aspect ratio preserved; AMD FidelityFX optical flow is available, AMD NR is not.
- 60-to-30 capture sampling before enhancement for 30fps content transported at 60fps.
- Completed-output and presentation counters, software latency, and per-stage timing in the status panel.
- One GPU scheduling owner, bounded queues, obsolete-FG admission checks, and continued completion during input gaps.
- Removed unnecessary source-clock waiting for physical capture with FG disabled.
- Capture audio drift correction, endpoint recovery, transition fades, and improved file-audio pause/seek recovery.
- Professional-panel visibility, compact layout, scrolling, and selected DPI/painting fixes.
- Removed FRUC and migrated legacy presets to the current DLSS/XeSS format.
- Versioned 0.0.2 executable and separate runtime directories. User DLL replacement is allowed without hash/signature locks; manifests document the shipped components.

NR and DLSS FG are **community-experimental integrations**, not NVIDIA endorsement, certification, or support. Replacement DLLs may be incompatible. XeSS is preview-only; AMD NR, HDR, and AV1/ProRes export are unavailable. High-resolution/high-multiplier combinations may overload the GPU. Software timing is not physical display latency. Software regression does not establish universal hardware compatibility or long-duration stability.
