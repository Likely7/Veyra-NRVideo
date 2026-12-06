# Veyra 2.0.6 official release receipt

Released: https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.0.6; Release ID 405696687, published_at 2026-10-07T11:47:13Z, not pre-released, latest verification passed. The tag v2.0.6 points to the main merge e3aa842a00f693a4a17d1fc4c454d0ebc59428f6, and releases the source code e1f6952a6ab11483fc6ff67177d8d390a8faea2f. The two trees are exactly the same. The closing documents will be submitted separately without changing the labels, products or assets.

## Build and return

Press [Release Acceptance](RELEASE_2.0.6_ACCEPTANCE_2026-10-07.md)Performed new 2.0.6 production/test build, NR→FSR graph 20 items, ABI 62 items, effects chain 264 items, capture color 213 items/format negotiation, GPU color 124 items, VFG GPU 913 items/settings 331 items, and four NVENC exports (720p4X, 4K NR4X, canceled, missing runtime) and GTA medium 4X/high 2X normal priority preview. Build source input and bind the final source code hash by hash; PE digital version 2.0.6.0. Real AMD HIP/FSR4.1/Xbox and Blackmagic HDMI are not accepted in the actual card of this machine, and NVIDIA's continuous graphics memory growth has not been repaired.

package.py generates a complete package and corresponding source code for clean release source code; audit.py passes all manifest files, running component identities, driver exclusions and PE dependency closures of both manufacturers; ZIP CRC and all payload SHA pass. Final ZIP cold boot: AMD 10.562 seconds/exit0/26 Qt/FFmpeg modules in packages; NVIDIA 10.109 seconds/exit0/26 Qt/FFmpeg modules in packages. They are all based on RTX5070 native playback and cannot replace AMD hardware inference/encoding.

remote.py push/draft creation and external resume-remote.py upload/verify-draft/publish/verify-public: ordinary atomic push main+label, draft upload 5 assets, server size/digest item by item is equal to the local machine; the text is consistent word for word, the label/main is consistent, and the official latest check is passed. Re-download SHA256SUMS bytes consistent, 5 assets/page/dual QR/Ko-fi button HTTP200. The remote SHA256 of the new group 5 QR code is equal to the user's original image 5cb236ce664cd523681a6a4fa83180d2ada6d9fe7209a70921a0d95d93fd62bd, the double QR has a width of 220 each, and the original sponsorship URL, Discord and Ko-fi are retained. The old v2.0.5 ID/text/release time/assets are completely retained.

## Exceptions and recovery during release phase

The source code/tag is pushed successfully, and gh release create successfully creates draft ID 405696687, but the subsequent GET releases/tags/v2.0.6 returns HTTP 404; the list and GET releases/405696687 confirm that the same draft exists and has no assets. The original remote.py draft was therefore exited before uploading, was not re-created, and was not published in advance. Use E:/项目/Veyra/tmp/release-2.0.6-20261007/resume-remote.py to continue uploading/verifying/releasing the same draft according to the verified ID; the original Git source code, tags, and assets will not be changed. The external helper, original publisher SHA, and failed commands/reasons are recorded in logs/remote-recovery.json; upload.json also records the upload results. Drafts are queried by ID, and tag commit, latest, asset digest and text are still checked after publishing. Old Release assets are compared using ID/name/size/digest/creation update time/URL, and the increase in download_count caused by user downloads is not regarded as file tampering; it is finally checked against previous-release.json. When generating this receipt, use finish-with-recovery.py to append the actual exception description, and the published finish.py source code is not modified.

## assets

| document | byte | SHA256 |
|---|---:|---|
| Veyra-2.0.6-AMD-win64-portable.zip | 355334521 | 5e6f55a17214d5d03bb577b9a4fce14e90754854fef4891f4af9ef0416763275 |
| Veyra-2.0.6-NVIDIA-win64-portable.zip | 714362289 | ddc4c3a74508ceac19a9f829eff918d8b23fa43db5db8e4936effe7f9212cf6b |
| Veyra-2.0.6-source.zip | 70410696 | 6dbc254b3fec3e945fb418225bc8ef8d7b0f8af0ad7a5c50ede5955205823f89 |
| Veyra-2.0.6-dependency-source.zip | 598704862 | 4eccde6343d66e0511b641aaacc12b999e424738a383fcce268d762abb3dceb9 |
| SHA256SUMS.txt | 398 | 412e298b1bb9ed8f91d46c2bd28b2db1508a0fb57481dedd66b02a7e9fd73dd1 |

The dependency source code is the same as 2.0.5 byte by byte 4eccde63..., only the name is changed to 2.0.6; patched FFmpeg, static dependency source code and re-linking materials are retained. The application source code ZIP comes from a clean release submission, excluding only one historical tracked pyc; the original files in Git are retained. The source code does not have SDK/runtime/model, and the user package does not have test provider/log/media/personal profile/PDB/LIB.

## protection and paths

Execution receipt: E:/项目/Veyra/logs/release-2.0.6-20261007/; final assets: E:/项目/Veyra/releases/release-2.0.6-20261007/; independent decompression: E:/项目/Veyra/verify/release-2.0.6-20261007/; build/test/tmp are in the same task subdirectory. archives/release-2.0.6-20261007/start.json fixes the start bytes, and source-before/final.bundle can restore the source code. Guard reviews 33 other working trees, 495 existing modifications, and 3678 old products/evidences; main only allows this merge and the final submission of three files, and does not modify the old baseline. For product regression and compilation records, see Release Acceptance, and for release interface exceptions and corrections, see the next paragraph. The group announcement is written into GROUP_ANNOUNCEMENT.txt and is only delivered to the user, not distributed on behalf of the user or shut down.

## data boundaries

VFG +50.0%/+69.0% comes from the previous adjacent matching RTX5070/GTA4K30/single-layer 1080p NR/normal priority comparison; the new 2.0.6 single-round retest is recorded separately and is not combined into a new causal percentage. Metering is software rendering submission FPS, which is not equal to physical refresh/screen delay/video memory drop. AMD graph regression uses real FSR3.1.5 and deterministic NR test providers and cannot pretend to be HIP inference.
