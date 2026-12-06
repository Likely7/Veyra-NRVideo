# HDR gray link review

Follow-up construction: The user has authorized the replacement of HDR→SDR mapping. For the current implementation, special project results and the acceptance of the entire package to be completed, see [HDR→SDR repair record](HDR_TO_SDR_MAPPING_REPAIR_2026-09-15.md). The following is a previous audit, which is retained retrospectively and does not mean that the new mapping has not yet been constructed.

## Conclusion and scope of this round

The user asked to check whether the previous HDR graying was also an error curve. The actual output mode was unknown at the time of feedback, and the original HDR media or logs from the feedback user were not obtained. Cannot deduce the BT.1886/sRGB error from SDR and HDR has the same error.

This round of checks covers the input range of native PQ/HLG, YUV matrix, linear working unit, output encoding and real swap chain buffer; it also checks NR base recovery, NR+video SR+DLSS FG, and the hardware decoding input of a local synthesized HDR video. The HDR picture curve has not been modified, and the contrast offset is not used for unknown reasons.

Conclusion: No systematic brightness increase or dimming of the native HDR link was found within the test range. HDR conversion to SDR has the limitations of fixed mapping and simple color gamut cropping; this is different from the confirmed SDR error and cannot yet be identified as the root cause of the feedbacker. Evidence must be collected separately for native HDR and converted SDR.

## Current actual link

1. PQ: Limited/full range expansion → BT.2020 NCL YUV to RGB → ST2084 EOTF to absolute nits → BT.2020 to linear BT.709 → except 80, as scRGB working unit.
2. HLG: After range/matrix conversion, inverse HLG OETF restores the scene light, and then presses the OOTF of 1000 nits reference display and gamma1.2 to obtain the display brightness. The HLG reference peak is currently fixed and does not read the actual monitor peak.
3. FG-free native HDR: FP16 scRGB is presented directly, 1 represents 80 nits, retaining negative color gamut components and highlights greater than 1.
4. FG native HDR: The working color gamut is converted back to BT.2020 and PQ is encoded, using the RGB10/PQ exchange chain; the reference picture only encodes PQ at the corresponding boundary. No duplicate sRGB encodings were found.
5. HDR to SDR: Cut off negative components in the linear BT.709 domain, normalize to 203 nits, perform brightness shoulder compression based on a fixed 1000 nit peak, and finally crop the RGB channel to 0 to 1 and encode sRGB. When turning on enhancement, do this conversion first, and then enter SDR enhancement.
6. Native HDR enhancement: NR/Video SR uses an SDR proxy for model processing to synthesize model changes back to a preserved HDR base; this is not model native HDR inference. Zero-agent changes should maintain the original base, and the test covers this invariant.

Windows scRGB unit check: [Microsoft Advanced Color documentation](https://learn.microsoft.com/en-us/windows/win32/direct3darticles/high-dynamic-range). HLG/PQ definition check: [ITU-R BT.2100](https://www.itu.int/rec/R-REC-BT.2100). These standards describe conversion definitions and do not replace testing of this product.

## New independent GPU checks

`tests/integration/HdrNativeRoundTripCases.h`,Depend on `veyra_hdr_color_tests` implement:

- The PQ input contains 0, 0.005, 0.1, 1, 10, 80, 100, 203, 400, 1000, 4000, 10000 nit neutral blocks, BT.2020 primary colors and mixed colors; HLG is generated with corresponding scene signals and interpreted according to the reference display of BT.2100.
- There are 16 combinations of limited/full, P010/flat 10bit, scRGB/PQ output. The HDR10 format is independently verified by turning off NGX and selecting the FG output format. These 16 format checks cannot be claimed as actual frame generation verification.
- The expected value is recalculated from the quantized source YUV according to the double-precision matrix and standard formula; native HDR requires restoring the source brightness and is not expected with a fixed tone mapping code.
- Increase `VideoPresenter::presentedResourceForTest()`, reads back the real HDR swap chain buffer, accurately compared to the graph output; only called by integration tests, playback/export does not add readback. The returned reference must be released before resize/close.

final `logs/hdr-native-hlg-audit-20260915.stdout.log` exit0: 

| input/output | >=1 nit channel maximum relative error | Figure output → rendering buffer |
| --- | --- | --- |
| PQ→scRGB | 0.0868% | completely consistent |
| PQ→RGB10 PQ | 0.524% | completely consistent |
| HLG→scRGB | 0.0893% | completely consistent |
| HLG→RGB10 PQ | 0.648% | completely consistent |

The maximum absolute error of scRGB near-zero color components (including components of highly saturated colors after matrix cancellation) is 0.126 nits, which is not equal to pure black uplift. FP16/PQ10 quantization is retained in the result and no claim is made to mathematical losslessness. Testing covers buffering before device composition and does not measure physical screen brightness or display color processing.

## Enhancement and file verification

- `veyra_hdr_enhancement_tests.exe 1`:exit0, NR actual 20 frames, test highlight 1003.75 nits; zero proxy changes, near black/wide color gamut base and JXR backtest passed.`logs/hdr-audit-nr-20260915.stdout.log`. 
- `veyra_hdr_enhancement_tests.exe 3`:log final `pass=1`, NR20/SR20/generated 18,1000 nits test highlight 998.932 nits.`logs/hdr-audit-sr-fg-20260915.stdout.log`. After the session tool is interrupted by the user, the handle becomes invalid and the process is subsequently confirmed to have exited and the final log is read; the unretrievable exit code is not written to 0.
- `veyra_hdr_enhancement_tests.exe 1 0 out/hdr-audio-fixtures/pq-tagged-51.mp4 1`: 90 seconds upper limit, exit0; real FFmpeg D3D12 hardware decoding and NR20 frames, highlight 1003.75 nits,`logs/hdr-audit-file-hardware-20260915.stdout.log`. This video is a local composite fixture of the project, not a feedbacker movie.
- `veyra_hdr_color_tests.exe` At the same time, the return of the previous SDR/capture/PQ/HLG color blocks is completed; the new use case can take up to 90 seconds.

Failed midway: The test called the non-existent makeReadbackBuffer for the first time. After the compilation failed, it was changed to explicit READBACK resource creation. For the first time, a fixed 0.1 nit neutral error limit was set for the 10,000 nit FP16 output. It exceeded the accuracy that the format could express and failed. The relative deviation was judged based on FP16 accuracy instead. original failure `logs/hdr-native-audit-20260915.stdout.log` reserve. Formal thresholds and measurement values are listed in the source code and logs. Failure results are not deleted and passed.

## Confirmed limitations and follow-up plans

HDR→SDR cannot maintain absolute brightness equality with HDR screen output, hue/gamut mapping must be explicitly selected. The existing fixed mapping is not driven by the display or the actual peaks of each file. It applies the same compression to all materials, and colors that exceed the reference peak may be clipped; cutting off the negative BT.709 component first will also change the brightness and hue of wide-gamut saturated colors. When there is no actual problem material, we cannot declare that all graying has been located based on this gap alone.

If the feedback is confirmed later, the SDR path will be adopted:

1. Obtain the clip in question and the actual output route, and compare the same frame range, color gamut, brightness and crop ratio.
2. Treat MaxCLL, master peaks and missing/outlier values separately, do not equate the master display peak with the actual maximum brightness of the content, and do not blindly let metadata control the screen.
3. Clarify the target SDR reference white and output curve, and use brightness and color gamut mapping through independent reference comparison; add stable peak estimation when necessary to avoid frame-by-frame twitching.
4. Native HDR bypass must continue to pass this round of identity checks. The acceptance of conversion to SDR requires a clear reference implementation/known target grayscale and color mapping, rather than just copying the shader formula.

New diagnostics added in this round: The file first frame records the master brightness, MaxCLL/MaxFALL and its frame/stream source; missing is clearly -1. The figure records the actual PQ/HLG decoding, working unit, HDR/SDR output and whether fixed mapping is applied. Only the obtained information is recorded, and missing values are not written as the real 1000 nits. Does not modify the current mapping strategy, running components, or system HDR switches.

Pending acceptance: Feedbacker's actual file/capture/PS5; cross-monitor HDR status changes; actual display brightness; unlabeled or mislabeled HDR media. This round of pass cannot be expanded to cure all HDR graying.

## local delivery

Final full target build `cmd.exe /c out\build\veyra-build-x64-release.cmd` exit0, `logs/hdr-audit-product-build-20260915.log` (38/38). `veyra.exe out/hdr-audio-fixtures/pq-tagged-51.mp4 --no-nr --no-sr --no-fg --smoke-seconds 3` After 30 seconds short test package exit0, log `logs/hdr-audit-gui-20260915.log`. The previous round of complete delivery was not repeated because this round of product changes only added logs and test-specific readback interfaces, and did not change the rendering behavior; the relevant GPU and GUI verification of this round are as above.

This time the actual GUI of this machine is `hdrInput=true hdrOutput=false forceSdrPreview=false`, automatically select to convert to SDR; 30 frames, failed=false, NR/NVOF are both 0. Note that "opening HDR file" does not automatically mean "HDR output is in progress". This is not proof of the status when the feedback occurred, nor can it be relied upon to determine the cause of the Windows switch or monitor hardware.

Candidates are still `out/build/audio-continuity-repair-20260915/veyra.exe`, SHA256 `1CAC34939919C19EEF1FF271857159E8786AD2EF1BA7FCA5CBD6EBE394DC6321`,Entrance `out/start-user-issues-candidate.cmd`. Source code/test/documentation is submitted locally and does not include SDK, logs, fixtures or running components; it is not pushed or released.
