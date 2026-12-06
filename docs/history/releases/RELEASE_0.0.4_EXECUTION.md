# 0.0.4 Release execution records

Status: Published. User 2026-09-11 explicitly requested that the current version be updated to GitHub, version number 0.0.4. Post to `Likely7/Veyra-NRVideo`, the legacy labels and assets remain unchanged.

Source code submission `cecf34e1f88ea3538f650ef38e46e26c56ef469d` with annotation tags `v0.0.4` Already pushed atomically. Release ID `386843250`, public time `2026-09-11T07:09:56Z`, `draft=false`, `prerelease=false`, latest interface confirmation `v0.0.4`:[Release page](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v0.0.4). All four attachments were uploaded, the remote digest/size is the same as the local machine, and the Release body is consistent with the version description; evidence `logs/release-0.0.4/github-release-published.json`. 

Issue the command:`git push --atomic nrvideo HEAD:main refs/tags/v0.0.4`; `gh release create v0.0.4 --repo Likely7/Veyra-NRVideo --verify-tag --draft --title "Veyra 0.0.4" --notes-file docs/RELEASE_NOTES_0.0.4.md`; `gh release upload` Upload two ZIPs and their respective SHA files; after verification `gh release edit v0.0.4 --repo Likely7/Veyra-NRVideo --draft=false --latest`. Not published to the old origin repository.

Source code temporary check 24 files, no binary/SDK/model/run directory was added; tracked file and historical name check found no running DLL or model object, history `third_party_local/depth/manifest.json` is a 2118-byte old text list, not a model. After pushing, first check that the Git blobs of the two READMEs are consistent with the release submission. During the upload, the user adds a new README submission on GitHub `51eb18d`, has been fast-forwarded and synchronized and retained; user changes will not be overwritten, no repackaging, and version labels will not be moved. The following post-release records are for documentation purposes only.

## scope

The software processing delay synchronization between recording files and capture has been fixed, as well as the audio pauses caused by NR fluctuations and XeSS frame coverage. For specific implementation, original failures and targeted regressions, see [ audio/video sync repair record](../reports/SOFTWARE_AV_SYNC_REPAIR_2026-09-11.md). Export integrity checks are not modified and persistent GPU overload or capture card common input lag is not treated as an issue that has been eliminated this round.

Synchronize CMake/EXE version, Chinese and English README, update instructions, component list and build documents; retain the automatically played GIF at the beginning of README. The FFmpeg source code packaging script is changed to explicitly require the version parameter to avoid using the old version number. Portable tests explicitly load the execution host's PowerShell Utility module, fixing reporting of write failures when called across PowerShell versions.

## Packaging and Identity

brand new `out/build/release-0.0.4` Build 174 targets, exit 0. EXE product version `0.0.4`, SHA256 `455B17D533D837A88B1A9D8BC27F452677A7D1010033E91EB9B37BF6353DFD9E`. Processes in the user's original development directory are not overwritten.

Following the seven running files of 0.0.3, the publisher checks SHA256, signature, version and specified file size; there are no new running components. Six original signatures Valid, designated community NR as HashMismatch, distributed in `runtime/experimental/nr-community/`. The source category, full hash, version, license location and removal method are found in [Component List](../reports/RUNTIME_COMPONENTS_0.0.4.md) and in-package manifests; manifests do not serve as program load locks. NVIDIA/Intel DLL, SDK, and models do not enter the source code Git.

New directory outside the project `%TEMP%/Veyra portable 004 verified/` After decompression, the size of the 51 manifest entries exactly matches SHA256, and the manifest itself is exactly 52 files. Pack `forbiddenFiles=0`;Does not include SDK headers, libraries, PDBs, logs, models, or test media. evidence `logs/release-0.0.4/extracted-audit.json`, `out/releases/0.0.4/package-audit.json`. 

| assets | Number of bytes | SHA256 |
| --- | --- | --- |
| Veyra-0.0.4-win64-portable.zip | 299001834 | F788E8EFDE257953166C871267C63597CF13325D0433FD620551C7F4E655E04F |
| Veyra-0.0.4-FFmpeg-source.zip | 23248643 | B08C43EB78AF709034835D4CF255D67DAB368B25D47967FD2F3B99D529CC3D38 |

Two ZIPs attached each `.sha256`. FFmpeg corresponds to 10442 source codes, vcpkg port/patch matches the installed SPDX, the license and build parameters are taken from the actual distributed DLL (LGPL 2.1 or later), and are not mixed into the NVIDIA SDK.

## actual command

Execute from the project root directory and use it for all PowerShell process tests. `scripts/run-short-test.ps1` Wrapping, a single external timeout does not exceed 300 seconds.

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Root . -Preset x64-release -BuildDirectory out/build/release-0.0.4
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/package-portable.ps1 -Root . -Version 0.0.4 -BuildDirectory out/build/release-0.0.4 -OutputDirectory out/releases/0.0.4
python scripts/package-ffmpeg-source.py --version 0.0.4 --prefix C:/veyra-deps/installed/x64-windows --vcpkg C:/veyra-deps/vcpkg --source C:/veyra-deps/vcpkg/buildtrees/ffmpeg/src/n9.0.1-1250e74153.clean --output out/releases/0.0.4/Veyra-0.0.4-FFmpeg-source.zip
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/acceptance/portable-smoke.ps1 -PackageDirectory "$env:TEMP/Veyra portable 004 verified/Veyra-0.0.4-win64-portable" -InputFile loop/local/fixed_clips/test_av_1080p.mp4 -OutputDirectory logs/release-0.0.4/portable-final
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/gates/delivery.ps1 -Root . -BuildDirectory out/build/release-0.0.4 -PlayerExe "$env:TEMP/Veyra portable 004 verified/Veyra-0.0.4-win64-portable/Veyra.exe" -PortablePlayer
out/build/release-0.0.4/veyra_audio_timeline_tests.exe logs/release-0.0.4/audio-fixtures
out/build/release-0.0.4/veyra_live_presentation_tests.exe "$PWD/logs/audio-jitter-20260911/4k30fps.mp4" "$PWD/logs/release-0.0.4/xess-native4k" --file-continuity
out/build/release-0.0.4/veyra_capture_audio_tests.exe --jitter
```

Log directory `logs/release-0.0.4/`,include `build.log`, `package.log`, `ffmpeg-source.log`, `portable-final-run.*.log` and `delivery.*.log`. 

## Verification and failure records

- Portable verification clears the development PATH, temporarily removes the manifest, starts from the working directory outside the package: empty window, basic playback, community SR+NR+FG, original SR+NR+FG, Video SR+NR+FG. Five groups passed,`portable-final/result.json`. The three sets of enhancements produce 224/222/227 generated frames respectively, and the actual module paths of the NR original/community match the selection.
- Feature18 Create `0x1`, SEH 0; VSR Create `0x1`, SEH 0, has actual GPU execution timing and output images. VSR natively can be provided by driver NGX, and the VSR DLL that does not successfully expand into the package must be mapped.
- The decompressed official EXE participates in delivery, 23 items PASS, 44.899 seconds,`logs/delivery/f0ab3a10a1ea44e99f8b20e619fbdbdc/result.json`, the EXE SHA is the same as the release package. Covers actual NR/NVOF, native 4K correctness, play/pause/seek/image, NVENC H264/HEVC tracks/frames/timestamps/cancel.
- Independent Release built audio complete return 68 PASS,`audio-full.stdout.log`; Native 4K30 NR+XeSS continuity 6 PASS, 100 real frames advance 3.33333 seconds / takes 3.33291 seconds, Extra Audio Pause 0, Last software deviation 1.5ms, Real XeSS PresentStatus `0`. capture audio `--jitter` 30/35ms fluctuation regression exit 0 (synthetic input, real WASAPI),`capture-jitter.stdout.log`. 
- The above five sets of software inspections passed in the first round, but when the final report of the test was written `Get-FileHash` Unable to parse, wrap exit 1, reserved `portable-run.*.log` and `portable/`. After explicitly importing Utility, the complete rerun passed without changing the EXE or lowering the assertion.
- Review the stdout of the two previous XeSS tests, each containing 6 PASS, and correct the 7 that were mistakenly recorded in the document; the original results and pass/fail status remain unchanged.

This version does not add real RTX40 machines, physical capture card end-to-end audio/video, screen scanning/speaker acoustic measurements or long-term live broadcast testing. The short test does not guarantee that double speed and absolute synchronization will be maintained under continuous overload.
