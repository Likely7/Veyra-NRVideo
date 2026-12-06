# 2.1.2 Release execution record - 2026-11-02

The user explicitly authorizes the public release of Claude's latest deduplication repair package to Likely7/Veyra-NRVideo, updates the group code and organizes all updates since 2.1.1. Unauthorized sending of group messages; group announcements are delivered as text.

The product source is 358be8c, the main EXE33d8e615..., only copied from the immutable original ZIP, and the running decompression directory is not read as a donor. The original two packages and source code/configuration are retained. Unique to the remote end, 27d04bd only updates star-history.svg, which has been merged normally and does not cover the remote end.

Pre-release verification: Donor ZIP digest, each file size/SHA256, safe path and accurate manifest set; original program/QML/shader/runtime/model remains unchanged; source code file is checked for no SDK/proprietary binary/user data; run package update instructions, QR code and authorization metadata, regenerate the manifest; check GitHub asset digest, source code label, latest and the actual address/width of the two QR codes after release.

Original build test: 8 groups of contracts, QtQuick132/0/1, 3 groups of GPU function short tests, two packages of decompression cold start, see BUILD_2.1.2_TEST_2026-11-02.md. The product code will not be changed during release and organization, and user capture cards and real configurations will not be repeatedly occupied. The actual RX7000 card is not inferred from the RTX5070 results.

The actual commands and results of building, archiving, uploading and remote verification are written to E:/项目/Veyra/reports/codex-release-2.1.2-20261102/FINAL.json; append WORKLOG after completion. The source code package is submitted using release preparation, and the product directory must be the same as 358be8c. The README link of the new package contains the complete migration method; the source code Release retains the fixed dependency source code link.


## Published and verified

2026-11-02, released [2.1.2 running package](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.1.2) and [Corresponding source code](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.1.2-sources). Latest points to v2.1.2, both official releases, not draft/pre-release. Release ready for submission `899590f6864391b89fcb24d1842e88a41addb780`;Prod build commit 358be8c, main EXE33d8e615...keep.

- Veyra-2.1.2-NVIDIA-win64-portable.zip: 676597909 bytes, SHA256 `34d91df21a6a6c5928c7e32e2ce4b17fa9deaf484e9e1e4f0aaf441c1ab21142`. 
- Veyra-2.1.2-AMD-win64-portable.zip: 716543875 bytes, SHA256 `94dab9547146cc595436158ab64708c7d460a9d20da602d8adae2cc4a2462c92`. 

Application source code SHA256 `950fb21830918ba8e12a4c4ead75f60022c361d8074c830dd38de4ad2c14cb15`;Add network source code `0b4657f1340ed4775e702a9eda27cbc558a49ee5d4a2ed25bbecdd2447d3eb48`. The two running packages only replace the document/QR code/release metadata, and the new/changed path of the old payload has been recorded in PACKAGING.json. Program/QML/shader/Running Components/Model Bytes have not been changed. The two ZIP digests of the original donor were verified and verified file by file, without touching the original test directory or user settings.

implement:`git fetch nrvideo main --no-tags`, merge the remote star-history normally;`git archive`Generate 899590f source code;`python -X utf8 -B scripts/acceptance/release-2.1.2.py`Complete ZIP/path/manifest/model/running component identity audit;`git push --atomic nrvideo main refs/tags/v2.1.2 refs/tags/v2.1.2-sources`; `gh release create --draft`, Upload the verification server summary asset by asset, first disclose the sources (non-Latest), and then publish the running package (Latest). External orchestration/receipts are in reports/codex-release-2.1.2-20261102.

The remote verification passed: the GitHub SHA256, byte count and uploaded status of the five assets are all equal to the local one; the anonymous HEAD of all download URLs is 200; the two QR codes were actually successfully downloaded anonymously, each with width 220 and the new group code SHA256 fe347a447849bd7257ab5f343fa488e54a271ce88c4223c1b0773ccf383bc9ab is exactly the same as the user's original image; the README is bilingual and the support group code/validity period is correct; the release tag is resolved to the above source code submission; the 4 fixed dependency source code server SHA256 is consistent with the statement.

Release orchestration once encountered REST querying drafts by tag and returning 404. We have switched to using the certified release list to obtain the ID and operate without false reports of successful release or modification of the binary. There are no changes to the product source code, and Claude's targeted testing of the same build is used, without duplicating the capture card. The latest official ZIP and corresponding source code, summary and necessary reports are retained; there is no decompressed copy in this round, and the newly released files are about 1.37GiB. It does not claim to measure the physical recovery amount. The original test package/user configuration is retained.

The group announcement has 990 characters. Save reports/codex-release-2.1.2-20261102/GROUP_ANNOUNCEMENT.txt. Only the text is delivered and not sent to the group chat.
