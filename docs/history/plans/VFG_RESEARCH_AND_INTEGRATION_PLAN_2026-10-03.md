# VFG Research and Access Plan (2026-10-03)

## Conclusion and scope of this cycle

NVIDIA Video Frame Generation (VFG) does provide public documentation, MIT samples, and downloadable official runtime packages. Veyra access is technically feasible, and it is worth prioritizing the 2X / 4X independent frame generation backend; the native RTX 5070 has successfully run SDK 1.3.0, generated intermediate frames and bypassed short testing by cutting the lens. Currently, only research, independent calls and construction plans have been completed. VFG has not been added to the player. The following table cannot be regarded as complete Veyra performance or real video image quality acceptance.

Source code baseline `a93af429930fd83563e0e4f1ae4e3c6a24623b25`, research branch `codex/vfg-research-20261003`. Created before product source code modification `checkpoint/pre-vfg-research-20261003` and `E:/项目/Veyra/archives/vfg-research-20261003/source-before-vfg.bundle`, verify passes (71,358,976 bytes, SHA256 C5C5A64A401A3BC880B4715285313FF4327CD9A736BCB6ABFD31675A340AAFE2). The independent SDK probe was executed before this source code archive, and the product was not modified during this period; this plan is the basis for subsequent implementation. The original five repair branches are still a93af42, and main, desktop old directory and delivered candidates have not been changed.

## Official openness and hardware

- [Official Feature Documentation (Fixed SDK 1.3.0)](https://docs.nvidia.com/maxine/vfx/1.3.0/Filters/VideoFrameGeneration.html): Two frames of the same size are input, and an intermediate frame is returned each time; the magnification API is 2–8 and can also be specified. `(0,1)` Any time position in, providing Low / Medium / High. The output buffer will be overwritten by the next call and needs to be consumed or copied in time.
- [Official AI for Media Page](https://developer.nvidia.com/topics/ai/generative-ai/ai-for-media): 2X/4X are marked for production use, 6X/8X are marked for experimental/evaluation. [R22 Announcement](https://forums.developer.nvidia.com/t/ai-for-media-r22-rel/382943)Description 6X or above early experience. The public package natively accepts short calls of 6X and 8X and does not upgrade them to product acceptance accordingly.
- VFG for Windows x64 officially supports Ada/Blackwell, that is, RTX 40/50 series; RTX 20/30, AMD/Intel are not officially within the scope of this function. The SDK overall supports more graphics cards, and the overall support table cannot replace VFG's special table.
- [Windows SDK Prerequisites](https://docs.nvidia.com/maxine/vfx/1.3.0/WindowsVFXSDK/GetStartedonWindows.html): The SDK universal x64 driver baseline is 570.65, and specific functions still need to be actually initialized. Native RTX 5070/616.56 was actually created, loaded, and executed successfully; user 616.92 did not test directly.
- [NGC VFG](https://catalog.ngc.nvidia.com/orgs/nvidia/maxine/collections/nvvfxvideoframegeneration/-), [Core](https://catalog.ngc.nvidia.com/orgs/nvidia/maxine/resources/vfx_sdk_core/-)A download entrance is provided. Core native header files and installation tools require NGC access permissions. Requests to the anonymous version of the correct API returned 401; originally the old URL 404 was just the wrong path.
- [NVIDIA Python package 0.2.0.0](https://pypi.org/project/nvidia-vfx/0.2.0.0/)Released on 2026-09-30, internal SDK 1.3.0.0; official `https://pypi.nvidia.com/nvidia-vfx/` Windows wheel can be obtained anonymously and has been tested. There is no need to ask the user for an NGC API key for this independent call.

## Fixed origin and identity

Official samples [NVIDIA-Maxine/VFX-SDK-Samples](https://github.com/NVIDIA-Maxine/VFX-SDK-Samples), commit `52011f89c1741d06b40ea312af1f20be8be9ec62`(2026-09-30, v1.3.0.1). The original MIT text, VFG README, CMake and calling examples are saved in `E:/项目/Veyra/deps/vfg-samples-20261003`; They show the API configuration and do not use the sample's OpenCV CPU round-trip path for normal playback.

official package `nvidia_vfx-0.2.0.0-cp311-cp311-win_amd64.whl`, 435,809,365 bytes, SHA256 `5aaf6a42bc6b6dbbf52fcb714194c994a6893cbbf7ada38bc2165a1f83e4a6fc`, consistent with the NVIDIA index. download `E:/项目/Veyra/downloads/vfg-research-20261003`;Unzip `E:/项目/Veyra/deps/vfg-python-20261003`, 35 files, 562,709,656 bytes, does not overwrite the old 0.1.0.1 / 1.2.0 audit directory.

Key files are Authenticode Valid/NVIDIA:

| document | size | SHA256 |
|---|---:|---|
| NVVideoEffects.dll (1.3.0.0) | 104560 | C6B042FC57BDB6BEA88C9C52CB951582377D3F1643ACF52A52D197195A1EA8F4 |
| NVCVImage.dll | 2694256 | 689A64586C804468127647B7ED24ACC36A9A9780502FFE95AD11AA4FE3286A39 |
| nvVFXVideoFrameGeneration.dll | 207321712 | 270CF4FFF9329908F9770D306CB51B910EE04323AF5520CD02A98A2E22ABA795 |
| cudart64_12.dll | 584304 | 663B5FE65AA6C654B8B085A879F49DEB19F2CB033B8F2FF8DFFD06CDEFE0D1DB |

The sample MIT, the NVIDIA software license of the runtime library, and the NVIDIA Open Model License of the model are recorded separately. The NGC annotation for commercial/non-commercial use; downloadability and local development does not directly prove the redistribution conditions of each package. The official package needs to check the relationship between the actual component license and the source code license. Do not put the runtime/model in the source code Git, do not mix these new files into the original whitelist, and do not upload them without authorization. The license included with this wheel is still the version actually provided; the web page update terms and the development usage restrictions of the Developer Program need to be verified when choosing a public distribution channel.

## Short test results of this machine

probe `E:/项目/Veyra/tests/vfg-research-20261003/{first-probe,benchmark,benchmark-varying}.py`,log `E:/项目/Veyra/logs/vfg-research-20261003`;TEMP/TMP and CUDA/CuPy cache are all in the E disk task tmp. The single probe timeout is 120/240/180 seconds respectively, and actually ends normally.

- first-probe: 1280×720 Medium / 2X produces real output with limited values; manual shot_change outputs the current frame with a maximum error of 0.001961, within the RGB8 quantization range. Loading ~143ms, first frame ~7.70ms, first time/warmup cost separate from steady state.
- benchmark: 720p / 1080p / 4K Medium, 1080p Low / High, 1080p RGB10A2 each 2X / 4X, all 12 groups returned normally. 10-bit only certifies packed input calls and does not make claims about PQ/HLG/scRGB color or HDR image quality.
- benchmark-varying: 3 sets of pre-allocated moving tile frame pairs are rotated, 12 frame pairs per gear after warm-up; statistics of the entire set of time taken by the CPU to be submitted to CUDA deviceSynchronize, including Python package conversion/submission, not bare neural network GPU time. 4X is the total of three frames generated, not the time of a single frame.

| model | 2X the median of the entire group | 4X the median of the entire group |
|---|---:|---:|
| 1080p Medium | 2.89ms | 8.46ms |
| 4K Medium | 3.88ms | 11.97ms |
| 1080p High | 14.59ms | 44.05ms |

The initial fixed frame pair of 1080p Low is 0.73 / 2.18ms, and the RGB10A2 Medium is 2.69 / 8.20ms; these two items are not rotated for retesting. First time JSON `allocatedCudaBytes` The field is actually `memGetInfo` free/total, cannot be used as a process to allocate video memory; the rotation report is changed to the accurate name `cudaFreeAndTotalBytes`. 

The three outputs of 4X are SHA256 different, the red block centroid advances from 714.65→722.00→729.81 with t=0.25/0.5/0.75; the explicit t=0.4 output is fine, and the 6X/8X public API accepts short calls. No real movie AB, same-material comparison with DLSS/XeSS/FSR, Veyra NR+SR overlay, D3D12/CUDA interop, rendering cadence or screen/operation latency acceptance. The highest-grade 1080p/4X single stage is about 44ms, which exceeds the 33.3ms source frame budget of 30fps and cannot be fully turned on by default.

## Access method

1. **Independent backend, shared graph. ** Added C++ VfgBackend, only loads the corresponding library from the absolute path on the supported NVIDIA adapter, using the native NvVFX / NvCVImage API. First, verify the order of CreateEffect, SetCudaStream, SetU32(InputWidth/Height/Mode), SetImage(previous/current/output), Load, FrameMultiplier/FrameIndex, and Run of the MIT sample, and do not add Python/CuPy as a product dependency. Missing library, different CUDA adapter LUID, explicit failure on initialization failure and leaving the selected backend operational.
2. **GPU interop. ** The existing NVOF is the D3D12 native path and cannot be regarded as an existing CUDA bridge. Using [CUDA External Resource Interop](https://docs.nvidia.com/cuda/cuda-programming-guide/04-special-topics/graphics-interop.html)Share D3D12 buffer/fence, use GPU copy to map the output texture to the linear CUDA buffer of NvCVImage; producer signal→CUDA wait→Run/copy each result→CUDA signal→D3D12 queue wait, register when the resource is created and empty when it is destroyed, no frame-by-frame CPU fence waiting, no normal playback pixel readback.
3. **Frame timing and resources. ** Placed after all existing enhancements and before subtitles/OSD, keep a set of A/B source PTS with FrameBatch/FrameLease, existing bounded pools and consumer fences. Each generated frame is marked with time and current epoch/revision according to A+(B-A)×t, and the multiplexed output buffer is consumed/copied first and then the next frame is called. VFG infers motion from two frames without requiring external depth, game motion vectors, or forced NVOF; NR/SR retains its original implementation if optical flow is still required.
4. **Color and reset. ** The input supports RGBA/BGRA u8 or RGB10A2, and the size/encoding family of the three images of the same frame are consistent. With the existing final encoding boundaries in the figure, linear FP16 cannot be directly disguised as u8 / PQ, nor can 10-bit be equated to HDR proven. seek, breakpoint, dropped frames, source switching, resize, pause and resume, device-lost clear A/B and lease, and manually switch shots with ShotChange to only cover the corresponding frame pair to avoid continued residue.
5. **Setup and Export. ** Add stable backend ID to VFG, the original 0..3 will not be rearranged; save Low/Medium/High and 2X/4X, list/node/session/preset/export task snapshot from the same source. The VFG shares the current last frame generation node with other FGs. The export uses the returned generated texture and the original NVENC D3D12 path, without relying on screen recording or falling into the CPU raw pipe; review the replacement branch of the old crossVendorFrameGeneration to avoid the new VFG being mistakenly replaced by DLSS. The current capacity of FrameBatch is 6, and the first phase 2X/4X can be reused; 8X requires separately expanding the pool, lease, rate verification and testing, and cannot just add menu items.

## Implement slicing and acceptance

- **P0 Completed:** Official source/API/hardware/license survey, fixed package and sample identity, independent GPU generation, stall budget short test; product integration has not been implemented yet.
- **P1:** Native C++ SDK header file/dependency fixation and GPU bridge; first do the transmission identity and independent VFG output, verify the same LUID, asynchronous cross-queue fence, alpha/line spacing/format, close/error/resize, and cannot use a fake backend when the actual inference passes.
- **P2:** Shared graph and list/node UI, 2X/4X, default Medium, parameter saving and hot switching. Preserve media time from multiple sources; NR/SR supports existing links, and the existing preview scheduling policy is adopted for output overload.
- **P3:** Video export access and real file verification (source frame/generated frame/hold count, PTS/audio, 24/30/60fps, 1080p/4K, HDR specialization, cancel/restore); export quantity shall not be used as generation quality.
- **P4:** Compare DLSS/XeSS/FSR with the same material, quick pan, occlusion, thin lines, embedded subtitles/HUD, camera cut and real capture/host input, low/medium/high separate testing; the default recommendation will be determined after passing the real machine cadence, continuous playback, video memory and operation delay. 6X/8X and any target frame rate conversion is verified separately.

The VFG has to wait for the next frame B to arrive. The source interval at 30fps is 33.3ms and at 60fps it is 16.7ms; this is the premise of two-frame interpolation, not a native screen delay measurement, nor can it be assumed that it has one more source frame than the existing A/B frame generation. Files are pre-readable, real-time capture/streaming must measure full latency. Based on the current evidence, it is recommended to enter P1/P2 and retain the supported backend; the final image quality and performance benefits will be determined by actual measurements of the same material.
