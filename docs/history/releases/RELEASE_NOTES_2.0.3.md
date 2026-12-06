# Veyra 2.0.3

## Chinese

The running packages are divided into **NVIDIA** and **AMD** according to the graphics card. Select the corresponding package for the graphics card actually used by Veyra, decompress it completely and run it `veyra_qml_ui.exe`. Both packages use the same program, and the player, capture, streaming, and image/video export are completely retained. To run, you only need to download a graphics card package; the source code package is only for recompilation.

- **NVIDIA package**: Retains three versions of NVIDIA NR, DLSS/RTX super resolution, RTX Video HDR, DLSS frame generation, NVIDIA VFG, FSR3.1 and XeSS; does not carry AMD NR. The original FSR3.1/4 shared components are retained according to the user's decision to add, and NVIDIA's FSR4 option is still grayed out.
- **AMD package**: Preserves lmxxf AMD NR, FSR4/FSR3.1 compliant, and XeSS; does not carry NVIDIA NR, NGX, VFG, or CUDA runtimes. AMD NR requires RX9000 with driver HIP 7, already carrying full 0.39 models/kernels.
- **Unavailable functions are retained and grayed out**: NR version four, super resolution algorithm, frame generation backend, RTX HDR, optical flow selection and node addition use unified capabilities to judge and display the reasons. Restoring an old preset/session will turn off unavailable effects and preserve parameters; direct setup and export of presets will also check capabilities.
- **NVIDIA VFG**: 2X/3X/4X/5X/6X/7X/8X full magnification and low/medium/high gears, access to preview, preset, restart save and independent video export worker. Trim nine unused NPP libraries, reducing the unpacked size by approximately 274 MiB. High 8X has high computational cost and cannot guarantee real-time 240fps; offline export maintains complete processing.
- **Xbox**: Complete WASAPI startup after audio configuration, add bounded reconnection recovery and diagnosis. Server shutdowns/session disconnections in user logs may still occur; there is no long-term Xbox test this round, and there is no claim that the network root cause has been eliminated.
- **Video export bitrate**: Edit the effective bitrate and submit it immediately, modify other options and keep the draft, completely verify and freeze the worker settings before starting the export, fix the automatic jump back to the default and the direct export being mistakenly rejected.
- **Small aircraft compatibility**: Repair the transparent background of the software drawing interface; retain compatible drawing and opaque backgrounds. The NVIDIA App graphics plug-in injection is no longer directly determined as the cause of the crash and intercepted; real GPU/running errors continue to be recorded.
- **Minimalist Mode**: Repair the black border caused by the few pixels on the right side of the native video window during non-integer scaling, and process it according to the actual client area coverage and edge cropping.

NR/frame generation is still an experimental capability with clear boundaries. AMD NR internally has a maximum 1080p pixel budget, HDR, native 1440p/4K NR export is not yet supported. The actual NVIDIA test machine is RTX5070/driver 616.56; AMD RX9000 inference, RTX40, user 616.92, Xbox real machine sound/long-term stability and screen end-to-end delay have not been accepted by the real machine. The software submission frame rate is not equal to the physical display frame rate. HDR/Dolby Vision PR #13/#14 On hold for this round.

## English

Choose the **NVIDIA** or **AMD** portable package for Veyra's active GPU, extract with 7-Zip and run `veyra_qml_ui.exe`. Both use the same full player; download one GPU package to run, source assets only to rebuild.

- NVIDIA keeps its three NR runtimes, DLSS/RTX SR, RTX Video HDR, DLSS FG, native VFG, FSR3.1 and XeSS; AMD NR assets are excluded. The existing shared FidelityFX 2.3.0 runtime is retained by explicit user choice; FSR4 ML remains disabled on NVIDIA.
- AMD keeps lmxxf NR 0.39, FSR4/3.1 compatibility and XeSS; NVIDIA NR/NGX/VFG/CUDA files are excluded. AMD NR requires RX9000 and driver HIP 7. Its complete weights/kernels are retained.
- Unsupported choices stay visible and disabled with an actual hardware/component reason in List/Node mode. Restored configurations retain their parameters but disable unavailable stages. Direct settings and export presets also enforce availability.
- VFG supports every 2–8X multiplier and Low/Medium/High, including preview, persistence, presets and isolated NVENC export workers. Nine unrelated NPP libraries are omitted (about 274 MiB unpacked). High 8X is expensive and does not promise real-time 240fps; offline export keeps all source frames.
- Fix Xbox audio startup and bounded session recovery; bitrate edits/reset/validation and frozen export settings; transparent RTSS-compatible UI backgrounds; and the minimal window's right-edge gap at fractional DPI. NVIDIA App injections no longer trigger the removed false crash check; actual GPU failures are still logged.

RTX5070/616.56 was tested. RX9000 inference, RTX40, the reported 616.92 driver, physical Xbox audio/long sessions and physical display latency remain unverified. AMD NR is limited to its 1080p pixel budget and does not support HDR or native 1440p/4K NR export. Submitted FPS is not measured physical display FPS. HDR/Dolby Vision PRs #13/#14 are deferred.

Both packages carry separate identities, licenses and matching [application source](https://github.com/Likely7/Veyra-NRVideo/archive/refs/tags/v2.0.3.zip), [dependency source](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.0.3/Veyra-2.0.3-dependency-source.zip) and [rebuild instructions](https://github.com/Likely7/Veyra-NRVideo/blob/v2.0.3/docs/BUILD_2.0.3.md). Source Git excludes proprietary SDKs/models/runtimes. Experimental runtime distribution is user-authorized, not vendor endorsement/certification. Publisher manifests do not hash-lock user DLL replacements.

## Support & feedback / Support & feedback

<p align="center">
  <img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v1.4.0/docs/images/1.4.0/donate-wechat.jpg" alt="WeChat Sponsored" width="220">
  &nbsp;&nbsp;&nbsp;&nbsp;
  <img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v2.0.0/docs/images/2.0.0/community-group.png" alt="Veyra Communication Group 4" width="220">
</p>

Left: WeChat sponsorship (voluntary, does not affect functionality); right: communication group. The group code is marked in the picture and is valid before **2026-10-09**. Please check the warehouse for updates when it expires.

Left: optional donation; right: community group. QR valid before 2026-10-09.
