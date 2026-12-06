# 4a Multi-layer NR low-resolution whole chain candidate

before cefbaec/checkpoint/perf-nr-4a-low-chain-before-20261004. Fixed upstream SAOG0721/Magpie 27c5df91177a29b33be612e98274169f3d2fca49/ v0.6.9-experimental, GPL-3.0; exact cpp/header/license and URL/SHA receipt E:/项目/Veyra/deps/saog-magpie-research-20261003/4a-27c5df91177a29b33be612e98274169f3d2fca49-receipt.json. Source code comments and THIRD_PARTY_NOTICES are marked item by item.

Select "Keep independent residual parameters of each layer" according to this authorization: only 2/3 layers have the same internal size and non-time domain SDR list map, and the first layer is reduced from the original image to L0; each layer applies its own total/darken/brighten/color/luminance at low size, and the next layer borrows the low-size result; exports an LN-L0 bilateral upsampling stack back to the original full-size base map, and the complete full-size protection area is retained. Existing single layer, different size, node/interleave, NR before SR, time domain/HDR/AMD keep the original path, and the supported parameters will not be removed.

The initial entry only isolates the test ENV VEYRA_TEST_NR_LOW_CHAIN, which is not enabled by default, and there is no production UI yet. Single-layer paths will not be replaced with multi-layer chains requiring different screens. Feature creation/history is still independent for each layer, retaining fresh-list constraints, and does not copy the upstream list batch evaluation. Memory budget checks are kept conservative and do not put pressure on video memory.

Build first, then test: frame-by-frame SHA is the same for single-layer and incompatible combinations, real multi-layer debug/PTS/number of layers and effects are not lost, independent residual changes are reachable; normal Qt2/3 layer A/B/B-off interleaved test is total enhancement and Residual, not only the last NR field. Multi-layer full image PSNR/difference and reviewable comparison images are retained and will not be opened by default without manual image quality confirmation. Fallback when there is no gain, correctness failure, or unacceptable visuals and retain evidence of failure.

## Complete diagram/controls and numerical changes

`nr-low-chain.py B2d B4a-native-v2`A total of 20/20 passes for each off/on of 10 combinations, 800 complete PNG/image SHA/PTS are retained, and 0 debug/device removal. The number of NR Evaluates for each source frame is equal to the actual number of layers, and NR evaluation is not omitted to pretend to speed up; the size is verified by the resource Desc. The four groups of single-layer 720p/single-layer NR+SR4K, hybrid 480→720, and dual-layer time domain NR have exactly the same 40 frames each on/off. Six groups of 40 frames each including dual/triple-layer 720p, dual/triple-layer 1080p+SR4K, protected area, and independent residual editing all have pixel changes. This is a topological change and is not called "completely identical pictures." The residuals of each layer were modified individually on the source frame 10/20/30 and were actually queried correctly.

`nr-low-chain-quality.py B4a-native-v2`Verify that the PNG decoded RGBA SHA is equal to native CSV one by one, and the alphas are all consistent. The central 25%–75% of the protected area is strictly consistent across all pixels (0 differences per frame). Full-frame RGB8 PSNR median: Dual 720 52.56dB, Triple 720 49.25, Dual 1080+SR 53.86, Triple 1080+SR 50.98, Protection 54.45, Editing 53.97; the median changed pixels are about 36%–73%, mostly small numerical changes, but the maximum channel difference is up to 81/255, so image quality cannot be judged based on PSNR alone. Qualified.

Complete comparison HTML: E:/项目/Veyra/logs/perf-nr-20261004/B4a-native-v2-quality/review.html; comparison.json contains frame-by-frame differences, alpha, protected areas, the original 800 PNG and all raw receipts are retained. In this round of visual inspection, the 39th frame of dual NR+SR is fully reduced to 2048 pixels for comparison. There are no large-scale black blocks or geometric damage. This cannot replace the original size of details/motion and user manual acceptance. v1 failed because the fixture did not initialize COM, causing the first PNG to fail. After v3 built and repaired COM/RAII, the v2 test passed, and the original failure log was retained.

## Ordinary playback test and rejection decision

`py -3.11 -B scripts/perf/nr-low-chain-normal.py B2d B4a-normal-v1 2-sr 3-sr`: 12/12 The normal playback process is completed. M1 natural 1080p30, NR internal 1080p, DLSS SR4K, FG off, normal GPU priority; each group is 50 seconds, three rounds of staggered off/on. No additional GPU programs, no artificial memory pressure, fixed EXE/DLL/QML SHA before and after the same. Receipt: E:/项目/Veyra/logs/perf-nr-20261004/B4a-normal-v1-summary/comparison.json, artifacts.json and 12 sets of original logs.

| Three-round median, ms | 2nd floor off | 2 floors on | 3 layers off | 3 floors on |
|---|---:|---:|---:|---:|
| Enhanced overall rolling mean | 18.319 | 18.120 | 25.029 | 24.873 |
| Finally NR GPU P95 | 7.237 | 7.110 | 7.352 | 7.227 |
| Final residual GPU P95 | 0.824 | 0.615 | 0.836 | 0.607 |
| GPU ready P95 | 20.094 | 19.664 | 27.374 | 26.509 |
| Success Software Present Interval P99 | 33.9865 | 34.0154 | 33.9853 | 34.0306 |

The overall decrease is only 1.09%/0.62%, and the final residual decrease is 25.36%/27.39%. The partial decrease in residual cannot be written as an increase in the speed of the entire chain. The overall off range of the three layers is 25.001–25.043, on24.642–24.914; the cross-round changes have exceeded the median return. All sources skip 0, but the tail is not improved: the maximum interval for two layers is off69.739–75.9344/on70.7844–75.4162ms; for three layers, it is off78.7401–113.9344/on110.5396–113.4787ms. The video memory is about 2512→2433MiB in two layers and 3039→2831MiB in three layers. It is a memory saving and cannot replace the fluency gain.

Decide to reject keeping this candidate as a product path and explicitly fall back. The reason is that the complete time-consuming benefit is small and the presentation is not improved. With the numerical changes of the whole image (up to 81/255) and the semantic changes of independent parameter execution, no artificial image quality has passed; it is not claimed that all numbers are negatively optimized. 800 PNG, complete quality report, normal playback log, candidate source code and EXE archive for traceability, and failure evidence will not be deleted.

Another positioning is R0: the graph CPU of the three-layer on-r1 source304 is 109.950ms, of which the last snippetEvaluateFeature is 108.279ms; corresponding to the last NR GPU is about 6.7ms. This is a long frame of a CPU call at runtime. The GPU execution time cannot be passed off as the entire call or the root cause has been fixed.
