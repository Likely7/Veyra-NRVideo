# No changes to AMD NR switch: Reproduced resource handover bug and test candidates

Both the 1080p file and the XSX log have the same deterministic error: NR is performed and composited to the source size result, but the normal NR → FSR sequence causes FSR to re-read the original frame, and the final output discards the NR changes. First frame/breakpoint rewind without effective optical flow also reads the original image. These two issues have been fixed in this round and pixels have returned through the shared GPU link; RX 9070 XT/HIP and real XSX streaming are still to be retested by users.

## Evidence and Reasons

User veyra-qml(37).log (SHA256 b0e8ce013adf600fd033133e26235fc2cf195612e9f39085ed04bb3f71ac90bf) records RX 9070 XT, file 1920×1080/23.976 and stream 1920×1080/60. Both are NR → residual(source) → FSR SR(3840×2160) → XeSS FG, FSR enumeration selected 4.1.1. The NR switch triggers the setting version application and graph reconstruction; AMD session 1–5 has successful enqueue, HIP=1, modules_ok=62, shared synthesis record, and file NR timing is about 11.1–11.47ms. This shows that work has been performed, but does not mean that the results have been presented.

In EnhanceGraph::runSr, when it is not split and there is no independent pre-SR color correction, the FSR color parameter is pointed to srcRgba_; srStageInput() which already contains NR residual, protection and boundary color correction should be used. Ordinary blit also only selects the boundary when split or toning exists. Code already exists in released 2.0.5/main af5bfc3; git -S traces back to the 2.0.0 integration of 4fbc2b0, which is not introduced by the current VFG/Blackmagic candidate. This traceback only shows the first appearance of Git and does not guess the specific editing moment of the historical author.

Production changes are only made to EnhanceGraph.cpp: FSR color uniformly takes srStageInput; normal scaling uniformly reads existing descriptor 18 and sets the read status. NR inference, model, FSR provider selection, XeSS/DLSS/FSR/VFG frame generation, decoder, capture and shader have not been changed. This fix corrects the result path and does not claim a reduction in AMD inference time.

The old AMD test provider copies the input as it is, and the original image is the same as the NR output, so it cannot detect "subsequent misreading of the original image". The new test marker is a determined linear FP16 color (0.5, 0.125, 0.0625). The GPU delivers it according to the original ABI after uploading it once, which is obviously different from the sRGB code of the source (32, 96, 160); the final present texture must retain this change. The test provider is only used for testing and cannot be included in the product package. There is no new pixel readback or CPU wait for normal playback.

## native authentication

This machine is RTX5070, and the real FSR provider is 3.1.5; AMD NR uses the C ABI provider only for testing, and the test-specific graph only replaces the AMD manufacturer access conditions. Manufacturer access remains unchanged. The results below are not a substitute for AMD/HIP, FSR4.1.1 image quality/performance or real Xbox network streaming acceptance.

| examine | result |
| --- | --- |
| Same non-identity test before fix | Six NR-before-SR use cases failed; both NR and FSR were executed, and the final image was still the original image; the maximum 8-bit code error of the expected marker was 156 |
| 10 handover use cases after fix | All passed, the maximum code error at the sampled position is 0; including 23.976/60fps synthesis timestamp, single/double layer, time domain, NR zero intensity, NR off, SR→NR comparison, normal zoom and optical flow first frame/breakpoint rollback |
| 1080p→4K handover | Synthetic 1920×1080/60fps PTS input, 3840×2160 output, 2 resets, 6 NR/4 real FSR execution passes; not an actual XSX playback performance test |
| Original 7 GPU identity synthesis use cases | Single/dual/four-layer and time domain switching all pass; maximum error per pixel is 0 |
| Original 3 4K export image use cases | NR off/single layer/dual layer, full 3840×2160 output and internal 1080p budget all passed; this is not an actual encoding export test |
| D3D12 debug | There are 0 ERROR/CORRUPTIONs before and after repair, and the device survives. |
| C ABI/failure handling regression | 62 items, 0 failures, including old ABI, manufacturer rejection, missing runtime library, bad function table, enqueue failure |
| Existing effect chain check | 264 PASS, finally all checks passed |
| Product cold start/basic file playback | 13.140 seconds, exit 0, 26 Qt/FFmpeg modules are loaded from the candidate's own directory; no QML/engine ERROR, independent E disk profile, default effect is turned off |

Commands (all in this round of E drive worktree, python is native 3.11, -B does not create source code pycache):

```text
python -B scripts/acceptance/amd-nr-fsr-build.py build-before veyra_amd_nr_graph_tests veyra_lmxxf_nr_tests veyra_effect_chain_tests
python -B scripts/acceptance/amd-nr-fsr-tests.py pixels-before before
python -B scripts/acceptance/amd-nr-fsr-build.py build-after veyra_qml_ui veyra_amd_nr_graph_tests veyra_lmxxf_nr_tests veyra_effect_chain_tests
python -B scripts/acceptance/amd-nr-fsr-tests.py pixels-after after
python -B scripts/acceptance/amd-nr-fsr-tests.py abi-after abi
python -B scripts/acceptance/amd-nr-fsr-tests.py chain-after units
python -B scripts/acceptance/amd-nr-fsr-package.py prepare
python -B scripts/acceptance/amd-nr-fsr-package.py cold cold-after
python -B scripts/acceptance/amd-nr-fsr-package.py final
```

The two builds were 77.094/81.829 seconds exit0 respectively; the GPU test 3.812 seconds exit1 before the repair was a clear expected failure, and the exit0 was 2.500 seconds after the repair; ABI 0.390 seconds, chain 0.031 seconds. All serial GPU tests, no competing loads, ≤300 seconds per process, ≤900 seconds build. The logs and JSON receipts of each step are in E:/项目/Veyra/logs/amd-nr-fsr-handoff-20261007; the build is in build/the same task, the test/profile is in tests/the same task, and the temporary directory is in tmp/the same task. The original log copy contains private session data, leaving only the private evidence directory and not entering the source code and portable package.

## Candidate and actual machine retest

- Local portable directory: E:/项目/Veyra/test-packages/amd-nr-fsr-handoff-20261007/Veyra-2.0.5-amd-nr-test-AMD-win64-portable
- Portable ZIP: the above directory name.zip; corresponding source code: Veyra-2.0.5-amd-nr-test-source.zip in the same directory.
- The EXE shows version 2.0.5-amd-nr-test, SHA256 c57ef5fa2db6d297d5f9393b45c5866faa1504a7ffabe9621d52f91d2ecc6b9b.
- The official 2.0.5 AMD runtime/model/license/patched FFmpeg original bytes are used; the previous VFG cc22e88 and Blackmagic4294341 candidate changes are retained in the package. Updated EXE, existing Blackmagic interface/notice and current round of instructions/manifest, without replacing NR DLL, model or FSR runtime library. The shader in the package is the same file by file as the build/shaders used in this GPU test.
- The final audit is written by amd-nr-fsr-package.py final to E:/项目/Veyra/verify/amd-nr-fsr-handoff-20261007/final-check.json after packaging, including source code correspondence, ZIP CRC and each payload hash, candidate/original package isolation and check that the test provider is not included in the package. The master branch and the other 32 working trees are maintained.

Please completely unzip to the new directory, first use the original 1080p video and the same preset to maintain the NR→FSR sequence, and confirm that turning on/off NR can change the same segment or pause frame; then retest XSX1080p60. It is necessary to first confirm that the NR layer and FSR are enabled, and the total change intensity is greater than 0. When comparing, you can temporarily turn off automatic picture control and set the total change intensity to 2 to reduce the interference of protection parameters to offset changes; restore personal settings after the test. The switch requires graph reconstruction and waits for the status to be completed before judging.

## Another independent record with restrictions

There are another 6 times of D3D12VA send_packet -22 in the XSX log. After the hardware decoding restart still fails, the software decoding is rolled back and the frame is restored. This cannot explain that normal local files also have no NR changes, and the decoding path has not been changed in this round; if the outgoing frame is abnormal during the test, it is necessary to continue to collect evidence according to this independent fault.

Self-examination confirmed that the repair did not bypass production AMD access, and did not successfully replace enhanced pixel proof with identity output or Create/Enqueue; NR off, zero intensity and SR→NR control all maintained the original image/expected results, and the original multi-layer and 4K output were not truncated. There is no independent reviewer or AMD real card acceptance record. Physical Blackmagic compatibility, previous continued growth in NVIDIA memory, and higher VFG magnification limits still retain the original candidate boundaries. In this round, only local test candidates will be submitted, and the official release version will not be changed.
