# 1.0.0 Release construction records

The user authorized the integration branch, changed the transparent logo, and released the official application 1.0.0 on 2026-09-13, and then requested to add professional top screenshots. Completed together. The seven approved enhanced DLLs and Release-only rules are used; no NVIDIA files are added, and SDK/runtime components/profiles are not added to Git.

## branch reconciliation

- start `2c45419`, workspace is clean, tag `checkpoint/pre-release-1.0.0-2026-09-13`. 
- `codex/release-p1-repair` of `3ae4d5c` Already the current ancestor, including the user in another round `out/release-p1-20260913` The corresponding three P1 fixes are not missing.
- The rest of the PS5/audio/hardware decoding/sampling/performance panel branches are already within the ancestor chain, no need to repeat the cherry-pick.
- `nrvideo/main` The two new README image updates have been merged and retained.
- `codex/github-source-archive` It belongs to the history of the old warehouse and is not a new fix. The old code will not be re-integrated.
- release branch `codex/release-1.0.0`. Source code target repository `Likely7/Veyra-NRVideo`. 

## This modification

Transparent PNG original saved as `assets/veyra-logo.png`. Generate 16/20/24/32/40/48/64/128/256 multi-size ICO, transparent and proportional edges, without redrawing. CMake/RC version is 1.0.0.

The top screenshot reuses the existing EngineController::saveFrame and the final videoFrame read, with a single user-triggered GPU readback; no regular frame-by-frame readback is added. Save the latest processed complete real frames, excluding desktop/UI, original image comparison and window scaling and cropping, and does not claim to accurately intercept the interpolated frames being scanned. PNG automatic writing system Pictures/Veyra Screenshots, unique file name, existing will not be overwritten. The native HDR path explicitly rejects screenshots; SDR and HDR mapping to SDR can be saved. Large images are saved with full resolution enhancement results.

The Chinese and English versions of README, update instructions, running component table and corresponding source code scripts have been updated to this version. The original experimental boundaries and two export restrictions (not retaining inline subtitles, avoiding concurrent identical goals) are still retained, and "official 1.0.0" is not written to mean that all scenes are flawless.

## Verification and Assets

Build directory `out/remoteplay/product-repair`,log `out/release-1.0.0-*.log`, `logs/release-1.0.0/`. Maximum 300 seconds per test. Final verification, package identity, source code scanning and release results are appended upon completion.


## final local evidence

- All targets were rebuilt successfully:`cmd /c out/gpu-dis-build-all.cmd`,log `out/release-1.0.0-final-build2.log`. EXE FileVersion/ProductVersion=1.0.0; SHA256 `95CE6F6236DC3A9CF90E68330A1FC999580BC3F66D4658EA6A96D6066EFF9159`. 
- Top screenshot processor test:`veyra.exe <test_av_1080p.mp4> --nr --video-sr 1 --fg --realtime --smoke-screenshot --smoke-save <processed-screenshot.png> --smoke-seconds 7`, exit=0, PNG 3840×2160, image decoding is not empty, NR=261, generation=221, failed=false; clear log `toolbar handler saved processed PNG`,evidence `logs/release-1.0.0/screenshot-run.log`. Test pictures are all locally synthesized materials and will not be published.
- Read actual PE's GROUP_ICON/ICON resources: 9 sizes complete, 256 icons alpha 0..255, evidence `icon-verification.json`. Instead of just checking the ICO on disk.
- `scripts/gates/delivery.ps1 -Root . -BuildDirectory out/remoteplay/product-repair` 23/23 PASS, 44.737 seconds;`logs/delivery/92e09ba3556148a9b9275d2ba1ef1bfe/result.json`. Includes actual NVIDIA Create/Evaluate, render, export and image/seek. The new version of screenshots does not add regular frame-by-frame readback.
- `scripts/package-portable.ps1 -Root . -Version 1.0.0 -OutputDirectory out/releases/1.0.0-final -BuildDirectory out/remoteplay/product-repair` pass. After the first candidate, complete the English README/BUILD version and statistical description. If the first candidate is not covered, retype it in the final directory.
- Finally the ZIP is extracted to `out/releases/1.0.0-verify`; `scripts/acceptance/portable-smoke.ps1` Use cleaned PATH, temporarily disable publisher manifest, 5/5 PASS. The module comes from the decompression directory and has no development environment runtime dependencies; the original/community NR path is correct and the generated frame is non-zero.`logs/release-1.0.0/portable-smoke/result.json`. 
- The file-by-file SHA256 in the package is consistent with the manifest, the GPU DIS subdirectory shader is complete with Apache/BSD notices, and the FFmpeg local-build record exists; the source ZIP has no DLL/LIB/EXE/OBJ/PDB/model. evidence `asset-verification.json`. 
- Seven documents: identity, signature, source and license `RUNTIME_COMPONENTS_1.0.0.md` and `package-audit.json` Check; Community NR holds HashMismatch, other six files Valid. No SDK, new runtime, credentials or personal configuration entered into this source/user package.

Final assets:

| document | SHA256 |
| --- | --- |
| Veyra-1.0.0-win64-portable.zip (303913391 bytes) | EAAE5B13252EDE1F59DC41E3773C6DAFC960918EFDA914F160D1F3B03A34DBC5 |
| Veyra-1.0.0-RemotePlay-source.zip | 05D06DBF3DD51F794C7E542554F1B73B8C1F25E22856B792AC6B57E628481A8A |
| Veyra-1.0.0-FFmpeg-source.zip | 4A164BB72AC6A70ED70C77571CC7F08B637580F7CFAD4DDF2FC16B06B2B15BA1 |

Source script `package-remoteplay-source.py --version 1.0.0` and `package-ffmpeg-source.py --version 1.0.0 --source C:/veyra-deps/ffmpeg-ps5-slices-source` Successful; the latter verifies the actual patched header, DLL, patch identity, and LGPL configuration. Do not use stock source to pretend to be the source code corresponding to the repair version. The 6 uploaded assets are the ZIP above with their respective.sha256.

The real PS5 new version long-term/Bluetooth/Multi-GPU/HDR screen acceptance has not been performed; it has not been claimed that the new version is free of all bugs. Release Notes have been written to export two known P2 functional boundaries. The official application version does not change the properties of each experimental component. There is no independent Reviewer, only code self-inspection and actual automatic inspection.

## 2026-09-13 1.0.0 public release completed

The source code integration submission 2939cd4046e24f2b2fc987322f0196e7cc5acd2a has been fast-forwarded to main, and git push nrvideo main v1.0.0 was successful. The v1.0.0 annotation tag fixes this commit; this section is a post-release documentation record and does not move tags or replace verified binaries.

GitHub Release https://github.com/Likely7/Veyra-NRVideo/releases/tag/v1.0.0 was made public on 2026-09-13 06:38:08 UTC. gh release edit v1.0.0 --repo Likely7/Veyra-NRVideo --draft=false --prerelease=false --latest is successful; then read releases/latest and confirm tag=v1.0.0, draft=false, prerelease=false. All six assets were uploaded, and the item-by-item server digest and size are consistent with the local SHA256 and length, including three ZIPs and three verification files. Verification logs logs/release-1.0.0/github-assets-verified.json (local only). Source code v0.0.5..v1.0.0 New/modified files were scanned and no DLL/LIB/EXE/ZIP/model was found; the workspace was clean before release. The current release and corresponding source code package have been completed. The boundaries of the real PS5 long-term and other untested hardware are still as above, and are not presumed to be passed based on the release status.
