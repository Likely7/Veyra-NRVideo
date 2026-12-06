# 30 series (RTX 30) frame generation decision (D workflow, 2026-09-16)

> 2026-09-16 Review update: User reviewed `sdli1995/dlssg_for_sm86` The license shows that re-verification is required.
> Verification results (`git ls-files` + Actual measurement of the warehouse directory, not the GitHub sidebar): This warehouse** does not have any `.c/.cpp/.h`
> There is no source code file and no LICENSE file**;`README` Readme GPLv3, GitHub inferred the GPL-3.0 tag from this,
> But the warehouse itself only has 18 DLLs (`version.dll`, `dxgi.dll` etc.) + ini + documentation. it's masquerading as
> Agent loader for system DLL**: Export table only `GetFileVersionInfoW` A type of forwarding function plus one
> `DlssgProxy_Name` Flag to redirect DLSSG calls to FSR3 frame generation at runtime. Without source code, there is no transportable object.
> Distributing binaries with a package is equivalent to distributing third-party DLLs with unlicensed text - neither of which is true.

## in conclusion

**Not ported `sdli1995/dlssg_for_sm86`, nor does it distribute its DLL with the package. ** The reason is not "can't do it", but two hard constraints:

1. The repository **has no source code and no LICENSE file** (the README reads GPLv3 but does not come with the license text).
   The original words of the project rules for unlicensed materials are "no copying of code"; binaries are also not considered transportable objects.
2. Its form is **replacement proxy**, and its essence is to convert DLSSG calls into FSR3 frame generation. That is: the capabilities it provides
   We already have a cleaner equivalent ourselves - see below.

## dashdogy/RTX40MFG-Unlock’s 30-series experimental path (2026-09-16 evaluation)

dashdogy v1.3.3 source code contains 30 series experimental backend (`ampere_backend.cpp`, `ampere_gpu.cpp`, 
`ampere_cuda_program.cpp`, `ampere_native_cache.cpp` et al., MIT). but `BUILD.md` Clearly state:
It requires a separately prepared "validated SM86 kernel cache" (`native-cache/`, `native-cache-3109/`, 
`all-provider-layouts/` Three sets of fatbin cache + manifest), and the original words are marked *"Kernel caches are
separately prepared build inputs and are not included in this source tree. A source checkout
alone cannot reproduce the DLL without them."* README also notes that 30 series support *"very early and
experimental"*, may not work at all. These kernel caches are binary blobs of build input and are not in the open source code.
We neither forged nor solicited undisclosed material from third parties - so **hold on hold**: Series 30 does not accept the native DLSS MFG path.

The clearest license among similar products is `Nukem9/dlssg-to-fsr3`(GPL-3.0). If we want to do an "agent-style" solution in the future,
It should be used as an upstream (GPL-3.0 compatible with Veyra) instead of using the sourceless sm86 package.

## 2026-09-16 Secondary evaluation: sm_86 instruction set feasibility test (not dependent on 30 series hardware)

After the user asked about the 30 series, we did an experiment and concluded first: **The obstacle to running DLSS-G on the 30 series is not the hardware capability, but the supplier.
No targets have been released for sm_86**. Evidence (reproducible, script `scripts/diagnostics/sm86-ptx-feasibility.py`): 

1. Structural Facts: Audit Edition `nvngx_dlssg.dll` 310.7 contains 69 fatbins; sm_89 PTX 69
   (Total 1,250,185 bytes unzipped) + 31 sm_120 PTX + 31 sm_89 cubin.
   **sm_86 Target: 0** (neither PTX nor cubin).
2. Compatibility experiment: put all 69 sm_89 PTX `.target sm_89` rewritten as `.target sm_86`, 
   Handed over to NVIDIA driver JIT one by one (native RTX 5070 / driver 32.0.16.1656, JIT is forcing sm_86
   Compiled with feature set): **69/69 passed, 0 failed**. This indicates that this batch of kernels does not use any Ada proprietary
   instructions (such as FP8 translation), the instruction set level is fully supported by sm_86.
3. Dashdogy’s Series 30 Project Teardown: His `ampere_backend`(MIT, all source code is open to the public) That’s it
   "Self-produced SM86 program + replace the provider's kernel loading in the process". his `BUILD.md` inside
   What is not released is the compiled and verified SM86 kernel data (native-cache/*.fatbin + manifest);
   and `ampere_native_cache` It supports ePtx mode (PTX direct load) - this experiment proves that we can produce it ourselves
   For this batch of data, there is no need to request his undisclosed materials.
4. Boundary (must be truthful): JIT pass only proves the legality of the instruction set, ** does not prove the numerical behavior on sm_86 hardware,
   Performance and stability**; that requires a 30 series real machine. dashdogy marked the path himself "very early and
   experimental. It may not work in some games or configurations". 

### Three paths of 30 series (for decision-making)

| route | content | state |
| --- | --- | --- |
| A Native DLSS-G | Reimplemented on 310.7 by dashdogy ampere mechanism `AmpereMfgUnlock`(69 fatbin → sm_86 rebuild, 200 pointer slots + 44 lea + 2 gate release, CUDA pre-verification, full rollback) | **2026-09-16 Realized after user authorization** (`4154733`/`3dd5add`), the native mechanism has been verified; **to be verified on the 30 series actual machine** (`veyra.exe --fg-multiplier 6 --smoke-seconds 15 <video>`) |
| B FSR frame generation | Veyra comes with AMD FidelityFX frame generation (E workflow, implemented). AMD official FSR3 FG supports RTX 30 series and above | Reserved as an option; pending verification on the 30 series actual machine |
| C agency | `Nukem9/dlssg-to-fsr3`(GPL-3.0) Proxy | Not recommended: it replaces disk DLL semantics, conflicting with the "in-process modification" route |

Note: dashdogy’s three gate patterns (metadata / create-validation / sl-availability) target 310.9
Fixture, 0 matches on 310.7, so the gate uses the same model of the 40 series to compare the two architectures (0x1b0→0x170). If the 30 series is a real machine
It is found that the provider still has additional rejection points unique to 310.7, which will be iteratively located using real machine logs as evidence.

## Current 2X path for Series 30 users

Veyra has implemented AMD FSR frame generation (E workflow, native RTX 5070 measured 2X available):
It is a vendor-agnostic FidelityFX effect on D3D12, **not dependent on Blackwell**, so 30 series users
Simply select "AMD FSR Frame Generation · 2X" in the software to obtain frame generation. No NVIDIA DLL agent is required.
There is no need to bypass signatures either.

Evidence (native):`docs/FSR_FRAMEGEN_INTEGRATION_2026-09-16.md` (1080p 226/222, 4K 559/555, 
The average absolute difference of the same frame comparison is 0.31/255, and the generated frame is indeed located at the midpoint of time).

## Not verified / pending

- **FSR frame generation not verified on real RTX 30** (native only 5070). The provider enumerates and runs normally on 5070,
  But "30 series can also run" is currently **inference**, not evidence; it must be run on a 3060/3070
  `veyra.exe --fg-fsr --smoke-seconds 10 <video>` Only then can it be declared to the outside world.
- If the 30 series actual machine finds that the FSR FG is unavailable, re-evaluate the `Nukem9/dlssg-to-fsr3`(GPL-3.0) Provide agency solutions for upstream;
  That requires an additional release scope license (which will replace the `nvngx_dlssg.dll` semantics,
  Different from Veyra's current "no disk modification in process" route).
- RTX 20 series (SM75) is not included in this scope.
