# PS5 blur: client processing vs. console output boundaries

baseline `082db52`, branch `codex/ps5-source-quality`. Users explicitly request that they no longer rely on the Agent to view images, check the internal software and host limitations, and test the clarity with the user's naked eyes. The new diagnostics added in this round will not be released without modifying the product pixel algorithm, host parameters or runtime.

## current judgment

You can't blame Sony entirely for the severe blurring, and there's no evidence to blame it on "Veyra limiting 100Mbps to 15Mbps." It has been confirmed that the input is compressed 1080p/4:2:0; there are algorithmic quality differences with local normal displays, but this has not been proven to explain all the blurriness reported by users. Low traffic, successful decoding, and being able to identify people are not acceptable image quality standards.

| link | Verification results | What can be explained/what cannot be explained |
| --- | --- | --- |
| Code rate request | UI100000Kbps enters the Chiaki launchspec as it is, and the previous actual machine feedback was 97087000bit/s; 15000 request feedback was 14563000 | Request passed, no 15Mbps clip found; no proof of actual bitrate, quantization accuracy, or visual clarity |
| input compression | Actual H.264/H.265, decoding size 1920×1080, SDR hardware decoding NV12 | Brightness 1920×1080, Cb/Cr 960×540 each; increasing Mbps will not automatically change to 4:4:4 or native 4K |
| Automatically reduce resolution | Veyra `video_profile_auto_downgrade=false`, but the upstream launchspec is still `adaptiveStreamMode=resize` | It cannot be claimed that all adaptation of the host has been turned off; the actual sizes of the previous three rounds were all 1080p, and no size reduction was observed. |
| decoding | RemotePlaySource does not set lowres, skip deblocking filtering, or degrade FAST image quality; fixed avcodec hash still correct | There is no active low-quality decoding switch that has been discovered; the PS5 has not been reconnected to verify all its code streams this round. |
| Shared hardware decoding import | This round of ordinary H.264 files has four frames of soft hardware decoding error 0, and concurrent black and white texture error 0 | Exclude hardware decoding import damage in this test; ordinary files cannot be used to replace the full PS5 real machine regression |
| Turn off enhanced internal dimensions | ResolutionPlan's base/output retains the source size; 1080p will not become 720p due to real-time NR strategy | Fixed sneaky resolution downgrade not found; runtime switching failure not yet covered cannot be ruled out |
| SDR grayscale conversion | The new 1080p single pixel horizontal/vertical thin line and legal range gray scale test passed, the maximum gray scale error is 0.584/255 | No repeated range expansion, full-image low-pass, or brightness accuracy abnormality was found under this contract; it does not prove that all HDR/SDR signal intentions of the host are correct. |
| 1:1 final presentation | NV12 and YUV420P input, two exchange chains, rendering buffer and image output pixel-by-pixel error 0 | There is no additional ambiguity of this normal 1:1 path; the inspection stops at the swap chain buffer and does not include DWM, display, or UI animations |
| Enlarge display | The maximum error between 1080p→1440p/2160p and CPU bilinear reference is 0.547/255 | It is actually a bilinear, not an accidental multiple scaling; the bilinear itself will soften the thin lines. |

## Confirmed local quality differences

### 1. Ordinary scaling is simpler

`shaders/PresentBlit.hlsl` Using linearClamp,`ScaleBlit.hlsl`Different sizes are also bilinear. Without AI super resolution turned on, 1080p still needs to be scaled to a larger video window; this step will inherently mix neighboring pixels. It is two different things from DLSS/RTX Video SR.

Native fixed Chiaki source code `gui/src/qmlmainwindow.cpp` Use the fast/default/high-quality parameters of libplacebo; the upstream current libplacebo default amplification uses Lanczos, the high quality is EWA LanczosSharp, and also contains different chroma reconstruction, tone mapping and jitter options. "None of them turn on NR/SR" cannot be regarded as the same renderer, nor can the visual outcome be guaranteed based on the algorithm name. Online proof that libplacebo is not native to the version running the chiaki binary.

This is a display aspect that can be improved locally. It does not repair the PS5 encoder, nor can it restore details that have been suppressed at the source.

### 2. The chroma sampling location is not included in the contract

`YuvToLinearRgb.hlsl` read directly `chromaPlane[x/2,y/2]`, copies a chroma value to a 2×2 luma pixel;`ColorDescription`/parse not carried `AVFrame::chroma_location`. This is a confirmed gap in reconstruction capabilities, which may result in blocky color edges and phase deviation. It cannot be directly concluded that it causes severe blurring or graying of the entire screen.

For subsequent repairs, the chroma position should be passed explicitly, and Cb/Cr should be reconstructed according to the position, covering the consistency of NV12/P010/planar and software hardware decoding; it is not possible to directly sharpen or blur the chroma regardless of position. Preserve source luminance pixels without denoising chroma interpolation into luminance. The shader color value must be tested independently before the user accepts it.

## Known and unknown on the host side

The actual measurement only proves that the host gives 1080p lossy compression input and different target bit rate feedback. The current request protocol only has verified settings such as resolution/frame rate/codec/HDR/bandwidth, and no verifiable lossless, 4:4:4, fixed QP or forced actual 100Mbps interface has been found; it cannot be claimed to be unlocked by changing the field name.

Sony's 2026-03-17 announcement introduces Portal's 1080p High Quality mode, which clearly increases the bit rate compared to Standard and will take effect after restarting the session. This shows that there is no basis for the statement that "official 1080p can only achieve the current image quality". The announcement does not disclose the client protocol, exact bit rate or encoding parameters. It cannot be inferred that Veyra's 100Mbps request has equivalently enabled this mode, nor can it be inferred that there are hidden magic parameters.

This online Chiaki mainline launchspec still contains `videoEncoderProfile=hw4.1`, `minBandwidth=0`, `adaptiveStreamMode=resize`; Consistent with this part of the local fixed version. The field name alone cannot change hw4.1 to other values, and minBandwidth can be used as a CBR switch. The protocol has not been changed and the network feedback has not been forged.

4:2:0 will reduce color details, but it does not mean that the brightness is only 540p. This alone cannot explain the overall blurry or gray character. HDR/SDR conversion errors are independent items to be compared and cannot be treated as bit rate issues.

## This round of code and actual testing

- new `tests/integration/SourceFidelityTests.cpp`, CMake target `veyra_source_fidelity_tests`. Only combine the shared EnhanceGraph/VideoPresenter and the existing explicit test readback interface; do not create a second set of players, and do not add GPU readback to normal playback. Use self-generated grayscale/single pixel images, no PS5 connection, console operation or saving game screenshots required.
- `cmd /c out\remoteplay\build-source-fidelity.cmd`: Equivalent in MSVC environment `cmake --build out/remoteplay/product-repair --target veyra_source_fidelity_tests -j8`, success; log `logs/source-fidelity-build.log`. Existing dependency detection warnings are unchanged.
- `out/remoteplay/product-repair/veyra_source_fidelity_tests.exe`: About 4 seconds, exit0. Two sets of color/pixel inspections and 12 sets of presentation inspections passed. NV12/planar output is consistent, single pixel edge error 0, 1:1 error 0, 1440p/2160p bilinear maximum error 0.546875/0.5 respectively; log `logs/source-fidelity-result.log`. 
- `veyra_yuy2_color_tests.exe --remote-yuv`: Four groups of limited/full, 601/709 passed, the color reference maximum error is 1/255, the display error is 0; log `logs/source-fidelity-color.log`. 
- `veyra_hw_import_image_tests.exe logs/ps5-p1-1080p30-long.mp4 logs/source-fidelity-hw`: Four frames of soft hardware decoding error 0, two texture array concurrent errors 0, about 5 seconds exit0; log `logs/source-fidelity-hw.log`. The generated diagnostic PNG has not been viewed or submitted.
- Confirm that the development package avcodec-63.dll SHA256 is still `0710F0D87A7FFCC9F998F1A35D0500345F6C66EB9A5A39C51D60D293142BD84F`, retain multi-slice repair. The DLL was not replaced this round.
- The previous evidence of the hardware decoding error between the real PS5 and AU software is 0 `logs/ps5-live-patched.log`; It is clear that this is previous evidence, and this actual machine item has not been implemented again this round.
- There is no NR/FG/SR Create/Evaluate in this round; the new test uses RTX5070 for color conversion and presentation. The product algorithm has not been changed, so there is no new product image quality fix. This round did not check the PS5's real H265 AU software hardware decoding, HDR to the display, and game-time variable bitrate/quantization, nor did it declare that these passed.

## Continuation sequence

1. The client gives priority to complementing the chromaticity position and the comparable normal scaling, maintaining 1:1 pass-through and no AI enhancement; using known pixels to verify that no new damage is added, and the actual clarity is accepted by the user. It does not force users to change scenes and does not preempt the running Chiaki stream.
2. If the host side wants to continue to investigate the source compression, capture the SPS/PPS/VUI/quantization and actual frame size/byte statistics of the same compression sequence, and compare the two decoder values. Save only ignore directories; QP can only serve as a clue to encoding losses, no visual quality can be declared based on QP without the original uncompressed reference.
3. The high-quality model of Portal only lists research clues. You must find evidence of implementation/protocol and actual machine differences before changing and negotiating; the success criterion is not based on full network traffic.

## primary source

- [Sony: Portal 1080p High Quality](https://blog.playstation.com/?p=416772), announced on 2026-03-17.
- [Chiaki launchspec](https://raw.githubusercontent.com/streetpea/chiaki-ng/main/lib/src/launchspec.c), native fixed commit `0e16950165f06e5c3291537c2eeba6e852be7120` Please refer to the same document for comparison.
- [libplacebo rendering parameters](https://raw.githubusercontent.com/haasn/libplacebo/master/src/renderer.c), default/high-quality and sampling dispatch; only for public upstream algorithm evidence.

Not pushed or published; SDK, DLL, credentials, logs and test media do not enter Git. The current conclusion is that the difference between positioning boundaries and local capabilities is not "the blur has been fixed".
