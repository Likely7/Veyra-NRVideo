# 1.3.0 Release construction records

After the release of User Authorization Integration 1.2.0, the repairs, update instructions and 1.3.0 have been released to Likely7/Veyra-NRVideo. Shutdown not requested.

Branch audit: remote main is the current repair history ancestor. Main fast-forwards from 89751cd to 14b6ee0, and then creates codex/release-1.3.0 for production and release. All completed repair branches have been included; only the old source code archive codex/github-source-archive and the abandoned Smooth Motion forced mutual exclusion experiment are not included, and the history is retained.

See RELEASE_NOTES_1.3.0.md for content. The complete Dolby Vision, Atmos and XeSS internal accurate GPU time-consuming has not been completed; all 14 hardware problems have not been claimed to be eradicated. The latest real card 3X has effectively generated 14050/submitted 14050/expired 0 for 120 seconds, and the ordinary software access control has passed. For details, see FG_OUTPUT_RATE_AUDIT.

Versioned files: CMakeLists, bilingual README, Release Notes, Runtime Components and RemotePlay Build. The enhanced run file continues to use 8 approval identities; this time, dav1d 1.5.4 for AV1 access and the corresponding FFmpeg construction have been completed. The packaging script checks the actual binary hash, completes the dav1d license/port source and independent source code, and does not import the SDK/runtime library/native media into Git.

Release sequence: Version construction and delivery → Package portable and two copies of dependent source code → Manifest and ZIP scanning → Decompression and isolation PATH startup test → Submit /tag/main push → GitHub upload assets → Compare the byte count of each remote asset with SHA256 → Release record.

## Local verification and assets

- Build:`cmd.exe /c out\\build\\veyra-build-x64-release.cmd` exit0, version `1.3.0`. 
- Software access control:`logs/delivery/cbbd1e0dc55e4ccea6656fb97e4f5a15/result.json`, software short gate pass; actual NR/NVOF, native 4K, GUI play/pause seek, picture, H.264/HEVC export and cancellation pass, capture is still marked awaiting user capture test.
- Carrying bag isolation test:`logs/release-1.3.0-final-portable-smoke/result.json` pass; after removing the manifest, isolating PATH, the no-load/basic/enhanced combination and the first default shutdown test passed.
- AV1 runs directly from the portable package:`logs/release-1.3.0-final-av1.stdout.log` exit0, actually open `codec=av1`, software decoding `libdav1d`, 60 frames,`failed=false`. 
- Three ZIP and manifest audits:`logs/release-1.3.0-final-archive-audit.json` pass. The assets are as follows:

| assets | Number of bytes | SHA-256 |
| --- | ---: | --- |
| `Veyra-1.3.0-win64-portable.zip` | 422573820 | `C5182D3F53440F7DA58983A67C8CCB2DCBCF80AAC8A3AB07276E48EE875EFCB9` |
| `Veyra-1.3.0-RemotePlay-source.zip` | 143747463 | `7FC86D207A90355B92C16343D18577A9C4A5388F249ABDFB80566D8CA5E4499F` |
| `Veyra-1.3.0-FFmpeg-source.zip` | 25277828 | `5621EB2238459FA8DACB5E0285541E3D5A0010765BAB353F9DCB41D983A1DF17` |

The portable package contains eight approved enhanced runtimes, patched FFmpeg, dav1d license and manifest; the source code repository does not contain these runtimes/SDKs. The complete DV RPU/enhancement layer, Atmos objects, XeSS internal accurate GPU time consumption and all hardware real card verification are still not completed, and the update instructions have been clearly written.

## Release status

Remote publishing is complete and the published `v1.3.0` tag: 

- GitHub Release: [`Likely7/Veyra-NRVideo v1.3.0`](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v1.3.0)
- Release ID: `RE_kwDOUTcMa84XMU4n`
- state:`draft=false`, `prerelease=false`, `publishedAt=2026-09-15T12:03:08Z`
- Git: `main` and `v1.3.0` Pushed; the remote tag still points to the release commit `05dea56`. 
- Remote asset verification: three ZIPs and their three`.sha256`All are`state=uploaded`;The number of remote bytes and SHA-256 are consistent with the above table. Check the carrying case `422573820` Byte, RemotePlay source code `143747463` Bytes, FFmpeg source code `25277828` byte.

This release does not perform a shutdown, nor does it include full Dolby Vision RPU/enhancement layers, Atmos object audio, precise GPU timing within XeSS, or hardware compatibility without physical acceptance as completed capabilities.
