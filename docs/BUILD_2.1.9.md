# Veyra 2.1.9 build and corresponding source code

Actual program product submission`b430d986c2adace6eae6cd2893fbb7a491473aaa`, PE2.1.9.0, EXE SHA256 `c8a53dc778331c696f5a488400885ef842adb849e1b22a9fbea07520a9ecb8f0`. The two graphics card packages use the same EXE; the verified program will be used for distribution and will not be recompiled for release documents. MSVC2022/C++20, CMake/Ninja Release, Qt6.8.3, D3D12; see BUILD_2.1.9_2026-11-15.md and STARTUP_MUSIC_RESTART_2026-11-15.md for local build commands and dependency entries. Historical "unreleased" only describes the corresponding stage and does not cover this official release.

Release label with`Veyra-2.1.9-source.zip`Contains this README/release document/QR code; the production code, QML, i18n, shaders and build files are the same as the actual product submission, and are checked with git diff before release. The manifest also records built product, publication commit and source code ZIP SHA. SHA256SUMS can be verified with GitHub asset digest. Proprietary runtime library/SDK, BGM, user configuration/credentials/test media do not enter Git or the corresponding source code ZIP.

## Corresponding source code and fixed dependencies

- [Application and RX7000 network source code](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.1.9-sources): `Veyra-2.1.9-source.zip`and`Veyra-2.1.9-rdna3-network-source.zip`. RX7000 network same as 2.1.6, archive SHA256 `0b4657f1340ed4775e702a9eda27cbc558a49ee5d4a2ed25bbecdd2447d3eb48`, application archive summary see SHA256SUMS.
- [Veyra-2.0.6-dependency-source.zip](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.0.6/Veyra-2.0.6-dependency-source.zip), SHA256 `4eccde6343d66e0511b641aaacc12b999e424738a383fcce268d762abb3dceb9`. 
- [FFmpeg-9.0.1-slices256-dav1d-zlib-source.zip](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.0.7-sources/FFmpeg-9.0.1-slices256-dav1d-zlib-source.zip), SHA256 `49db22049f072bd5448faa664aa736074dccfe6e72b4a933f673d8ae954b0bb6`. 
- [FFmpeg-9.0.1-deinterlace-module-source.zip](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.0.9-sources/FFmpeg-9.0.1-deinterlace-module-source.zip), SHA256 `f993629b6587bac09d26c3b365b59f009edd01e539c79436aae7775fc4448152`. 
- [lmxxf-044-corresponding-source.zip](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.1.0-sources/lmxxf-044-corresponding-source.zip), SHA256 `f83267c40fee6b36b183169e9e192089994628aa7b524357c8a0af5d4225070b`. 

The PS5 slices256/dav1d/zlib and deinterlacing modules of patched FFmpeg are retained, and the old dependent source codes are not replaced. VB-CABLE Pack46 maintains the original SHA/permission; the actual running component identity and signature are subject to the manifest of each package, and the manifest is not a load lock that prevents users from replacing DLLs.

## AMF, music and ANR

AMF SDK v1.5.3, commit 57ee0cfb0e1a08d9041f77435653794c1b012be0, MIT public header file is only for building, the path is passed in through VEYRA_AMF_SDK_ROOT; no SDK or amfrt64.dll is carried with the package, and is loaded from the user AMD driver system directory at runtime. See THIRD_PARTY_NOTICES for self-written adaptation and source records.

The user provides BGM.MP3 and clearly confirms the distribution of the running package. The original is 1847011 bytes and SHA256 `3005aa601f06a97d3968fd9fa171e870fceb4ec47586f1e950c9ed3c7875fb6a`. Only the running package media/startup-music.mp3 is included, which is a separate notice/manifest. It does not enter the source code Git/ZIP, nor is it included in the source code GPL license; no additional audio SDK is included.

ANR Beta Upstream [Third party redistribution expressly prohibited](https://github.com/apex-compute/ANR/issues/9#issuecomment-6857895225), this public package does not have its runtime library, model, configuration, program package or generated loader; it will not be automatically downloaded/mirrored. Veyra's self-written adaptation source code is retained. The rest of the running DLL this time is the same as the verified local 2.1.9 original byte, and the NVIDIA/AMD/Intel experimental components are not equal to the official certification of the manufacturer.
