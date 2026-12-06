# AMD RX 9000 NR access record (2026-10-03)

## Sources and Resources

Standalone runtime comes from [lmxxf official repository](https://github.com/lmxxf/dlss5-on-amd-9070xt-porting), 
fixed `78f548749e74824327b8458c57be31a1df78376a`. Source code MIT; Weight does not thereby obtain the MIT license.
Copy only the public C ABI header and MIT source to Git. The standalone DLL uses the original codec/HIP of the commit
Implement compilation; MSVC adaptation is only for NOMINMAX, noinline annotations and user32 links, see
`scripts/amd-nr/build-lmxxf-runtime.py` and `third_party/lmxxf/VEYRA_ORIGIN.md`. 

User provided `C:/Users/123/Downloads/Magpie-DLSS5-AMD-0.39.zip`, 340434944 bytes, 
SHA256 `9ea84c665d270cd45e24184729b8272c152485df462a1528539ed778d41849f5`. 
740 file entries, 739 files with in-package SHA256 records all matched.
Among them, there are 186 model weights (122 f16 + 64 f32), and the index mapping is 2 i32.
62 HIP cores (31 each for gfx1200 and gfx1201). Magpie.exe and dxgi.dll in the package are not loaded
or dlss5-amd.addon64; does not modify the NVIDIA/AMD driver or runtime library on disk.

Original decompression:`E:/项目/Veyra/deps/magpie-amd-039-20261003`; 
Host resources:`E:/项目/Veyra/deps/veyra-amd-nr-039-20261003`; 
Standalone DLL:`E:/项目/Veyra/build/lmxxf-runtime-20261003/LmxxfNrRuntime.dll`. 
Package audit:`E:/项目/Veyra/logs/field-upgrade-20261003/amd-039-archive.json`. 
File-by-file auditing of host resources at runtime `amd-nr-local-manifest.json`. 

## Shared image access and compatibility

- NR runtime ID 4 is lmxxf; the old NVIDIA 0/2/3 numbers remain unchanged.
- AMD cards default to lmxxf NR, AMD Optical Flow, and existing FSR SR; effects are still off by default.
  Saved NVIDIA optical flow selections resolve to AMD optical flow in AMD graphs, without accessing the NVOF.
- per share `NrInstance` Have an independent runtime context; input is the same size and stable
  linearRGBA16F. The runtime is responsible for encode/network/decode, and Veyra then executes shared residuals,
  Protect, anti-flicker and export without duplicating the player or rewriting the network.
- absolute path `runtime/amd-nr/LmxxfNrRuntime.dll`, assets are at the same level `assets`; 
  LoadLibraryExW restricts DLL directory/System32 searches. Table size for C ABI 1
  144/136, FrameInfo 104/80 are negotiable; missing function tables, creation/preparation/execution failures are recorded.
- producer recording/submission → HIP enqueue of the same direct queue → consumer recording/submission
  → Retire. Retire is executed after the output reader is submitted, and the output cannot be released or reused in advance.
  When the graph exits, it first empties the queue, releases the runtime, and then releases the borrowed input and queue.
- host does not add frame-by-frame CPU fence waits. Upstream initial preparation, resource replacement and teardown can wait;
  The actual HIP timing/time consumption has not been measured locally, and the identity-copy test cannot be regarded as HIP performance.
- Environment `DLSS5_CODEC_SRGB=1` Reject (Veyra is linear input); ResetHistory at runtime
  There is currently no network history reset implementation, so there is `DLSS5_VIT_ADAPTIVE!=0` environment when rejected.
  Do not secretly change the global environment. By default, there is no network cross-frame multiplexing, and Veyra's own history is reset normally.
- The upstream 0.40 runtime explicitly supports the old kernel directory. If the optional kernel is missing, the optimization is turned off; it is adopted locally.
  Kernel selection and skip/style configuration for user 0.39, FAST_NUMERIC=0. codec shaders use
  Same fixed commit as C++, HIP/weights as is, generating relative paths HIP/SHA256SUMS.

## known functional boundaries

Public ABI accepts height ≤1080, total pixels ≤1920×1080, width ≤2560 (can accommodate some ultra-wide).
AMD NR's UI only provides 480/720/900/1080 internal files; lists and nodes share the editor.
The preview can be downsampled back to the target output size. The current image/video export is processed according to the product's native NR contract.
Over budget explicitly rejected; **No native 1440p/4K AMD NR export**. Don’t change it to invisible downsampling to pretend to be native.
HDR input is also explicitly rejected to avoid treating unvalidated codec results as HDR enhancements.
tone/structure/skin/autoMask/uiCorrection are not supported by this C ABI, AMD UI hides these
NVIDIA-specific controls; model strength via transfer_strength, style using runtime configuration.

## Native evidence and reproduction

1. `build-lmxxf-runtime.py --source E:/项目/Veyra/deps/lmxxf-nr-20261003 --build E:/项目/Veyra/build/lmxxf-runtime-20261003 --tmp E:/项目/Veyra/tmp/field-upgrade-20261003 --log E:/项目/Veyra/logs/field-upgrade-20261003/lmxxf-recipe.log`: MSVC compiled successfully.
2. `prepare-local-runtime.py --package E:/项目/Veyra/deps/magpie-amd-039-20261003 --source E:/项目/Veyra/deps/lmxxf-nr-20261003 --dll E:/项目/Veyra/build/lmxxf-runtime-20261003/LmxxfNrRuntime.dll --out E:/项目/Veyra/deps/veyra-amd-nr-039-20261003`: 739 hashes, 62 modules, API/capabilities/module layout of real DLL passed. There is no execution network.
3. `veyra_lmxxf_nr_tests`: 62 checks, 0 failures; standalone identity GPU-copy
   Provider verifies new/old ABI, same queue calling sequence, retire after reader, 12-frame allocator
   Reuse, missing library/bad function table/error environment/failed enqueue rejection. This test DLL is not a candidate.
4. True NR+SR 4K NVENC export for RTX 5070 passes, NVIDIA route remains available.

This machine does not have RX 9000, and System32 does not have amdhip64_7.dll. No proof of AMD's true reasoning, color,
image quality, performance, multi-instance memory, long-term stability or RX9060 passes. Next step is to activate the card by pressing 720/900/1080,
Source switching/seek/pause recovery/resize, multi-layer NR, and FSR SR/FG combination are verified separately; initialization log,
True output and no device removal must be obtained at the same time. Currently, there is local experimental access with complete assets.
