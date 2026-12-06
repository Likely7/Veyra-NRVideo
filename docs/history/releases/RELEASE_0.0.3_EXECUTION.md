# 0.0.3 Publish execution records

Status: Published. User 2026-09-11 authorized to publish the current version to `Likely7/Veyra-NRVideo`, updated source code, Chinese and English README and complete portable package, version 0.0.3; keep 0.0.2 assets and tags unchanged.

Source code submission `83f6353803861307b7003213dc510a837b6f3966` with annotation tags `v0.0.3` Already atomically pushed to nrvideo/main. Release ID `386798119`, public time `2026-09-11T05:09:04Z`, `isDraft=false`, `isPrerelease=false`, the latest interface returns v0.0.3. Link: https://github.com/Likely7/Veyra-NRVideo/releases/tag/v0.0.3. The four attachments state=uploaded, the remote digest and byte count are all consistent with the local machine; the GitHub README blob is consistent with the submission. From now on, only the release record will be supplemented, and the EXE, asset or mobile version labels will not be changed.

Issue the command:`git push --atomic nrvideo HEAD:main refs/tags/v0.0.3`; `gh release create v0.0.3 --repo Likely7/Veyra-NRVideo --verify-tag --draft --title "Veyra 0.0.3" --notes-file docs/RELEASE_NOTES_0.0.3.md`; `gh release upload`Upload the two ZIPs and their.sha256; after comparison `gh release edit v0.0.3 --repo Likely7/Veyra-NRVideo --draft=false --latest`. In the draft stage, REST query by tag returns 404, use`gh release view`Obtained the draft and assets and completed the verification without duplicating the Release creation.

## scope

Includes the current NR dual runtime, live streaming compatibility experimental switch, v10 presets and MSVC/Ninja dependency fixes. The major overhaul of the professional UI is only a plan, not an implementation. The capture failure has been recovered by the user explicitly selecting WGC: BitBlt was automatically selected in the local OBS log at 12:48:59, and WGC was manually selected at 12:53:57. User feedback video appeared; accordingly, the README gave the correct capture steps, without adding software prompts or claiming to switch the swap chain to solve the fault.

## Binary and source code isolation

It continues to use the six enhanced runtime files of 0.0.2, FFmpeg, Microsoft CRT, its own shader and license; additionally includes the community NR specified by this user and released with the current version, the path `runtime/experimental/nr-community/nvngx_dlssnr.dll`. Community File SHA256 `984BEE0F775C277D5829B8FD6775D53A7B0F75396C852B3AAF06A18375F81014`, 310.8.0.0, 165840496 bytes, signature `HashMismatch`;The original version with a valid signature is still used by default.

The packaging script checks the source hash and signature status by file. Only specified community files are allowed to specify HashMismatch, and other file audits are not generally relaxed. Identity locks are not restored at runtime. The source of the community version is the local file specified by the user, which has not been modified or re-signed; see the detailed license location `RUNTIME_COMPONENTS_0.0.3.md`, do not interpret the official license as a general license for community files.

Only Releases contain running binaries; source code, Git history, and LFS do not contain SDKs, running DLLs, models, development headers/libraries, or test media. The source code data corresponding to FFmpeg is separately provided as a Release attachment, and is subject to the existing LGPL release process.

## Plans and Evidence

1. Synchronize version/README/Release Notes/component list, build independent `out/build/release-0.0.3`, does not cover running user processes.
2. Explicit manifest packaging, generating SHA256 and audit records, unpacking outside the project with clean PATH, manifest-less boot with real GPU, NR run version, display switches and export regressions.
3. Audit the Git temporary storage and history, submit the source code, push it to nrvideo/main and create the v0.0.3 tag; upload all attachments of the draft Release and compare the digest/size before releasing it to the public.

## final candidate verification

Brand new directory 174 target build exit0, log `logs/release-003-build.log`. Final EXE product version 0.0.3, SHA256 `D9C7DCCEA7B1538066CC648D7C8E0D5513439A367E0999A70E614556FAB6395C`. 81 CPU contract items passed, 42 preset group migrations and v1 upgrade/full field round-trip passed.

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Root . -Preset x64-release -BuildDirectory out/build/release-0.0.3
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/package-portable.ps1 -Root . -Version 0.0.3 -BuildDirectory out/build/release-0.0.3 -OutputDirectory out/releases/0.0.3
python scripts/package-ffmpeg-source.py --version 0.0.3 --prefix C:/veyra-deps/installed/x64-windows --vcpkg C:/veyra-deps/vcpkg --source C:/veyra-deps/vcpkg/buildtrees/ffmpeg/src/n9.0.1-1250e74153.clean --output out/releases/0.0.3/Veyra-0.0.3-FFmpeg-source.zip
out/build/release-0.0.3/veyra_repair_preset_tests.exe logs/release-003-presets.v1
out/build/release-0.0.3/veyra_repair_contract_tests.exe
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/acceptance/portable-smoke.ps1 -PackageDirectory "$env:TEMP/Veyra portable 003 verified/Veyra-0.0.3-win64-portable" -InputFile loop/local/fixed_clips/test_av_1080p.mp4 -OutputDirectory logs/release-003-portable
python scripts/acceptance/ui-nr-runtime.py "$env:TEMP/Veyra portable 003 verified/Veyra-0.0.3-win64-portable/Veyra.exe" "$env:TEMP/Veyra portable 003 verified/Veyra-0.0.3-win64-portable/runtime/experimental/nr-community/nvngx_dlssnr.dll"
python scripts/acceptance/ui-broadcast-mode.py "$env:TEMP/Veyra portable 003 verified/Veyra-0.0.3-win64-portable/Veyra.exe" --xess
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/gates/delivery.ps1 -Root . -BuildDirectory out/build/release-0.0.3 -PlayerExe "$env:TEMP/Veyra portable 003 verified/Veyra-0.0.3-win64-portable/Veyra.exe" -PortablePlayer
```

- After decompressing the temporary directory outside the package, clear the development PATH and temporarily remove the manifest. Empty windows, basic playback, community SR+NR+FG, original SR+NR+FG, and VideoSR+NR+FG all exit0.`logs/release-003-portable/result.json`. Confirm that the two actual NR module paths point to the original and community subdirectories in the package respectively. NR/DLSSG Create `0x1`, SEH0, effectively execute and save the image to be non-black; the three enhanced images are all 3840x2160, and the RGB standard deviation is at least 75. VSR follows the driver NGX implementation and does not claim that the nvngx_vsr.dll in the package has been mapped on the local machine.
- Actual UI original/community round-trip and missing file fallback PASS,`logs/nr-runtime-switch/1789102928174822400/result.json`. Actual XeSS switch with live mode round trip, pause, full screen, total enhancement off and two-size layout PASS,`logs/broadcast-mode/1789102958375091400/result.json`. 
- Finally decompressed the EXE to participate in delivery, 23 PASS items, 47.474 seconds,`logs/delivery/cb1f9a5f77524603a6bd29d1d0f630e7/result.json`. Covers NR/NVOF, native 4K correctness, playback pause seek, picture saving, H264/HEVC including audio track and frame number/timeline, and cancellation. These tests are not considered external evidence of successful recording.
- After the ZIP is reopened, the size and SHA256 of all 51 manifest entries are checked. The member set is exactly 51 entries plus package-manifest, for a total of 52 files; there are no additional files. Package audit `out/releases/0.0.3/package-audit.json` forbiddenFiles=0. 

| Release assets | Size / SHA256 |
| --- | --- |
| Veyra-0.0.3-win64-portable.zip | 298999496 bytes; `3A37336BF09177A8224AA5F15C2FB9333AF5657F37F3B86411DD4AB0BC9E1D7B` |
| Veyra-0.0.3-FFmpeg-source.zip | 23248643 bytes; `82D055AF7D335269EC87E859BBEC7C0973C65B72E7C7EF23A6F9A69335624D4D` |

Both ZIPs are accompanied by their own.sha256 files. There are 10,442 pieces of FFmpeg source code information. The LGPL configuration of vcpkg SPDX and the delivered DLL has been checked, and NVIDIA SDK is not included. Git tracked files and historical objects were audited by name/volume and no running DLL/SDK/model/development ZIP was found; there was a synthetic test MP4 that had been removed in history, and it was not a newly released file this time.

A single test takes less than 300 seconds; there are no build/regression failures in this round of release candidates, and previous functional development failures remain in the corresponding plan. There is no new RTX40 real machine, real card end-to-end delay, external recording rhythm or long-term stress test. The local 5070 will not be extended to the full series acceptance.
