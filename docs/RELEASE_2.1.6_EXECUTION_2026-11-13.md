# Veyra 2.1.6 release execution record

The user explicitly requested to sort out all updates and data since 2.1.5 and publish them on GitHub. Application Release: https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.1.6, publishedAt 2026-11-14T05:50:21Z; corresponding source code: https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.1.6-sources. The application is set to Latest, and sources do not grab Latest. Release tag v2.1.6/v2.1.6-sources are fixed `7244307b7930a8e742831ee59d5512d512b825e2`;Accurate application source code `f46df7f7cec4e8d2df3b8fc7bcbc9b2e9d7ad54e`, EXE `bf27ebed5d81a79814441671e933c7a8ef6be584c784f75b8ec80493642c10f3`/PE2.1.6.0. Only this acceptance document will be added in the future, and the tag/binary will not be changed.

## Content and sources

For all updates, see [Bilingual Instructions](RELEASE_NOTES_2.1.6.md)and [Measurement conditions/limitations](RELEASE_VALIDATION_2.1.6.md): Playback/F9, microphone mix/independent track, full effect culling/NR node, automatic/half-speed deduplication and real-time frame sending/log, refined optical flow, GPU/VFG default value/Boost removal, HDR storage/beauty removal/PSNTools and community support updates. Stage A/B, CPU cost, real frame latency and overload detection cost are listed simultaneously, without pretending that all data comes from direct comparison of the two official packages or optical latency.

ANR collaborators clearly prohibited third-party redistribution of the current Beta in Issue 9 on 2026-11-13. The public package does not contain any ANR runtime library/model/configuration/package or generate a bridge loader; the adaptation source code is retained and no automatic download/mirroring is performed. The complete ANR experimental package and user configuration of this machine remain unchanged. The original bytes/licenses of the remaining approved components are retained, and the source code and running binaries are separated.

## Asset Identity

| document | byte | SHA256 |
|---|---:|---|
| Veyra-2.1.6-NVIDIA-win64-portable.zip | 725702391 | `c55fbb2eb7395f29c997d0f744928f645f991729ff722f95f1d90394f80d0968` |
| Veyra-2.1.6-AMD-win64-portable.zip | 716696981 | `5dd97d7413a1bb1a630dbc6a7d0669677b779b2bfb36272a94940f06a099f094` |
| Veyra-2.1.6-source.zip | 75319410 | `f1d365fe9560d566574dbf8c5e337b6427631f0858a857524dcb113f8c2851c9` |
| Veyra-2.1.6-rdna3-network-source.zip | 29191 | `0b4657f1340ed4775e702a9eda27cbc558a49ee5d4a2ed25bbecdd2447d3eb48` |
| SHA256SUMS.txt | 401 | `b7ddf936b9ed8680a1db174d11b2758a4c71dcedb6eb980965935a3b5ed585f1` |

Two packages of ZIP member-by-member SHA/CRC, PE import, model/license, all 88 shaders, no ANR original hash and no user data check passed; public package independently decompressed, minimum PATH playback 213/221 real frames, 0 errors, actual UI verification ANR is not available and no false positives are loaded, playback/microphone default off, top switch and HDR default folding. The current EXE still uses the proven bf27ebed, and there is no need to modify the release file to recreate performance issues. The precise application/network source ZIP is copied and verified from the verified package, and the fixed dependency source code four links are accessible.

## Release operations and verification

The tool connector is used to read the latest Release, remote main and ANR author statement; because there is no Release writing/binary upload interface, the native gh is used. The script is located in E:/项目/Veyra/reports/codex-release-2.1.6-20261113: init.py, docs.py, package.py, metadata-adjustment.py, cold.py, upload.py, verify.py, finish.py. Source code regular fast forward and main, git push --atomic nrvideo main v2.1.6 v2.1.6-sources; no origin or private checkpoint is pushed. First create a draft/upload, then check the server size/SHA and verbatim text of each asset, then PATCH expose and set the application Latest.

All public download entrances are HTTP 200, ZIP prefix anonymous sampling can be downloaded, and the summary anonymous full GET matches; the complete ZIP has been hashed locally file by file and is consistent with the GitHub server SHA, and the two large packages are completely re-downloaded anonymously. The two Release texts are word-for-word consistent with the preliminary documents, and the two QR codes of Sponsor/10 Group each have a width of 220, the image bytes/labels and the README have passed the inspection. 2.1.5 The original text/tag/asset ID, size, SHA and application/network source code are maintained, and natural changes in the number of downloads will not be modified.

To correct the relative link between the root directory update instructions in the package and the acceptance document, add an MD alias with the same content and update the manifest. The original byte of the existing ZIP local record is copied, and only the zipfile rewrites the central directory and two text members; all members are re-decompressed and SHA verified, and no running binary is changed. Unverified ZIP operations are not considered passed. Successful GitHub uploads do not impersonate features or other GPU acceptances.

29 Original working tree HEAD/status/dirty file SHA verification, main only allows this authorization to advance. Only the two decompression verification copies of this round will be decommissioned after path/parent chain reparse/process check; CLEANUP.json is recorded, and the complete app/ZIP/corresponding source code/current build and necessary evidence are retained. The original ANR package, user configuration, dependency/Junction, official 2.1.5 and other versions of this machine are maintained. Single Agent self-review, no declaration of independent Reviewer, no group posting, and no shutdown.

The final facts and server response are in reports in the same task FINAL.json; the actual upload log is in logs in the same task.
