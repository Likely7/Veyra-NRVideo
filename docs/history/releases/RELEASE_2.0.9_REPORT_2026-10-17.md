# Veyra2.0.9 release receipt (2026-10-17)

Official version: https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.0.9, ID415481126, published_at 2026-10-17T00:18:11Z, non-draft/non-pre-release; latest v2.0.9 confirmed by API. Source code: https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.0.9-sources, ID415481099, non-latest, two assets: application source code and new deinterlacing source code.

User-approved release has delivered the 2.0.9 test package. The two ZIPs only change the external file name, while the internal 2.0.9-test, manifest/original folder and all payloads remain, PE2.0.9.0, EXE SHA7add56b9651d6b629433419fb0d2d9d077057d9a77595ebeabbf4d5fb3b80f80. Without recompiling/repackaging, the official remote asset digest/size/state item by item is equal to the local original.

| assets | byte | SHA256 |
| --- | --- | --- |
| Veyra-2.0.9-NVIDIA-win64-portable.zip | 677304267 | `6618461d722428aff65e8eee1847cd673aaa02d6c00beab87b7e661b97e0f843` |
| Veyra-2.0.9-AMD-win64-portable.zip | 356014225 | `e9224fb7f546253e351d2262168a8cedd3c80319f68379392699ecb439c6cc83` |
| Veyra-2.0.9-source.zip | 71765370 | `efc2463bf09bb2936e36e3537bbb23a5de11e252d17aeabee41d099ad68ab408` |
| FFmpeg-9.0.1-deinterlace-module-source.zip | 22807881 | `f993629b6587bac09d26c3b365b59f009edd01e539c79436aae7775fc4448152` |

The main release has exactly two running packages and two new materials in the source archive; the original subtitle FFmpeg source and the dependency/relink source only retain the existing fixed links. The server digest has been checked and about 600MB of dependencies are not uploaded repeatedly. Corresponding to the application source c9e779b, product 0ac9d39, the label 08832f6 is released. Subsequently, only this receipt/WORKLOG will be appended and the main will be pushed normally without moving the label or modifying the assets.

## Full description and measured boundaries

Covering 57 non-merge commits/70 product build test paths of v2.0.8..bfce70b: new version SF310.9.16/defaultB and old A switch, migration/cache/export, PR44 five-card HDR/memory/low-frequency 20-byte statistics, 2 0 series waits for sample-related NVOF registration synchronization and failure status, fan subtitle cache/game screen and custom hotkeys, VRR/English bottom bar/address playback/deinterlacing in issues45/43/42/41, and silent stub correction for reusing CMake cache header files. Keep the source of contributions; do not treat intermediate submissions of diagnostics as new features.

RTX5070/GTA4K input/1080NR is the same as the old SF-v2 5.87296 → the new version defaults to 3.20118ms, NR GPU stage -45.49%; the model screen may be different, and it is not the same image quality FPS or optical delay guarantee for all graphics cards. 20/30/40 and AMD real card, real VRR/cross-screen, long-term NV memory issues remain unexamined/uncured.

README current version/new content/downloads and current NR/shortcut keys/build updates, other page descriptions and six groups/sponsored/Discord/Ko-fi/knowledge base sections are retained. Both Release texts are sponsored by WeChat and have six groups of QR codes width220, Discord/Ko-fi and four groups of knowledge bases. The public raw document/QR code/Ko-fi diagram and Release/four assets/two fixed source download entrances are actually accessible; the knowledge base anonymously requests HTTP200, only verifies the link, and does not claim to have read all documents.

## Acceptance and protection

The original NVIDIA1666/AMD2106 payload, 48/534 running components, ZIP CRC/file-by-file SHA/EXE/PE and application 2044 source code files have been verified. Old actual build tree 745 input SHA consistent, release new checkout 2 LF/CRLF differences verbatim normalized equivalent to Git object; no aliasing original SHA identical. The four final ZIP playback receipts are 395/404/402/403 original frames, no QML/GPU errors, the original evidence is reused, and the GPU benchmark is not repeated.

The newly released files are hard links to the original ZIP, and all products are E:/项目/Veyra/{purpose}/release-2.0.9-20261017. Only main in the 83 old working tree is allowed to be advanced, and the other 82 trees/95 old branches except main/509 dirty files/six original ZIP/old v2.0.8 main and source Release are maintained as they are. Please see reports/release-2.0.9-20261017/final.json for the results of bundle verify before and after source code and final remote/protection/asset verification.

The group announcement has been drafted to 799 characters, including download and knowledge base links, and is only for users to publish on their own. There is no sending of group messages/comments, closing issues, sub-Agents, driver/real configuration changes or shutdown.
