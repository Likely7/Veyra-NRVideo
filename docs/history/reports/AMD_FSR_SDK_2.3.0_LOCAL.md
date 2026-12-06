# AMD FSR SDK 2.3.0 local implementation record (2026-09-16)

This round is the first step in the "AMD frame generation (AMD FSR Frame Generation)" and "FSR super resolution" workflow: download the official SDK 2.3.0 to the local machine and register the identity. **The code has not yet been accessed and has not been released. **

## 1. Source and identity

| item | value |
| --- | --- |
| source | https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK |
| tag/submit | `v2.3.0` / `60f4ea81909200d8542eca14dccb2628b763a9a3` (2026-06-24, "AMD FSR SDK 2.3.0") |
| local path | `third_party_local/amd/FidelityFX-SDK-2.3.0`(In gitignore, do not enter source code Git) |
| volume | 845 files / ~239.2 MB (including Samples, Tools and signed pre-compiled DLL) |
| license | MIT style (`Kits/FidelityFX/docs/license.md`;The same license text is embedded in the header file, Copyright (C) 2026 AMD) |

### Signed precompiled DLL provided with the SDK (`Kits/FidelityFX/signedbin/`)

| document | Version | size | SHA-256 |
| --- | --- | --- | --- |
| `amd_fidelityfx_framegeneration_dx12.dll` | **4.0.1.2740** | 38.2 MB | `02297BEEDD285E822D3A64F314CF00FAF378DCEC0EDC47FF0C4DD71B3A8C2F18` |
| `amd_fidelityfx_upscaler_dx12.dll` | **4.1.1.2740** | 27.4 MB | `D0DCCCC74A43C44BA435B7A369B456E0970D8A4464E4BD683119B374F2C9FB46` |
| `amd_fidelityfx_loader_dx12.dll` | 2.3.0.2740 | About 10 KB | `E2D85AA05A9BD9ED8B38935FDF5199372CCA6F74C12015143BB6F945EE1608AA` |
| `amd_fidelityfx_loader_dx12.lib` | 2.3.0 | Import library | `01D76FF0AE9DB6DBB335A765991CC14CDA207D2597803D9DF983DC14AB504902` |
| `amd_fidelityfx_denoiser_dx12.dll` | 1.2.0.2740 | 13.1 MB | `48F1E5888BA6A0A3D59A98B9751E37C392B0F7B8C223D0082D5C1F40642879D3` |
| `amd_fidelityfx_radiancecache_dx12.dll` | 0.9.0.2740 | 0.8 MB | `256DB18D924C8CD38923D04E3ECD210695D3F0F796B240EAB9663AD4D54E31A0` |

Note: 4.0.x is the **ML version of frame generation**, and 4.1.x is the **ML version of super resolution**, consistent with the user's requirement of "use the new version when there is a new version"; the non-ML frame generation of 3.1.x is still retained in the local SDK 1.1.4 (`ffx_frameinterpolation`) as a fallback.

## 2. Access form (for next step of construction)

- SDK 2.x is split into an independent DLL and exposed through **provider API**; the frame generates the entry header file:
  - `Kits/FidelityFX/framegeneration/fsr3/include/ffx_provider_fsr3framegeneration.h`
  - `Kits/FidelityFX/framegeneration/fsr3/include/ffx_provider_fsr3framegenerationswapchain.h`
  - `Kits/FidelityFX/framegeneration/fsr3/dx12/FrameInterpolationSwapchainDX12.h`(including UiComposition / DebugPacing variants)
- super resolution entry:`Kits/FidelityFX/upscaler/...`(FSR Upscaling 4.1) with SDK 1.1.4 `ffx_fsr2.h` / `ffx_fsr3upscaler.h`(FSR 2/3.1, cross-vendor available).
- Relationship with the existing connection methods of this project: Current `third_party_local/amd/FidelityFX-SDK/sdk`(1.1.4) is accessed through **compiled static library** (`ffx_opticalflow_x64.lib` + `ffx_backend_dx12_x64.lib`,See `CMakeLists.txt` Starting at line 576,`cmake/VeyraGpuDis.cmake`). 2.3.0 requires the same "Build SDK first, then link provider and backend libraries" steps, and load the above signed DLL at runtime.

## 3. To-dos and boundaries

### 3.0 Local probe actual measurement (2026-09-16,`tools/fsr_probe`)

New diagnostic tools `tools/fsr_probe`(CMake target `veyra_fsr_probe`): Load the above signed loader DLL, enumerate provider versions, and try to create a proxy swap chain for FX frame generation with a real D3D12 device + hidden window. **On this machine NVIDIA RTX 5070 (vendor 0x10DE)** Actual measurement:

```text
The loader is loaded successfully and the FSR API entry is parsed successfully.
framegen-swapchain-forhwnd versionsQuery=OK count=1 -> 3.1.7
framegen            versionsQuery=OK count=1 -> 3.1.6
(Query version variant with real device, also only returns 3.1.7 / 3.1.6)
CreateContext(framegen swapchain for hwnd) result=OK context=non-null swapchain=non-null
DestroyContext result=OK
```

Conclusion (consistent with planned binning and with native evidence for the first time):

1. **FSR frame generation 3.1.x can be initialized on NVIDIA**: 3.1.7 swapchain provider on RTX 5070 `CreateContext` Successfully returns the proxy swap chain. → This is the feasibility proof of "N card fallback to 3.1.x", which can be directly used as the backend.
2. **4.0.1 (ML) is not enumerated by provider on this machine** (the same desc type and real device only return 3.1.x). Consistent with "4.x Support List for AMD"; whether 4.0.x is available needs to be retested on AMD cards and cannot be inferred from NVIDIA results.
3. **The provider of the loader found the directory where the dependent DLL is located**: Only by switching the working directory to `signedbin` Provider will be enumerated only when `LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR` Loading loader is not enough. During formal integration, the AMD DLL directory must be explicitly added to the loading search path (`AddDllDirectory`/`SetDllDirectory` or equivalent means), otherwise there will be `NO_PROVIDER` / `ERROR_UNKNOWN_DESCTYPE`. 

1. **Conclusion of build path investigation**: There is no CMakeLists in the root directory of SDK 2.3.0, and the official building method is **One Visual Studio solution for each effect** (`Samples/FidelityFX_<effect>/dx12/FidelityFX_<effect>_2022.sln`), relies on vcpkg and the Cauldron framework - this is a set of heavyweight sample builds that are not suitable for moving directly into Veyra. **However, the signed precompiled DLL has been provided with the SDK** (see §1 table), and the probe has proven that it can be used without compiling the SDK and directly calling the loader DLL** (3.1.7 frame generation has been successfully created on the local machine). The next step is to plug this path into the player.
2. **Capability query first**: First check whether FSR Frame Generation / Upscaling 4.x is available on the real graphics card (AMD's support list is divided by GPU/driver; it is likely to be unavailable on NVIDIA), and based on this, determine the interface classification: AMD cards are open to 4.1/4.0.x, and N cards are only open to FSR 2 / 3.1.
3. **Release Scope**: Put `amd_fidelityfx_*_dx12.dll` Putting it into Release is a scope change and requires separate authorization from the user, and `release-runtime-manifest.json` and `THIRD_PARTY_NOTICES.md` Register item by item (name, version, size, SHA-256, source, license).
4. **No binary changes**: All AMD DLLs are used as-is, without patches or re-signing.
