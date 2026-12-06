# 2.0.7 Release input acceptance

This time, the existing 2.0.7-test-r2 will be released directly according to the user's decision, without rebuilding or changing the package content. Only the external ZIP name has been changed to 2.0.7, and the internal display/test description/manifest remains in its original state; this page does not claim that the display in the package has changed to another version. The software's support button opens the online README, so the six groups and knowledge base are available through the online portal.

## Actual current inspection

`python -X utf8 -B -I E:/项目/Veyra/tmp/release-2.0.7-20261013/audit.py`: exit0. 

- All NVIDIA1641/AMD2081 payloads match the package manifest byte by byte SHA/size; all ZIP items are read (CRC verification), and there are no duplicate names/dangerous paths.
- All 48/534 runtime manifests match one by one; the original EXE SHA is consistent, PE2.0.7.0, and 2.0.7-test-r2 is displayed. The old runtime signature/community identity will not be changed, and the original approval manifest record will prevail, and no false claims will be made to re-sign.
- Original application source code 1970 file item-by-item SHA, FFmpeg/dav1d/zlib and unchanged dependency source code hash/CRC check; newly uploaded application/FFmpeg source has no DLL/EXE/LIB/PDB/OBJ/model. Unchanged dependency sources continue to point to existing v2.0.6 assets and the same SHA, retaining the original link material.
- The release changes do not touch src/include/apps/qml/shaders/CMake, and the product is consistent with 67ab696. There are no proprietary runtime/SDK/models for new files to be added to the normal push range; the original tracked history cache will not be added.
- The four real cold start receipts of the original final ZIP were each bound to the same ZIP SHA and EXE: NVIDIA D3D12/software submitted 406/401 real frames, AMD D3D12/software 407/401, exit0. software based on actual`--obs-game-capture`Entry and log confirmation, previously invalid environment variable assumptions are no longer used.
- Chinese and English README/Release support/new report relative document link exists; six groups of PNG original bytes a237d642..., sponsored picture/Discord/Ko-fi reserved, two QR codes each with width 220.
- `git diff --check`Passed; the source code before bundle verify passed. The final verification of complete protection is recorded in reports/release-2.0.7-20261013/protection.json.

## Original acceptance evidence, do not pretend to be a retest of this round

[Refresh Acceptance](../reports/TEST_2.0.7_REFRESH_2026-10-12.md): Fresh and complete construction of 548 steps/27 goals, 16 groups of directed regressions, 100 timeline assertions, 3 content truth playbacks, and four final ZIP launches. Previously [Integrated Acceptance](../reports/TEST_2.0.7_REPORT_2026-10-12.md)28 groups, 378 formats/15GUI/52 geometry states and XeSS real GUI. VFG/XeSS/T911 data all indicate development conditions, and there is no new release performance A/B or full hardware stability.

Extended NR+DLSS hot switch playback 31/34, original 2.0.7 same playback 33/34, virtual timeline catch up timed out after cold initialization; concurrency is not the only root cause proven, failure is retained. There are still unresolved/unchecked items for NV long-term video memory, BMD/Elgato/HDR field and AMD/Intel.

## Upload fixed input

| Main Release file | byte | SHA256 |
| --- | ---: | --- |
| Veyra-2.0.7-NVIDIA-win64-portable.zip | 714741907 | 3105d62545a76b6e971c1e32f094bb312d5af22332e310c93c19f28550fd9036 |
| Veyra-2.0.7-AMD-win64-portable.zip | 355675904 | 24ea0ed5f8ce6a65d3769e946a870c2eda3383c30864ead612fc3af673b46a2d |

Application EXE `6fd35109d3c668f51fd7ce1609c8176e164227e2510473ef5a6276a34b1d713d`. For the corresponding source SHA and path, see [Build Instructions](BUILD_2.0.7.md). This round of external release directory saves the same immutable ZIP as a hard link, and the entire set of projects is not copied/decompressed repeatedly; the protection script verifies again that the original package has not changed. Recorded in E:/项目/Veyra/{archives,logs,tmp,reports,releases}/release-2.0.7-20261013. To complete remote publishing, there must be server digest/size/text/label/latest and public link receipt. This page does not replace the remote success.
