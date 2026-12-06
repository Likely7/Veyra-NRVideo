# 0.0.5 Release execution records

Status: Mainline merged, pushed and officially released. User 2026-09-12 expressly authorized mainline merge, GitHub release, README and full portable package, targeting Likely7/Veyra-NRVideo.

Start point 826bbff, label checkpoint/pre-release-0.0.5-2026-09-12. First fast-forward the local main to the remote ff4122b, then merge codex/ps5-scheduler-telemetry-decode, and merge and commit 5bb5c41. Keep the user's remote README GIF description deletion and sponsored image size adjustment; no force push, no modification of the old version.

## Content and boundaries

PS5 LAN streaming and full PC controller link revealed for the first time, including completed console persistence, decode selection, color, audio/scheduling, seek, panel and hover fixes. PSN web page authorization, HDR reserved experimental mark; code-free first-time registration, external network streaming, native HDR NR are not implemented, and all hardware acceptance is not declared. The user actually connected and passed the USB controller before, but this time the user did not log in to Sony again or connect to the PS5.

EXE version 0.0.5, RemotePlay=ON. SHA256:
998A1724C3CFAF8AE9971305FB1D778AAF01334ABDCCA8359A03FA1CF77B8210

## Build and test

Step 436 of independent construction was successful, and no user test version was occupied:
pwsh -NoProfile -File scripts/build.ps1 -Root . -Preset x64-release -BuildDirectory out/build/release-0.0.5 -RemotePlay -ChiakiCheckout C:/veyra-deps/chiaki-source -ChiakiStage out/remoteplay/chiaki-msvc-stage -RemotePlayPrefixPath C:/veyra-deps/remoteplay-installed/x64-windows-static -ProtocPath C:/veyra-deps/remoteplay-installed/x64-windows/tools/protobuf/protoc.exe -PkgConfigPath C:/veyra-deps/vcpkg/downloads/tools/msys2/3e71d1f8e22ab23f/mingw64/bin/pkg-config.exe

The actual command's Root/ChiakiStage uses an absolute path. Log logs/release-0.0.5/build.log.

- scripts/acceptance/portable-smoke.ps1: Decompress the TEMP outside the project, clear the development PATH, temporarily remove the runtime manifest, and the five groups of empty window, basic playback, community SR+NR+FG, original SR+NR+FG, and Video SR+NR+FG exit 0; the last three groups generate frames 229/233/238. logs/release-0.0.5/portable/result.json.
- scripts/gates/delivery.ps1 -Root . -BuildDirectory out/build/release-0.0.5 -PlayerExe <External decompression path>/Veyra.exe -PortablePlayer: passed in 47.046 seconds. logs/delivery/398b73ff8f9149ed86c49d33dc0536f6/result.json. Actual NR/NVOF/native 4K, playback, pictures, NVENC H264/HEVC audio track export, EXE hash same as published.
- veyra_remoteplay_profile_tests.exe: DPAPI/atomic replacement/damage rejection and migration, OAuth callback analysis. profile.log.
- veyra_remoteplay_boundary_tests.exe: invalid-connect reopen, latest mailbox, SDL initialization and defocus neutralization. The invalid host in boundary.log is a deliberately rejected test, not an actual host failure.
- veyra_repair_contract_tests.exe: 90 checks, 0 failures. contracts.log. 
- After clearing PATH, run scripts/remoteplay/test-ui.ps1, which directly targets the externally decompressed EXE: PS5 entry, double switch panel, invalid pairing rejection, decoding/HDR options and mode/full screen loop. ps5-ui.log. Not testing real Sony login or PS5 network.

There are no new physical end-to-end latency/long-term live/HDR display measurements this round. All single software tests are less than 300 seconds, and the old Loop access control is not used.

## Packages and source code

Seven enhanced DLLs consistent with 0.0.4 identity; six valid signed originals, community NR HashMismatch. The original file is not modified, re-signed, or a runtime hash lock is established. For detailed source/hash/signature/license/removal paths, see RUNTIME_COMPONENTS_0.0.5.md and the package manifest.

Added Chiaki/SDL/Opus/OpenSSL/json-c/libevent/miniupnpc/curl/nanopb/Jerasure/gf-complete static dependency. The license and installed SPDX are included in the package, and the corresponding dependent source code is separately used as RemotePlay-source ZIP (including the existing static FidelityFX open source source code). The application source code is provided by the v0.0.5 tag, and the corresponding source code of FFmpeg is a separate ZIP. The original Veyra GPLv3 and streaming combination AGPLv3/OpenSSL exceptions are explained separately.

scripts/package-portable.ps1 enforces RemotePlay=ON check for 0.0.5 and clears the file whitelist. 71 files, forbiddenFiles=0. There are no SDKs, PDBs, LIBs, models, logs, media, PSN tokens or console profiles. The final package has the same old audio copy revision of README_EN.md as the previously executed package, and all run file hashes are the same; the final-audit.log verifies the size of each final ZIP entry with SHA256.

| assets | Number of bytes | SHA256 |
| --- | --- | --- |
| Veyra-0.0.5-win64-portable.zip | 298828802 | 8A86A5B5BA81D1DD8A9D513C1E9100618D2E836CAA2D9FBE14C76566C788DCA1 |
| Veyra-0.0.5-RemotePlay-source.zip | 143743123 | C207D30B8CD1B0445033BEDF4EB2508D325446C65206BD81AC56F9112F63BF20 |
| Veyra-0.0.5-FFmpeg-source.zip | 23248643 | 50E1C3BB4A6DC0F342991B07ADA0DEA37D0477FE0A89347B5554418F9894B882 |

Each ZIP comes with a SHA256 file. The final portable ZIP is in out/releases/0.0.5/final, and the two source ZIPs are in out/releases/0.0.5. The source code package has 17710 manifest entries; six vcpkg ports are verified according to the installed SPDX, the public test certificate (not the user key) in the source is retained, 35 development binary/test compressed files are excluded, and the exclusion list is written into the source code package. NVIDIA/Intel SDK is not included; source Git tracking file and historical extension check to be pushed did not find DLL/EXE/LIB/PDB/model/compressed package.

Build and test logs are unified in logs/release-0.0.5. The first final ZIP file count check counted directories as files and gave a false positive. After correcting the check to non-directory entries, the hash passed item by item without changing the package or relaxing the content whitelist.


## GitHub release completed

Release commit 7d8e24c, annotation tag v0.0.5 and main are pushed via git push --atomic nrvideo main refs/tags/v0.0.5. The remote Git blobs of the two READMEs are consistent with the release commit. main has tracked nrvideo/main, old origin is not pushed.

gh release create --verify-tag --draft --notes-file creates a draft; gh release upload uploads the above three ZIPs and their respective SHA files. GitHub API returns six uploaded items, the size/digest of which are consistent with the local machine, and the text is consistent with RELEASE_NOTES_0.0.5.md. After passing the check, run gh release edit --draft=false --latest.

Release ID 387470534, 2026-09-12T05:54:45Z public, draft=false, prerelease=false, latest API returns v0.0.5.
Release page: https://github.com/Likely7/Veyra-NRVideo/releases/tag/v0.0.5
Evidence: logs/release-0.0.5/github-published.json, github-verify.log, readme-verify.log.
The tags API of draft returned 404 when the upload was not completed, and the digital ID of the created draft was used for verification instead; there was no repeated release or overwriting of the old version. Finally, the tag API returns the public record normally.

This post-release record only updates the document; it does not move tags or repackage it. The next step is for users to download 0.0.5 for acceptance of the actual PS5 and new experimental functions.
