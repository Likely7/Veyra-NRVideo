# Veyra 2.1.2 build and corresponding source code

App version 2.1.2, PE 2.1.2.0. Product source code submission `358be8cfe82a1563cc05fdeca34f684a0e95b6fc`;Main EXE SHA256 `33d8e615666365ba84f1cfebbc6ffef4bb6c2dbaf08119bdad6648e7d9cefa44`. 

Use the verified programs and components in the latest deduplication repair package of Claude 2026-11-02. Public release only replaces the description, QR code and release metadata; the program, QML, shader, DLL, and model are not recompiled or modified. Corresponding to the original build and verification, see [Local build record](BUILD_2.1.2_TEST_2026-11-02.md). publish directory `E:/项目/Veyra/releases/codex-release-2.1.2-20261102`, machine receipt `E:/项目/Veyra/reports/codex-release-2.1.2-20261102`. 

## This version of application and new network source code

- [Application source code Veyra-2.1.2-source.zip](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.1.2-sources/Veyra-2.1.2-source.zip): Publish the Git snapshot of the submitted submission; the product directory is no different from the above build submission, and additionally includes updated release documents, QR codes, and packaging scripts. For a summary, see the Release's SHA256SUMS.txt and run package package-manifest.json.
- [RX 7000 network corresponding source code](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.1.2-sources/Veyra-2.1.2-rdna3-network-source.zip): SHA256 `0b4657f1340ed4775e702a9eda27cbc558a49ee5d4a2ed25bbecdd2447d3eb48`. RedDuke/ZLUDA fixed submission, license and modification instructions can be found in THIRD_PARTY_NOTICES, the source manifest in the AMD package and source-manifest.json in the source code. The original Veyra native worker source code is in the application file.

MSVC2022/C++20, CMake/Ninja Release, Qt6.8.3. Build entry `scripts/acceptance/build-recording-handoff.py`,Target `veyra_qml_ui`, `veyra_amd_nr_worker`; Actual build receipt `E:/项目/Veyra/logs/claude-build-2.1.2-dedup-20261102/build-20261102-041414/receipt.json`. The source code Git does not contain proprietary running components, models or SDKs, and development dependencies are prepared separately.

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
