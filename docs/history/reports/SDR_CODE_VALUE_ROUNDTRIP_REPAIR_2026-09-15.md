# The SDR effect is all turned off and the color is darker: end-to-end repair

## Feedback and reversal of old conclusions

When users compared the same video with other players, Veyra still looked darker after turning off all effects. The current running program is confirmed as `out/build/audio-continuity-repair-20260915/veyra.exe`. The previous batch changed the file BT.709 working decoding to BT.1886 ideal black point (power 2.4), but the SDR output is still sRGB encoding, and the two are not reciprocal. This is a code value conversion error and cannot be used as a basis for "greying fixed".

Previous batch `SourceFidelityTests::expectedGray` The same calculation of BT.1886→sRGB is a wrong expectation: it can be confirmed that the execution is consistent, but it cannot be proved that the output without enhancement is loyal to the original signal. Withdraw the conclusion in the general repair plan that the gray correction in the file is correct; the old approval log is only used as historical evidence.

## independent recurrence

User original file `C:/Users/123/Downloads/OpenAI-This_is_GPT-6_Astra__10368kbps-20260906113552.mp4` It is 1920×1080 H.264/yuv420p, without range/matrix/transfer/primaries tags. The production analysis presumes limited/BT.709, assuming it is written to the log. There is insufficient information to treat this presumption as a color space confirmed by the original author.

The new check calculates RGB code values directly from the decoded YUV by limited range expansion and BT.709 matrix, and compares it pixel by pixel with all effects turned off and the same resolution GPU output. This expectation does not call the production transfer function and does not calculate any contrast compensation. At the same time, read the actual rendering buffer and check whether the color is modified in the later stage. The hardware decoding reference only reads back the decoding plane in diagnostics, no readback is added to the production chain.

Before repair:

- The end-to-end maximum error from grayscale 0 to 255 is 13.1233 levels, and both planar YUV and NV12 failed.
- The original video was searched to the same first frame 60 seconds later, and the soft/hardware decoding PTS was both 513137900; the maximum RGB error was 13.3126 levels, the average absolute error was 6.74098 levels, and the average signed error was -6.74098, all of which failed.
- The maximum error of the graph output to the swap chain buffer is 0, indicating that this example does not show that the blit changes color again.
- Original video check exit code 1:`logs/sdr-file-before-20260915.stdout.log`;Grayscale first red test `logs/sdr-roundtrip-before-20260915.stdout.log`. 

## repair contract

Ordinary desktop SDR playback retains the RGB code values after range expansion and matrix conversion by default. The unified linear working diagram is still used, and the input uses decoding that is reciprocal with the existing sRGB output. The source BT.709 label cannot be directly rewritten into sRGB, and a compensation curve for naked eye parameter adjustment cannot be added to the output end.

- `ColorDescription::preserveSdrCodeValues` Clearly distinguish desktop code value retention policies from source transfer metadata.
- File enables this policy; capture maintains the existing untagged SDR behavior, correcting the bug in the previous batch of 2.4 branches when explicit BT.709 was added.
- This policy only affects the working interpretation of BT.709 SDR; this rule does not apply to PQ/HLG, linear input, and BT.2020 wide color gamut paths. The existing reference display strategy of PS5 remains independent. There is no actual measurement of PS5 source in this example, and we cannot declare it correct or wrong based on this result.
- Output, NR proxy, screenshots and export still reuse the original shared image. The new log also records source transfers, code retention policies, and actual work transfers.

Modified files include `FramePacket.h`, `ColorMetadata.h`, `MediaFileSource.cpp`, `CaptureMediaType.h`, `CaptureCardSource.cpp`, `EnhanceGraph.cpp`, as well as source fidelity, SDR color patching, and capture color contract testing. New `tests/integration/FileSdrRoundTripCases.h` Performs real media hardware decoding and render buffer comparison.

## Verify command and status

```powershell
cmd.exe /c out\build\veyra-build-x64-release.cmd
# run-short-test.ps1 package, the following use cases are limited to 90 seconds
out/build/audio-continuity-repair-20260915/veyra_source_fidelity_tests.exe <User original file>
```

Build `logs/sdr-roundtrip-build-20260915.log` exit0,75/75. After the user closes the application, the EXE in the same candidate directory is actually replaced.

- After repairing, check exit0 with the same file:`logs/sdr-file-after-20260915.stdout.log`. Soft/hardware decoding is the same as PTS513137900, the maximum error is 0.629614 levels, the average absolute error is 0.256191 levels, the average deviation is -0.0670757 levels; the maximum gray-scale error is 0.575342 levels; the graph is output to the exchange chain error 0. The error includes FP16 and 8-bit output quantization, and does not pretend to be mathematically lossless bit by bit.
- HDR/SDR/ capture GPU color patch:`veyra_hdr_color_tests.exe`, 90 seconds upper limit, exit0,`logs/sdr-repair-hdr-regression-20260915.stdout.log`. Covers existing PQ/HLG, full/limited, flat/P010, native HDR/SDR mapping and four SDR input packaging.
- `veyra_repair_contract_tests.exe`: 137 items failed 0,`logs/sdr-repair-contracts-20260915.log`. First misuse does not exist `veyra_capture_color_contract_tests.exe` Name, the test is not actually executed; then press CMake real target `veyra_capture_color_tests.exe` When re-running, the remaining exit codes from the previous PowerShell will not be regarded as success.
- `git diff --check` exit0, only existing newline prompt.

Candidate EXE SHA256 `EFA748C7F7D64DF3E9ECE814CE56D2015BC976192F00195443C2B0E17A8EDA96`, the entrance is still `out/start-user-issues-candidate.cmd`. The running components have not been modified, released or replaced in this round.

The display settings/ICC/driver video processing of other players have not been compared item by item, so we do not claim that the final pixels of the screen are completely consistent with all players; this time, we first require that the ineffective SDR link within the software does not change the code value without authorization. Real card capture/PS5 and feedback screen retest were not performed.
