# Veyra 2.1.5 update instructions

## capture preview

- **Improve the frame generation rhythm after deduplication is enabled. ** For example, when a 40 FPS game passes 60 Hz capture, the arrival interval between adjacent valid frames after deduplication will alternate between approximately 17 and 33 ms. The frame generation in the picture is now arranged according to the content timeline after deduplication, reducing the situation where adjacent frames are fast and slow.
- **Correction of abnormal frame timestamps reported by some capture devices. ** When the original capture callback is stable and the driving timestamp continues to deviate significantly, the preview advances at the actual capture pace. The normal 59.94/60 Hz timestamps are used as usual. Audio sync continues to read the driver's original time.
- **Native data. ** In T911 capture 4K60 NV12, about 40 FPS content, and VFG 3 times A/B, the submission frame rate remains at about 120 FPS, the submission interval P99 drops from 17.33 ms to 9.04 ms, and the interface 1% low median rises from 57.66 to 110.03 FPS. The median time for a real frame to return from capture callback to rendering submission increased from 24.12 ms to 31.54 ms. The above is the software side timing.

## Download and setup

Select the **NVIDIA** or **AMD** portable package that matches the actual graphics card used by Veyra, fully unzip and run veyra_qml_ui.exe. You can overwrite and decompress the same graphics card package after exiting 2.1.4. If unzipped to a new directory, copy runtime_local/user-data-2.0.0 and customized runtime_local/luts from the old directory. The custom data directory is displayed in "Settings → About".

Already installed VB-CABLE can continue to be used. The community experiment enhanced runtimes, versions, licenses and hashes in the portable package are listed in the package manifest.

## English

- Improved frame pacing after duplicate-frame removal for capture preview. Graph-based frame generation now schedules presentation on the deduplicated content timeline, reducing uneven delivery when capturing 40 FPS content at 60 Hz.
- Raw capture preview corrects timestamps when the device reports a persistent mismatch against stable callback cadence. Valid 59.94 / 60 Hz timestamps pass through, and audio sync retains the original driver timing.
- In a T911 4K60 NV12 test with approximately 40 FPS content and VFG 3×, the P99 interval between presentation submissions fell from 17.33 to 9.04 ms at roughly 120 submitted FPS. Median capture callback to Present return for real frames rose from 24.12 to 31.54 ms.
- Exit Veyra before overwriting 2.1.4 with the matching GPU package, or extract to a new folder and copy runtime_local/user-data-2.0.0 and any custom runtime_local/luts. Existing VB-CABLE installations are reused.
