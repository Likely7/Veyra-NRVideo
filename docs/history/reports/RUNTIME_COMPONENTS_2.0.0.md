# Veyra 2.0.0 Beta Runtime Components

The running components of this version have changed as follows, and the rest follow the identity of 1.4.4. File-by-file source, hash, version, size and signature status are recorded in
`package-manifest.json`,as well as `runtime/experimental`, `runtime_local/intel/experimental`, 
`runtime_local/amd/fidelityfx` down `release-runtime-manifest.json`. 

## Change 1: The frame generation runtime library is upgraded to official 310.9.1

| document | identity |
| --- | --- |
| `runtime/experimental/nvngx_dlssg.dll` | Official NVIDIA DLSS SDK **310.9.1** ・ 7,460,976 bytes ・ 310.9.1.0 ・ Authenticode **Valid / NVIDIA** ・ SHA256 `FF6E90EB78B827927DFF5B4ECC6B1C870C2E9BCA29ED9F48C7D348CC9E170B82` |

- super resolution `nvngx_dlss.dll` **No change**, still official 310.7 (`BE6E434A…B6EE6E`). 
- The provider of 310.9.1 is patched in **process memory** by Veyra itself before NGX is initialized (40/30 system frame generation is unlocked).
  Disk files are not modified or re-signed, and are rolled back byte by byte when released.

## Change 2: Added frame generation optimization kernel (29 runtime files)

`runtime/experimental/dlssg-kernels/` Next 29 `.ptx`: 27 DL1/DL2 network cores and 2 graphics cores.

- Source: SilyNoMeta/DLSSG-Transfusion read-only extraction from the release package (release `v1.4.5.3-rtx20-30-40`, 
  SHA256 `3C0621BE577E56D03945ACCA48C2DFC5935A8A5759C432044E4E561B16DBBAD8`). 
- Each file is listed in the manifest by name, size, SHA-256, signature status `NotSigned`. 
- **Neither author granted permission for this batch of kernels. ** The upstream only releases it in the form of compiled products, and clearly states that it has no authorization.
  User 2026-09-30 decided to distribute with the package after being informed of the risks. See details `THIRD_PARTY_NOTICES.md`. 
- Veyra itself does FNV-1a fingerprint and shape verification before loading; if the provider fingerprint does not match, this batch of cores will not be used at all.
  Deleting this directory only turns off optimization and does not affect playback.

## Change 3: The default location of NR is changed to community Lecram 310.8.3

`runtime/experimental/nvngx_dlssnr.dll`:310.8.3.0・165,840,496 bytes・HashMismatch (NVIDIA certificate, content modified)・
SHA256 `F95FEB54137EA11979F9B4EC4F00AFD84B5C98A5624D3388FBF6A87714A39FCC`. Source RankFTW/rhi-repo
`dlssnr-310.8.Lecram`. RTX 5070 same-frame NR output is byte-for-byte identical to NVIDIA 310.8.0.0.

## Change 4: RTX 20–50 compatible location using community SF-v2 310.8.2

`runtime/experimental/nr-ampere/nvngx_dlssnr.dll`: Version string 310.8.SF.0 (number 310.8.2.0)・165,830,144 bytes・
NotSigned ・ SHA256 `6EB209E764F39872625DEBD6ABAF45E2BB6322F6F270F781F70C059AE30B3927`. Source RankFTW/rhi-repo
`dlssnr-310.8.SF-v2`. NeuralScreen version 1.8.2 (DCC0DC24) which replaces 1.4.4 and the old version 40 (984BEE0F).`nr-ampere` is the historical path name. The new QML list/node provides two choices of Lecram / SF-v2, with full NR chain synchronization; the newly installed 20/30/40 default SF-v2, 50 default Lecram, manual selection and old configuration migration are retained. 20/30/40 The real card has not been verified.

## rollback file

`runtime/experimental/fallback-dlssg-310.7/nvngx_dlssg.dll`: The official 310.7 frame generation runtime library used by 1.4.4
 (`135EAF0733C1E37381A8C28ABCF7A862404A54132B81787C04E35D09EFC5E36F`, Valid). will not be loaded automatically,
Only 30/40 series testers can manually change it back.

## The remaining components (inherited from 1.4.4)

Old RTX40/50 NR version `984BEE0F…F81014` Does not enter the new candidate or 2.x packaging list; the original beta/1.4.4/download original remains as a historical fallback. The content of the original beta is not updated with this document.
RTX Video HDR reserved NVIDIA RTX Video SDK 1.1.0 TrueHDR, SHA256
`9A80575F247190C05FE80EAC0C4BAA1D0D4D932348F26808310B5EC4BF9EEB4B`. 
license in `licenses/` Down. patched FFmpeg and dav1d are unchanged;`licenses/FFMPEG-VEYRA-BUILD.json`
Document binary sources. Publisher identity auditing does not restrict users from replacing the runtime themselves.
