# PS5 SDR dark areas suppressed: causes, fixes and verifications

Code baseline main `33dfdf71`; After that, only the README download volume of the remote end is updated (to `f9e954ab`), local integration preserves these updates; users provided feedback on darkening of PS5 Remote Play SDR for 2.1.9/current main. The suggestions in the screenshot were adopted after checking the source code and this round of GPU testing, and were not directly applied to its global shader replacement experiment.

## Reasons and modifications

Old PS5 SDR input settings `displayReferred709=true`, but no `preserveSdrCodeValues`. So share pictures with `pow(rgb,2.4)` Decoded, the SDR output is encoded with sRGB again, and the two curves are not inverse to each other. Shadows and midtones are already darkened before entering the boost effect, and turning off RTX Video HDR does not remove this source-side conversion.

Fixes focus on `RemotePlaySource`: Initial color contract extraction is a method common to connected and native tests; H264/H265 SDR preserves BT709 source metadata and sets a reversible sRGB working representation. Each frame determines the SDR code value strategy based on the actual parsed transfer; the 8-bit SDR fallback requested by HDR turns on the strategy, and the 10-bit PQ/HDR and HDR decoder reset are explicitly turned off. Ranges, matrices, gamuts, host requests, enhancement algorithms and global BT.1886 shader branches are maintained. old `--remote-yuv` Test bug BT.1886→sRGB expected instead independent post-matrix RGB code value reference.

The "preserved code value" here occurs after YUV range/matrix conversion, does not skip limited/full expansion, does not pseudo-write BT709 metadata to sRGB, and does not modify monitor gamma or user brightness settings.

## This round of actual testing

Task directory `E:/项目/Veyra/{build,tests,logs,reports,tmp}/codex-ps5-sdr-code-values-20261119`. Build target:`veyra_qml_ui`, `veyra_remoteplay_source_tests`, `veyra_yuy2_color_tests`, `veyra_hdr_color_tests`, `veyra_capture_color_tests`, `veyra_source_fidelity_tests`. Really patched FFmpeg, verified Chiaki stage, Qt, libdovi and existing running components are used.

| examine | result |
|---|---|
| Complete Windows product with six-target build | success. The initial test reference code modification omitted curly braces, causing compilation failure. After the repair, build-20261119-025700 exited with 0; the original failure log was retained. |
| real RemotePlaySource + software/real D3D12VA hardware decoding | The 8-bit SDR fallback and 10-bit PQ requested by H264, H265 SDR, and HDR all pass; the source metadata's SDR preserve=1/workingTransfer=1, and PQ preserve=0. Contains initial contract, reordering PTS, software hardware decoding pixel comparison and failure fallback. |
| GPU old strategy negative comparison | The same shader/graph, only restoring the old input strategy, 601/709 × limited/full four groups exceed the correct reference, the maximum error is 13/255, the test exits 1 as expected. This exit code is not counted as a product failure or ignored. |
| PS5 SDR contract after GPU fix | The maximum error of the same four groups is 1/255, and the actual readback error shown in the figure is 0; exit 0. |
| File/sample | The 1080p grayscale/single pixel, different rendering paths and zoom regression of NV12 and planar passed; the maximum entrance error is 0.575342/255, the single pixel error is 0, and the planar results are consistent. |
| capture/OtherHDR | Existing HDR regressions such as YUY2 GPU color, capture metadata, PQ/HLG/HDR matrix/tone mapping/native round-trip all pass. |
| Run stage | The cold start/exit was successful, and 89 shaders were independently verified to have no mismatch after synchronization. |

`TESTS.json` Recorded 8 positive regressions and 1 negative control of the old strategy, all in line with expectations. Mathematical calculations are recorded in `TRANSFER-MATH.json`, such as RGB 26→old 13/new 26, 51→old 40/new 51; these are conversion calculations and synthetic GPU references, not real PS5 optical measurements.

The test code stream consists of `make-source-fixtures.py` Locally generated: H264, 8-bit HEVC and 10-bit PQ; no connection/preemption of real PS5, no reading of host credentials or changing of real configuration. The running stage is copied independently from the pre-order private stage, **no hard link**; the source code/SDK/binary is isolated from the official release ZIP. The actual procedure is in `tests/.../app/veyra_qml_ui.exe`, is local 2.1.9-ps5-sdr-test, no new package has been released.

## Boundaries and Delivery

HDR check covers built-in PQ/HLG/color and round-trip testing, and does not perform HDR NR/SR/FG samples that rely on external libraries.

This round proves that the source color contract, real software hardware decoding and shared GPU output correct the conversion error; no real PS5/Chiaki/display comparison by users in the same scenario has been carried out, and no image quality acceptance of all hosts, drivers or displays has been claimed. There are no changes to global shader transfer-3 behavior, default contracts from other sources, or HDR effect settings.

Fix local submission and integrate local main. Remote push/Release is not included in this screenshot request. The source branch and build source work tree are retained, and the complete command/receipt and SHA are reported in the current round report directory FINAL.json.
