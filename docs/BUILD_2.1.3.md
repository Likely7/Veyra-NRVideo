# Veyra 2.1.3 build and corresponding source code

Product source code `7a2d15d9222a98fac69e5343c01b443e1d7060be`, PE2.1.3.0, EXE SHA256 `76c4a44ee582dcd4150152c4e32e5e45f61fee1a35a285818dc7ee1464940f7a`. The original ZIP program will be rebuilt using the verified version 2.1.3, and only the document will be updated, the original image will be compared, and the metadata will be published. The program/QML/shader/DLL/model will not be changed.

[Application and RX7000 network source code](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.1.3-sources). The source code package is prepared as a Git snapshot for release, and the product directory is the same as the build commit above. Build MSVC2022/C++20, CMake/Ninja Release, Qt6.8.3, entry scripts/acceptance/build-recording-handoff.py; [This round of build verification](REBUILD_2.1.3_DEFAULTS_2026-11-06.md),[main line acceptance](BUILD_2.1.3_TEST_2026-11-06.md). AMD includes NVAPI LUID and HIP card selection repairs, and NVIDIA includes two verified VFX originals; for source/license, please see the manifest and THIRD_PARTY_NOTICES.

Network source code SHA256 `0b4657f1340ed4775e702a9eda27cbc558a49ee5d4a2ed25bbecdd2447d3eb48`, the worker source code is in the application file. Release directory E:/项目/Veyra/releases/codex-release-2.1.3-20261106, reports reports the same task.

## Fixed corresponding source code for unchanged dependencies

| Depend on source code | SHA256 |
|---|---|
| [Veyra-2.0.6-dependency-source.zip](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.0.6/Veyra-2.0.6-dependency-source.zip) | `4eccde6343d66e0511b641aaacc12b999e424738a383fcce268d762abb3dceb9` |
| [FFmpeg-9.0.1-slices256-dav1d-zlib-source.zip](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.0.7-sources/FFmpeg-9.0.1-slices256-dav1d-zlib-source.zip) | `49db22049f072bd5448faa664aa736074dccfe6e72b4a933f673d8ae954b0bb6` |
| [FFmpeg-9.0.1-deinterlace-module-source.zip](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.0.9-sources/FFmpeg-9.0.1-deinterlace-module-source.zip) | `f993629b6587bac09d26c3b365b59f009edd01e539c79436aae7775fc4448152` |
| [lmxxf-044-corresponding-source.zip](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.1.0-sources/lmxxf-044-corresponding-source.zip) | `f83267c40fee6b36b183169e9e192089994628aa7b524357c8a0af5d4225070b` |

The original source code, fixed commits, modification instructions, FFmpeg patches and construction materials are retained with the corresponding source code files and warehouses. Veyra itself is GPLv3; Chiaki related combinations follow the accompanying AGPLv3 and OpenSSL exceptions, and other dependencies are subject to their respective licenses and THIRD_PARTY_NOTICES. Proprietary/community experimental components in the run package are identified by manifest, and the license is provided with the run package.

English: the application snapshot above matches the published executable code. Unchanged dependency sources remain at the fixed, digest-verified assets listed here. Release tags additionally contain publication documentation.


English: the source archive is the publication commit; product directories are identical to the exact executable build commit above. Original dependency archives, licences, build instructions and FFmpeg slices256/dav1d/zlib patches remain available at their fixed links.
