# 0.0.2 Release execution records

2026-09-11. The user is authorized to publish the current source code, 0.0.2 installation-free package and Chinese and English documentation to `Likely7/Veyra-NRVideo`, and then explicitly required the removal of software runtime verification and allowed replacement of DLLs. The old loop does not participate in this process.

Release completed: source code submission`a69a9df9fb9002fbd462e63c4d3d668828bbfd79`and`v0.0.2`The label has been pushed. GitHub at`2026-09-11T03:22:48Z`Publicly released, not a draft, all four Release assets are uploaded; each remote digest and size match the local one. Link: https://github.com/Likely7/Veyra-NRVideo/releases/tag/v0.0.2. evidence`logs/release-002-github-published.json`. Since then, only the release record has been supplemented, and the EXE/assets or mobile version tags have not been replaced.

## Delivery scope

- Includes capture scheduling, audio recovery, status statistics, XeSS/AMD optical flow, UI and FRUC removal submissions that have not been pushed before, as well as the GPU-ready rendering fix for this real card without FG.
- EXE resource version 0.0.2, new Chinese and English README, usage tutorials, build instructions, component instructions and Release Notes.
- NVIDIA run directory support `runtime/experimental`;XeSS use `runtime_local/intel/experimental`. Cancel the XeSS fixed hash/signature door lock and do not add manifest startup check; NGX diagnostics no longer mark the replacement DLL as the original fixed hash.
- The XeSS restricted load path is added to the EXE directory to find the packaged Microsoft CRT, and absolute paths, exported functions, and initialization result checks are retained.
- Software allows users to replace DLLs; publishers still check for default distribution files. The loading strategy within the NVIDIA NGX/driver is not a verification that Veyra can cancel.
- FFmpeg is changed to parse the shared enhancement library before use, and the missing header file path in the new build directory is fixed; the build script supports independent directories and copies FFmpeg dependencies.
- The package uses an explicit file list, including 6 enhanced runtime DLLs, 5 FFmpeg DLLs, 3 Microsoft CRT DLLs, its own shader, license and instructions. FRUC, AMD NR, deep models are not packaged.

## final assets

| document | Size / SHA256 |
| --- | --- |
| Veyra-0.0.2-win64-portable.zip | 185295449 bytes; D1A6D37D61D1E61F8D700EC534DFA718F1909C6781F1AF47F1CFD4955AE4E2C3 |
| Veyra.exe | A07B73C2CD946AD50FD8516A51DB3B0CD6759945BB85E82D65F0D8CEB18B6170 |
| Veyra-0.0.2-FFmpeg-source.zip | 23248643 bytes; 04842030E474C2F9FBA8326D61DD74427A2F0FFABC3F5D6EFD25C141AFF31F6C |

Native asset catalog `out/releases/0.0.2-final`, each ZIP is attached independently`.sha256`. There are 50 files in the package,`package-audit.json`Outside the ZIP. See the sources, SHA256, versions and valid signatures of the 6 default enhanced DLLs. `RUNTIME_COMPONENTS_0.0.2.md` And the manifest in the package; the manifest does not participate in the rejection judgment when the user runs it.

The FFmpeg data includes the native n9.0.1 patched source code, the vcpkg port/patch that matches the sent SPDX, license, file-by-file hash, and the compilation configuration and LGPL version that directly calls the sent DLL query. There is no use of another clip-tool build cache to impersonate the issued library configuration, which does not come with the NVIDIA SDK.

## Actual verification

All single checks take less than 300 seconds. The complete source code new directory was successfully built; the incremental build after the final CRT loading and correction was successful. Using RTX5070, driver 32.0.16.1656.

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Root . -Preset x64-release -BuildDirectory out/build/release-0.0.2-final
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/package-portable.ps1 -Root . -Version 0.0.2 -BuildDirectory out/build/release-0.0.2-final -OutputDirectory out/releases/0.0.2-final
python scripts/package-ffmpeg-source.py --prefix C:/veyra-deps/installed/x64-windows --vcpkg C:/veyra-deps/vcpkg --source C:/veyra-deps/vcpkg/buildtrees/ffmpeg/src/n9.0.1-1250e74153.clean --output out/releases/0.0.2-final/Veyra-0.0.2-FFmpeg-source.zip
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/acceptance/portable-smoke.ps1 -PackageDirectory "$env:TEMP/Veyra portable 002 final/Veyra-0.0.2-win64-portable" -InputFile loop/local/fixed_clips/test_av_1080p.mp4 -OutputDirectory logs/release-002-portable-verified
python scripts/acceptance/ui-fg-backends.py "$env:TEMP/Veyra portable 002 final/Veyra-0.0.2-win64-portable/Veyra.exe" --portable
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/gates/delivery.ps1 -Root . -BuildDirectory out/build/release-0.0.2-final -PlayerExe "$env:TEMP/Veyra portable 002 final/Veyra-0.0.2-win64-portable/Veyra.exe" -PortablePlayer
```

- CPU contract item 81 passed:`logs/scheduler-repair-20260910/release002-contract.result.json`. 
- In the end, delivery 23 items passed, 42.929 seconds:`logs/delivery/130f307d2be14370876e63b6a9f1c6f9/result.json`. The quality probe uses a new build, and the player/export uses the final EXE unzipped outside the project directory; includes NR/NVOF, native 4K correctness, play/pause/seek, 4K picture saving, H264/HEVC audio track and 24 frames/120fps short export and cancellation checks.
- The portable test cleared the development PATH, started from the temporary directory, and temporarily removed all manifests: empty startup, basic playback, DLSS SR+NR+FG, and Video SR+NR+FG passed. evidence `logs/release-002-portable-verified/result.json`. The two enhanced items record 228/235 source frames and 225/232 generated frames respectively. These accumulated values during the startup process cannot be used to pretend to be steady-state FPS.
- NR Feature18, DLSS SR, DLSSG CreateReturn`0x1`/SEH0; see the corresponding stdout for effective execution and GPU timing. Save the image as 1080p baseline and two 3840x2160 enhanced images. The pixel standard deviation is both greater than 74, and black images have been excluded.
- Finally, the real professional panel operation of XeSS→DLSS→Close is passed, and there is no overlap of controls in the three window sizes; evidence `logs/continuation-repair-20260910/ui-fg-1789096638666386100/result.json`. XeSS Create/Init was successful, but image quality acceptance of all devices was not declared.
- The module path proves that FFmpeg, NR, DLSS SR/FG come from the unzipped directory. The native VSR is implemented by the NGX driver and is not observed in the package.`nvngx_vsr.dll`Enter the module list; its Create is successful and the GPU SR timing is non-zero. It does not claim that the machine actually uses the VSR version in the package, nor does it extract new binaries from the driver.

## Failure and Correction

1. General output directory link failed LNK1104: The user is running an old EXE, keep the process and use the standalone build directory instead.
2. The newly built FFmpeg header file is missing: the CMake dependency parsing order is corrected; the final 174 target build passed. log `release-002-build-isolated.log` / `release-002-build-final.log`. 
3. The first candidate package lacks msvcp140/vcruntime140_1 required by XeSS: complete it and add the EXE directory to the restricted dependency lookup; final build `logs/release-002-build-portable-crt.log`. 
4. When modifying the gate, I mistakenly switched the working directory of the quality probe to bin, causing its relative NGX configuration to not be found: only the portable player changes the working directory and retains the original probe convention. fail `logs/delivery/608b8f70c1b045eabf1ca1605b9b2f85`, subsequent passes do not overwrite the failure log.
5. Portable UI test environment variable capitalization error has been fixed. The first VSR module assertion error requires that the DLL in the package must be mapped; after checking the real NGX Create/GPU execution and system modules, the driver is clearly allowed to implement and the true source is recorded. Failure log `logs/release-002-smoke-final.log`, do not interpret error assertions as VSR function failures.

## Source code and acceptance boundaries

`git rev-list --objects HEAD`No SDK, DLL, EXE, LIB, model or development package found with object size/file name audit. The history has removed synthetic test videos and deep dependency descriptions in JSON only, not the SDK or models. There is no current source tree`third_party_local`/`runtime_local`Binary; new`/runtime/`Ignore items. Only audited source code, scripts and documents are temporarily stored; Release assets do not enter Git or LFS.

No new real card homologous physical delay comparison, device plugging/audio/video acceptance or long-term stress testing has been performed; there is no general guarantee for the compatibility of 8K, all graphics cards/drivers and user-replaceable DLLs. The next product verification is performed by the user for physical card acceptance. The release status is based on GitHub's v0.0.2 tag and Release assets, and the local candidate records of this article will not be used to pretend that the upload is completed.
