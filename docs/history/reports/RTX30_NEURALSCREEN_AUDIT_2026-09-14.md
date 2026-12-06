# RTX 30 / NeuralScreen 1.8.2 access survey

## status and conclusion

User provided `C:/Users/123/Desktop/neuralscreen-v1.8.2-full/`, authorized research. Only files are statically checked and source code is permanently submitted; no user packages, LoadLibrary runtimes, hooks are installed, Veyra DLLs are overwritten, or product code is modified. There is no actual RTX 30 machine Create/Evaluate, output and performance acceptance. Not released this round.

This solution still calls D3D12 NGX Feature 18 and can reuse Veyra's NR graph interface, but "adding options" cannot be equated to completion of support. Requires separate run directory, caller architecture compatibility layer, restorable lifecycle, and cardholder authentication. RTX 20 is not included in the supported range.

## File identity (actual test)

| Field | value |
| --- | --- |
| document | `native/nvngx_dlssnr.dll` |
| size | 165840496 bytes |
| Documentation/Product Version | 310,8,0,0 |
| SHA256 | `DCC0DC2414AEDEC4A8E084647070383BE068554042587180C20C784D4772D36F` |
| Authenticode | `HashMismatch`; Containing NVIDIA certificate information does not mean that the signature is valid |
| Records in the package | Consistent with SHA256 of VERSION.txt |

Unlike Veyra's original E16BCF15... and RTX40/50 Community Edition 984BEE0F..., it may not be silently replaced or packaged as the original whitelisted file. User research on a package does not mean authorizing a new Release. No third-party DLL/SDK/model is copied into the source code.

dumpbin /exports statically confirms that all five entries required by the existing adapter exist:`NVSDK_NGX_D3D12_Init_Ext`, `CreateFeature`, `EvaluateFeature`, `ReleaseFeature`, `Shutdown1`. This only proves that the entrance exists, but does not prove that the parameters, initialization and image output are successful.

## Compatible implementation

The native worker C++ source code is not included in the package; commit from GitHub tagged VERSION.txt `8098ccf261bedc16e4b5fe7887c51a07eb41720e` read only check `native/dlss5-feed-host64.cpp`, no SDK header files or other runtimes are downloaded.

- `SetupArchSpoof` Before loading NR, query/cache the GPU architecture via NVAPI and put the in-process `NvAPI_GPU_GetArchInfo` The entrance is changed to its own processing function.
- The handler function rewrites the schema return value for Turing/Ampere/Ada at cache index 0 to `0x1B0`. pass `NS_ARCH_SPOOF=0` Can be turned off to start the installation; not a runtime recovery interface.
- This compatibility layer only affects the function memory in this process and does not write disk driver files; but it can affect other NVAPI callers in the same process.
- Also included in the package `nvngx.dll_ns-forwarder.dll` Solve the calling module identity; Veyra already has a scoped caller-name shim, and you cannot blindly stack another one or copy its Python/worker playback process.
- Claiming to contain sm_75/86/89/120 kernels from the package manifest and upstream instructions, this round does not independently parse fatbin and cannot be used as proof of hardware operation.

## Implementations that should not be copied

1. **Adapter Selection**: Upstream rewrites by NVAPI index 0, unknown GPU handle also falls back to index 0. It cannot be assumed that the card is the processing card Veyra selected by DXGI; an exact match is required.
2. **Life cycle**: There is no corresponding release function/original entry byte recovery in the fixed source code; the method of releasing address space when a single worker exits is not suitable for switching running versions of Veyra in the same process. Must handle in-flight calls, failed rollbacks, other NR/SR/FG consumer impacts and recovery.
3. **Entry rewriting**: The upstream directly writes a 12-byte jump and ignores the return value for restoring memory protection; it cannot be copied into a long-term resident and repeatedly switchable compatibility layer.
4. **Path**: upstream `LoadLibraryW("nvapi64.dll")` Should not be copied as-is; continue to adhere to Veyra system path/restricted loading rules.
5. **Capability Statistics**: The success of Create cannot indicate the actual work of NR. It must be successful Evaluate, real output changes and effective GPU time. Failure should be rolled back and clearly displayed.

## Documentation contradictions and performance boundaries

The package README/VERSION marks that RTX30/40/50 is available, but RTX20 is not supported; TECHNICAL still says that RTX30 has not been verified, and the source code comments generally cover all generations. No paragraph can be directly regarded as complete acceptance.

Independent users have reported that the RTX3060 Ti works with NeuralScreen v1.3, and the author v1.5.1 records restoration of 30-series compatibility; this is not evidence that Veyra or this download package has been tested on the RTX30. Boost's 45.7→72.6fps comes from the author's reduced network resolution test with the RTX5070 Ti and cannot be used as a 3060/3070 performance promise. There is no RTX30 native 1080p/4K pure NR timetable available.

## If subsequent authorization is implemented

Create a rollback branch first; retain the original version and the existing community version, and add an independent "RTX30 Compatible·Experimental" candidate and running directory. First verify the machine's Feature18 ABI/color/failure fallback (passing on this machine does not count as passing RTX30), and then determine the scope of support based on card user testing.

The compatibility layer needs to be encapsulated at the boundary of the NR adapter, accurately identify the GPU, be shut down, recoverable, not modify the original DLL, and not pretend to be a system/driver upgrade. The default running version will not be changed, and the old card DLSS FG will not be unlocked at the same time; the hardware capabilities of NR and FG will be judged separately. Parameters/presets/exports are shared with existing EnhanceGraph, and it is prohibited to create new player loops.

The LICENSE included in the research gave MIT to the original program; NVIDIA DLL is expressly not covered by this license. If original code is reused, the author's copyright and MIT text shall be retained and the fixed source shall be recorded. The release identity and scope of the new run file are recorded separately.

## Evidence and review methods

- PowerShell `Get-FileHash -Algorithm SHA256`, `Get-AuthenticodeSignature`, `Get-Item ... VersionInfo`. 
- VS 2022 MSVC 14.44.35207 `dumpbin.exe /exports`, read-only static analysis.
- GitHub API fixed ref reads source files; does not execute third-party build or install scripts.
- This article and work record `git diff --check`; Not built, not running NVIDIA/RTX30 Create/Evaluate.

Source: [Fixed Source](https://github.com/perseval-BLR/DLSS5-NeuralScreen/blob/8098ccf261bedc16e4b5fe7887c51a07eb41720e/native/dlss5-feed-host64.cpp),[1.5.1 compatible fix](https://github.com/perseval-BLR/DLSS5-NeuralScreen/releases/tag/v1.5.1), [3060Ti Feedback](https://github.com/perseval-BLR/DLSS5-NeuralScreen/issues/5). 
