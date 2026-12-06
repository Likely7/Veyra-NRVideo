# VFG / AMD NR slimming acceptance (2026-10-04)

This cycle is in `codex/runtime-size-20261004`, baseline `fc2ca716`, archive/scheme first and then construct.
Only the VFG dependency loading and local packaging/verification scripts were modified, without changing the model, HIP core, HDR algorithm or function level.
Contains minimalist window pixel gap repair; HDR/DV PR #13/#14 is still waiting for approval, not merged into main, not pushed, not released.

## Size and deletable range

| part | Original running directory | New running directory | deal with |
| --- | ---: | ---: | --- |
| VFG | 497,894,432 bytes (474.83 MiB) | 210,788,400 bytes (201.02 MiB) | Removed nine unused NPP DLLs totaling 287,106,032 bytes (273.81 MiB, 57.7%). |
| AMD NR | 615,032,656 bytes (586.54 MiB) | Same as original | 186 weights, 2 mappings, 62 HIP cores and original fallback retained. |

The original VFG package integrates the general CUDA/NPP image processing library. The current front-end directly packages the encoded shared CUDA buffer.
NvCVImage_Transfer/NPP conversion is not called; PE import/delay-import is consistent with the actual process module check.
The five reserved files are cudart64_12.dll, NVCVImage.dll, nvngxruntime.dll, NVVideoEffects.dll,
nvVFXVideoFrameGeneration.dll, original SHA/signature/bytes unchanged. Small nvngxruntime reserved, not trimmed for 84KB expansion.
The 207MB VFG plug-in is a necessary component to run. It does not need to disassemble the PE or quantify the model. All 2X–8X and three qualities retained.

AMD's `noise.f32`(201,326,592 bytes) is the model input noise table;`normalized-output.f32`
(33,554,432 bytes) is the time domain sampling reciprocal table. The upstream production path is actually read, and deleting it will break the operation.
Only two pairs of 7KB shaders were found to be exact duplicates; their aliases were existing path contracts, retained, and not changed for a few KB to be loaded upstream.
Default skip blocks also cannot be used to delete weights accordingly: other settings/fallbacks may still be used and cannot be proven safe without RX9000 natively.
It does not introduce runtime self-extraction, download dependencies, crop the graphics card architecture, or reduce accuracy.

Lossless compression sample 450,593,392 bytes (AMD two tables/one weight/VFG plug-in): ZIP9 277,853,065 bytes,
7z LZMA2/32MiB 166,108,485 bytes, 40.2% smaller than the same sample ZIP. Samples cannot pretend to be full package sizes.
Complete 7z and ZIP of the same payload are eventually provided; official numerical/SHA/independent decompression results are in the delivery directory `DELIVERY.json` / `DELIVERY.md`. 
7z only reduces the transfer size, the amount of resources after AMD decompression is not reduced; each file must match the original SHA after restoration.

## current reality check

Actual machine RTX5070/driver 616.56; not feedbacker 616.92. All child TEMP/TMP/CUDA cache is on drive E,
VFG/native/export/UI child PATH Windows only, no SDK path, no NPP file.

- Fresh build step 481: QML, native VFG, NVENC probe, settings, exit0. Already C4244 warning not masked.
- native 720p and 3840×2160, 463 checks / 0 failures each: RGBA8/RGB10A2, triple quality, 2X–8X,
  The seven outputs are different, the lens identity is cut, the parameters are rejected, the device is alive, and the debug errors check is passed.
  Two-process observation only loads five VFG components from the reduced run directory, without NPP.
- settings 331 checks / 0 failures, save/restore to keep the original enumeration contract.
- All 21 real D3D12 NVENC HEVC exports of 720p30 passed, 16–64 frames, 60–240fps, and duration/audio tracks were accurate.
- 2K30 AVI + native 4K NR + highest SR4K + VFG8, 24→192 / 60→480fps, all runtime passed with cancellation and missing.
- The real export of cudart alone is missing: Record LoadLibrary failure, exit1, and no final file. This is a correct rejection, not a successful export.
- GUI hot switching/list↔node/DLSS6↔VFG8/seek/resize/pause recovery, preset and restart, and basic playback recovery for missing libraries passed.
  Standalone High8 worker still outputs 64 frames/240fps after changing parent process to Low2; log confirms freeze quality=2.
- AMD original 529 record file-by-file hash, real C ABI144 bytes/ABI1, 62 module layout verification passed.
  caps.hip=0, this machine does not have RX9000; HIP inference is not performed, and it cannot be called AMD image quality/performance/stability acceptance.

6 cases of minimalist new EXE score DPR regression passed, right/bottom native gap0. Finally, the 2076 payload + manifest independent decompression SHA passed.
The official 7-Zip26.03 CRC/compatibility passed; the VFG real run/restore/missing and High8 worker in the package under Windows-only PATH passed,
GPU/software each has six pages of background alpha255 and normal exit. All load hashes are consistent before and after running.
The version in this file package is a snapshot before package assembly, and the final report/delivery index is in the same directory as the package to avoid repeatedly changing the package for its own hash.
Currently applying SHA256 `88597f61c8d01105533927859726815aaf3c67034e71bddf17852fb13c341bfc`. 

## final complete package

| product | bytes | MiB | SHA256 |
| --- | ---: | ---: | --- |
| Preferred 7z/LZMA2 256MiB dictionary | 523327604 | 499.08 | dcb38d16f59d9578b66d1f759092c2d5dd5c95606c3411c863cd5eb5fea5d94f |
| Alternate ZIP/deflate9 | 943265095 | 899.57 | 40b44bfea5d358fa94cc9cb6bbd303e11c18cc861471847c2bed9086bd3c4b98 |

Original complete VFG ZIP1151602649 bytes / 1098.25MiB → 499.08MiB is preferred, and the transmission volume is reduced by 54.56%.
This is cutting out unused dependencies and switching to a lossless compression format. It cannot be said that the AMD model itself has shrunk by 54.56%.
The 32MiB dictionary saves 7z728771789 bytes; the 256MiB dictionary further saves 205444185 bytes (28.19%).
The two NR DLLs align 146966128/165840496 bytes in the 1MiB chunk to be the same (88.62%); large dictionaries are reused across files.
Do not merge, patch or omit any running DLLs. About 256MiB of additional dictionary memory is decompressed, the running video memory/memory does not change due to this, and the ZIP backup is maintained.

Product code archive `2df6dd729b9fe7d32ed41753ab3422e5cc7eda0c` / `checkpoint/runtime-size-code-20261004`. 
The final report/acceptance script source code commit, project source code ZIP and verified complete bundle can be found in DELIVERY.json; the product code remains the same.
Desktop status/working is consistent with index patch/11 untracked source code, main66cd3e5, and original 2077 payload hash.
A single PowerShell command to clean up the intermediate compressed package of this round and decompress/test the APP copy was automatically rejected for approval and was only blocked by policy without details.
The command was not executed, retried or bypassed, and the copies remained in the task directory on drive E, which did not affect delivery/verification; they could not be reported as deleted.

## Untested and recurring locations

Not tested: RX9000 actual reasoning/color/performance/long-term stability, Xbox real machine with sound/long-term stability, RTX40 real card, 616.92,
HDR colorimetric, real display DPI movement, physical display rhythm/end-to-end delay, VFG video image quality AB and long-term stability.
These items will not be extrapolated if the software passes the short test. The original high magnification High preview budget/frame skipping behavior is retained, and the source frame is not lost during offline export.

run `python -B scripts/acceptance/runtime-size-*.py`;Commands/results in WORKLOG.
All build/tests/logs/tmp/test-packages/verify/archives are located in `E:/项目/Veyra/<purpose>/runtime-size-20261004`. 
Models/DLLs/SDKs are not included in the source code Git; fixed sources/licenses are retained as they are, and public release and auditing of complete third-party source codes are not included in the scope of local delivery.
The user requires that the computer be shut down after archiving is completed, and this will be executed only after all deliveries and necessary checks are completed.
