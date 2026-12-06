# 1.2.0 Release Record

The user authorized the release of Veyra 1.2.0 on 2026-09-14 to `Likely7/Veyra-NRVideo`. This time with the remote end of 1.1.1 `main` For ancestors, integrated HDR, 5.1 PCM and SDR preview switches. Establish local version submissions and tags before publishing; after GitHub assets are uploaded, the byte count and SHA-256 digest must be checked item by item.

## scope

- HDR10/PQ, HLG and BT.2020 NCL files and P010/P016 capture input; PQ/HLG can be manually selected when not reported by the device.
- Combined NR, DLSS SR / RTX Video SR, DLSS / XeSS preview frame generation in HDR preserving link; HEVC Main10 / PQ export and FP16 scRGB JPEG XR screenshot.
- File and capture PCM up to 5.1 with channel position, clocking, volume and explicit downmixing.
- Capture panel "convert to SDR display": off by default, real-time switching without reconnection, does not affect true input color metadata or HDR video export.

This is not a full commitment for all HDR displays, capture cards, 5.1 endpoints, PS5 HDR, Dolby/DTS stream passthrough, or Atmos. PS5 streaming maintains the stereo provided by the upstream; compressed Dolby/DTS and Atmos object audio are outside the scope of this article. HDR NR/RTX Video SR is a preserved composition of an SDR proxy with an HDR base and does not claim native HDR model inference.

## Build and verify

- `cmd /c out\\release-1.1.0-build.cmd`: Passed, EXE ProductVersion / FileVersion are both 1.2.0, SHA-256 `E49D90E1217E0DE1B59C9C889DE318DC46337DF51FCF838038D7F5AF896EE457`. 
- `scripts/gates/delivery.ps1 -Root . -BuildDirectory out/remoteplay/product-repair`:23/23 passed, 48.85 seconds; evidence `logs/delivery/f51f2a1bc24b4a69b0d38d2f9c19406d/result.json`. Real RTX 5070 NR CreateFeature id 18 Return `0x1`, SEH 0, 60 times Evaluate, NVOF non-zero motion; 4K, image, H.264/HEVC export and cancel regression passed.
- `veyra_hdr_enhancement_tests.exe` Modes 1, 3, 4, 5, 6: 20 shots each of true NR; DLSS / RTX Video SR / XeSS passed with both processing orders. The generated frames are 18, 18, 16, and 18 respectively, with about 999 nit highlight preservation;`logs/release-1.2.0/hdr-mode-*.txt`. 
- `veyra_hdr_color_tests.exe`: 30 capture color GPU use cases passed with 16 PQ/HLG, planar/P010, range, HDR/SDR output combinations;`logs/release-1.2.0/hdr-color.txt`. 
- Old v1–v11 migration of preset version v12, SDR switch roundtrip, still effective when enhancements are turned off, UI output policy contract passed. Six channel 28 check and capture jitter 5.1 test passed;`logs/release-1.2.0/multichannel.txt`, `capture-audio-jitter.txt`, `audio-timeline.txt`. 
- The final portable package was decompressed to a separate directory, PATH was isolated, and the manifest was temporarily removed, and the test passed on 7/7: default no load/basic, original and RTX40 community NR + DLSS, Video SR, first default full shutdown, RTX30 experimental NR. evidence `logs/release-1.2.0-upload/portable-smoke/result.json`. This proves the actual DLL path and basic startup in the package, and does not replace the actual measurement of RTX30, HDR screen or capture card.

## Assets and Audit

| Asset | Bytes | SHA-256 |
| --- | ---: | --- |
| `Veyra-1.2.0-win64-portable.zip` | 421736651 | `0A0D65DA75BE45F79587C1CBABE33062AFB32D2007F59E9270DFDDDA0973687E` |
| `Veyra-1.2.0-RemotePlay-source.zip` | 143745490 | `9E6494F2EC510C4E793B341B64AA463513E40A0F5EB0C1ABF87D0734F3C0C273` |
| `Veyra-1.2.0-FFmpeg-source.zip` | 23253198 | `BC2F5ECF1CAE1D5398A239985CA9895EC58F0DCE414D1C9766A1840B224CF402` |

Each ZIP is accompanied by the same name `.sha256`. `logs/release-1.2.0-upload/archive-audit.json` Three ZIPs, package manifests, prohibited source code/SDK/runtime library development files, eight runtime components and two `HashMismatch` Community NR files. The portable package contains a total of 101 files (100 manifest records); Remote Play corresponds to 17714 source code files; FFmpeg corresponds to 10451 source code files. No credentials, personal configuration, logs, test media, PDBs, LIBs, SDKs or models to enter assets or source Git.

The runtime identity inherits the eight approval records from 1.1.1, see `RUNTIME_COMPONENTS_1.2.0.md`. Six Original Signatures Valid; both RTX40/50 and RTX30 Community NR `HashMismatch`, retaining SHA-256, version, size, and experiment flags respectively. They are not modified, re-signed or replaced. patched `avcodec-63.dll` SHA-256 is still `0710F0D87A7FFCC9F998F1A35D0500345F6C66EB9A5A39C51D60D293142BD84F`; The corresponding source code package of FFmpeg contains the actual patched tree, patches, build records and licenses.

The real HDR display effect, HDR capture card, 5.1 speaker positioning, PS5 new session and RTX30/40 real card have not yet been retested before this round of release. No claim shall be made that all hardware has been accepted.
