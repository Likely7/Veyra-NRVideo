# Veyra 2.1.3 local beta

## This update (relative to 2.1.2)

- RTX video super resolution base and second super resolution use "medium" by default; when switching to each RTX version from DLSS/FSR for the first time, it also starts from mid-range, and the saved gears and presets are retained.
- The NR enhancement variation amount and picture control are manually set, and each can choose mesh or list. The four axes of change are combined with the total slider, and all nine items of manual screen control are retained; the value, undo, default and original parameters are saved and shared.
- Fix the pop-up menu text jumping back and forth by 1 pixel under software drawing; retain the original animation style and GPU drawing remains unchanged.
- Fixed full screen progress bar drag being canceled.
- NVENC exports H.264/HEVC periodic IDR and synchronizes it with the GOP, and restores the random jump index of the file.
- RTX30 VFG experiment is compatible; RTX40/50 retains the native path.
- RX7000 NR multi-GPU identity matching and HIP device selection are fixed, and worker diagnosis is completed.
- RTX video super resolution is divided into standard, high bit rate, and streaming media; the gears are low/medium/high/super high, and streaming media provides medium/ultra high. Dual super resolution The second time, you can independently select the version and gear, and it is compatible with super sampling.
- NVIDIA Low Latency only displays a red high load warning when "On + Enhance" is selected, and is hidden when "Off" and "On" are selected.

## use

Select the NVIDIA or AMD package according to the graphics card, completely unzip it to a new directory, and run veyra_qml_ui.exe. The first time effect is turned off by default, and there is no personal configuration in the package.
To migrate settings, first completely exit the old and new versions, and then copy the old directory runtime_local/user-data-2.0.0; for custom LUTs, copy runtime_local/luts. Keep the old directory for reference. The included test startup script uses independent configuration; to accept the migration settings, directly open the EXE in the decompression directory.
High bit rate/streaming media only amplifies, same size enhancement uses standard. New models may be slower to initialize for the first time. RTX30 VFG and AMD NR are still verified based on actual graphics cards, and the performance or stability of all models is not guaranteed.
For package identity and components, see package-manifest.json and release-runtime-manifest.json; for build and testing, see docs/BUILD_2.1.3_TEST_2026-11-06.md. This time it is only for local testing and has not been released to GitHub.
