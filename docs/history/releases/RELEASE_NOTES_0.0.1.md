# Veyra 0.0.1

The first open source and installation-free experimental version.

## This version contains

- Daily viewing mode and deployable professional workbench.
- Video, image and capture device entry.
- Playback, volume, subtitles, full screen, recent files and pro mode comparison tools.
- Optional enhancement, super resolution, frame generation, image export and video export workflows.
- Run directory self-positioning: portable version from `Veyra.exe` The directory where the shader, settings, logs and runtime are read no longer relies on the absolute path of the development machine.
- User-licensed Runtime Pack: Fixed versions of DLSS SR, DLSSG, DLSSNR, RTX Video VSR and FRUC runtimes, with hashes, signing status and license files provided with the package.

## use

Unzip and run `Veyra.exe`. Release build will verify `runtime_local/nvidia/release-runtime-manifest.json` Runtime hashes and signatures listed in; NR and FRUC also verify fixed identities at startup. Compatible RTX environments enable functionality directly. In the event of a verification, driver, hardware or initialization failure, only the affected enhancements are turned off. Players, capture and export can still be started.

NR, DLSSG, and FRUC are community experimental runtimes and do not represent official partnership, certification, or support from NVIDIA. Please do not replace in-package DLLs or copy files from the game directory, driver cache, or unknown sources.

## Known limitations

- This is an experimental release and no claims are made that all GPU, driver, capture card, or high-magnification frame generation combinations have completed long-term validation.
- HDR, AV1 / ProRes export and VFR raw output are outside the scope of this release.
- 3X / 4X frame generation is an experimental feature; the selected magnification does not guarantee that every pair of input frames will generate a valid frame.
- Physical screen scan latency was not measured; capture card, audio, and long-term stability still need to be verified on real devices.
- The Runtime Pack is an independent Release load; if the platform or rights holder requires removal, the Veyra base package can still be released and run independently.

## English summary

This is Veyra's first public source snapshot and portable experimental build. Extract the archive and run `Veyra.exe`. The user-authorized Runtime Pack contains version-pinned DLSS SR, DLSSG, DLSSNR, RTX Video VSR, and FRUC components with a manifest, hashes, signature states, and license files. The release builder validates the listed runtime files, while NR and FRUC validate their pinned identities at startup. Veyra keeps player, capture, and export available when a component cannot run.

NR, DLSSG, and FRUC are community-experimental runtimes. They do not imply NVIDIA endorsement, certification, partnership, or support. This release does not claim universal GPU, capture-device, high-multiplier frame-generation, HDR, AV1/ProRes, VFR, physical-latency, or long-duration validation.
