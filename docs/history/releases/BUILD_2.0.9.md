# Veyra 2.0.9 builds, runs components and complete corresponding source code

The 2.0.9-test ZIP has been delivered as it is officially released, only the external name has been changed. PE2.0.9.0, EXE SHA256 `7add56b9651d6b629433419fb0d2d9d077057d9a77595ebeabbf4d5fb3b80f80`; Product 0ac9d39/745 input/52EXE, application source code c9e779b. The release tag is added to the README/release document, and the product Git content remains unchanged; the LF/CRLF difference of the new checkout is normalized and checked against the Git object, and does not pretend to be the original SHA of the old build tree.

| Corresponding materials | SHA256 |
| --- | --- |
| [Application source Veyra-2.0.9-source.zip](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.0.9-sources/Veyra-2.0.9-source.zip) | `efc2463bf09bb2936e36e3537bbb23a5de11e252d17aeabee41d099ad68ab408` |
| [New deinterlacing module complete FFmpeg source](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.0.9-sources/FFmpeg-9.0.1-deinterlace-module-source.zip) | `f993629b6587bac09d26c3b365b59f009edd01e539c79436aae7775fc4448152` |
| [Already have slices256/dav1d/zlib FFmpeg source](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.0.7-sources/FFmpeg-9.0.1-slices256-dav1d-zlib-source.zip) | `49db22049f072bd5448faa664aa736074dccfe6e72b4a933f673d8ae954b0bb6` |
| [Already have complete dependency/relink material](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.0.6/Veyra-2.0.6-dependency-source.zip) | `4eccde6343d66e0511b641aaacc12b999e424738a383fcce268d762abb3dceb9` |

For the build environment and switches, see [2.0.9 Test Build Record](BUILD_2.0.9_TEST.md)and [deinterlacing module build](BUILD_DEINTERLACE_2026-10-16.md): MSVC2022 x64/C++20, CMake/Ninja, Python3.11, Qt6.8.3 (Network), existing external SDK explicit paths. Used for publishing EXE `-DVEYRA_DISPLAY_VERSION=2.0.9-test` and `-DVEYRA_ENABLE_DEINTERLACE=ON`; Put the new prefix header file in front and retain the original FFmpeg5 DLL/dav1d. Standalone avfilter-12.dll SHA `a1b1db7d702f23fb2851b6733071c815da2f753995a7f7490768ab05e3c00a4d`, 248832bytes, LGPL patch/build information/license complete.

NVIDIA NR new version SF310.9.16.0/276162560bytes/NotSigned/SHA `CDFA6C1EC784867182164C7836F324F087B5C9F374D0C9FE46F54999FEABF3ED`, an exact copy of a user-provided compatible build that matches the author's RAR; NVIDIA original 310.8.0.0/165840496bytes/Valid/SHA `E16BCF15E16E13F527491CDF7845B2FE6521A738D8F7C9C721866A8496E1FC8E`reserve. The old Lecram/SF-v2 is no longer in the new package; the AMD534 runtime component line/file follows 2.0.8. All proprietary SDKs/runtime libraries/models are separated from the source code, and the manifest is for distribution audit rather than user replacement lock.

Veyra's original code is GPL-3.0; the Chiaki combination part applies to both AGPL-3.0 and upstream OpenSSL exceptions. The build must retain the complete dependency license, corresponding source code/patches and re-linking materials. GitHub's automatic source code archive does not contain all external dependencies. See also [Third Party Sources](../../../THIRD_PARTY_NOTICES.md). 
