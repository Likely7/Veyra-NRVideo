# Veyra 2.0.6 release execution plan

In this round, users are explicitly authorized to build, merge into main, push and officially release GitHub 2.0.6, replacing the fully populated 4 groups with 5 group QR codes provided by users, and provide group announcements after release. There is no authorization to send group messages or shut down the device. The current command overrides the historical UI-only/prohibited merge release restrictions, and is limited to this completed repair and version release.

## Fixed inputs and ranges

- Release the work tree: E:/项目/Veyra/worktrees/release-2.0.6-20261007; branch codex/release-2.0.6-20261007.
- Starting point bf6e6517a62abc94ea8de043b8db938be0a8638d;main/remote nrvideo starting point af5bfc3a66afce3047868229a3070a91c0fc9c22.
- The product includes completed VFG optimization ddf71b1, Blackmagic/HDYC compatible 4294341, NR-first→FSR/blit output pass bf6e651; the engine will not be modified in this round. CMake only changed the value/display version to 2.0.6.
- The runtime library, model, patched FFmpeg and license follow the official 2.0.5 two-vendor package and are verified file by file; no test NR provider is added, and binary components are not upgraded.
- The original image of the new group code SHA256 5cb236ce664cd523681a6a4fa83180d2ada6d9fe7209a70921a0d95d93fd62bd, original byte copy docs/images/2.0.6/community-group.png; picture labeled 5 groups, 2026-10-14 valid before. Old WeChat sponsorship, Discord, Ko-fi retention, double QR code width220.

## Execution and acceptance

1. Independent start.json fixed start source code, 33 other working trees, 495 existing modifications, 3678 old running components/evidence files; source-before.bundle and old Release API receipts are saved in archives/release-2.0.6-20261007. release-2.0.6-control.py reviews each step and does not rewrite the old baseline.
2. accepted 2.0.5 dependency cache Configure a new E:/项目/Veyra/build/release-2.0.6-20261007 to build the product and related tests. All tmp/log/tests/release/verify are in the corresponding task directory of E:/项目/Veyra/, and the child process is private TEMP/TMP/profile; user configuration is not overwritten.
3. Serial execution of AMD NR→FSR graph, ABI, effects chain, HDYC/format/GPU color, VFG GPU/settings/short video export and GTA Normal preview regression. Each test should take no more than 300 seconds, and the build should take no more than 900 seconds, without running GPU work at the same time.
4. README only replaces the current version/latest update/download link/group code, and detailed bilingual Release Notes record revenue conditions, original statistical definitions, unaccepted hardware and known issues. Fresh regressions were separated from established matching performance controls.
5. After the clean source code is submitted, --no-ff is merged into main, and the tree must be consistent. Output NVIDIA/AMD complete portable ZIP, application source code ZIP, dependent source code ZIP, SHA256SUMS, a total of 5 assets. File-by-file manifest/SHA, PE dependency closure/vendor isolation, ZIP CRC, and finally ZIP independent decompression cold start passed.
6. Only push main and annotated v2.0.6 to nrvideo ordinary atomic; upload 5 assets in draft first, check the server SHA256 digest/size/text/tag, and then publish it as the latest official version. Keep the old 2.0.5 text/assets unchanged; check the public downloads, the original bytes of the group code, and the accessibility of sponsored images/buttons.
7. After the actual release is completed, only the status/work record/release receipt will be added to the main, and the tags/products/assets will not be changed; after final guard and remote verification, a group announcement of no more than 1,000 words will be delivered.

## results that cannot be inferred

The real FSR3.1 + test NR provider pixel regression on RTX5070 only verifies the output delivery of the image and cannot pretend to be AMD HIP/FSR4.1/Xbox real card acceptance. No claims of true HDMI success without Blackmagic cards. VFG FPS is a submission statistic for software rendering, not physical refresh rate or screen latency. High-magnification GPU work can still be over budget. The continued growth of NVIDIA graphics memory has not been located/fixed and cannot be written as resolved.
