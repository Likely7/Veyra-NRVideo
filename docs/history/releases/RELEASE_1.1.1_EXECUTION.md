# 1.1.1 Release records

The user authorized to post to Likely7/Veyra-NRVideo on 2026-09-14. Baseline 831432f, release branch codex/release-1.1.1, archive checkpoint/pre-release-1.1.1-20260914. There is no shutdown request this time.

Scope: RTX30 independent experiment NR option; NR/SR/internal FG fully turned off for the first time; user-saved settings retained. Updated bilingual README, Release Notes, component and source code build instructions. The original seven run files and patched FFmpeg are used, and the user-specified NeuralScreen1.8.2 component DCC0DC24... is added, which is HashMismatch with the RTX40 community version. The DLL, driver entry or default driver settings are not modified.

## Build and test

- `out/release-1.1.0-build.cmd`(Inherit the existing build entry) Pass; Resource and ProductVersion=1.1.1, EXE SHA256 `4C7144A6F3160AF9A0B6446F40A7CC7A7E36AB65B76F9E9ADA9613FEBBF7FF99`. 
- The product code baseline 831432f has passed this round of real RTX5070 NR162 Evaluate, three running version switching and four 4K outputs in the same process, fully off by default, preset/architecture/UI contract and delivery23/23 (47.26 seconds). Release modification-only version resources, descriptions, package manifests, and portable acceptance scripts, see [Implementation Record]](../reports/RTX30_NR_AND_SAFE_DEFAULTS_2026-09-14.md). 
- `out/audit-release-1.1.1.py`: Three ZIP paths, complete list, file size/SHA256 by file, source code exclusion, eight running files/two HashMismatch and patched avcodec identities all passed. Evidence logs/release-1.1.1/archive-audit.json. No SDK, credentials, logs, personal configuration, or test media are included in the portable package; source code dependencies do not include proprietary binaries.
- Run independently after decompression `scripts/acceptance/portable-smoke.ps1 -PackageDirectory out/releases/1.1.1-verify/Veyra-1.1.1-win64-portable -InputFile loop/local/fixed_clips/test_av_1080p.mp4 -OutputDirectory logs/release-1.1.1/portable-smoke -CaseSeconds 15`. The results are appended below.

RTX30 real card, PS5/capture real card new return, long-term pressure and Smooth Motion overlay are not implemented. The success of 5070 compatible adaptation cannot be written as the success of all 30 series models.

Independent portable acceptance passed 7/7, each about 15 seconds: empty, baseline821 frames, RTX40 community 548 processing/546 generation, original 721/697, Video SR710/686, fresh-defaults824 frames and NR/NVOF/FG are all 0, new Ampere725 processing frames and real NR execution. After temporarily removing the manifest and isolating the PATH, it still passes; the FFmpeg and three NR module paths are confirmed to be in the package. Results logs/release-1.1.1/portable-smoke/result.json. The bilingual README/Release/component/build instructions in the package are consistent with the current source code item by item, and git diff --check passed.

## assets

Actual execution scripts/package-portable.ps1 -Version 1.1.1 -Root. -OutputDirectory out/releases/1.1.1 -BuildDirectory out/remoteplay/product-repair; package-remoteplay-source.py --version 1.1.1; package-ffmpeg-source.py --version 1.1.1 --prefix C:/veyra-deps/installed/x64-windows --vcpkg C:/veyra-deps/vcpkg --source C:/veyra-deps/ffmpeg-ps5-slices-source. Each source code script uses the corresponding file in out/releases/1.1.1 as --output.

| assets | byte | SHA256 |
| --- | ---: | --- |
| Veyra-1.1.1-win64-portable.zip | 421715775 | 17D1F9C6A56043014E62F598AB1C6DA492DF5BC040168B42AA9D836594951D6A |
| Veyra-1.1.1-RemotePlay-source.zip | 143745956 | 663D4030A457882CF50D1454780CD0F8EFE5422583A6038801CAEE70AFF3E0B6 |
| Veyra-1.1.1-FFmpeg-source.zip | 23253198 | 72945C1D42829C86ACAF886C731E5E0F210CFA2B56A18C1C16D138D22A69A0A9 |

Each is attached with.sha256, a total of six assets; ZIP files are 100, 17714, and 10451 respectively. FFmpeg avcodec keeps 0710F0D87A7FFCC9F998F1A35D0500345F6C66EB9A5A39C51D60D293142BD84F. The complete identity and source of the runtime can be found in RUNTIME_COMPONENTS_1.1.1 and the manifest in the package; the license is retained with the package, and the MIT application license does not pretend to be a community NR redistribution authorization.

## Release steps

After the acceptance is completed, fast forward and merge into main, submit and push main/v1.1.1; first create a draft to upload six assets, check the server size and digest one by one, and then publish it as latest. The actual release results will be recorded separately in WORKLOG, and the verified compressed package will not be modified.

Completed: main and v1.1.1 point to release commit 146f035; 2026-09-14T07:10:02Z officially released the latest, Release ID 388201201, draft=false, prerelease=false. All six assets have been uploaded, and the server size/SHA256 has been matched one by one before publishing; after publishing, the latest interface confirms the complete assets again. Address https://github.com/Likely7/Veyra-NRVideo/releases/tag/v1.1.1. Evidence logs/release-1.1.1/remote-assets-verified.json and published-release.json. Reading the draft by tag returns 404, and the query based on the release ID obtained from the list is successful; the assets are not repeatedly created or replaced.
