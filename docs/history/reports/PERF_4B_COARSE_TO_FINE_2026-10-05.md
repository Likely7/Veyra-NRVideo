# 4b: Verify the existing layer-by-layer size and combination of thick first and then thin (2026-10-05)

## start boundary

starting point `b88fa573bad9773b68b55a8759d6a1c514cd2e82`. NVOF prefetching for 5b has been rolled back, no frame generation NVENC two frame/event optimization retained. The current B2d directory is still a rejected candidate binary and must be recompiled from the current source code before it can be used as a product of this node.

4b The required layer-independent resolutions already exist in `NrLayerEditor.qml`, `GraphDescription.h` In the compiled layer-by-layer size contract, no additional models or scheduling paths are created. This node only quantifies the trade-offs for normal playback and provides optional recommendations in the shared NR editor. The user has requested to cancel the built-in presets; no new mandatory presets will be added, the number of layers, parameters or existing choices will not be automatically changed, and existing capabilities will not be counted as new algorithm income.

## Measurement and Judgment

- Fixed M1 native 1080p30 files, RTX 5070 / 616.56, existing Lecram raw bytes, 1280×800 window, normal GPU priority. No extra load or memory pressure.
- Same current product: two-layer 1080/1080 vs. 720/1080; three-layer 1080/1080/1080 vs. 480/720/1080. Play normally for 50 seconds three times each, recording the real configuration, actual NR creation size, enhancement interval, last layer NR P95, residual, presentation interval, frame skipping, video memory, CPU and abnormally long frames. The time consumption of the last layer of NR does not pretend to be the time consumption of the entire chain.
- The native fixture only calls the product's source/graph/sink, using the D3D12 debug layer. Each combination is performed twice with 40 frames each, and the real seek is performed to 10 seconds and reset in the middle; the full RGBA hash verification of each frame is consistent with the configuration rerun. Frame-selected PNGs compare changes to different configurations and also save the source color base without NR. Diagnostic readback does not enter the product playback chain.
- Reducing the size of the front layer will change the picture; pixel difference and PSNR only describe the difference from full-size NR and cannot prove that the image quality is better. Image quality acceptance is not declared and the default is not changed without manual confirmation by the user. If there is no clear time-consuming benefit, no performance recommendation will be written.
- Existing exports are still processed at native sizes, and independent residuals and protections for each layer are maintained. GPU tasks are serialized, construction and timing do not overlap, and a single test process does not exceed 300 seconds.

## Archives and original evidence

Start work, fixture candidates and results are commit/tag/bundle respectively. The output is unified `E:/项目/Veyra/{build,tests,logs,tmp,archives}/perf-nr-20261004/`;The results, actual commands and failure records are added to this article and WORKLOG. Existing capability verification passes are reported separately from new algorithm optimization retention.

`build-nr-mixed-v1` The current source code build passes (step 27).`B4b-native-v1` No NR runs natively through 40 frames/debug0, but the Python receipt stage uses Windows path separators to generate inventory keys, and then press the slash key to read, and a KeyError occurs; no NR measurements are entered. After unifying the inventory key to as_posix, use a new v2 directory to run it completely, retaining v1 logs and not overwriting the failure evidence.

`B4b-native-v2` The native 40 frames without NR also passes, but the script incorrectly assumes that the source epoch is fixed from 1 to 2, and the direct source.seek(10 seconds) falls exactly on 10 seconds. The actual open initializes epoch to 2, and after seek it is 3; decoding starts from the 8.333 second key frame, and the player has the responsibility of discarding to the target PTS. This fixture verifies the actual epoch changes and PTS breakpoints, record requests and drop points, without changing the source product contract. Also use the new v3 directory to retain complete evidence.

## Actual measurements and conclusions

`nr-mixed-native.py B2d B4b-native-v3` A complete set of 9 sets of 360 frames passed; the four NR configurations ran 40 frames twice each, and the full RGBA hash, size, PTS, epoch and sequence number rerun were consistent. Eight NR runs and one base run all have true seek/reset, D3D12 error/corruption0, and device status S_OK. EXE SHA256 `972e0d6a41db40a3bd9c0f1d9c26e3a21ac8a97e26a8606c7ca8634a07d6ee05`. The actual size of 480p after taking an even number is 852×480, not 854.

`nr-mixed-normal.py B2d B4b-normal-v1` Three rounds of interleaved 12/12 normal playback passed; the actual number of layers, sizePolicy, NR resource creation and normal priority verification passed, and the complete EXE/DLL/QML list remained unchanged before and after running. The following is the three-round median of the 10–48 second steady-state rolling observation; not the overall P95 obtained by merging all single frames.

| combination | Enhanced interval mean ms (range) | Last layer NR P95 ms | GPU readyP95 ms | Presentation interval P99 ms | Process WDDM usage MiB |
|---|---:|---:|---:|---:|---:|
| Two layers 1080/1080 | 14.644 (14.511–14.645) | 7.151 | 16.034 | 34.0640 | 1512 |
| Two floors 720/1080 | 11.461 (11.452–11.637) | 7.118 | 12.537 | 34.0204 | 1351 |
| Three floors 1080/1080/1080 | 20.996 (20.955–21.071) | 7.184 | 22.643 | 33.9796 | 1976 |
| Three floors 480/720/1080 | 14.150 (14.131–14.159) | 7.047 | 15.210 | 34.0156 | 1562 |

The two-layer configuration of the same product saves the enhancement interval by 21.74%, and the three-layer configuration saves 32.61%; the NR of the last layer is still about 7.1ms, which is not mysteriously faster. The residual P95 of the 2nd layer is 0.281→0.279ms, and the 3rd layer is 0.281→0.287ms. The residual does not decrease steadily; only the NR of the front layer and the existing first layer associated optical flow size are reduced. The performance of P99 has not changed significantly, and the CPU has no stable income. GPU-query saves the peak memory of the whole card in JSON and cannot pretend to be the usage of this process.

In the second round of two-layer native, there was an actual submission gap of 2790.970ms, the preview skipped 84 frames, the main engine-stall control/scheduling was 2790.008ms, and the device was not removed; this round was retained as it is, and was not deleted to beautify the results. Other sources skip 0. All combinations also exhibit 67–115ms graph submission long frames near source 303/304. They are left for R0 troubleshooting and cannot declare fluency complete.

Downsizing is an image quality trade-off: select 6 frames for comparison, 2-layer PSNR40.68–42.62dB, maximum RGB difference 161/255; 3-layer 34.51–35.97dB, maximum 193/255; alpha is 0 difference. The two full-image contact sheets have been checked, and they are not completely black or misaligned. The user's manual image quality acceptance has not been obtained. These numbers are not relative to the quality scores of real images and do not apply the combination to the user by default.

**Conclusion: The existing layer-by-layer size contract of 4b is satisfied, optional suggestions are retained, and no mandatory presets or engine algorithms are added. ** The shared NR editor only prompts you to try combinations and the picture will change when there are multiple layers. AMD has not tested and does not provide this suggestion. The existing single-layer paths, parameters, output dimensions and native export rules remain unchanged. UI translation/full product inspection is included in UI/R0, and this article does not replace its return.

Original evidence:`E:/项目/Veyra/logs/perf-nr-20261004/B4b-native-v3-summary/{artifacts,completed,summary}.json`, `B4b-normal-v1-summary/{artifacts,completed,comparison}.json`; Each round of profile/console/player/timing/meters is retained independently. image quality Full size PNG and HTML are `E:/项目/Veyra/tests/perf-nr-20261004/B4b-native-v3-quality/review.html`, contact form`2-comparison.png`/`3-comparison.png`. There is no stress test on this node.
