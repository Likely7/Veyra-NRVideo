# Veyra 2.0.7 corresponding source code and reproduction

2.0.7 has been released as is and has been verified as 2.0.7-test-r2. The display identifier is still the same value and the PE is 2.0.7.0. The bytes of the two running ZIPs have not been modified; the source code and dependencies are the same as the original build. Add README/Report/Six Group Diagrams to the release tag without modifying any product source files. The application source code archive commit a94a1ce is the same as the main67ab696 complete tree; the final EXE build input 668 items are bound item by item in the original verification receipt, and then only the script/document is updated.

## Download the corresponding source code

[Independent source code archive (does not occupy two main version downloads)](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.0.7-sources): 

- [Application source code test-r2](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.0.7-sources/Veyra-2.0.7-test-r2-source.zip), SHA256 `52a01c540fec394596730ae9601e0a081360f9d81b91e60086567d329c915ac3`. 
- [patched FFmpeg9.0.1/dav1d/zlib source](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.0.7-sources/FFmpeg-9.0.1-slices256-dav1d-zlib-source.zip), SHA256 `49db22049f072bd5448faa664aa736074dccfe6e72b4a933f673d8ae954b0bb6`. Keep PS5 slices256 and enable zlib; FFmpeg in the old 2.0.6 dependency source cannot replace the current configuration.
- [Unchanged full dependency source/relinked material](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.0.6/Veyra-2.0.6-dependency-source.zip), SHA256 `4eccde6343d66e0511b641aaacc12b999e424738a383fcce268d762abb3dceb9`. Do not upload the same 598.7MB file repeatedly.

The historical relative source code paths in the two running packages are still the original test delivery layout; download the above three sources from here to complete the corresponding materials. The current release documents can be obtained from the v2.0.7 source code tag, and the product implementation is consistent with the application archive; GitHub's automatic Source code ZIP only contains the application repository and does not replace dependent sources.

## Build

Press [Original full build instructions](BUILD_2.0.7_TEST.md)Configure external Qt, FFmpeg, streaming, DeckLink/Magewell and legally obtained manufacturer SDKs. The native path of the tool script is a reproducible input record. It needs to be adjusted explicitly when changing machines. The SDK/model/runtime library is not uploaded as the corresponding open source source code.

```text
python -X utf8 -B -I scripts/acceptance/test-2.0.7-build.py --task test-2.0.7-refresh-20261012 --label 2.0.7-test-r2
```

Show coverage as`-DVEYRA_DISPLAY_VERSION=2.0.7-test-r2`, the numerical version is 2.0.7.0. The original actual build was 548 steps/27 targets, 141.9 seconds; there was no rebuild in this round to forge a binary different from the user-verified package. Final EXE SHA256 `6fd35109d3c668f51fd7ce1609c8176e164227e2510473ef5a6276a34b1d713d`. 

The source code retains GPL/AGPL/LGPL and third-party attribution; proprietary component sources/versions/signatures/hashes are run in the package, and the manifest does not serve as a fixed hash lock for user-replaceable DLLs. Open-source source archives exclude proprietary SDKs/runtimes/models. Download the application, current patched FFmpeg source and unchanged dependency source above; the original build instructions preserve the exact test-r2 display override and external SDK configuration.
