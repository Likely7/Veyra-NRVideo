# 1.0.1 Release Record

User authorized capture audio fix released as 1.0.1. Repair commit 79734ff, user log review eabf3c7; construction branch codex/release-1.0.1, merge the user README editor 77c2c04 of GitHub main, retain its deletion, and only complete the remaining details tag matching.

Updated version resources, bilingual README, Release Notes, and component/build instructions. The identities of the seven running components continue to be 1.0.0, and the community NR retains HashMismatch; FFmpeg uses the actual slice patch version, and the source code assets retain fixed Chiaki and all patches/licenses. The feedbacker's old version log was not used as a new version for acceptance.

All generated products are in out/releases/1.0.1 and logs/release-1.0.1, and do not enter Git.

## Build and verify

- Repair the complete build of ontology 79734ff in 100 steps, capture contract 38 PASS, PCM/WASAPI synchronization 16 PASS, jitter and device recovery regression; delivery 23/23, 53.123279 seconds, evidence logs/delivery/c7ecf48ee7ae44a99cc3eb6f971d61fc/result.json. The above is the product code test before the version resource update. This round of testing does not involve false weighing and running the entire set of delivery.
- Run after version update`cmd.exe /c out\gpu-dis-build-all.cmd`: The configuration and version resources are compiled successfully, but the user still runs the current EXE and the link reports LNK1104. User process not stopped; from Ninja `-t commands veyra.exe`Extract the actual link command, only change the output EXE/implib/PDB to out/release-1.0.1-bin, and use the same objects, libraries and new RC resources to complete the link (out/release-1.0.1-link.cmd). FileVersion/ProductVersion are both 1.0.1, EXE SHA256: 073B72E2D6C44045036684B115CEA99F54FCD10F52D4BA4FA79C191C54DA94BE. Currently open desktop processes are not replaced.
- `powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/package-portable.ps1 -Root . -Version 1.0.1 -OutputDirectory out/releases/1.0.1 -BuildDirectory out/release-1.0.1-bin`pass. The identity/permission of the seven enhanced running files remains unchanged, and the community NR still has HashMismatch; the patched avcodec SHA256 is 0710F0D87A7FFCC9F998F1A35D0500345F6C66EB9A5A39C51D60D293142BD84F.
- use`package-remoteplay-source.py --version 1.0.1`and`package-ffmpeg-source.py --version 1.0.1 --prefix C:/veyra-deps/installed/x64-windows --vcpkg C:/veyra-deps/vcpkg --source C:/veyra-deps/ffmpeg-ps5-slices-source`Create corresponding source code. The output paths are all out/releases/1.0.1. FFmpeg uses the actual patched tree; Chiaki fixed versions and patches are retained.
- Verify path, portable manifest full file size and hash, and no extra files before decompressing ZIP; source code scan does not require SDK to run binaries or user media. First extension scan hits six of FFmpeg upstream tests/ref/lavf-fate`.mp4`File, check bytes to confirm they are ~100 bytes of ASCII test hash/size reference text, not video, keep upstream source. The result logs/release-1.0.1/asset-verification.json.
- `powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/acceptance/portable-smoke.ps1 -PackageDirectory out/releases/1.0.1-verify/Veyra-1.0.1-win64-portable -InputFile loop/local/fixed_clips/test_av_1080p.mp4 -OutputDirectory logs/release-1.0.1/portable-smoke`:5/5 PASS, 7.43–7.92 seconds each. The independent directory, simplified PATH, and manifest are still successful after being temporarily disabled; FFmpeg/MSVC/enhancement modules are actually loaded from the package.
- Empty window 0 frames, baseline 326 frames; community SR/NR/FG is 228 processed/205 generated, original SR/NR/FG is 235/211, Video SR/NR/FG is 229/205. Actual NR Create Feature18 result=0x1, handle is not empty, seh=0; VSR op=0 result=0x1 seh=0, 229 NR executions and 225 NVOF executions. Complete results logs/release-1.0.1/portable-smoke/result.json.
- The initial verification script was rejected by the suffix scan because the upstream text reference file was rejected, and then the startup check exited because it was not decompressed; the above passed verification was performed after correcting the check. Failure to regard failure as success.

## assets

| document | Number of bytes | SHA256 |
| --- | ---: | --- |
| Veyra-1.0.1-win64-portable.zip | 303913506 | B86C093D50CA50B4B1CC8D9E845BC1374CB4C199BE09AD5068B3A6D4A7F591B0 |
| Veyra-1.0.1-RemotePlay-source.zip | 143744092 | 0A82E0FAE9299BA2FB1DD0D67284775ADB47D1F2F287B0125C85610CA29C8CFF |
| Veyra-1.0.1-FFmpeg-source.zip | 23253197 | C95CA37A595BF8CD9EA666B21EE33E6F52307D248E91503590D9E2B784D2C933 |

Each ZIP comes with an independent.sha256. There are 99, 17714, and 10451 files in the package respectively (including top-level description/build metadata). Only these six assets are uploaded when publishing, and local audit, logs or expansion directories are not uploaded. Publishing results are appended after completion.

## Publicly publish results

main and tag v1.0.1 have been pushed to Likely7/Veyra-NRVideo; tag points to c0cba4b042ad62cc3331d7136c11a4280f566a5d. use`gh release create v1.0.1 --repo Likely7/Veyra-NRVideo --verify-tag --title "Veyra 1.0.1" --notes-file docs/RELEASE_NOTES_1.0.1.md --draft`Upload the above six assets; GitHub API confirms one by one that the uploaded, size and SHA256 are all consistent with the local one before using`gh release edit v1.0.1 --repo Likely7/Veyra-NRVideo --draft=false --prerelease=false --latest`public.

Released on 2026-09-13T14:53:27Z, Release ID 387931939, public latest interface confirmation v1.0.1, draft=false, prerelease=false, six assets. Address: https://github.com/Likely7/Veyra-NRVideo/releases/tag/v1.0.1. Evidence logs/release-1.0.1/github-draft.json and github-published.json. This paragraph will be supplemented by document submission after release, and the version mark will not be moved; the 1.0.0 assets have not been modified. README local link and Git change file scan passed. There is no SDK or running binary added to the working tree.

## boundary

The responder's entity capture card is not occupied, and acoustic end-to-end delay acceptance is not performed; requesting 10ms does not guarantee that the driver complies or that all devices are resolved. The next step is to test the new version of the feedback, combining inputBlockMs, inputIntervalMs, skewMs and confirmation of each queue. If the small block has taken effect but continues to lag behind, continue to troubleshoot the device PTS/synchronization re-anchoring.
