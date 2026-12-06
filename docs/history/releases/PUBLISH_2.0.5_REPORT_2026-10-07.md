# Veyra 2.0.5 official release receipt

Published: https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.0.5, GitHub Release ID 405358232, published_at 2026-10-07T03:59:46Z. Official version, not pre-release, passed GitHub latest verification. The release tag v2.0.5 points to the main merge 939f1a5afa7b1d122adf656d157d4df6b6fad9af, and the release source code commits e44e828119710b8f031cc968e8ddb1982aecc873; the tag/source tree is the same. The closing documents will be submitted separately without changing the labels or assets.

The product continues to use tested version 2.0.5: EXE SHA256 acd49a23074b58ec9698d260d63b2d5a59a640627e09a9b83f0127ae47ebb936, PE File/ProductVersion2.0.5.0. EXE/QML/shaders and NVIDIA215/AMD694 original runtime component bytes remain; this round only releases documents, scripts and metadata. 1724 start-up source inputs, 20 current acceptance receipts, 28 old working trees/495 modified files/53 historical evidence are protected by independent guards.

## Actual commands and results

Python3.11 -B runs publish-2.0.5-control.py: passed; package.py: two complete packages, application/dependency source code, 5 asset lists completed, load-by-load SHA and ZIP CRC passed; audit.py: file-by-file manifest, vendor isolation, PE import closure passed; cold.py: two final ZIP independent decompression, only system PATH/private profile basic playback and embedded subtitle startup passed. Cold start: AMD 9.781 seconds/exit0/26 in-package Qt/FFmpeg modules; NVIDIA 9.594 seconds/exit0/26 in-package Qt/FFmpeg modules. All are based on RTX5070 native operation and cannot replace AMD HIP inference/coding acceptance.

remote.py push completes the ordinary atomic push of the main+tag; the draft is created successfully, but the error of using the publish tag to query the draft returns 404, and the upload has not yet been executed. Then tmp/publish-2.0.5-20261007/remote-recovery.py continues resume-upload/verify-draft/publish/verify-public according to the existing ID 405358232, without repeatedly creating, overwriting or re-typing the installation package. All sizes and sha256 digests at the remote end are consistent with the local machine; the text, label/main and official latest are verified verbatim and passed. Naturally changing download counts are excluded when comparing old asset identities; old asset ID/name/size/digest/creation and update times are all maintained. For the recovery script/original script SHA and reasons, see remote-recovery.json; the remote README/support area four files are consistent with the exact Git blob, see remote-readmes.json. Actual re-download of SHA256SUMS is consistent with native, 5 public assets/Release page and dual QR and Ko-fi button HTTP available. Double QR width220, Discord/Ko-fi are retained; the old v2.0.4 ID/text/time/assets remain unchanged. No group messages or shutdown.

All receipts: E:/项目/Veyra/logs/publish-2.0.5-20261007/, including source-audit.json, stage-AMD/NVIDIA.json, cold-verify-results.json, main-merge.json, push.json, verify-draft.json, verify-public.json and remote-public-release.json. Product E:/项目/Veyra/releases/publish-2.0.5-20261007/; the source code bundle is in archives/publish-2.0.5-20261007/source-final.bundle and has been verified.

## Failure and review

The query interface for the first draft of the release script was used incorrectly and exited 1; the actual draft ID is 405358232, the tag is v2.0.5, and 0 assets have been confirmed, so use the release ID to continue. The installation package, source code submission and product bytes have not changed; it does not mean that the product test failed, nor will the failed call be recorded as passed. The recovery script is archived separately, and the release source ZIP is still the exact frozen product/release source tree.

After starting the strict guard, we found that 13 inherited files in the new checkout were converted by CRLF; all contents were first confirmed to be only different in newlines, and then the original bytes of the protected main were restored in the new own working tree, and the clean-filter blob was confirmed to be equal to HEAD. The old baseline/other working trees remain unchanged, and then guard passes. The original record checkout-line-endings.json is retained. The only historical tracked pyc is retained in Git, and the source code ZIP is explicitly excluded; existing source files are not modified/delete.

## formal assets

| document | byte | SHA256 |
|---|---:|---|
| Veyra-2.0.5-AMD-win64-portable.zip | 355214873 | 7a01a9092d948b8f627040bf4247bf70a42dd0efd8e864a1483ba5fc7a0c27d8 |
| Veyra-2.0.5-NVIDIA-win64-portable.zip | 714242595 | e731d3661cf326f160242ebc6b8cade547e40fe514e1503661e1d986e9064c74 |
| Veyra-2.0.5-source.zip | 70164855 | d15c74598ffc341173e42c912fa8999576e812ed7881aa7b08c0cc550c1ecf86 |
| Veyra-2.0.5-dependency-source.zip | 598704862 | 4eccde6343d66e0511b641aaacc12b999e424738a383fcce268d762abb3dceb9 |
| SHA256SUMS.txt | 398 | 1ff06292966739d1ab393b75bb73986f24fa65ce409e1a2cba1878283afac815 |

The dependent source code is the same as the 2.0.4 original package bytes (4eccde63...). This time it was renamed and provided with the Release; patched FFmpeg, static subtitles and streaming corresponding sources are completely retained. The source code does not have proprietary SDK/runtime/model, and the user package does not have development LIB/PDB/test media/configuration/log.

## Data and boundaries

fix2 is compared with the EXE statistical animation in reverse comparison. The NR interval dropped by 5.80%, and the UI submission dropped by 89.06%. It is only available for RTX5070/616.56/320Hz, GTA4K30, the original single NR internal 1080, and normal priority. The matching difference with 2.0.3 is +0.009%/−0.638%. The new 2.0.5 single round of 6.295ms does not count the new speed increase; UI submission does not equal delay/video memory. NVIDIA's video memory continues to grow and has not yet been located/fixed, and will be investigated in the next version; AMD's true high-resolution HIP offline export/encoding, physical HDR/tearing/VRR and long-term multi-device stability have not all been accepted. XeSS frame generation/node offline export is still not supported. Proclamations also retain these boundaries.
