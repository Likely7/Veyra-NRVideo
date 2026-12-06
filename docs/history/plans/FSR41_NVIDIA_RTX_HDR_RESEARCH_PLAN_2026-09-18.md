# FSR 4.1 NVIDIA and RTX HDR access survey

Date: 2026-09-18. Baseline:main `3c994e8`, documentation submission after Veyra 1.4.1 release.

The scope of this round is feasibility research and access solutions, and does not implement functions, modify driver configurations, load new DLLs, build or perform GPU tests. Upstream testing is an upstream report, not Veyra acceptance. Users requested to re-investigate NVIDIA FSR 4.1 this round, and the old observations from 09-16 cannot be used to refuse the investigation.

## in conclusion

| Target | current evidence | suggestion |
| --- | --- | --- |
| FSR 4.1 AI super resolution on NVIDIA | Found the open source research provider of 4.1.1 INT8; limited offline verification and single-machine running feedback, not yet a mature product | The fixed version does isolated verification and is not directly delivered as a formal super resolution option. |
| RTX Video HDR | Local official SDK 1.1.0 has D3D12 TrueHDR API; NVEnc has video processing integration | Prioritize access to shared processing maps, covering files, capture, streaming and video export |
| Game RTX HDR | NVIDIA App/driver post-processing, open source tools can read and write related application configurations; no equivalent public texture processing SDK found | Verified as an external display compatible route, cannot impersonate internal filters or export functions |

## Actual progress on FSR 4.1

AMD FidelityFX SDK 2.3.0 includes FSR Upscaling 4.1.1, which officially adds RX 7000/RDNA3 independent graphics support. This cannot be used to claim official support for NVIDIA. The community cross-vendor path of FSR 4.0.2 cannot be renamed to 4.1.

The one closest to the goal is `int3rrobang/fsr4-int8-reverse-engineering`: 

- fixed commit `88635b94083965a7c3b5f64e099808b8ba2ce576`. 
- Studying FSR INT8 on NVIDIA Turing GTX 1650/TU117 with FFX compatible 4.1.1 provider.
- README reports that 11 reimplemented kernels are consistent byte-for-byte in offline replays of the same input state; Quality/Balanced/Performance has a normal live picture reported by a user.
- The upstream clearly calls the research preview: The entire end-to-end pixel-by-pixel alignment has not been completed, and there is no performance measurement of this real-time feedback. Some of the full GPU tests rely on undisclosed private inputs and cannot be directly reproduced as our proof of passing.
- Provider construction requires the official 4.1.1 DLL: compile 11 re-implemented kernels, extract 16 shader containers and 128 KiB t18 initialization data, and use its own approximate automatic exposure and host implementation. It is not a mature alternative that can be fully constructed by simply taking a copy of the pure source code.
- The latest README has recorded resolution parameterization fixes. The earlier fixed size description cannot be regarded as the latest full capabilities; each input size must still be measured.

License Check: AMD v2.3.0 `docs/license.md` Although it begins with a binary restriction clause, it clearly `Kits/FidelityFX/signedbin/amd_fidelityfx_upscaler_dx12.dll` Include the MIT exception later. It cannot be said that the DLL is prohibited from modification, nor can the exception be extended to all files in the SDK. The research repository retains AMD notifications and requires building products and extracting data to stay local. When accessing, attribution is based on fixed sources one by one. SDKs, models, and generated binaries continue to not enter Veyra source code Git.

Other checks:

- OptiScaler `07d360b89e5a8c7aaaca95eea29c4d555ecbb732`,GPL-3.0. There is FSR4 provider/model selection implementation and 4.1.1 INT8 support judgment, but its compatibility statement cannot be used as proof that NVIDIA 4.1 is mature and available.
- `Rolaand-Jayz/RE-of-FSR-4.1.0-Upscaling`, `b75f3482bfae948e46e0569d0fe0c2b2bc2392b1`. Mainly static reverse engineering and reference reconstruction, the author code is MIT, it cannot be regarded as a verified complete replacement runtime library.
- `Rolaand-Jayz/Temporal-Forge-Player`, `593b23f054abbb52f69c08f7786fce03af5bf26a`, Apache-2.0. 2026-09-15 FSR-centric video research concluded with no repeatable image quality benefits. This is risky evidence for video input semantics and does not prove that FSR is invalid on any video.

Veyra Current `src/gfx/FsrSrBackend.cpp` There is already FFX provider query and dispatch, which is suitable for reuse entry. But the input is estimated optical flow, fixed render depth, zero jitter, not the game engine's true depth, motion, and jitter samples. Panning the sampled video cannot compensate for the real sub-pixel sampling information. Even if the inference is successful, dynamic image quality comparison must be done with existing SR, VSR and normal scaling.

Recommended Seggregation Verification sequence:

1. Fixed official 4.1.1 DLL/SDK and above provider commits, logging hashes, licenses and all changes.
2. Build, create, and persist dispatch in a separate verification process; confirm that you are actually running 4.1.1 ML and not silently falling back to 3.1.
3. Test 720p/1080p/2160p, different aspect ratios, switch sizes, seek/reset, allocation failure and exit, record GPU time consumption, video memory and device removal errors.
4. Do static and dynamic A/B on the same video at the same timestamp, especially observing text, hair, fast movement, occlusion and scene switching. Do not promote "improve image quality" before verification is completed.
5. After this machine passes, RTX 30/40/50 will be accepted separately; all graphics cards cannot be replaced by the upstream feedback of GTX 1650 or the native RTX 50.

## The difference between two types of RTX HDR

RTX Video HDR is a TrueHDR feature that processes video textures directly, retrieving output for player display and encoder export. Game RTX HDR is mainly processed by NVIDIA App/Overlay/driver for the final display screen; public information does not prove that it is exactly the same as the video version, nor does it prove that the image quality of the game version is necessarily better.

Even if the capture card and PS5 stream are from games, they are still video frames after entering Veyra, and Video HDR can be used. Achieving SDR to HDR for these portals does not rely on plugging in the game version first.

### Native foundation for Video HDR

Checked existing `third_party_local/nvidia/RTX_Video_SDK_1.1.0`: 

- `include/nvsdk_ngx_defs_truehdr.h`, `nvsdk_ngx_helpers_truehdr.h` Provides direct NGX D3D12 API; Feature is TrueHDR/Reserved14.
- Query `TrueHDR.Available`, `NeedsUpdatedDriver`, minimum driver version and initialization result, it is assumed that the creation is successful regardless of the graphics card name.
- Supports SDR RGBA8/BGRA8/RGB10 input; output can be RGB10 PQ/BT.2020 or FP16 linear scRGB/BT.709. The linear FP16 of the current graph cannot be fed as SDR input as is.
- Adjustable contrast 0-200, saturation 0-200, mid-grey 10-100, peak brightness 400-2000 nits. Whether the UI needs to be fully open should be determined based on the actual picture and screen capabilities.
- The SDK guide makes it clear that VSR precedes TrueHDR; if you use existing SR/NR, you should also process SDR first and then perform SDR to HDR conversion.

Read-only identity check for existing release DLL:

```text
bin/Windows/x64/rel/nvngx_truehdr.dll
SHA256: 9A80575F247190C05FE80EAC0C4BAA1D0D4D932348F26808310B5EC4BF9EEB4B
Size: 3955752 bytes
Version: 1,1,0,0
Signature: Valid, NVIDIA
```

This only proves the identity of the document, there is no loading or verification function in this round. Page 38 of the SDK Guide states that distribution uses the rel DLL with only the functionality used; sections 1-2 of the local license provide application integration distribution conditions, and section 4.e restrictions make the SDK subject to the open source license. The independent license of the runtime library should be maintained, and the combination with the Veyra GPL source code and corresponding source code obligations should be checked before release. The private SDK cannot be relabeled as GPL/MIT. The current official website has been converted to NVIDIA AI for Media, and the new product terms on the official website cannot be directly applied to the existing 1.1.0 documents.

Mature application reference:`rigaya/NVEnc`,fixed `4cb3101f451e3f932334c994323e743808502995`, associated author code MIT. Already `--vpp-ngx-truehdr`, parameters and PQ/BT.2020 export processing. Its current implementation uses CUDA; referring to API behavior and color conventions, Veyra follows the existing D3D12 backend to avoid increasing frame-by-frame cross-API copying.

### Veyra access location and necessary changes

current `EnhanceGraph` Reject SDR input to declare HDR output directly, and multiple locations will `hdrOutput` It is also used for working diagram judgment. Simply removing the check breaks color interpretation; one must distinguish between source transfer function, workspace, SDR-to-HDR mode, and output encoding.

It is recommended to verify the following processing sequence first:

```text
SDR decoding -> Existing NR/SR/Coloring -> Explicit SDR encoded textures
         -> TrueHDR (once per source frame) -> HDR FG
         -> Subtitles/OSD with controlled white level -> HDR display or P010/HEVC Main10 export
```

The sequence of NR/SR maintains the existing mode rules; optical flow still belongs to the guidance branch. Placing TrueHDR before FG can avoid repeating AI conversion for each generated frame in 6X, but this order and the compatibility of HDR FG must be tested and cannot be replaced by SDR 6X.

- Reuse `VideoSrBackend` The direct NGX life cycle style adds a dedicated TrueHDR backend and accesses the shared EnhanceGraph without duplicating three sets of entries.
- Reuse command slots/queue/fence; do not copy the example's frame-by-frame CPU blocking wait, nor do pixel GPU->CPU readback.
- Native HDR does not go through SDR conversion to HDR; the original SDR of the comparison picture needs to be mapped into the HDR container according to the white level, and PQ or additional AI cannot be applied incorrectly.
- `VideoPresenter` Already have an HDR swap chain,`NvencD3D12Encoder` Already have P010/Main10 basis; complete the color metadata and resource format contract after SDR source is enabled.
- Switches, parameter saving, pause instant refresh, source switching, resize, seek, display/Windows HDR switching and exit all require verification.
- HDR display requires a suitable monitor and Windows HDR; off-screen HDR export should be independently queried for capabilities, and the export cannot be blocked just because of the current monitor SDR.
- AI redistribution of brightness does not restore true highlight detail that has been clipped in SDR footage.

### game board borders

`Orbmu2k/nvidiaProfileInspector`,fixed `2f50c388b3a4d661cade66b32746bec096d1eee1`, MIT, provides application configuration item reference: RTX HDR switch `0x00DD48FB`, Peak/Middle Gray/Contrast/Saturation `0x00DD48FC` to `0x00DD48FF`, driver flags `0x00432F84`. The comment points out that some driver routes do not support the custom brightness/contrast/saturation of the Overlay route, and being able to write the configuration cannot be equated to the effect having taken effect.

First verify whether the Veyra SDR swap chain is actually processed by RTX HDR; if a configuration entry is added in the future, only operate the Veyra application and provide backup and recovery. No driving items are written in this round. This mode only promises verified display effects, and internal screenshots and exports cannot claim to contain driver processing results. Internal Video HDR and external game HDR avoid repeated conversion; the combination with Smooth Motion/internal FG needs to be independently measured.

## Recommended construction sequence and evidence

Prioritize the completion of the minimum available link and HDR export of Video HDR, and then conduct the isolation image quality/performance verification of FSR 4.1.1 NVIDIA provider; the game RTX HDR is used as an external compatibility branch line verification. Parts without a mature implementation are not completed impersonating UI options or provider names.

Subsequent new products will be released together `E:/项目/Veyra/` of `deps`, `worktrees`, `build`, `tests`, `logs` subdirectory. This round of network data is only read into the memory, PDF is only read and extracted, and no external products are created. THIRD_PARTY_NOTICES has not been modified because no source code has been ported yet; per-file attribution will be added when porting occurs.

This round of actual inspection:`git status --short --branch`; `rg`/PowerShell reads existing FSR, NGX, graph, rendering and encoding code;`gh api` and `Invoke-WebRequest` Read fixed commit/release notes;`Get-FileHash`, Authenticode/version reading; using bundled Python `pypdf.PdfReader` Read only Check SDK Guide and License. After the system Python lacks pypdf, the existing bundled runtime is used, and the dependencies are not installed. PDF has object offset warning but required page extracted successfully. Build, Create/Evaluate, GPU performance, and image quality checks are not performed.

## source

- AMD 2.3.0: https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/releases/tag/v2.3.0
- AMD file-by-file licensing: https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/blob/v2.3.0/docs/license.md
- NVIDIA INT8 research: https://github.com/int3rrobang/fsr4-int8-reverse-engineering/tree/88635b94083965a7c3b5f64e099808b8ba2ce576
- OptiScaler compatibility instructions: https://github.com/optiscaler/OptiScaler/wiki/FSR4-Compatibility-List
- Video research conclusion: https://github.com/Rolaand-Jayz/Temporal-Forge-Player/tree/593b23f054abbb52f69c08f7786fce03af5bf26a
- NVIDIA SDK entrance: https://developer.nvidia.com/rtx-video-sdk
- NVIDIA App HDR Instructions: https://www.nvidia.com/en-us/geforce/news/nvidia-app-download-and-features/
- NVEnc: https://github.com/rigaya/NVEnc/tree/4cb3101f451e3f932334c994323e743808502995
- NVIDIA Profile Inspector: https://github.com/Orbmu2k/nvidiaProfileInspector/tree/2f50c388b3a4d661cade66b32746bec096d1eee1
