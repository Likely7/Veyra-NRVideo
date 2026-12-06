# Veyra 2.0.2 local complete test package · 2026-10-04

This is the complete portable package, unzip it to a new directory, double-click `veyra_qml_ui.exe`;No need to install Python or develop SDK.
Keep the original test package for rollback and do not directly overwrite files when the old package is run. 7z is a smaller download, ZIP is a backup, with the same functions and loads.
7z can be completely decompressed with decompression software that supports LZMA2; you cannot just run the EXE dragged out of the compressed package.

Includes Xbox audio/reconnection, export bitrate editing, RTSS compatible background and NVIDIA App misdetection fix, AMD NR,
VFG all 2X–8X/low, medium and high quality, and pixel gap repair on the right side of the minimalist window. The historical 2.0.2 version number has not been upgraded as an official new release.

- VFG: Select NVIDIA VFG in the professional list "frame generation"; the node mode is from the same source, and the default is mid-range. Only RTX40/50 range, this machine only has 5070 short test.
  High-end 8X is expensive, and the preview may be downscaled/skipped according to the budget; offline export is fully processed. Submitted FPS is not physical screen FPS.
- AMD NR: The NR version of RX9000 shows "RX 9000 · lmxxf (experimental)" with assets located at `runtime/amd-nr`. 
  NVIDIA graphics cards continue to be shown in three NVIDIA NR versions; AMD models will not get support running on the 5070.
  AMD's internal maximum 1080p budget does not support HDR/ultra-budget native 4K NR export. Requires AMD driver's own HIP operation support.
  The resources/ABI have been verified. RX9000 inference and long-term stability still require real card feedback.
- VFG only removes unused NPP from the current path and does not change the plug-in/quality file; AMD production table/weight/two HIP architectures retain the original bytes.
  Lossless compression only reduces the transmission size; the model still occupies the original space after decompression. For GPU, model and host unqualified items, see the acceptance document.

This round of HDR/Dolby Vision PR #13/#14 is review only, not implemented or incorporated. The plan is
`docs/HDR_DOVI_PR_REVIEW_2026-10-04.md`: Automatic input recognition, unique HDR effect card in processing area, output status and display calibration.
First repair P5 accurate color/brightness statistics and reset, then make preset/worker compatibility and UI, obtain reference and actual machine evidence, and merge according to user approval range.

This is a local experimental test candidate; not merged main, not pushed, not GitHub Release. The license comes with the file-by-file manifest.
delivery catalog `DELIVERY.md` / `DELIVERY.json` It is the final complete package size, SHA, verification results and source code archive index.
