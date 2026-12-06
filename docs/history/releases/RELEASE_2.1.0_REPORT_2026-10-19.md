# Veyra 2.1.0 release receipt (2026-10-19)

Official version: https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.1.0, ID 417022047, published_at 2026-10-19T07:43:22Z; API confirmation is not draft, not pre-release and latest=v2.1.0. Source code page: https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.1.0-sources, ID 417022025, not latest. The two new labels are fixed 3b295e89b5151c69a121ffc9e198c505bb9ac7ee and will not be moved in the future; main already contains the previous repair and release data of both parties.

The two packages of bilibili-2.1.0-20261019 specified by the user are promoted as they are, only the external file name -test is removed, no reconstruction/compression is performed, and the internal 2.1.0-test/original directory/list is retained, PE2.1.0.0. Apply exact source code 66b3210, EXE SHA256 5b8a8920c4c67a4e1760e26b6c4f197ed532d429cca8effd59526642d7a03a65.

| assets | byte | SHA256 |
| --- | --- | --- |
| Veyra-2.1.0-NVIDIA-win64-portable.zip | 679283725 | `259a800768e24ee6b8b03e6ee537b5e2a1a7b9f60e7b39c6573055786da33391` |
| Veyra-2.1.0-AMD-win64-portable.zip | 465926556 | `e9ad547c0711f03d8277a47cae5e100b8817ee0da496916d56770d1c4927689e` |
| Veyra-2.1.0-source.zip | 72524010 | `d3ed0860cebef310eeceb5fafd790b553f78cecdf2d393e9f4c4d6ca87b32559` |
| lmxxf-044-corresponding-source.zip | 1285780 | `f83267c40fee6b36b183169e9e192089994628aa7b524357c8a0af5d4225070b` |

The main release has exactly two GPU packages, and the source code release has exactly two assets: application source/AMD corresponding source, and both FFmpeg/deinterlacing/dependent sources have fixed download links after verification. All remote assets uploaded, size/digest item by item are equal to the user's original; no old Release/tag/asset has been overwritten.

Update instructions manually cover AMD0.44 dual model, AA, 468-point beauty, PR57 capture format/window, #48 network, PR63/64 audio, full-screen operation, effect chain/export and sponsorship page; a complete index of 86 submissions/223 paths is also provided. No 5070 or simulated ABI is passed as a real AMD/VerMedia/BMD card, and no unmeasured performance percentage is added. The Lecram experiment remains suspended and has not been incorporated into this edition.

Two READMEs and two Releases have used the original images of the user's new 6 groups; after publishing, re-GET to check the image and SHA, and the sponsorship code is GET200; the two images are each 220 wide, and Discord/Ko-fi/Knowledge Base are retained. The documents in the original package are kept due to the user's request not to seal the package; the software exchange group entrance jumps to the latest README in the warehouse. The group announcement has 793 words, only a draft has not been distributed.

Command: git ordinary fast-forward main, atomic push main and two new tags; gh release create --draft --verify-tag/gh release upload; python -X utf8 -B scripts/acceptance/release-2.1.0.py remote; after checking the draft, gh release edit first releases the source code latest=false, and then the main version latest=true. The GPU acceptance was not re-run, nor was the existing short test passed off as a new test of this round; the new additions in this round were only released for verification, and the git diff --check and document link/picture/coding checks were passed.

All receipts are in E:/项目/Veyra/reports/release-2.1.0-20261019: local.json, dependency-digests.json, support-images.json, remote.json, final.json; the original DELIVERY/refs/old Release metadata is in the same task directory of archives; the four files in the same task directory of releases are hard links to the original files, and about 1.2GB are not copied anymore. The user's original ZIP/directory is maintained, no SDK/DLL/model is added to Git, no user configuration/driver modification, sub-agent, message sending or shutdown is required.
