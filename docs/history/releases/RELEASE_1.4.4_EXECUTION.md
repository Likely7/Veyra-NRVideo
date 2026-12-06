# 1.4.4 Official release of execution records

2026-09-22 The user confirmed that the local test package is available and required "publish 1.4.4 to GitHub, write an update report, and keep only the update log of README"
The latest and old versions have been deleted. For details, please see "Release", and are authorized to push and publish. After the release, users pointed out that the introduction and introduction of README were rewritten for the first time.
The menu and usage tutorial have been deleted together (the original intention is to only keep the latest update log), which has been `b5821cc` from `d93864f` Retrieve the entire text,
Only the 1.4.4 changelog is kept.

## Source code and branch audit

- public baseline `v1.4.3` = `05998da` (`checkpoint/pre-144-merge-20260922`). 
- Source code submission for this release = `6851c27`, release scope `05998da..6851c27` 65 submissions, 150 files total
  (+10977 / −720), the maximum new blob size is 0.74 MB (WORKLOG), **No SDK, no runtime library, no credentials, no test media**.
- integration point `6c72c35` (merge 1.4.4 repairs: capture, frame generation, presentation and UI). 
  The following repair branches have all been merged into main, use them one by one `git merge-base --is-ancestor` Check, do not infer by branch name:

| branch | content | Already incorporated |
| --- | --- | --- |
| codex/playback-nr-20260920 | Playback/NR return (frame sync preamble, subtitles, settings) | True |
| codex/capture-color-144beta-20260920 | capture color/range with Elgato MK.2 HDR | True |
| codex/5090-capture-fg-20260921 | capture side frame generation delay and rendering | True |
| codex/fg-stability-20260921 | frame generation history/flicker fix | True |
| codex/fg-utilization-20260921 | Output upper limit access generation amount | True |
| codex/bounded-full-chain-20260922 | Bounded full link (HDR query, capture format identity) | True |
| codex/fg-independent-repair-20260922 | Unified fixes for batches 1–10 + frame sync redo | True |

- Two new pre-release submissions are added in this round:`d93864f`(Strict frame generation rhythm line rearrangement, rolling commit redraw + new regression testing),
  `6851c27`(1.4.4 update report, communication group QR code, and README update log are replaced by 1.4.4). Append after publishing `b5821cc`: 
  Retrieve the accidentally deleted README introduction/menu/tutorial, and only the update log of 1.4.4 is retained.
- Inside the warehouse `%SystemDrive%/`(an empty directory tree, not a product of this version) moved out to
  `E:/项目/Veyra/tmp/junk-systemdrive-20260922`, so that the clean worktree required for source code packaging is established;
  No files were deleted.

## Builds, packages and sources

- Build directory `E:/项目/Veyra/build/release-144-20260922`: Ninja + MSVC 14.44, Release, 
  `VEYRA_DISPLAY_VERSION=1.4.4`, `VEYRA_ENABLE_D3D12_DEBUG=OFF`, `VEYRA_ENABLE_REMOTEPLAY=ON`, 
  FFmpeg root `C:/veyra-deps/ffmpeg-ps5-dav1d-installed`(With PS5 H.264 slice patch and dav1d).
- Publish EXE `Veyra.exe` SHA256 `92AC81B14AB050895B33FD2A822C179F65C4A42BD89C6C00772B89C5684D7121`
  (1.4.4, 13 662 720 bytes), which is completely consistent with the EXE in the test6 package that has been accepted by the user.
- Carrying bag:`scripts/package-portable.ps1 -Version 1.4.4`, output
  `E:/项目/Veyra/releases/1.4.4/final/Veyra-1.4.4-win64-portable.zip`, 
  472 478 966 bytes, SHA256 `BFF5149B55F8665FEBEAECEEE421956DF72370FA56515A013EE6ABBD45B8878B`. 
  The 12 enhanced running files have the same identity as 1.4.3 (item-by-item hash/signature verification passed), including file-by-file
  `release-runtime-manifest.json` ×3 and `package-manifest.json`;Load 129 items.
  Description: The build directory originally lacks FFmpeg DLL. Press `scripts/build.ps1` The existing steps copy the 6 DLLs to the build directory and then package them.
- Corresponding source code:`scripts/package-release-source.py`, archive and read back 919 files from clean HEAD,
  Merge the corresponding source code ZIP of 1.4.1 FFmpeg / RemotePlay that has been verified by SHA256 (dependencies remain unchanged, and the file name retains the original version).
  `Veyra-1.4.4-source.zip` 215 437 386 bytes, SHA256
  `7d3a8efed76422eab536d714221f579f1478921b927149fbb5adffa8635c53ba`, record submission `6851c27`. 

## Local official package acceptance

- Portable smoke `scripts/acceptance/portable-smoke.ps1 -CaseSeconds 7`, 
  Input `loop/local/fixed_clips/test_av_1080p.mp4`, output
  `E:/项目/Veyra/tests/release-144-20260922/portable-smoke-final/`: **7/7 PASS**, 
  `passed=true`, `exeHash=92AC81B1…`, case by case exit=0 and screenshot generated:

| use case | Process frames | Generated frames | Second |
| --- | --- | --- | --- |
| empty | 0 | 0 | 7.5 |
| baseline | 344 | 0 | 7.7 |
| community-sr-nr-fg | 197 | 4 | 8.0 |
| dlss-sr-nr-fg | 199 | 3 | 8.0 |
| video-sr-nr-fg | 223 | 6 | 8.1 |
| fresh-defaults | 344 | 0 | 7.7 |
| ampere-nr | 227 | 0 | 7.9 |

  Even though the PATH is narrowed and the manifest is temporarily removed, the script still requires all dependencies to come from the directory within the package. After verification, the manifest has been restored.
- **One failure and correction (record kept)**: First time with 4K footage `p001.mp4` run,`video-sr-nr-fg` Assertion failed
   (`gpuSrP95Ms=0.000`,none `[video-sr]` log). The reason is that the use case requires "source resolution smaller than 4K target",
  When inputting 4K, super resolution is directly bypassed (the 1.4.3 record also states "actual SR is bypassed by native 4K"), which is not a product regression;
  Passed 7/7 after switching to standard 1080p fixture. This product is moved to
  `E:/项目/Veyra/tmp/portable-smoke-4k-input-attempt/`. 
- Impact threshold test:`veyra_settings_layout_tests`(new, 0 failed),`veyra_slider_reset_tests`, 
  `veyra_control_paint_tests`, `veyra_ui_contract_tests`(384 use cases),`veyra_repair_contract_tests`(205 items)
  All exit=0. The frame generation scheduling logic has not been changed this round.

## Official release completed

- Push:`git push --atomic nrvideo main refs/tags/v1.4.4` If successful, only main and this tag will be pushed, and other historical branches will not be pushed.
  remote `main=6851c27`, endorsement label `v1.4.4=9e21d18 → 6851c27`. 
- Release: `gh release create v1.4.4 --verify-tag --draft --notes-file docs/RELEASE_NOTES_1.4.4.md`
  Upload 4 assets, check that the body is exactly the same as the local notes (5726 characters), and then
  `gh release edit v1.4.4 --draft=false --prerelease=false --latest` release.
- Release address: https://github.com/Likely7/Veyra-NRVideo/releases/tag/v1.4.4, release ID `393860692`, 
  Release time 2026-09-22T15:23:44Z.
- Remote assets (state=uploaded, size/digest is consistent with local):

| assets | size | SHA256 |
| --- | --- | --- |
| Veyra-1.4.4-win64-portable.zip | 472 478 966 | BFF5149B55F8665FEBEAECEEE421956DF72370FA56515A013EE6ABBD45B8878B |
| Veyra-1.4.4-source.zip | 215 437 386 | 7D3A8EFED76422EAB536D714221F579F1478921B927149FBB5ADFFA8635C53BA |
| Two.sha256 | 98 / 90 | Comes with package |

- Post-release verification:`releases/latest` return `v1.4.4` (draft=false, prerelease=false); 
4 download addresses and two QR code image addresses all HTTP 200; remote `README.md` / `README_EN.md` The changelog only remains for 1.4.4
(Introduction, function list and usage tutorials are updated by user. `b5821cc` recover),
  Each of the two fixed QR code blocks in the text `width=220`(The sponsorship code follows the 1.4.0 asset, and the exchange group code is `docs/images/1.4.4/community-group.png`). 

## Leftover and unaccepted

- The communication group QR code is valid within 7 days (before 2026-09-29); after expiration, you need to enter the update again. At that time, only the pictures and references will be changed, but the assets will not be changed.
- `E:/项目/Veyra/tmp/` There are two intermediate products left:`release-144-partial-stage/`(Semi-finished product when packaging failed for the first time) and
  `junk-systemdrive-20260922/`. This round of environment has automatic approval interception for recursive deletion. It was not forcibly bypassed and moved to tmp instead.
  Awaiting user cleanup instructions.
- True 1080p→4K super resolution +NR DLSS 4X/6X long interval, XeSS 4X heavy load continuity, independent input denoising,
  The XeSS/FSR provider output frame limit and Dolby Vision P5 have not yet been resolved; the look and feel of real cards, multiple monitors, and HDR screens are inconsistent with
  Input-to-photon delays are still subject to user acceptance. The text of the release has been spelled out item by item, and the claim has been repaired by inaction.
