# PS5 original stream image quality and bit rate audit

baseline `5c3fad0`, branch `codex/ps5-source-quality`. User selects 100 Mbps, but Task Manager only gets around 13–16 Mbps, requiring gameplay blur to be resolved from raw input without SR masking.

## Conclusion and unfinished boundaries

The actual measurement of this machine did not find that Veyra cut 100 Mbps into 15 Mbps. The 100000 Kbps of the UI goes through NativeConnectRequest → ChiakiConnectInfo.video_profile.bitrate → launch_spec.bw_kbps_sent → network.bwKbpsSent. PS5 returns target_bitrate=97087000, and the actual video changes with the scene, indicating that the request is not a fixed CBR traffic. The 15 Mbps comparison returns 14563000, proving that the requested value indeed changes the host target.

**This does not prove that the user's gameplay blur has been resolved. ** The user confirmed that the character in the equipment menu is also blurry. This feedback is a valid question and does not require exiting the menu or proving the blurry again. Subsequent positioning is only checked through the protocol, code and pixel value according to the user's requirements, and visual acceptance is completed by the user. You cannot claim to have improved the original encoded image quality, that H.265 is necessarily sharper, to eliminate all packet loss, or to force the host to pump out 100 Mbps. The latest internal/host boundary audit is available at [PS5_SOURCE_FIDELITY_AUDIT_2026-09-13.md](PS5_SOURCE_FIDELITY_AUDIT_2026-09-13.md). 

## Actual evidence

35 seconds per round, RTX 5070/D3D12VA hardware decoding, 1920×1080/30 fps. Only save a 1:1 PNG through the shared color path after the measurement; no SR, NR, FG, NVOF, no re-encoding, no pairing file modification, no host input or power commands.

| ask | PS5 target feedback | Steady-state effective video mean | decode frame | framesLost / callbackRejected / error |
| --- | --- | --- | --- | --- |
| H.264, 100 Mbps | 97.087 Mbps | 10.018 Mbps | 1002 | 0 / 0 / 0 |
| H.265, 100 Mbps | 97.087 Mbps | 5.956 Mbps | 992 | 0 / 0 / 0 |
| H.264, 15 Mbps | 14.563 Mbps | 5.242 Mbps | 996 | 0 / 0 / 0 |

The average is calculated based on effective video load bytes and monotonic clock after 10 seconds, does not include audio, FEC and UDP protocol overhead, and cannot be equal to the Task Manager process traffic point by point. The previous content identification of PNGs did not constitute proof of clarity, and the judgment that "text and clothing details are discernible" was withdrawn in favor of normal image quality. The characters and falling leaves change over time, not in the same frame pixel by pixel, and no PSNR is performed or one of them is declared to be the winner. H.265 has a lower flow rate and it cannot be said to be more ambiguous just based on the flow rate. Range/matrix/transfer all have actual metadata. The log range=1, matrix=2, transfer=2, display709=true, and is not marked assumed.

Locally ignored evidence:`logs/ps5-quality-h264-30-100/`, `logs/ps5-quality-h265-30-100/`, `logs/ps5-quality-h264-30-15/`, each containing `source.log` / `source.png`, same level `*-result.log`. Game images and logs are not allowed to be submitted as source code.

## Fixed display issues

Changing the encoding, bit rate, and resolution in the original panel will not change the connected session in real time, but will only display the new drop-down value. It is easy to regard the value to be applied as the current value. Now:

- The PS5 connection status shows the real request: resolution, frame rate, codec, requested Mbps, separate from the actual received video Mbps.
- The button for an active connection says "Apply settings and reconnect"; the format label and hover description make it clear that reconnecting takes effect. Will not silently interrupt the stream the user is playing.
- The status of the running session continues to be displayed when the panel is reopened, and you no longer have to wait for the next manual connection.
- Professional diagnosis and session-start logs complete this actual request, including the difference in HDR codec. No user saved selections or default image quality were changed, nor were the pixel processing algorithms changed.

involving `RemotePlayPanel.cpp`, `AppShell.cpp`, `TelemetryWindow.cpp`, `RemotePlaySource.cpp`. 

## Diagnosing implementation and performance boundaries

`ChiakiBackend` Add optional quality feedback observation, only `VEYRA_TEST_PS5_QUALITY_TRACE` Enables upstream verbose formatting when present; only parses numeric targets and counts in fixed prefixes, does not print the original upstream string/key. Normal software does not turn on per-package verbose and does not add a large number of resident logs. The third-party Chiaki source code, protocol, congestion feedback, bit rate limit or SDK have not been modified.

New `tests/integration/Ps5SourceQualityTests.cpp`, CMake target `veyra_ps5_quality_tests`, combine real product Source/color map/PNG sink. This tool does not implement a second set of players.

## Build and check

- `cmd /c out/remoteplay/build-source-quality.cmd`:Build the above diagnostic target successfully (the script is a wrapper for the ignore directory native command). equivalence `cmake --build out/remoteplay/product-repair --target veyra_ps5_quality_tests -j8`, first initialize the MSVC environment.
- `out/remoteplay/product-repair/veyra_ps5_quality_tests.exe --last-paired-ps5 logs/ps5-quality-h264-30-100 0 30 100000`, H.265 parameters are `1 30 100000`, the low code rate comparison is `0 30 15000`;Three rounds of exit0, captured=1. All enhancements are turned off, NGX initialization is skipped by disabled-feature configuration, and no new NR/FG Create/Evaluate is executed in this round.
- `cmd /c out/remoteplay/build-extra-delay.cmd`: The main program is built successfully,`logs/ps5-quality-product-build.log`. Keep existing CMake dependency detection warnings and FFmpeg header file C4244 warnings.
- `veyra_repair_contract_tests.exe`: 103 checks / 0 failures, `logs/ps5-quality-contract-result.log`. `git diff --check`pass. The new text in the UI has not yet made a real mouse/visual return.

## Next step: Locating quality loss while playing

1. Users are no longer required to exit the equipment menu. Check the positioning by comparing the hardware decoding value of the compressed code stream software and the original size/zoomed rendering of known pixels; the menu is also a valid sample, and two random screenshots at different times cannot be used as evidence of pixel-by-pixel victory. The user is responsible for visual clarity acceptance.
2. Differentiating sources has been blurred, local decoding corruption, color errors, and player display scaling. The current normal steady state of PresentBlit is a bilinear contain/zoom, and ScaleBlit uses direct load of the same size, and no additional continuous additional resolution reduction is found statically; temporary DXGI scaling of the buffer is indeed retained during window animation. Compare when actual distortion is needed, and do not rely on static code to eliminate runtime errors.
3. Only when the original input has deteriorated should we further study PS5 encoding and network adaptation; if the input is clear but the display is blurry, repair the native display. You can't fake packet loss, turn off congestion feedback, add padding traffic in pursuit of 100 Mbps numbers, or claim that some unproven protocol field can force lossless/2K/4K.
4. HDR/SDR are independent color checks, and turning on HDR cannot be used as a universal fix for "clearer" color. The user's current selection is retained and checked by actually inputting metadata and known color values, instead of using AI to judge whether the image is gray or blurry.

## primary source

- Native fixed Chiaki commit `0e16950165f06e5c3291537c2eeba6e852be7120`: `lib/src/launchspec.c`, `streamconnection.c`, `congestioncontrol.c`; Veyra currently uses its stage with existing MSVC/metadata patches.
- Online verification: [upstream launchspec](https://github.com/streetpea/chiaki-ng/blob/main/lib/src/launchspec.c), [Upstream connection and target feedback](https://github.com/streetpea/chiaki-ng/blob/main/lib/src/streamconnection.c). The online main may change. The fixed version of this machine and actual measurements are the current evidence, and dependencies will not be automatically upgraded.

The running DLL has not been pushed, released, or replaced. The current delivery only confirms the request link and corrects the display; the gameplay blur still needs to be positioned in the actual scene.
