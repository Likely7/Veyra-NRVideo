# Unified VFG (DirectML + HLSL performance optimized version · high/medium dual gear) integration and acceptance records

Updated: 2026-12-03 · Branches:`antigravity/2.2.4-mega-integration-20261203`(First phase submission `08e8d8e4`, the second stage is submitted with the same branch; not merged `main`, not pushed) · High-end algorithm upstream reference: [Likely7/NV-VFG-Turbo](https://github.com/Likely7/NV-VFG-Turbo)

---

## 1. Unified architecture and vendor gate control (upgraded on 2026-12-03)

After the user’s clear decision, the `2.2.4` to separate the original `NVIDIA VFG` and `AMD VFG` **Combined into a single `VFG` frame generation option**(`FrameGenerationBackend::Vfg = 4` / `"vfg"`, retaining support for older versions `FrameGenerationBackend::AmdVfg = 8` / `"amdvfg"` Default compatible with read-only migration of sessions) and added ** in VFG options`Performance optimized version` (`vfgPerfOptimized`)** switch:

- **NVIDIA RTX 30 / 40 / 50 (`VendorId == 0x10DE`)**: 
  - `Performance optimized version` **Enabled by default**, users can turn it off at any time and instantly switch back to the original native CUDA `VfgBackend`(Retains full 6 levels of low/medium/high/mixed with automatic adjustment).
  - turn on `Performance optimized version` Time: **High-end (`quality == 2`, `FGXEMA32`)** and **mid-range (`quality == 1`, `FGX_Medium`)** are all executed by the DirectML + HLSL feature cache engine (pure D3D12, no CUDA interop overhead, 3X+ backbone multiplexing cache speed-up, zero binary rewriting supports optical flow resolution adjustment; native CUDA 700 memory failure will not be triggered when running DirectML mid-range on RTX 40 Ada); low-end (`0`) and mixed files (`3/4/5`) to continue routing to vanilla CUDA `VfgBackend`. 
  - If the machine lacks the DirectML/ORT runtime library or fails to initialize, NVIDIA will automatically and smoothly fall back to the original CUDA `VfgBackend`. 
- **AMD DX12 graphics card (`VendorId == 0x1002`)**: 
  - Use uniformly `VFG` option, the interface is no longer displayed separately `AMD VFG`. 
  - `Performance optimized version` The switch is **locked on and cannot be closed**; supports **high-end (`2` · 540p~384p)** and **Mid-range (`1` · 540p~1080p)**, low-end and mixed-end are explicitly disabled in the selector and hard intercepted at the engine level; calling native CUDA on AMD is strictly prohibited `VfgBackend`. 
- **Intel and other non-supported graphics cards (`VendorId == 0x8086` wait)**:
  - `HardwareEffect::Vfg`, graph description, export strategy, and backend initialization all remain hard-rejected.
- **Zero binary modification principle (strictly adhere to)**:
  - `nvVFXVideoFrameGeneration.dll` only through `CreateFileMappingW(PAGE_READONLY)` Read-only mapping reads the original FP16 weight table and loads `FGX_Medium` weight block (`[0x04A608..0x94BAD8]`, `9,442,512 B`) via Windows `BCrypt` Check SHA-256(`96f5a40d70ab9fdaadca4511e1d8707f0ae3fcdb0066f7585797f8355c908b57`); modification of proprietary DLLs on disk or in memory is strictly prohibited.

---

## 2. Implementation of dual-speed engine technology

### 2.1 High-end (`FGXEMA32`, `quality == 2`)
- **Read-only weight map**:`src/pipeline/VfgEma32OnnxBuilder.cpp` Build 9-segment pure FP16 DirectML backbone + 2-segment optical flow head in memory (`flow_b0` / `flow_b1`), no Python/Protobuf external dependencies, zero disk writes.
- **5 DXCs `cs_6_0` Shader**:`VfgAmdPreprocess.dxil`, `VfgAmdWindowCrossAttn.dxil`(Tile-7 Flash-LDS 7×7 cross-attention, eliminating 49×49 attention matrix memory and low CU core display TDR),`VfgAmdFlowMidWarp.dxil`, `VfgAmdFinalMerge.dxil`, `VfgAmdShotChange.dxil`. 
- **Native optical flow short side adjustment**:`540p / 480p / 448p / 416p / 384p`(No binary memory patch required).

### 2.2 mid-range (`FGX_Medium`, `quality == 1`)
- **Static disassembly restoration**: complete verification `nvVFXVideoFrameGeneration.dll` Inside `FGX_Medium` All **138 FP16 tensors** and **23 CUDA kernel functions** (`model_medium_downscale_kernel`, `RMSNorm` `eps = 2^-13 / C`, 4-layer non-overlapping 8×8 window offset self-attention + 2×2 PixelShuffle,`stage1` 23→12 channels,`model_medium_depth_to_space2`, `stage2` 39→12 channels,`model_medium_warp_coarse_kernel`). 
- **Core architecture advantages (97.38% time step independent backbone cache + Flash-LDS fusion accurate SASS operator)**:
  - `src/pipeline/VfgMediumOnnxBuilder.cpp` Building **17 segments of pure FP16 DirectML + HLSL hybrid backbone** (`medSegSess[0..16]`), each pair of original frames is only executed once, and all intermediate subframes from 3X to 8X directly multiplex the backbone features resident in the video memory (`attn1_ps` / `attn2_ps`). 
  - **5 mid-range exclusive DXCs `cs_6_0` Shader**:
    - `VfgAmdMedPreprocess.dxil`: Single dispatch utilizes 1.5 KiB `groupshared` Generate simultaneously `img_1x`, `img_2x`, `img_4x` Three level pyramid.
    - `VfgAmdMedWindowAttn.dxil`: Flash-LDS 8×8 shift window self-attention (`[numthreads(64,1,1)]`, 16 KiB `groupshared`, `Load4/Store4` 128-bit vectorization), single-shot on-chip fusion zero-fill shift read,`Q@K^T + prescale RPB`, NVIDIA original **4 instructions FP16 displacement `fast_exp` Softmax** (no row maximum subtraction, zero 64×64 video memory disk),`Attn@V` with reverse writeback.
    - `VfgAmdMedExactGelu.dxil`: In situ `Load4/Store4` Vectorized implementation of NVIDIA original **Exact Piecewise Polynomial GELU** (`z = clamp(h, -2, 2)`, `h·(0.5 + z·(0.412109375 - 0.0810546875·|z|))`), eliminating 56 unfused ONNX memory reads and writes.
    - `VfgAmdMedMidWarp.dxil`(2×2 supersampling warp + 2×2 mean pooling) and `VfgAmdMedFinalWarp.dxil`(Vectorized even/odd FP16 bilinear sampling + 4-way Softmax fusion), connected to a lightweight time-step decoding head `medS1Session`(23→12ch @ 1/4) vs. `medS2Session` (39→12ch @ 1/2). 
  - Completely eliminates standard MHA/FastGelu drop to `27.25 dB` The problem of ghosting makes the real GTA 6 1440p footage reach **`53.89–53.99 dB`** Pixel-level restoration, while the speed greatly exceeds the pure ONNX version and surpasses the original CUDA at 3X/4X and 720p/864p.
- **Native optical flow short side adjustment**: Supported `540p / 720p / 864p / 1080p` (`align4` stream size,`align16` padding size), available with RTX 30 / 40 / 50 and AMD graphics cards.

### 2.3 Engine contract and driver compatibility
- Be there the whole time `EnhanceGraph` Same D3D12 direct command queue running: normal frame path **zero CPU fence wait, zero pixel readback, zero per-frame descriptor override**, with GPU upload deduplication for 2X fixed time steps.
- Supports **2X~8X** magnification, **8-bit SDR (`R8G8B8A8_UNORM`)** and **10-bit HDR10 (`R10G10B10A2_UNORM`)**, built-in GPU cut detection, compatible with edge repair, anti-flicker, HUD lock/protection and video export.
- **AMD driver DRED circumvention** (`src/gfx/D3D12DeviceContext.cpp`): AMD (`0x1002`) reserve `AutoBreadcrumbs=ON`, only close `PageFault` to avoid `amdxc64.dll` Stack overflow when editing graphics in DirectML (`0xC00000FD`); NVIDIA (`0x10DE`) and Intel (`0x8086`) leaving intact DRED unchanged.

---

## 3. Running components and search paths

The source code repository and Git history do not contain any proprietary DLL or model weights. When running, search in sequence according to the restricted absolute path (load first `DirectML.dll` reload `onnxruntime.dll`, to avoid mistying `System32` Old version):

1. **`DirectML.dll` and `onnxruntime.dll`** (DirectML 1.15.4+ / ONNX Runtime DirectML 1.24.4+): 
   - `VEYRA_AMD_VFG_RUNTIME`(absolute path only)
   - `<application root>/runtime/vfg-dml/`, `<application root>/runtime/amd-vfg/`
   - `<userdata>/components/amd-vfg/`
   - Automatically reuse RIFE downloaded `dml-1.15.4/`, `ort-1.24.4/` and `runtime/rife/`
2. **`nvVFXVideoFrameGeneration.dll`**(Original read-only weight source):
   - `VEYRA_AMD_VFG_RUNTIME`, `<application root>/runtime/vfg-dml/`, `<application root>/runtime/amd-vfg/`, `VfgBackend::runtimeDirectory()` (`runtime/vfg/`, `runtime/nvidia-vfg/`)
3. **10 precompiled DXIL compute shaders** (`shaders/VfgAmd*.dxil`): 
   - High-end 5:`Preprocess`, `WindowCrossAttn`, `FlowMidWarp`, `FinalMerge`, `ShotChange`
   - Mid-range 5:`MedPreprocess`, `MedWindowAttn`, `MedExactGelu`, `MedMidWarp`, `MedFinalWarp`

---

## 4. Actual machine verification records and benchmarking data (2026-12-03)

Test platform: **NVIDIA GeForce RTX 5070 (`0x10DE`,drive `32.0.16.2101`) + AMD Radeon(TM) Graphics 2-CU RDNA2 core display (`0x1002`,drive `32.0.21042.62`)**;Build directory `build/antigravity-capture-audio-wasapi-20261202` (MSVC 14.44 + Ninja + Qt 6.8.3 + DXC, `VEYRA_HAS_VFG_AMD_DML=1`). 

### 4.1 RTX 5070 real game image quality benchmark (GTA 6 1440p real machine material, 5 vs. 10 frames 3X zero compression pixel-by-pixel comparison)

| Gear level and optical flow resolution | Comparison object | Average PSNR | Minimum PSNR | Average pixel difference MAD | Error ≤ 1/255 | Error ≤ 3/255 | P99 error |
|---|---|---:|---:|---:|---:|---:|---:|
| **High-end 540p** (`FGXEMA32`) | Performance optimized version vs original CUDA | **46.12 dB** | 43.92 dB | `0.413 / 255` | 92.05% | **97.61%** | `7` |
| **Mid-range 540p** (Flash-LDS accurate) | Performance optimized version vs original CUDA | **53.89 dB** | 52.86 dB | **`0.174 / 255`** | **97.68%** | **99.72%** | **`2`** |
| **Mid-range 720p** (Flash-LDS accurate) | Performance optimized version vs original CUDA | **53.99 dB** | 53.00 dB | **`0.171 / 255`** | **97.84%** | **99.76%** | **`2`** |
| Reference: Original high-end 540p vs Original mid-range 540p | The differences between the two models themselves | 26.94 dB | 24.54 dB | `5.100 / 255` | 41.79% | 62.39% | `70` |

### 4.2 RTX 5070 `FGX_Medium` Flash-LDS accurate version time-consuming benchmark (10 warm-ups + 15 timings, DirectML+HLSL vs original CUDA)

| Scene (input @ optical flow short side) | magnification | Pure ONNX accurate version before optimization | **Flash-LDS fusion accurate version** | Original CUDA | **Fusion version time consumption ratio** | Stripe Pressure Measurement PSNR (SDR / HDR10) | Cutting error |
|---|---:|---:|---:|---:|---:|---:|---:|
| 1080p @ 540p | 2X | `6.32–6.49 ms` | **`4.03–4.32 ms`** | `3.56–3.77 ms` | `1.13–1.15×` | `71.35 / 74.66 dB` | `0.000` |
| 1080p @ 540p | **3X** | `7.70–8.02 ms` | **`5.66–5.85 ms`** | `7.26–7.48 ms` | **`0.78×`(22% faster)** | `70.85 / 73.75 dB` | `0.000` |
| 1080p @ 540p | **4X** | `9.18–9.38 ms` | **`6.93–7.19 ms`** | `11.10–11.43 ms` | **`0.61–0.65×`(35–39% faster)** | `71.35 / 74.66 dB` | `0.000` |
| 4K @ 540p | 2X | `7.25–7.27 ms` | **`5.29–5.33 ms`** | `4.48–4.63 ms` | `1.15–1.18×` | `70.94 / 75.13 dB` | `0.000` |
| 4K @ 540p | **3X** | `9.69–9.75 ms` | **`7.32–7.53 ms`** | `9.23–9.26 ms` | **`0.79–0.82×`(18–21% faster)** | `70.68 / 75.25 dB` | `0.000` |
| 4K @ 540p | **4X** | `10.02–12.30 ms` | **`9.70–9.74 ms`** | `10.73–14.07 ms` | **`0.69–0.90×`(10–31% faster)** | `70.94 / 75.13 dB` | `0.000` |
| 1080p @ 720p | **3X** | `12.18–12.85 ms` | **`6.87–8.91 ms`** | `10.18–11.06 ms` | **`0.62–0.88×`(12–38% faster)** | `72.05 / 74.91 dB` | `0.000` |
| 4K @ 720p | **3X** | `14.38–15.07 ms` | **`10.70–10.74 ms`** | `9.58–12.32 ms` | `0.87–1.12×` | `71.87 / 75.84 dB` | `0.000` |
| 4K @ 864p | **3X** | `18.84–20.24 ms` | **`13.94–14.30 ms`** | `15.73–16.12 ms` | **`0.89×`(11% faster)** | `72.29 / 75.04 dB` | `0.000` |

> High-end in the same period (`FGXEMA32`, 540p 3X) RTX 5070 actual measurement: 1080p `20.1–20.8 ms` vs CUDA `37.6–38.8 ms`(**45–48% faster**), 4K `19.3–21.8 ms` vs CUDA `41.5–42.9 ms`(**48–54% faster**), synthetic PSNR `77.9–81.8 dB`. AMD 2-CU core display mid-range Flash-LDS fusion version 1080p@540p 3X The entire set takes as much time as the pure ONNX version `701–710 ms` reduced to **`480.3–480.6 ms`**(**32% faster**; higher quality than same resolution `3020–3352 ms` **About 6.5 times lighter**).

### 4.3 Automated regression and reality `veyra_qml_ui.exe` Dual-SIM end-to-end acceptance

1. **Unit Tests, Contracts and 10 Vocabulary (all 0 failed)**:
   - `veyra_effect_availability_tests`:110/110 passed
   - `veyra_vfg_settings_tests`:706/706 passed
   - `veyra_effect_chain_tests`: All passed (including AMD retaining high/medium dual gears, intercepting low/mixed gears, and NVIDIA switch routing)
   - `veyra_ui_i18n_tests`:10 words 0 failed;`scripts/i18n/extract.py --check`: `entries=4738`, 10 missing translations 0, placeholder problem 0
   - `veyra_qml_rife_availability_tests`:11/11 Passed
   - `veyra_qml_quick_tests`: All passed (`EXIT=0`)
2. **Real dual-card GPU integration test (D3D12 Debug Layer turned on, 0 errors)**:
   - `veyra_vfg_gpu_tests`(RTX 5070 native CUDA Low/Medium/High/Hybrid 2X–8X SDR+HDR10): Passed (`EXIT=0`)
   - `veyra_vfg_amd_dml_tests`(RTX 5070 + AMD core graphics dual card, high-end 720p@480p and mid-range Flash-LDS fusion accurate version 1080p@540p 3X SDR+HDR10): All passed (`107/107`, `EXIT=0`, the whole set of AMD core mid-range graphics takes a long time `480.3–480.6 ms`, 32% faster than the pure ONNX precision version, about 6.5 times lighter than the high-end version of the same size, the center of mass increases monotonically,`cutMAD=0.000`)
3. **reality `veyra_qml_ui.exe` Dual-SIM end-to-end verification (34/34 passed, 0 `[ERROR]`)**: 
   - **RTX 5070 (passed 17/17)**: Unified `"vfg"` none `"amdvfg"`,default `Performance optimized version=on` → High-end 3X walk `FGXEMA32` DirectML+HLSL → Mid-range 3X 720p Go `FGX_Medium` DirectML+HLSL → Close `Performance optimized version` Easily return to the original CUDA mid-range → Then enable eager reversion to the DirectML+HLSL mid-range, with 0 errors throughout.
   - **AMD Radeon graphics (passed on 17/17)**: Unified `"vfg"`, `Performance optimized version` Lock on and refuse to turn off, image quality list enable "High" and "Medium" at the same time and disable low/mixed settings, refuse to set low range → high range 2X 384p runthrough → eager mid range 2X 540p runthrough, 0 errors all the way.

### 4.4 Unexplored boundaries and honest explanations
- The AMD side of this machine is a 2-CU RDNA2 core display. **The 1080p/4K high/mid-range real-time frame rate and long-distance running have not been measured on AMD RX 7000 / RX 9000 independent graphics**.
- Native NVIDIA is RTX 5070 (Blackwell), **DirectML mid-range path to bypass CUDA 700 glitch lock has not been tested on real RTX 40 (Ada) graphics card** (only checking code logic and unit tests).
- It has not been tested on real physical capture card input, Intel Arc/core graphics real machines or the complete distribution and packaging process; the warehouse and distribution package do not carry proprietary DLLs.
