# Veyra 2.1.1 corresponding source code / Corresponding source

Application version 2.1.1, PE version 2.1.1.0. The released ZIP was rebuilt on 2026-10-27, and the runtime and model identities continue to use 2.1.0. Source code and runtime packages are distributed separately.

## Application source code

[Veyra-2.1.1-source.zip](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.1.1-sources/Veyra-2.1.1-source.zip)

Software rendering and RTX video super resolution default options are integrated and rebuilt. For accurate application snapshots, see source-snapshot-manifest.json in the source code ZIP; build submissions, EXE hashes and corresponding source code hashes are recorded in the running package package-manifest.json and GitHub Release assets.

MSVC2022/C++20, CMake/Ninja Release, Qt6.8.3. General build entry scripts/acceptance/build-recording-handoff.py, build target veyra_qml_ui; see docs/RELEASE_2.1.1_EXECUTION_2026-10-27.md for this reconstruction record. SDK/model/proprietary run files are prepared independently and are not included in the source code Git.

## Fixed corresponding source code for unchanged dependencies

The following dependency identities are consistent with the published running components, and the original fixed asset links and SHA256 are retained.

| Depend on source code | SHA256 |
|---|---|
| [Veyra-2.0.6-dependency-source.zip](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.0.6/Veyra-2.0.6-dependency-source.zip) | `4eccde6343d66e0511b641aaacc12b999e424738a383fcce268d762abb3dceb9` |
| [FFmpeg-9.0.1-slices256-dav1d-zlib-source.zip](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.0.7-sources/FFmpeg-9.0.1-slices256-dav1d-zlib-source.zip) | `49db22049f072bd5448faa664aa736074dccfe6e72b4a933f673d8ae954b0bb6` |
| [FFmpeg-9.0.1-deinterlace-module-source.zip](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.0.9-sources/FFmpeg-9.0.1-deinterlace-module-source.zip) | `f993629b6587bac09d26c3b365b59f009edd01e539c79436aae7775fc4448152` |
| [lmxxf-044-corresponding-source.zip](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.1.0-sources/lmxxf-044-corresponding-source.zip) | `f83267c40fee6b36b183169e9e192089994628aa7b524357c8a0af5d4225070b` |

The original source code, fixed commits, modification instructions, FFmpeg patches and construction materials are retained with the corresponding source code files and warehouses. Veyra itself is GPLv3; Chiaki related combinations follow the accompanying AGPLv3 and OpenSSL exceptions, and other dependencies are subject to their respective licenses and THIRD_PARTY_NOTICES. Proprietary/community experimental components in the run package are identified by manifest, and the license is provided with the run package.

English: the application snapshot above matches the published executable code. Unchanged dependency sources remain at the fixed, digest-verified assets listed here. Release tags additionally contain publication documentation.

## This application snapshot identity

Source code snapshot`63852e45f3f561133d674d5472dc7a111e33f911`, source code ZIP SHA256 `09e584012b25e1770ebbeca63cb63f4f0c144c3cd530a9e6aabc7716813936cf`. Main EXE SHA256 `3199aae280c9910eddc9e845ce5f9f64e52d7bf7e357b167d08e9504e866ee4b`. The release tag additionally includes release notes, README and release records; the product source code is consistent with the above application snapshot.
