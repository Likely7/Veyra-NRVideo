# Veyra 2.1.6 build and corresponding source code

Apply accurate source code submission `f46df7f7cec4e8d2df3b8fc7bcbc9b2e9d7ad54e`, PE2.1.6.0. EXE SHA256 `bf27ebed5d81a79814441671e933c7a8ef6be584c784f75b8ec80493642c10f3`, using the same binary after the revised interface has been accepted; only the documentation and public payload metadata will be changed in subsequent releases. NVIDIA/AMD packages use the same EXE, MSVC2022, CMake/Ninja Release, Qt6.8.3.

Apply source code archive SHA256 `f1d365fe9560d566574dbf8c5e337b6427631f0858a857524dcb113f8c2851c9`; RX7000 network corresponding source code SHA256 `0b4657f1340ed4775e702a9eda27cbc558a49ee5d4a2ed25bbecdd2447d3eb48`. The accurate source code ZIP is based on the actual product submission; GitHub automatically tagged source code also contains release materials. The manifest in the package lists the product/distribution submission, file-by-file identity, and source code link.

## Fixed dependency source code

- [Veyra-2.0.6-dependency-source.zip](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.0.6/Veyra-2.0.6-dependency-source.zip), SHA-256 `4eccde6343d66e0511b641aaacc12b999e424738a383fcce268d762abb3dceb9`. 
- [FFmpeg-9.0.1-slices256-dav1d-zlib-source.zip](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.0.7-sources/FFmpeg-9.0.1-slices256-dav1d-zlib-source.zip), SHA-256 `49db22049f072bd5448faa664aa736074dccfe6e72b4a933f673d8ae954b0bb6`. 
- [FFmpeg-9.0.1-deinterlace-module-source.zip](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.0.9-sources/FFmpeg-9.0.1-deinterlace-module-source.zip), SHA-256 `f993629b6587bac09d26c3b365b59f009edd01e539c79436aae7775fc4448152`. 
- [lmxxf-044-corresponding-source.zip](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.1.0-sources/lmxxf-044-corresponding-source.zip), SHA-256 `f83267c40fee6b36b183169e9e192089994628aa7b524357c8a0af5d4225070b`. 

[Application and RX7000 network source code](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.1.6-sources). FFmpeg retains the PS5 slices256/dav1d/zlib patch and deinterleaving module, and other published dependencies are not replaced. The original VB-CABLE Pack46 package continues to be embedded according to the original SHA/license, and the driver has not been modified. Runtime/Model/SDK/Credentials/Configuration/TestMedia is not in the source code Git.

## public payload

Read the approved running originals from the latest 2.1.6 local complete package that has been reviewed. The public package removes all 19 ANR running files and local experiment instructions, making it clear that there is no ANR core/model redistribution. Upstream collaborators [2026-11-13 prohibit third-party redistribution of current Beta](https://github.com/apex-compute/ANR/issues/9#issuecomment-6857895225). Veyra's self-written adaptation source code is retained. The option is not available when external components are missing; it is not automatically downloaded or mirrored. The original native experimental package and user configuration are retained. NVIDIA/Intel/AMD components continue to be marked with experimental status and do not claim manufacturer certification; the list does not serve as a hash lock for user-replaceable DLLs.

Public package inspection includes ZIP by SHA, PE dependency/license/model, all 88 shaders, no ANR load, no user data; Windows minimum PATH re-decompression startup/playback and ANR unavailable path measurement. For actual results, see the release execution record, and for performance conditions, see [Acceptance Summary]](RELEASE_VALIDATION_2.1.6.md). 
