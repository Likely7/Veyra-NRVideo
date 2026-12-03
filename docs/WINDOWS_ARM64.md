# Building the Windows ARM64 player

The `arm64-release` preset builds the existing Qt Quick player and D3D12 pipeline with MSVC. It targets a native ARM64 process. The RTX Spark N1X implementation uses PCI ID `10DE:2E13` for the extra VFG eligibility check. The backend still matches the CUDA device to the selected D3D12 adapter and checks its compute capability.

## Configure and build

Use an ARM64-targeted Visual Studio 2022 developer shell, Ninja, a recent Windows SDK and DXC. Install the Qt 6.8.3 MSVC ARM64 development package and the matching Qt tools for the build host. The target needs FFmpeg import libraries and headers, libdovi and OpenSSL Crypto for Windows ARM64.

The project's FFmpeg 9.0.2 source archive includes the H.264 slice-limit fix, D3D12 reference-pool fix, asynchronous deinterlacing changes, and the corresponding dav1d and zlib sources. Its SHA-256 is `e5d28cdf201a287964e146cf68a36ce1576ba3fa68bfd506ee633fa00305c268`. [Matching FFmpeg source archive](https://github.com/Likely7/Veyra-NRVideo/releases/download/v2.2.2-sources/FFmpeg-9.0.2-Veyra-patched-source.zip) · [ARM64 FFmpeg build instructions](../scripts/ffmpeg/windows-arm64.md)

The example below expects each environment variable to point to a local SDK or prefix. `QT_HOST_PATH` contains the host tools. `VEYRA_CUDA_DRIVER_INCLUDE_DIR` must contain `cuda.h`. The NGX SDK root includes `include/nvsdk_ngx.h` and `lib/Windows_aarch64/nvsdk_ngx_s.lib`. The optical flow SDK contains `NvOFInterface/nvOpticalFlowCommon.h`. The real enhancement graph on this branch uses both SDKs. [NVIDIA DLSS SDK](https://github.com/NVIDIA/DLSS)

```powershell
cmake --preset arm64-release `
  "-DCMAKE_PREFIX_PATH=$env:QT_ARM64" "-DQT_HOST_PATH=$env:QT_HOST_PATH" `
  "-DVEYRA_FFMPEG_ROOT=$env:FFMPEG_ARM64" "-DVEYRA_LIBDOVI_ROOT=$env:LIBDOVI_ARM64" `
  "-DOPENSSL_ROOT_DIR=$env:OPENSSL_ARM64" "-DVEYRA_DXC_EXECUTABLE=$env:DXC_EXE" `
  "-DVEYRA_NVENC_HEADERS_ROOT=$env:NV_CODEC_HEADERS" `
  "-DVEYRA_DLSS_SDK_ROOT=$env:DLSS_SDK" "-DVEYRA_NVOF_SDK_ROOT=$env:NVOF_SDK" `
  "-DVEYRA_CUDA_DRIVER_INCLUDE_DIR=$env:CUDA_DRIVER_HEADERS" `
  -DVEYRA_ENABLE_NVOF=ON -DVEYRA_ENABLE_DLSS_SR=ON -DVEYRA_ENABLE_DLSS_FG=ON
cmake --build --preset arm64-release --parallel 2 --target veyra_qml_ui veyra_portable_launcher veyra_update_worker
```

Use `nv-codec-headers` tag `n13.0.19.1` for `NV_CODEC_HEADERS`, which must contain `include/ffnvcodec/nvEncodeAPI.h`. In `out/build/arm64-release/compile_commands.json`, check the entry for `VfgBackend.cpp` for `VEYRA_HAVE_CUDA_DRIVER_HEADERS=1`. The CUDA driver comes from the installed NVIDIA driver. DXC runs on the build host. Optional Remote Play, Moonlight, Xbox, DirectML and subtitle components use the project's normal switches and matching ARM64 target dependencies. For libass supplied as a DLL, `VEYRA_LIBASS_SHARED_IMPORT_LIBRARY` selects its MSVC import library. [NVENC headers](https://github.com/FFmpeg/nv-codec-headers/tree/n13.0.19.1)

The camera setup tool is ARM64. The DirectShow filters it installs into Win32 and x64 applications must match those client processes. The default build creates them in separate Visual Studio subprojects. To use filters already built from matching sources, point `VEYRA_VIRTUALCAM_CLIENT_DIR` at a directory containing `veyra-virtualcam32.dll` and `veyra-virtualcam64.dll`.

## NVIDIA runtimes

Place the native Video Effects runtime and its companion libraries under `runtime/experimental/vfg/runtime-arm64/` beside the player's other runtime assets. Preserve the vendor package's dependencies. A known source is NVIDIA's `nvidia_vfx-0.2.0.0-cp311-cp311-win_arm64.whl`, SHA-256 `ce9815f6fa1e8b7d0f59ae9a5aa27ec49be07e3c0fff5189806b767ac479aa67`. An absolute `VEYRA_VFG_RUNTIME` selects an explicit directory. ARM64 preflight checks the machine type of the CUDA runtime, NvCVImage, NGX runtime, Video Effects and VFG DLLs before loading the provider. The experimental RTX 30 compatibility component ships on x64 only. The ARM64 player reports VFG as unavailable when the selected adapter requires that component. [NVIDIA package index](https://pypi.nvidia.com/nvidia-vfx/)

Native NVIDIA neural rendering (NR) is optional. To build it, supply both `-DVEYRA_ENABLE_EXPERIMENTAL_DLSSNR=ON` and `-DVEYRA_ARM64_PUBLIC_NR_INCLUDE=<directory>`. Obtain the NR definitions, including `nvsdk_ngx_defs_dlssnr.h`, under the applicable NVIDIA SDK terms. The general DLSS SDK and the NR-specific header are separate inputs. VFG can be built with experimental NR disabled.

For NR on N1X, place the signed ARM64 `nvngx_dlssnr.dll` in `runtime/experimental/nr-arm64/`. The tested RTX Remix 1.6.1 file has SHA-256 `52e44b61bccf3f3337fe1727a11a3bf3b5784c03971105ae628bfb749c5615f5`. Provide the application's NGX identity using the existing `ngxProjectId` and `engineVersion` fields of `runtime/config/ngx-local.json`. NR can run alongside VFG. A graph that would start a second NGX session on the same D3D12 device is rejected. Vendor binaries, models, headers and project credentials are external inputs. [NVIDIA RTX Remix release](https://github.com/NVIDIAGameWorks/rtx-remix/releases/tag/remix-1.6.1)

## Validation and packaging

The following build targets cover library selection, GPU eligibility, simulated capture formats and NR settings. Use the same target DLLs as the player in the test environment.

```powershell
cmake --build --preset arm64-release --parallel 2 --target veyra_arm64_dll_tests veyra_effect_availability_tests veyra_capture_color_tests veyra_nr_model_settings_tests
ctest --test-dir out/build/arm64-release -R '^windows\.runtime_dll_architectures$' --output-on-failure
& ./out/build/arm64-release/veyra_effect_availability_tests.exe
& ./out/build/arm64-release/veyra_capture_color_tests.exe
& ./out/build/arm64-release/veyra_nr_model_settings_tests.exe (Join-Path $env:TEMP ([guid]::NewGuid().ToString()))
```

For a hardware test, use an isolated copy of the profile. Record CUDA adapter selection, successful VFG initialization, the increase in valid generated frames and the number of generated frames actually presented over the same interval. Check capture format, HDR, HDMI audio and the configured NR pass during that interval.

Portable releases use the usual version directory, launcher, settings and LUT layout. Given an audited ARM64 NVIDIA stage, use `scripts/package-portable-update.py wrap --arch windows-arm64` and `sign --arch windows-arm64` with that stage's ZIP. The publisher uses its own release key. The native updater requests `Veyra-portable-update-arm64-v1.json` and accepts a signed `windows-arm64` payload for the matching `*-win-arm64-portable.zip`. Production of an audited vendor stage and distribution of licensed NVIDIA components remain publisher steps.
