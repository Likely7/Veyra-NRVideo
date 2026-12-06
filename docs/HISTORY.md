# Historical technical records

> from `CUSTOM_LEDGER.md` Remove. In reverse date order (newest on top); at the end are older structures numbered by subject from earlier periods.


> **Document Map** (My own 3 technical documents, the author’s original 600+ copies are in `docs/` not moving)
>
> | document | Positioning in one sentence | when to watch |
> |---|---|---|
> | **docs/DOLBY_VISION.md** | Dolby Vision P5/P7/L1 Technical File | Change Dolby Vision related code |
> | **docs/BILIBILI_MODULE_HISTORY.md** | Bilibili module development history + unresolved issues | When there is a problem with the Bilibili function |
> | **docs/HISTORY.md** | Technical troubleshooting chain for 13 topics | Encountered specific technical obstacles (AMD optical flow, capture card...)|
>
> Work notes (build/deployment/rollback, what you have done) are not in this repository.


## 📌 Must read before reading: All the paths in this article are historical records

** Appears in the text `<old project directory>\...`, `build-nv`, `deps\...` The path is the real record of that time,
Leave it as is. ** That directory was deleted on **2026-10-25** and is now all moved to `<project directory>\`: 

| Old path in the text | Current location |
|---|---|
| `<old project directory>\Veyra-NRVideo` | `<project directory>\src` |
| `<old project directory>\build-nv` | `<project directory>\build` |
| `<old project directory>\deps\ffmpeg\...` | `<project directory>\deps\ffmpeg\...` |
| `<old project directory>\Veyra-2.0.x-...portable` | `<Project Directory>-2.1.0-NVIDIA-win64-portable` |

**Before copying the commands in the text, change the path to the new location in the table above. **

The reason is that the Chinese path will prevent CMake’s Ninja generator from writing `rules.ninja`**, the build failed directly--
This was the only reason for the move in the first place. For the currently available build commands, see the local work notes (not in this repository).

---

## 1. By date (latest first)

### ✅ 2026-11-02 An error is reported when the automatic magnification is turned on, and it is lost after restarting: three layers of superposition

**Phenomenon**: Turn on "Automatic selection of magnification", and the log will appear after 0.3 seconds.
`[ERROR] [ui-session] Mode session encoding verification failed and not saved`; After restarting, the switch turns back to off.

**First layer: session version ↔ library version mapping has not kept up**

There are default entries embedded in the session archive, which are parsed according to the "library version" when reading, and the mapping table is written to 16:

```cpp
version>=10 ? 16 : version>=9 ? 14 : version>=8 ? 13 : 11
```

Automatic magnification marking requires the library **v18** (the author's v16 three-step super resolution and v17 double super resolution have been occupied, and the local functions have been postponed),
So the v13 session is parsed as v16, and the fields are overall misaligned.`decode` Cannot be verified.
The method of repair is to make up the mapping `>=13→18 / >=12→17`. 

**Second level: Only one link was changed, and the save was short-circuited by "no change"**

`setFgAutoMultiplier` write only `impl_->chain`,and `currentSession()` Taken is
`activeRuntime()` --The node mode returns `acceptedChain`. The two are relatively equal,
`persistSession()` Return early and not a single byte is recorded.

**Level 3: Rollback only rolls back one chain**, the same omission.

**verify**(`--fg-auto on` /restart/ `off`): 

| step | `chain-session.v1` head |
|---|---|
| Open | `VEYRA_CHAIN_SESSION 13` |
| Restart | Still 13, no encoding errors |
| turn off | return `VEYRA_CHAIN_SESSION 1` |

**Lessons**: The session archive is designed to "write one copy and read it back immediately for verification", so any missing fields on either end will be immediately
Exposed as "save failed" instead of silently saving. Such changes must also change the version mapping of encode and decode,
And the writing of both chains - one less and the entire chain fails.


### ✅ 2026-11-02 After merging, not a single barrage can be drawn: the entire tickDanmaku section is lost.

When rechecking the functional link, we found:`bilibiliRequestEnableDanmaku` Create windows normally, pull data normally,
`setItems` Also stuffed, but **not driven by anything `render()`**. 

`grep -rn 'danmakuWindow->render|->follow(|->noteSeek(' src/` Zero hits - 2.1.2
`QmlPlayerBridge.cpp` split into `src/ui/bridge/*.cpp` hour,`tickDanmaku()` The function body and header file
The declaration and the call in the main loop are lost together.`danmakuLastSeconds` It has become a dead field,
`BilibiliPage.qml` The four barrage appearance sliders have also lost C++ consumers.

Recovery method: Take the function body from the commit before merging and put it into `Bilibili.cpp`, the statement is put back `tickSubtitles()` beside,
The call is followed by `tickSubtitles()` At the end - the barrage originally shares the same tick per frame with the subtitles, pausing, jumping,
No additional wiring is required for shifting.

**Lesson**: When splitting a file, a function may have three places: "definition, declaration, and call point" at the same time. It will not work if any one of them is missing.
A compilation error is reported (the undeclared member function cannot be called, but if no one calls it, no one will call it). This kind of "feature disappears as a whole but
The "clean compilation" gap can only be found by tracing the code path link by link, and neither compilation nor unit testing can cover it.


### ✅ 2026-11-02 After merging into 2.1.2, thirteen samples retest format recognition

**Why test**: This merger moved the entire bridge layer into the 2.1.2 split architecture, Dolby Vision, HDR10+, Vivid
The identification paths are all in the moved code. Compilation passed and unit test all green can only prove the arithmetic pair, not "open"
The film was still recognized as the original format," so I ran it again with the real file.

**Thirteen samples, divided into two groups**

Dolby Vision (6, see details `docs/DOLBY_VISION.md` §11): 

| sample | Configuration | Recognition results |
|---|---|---|
| FEL RPU_EL Test / FEL TEST ST DL P7 CMV4.0 / [Dolby] ... EL Test | P7 + FEL | `profile=7 el=true route=2` |
| Despicable Me … Dolby Vision | P7 MEL | Same as above, using the built-in NAL traversal |
| Spider-Man.Brand.New.Day … DV.HDR | P8 | `profile=8 compatibility=1 el=false` |
| Dolby Vision P10_AV1_1080p | P10 (AV1) | `profile=10 level=4`, the RPU reads but does not apply |

Non-Dolby (7):

| sample | actual | Recognition results | criterion |
|---|---|---|---|
| hdr10+test_lake_2021 | HDR10+ | `HDR10+ scene metadata peak=395.6 nits` | Scene metadata is really solved |
| S01E01 … HDR Vivid | Vivid | `HDR Vivid dynamic metadata observed windows=1` | Same as above |
| Spider-Man No Way Home / Taylor Swift | HDR10 | `masteringMaxNits=1000` + `maxCLL` | static metadata |
| [Dolby] … Layer Control | **HDR10** | one line `[source-dovi]` None | **File names are deceptive**: The names are all Dolby Vision, but there is no actual DV record |
| TS Concert / 2025.iTALiAN | SDR | `hdr=false transfer=2` | Not misjudged as HDR |

**Conclusion**: 13/13 All `exit=0`, 0 ERRORs, the identification is the same as before the merger. The two easy-to-error points have been guarded--
"File name with Dolby but no DV configuration record" will no longer be treated as DV, and "SDR source" will no longer be treated as HDR.

**The only exception**: The AV1 10bit sample of P10 uses D3D12VA and falls back to libdav1d software decoding after failure.
 (`unsupported-d3d12-surface`). 1080p software decoding is stress-free, but 4K AV1 10bit may be difficult;
This is a driver/FFmpeg AV1 hardware decoding support issue and is not introduced by this link.


### ✅ 2026-10-17 AMD Optical Flow (FidelityFX) went from "not compiling at all" to compiling and passing: a complete troubleshooting chain

### Phenomenon
Under "DLSS Frame Generation + 6X", once the "Optical Flow Algorithm" is selected as **AMD FidelityFX**, the top frame generation switch is immediately turned off.
The author's version (same 2.0.9 source code) can be opened. in the log (`logs\veyra-qml.log`) points out in one sentence:

```
[ERROR] [amd-of] FidelityFX SDK not compiled into this build
[WARN ] [backend-recovery] initialization failed component=2 -> nr=false sr=false multiplier=1
[ui-fg-rollback] rejectedRevision=9 restoredBackend=0 restoredMultiplier=1
```

### root cause
`src/guidance/AmdOpticalFlow.cpp` use `#ifdef VEYRA_HAS_AMD_OF` Wraps the entire implementation; this macro consists of
`CMakeLists.txt` *Conditional definition of *L1310**: only
`${VEYRA_FIDELITYFX_ROOT}/bin/ffx_sdk/ffx_opticalflow_x64.lib` **Existence** is defined,
and link `ffx_opticalflow_x64.lib` + `ffx_backend_dx12_x64.lib`. 
But our machine does not have this set of libraries → the macro is not defined → initialize() goes directly `#else` Return false → engine rejects submission → set fallback → frame generation is turned off.

### Key conclusion (the one that saves the most time)
**Not included in the three official distribution packages `ffx_opticalflow_x64.lib`**: 
* FidelityFX SDK **1.1.4** (449 MB): only `ffx-api/bin/amd_fidelityfx_dx12.lib`(New API), no classic optical flow library
* FidelityFX SDK **1.1.0** (331 MB): Same as above
* FidelityFX SDK **1.0** (388 MB): `bin/ffx_sdk/` There are 16 libraries (fsr1/fsr2/cas/dof/denoiser...) but **no opticalflow**
→ It can only be coded from source. **Don’t download the distribution package for this library anymore** (this time you downloaded 1.17 GB in vain).

### Complete steps compiled from source code (reusable)
1. Solution 1.1.4 in the distribution package `sdk/` Source code (864 files); top-level CMake **exists** `add_subdirectory(${FFX_COMPONENTS_PATH}/opticalflow)` (L235), 
   And there is `option(FFX_OF "Build FFX Optical Flow API" ON)`. **Don’t add_subdirectory at the end yourself** (it will cause configure to fail directly ✗, I stepped on it this time).
2. SDK’s CMake library `/WX`(warning as error) hardcoded (`src/backends/dx12/CMakeLists.txt`, `src/components/fsr1|fsr2`), 
   `-DCMAKE_CXX_FLAGS=/WX-` Cannot be overwritten → directly copy the `/WX` Change to `/WX-`. 
3. **CRT must be consistent**: This warehouse is a static CRT (/MT), and the SDK defaults to /MD → link report
   `LNK2038: RuntimeLibrary mismatch: MD_DynamicRelease vs MT_StaticRelease`. 
   Amendment:`cmake -S <sdk> -B <new directory> -G "Visual Studio 17 2022" -A x64 -DFFX_API_BACKEND=DX12_X64 -DFFX_OF=ON -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded`
    (`-DCMAKE_CXX_FLAGS=/MT` etc. will not take effect and must be used `CMAKE_MSVC_RUNTIME_LIBRARY`). 
   verify:`dumpbin /directives xxx.lib | findstr DEFAULTLIB` should see `libcpmt`/`LIBCMT`. 
4. compile `ffx_opticalflow_x64` and `ffx_backend_dx12_x64` Two goals.
5. **The product is not in the build directory**! SDK `CMAKE_ARCHIVE_OUTPUT_DIRECTORY` Point back to **source tree**:
   `<sdk>/bin/ffx_sdk/*.lib`(This time it was because I was looking for it in the build directory, so I spent two rounds in vain ✗).
6. put two `.lib` + 1.1.4 of `sdk/include` put in `third_party_local/amd/FidelityFX-SDK/sdk/` down
   `bin/ffx_sdk/` and `include/` → Re-cmake → `build.ninja` should appear `VEYRA_HAS_AMD_OF`(17 this time).

### result
Whole tree compilation rc=0;exe from `C7E2693A…` becomes **`74D1F7CB…`**;Unit tests are all green (2055 items with 0 failures);
Deployed (effective exe = build = `.p5` = `74D1F7CB…`, author's edition `.orig` still `7ADD56B9…`), startup exit code 0.

### If you want to redo it in the future (or on another machine)
Only three steps are needed: ** Source code two /MT libraries → put them in `third_party_local/amd/FidelityFX-SDK/sdk/{bin/ffx_sdk,include}` → Re-cmake + compile**.
The source code build directory can be left in `<Local Notes>\ffx114\sdkbuild\`(You can delete it after use, and the library has been put into the warehouse).

### ✅ 2026-10-17 Optical flow algorithm: NVIDIA NVOF and AMD FidelityFX dual-open, and tested AMD run-through

### need
Both NVIDIA and AMD must be available in the "Optical Flow Algorithm" selector.

### practice
1. **NVIDIA NVOF**: SDK is already in (`third_party_local/nvidia/Optical_Flow_SDK_5.0.7`), 
   Just the switch is OFF. Reconfigure `-DVEYRA_ENABLE_NVOF=ON` That’s it (zero download).
2. **AMD FidelityFX**: This machine lacks SDK (`third_party_local/amd` does not exist),
   Use **shallow cloning + blob filtering + sparse callout** to get only `Kits/FidelityFX`: 
   ```
   git clone --depth 1 --filter=blob:none --sparse --branch v2.3.0 \
     https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK.git <repo>/third_party_local/amd/FidelityFX-SDK-2.3.0
   git -C <the directory> sparse-checkout set Kits/FidelityFX
   ```
   **Actually measured occupancy is 154.6 MB** (slightly larger than the official minimal package of ~125 MiB, because Kits contain precompiled libraries; but **does not pull Samples**).
   After placing it, **no switches are required** - in CMake `if(EXISTS …/ffx_api_loader.h)` guard,`VEYRA_HAS_FSR` will be automatically defined
    (`build.ninja` It changed from 0 to 9, which is the ironclad evidence of "effectiveness").

### result
* Compile the whole tree with rc=0 (147 steps), test all green (hdr_tuning 214/0, preset_library 505/0, ui_i18n 0 failures,
  effect_chain 319/0, repair_contract 272/0, vfg_settings 683/0, lmxxf_nr 62/0). 
* Deployment: take effect exe = build = `.p5` (`C7E2693A…`), `.orig` Still the author's version (`7ADD56B9…`); startup exit code 0, no remaining processes.

### FSR integration test running posture (important, otherwise it will be misjudged)
* `veyra_fsr_dispatch_tests`: Parameter optional, pass `amd` Go with AMD backend.
* `veyra_fsr_switch_tests`:**Must give an output directory**(`argc<2` direct `return 2`), the second parameter is optional `amd`. 
* Both required **`runtime_local` Next to exe (this goes with exe, not with the working directory!). Put it in the bag
  `runtime_local/amd/fidelityfx/*.dll` Copy to `build-nv/runtime_local/amd/` back:
  * `FSR_INDEPENDENT pass=1 samples=39 intermediate=39 meanError=0` ✓ (Default is the same as `amd` parameters are passed)
  * `SWITCH_CASE cycle=1 backend=AMD-FSR multiplier=2 generated=38 pass=1` ✓
  → **AMD FidelityFX optical flow does run smoothly on the actual machine**, it is not just "programmed in".

### XeSS (third backend) status: Not available
* Find the program `runtime_local/intel/experimental/libxess_fg.dll`, while Baoli/`runtime_local/intel/` down
  `libxess_fg.dll` Yes **0 byte placeholder**;`third_party_local/intel` Doesn’t exist at all →
  `SWITCH_CASE cycle=2 backend=XeSS pass=0`. 
* To enable it requires the real Intel XeSS runtime (SDK or author runtime package), which will not be done this time. **Not related to NVIDIA/AMD. **

### ✅ 2026-10-17 Supplementary note: Make the entire tree compiled fully green on 2.0.9 (two CMake adaptations)

During the upgrade verification, I only compiled the "main program + 8 test targets" (33 steps) and passed. However, **whole tree compilation (424 steps)** still requires two adaptations on 2.0.9:

1. **FSR diagnostic probe lacks AMD SDK** -- `tools/fsr_probe/main.cpp`(69 places) and `tools/fsr_upscale_probe/main.cpp`(35 places)
   direct `#include` FidelityFX SDK header, while upstream is **unconditional** `add_executable` they.
   local machine `third_party_local` only `nvidia`(857 MB), no `amd`. 
   **Revision**: Photo `veyra_gfx` Existing guards (`if(EXISTS …/ffx_api_framegeneration_dx12.h)`), 
   Wrap the two probes in `if(EXISTS "${VEYRA_FIDELITYFX2_ROOT}/api/include/ffx_api_loader.h")`. 
   Probes are **diagnostic tools** and are not needed for players or tests; they will automatically participate in compilation after the SDK is installed.
   By the way, verify:`VEYRA_FIDELITYFX_ROOT`(1.1.4) In CMakeLists, there are only definitions and no usage points, so **not needed**.

2. **A batch of test targets leaked FFmpeg header paths** -- `veyra_audio_timeline_tests`, `veyra_capture_audio_tests`, 
   `veyra_audio_playback_rate_tests` Waiting for the compilation time `NetworkInput.h(9): libavformat/avformat.h not found`. 
   The upstream relies on its own build environment to export these paths, which is not available on this machine.
   **Revision**: Add a global line before the test target `include_directories(${FFMPEG_INCLUDE_DIRS})`(More thorough than target-by-target patching).

### result
The whole tree compilation takes **424 steps, rc=0**, and produces **116 test executable files**. Customize exe to synchronize into program directory and refresh `.p5`, 
Author's Edition `.orig` Remain unchanged; start once with **Exit code 0** ✓.

### Dependency conclusion (for later judgment whether to install AMD SDK)
* Player and all tests are not required** FidelityFX SDK: There are already guards in the FSR background in the main program (`VEYRA_HAS_FSR` closed if undefined).
* Only two diagnostic probes are required; the "Minimal package" of the official 2.3.0 release is marked **~125 MiB**,
  all we really need is `Kits/FidelityFX` down `api/include`, `framegeneration/include`, `upscalers/include`(Much less than 125 MiB, not measured).
* Conclusion: **You can make the whole tree green without installing SDK** - It has been implemented using the above guard.

### ✅ 2026-10-17 Upgraded to upstream v2.0.9: PR #44 has been merged, and HDR implementation is officially handed over to upstream

### Conclusion first
Upstream 2.0.9 ** has been merged with PR #44** ✓ - has it in the commit history `55c81c1c Merge pull request #44`, which contains
our `b1dffdf6 interface cardization` and `3ee17b62 Metadata panel 12px spacing`. The author subsequently added a batch of adaptation submissions
 (`b571a44b Record PR44 HDR integration…`, `26db779c Keep custom HDR presets and unavailable guidance honest…`, 
`6d5951dc Cover the HDR display curve after real SDR to TrueHDR conversion` wait).
**So the nature of this upgrade has changed**: no longer "keep our HDR implementation", but "hand over HDR to upstream, leaving only non-HDR customization".

### scale
Upstream v2.0.8 → v2.0.9: **62 commits, 94 files, +5802/−350**. Conflict **8 files** after merging into custom.

### Conflict list and handling (all taken from upstream `--theirs`)
| document | conflict block | deal with |
| --- | --- | --- |
| include/veyra/engine/HdrOutputTuning.h | 1 | Take upstream |
| include/veyra/engine/VideoPresenter.h | 2 | Take upstream |
| include/veyra/ui/QmlPlayerBridge.h | 3 | Take upstream |
| qml/Veyra/ProPage.qml | 11 | Take upstream (carded with 12px spacing already on upstream ✓) |
| src/engine/EngineController.cpp | 2 | Take upstream |
| src/engine/VideoPresenter.cpp | 6 | Take upstream |
| src/ui/QmlPlayerBridge.cpp | 25 | Take upstream |
| tests/unit/HdrOutputTuningTests.cpp | 3 | Take upstream |

**Judgment basis**: After retrieval, these 8 files are `v2.0.9` **Byte by byte consistent** (`git diff --stat v2.0.9 -- <8 files>` is empty),
This shows that our early self-developed HDR curve/metadata implementation has been fully carried by upstream without losing any customization that is still needed.
Merge commit:`38955db9`;Return point: tag `before-2.0.9-custom` (= `1fd3cb8d`). 

### custom 19 files still retained from 2.0.9 (truly unique to us)
Dolby Vision P5 (`DolbyVisionP5.h`, `DolbyVision.h`, `DolbyVisionRpu.h`, `FramePacket.h`, `YuvToLinearRgb.hlsl`, 
`MediaFileSource.cpp`, `EnhanceGraph.cpp`), Build and Tools (`CMakeLists.txt`, `tools/dovi_p5_probe/*`, 
`tools/veyra-switch/make_switch.py`), small interface customization (`HomePage.qml` clear records,`SettingsPage.qml`, `VSlider.qml`), 
Materials in this warehouse (`CUSTOM_LEDGER.md`, two copies of docs,`i18n/catalog.json`, `RepairContractTests.cpp`). 

### New Pitfall 1: Two new FSR diagnostic tools added upstream cannot be edited on this machine.
* Phenomenon: The whole tree is compiled in `veyra_fsr_probe` / `veyra_fsr_upscale_probe` at `fatal error C1083`, 
  lack `third_party_local/amd/FidelityFX-SDK-2.3.0/.../ffx_api_loader.h`. 
* Real reason:`third_party_local` Only `nvidia`,No `amd`; These two tools are **newly added in 2.0.9** and **unconditionally include** this header.
* Processing: **Only edit what is needed** when verifying --
  `cmake --build build-nv --target veyra_qml_ui veyra_hdr_tuning_tests veyra_preset_library_tests veyra_ui_i18n_tests veyra_effect_chain_tests veyra_repair_contract_tests veyra_vfg_settings_tests veyra_lmxxf_nr_tests`
  One pass (33 moves). **Rule: When the whole tree compilation fails, first check whether it is "missing a probe tool of an optional SDK", and do not block the upgrade for it. **

### New pitfall 2: "Running posture" of the three tests (otherwise it will be mistakenly judged as failure)
* `repair_contract_tests`: Requires **FFmpeg's bin** to be in PATH (`deps/ffmpeg/…/bin`),otherwise `0xC0000135` Missing DLL.
* `vfg_settings_tests`:**Must give an absolute path parameter** when the root directory (`argc != 2` direct `return 2`, and no output). For example, pass an absolute directory:`<Local Notes>\vfg-settings-root`(Remember to delete it first before running it, and you can clean it up after running it).
* `lmxxf_nr_tests`: The result is written in the last line of **stdout** (`Lmxxf C ABI/identity GPU copy: 62 checks 0 failures.`), 
  Don't treat "PASS=0" as a failure; the working directory must be the build directory.
* in addition:`pr19-hdr-persistence` and `veyra-preset-library-tests` two `%TEMP%` The directory must be cleared before running (remnants from the last time will be `put()` fail).

### This verification data (all passed)
* Compilation: main program `veyra_qml_ui.exe` + 8 test targets,`rc=0`. 
* test:`hdr_tuning` **214/0** (2.0.8 is 213, one more integration check is added upstream),`preset_library` 505/0, `ui_i18n` 0 failures, 
  `effect_chain` 319/0, `repair_contract` **272/0** (original 265),`vfg_settings` **683/0**, `lmxxf_nr` 62/0 - Total **2055 entries, 0 failures**.
* Deployment: The program directory is renamed `Veyra-2.0.9-NVIDIA-win64-portable`, the hash before and after the name change is consistent
   (exe `21722D52…`, `YuvToLinearRgb.dxil` `CCCAE8B7…`, `ProPage.qml` `0A39946A…`). 
* Switch script:`make_switch.py --apply` Rebuild ✓ - 49 shader comparisons (top 30 + dis 19) only 1 difference
   (`YuvToLinearRgb.dxil`), 60 files in the interface differ by 3 (`HomePage.qml` / `SettingsPage.qml` / `VSlider.qml`), 
  exe and the 3 interface files + 1 shader into the switch set; generated `Start-P5 repair version.cmd` / `Start-author full version.cmd` / `Version switching instructions.txt`, the effective setting is the customized version.
* Startup: Customized version exit code **0** ✓. The log has 2 **upstream built-in** QML alarms (`DialogHost.qml:767` and `:1219`, 
  `Unable to assign [undefined] to bool`)-- `DialogHost.qml` Not in our custom collection, non-lethal, documented for future reference.

### To-do reminders given by tools
`make_switch` Report "Shaders built but not included in the package:`shaders\GenerateTestPattern.dxil`" (New test pattern shader added in 2.0.9,
The author doesn’t have it in his bag either). It does not affect playback; if you need the "generate test pattern" function later, just copy it into the package and include it in the switching set.

### ✅ 2026-10-17 Dolby Vision P3-2 / P3-3: frame-by-frame L1 access rendering curve and make a true switch

### what did
1. **P3-2a..d (e1d39c93)**: `VideoPresenter` New `latestDovi_` + `setFrameDovi()`; 
   `EngineController` After the frame is processed, `pkt.dovi` Cross over (pause to redraw the path and cross over);
   `present()` Used inside `doviCurveFromLevel1` Get the effective curve, **replace only dims[8..13]**,
   `probeCurve_` / Still use the static curve to display end element data; retain the frame multiplexing comparison and use the effective curve instead.
2. **P3-3**: `EnhancementSettings::doviFollow` (live)+ `describeStages()` write
   `EnhanceGraphDesc::doviFollow` + `applySettings` Type a line in off→on/on→off `hdr-dovi`; 
   UI Add "Follow Dynamic Metadata" switch (VSwitch, objectName) in "Dolby Vision Settings" `list-hdr-dovi-follow`), 
   Prompts are given when the curve is not open; the copywriting is in i18n four languages.
3. Persistence goes through the **verified channel**:`qml-preferences.v1.json` of `doviFollow`(The overall situation is clear, after starting
   `commitHdrTuning()` Application)+ `hdrTitles[].doviFollow` / `hdrProfiles[].doviFollow`(per slice/per display).
4. A real bug in P1 was easily fixed:`MediaFileSource` inside `out.dovi = doviFrameInfo;` Originally written before extracting **,
   Each frame brings the L1 of the previous frame (the curve is one frame slower, first frame has no value). Moved after extraction.
5. i18n: Added 4 new pieces of copywriting for this function; additionally completed the 8 pieces of Dolby Vision copywriting left by P2b (Dolby Vision Settings/Film Source Not Detected/
   RPU with/without RPU/P5 three statuses).`python -B scripts/i18n/extract.py --check` →
   `missing={zh-TW:0, en:0, ja:0} placeholder problems=0`. 

### A section where you make a mistake and go back (the lesson is written in the handoff)
First `doviFollow` put in `ChainGlobalSettings` And mention the preset library to v14, the session to v9, and then hand-write the v9 session as a fixture.
Actual measurement: Session rejected (`[ERROR] [ui-session] Mode session is corrupted, unreadable, or version is not supported`), and bridge of `revalidate()`
Will return the tuning block to default. All have been rolled back (`git checkout` three files), use the preference channel instead.

### Key findings
`EnhanceGraph::initialize()` inside `desc_=desc` will overwrite the description in its entirety → any new live fields must be written in
`describeStages()` (`include/veyra/engine/GraphDescription.h`), otherwise the value will be lost when the graph is reconstructed.
This is exactly what the first edition was only about `applySettings` Phenomenon when assigning values in: The same data directory is run twice, once with follow=1 and once with follow=0.

### Measured evidence (p8_30s.mkv / p5_30s.mkv, native RTX 5080, HDR10 output)
| use case | switch | follow | applied | highlightStartNits |
|---|---|---|---|---|
| Empty data directory (curve off) | off | 0 | 0 | 0 |
| Curve on, follow off | off | 0 | 1 | 2000 (= user value, screen unchanged) |
| Curve open, follow open (preference driven) | on | 1 | 1 | 286 (0.85×336 nit) |
| Frame 200 of the same segment | on | 1 | 1 | 141 (0.85×165.9 nit)/ cap 166 |
| P5 source, follow | on | 1 | 0 | 277 (0.85×326.2 nit), P5 conversion path is not affected |

all `--exit-after` Exit code 0; log none `Unexpected token` / `no root object` / `Type … unavailable`. 
Unit/Regression: hdr_tuning 0 failed, preset_library 0 failed, ui_i18n 0 failed, repair_contract 280/0,
effect_chain is all passed, vfg_settings 683/0 (the latter two need to remove the test residual directory in %TEMP% first).
`veyra_settings_transaction_tests` Native 8-round HDR comparison `passed=0`;use `git stash` Retest on baseline without DV changes
Likewise passed=0 → has nothing to do with this function.

### Not done
- P3-4 The impression of shooting the same film with mpv (gpu-next)
- P4 HDR10 metadata consistency (shows whether end metadata is reported by clip when following DV)
- No commits pushed

### 2026-10-17 Supplementary note: P3-3 correction (the upper limit is not the cover) and P3-4 comparison
- **The actual test feedback that "the screen changes every time you open it" is a correct accusation**: The first version of follow-up `peakCapNits` Also written as frame peak,
  And it is the anchor point of mid-grey gamma (g=log(mid/peak)/log(203/peak)). Use the user's real gear (mid 175/
  start 450 / cap 1200): 1 nit will drop 78%, 100 nit will drop 18%, 1000 nit will be hard-clamped and drop 61%.
  Frame by frame it still breathes. Modify to only change `highlightStartNits` And adjust it unilaterally (without weakening the compression set by the user),
  3 contract tests are locked (the upper limit remains unchanged, 1~203 nit is completely consistent, and the low starting point is retained). Submit 4f24d9bd.
- The roll-off interval (dims[12]) is closed according to the peak value of the content itself when following.`dims[13]` The hard cap is still a user value,
  Otherwise, the high display peak will flatten the slope to equal no pressure.
- P3-4 and mpv v0.41 / libplacebo v7.376 (p8_30s.mkv): mpv recognizes DV profile 8,
  HDR10 PQ comes directly from the same swapchain; libplacebo’s tone_map is linear `a*x+b`, no BT.2390/
  Splines/Reinhard Traces → Professional implementation is not stressful when the panel capability is sufficient. Our same frame at 336 nit is -0.62%,
  1~320 nit 0.00% → The strategy is consistent and there is no need to adjust the 0.85 coefficient.
- By the way, confirm that the product screenshots do not contain rendering curves (`EngineController` What is saved is `videoFrameResource` working frame,
  HDR is saved as.jxr), so the "Follow/Curve" effect cannot rely on screenshots, but can only rely on curve mathematics + running logs.

### ✅ 2026-10-16 Interface cardization: review, PR submission, and two new pitfalls

### what did
Rearrange the HDR brightness curve panel from a long tiled list into five foldable cards (curves, readings and prompts/one-click selection/basic settings/advanced settings: technical parameters/memory and automation),
Cards directly reuse the author’s own `VAccordion` + `enabledSwitch: false`(So the borders, headers, corners, and expansion animations are consistent with the color page),
Unified in-line prompts `VRow.hintBelow`, the numerical column is narrowed, and the long description is moved to small text at the bottom of the card.

### Submission method (Important: "chain PR" cannot be done in the fork scenario)
* When trying to create a new PR and base pointing to the branch of PR #44, GitHub directly refused:
  `No commits between Likely7:hdr-curve-metadata and georgeg911:hdr-panel-cardify` / `Base ref must be a branch`. 
* Reason: **PR's base must be a branch in the upstream warehouse**, and `hdr-curve-metadata` Only in our fork.
  right `main` The new one will repeat #44 again, so the correct approach is to **push this batch of commits to the same branch as #44** (fast-forward),
  And leave a comment under #44: https://github.com/Likely7/Veyra-NRVideo/pull/44#issuecomment-6197464565
* Cancellation method:`git push -f fork ced1d8c2:hdr-curve-metadata`. 

### Two types of "false differences" that must be eliminated before submitting a PR
1. **End of line noise**:`include/veyra/ui/QmlPlayerBridge.h` Displays 1375 lines of difference, ignoring the end of the line and **the real difference is only 1 line**
    (`git diff --ignore-cr-at-eol` see through at a glance). When submitting a PR, you must `git checkout <base-branch> -- <file>` restore it,
   Otherwise, the entire file will be rewritten in the PR. **Rule: Whenever the number of diff lines is of the same magnitude as the number of file lines, suspect the end of the line first. **
2. **Own files in this warehouse**:`CUSTOM_LEDGER.md` This type of personal account is not included in external PR;`i18n/catalog.json` You must bring it (purely new, guaranteed i18n test green).

### New pitfall: running the test repeatedly will be contaminated by "residues from the last time"
* Phenomenon:`veyra_hdr_tuning_tests` 212/1, `veyra_preset_library_tests` 504/1, stable recurrence,
  Failure lines are `check(library.load() && library.put(entry), ...)` —— `load()` successful but `put()` Rejected.
* The real reason: These two use cases **reuse temporary directories with fixed names** (`%TEMP%\pr19-hdr-persistence`, `%TEMP%\veyra-preset-library-tests`), 
  The file written in the last run makes this time `put()` fail.`PresetLibrary.*` and `PresetLibraryTests.cpp` **Zero Difference** relative to v2.0.8,
  `ninja: no work to do` It also shows that the binary is consistent with the source code - so it is not a code problem.
* Processing: delete `%TEMP%` Download these two test directories and run → **213/0 and 505/0** immediately.
  **Rule: When the persistence class test fails, clear its own temporary directory before making a judgment. Don't rush to change the code. **

### Results of this verification (evidence for submitting PR)
`qmllint` 0 error; application startup exit code 0;`ui_i18n` 0 failures; `hdr_tuning` 213/0; `preset_library` 505/0; 
Check the glyph/hue/open/summary and `hintBelow`(12 places); Make sure no tests/tools/C++ depend on our changed tags and objectNames (0 places).

### ✅ 2026-10-15 HDR brightness curve + HDR metadata: Align with the author, fix three of my own pitfalls, PR #44

**PR initiated**: https://github.com/Likely7/Veyra-NRVideo/pull/44
(branch `hdr-curve-metadata`, **from the upstream tag `v2.0.8` Open directly**, 10 files / +1664 −18;
append after `ced1d8c2` --Light up and follow the last click on that system)

### from `custom` How to peel off a clean PR branch (reusable)

1. `git checkout -b <pr> v2.0.8` -- **Never based on custom** (that would bring 19 unrelated customizations together)
2. File by file:`git checkout v2.0.8 -- <file>` Return to the original text → `git diff v2.0.8 custom -- <file>` Get patch
   → Judge by hunk (including HDR keyword → reserved) → `git apply --recount`(**Position guaranteed by git**, not handwritten matching)
3. Do **three repeated checks** every time: whether the **number of lines** in the file is reasonable, whether there are **duplicate lines**, and whether the **entrained keywords are 0**
4. Finally, **independently compile + run a full set of tests** on the branch - only it can prove that the patch is self-consistent and complete
   (This time: compile exit 0,`hdr_tuning` 213 checks, GPU/effect_chain/preset_library/ui_i18n/vfg_settings/lmxxf all green)

### Three pitfalls (I made them, be sure not to make them again)

1. **Block-level rollback corrupts the file** ✗: Use difflib to press "block" to roll back the alignment misalignment when non-HDR changes are made.`EngineController.cpp`
   **Duplicate lines** appear (cannot be compiled). **Lesson**: Whole block replacement is unsafe → use **hunk level `git apply`**. 
2. **Leave blank lines for patch splicing** ✗:`split("\n")` The empty element at the end is mixed into hunk → `git apply` Direct failure.
   **Lesson**: Use `splitlines()`. 
3. **Missing hunk** ✗: The sentence "When the curve takes effect, the output after the curve will be reported" is missing from the reservation list → The metadata panel prompt is missing.
   **Lessons**: Keep a list of **wider than narrow** and print out the **discarded blocks one by one** and manually take a look at them.
   There is another **misjudgment**: put `resizeSourceColor` It's being rolled back as DoVi content - it's actually our HDR source value capture.

### Consistency cleanup (before PR)

* **Comments translated into English** (code base convention); interface `qsTr` The string ** remains in Chinese ** (the upstream source string is also in Chinese)
* **objectName does not need to be renamed** ✓: Use it by the upstream itself `list-hdr-curve` / `list-hdrcurve-` / `list-hdrmeta-`, 
  our `list-hdrcurve-*` **Exactly the author's prefix** (I once wanted to change it to `list-hdr-curve-*`, give up after verification ✗)
* **Push prefix**: missing in fork `.github/workflows` → **must** first `gh auth refresh -s workflow`, 
  otherwise `git push` Will be rejected by GitHub (this time the user is authorized ✓)

### HDR metadata (restore upstream implementation + three alignments)

* In order to repair the "desktop stutter (hover dropped frame)" `applyHdrMetadata` Remove the entire section; **2.0.8 tested without lag** (same 60Hz projector ✓)
  → Revert with **upstream text** (line 36), and keep our ③①:
  * **③** The source of the film is not HDR and the value has not been filled in manually → will not be sent (previously, the **1000 nit** would be falsely reported)
  * **①** `clampMetadataToCurve()`: The reported value converges according to the actual upper limit of the curve execution (reuse the measured `hdrEffectivePeakCapNits`)
  * **④** Add a description to the panel
* "HDR Metadata" folding panel **added back to the interface** (previously removed together with the UI → the engine was restored but could not be enabled ✗)

### Default lighting: from "match by value" to "follow last click"

Actual measurement: Two sets of presets write **the same curve** (when "no compensation" is used, free combination == the entire set of presets), so a curve will be written **at the same time**
Recognized by two sets → When switching the view, the other set also lights up, it looks like "two modes are in effect at the same time".

* First attempt: add "current mode" prefix to the lighting condition → but **clicking the gear does not switch mode** ✗ → instead becomes
  "Click on the freely combined file, and the row with the entire file preset will light up" ✗
* The second time: Click any gear to **switch the view at the same time** ✓
* Third time (final ✓): Add preference **`hdrAppliedFrom`(Last effective source) **, ** and `hdrPresetMode` separate** --
  Only update when "real application" (click gear ✓, click one-click recommendation ✓), **do not move it when switching views** ✓
  → Only the **last clicked set** is lit, and the entire row of the other set is not lit ✓ (The user has confirmed that "this is the effect I want"✓)
* UI copy: **Whole file default/free combination** (original seven files of old defaults/content×environment); subtitle "**File selection method**";
  Each of the two sets has one line of status (**currently in effect: the entire file defaults to "X"** / **current combination: content X · environment Y** + one line of equivalent description)
* **Second self-inflicted injuries** (all repaired): Copy `Q_PROPERTY` Missed **NOTIFY signal declaration** → compile `C3861` →
  Reuse existing ones instead `preferencesChanged`;as well as **`WRITE` The clause was changed and omitted** (pointing to `setHdrPresetMode`) → Corrected.
  **Lesson**: Copying attribute rows must be checked **field by field** (READ / WRITE / NOTIFY three places).

---

### ✅ 2026-10-15 Upgraded to upstream v2.0.8: Upstream has incorporated our HDR curve base with #29 switch fixes

**Version information**: upstream tag `v2.0.8` = `33b22b91`(57 commits, 125 files); download package
`DLSS5\Veyra-2.0.8-test-NVIDIA-win64-portable` Consistent with tag **Byte by byte** ✓
(The four files ProPage / VSwitch / HomePage / Main have the same hash after normalizing the line endings).
Fallback point tag `before-2.0.8-custom` = `3d798df`. Merge commit **`626c3a9d`**. 

### The two most important things about this version of Upstream (good news for us)

1. **The basis of the HDR brightness curve has been accepted by the upstream** -- `v2.0.8` of `ProPage.qml` Already there
   `HDR brightness curve` The panel and annotation text are consistent with the writing style of our warehouse back then. So our customization
   **It is no longer an independent implementation forked from the upstream, but an increment based on the upstream** (two axes, human slider,
   Real-time cropping table, one-click recommendation, curve graph, memory for each piece).`HdrOutputTuning.h` Upstream **unchanged** ✓.
2. **The upstream adopted GitHub #29 (switch binding bug) we proposed** -- `VSwitch.qml` Now it’s controlled writing
   `onTapped: sw.toggled(!sw.checked)`, written directly in the comments `(GitHub #29)`. 
   According to this merger, we will take the upstream version and confirm that the upstream version has also been updated. `DialogHost.qml` Writeback for local checkbox ✓.

### Conflicts (17 intersection files → 5 conflicting files)

| document | deal with |
| --- | --- |
| `qml/Veyra/VSwitch.qml` | Take upstream ✓ (that’s our practice + quote #29) |
| `qml/Veyra/DialogHost.qml` | Take upstream ✓ |
| `tests/qml/quick/tst_components.qml` | Take upstream ✓ (test changed according to new contract) |
| `i18n/catalog.json` | Based on upstream 2307 articles + press `zh` We added 71 unique items = **2378 items** ✓ |
| `src/ui/QmlPlayerBridge.cpp` | Only 1 true conflict: Upstream `emitChainChanged()`(equivalent) + keep our
two lines `syncHdrDisplayProfile(); syncHdrTitleProfile();` ✓ |

**Verification**: Customized increment **20/20 survival** ✓ (HDR curve increment, metadata removal, Chinese string, home page clear, VSlider,
DoVi P5, P5 probe target, CMake `/STACK` ✓); compile exit 0 ✓; runnable test suite **all green** ✓
 (hdr_tuning 207, GPU 23, preset_library 505, effect_chain 319, repair_contract 265, 
ui_i18n 0 failures, vfg_settings 683, capture two items, lmxxf 62 checks 0 failures).

### The three pitfalls I encountered this time (note them all down so you don’t make them again next time)

1. **`QmlPlayerBridge.cpp` The blob has always been CRLF** (7665 CR bytes), while the upstream is LF →
   When merging, git thinks that **every line of the entire file is different**, resulting in `L1..L15623` A single mega-clash ✗.
   Amendment: Submit `89a2184` Only normalize the end of the line to LF (do not change the content) → the giant conflict immediately collapses into 2 normal blocks ✓.
   **Lesson**: After editing a file with a script, you should verify "CR=0 in the temporary blob" before submitting it, otherwise the merge will explode next time.
2. **`git merge --abort` After that, the workspace was not really clean** (the output at that time prompted "There are changes in the workspace"),
   However, I did "end of line normalization" in that state and submitted it, concatenating the result of **7665 + 7955 lines** (15623 lines)
   Treat it as normal content ✗. Amendment: Submit `c8fc3f43` Retrieve the correct content from the fallback point and maintain LF ✓.
   **Lesson**: abort must be used first `git status --porcelain` Confirm clean; must check after standardization submission
   **Is the number of lines reasonable** (15623 is an obvious red line for files with 7 to 8 thousand lines).
3. **The diagnostic script used substring matching to cause false positives** ✗:`list-hdrcurve-auto` also matches
   `list-hdrcurve-autorecommend`, judging two different controls as "duplicate UI",
   Bai went through two rounds of inspections. **Lesson**: Use exact matches (with trailing quotes or word boundaries) for counting.

### Environmental restrictions (not introduced in this change)

* `veyra_qml_quick_tests` **Cannot run** on this machine: The build path contains Chinese (`<old project directory>\...`), 
  The test program reads the path as `D:\???\...` And Bao does not exist. To run it, you need to put the build directory into
  Under pure ASCII path.
* `veyra_lmxxf_nr_tests` **Must be run in the build directory**, otherwise 5 false FAILs will appear
  (Change to the build directory, exit=0, 62 checks 0 failures).

### Packaging and deployment (generated according to differences, not copied from 2.0.7)

**Difference Empirical** (our build vs author 2.0.8 package vs current 2.0.7 directory, file-by-file SHA256):
**29 pieces `.dxil` There is only `YuvToLinearRgb.dxil` There is a difference** ✓
(us `CCCAE8B709DC` vs author `BBF173AA6C40`); `PresentBlit_ps.dxil`(where the curve is),
`PresentMotion.dxil` Wait **all are consistent with the author package** ✓ → **The lists of the two switching scripts do not need to be changed** ✓
(still exe + `shaders\YuvToLinearRgb.dxil` + `qml\Veyra\`), the script also does not contain the version number,
Copy does not need to be updated ✓. This is different from the old statement "PresentBlit_ps needs to be included in the script" in line 903 of the ledger.
The reason is that **2.0.8 upstream has curves**, and the shaders on both sides are consistent.

**Execution results**:`robocopy author package → program directory /E /XD logs runtime_local`(rc=3 ✓, <8 is considered successful)
→ Pave the author’s original version `.orig` / `qml.orig`(**Check exe.orig one by one and it is still 20,254,720 B untouched** ✓)
→ Put in our build: exe `E8518D15…` (6,345,728 B, `.p5` Same hash ✓),
`YuvToLinearRgb.dxil` `CCCAE8B7…`, interface 60 files (`qml` = `qml.p5` = repository, consistent file-by-file ✓).
Directory **renamed in place** `Veyra-2.0.7-…` → **`Veyra-2.0.8-NVIDIA-win64-portable`** ✓, 
The six key files **the hashes before and after the name change are exactly the same** ✓.

**Startup verification (simplified, only start once)**: customized version data directory exit **0** ✓, author version data directory exit **0** ✓,
There is no new ERROR in the log ✓;`runtime_local` The next three data directories (`user-data-2.0.0` / `-author` / `-p5`)
**Keep all**, no need to clean ✓ (2.0.8 of `VEYRA_PRESET_LIBRARY 12` and `CHAIN_SESSION 7` have not changed).

---

### ✅ 2026-10-13 HDR brightness curve "second echelon": human speech slider, two axes of content × environment (retaining the old seven gears), each film memory, automatic file selection at start of broadcast, SDR confirmation

The second echelon is required to **do all five items**, and it is clarified: **The original seven-level default must be retained**, and two new axes of "Content × Environment" are added.
**Two sets can be switched**.

### Design points

* **The two sets of presets write the same curve** - so the "old/new preset" is just an interface selection, there is an **internal preference key**
  `hdrPresetMode` (`qml-preferences.v1.json`), **does not touch archive format** (with `hdrProfiles` same mechanism).
* **The old seven gears are retained as they are** (`kHdrTuningPresets` unchanged), hidden only in new mode.
* **NEW TWO AXIS** `kHdrContentPresets`(content:`standard/dark/highlight/darkAndBright/punch`)×
  `kHdrEnvironmentIds`(environment:`bright/dark`): 
  * The content baseline directly uses the old preset curve numbers (the two systems have the same understanding of "dark field/highlight");
  * **Environment axis moves only mid-grey** (day +45, night −18, clamp 100..500)--
    **Never touch the highlight level** so that the two axes don't cancel each other out (there are unit tests to nail this invariant).
* **Human Talk Slider**(`kHdrShadowLiftSteps` / `hdrBrightnessNits` / `kHdrHighlightSteps`): 
  Dark part brightening 0~10, overall look and feel 0~10 (medium gray 100~500), highlight protection off/weak/medium/strong.
  Reverse search takes the **most recent gear**, so the curve modified with the technical slider can also display the reasonable gear;
  **The precise technical parameters are still in the "Advanced: Technical Parameters" area**, and the information is not lost.
* **Memory per piece** `hdrTitles`(Bounded list, up to 60 films, first in, first out): **When changing films, save the old films first and then insert the new films**
  (Same idea as display device memory); key is used `sourceLabel`(File Path / Streaming Tag).
* **Automatic file selection at start of broadcast** `hdrAutoRecommend`(Default on): Use recommendation only when there is no video memory at that time.
  And **never open the curve yourself** (`settings().hdrCurve.enabled` Does not move when false).
* **⑧ SDR video source**: Check the code to confirm that the curve gating is `hdrCurve.enabled && graph.hdrOutput()`
   (`VideoPresenter.cpp:269`), **Only requires HDR10 output, the film source is not required to be HDR** →
  "SDR source + HDR10 output" **Already in effect** ✓, only the interface description is added this time
  (SDR does not have true highlights, only the brightening of dark parts is meaningful to the overall look and feel), and no new code path is added.

### The pit you stepped on

* **`std::string_view` Missing include**: Stage A is only compiled in the unit test (the test file happens to indirectly include
  `<string_view>`), **exposed only when compiling the exe** ✗. Already in `HdrOutputTuning.h` repair `#include <string_view>`. 
  → Lesson: **If the public header file is changed, the main program must be compiled at the same time**. If you only run the test, it will be missed.
* There are two problems in script writing (inconsistent function signatures causing the entire batch not to be written; anchor point crash), and the "number of hits must be 1" has been used
  The self-check stopped and the code was not polluted.

### Testing and Validation

* `veyra_hdr_tuning_tests`: **175 PASS / 0 FAIL** (137 in the previous round → +38 in this round:
  Two-axis invariant, unknown id fallback, 8 combinations of gray ranges, three sliders going back and forth gear by gear, taking the closest gear from the grid)
* `qmllint`: `ProPage.qml` **0 error**
* Deployment: exe **6,185,472 B**(`.p5` same),`ProPage.qml` 146,145 B; 
  **The author's version backup is untouched** (exe 20,079,104 B / qml 134,692 B)
* Startup verification: **Exit code 0**, only 2 existing DialogHost prompts, no new QML error report
* New interface objectName:`list-hdrcurve-mode`, `-content`, `-environment`, 
  `-dial-lift`, `-dial-brightness`, `-dial-highlight`, `-titlememory`, `-autorecommend`, `-forget-titles`

### Two rounds of corrections after feedback (same day)

1. **Location of the old seven-speed preset**: The first version inserted the new interface block before the old preset, and the old seven-speed chips fell after the slider/memory.
   It reads like a disconnect ✗. Required "The seven old presets follow the position of "Old Default/New Default"" →
   Moved chips + description as a whole** directly below the "Default mode" line** (Submit `9ae6cc9`). 
   The current sequence: Default mode → Old seven gears (legacy) → Content/Environment (axes) → Human slider → Memory/automatic gear selection → Advanced technical parameters.
2. **One-click recommendation follow mode** (asking "Is the old or new preset recommended?"): The first version of recommendation only returns the **old file id** and applies the old file curve,
   In axes mode, there will be a gear mismatch ✗. Now press `hdrPresetMode()` Triage (submit `859b957`): 
   * legacy → apply old file (same as before);
   * axes → add pure function `hdrAxesContentForPreset` Map conclusions to the **content** axis
      (`darkLift→dark`, `highlightGuard→highlight`, `punch→punch`, the rest →`standard`), 
     **The environment inherits the user's current selection**, which is consistent with the behavior of manual file selection in the new mode;
   * The interface prompt displays different names according to the mode (old mode "Recommended Dark Field Brightening", new mode "Content: Dark Field More").
   * Supplementary 2 mapping tests (including `nullptr` Fallback with pure environment file).
3. **Deployment status**: Deployed (effective exe **6,186,496 B** is consistent with the build product byte by byte,`ProPage.qml` 146,650 B, 
   Author version backup 20,079,104 B / 134,692 B untouched), startup verification exit code 0, 2 existing prompts.
   test `hdr_tuning` **177 PASS / 0 FAIL**, `qmllint` 0 error. 

> **Tracking records (important)**: Write the PowerShell script to `<Local Notes>\*.ps1` When, if the script contains Chinese and
> The file is UTF-8 without BOM, and Windows PowerShell will parse it according to GBK → Chinese characters become garbled, and even string quotes are destroyed →
> Parsing failed (the background is waiting for deployment tasks, so it hangs twice ✗).
> **in conclusion:`.ps1` Do not write Chinese** in it, or you must write UTF-8 with BOM. For the same reason, don’t use it in background tasks `pwsh -File`
> Call another pwsh (there is no such thing in the task environment) `pwsh` command ✗), should be directly `& script.ps1`. 

### third echelon

User decision: **do ① and ③, not do ② (restricted dynamic mode)**.

**③ Completed and deployed** (Submit `57363f9`): 

* **③a** One-click recommendation no longer resets "Strength" and "Display Device Peak" (consistent with the "Content × Environment" selection).
* **③b** Curve visualization in panel: sampling by pure function `hdrCurveLuminance` done it is
  `shaders/PresentBlit.hlsl` 中 `HdrCurveLuminance` **Line-by-line porting**
  (Anbu `w²·(2^EV−1)` Lift → Medium Gray Power Law `peak·(n/peak)^g` → roll off `start+(n−start)/(1+(n−start)/scale)`
  → hard cap), so the graph doesn't promise anything the GPU can't do. Bridge properties `hdrCurveGraph`(48-point logarithmic scan,
  0.5~4000 nit), QML is drawn with Canvas: the dotted line is the reference diagonal, and the orange line is the current curve (greying is not enabled).
  7 new tests added → `hdr_tuning` **184 PASS / 0 FAIL**. 

> Curve formula quick check (refer to it when making any curve-related changes):
> `PresentBlit.hlsl` of `curve0 = {shadowLiftEv100/100, shadowRangeNits, midGrayNits, highlightStartNits}`, 
> `curve1 = {max(1,cap−start)·rollOffPercent/100, peakCapNits}`; 
> Gating `flags & 16`, and only in `graph.hdrOutput()` And it is set when the curve is enabled;
> The input is multiplied by 80 to get nit, and the output is divided by 80 to return to linear (`1.0 = 80 nit`). 

**① Real-time clipping table: The semantic core has been completed, the GPU pipeline part has not yet been implemented**

**Completed (see submission below)**: Statistical definition is made into a pure function `hdrCurveCoverage()` + `HdrCurveCoverage`
 (`aboveCeiling` / `inRollOff` / `inLift` three buckets and percentages),
Fix the meaning of "suppressed x% / shadow y%" in tests instead of hiding it in the render loop: 7 test coverage
(valid curve count, flattening only if upper limit is exceeded, roll-off zone, lift zone, no curves enabled **does not return true-looking 0**,
No samples, 0/negative numbers/non-finite values are ignored) → `hdr_tuning` **191 PASS / 0 FAIL**. 
The caller passes in a resolved curve, so the display peak recalculation and intensity dial are included in the threshold.

**To be implemented (GPU part)**: **GPU detection and readback have been implemented and compiled and verified** (see below), only the "interface" is left.

> **GPU part that has been implemented (2026-10-13 third round)**:
> * `refresh()`: RTV heap **4 → 5**, the 5th descriptor is for the detection target; the target is **64×36, the format follows the swap chain**
>   (so existing present PSO can be reused; only decodes 10-bit HDR10, scRGB half float **skip instead of guess**);
>   READBACK heap for readback buffering (64·36·8 = 18,432 B upper limit).
> * The detection drawing is inserted directly behind the main drawing: the same shader is drawn again, **removing the curve bit (16) and PQ encoding bit (4), and retaining the decoding bit (32)**
>   → Linear value, CPU side `nits = luma(Rec.2020)·80`;The changed status (RTV/viewport/cropping area/root constant) **immediately restore to its original state**.
>   Only sent when curves are enabled and every 15 frames, and `probePending_` It will not be sent again (anti-reentrancy).
> ***Non-blocking readback**:`ring.submitAndSignal()` Note later `ring.lastSignaledValue()`, 
>   next time present if `fence->GetCompletedValue() >= probeFenceValue_` talent `Map`(Normal read, **never wait for GPU**).
> * `close()` Release detection resources;`liveCurveCoverage()` for the engine to read.
>
> **Verified**: GPU integration test `veyra_hdr_output_tuning_gpu_tests` **failures=0** (true rendering and checking DXGI pixels)
> → **The rendering path has not been changed** ✓; the log is visible `coverage probe 64x36 format=24`(R10G10B10A2) Created successfully ✓,
> The SDR format is silent by design ✓;`hdr_tuning` 191 PASS / 0 FAIL ✓. 
>
> **Not yet verified**: Detection drawing and readback **have not yet been actually run** (curves are not enabled in the integration test → `curveFlag=0` → No detection).
> After playing HDR10 in real machine and curve is enabled, the log will appear.
> `[present-probe] coverage aboveCap=… rollOff=… lift=… samples=2304`. 
> **Remaining work**: **Completed** (presenter → `PlayerSnapshot` → bridge `hdrCurveCoverage` → Panel "Real-time Cropping" row).
> The panel displays "Highlight suppressed x% · Roll-off area y% · Dark lifting area z%". When not detected, it displays "Measurement will only be performed during playback and the curve is turned on".
> When highlights are suppressed >5%, the scale is "on the high side".
> **Real machine verification: User confirmed and passed (2026-10-13)** ✓
> 1. "Real-time cropping" wording is normal (shows "untouched/uncapped", no longer naked 0.0%) ✓
> 2. After dragging the "Peak Upper Limit" to 300~400, the "Highlight Suppressed"** becomes non-0** ✓
>    → **The entire measurement link (detection drawing → CopyTextureRegion → PQ EOTF decoding → bucketing) end-to-end confirmation is available** ✓
> 3. After switching the display device, the curve configuration **automatically switches** ✓ (Second echelon "one machine, one configuration" confirmed by actual machine ✓)
>
> During the investigation process, three levels were stepped on (all recorded in this document and submission):
> ① `CopyResource` Texture → Buffer (Illegal in D3D12) → Read back constant 0;
> ② The detection load linear value is clamped at 80 nit by 10-bit UNORM → the highlight bucket is mathematically constant 0;
> ③ The detection RTV only writes slot 4 when it is created, and it will become invalid after the registry is rebuilt (audit discovery).
> Lesson: **Cross-format/cross-value domain changes must be unit tested using standard reference points (such as PQ's 100/1000 nit code value)**,
> Relying solely on "seemingly reasonable" reasoning will lead to mistakes three times in a row.

Detected facts and insertion points:

| Location | status quo | ①What to do |
| --- | --- | --- |
| `VideoPresenter::refresh()` L108 | `hd.NumDescriptors=4`(3 swap chain buffers + 1 compositing target, just full) | Expand to **5**, the 5th one is for detection target |
| `refresh()` L137-154 | synthetic target `compositeTarget_` Creation/building of RTVs can be used as templates | New **64×36 `R16G16B16A16_FLOAT`** Detect Texture + RTV + `READBACK` Heap readback buffer (64·36·8 = 18,432 B) + independent fence |
| render pass(`pass_` / `dims[16]`) | Curve constants are packed in L265-280;`curveFlag` rely `graph.hdrOutput()` | Use the same PresentBlit shader to draw the detection target again, but remove the curve bits (16) and PQ encoding bits (4), and retain the decoding bits (32) → get linear values, CPU side `nits = value·80` |
| Read back timing | off the shelf `readPresentedFrameForTest()` meeting `drainQueue()` Cause pause ✗ | **Not reusable**: Must use independent fence, only in `GetCompletedValue() >= target value` hour `Map`, otherwise skip; send a probe every ~15 frames |
| CPU statistics | none | Calculate histogram for 2304 pixels → "Highlight suppressed %" (exceeds the effective hard upper limit, the upper limit is `hdrEffectivePeakCapNits`) and "Shadow ratio %" (lower than `shadowRangeNits`) |
| penetrate | — | `PlayerSnapshot` Add field → Bridge `hdrCurveCoverage` Properties → A row of small bars + numbers on the panel, refreshed about 2 times/second |

**Key constraint (don’t step on it)**: Detection** must not block the presentation** (this is the original abandonment of reuse) `readPresentedFrameForTest` reasons);
The detection target is for read-only use and does not participate in the final screen; author's version `.orig` Backups must not be altered.

### Follow-up plans for recommended functions (2026-10-14 user decision: give up both items)

* "Refining recommendations using actual measured data" is not done. Reason: The black scene title will make "averaging N seconds before the test" meaningless;
  And MaxFALL is the Maximum Frame-Average Light Level.
  The correct measured comparison quantity is the "maximum value of the frame average" rather than the time average - this was previously written incorrectly in the interface copy.
  Changed to "Brightest Frame Average".
* "Save log calibration threshold" does not work either. Reason (pointed out by the user): The threshold obtained in this way only fits the playlist of the person who kept the log.
  It is not appropriate to send everyone with the version.`hdr-recommend` The log is retained, but the use is changed to **diagnostics**.
* Conclusion: The recommendation threshold should remain a fixed value based on standards and conventions, and let people judge whether it is reasonable based on the reason copy on the interface.

**② Restricted dynamic mode: explicitly not done** (two levels in series with the display's dynamic tone mapping, which has historically been closed for this reason).

### ✅ 2026-10-13 Three enhancements to the HDR brightness curve: one-click recommendation, one set of configurations for one machine, and high-light warning

Users asked "What else can be added to this function? Is it feasible to use one click and dynamic mode as much as possible?" **Conclusion: No dynamic mode**
(See reasons below), instead add three "zero/low-cost fool-proofing" functions.

### Why not do dynamic mode (important, don’t redo it)

Ledger §8 recorded: We have long ago implemented scene-by-scene adaptive brightness (intensity/target peak/response speed/transition time,
Use the existing 64×36 histogram in the picture, no new pass, no readback), **closed**. The reasons are established so far:

1. **Two levels in series with the monitor's own dynamic tone mapping** - both sides are adjusting according to the scene, and there will inevitably be overshoot, lag, and flickering;
2. **Static is precisely the selling point of this feature** ("nothing follows the scene, so the picture can never breathe");
3. In addition, "whole film analysis" has also been done and rejected by the user (one frame needs to be downloaded every 15 frames, 4K ≈16 MB/time, ~64 MB/s,
   It also occupies the decoding thread and only provides one-time file selection suggestions).

If we still want to do it in the future, the only tenable method is **restricted dynamics**: shot by shot (reusing existing scene segments), **only brightening the dark parts**,
Slow time constant + hysteresis + amplitude clip, default off, available for A/B immediate verification.

### Key discovery: Real-time clipping table cannot be done on the hardware decoding path (③ Therefore, the design is changed)

The original plan ③ is to "use the ready-made 256-barrel histogram in the picture to calculate the real-time cropping ratio". **Actual test negative**:

* Histogram is only updated in **CPU path** (RGB/packed/YUY2, NV12/P010 upload, capture)
   (`EnhanceGraph.cpp` two places `analyzeLuma`, one of the requirements `frame->data[0]`, the second requirement `planes[0]`); 
* **D3D12/D3D11 hardware decoding takes the GPU texture branch**, without CPU luma → histogram **is always empty**;
* Evidence: 208.9 MB of real machine logs `[scene]` Behavior **0**,`sceneCutCount` is also 0,
  And there are multiple 4K HEVCs in the log `hw=true` Play.

Therefore, the real-time table requires **a new GPU downsampling + readback** (about 4 times/second;`VideoPresenter::readPresentedFrameForTest`
Prove that the readback mechanism exists, but use a shared presentation loop `drainQueue` Causes pauses, requires independent loop + non-blocking polling).
**Not done in this round**, change to a zero-cost alternative (see ③).

### three realizations

**① Select files by source with one click** (`HdrOutputTuning.h` pure function `recommendHdrTuning`)

Use **container layer** metadata (Master Peak / MaxCLL / MaxFALL) - hardware decoding is also available, zero cost. Criterion order (**order is critical**):

| condition | Select file | Interface reason copy |
| --- | --- | --- |
| No metadata (screen capture/streaming) | No action,`available=false` | The film source does not carry brightness information |
| `MaxFALL/MaxCLL ≤ 0.20` | `darkLift` | The whole film is dark with only a few bright spots. |
| Master peak < 600 nit | `punch` | The master peak value is low (old films/reproduced films) |
| `MaxCLL ≥ 4000` or ratio ≥ 0.45 | `highlightGuard` | Highlights are bright and abundant |
| the remaining | `standard` | Balanced brightness distribution |

> Pitfalls: Initially, the "highlight extreme" was judged before the "low master peak", which resulted in **old films never being able to reach the punch level**
> (The FALL/CLL ratio of low-peak films is naturally high). The order has been changed to Darkfield → Low Peak → Highlight Extreme → Standard,
> And nailed by unit tests.

**② One machine and one set of configuration** (one set each for projector/TV)

* Device identity derived from **EDID `DISPLAY_DEVICEW.DeviceID`**(Changing lines and ports is still stable),
  Returns the GDI device name if it cannot be retrieved (`\\.\DISPLAY1`); are all cheap Win32 calls, not DXGI enumeration.
* Stored with **internal preference key** `hdrProfiles` (`qml-preferences.v1.json`,and `lastWindow` Same mechanism,
  without experience `setPreference` Verification) → **Do not touch archive format**.
* switching logic `syncHdrDisplayProfile()`: When the display device id changes, first save the current curve back to the **old device**,
  Then apply the file of **new device**; directly note the current settings for the device you see for the first time.
* Hook hung on bridge side `impl_->poll()` after(`Impl::poll` Not included `this`, initially inserted in the wrong position causing compilation failure).
* Interface: A row of "N display devices have been remembered" + "Clear Memory" button.

**③ Highlight warning** (replaces real-time cropping table)

Use the source of the film itself `MaxCLL`(If there is no master peak value) Compare with the hard upper limit after the curve takes effect
 (`hdrEffectivePeakCapNits` Go the same way `resolveHdrTuning`, including monitor peak recalculation and intensity dial).
The interface displays "The source is brightest at
**Does not change the screen**, purely read-only.

### Testing and Validation

* `veyra_hdr_tuning_tests`: **133 PASS / 0 FAIL** (original 124, 9 new items: 6 recommendation criteria + 3 hard upper limits)
* `veyra_preset_library_tests` 505/0, `veyra_effect_chain_tests` 315/0, `veyra_repair_contract_tests` 265/0
* `qmllint` **0 error** for 6 custom QML files (warnings are all existing)
* Added interface control objectName:`list-hdrcurve-auto`, `list-hdrcurve-forget`
* **Not done**: Actual testing of real device materials (the user player is running during deployment, see below)

### Deployment and two subsequent corrections (2026-10-13 night)

**Two problems were actually measured during the first round of deployment and have been fixed: **

1. **The interface "Display Device Peak" reports 10000 nit which is a false value** (User screenshot found: peak 10000, full screen 10000, black level 0.000).
   `VideoPresenter.cpp:199` In "Auto" mode, directly clamp the system report value and use it as the real peak → **The default value is written as 1000 nit
   The highlight number is scaled by ×10**, and the hard upper limit of the "highlight protection" setting is enlarged to 10000 nit, making the protection useless**.
   Revised law: **Unreliable reports are simply ignored** - Criterion `Peak ≥ 4000 and black level ≤ 0.001` Treated as an EDID cap rather than a measurement,
   Do not change the baseline at this time (0 = continue to use the default 1000 nit reference), and explain it in the line of copy on the interface
   "The system report is not credible (reported N nit and black level 0.000): calculated based on 1000 nit reference value".
2. **The divide-by-zero crash (0xC0000094) I introduced:`hdrPeakWarning()` inside `cap*100/sourcePeak`, 
   Divide by 0 when the source has no metadata (peak=0) and the curve has a hard upper limit (cap>0) ✗ - QML will evaluate it when it starts,
   So **crash** as soon as it is started (startup verification is caught, exit code 0xC0000094).
   Correction: Divide this arithmetic section into `HdrOutputTuning.h` The ** pure function `hdrPeakWarning(...)`** And add protection,
   The bridge is only for transportation; 4 unit tests are added (including the regression case of "remaining inert when the source has no metadata").
   **Lesson: If the newly added interface attributes have division, they must be pure functions + unit tests, and cannot just rely on qmllint and compilation**.

**Verified and Deployed** (after user closes player):

* Effective exe = **6,167,040 B**(`.p5` same;`.orig` Still the author 2.0.7 of 20,079,104 B ✓)
* `qml\Veyra\ProPage.qml` = Source code version ✓(`qml.orig` Still the author's version ✓)
* Startup verification: **Exit code 0**, no crash, no session corruption, only 2 existing DialogHost prompts,`SetHDRMetaData` 0 times
* test:`veyra_hdr_tuning_tests` **137 PASS / 0 FAIL** (including 4 early warning tests)

### Deployment status

**Done** (see above). Switching collection still only exe + 6 QML files, author version `.orig` / `qml.orig` Not moved ✓.

### Three Realizations (First Edition Record)

### ✅ 2026-10-13 Upgraded to upstream v2.0.7: 3 conflicts, archive format upgraded but backward compatible, test stack overflow fixed

The author released **v2.0.7** (tag `v2.0.7` = `5975fa0`; `origin/main` Only 1 more document submission than that).
Relative to v2.0.6: **120 commits, 284 files**, themes **VFG Optimization**, **Blackmagic/DeckLink capture**,
**Playlist**, AMD NR/FSR, and tons of new tests (`veyra_decklink_tests`, `veyra_playlist_*` wait).

> The user downloads the author's self-test package `Veyra-2.0.7-test-r2-NVIDIA-win64-portable`. **Checked by byte:**
> 10 pcs in package `qml/Veyra/*.qml` After normalizing newlines with tag `v2.0.7` **Exactly the same** → The test package is
> The build products of v2.0.7 tag can be merged by tag with confidence.

### This round’s practices and results

* Fallback point tag **`before-2.0.7-custom` = `2615c79`**; merge commit `8301f29`, subsequently `ab9cde2` It's a stack fix.
* **Intersection 12 files** (2.0.6 only 4):`CMakeLists.txt`, `i18n/catalog.json`, 
  `include/veyra/pipeline/FramePacket.h`, `qml/Veyra/{DialogHost,HomePage,ProPage,SettingsPage}.qml`, 
  `shaders/YuvToLinearRgb.hlsl`, `src/engine/{EngineController,VideoPresenter}.cpp`, 
  `src/pipeline/EnhanceGraph.cpp`, `tests/unit/RepairContractTests.cpp`. 
* **3 conflicts**, all resolved to "keep both sides":
  1. `FramePacket.h`: our `DolbyVisionP5 dolbyVisionP5` + upstream `bool fullRangeChroma`
     (Elgato is not the "limited luma + full chroma" of the MK.2 capture card).
  2. `EnhanceGraph.cpp`:constant array **while** retaining our `+kDolbyVisionP5ConstantCount`
     and upstream `resolved.fullRangeChroma?2.0f` range expression.
  3. `i18n/catalog.json`(16 conflict blocks): **Based on the 2245 lines of upstream v2.0.7, supplemented by our unique 19 lines = 2264 lines**
     (criteria according to `zh` The string itself, ** cannot be pressed `(zh,src)`**--Upstream will adjust `src` field, resulting in a large number of false positives).
     Some of our 19 entries are dead strings left over from the removed HDR metadata feature, harmlessly left in the translation table.
* **Unchanged in upstream 2.0.7** `VideoPresenter.cpp` of `applyHdrMetadata` Function body → our no-op (remove HDR metadata)
  **Zero conflict survival** ✓;`VSwitch.qml` / `VSlider.qml` Upstream has not changed ✓ either.

### ⚠️ Upgraded archive format (new situation in this round)

Upstream upgraded both formats: **Default library 11 → 12** (new extension `.dlss-sr`), **chain session 6 → 7**.
But the **reader is backward compatible with 4~6** (`if(data.starts_with("VEYRA_CHAIN_SESSION 6")…)`, the verification is relaxed to `version <= 7`), 
Therefore, the old data directory can continue to be used, and there is no need to clear the data directory in this round (different from the 2.0.5 time).
Actual measurement: used `runtime_local\user-data-2.0.0-p5` Start, log `damage` / `[ui-session]` All are **0 items** ✓.

### ⚠️ Fixed a stack overflow exposed after merging (a problem in upstream testing)

`veyra_repair_contract_tests` After v2.0.7 `0xC00000FD`(STATUS_STACK_OVERFLOW) exit,
The breaking point is `explicit consumer motion choice wins` after. Diagnostic process and conclusion:

* Use first `setvbuf(stdout,nullptr,_IONBF,0)` Make the output **unbuffered** to locate the real crash location
  (The last line in the default buffer is **false**, which is misleading);
* use `editbin /STACK:16777216` After temporarily increasing the stack, **265 items are all green** → Confirmed that the default 1 MiB stack is not enough, **not a logical error**;
* Actual measured size:`EnhancementSettings=7832 B`, `FramePacket=312 B`, `FrameBatch=568 B`, 
  **Newly added to this warehouse `DolbyVisionP5` Only 112 B, which is not the main reason**; in 2.0.6, the package can be run within 1 MiB,
  2.The test of 0.7 goes out of bounds after the structure grows.
* The revised law copies the existing practices of similar tests upstream:`target_link_options(veyra_repair_contract_tests PRIVATE /STACK:33554432)`
  (The upstream has given `live_presentation` 8 MiB, `preset_library`/`hdr_tuning` 32 MiB each).

### ⚠️ The two "long-term existing failures" are actually **state-related non-idempotent tests**

`preset_library` of `DLSS presets: save original K library` and `hdr_tuning` of
`persist: save existing v10 Flow entry` Long remembered as an "existing failure". This round found out:

* They write files to ** fixed `%TEMP%` Directory ** and ** not cleaned ** --
  `%TEMP%\veyra-preset-library-tests`, `%TEMP%\pr19-hdr-persistence`. 
* Actual measurement: after cleaning** first pass 505 PASS / 0 FAIL, 124 PASS / 0 FAIL all green**;
  **Run the same directory a second time and each will fail 1 item**. → This is an idempotence problem of testing itself and has nothing to do with merging.
* **Delete these two temporary directories before running these two packages in the future**, otherwise false failures will be regarded as regressions.

### Test results (all cleaning `%TEMP%` after)

| Kit | result |
| --- | --- |
| `veyra_preset_library_tests` | **505 PASS / 0 FAIL** |
| `veyra_hdr_tuning_tests` | **124 PASS / 0 FAIL** (The original "existing failure" is actually the idempotent problem above) |
| `veyra_effect_chain_tests` | 315 / 0 |
| `veyra_repair_contract_tests` | **265 checks / 0 failures** (after stacking) |
| `veyra_vfg_settings_tests` | **683 checks, 0 failures** |
| `veyra_capture_color_tests` | 270 PASS, `failures=0` |
| `veyra_capture_format_selection_tests` | `failures=0` |
| `veyra_lmxxf_nr_tests` | 62 checks / 0 failures |
| `veyra_ui_i18n_tests` | 0 failures (verify that our manually merged catalog is valid) |

⚠️ **Running posture (accumulation, don’t step on it again)**:
1. `veyra_vfg_settings_tests` An absolute directory that **does not exist** must be passed (if it already exists, `create_directories` Return false → exit 2 and **no output**).
2. `veyra_lmxxf_nr_tests` Must be run **in the build directory** (it uses `absolute("lmxxf-test-runtime")` Press cwd to find the fake runtime DLL).
3. Before running `deps\ffmpeg\...\bin` add `PATH`; `veyra_ui_i18n_tests` **Qt bin** and **program directory** are also required.
4. `preset_library` / `hdr_tuning` Clear beforehand `%TEMP%\veyra-preset-library-tests`, `%TEMP%\pr19-hdr-persistence`. 

### deploy

* The new package overwrites the current program directory (`robocopy /E`,**exclude `logs`**,reserve `runtime_local\` down
  `user-data-2.0.0-p5` / `-author` data directory).
* Switch collection (measured by difference tool):`veyra_qml_ui.exe`(Author 20079104 B / Customized 6154752 B),
  `shaders\YuvToLinearRgb.dxil`(Author 18204 / Customized 20596), **6 interface files**
   (`DialogHost`/`HomePage`/`ProPage`/`SettingsPage`/`VSlider`/`VSwitch`). 
  The number of shader comparisons increased from 44 to **48** (4 new VFG/Flow related shaders were added upstream), and the number of interface files increased from 58 to **59**;
  `shaders\PresentBlit_ps.dxil` Still **byte for byte** identical to the author's version, no need to switch.
* Rename program directory `Veyra-2.0.6-…` → **`Veyra-2.0.7-NVIDIA-win64-portable`**, the hash before and after the name change is consistent ✓.
* Start verification (only one time): exit code 0, only 2 existing `DialogHost.qml` Tip (the line number changes to 603/1046 due to the addition of lines upstream),
  `SetHDRMetaData` **0 times** ✓.
* **Not done**: Real material playback check (there is still no test clip on this unit).

### Preserved customizations (still not available in upstream 2.0.7)

1. Dolby Vision Profile 5 conversion (author continues to hold off on PR #13)
2. HDR metadata prompt function **removed** (upstream still retains this function; issue #28 has no response yet)
3. `VSwitch` Controlled fix (upstream still uses click-to-assign; issue #29 has no response yet)
4. Home page "Clear" recent list button,`VSlider` of `keyStepValue`
5. Dual version switching tool `tools/veyra-switch/` with this documentation/build instructions

### ✅ 2026-10-07 Upgraded to upstream v2.0.6: zero-conflict merge, still 25 files customized

The author released **v2.0.6** (tag `v2.0.6` = `e68c0c8`). Relative to v2.0.5: **9 commits, 86 files, +4016 lines**,
Topics are **VFG (video frame interpolation) diagnostics and optimization**, **Blackmagic capture support**, AMD NR/FSR plans, and a whole bunch more
`scripts/acceptance/` Acceptance script.

### Two external issues (issued on 2026-10-07)

1. **[#28] HDR metadata hint causes stutter **-- `IDXGISwapChain4::SetHDRMetaData` (`applyHdrMetadata` (called in two places)
   When taking effect, any overlay element (hover prompt) on the interface will cause the video to freeze together with the system mouse cursor; 60Hz projector reappears,
   The 120Hz OLED TV has no sense (two different devices, "refresh rate" and "panel processing pipeline" are not separated, as stated in the issue).
   Attached are 4 sets of A/B comparisons, frame-by-frame data (present median 0.37 ms, 0 frame super 16.7 ms, call itself 0~1 µs),
   Microsoft officially abandoned the original text and pointed out that **default `metaOn=true` It will be forced to open it** this inducement.
   The solution for this warehouse is to **completely remove this function** (see next article).
2. **[#29] VSwitch controlled** - imperative assignment on click `sw.checked = !sw.checked` will **destroy the parent's declarative binding**,
   As a result, "After manually dialing it once, when selecting the preset, the small print shows that it is enabled, but the switch is still off." This warehouse has been repaired
    (`VSwitch.qml` Change to signal only + `DialogHost.qml` The only local checkbox write-back + regression use case
   `test_switch_follows_external_model_change`), and can be directly `git apply` The two patches are posted in the issue body.

**In both cases, only issues were mentioned, not PRs** - Reason: fork `georgeg911/Veyra-NRVideo` There is **no** `.github/workflows`, 
The author's repository has `star-history.yml`;based on author `main` The branch created will bring this file into the fork, and GitHub will
"OAuth token is missing `workflow` Permission "Push denied.

* If you want to submit a PR in the future: run it first `gh auth refresh -s workflow`(gh in `<Local Notes>\gh\bin\gh.exe`), 
  Just push the branch again. **PR branch prepared but not pushed**: branch `fix/vswitch-controlled`, baseline `origin/main` (`96a7c8d`), 
  submit `23050d1`, changed 3 files +37/-5,`qmllint` 0 errors; patch file `<Local Notes>\vswitch.patch`. 
* 46 places upstream `VSwitch` Usage points audited: 45 are "binding + `onToggled`"(controlled writing, no need to change),
  1 place is `DialogHost.qml` The purely local checkbox (`preset-save-default`, needs to be written back);
  `Main.qml` The motion probe is directly assigned by the code** `probeSwitch.item.checked`, not affected.

### This round’s practices and results

* Fallback point tag **`before-2.0.6-custom` = `dec90f6`**; merge commit `c9b41f3` (`Merge tag 'v2.0.6' into custom`). 
* **Zero Conflicts**: Only **4 files** intersect with our customizations (`CMakeLists.txt`, `qml/Veyra/DialogHost.qml`, 
  `src/engine/EngineController.cpp`, `src/pipeline/EnhanceGraph.cpp`), and all are automatically merged successfully.
  Item by item review, the increment is not lost: 7 P5 probe targets, 1 VSwitch writeback, 1 Chinese string, and 4 EnhanceGraph P5.
* **Two key files have not been moved upstream** → Our customization survives with zero conflicts:
  * `src/engine/VideoPresenter.cpp` (`applyHdrMetadata` No operation; confirm `SetHDRMetaData(` 0 places)
  * `qml/Veyra/ProPage.qml` / `SettingsPage.qml`(HDR metadata interface has been deleted)
  * `qml/Veyra/VSwitch.qml`(Controlled restoration)
* Upstream 2.0.6 **still comes with HDR metadata functionality** (`SetHDRMetaData` 3 places, interface "HDR metadata" 2 places),
  Therefore, "remove it" will continue to be a unique customization of this warehouse. If the author also deletes it in the future, the conflict will naturally disappear.
* **Chain session version is still 6**(`PresetLibrary.cpp` 2.0.6 (unchanged) → **No need to clear data directory**, different from 2.0.5.

### Test (all green; remember the running postures of the two kits)

| Kit | result |
| --- | --- |
| `veyra_preset_library_tests` | 482 PASS / 0 FAIL |
| `veyra_hdr_tuning_tests` | 123 PASS / 1 FAIL (both:`persist: save existing v10 Flow entry`, has nothing to do with changes in this warehouse) |
| `veyra_effect_chain_tests` | 264 PASS / 0 FAIL |
| `veyra_repair_contract_tests` | 264 PASS / 0 FAIL |
| `veyra_vfg_settings_tests` | **331 checks, 0 failures** |
| `veyra_capture_color_tests` / `veyra_capture_format_selection_tests` | failures=0 |
| `veyra_lmxxf_nr_tests` | 0 FAIL |

⚠️ **Three pitfalls you should avoid stepping on next time**:

1. `veyra_vfg_settings_tests` An absolute directory that does not exist must be passed (`create_directories` Return to existing directory
   false → direct `return 2`, and **no output**, it is easy to misjudge it as a crash).
2. `veyra_lmxxf_nr_tests` Must be run from the build directory - it uses
   `std::filesystem::absolute("lmxxf-test-runtime")` Find fake runtime DLL by **current working directory**,
   When running elsewhere, 5 FAILs ("old function table negotiated", etc.) will be reported. In fact, the DLL cannot be found.
3. Before running the test `deps\ffmpeg\ffmpeg-n9.0.1-11-ge47273f4d9-win64-lgpl-shared-9.0\bin` add `PATH`, 
   otherwise `repair_contract` / `capture_color` Will `0xC0000135`(STATUS_DLL_NOT_FOUND) Exit.

### deploy

* The new package overwrites the current program directory (`robocopy /E`,**exclude `logs`**,reserve `runtime_local\` down
  `user-data-2.0.0-p5` / `-author` data directory).
* Switch collection (measured by difference tool):`veyra_qml_ui.exe`, `shaders\YuvToLinearRgb.dxil`, 
  **6 interface files**(`DialogHost` / `HomePage` / `ProPage` / `SettingsPage` / `VSlider` / `VSwitch`). 
  `shaders\PresentBlit_ps.dxil` Still **byte for byte** identical to the author's version** (7448 B), no need to switch.
* Rename program directory `Veyra-2.0.5-…` → **`Veyra-2.0.6-NVIDIA-win64-portable`**, the hashes before and after the name change are consistent.
* The switch description is regenerated by the tool into `NVIDIA 2.0.6`. 
* Start verification (only one time): exit code 0, only 2 existing `DialogHost.qml` Tip (the line number changed from 528/971 due to the addition of lines upstream)
  becomes 554/997),`SetHDRMetaData` **0 times**.
* **Not done**: Real material playback check - the local test clips have been deleted during the earlier cleanup. If necessary, please provide the HDR10 source.

### ✅ 2026-10-07 Upgraded to upstream v2.0.5: HDR is implemented in upstream instead, and the customization of this warehouse is reduced to 19 files

The author released **v2.0.5** (tag `v2.0.5` = `4957672552`), which **already contains the static HDR output tuning of this repository**
(Original PR #19, the author made an adaptation: the HDR10 output is changed to first decoding PQ to linear nits, mapping and then encoding PQ;
i18n is merged according to (zh, ctx); metadata life cycle reinforcement).

### This round of practice (consistent with the "bifurcation" conclusion of the previous section)

* **The 26 files that have been modified by both parties will all be taken from the upstream v2.0.5**, including those that are "automatically merged" successfully - otherwise they will be
  This repository is merged with two sets of HDR fields from upstream.
* **Remove the HDR set from this repository**: The default library version number is `tuning?12 + .vfg` back upstream `tuning?11 + .hdr-output`; 
  `PresetLibrary.cpp` Now **exactly** the same as upstream.
* **4 files based on upstream, accurately filling in our increments**:`CMakeLists.txt`(P5 probe target),
  `src/pipeline/EnhanceGraph.cpp`(4 places on P5),`tests/unit/RepairContractTests.cpp`(P5 contract test),
  `i18n/catalog.json`(Upstream 2049 + our exclusive 29 = 2078 items, press (zh,src) to remove duplicates).
* Fallback point: tag `before-2.0.5-custom` previous `a34e792`(After merging, it will be `a3b5e6f`). 

### Preserved customizations (none in upstream 2.0.5)

1. Dolby Vision Profile 5 conversion (**No upstream yet; the author continues to hold off on PR #13** in the 2.0.5 integration plan)
2. Home page "Clear" recent list button (`qml/Veyra/HomePage.qml`)
3. `VSlider` of `keyStepValue`(The integer parameter direction keys can be adjusted one by one)
4. Dual version switching tool `tools/veyra-switch/` with this documentation/build instructions

### An easy trap (caught in security inspection)

`clearRecent` It seems to be the "homepage clearing" of this repository, but in fact the QmlPlayerBridge of the upstream v2.0.4/v2.0.5 already has it**.
Independent changes to this repository are only made in `HomePage.qml`. The criterion for determining "whether a file contains our unique content" must be
**"We have it, upstream 2.0.5 does not"**, otherwise the upstream stuff will be misjudged as ours.

### result

* Remaining customization: **19 files** (relative to v2.0.5); only exe,`YuvToLinearRgb.dxil`, 
  as well as `qml/Veyra/` Next 2 files. **`PresentBlit_ps.dxil` No more switching**--
  Our build output is byte-for-byte identical to the author's version (7448 B).
* The compilation passed once; all five unit tests were green (repair_contract increased from 252 to **264** items,
  Because the cross-vendor FG use cases added upstream coexist with our P5 contract testing).
* The old chain session is v9, and the upper limit of the session version of upstream 2.0.5 is **6** → After the upgrade, the old data directory must be cleared**,
  Otherwise, the new version will be judged as damaged and the message "Mode session is damaged and overwriting of the original file has been refused" will appear. cleared `-p5` and `-author` Two directories.
* because `PresetLibrary.cpp` Already consistent with upstream, **the storage format of the two versions is now the same**,
  Separating the data directory is only a safety measure from now on (if you want to share settings, you can remove the `--data-dir`). 

### 2026-10-07 Hover stutter qualitative: Interaction with HDR metadata prompts (and changing the default forced on)

**Symptoms (XGIMI 60 Hz projection)**: When the mouse passes over the play bar icon (playback speed/subtitles/audio track/full screen), the video and
**The system mouse cursor gets stuck together**; disappears after turning off "HDR Metadata"; cannot be felt on LG 42 C4 (120 Hz).

**A/B comparison done by users themselves (conclusive)**:

| Prompt pop-up window | HDR metadata | result |
| --- | --- | --- |
| show | open | Card |
| show | close | Not stuck |
| `VEYRA_TEST_NO_TOOLTIP=1` inhibition | open | Not stuck |
| inhibition | close | Not stuck |

That is, **only if both exist at the same time**, it is an interactive effect.

**Exclude all on the application side (actual measurement frame by frame)**:
* `SetHDRMetaData` The call takes **0~1 µs**;`refresh()` 8~11 µs; 
* 47 SEND/CLEAR/REFRESH/SINK events, **none** sandwiched a >60 ms frame interval (11~45 ms, normal);
* The median time of present single frame is 0.37 ms, **0 frame** >16.7 ms;
* The median frame interval is 42.0 ms, p99 44.0 ms (nominal 41.7 ms at 24 fps), and there are only 2 large intervals in the entire segment, both at the seek moment;
* The prompt is still stuck after changing from "independent top-level window" to local rendering within the window (probe confirms same window).

**Conclusion**: The stuck point is after the application is submitted** (DWM synthesis / display-projector processing pipeline) - the application cannot let the system
The cursor is stuck, and the cursor is indeed stuck, which illustrates this point. The only leverage on the application side is the static metadata hint itself.

**Change (this repository)**: The metadata prompt is no longer forced to be turned on by default. By default, all six files are originally `metaOn=true`,then
"Select a preset" is equivalent to "start carding". Now `applyHdrTuningPreset` use `hdrPresetMetadata()` retain user
For switch selection, the default is only responsible for the curve and brightness benchmark;`hdrPresetMatches` Change to ignore the switch position (otherwise after selecting the gear
The interface cannot highlight the current file).`hdrMetadata.enabled` Only control that one time `SetHDRMetaData`,**does not change the output
Format or color space**, so turning it off does not lose image quality (curves still work as usual).

**Pending**: The pause of 60 Hz display device under "Metadata Prompt + Interface Overlay" cannot be eliminated from the application side;
Users can turn off Dynamic Tone Mapping/Motion Compensation on the projector for further confirmation, or manually turn on the prompt if needed
(e.g. on LG C4 at 120 Hz).

### 2026-10-07 Final resolution: Completely remove the HDR metadata prompt function

Perform as required ("Remove completely, only modify the P5 version, and touch the author's original version as little as possible"):

* `VideoPresenter::applyHdrMetadata` Changed to **no operation** (signature and call point are unchanged, changes are limited to the function body)--
  no longer called `SetHDRMetaData`. For the reason, please see the comments in the function and the qualitative entry of 2026-10-07: This API has been removed by Microsoft
  Explicitly deprecated (not guaranteed to be delivered to monitors, handled inconsistently across monitors), and on a 60 Hz display device as long as it is
  In the effective state, any overlay element (hover prompt) on the interface will cause the entire desktop (video and system cursor) to miss frames.
* interface:`ProPage.qml` and `SettingsPage.qml` The "HDR Metadata" switch and three parameters (Master Peak /
  MaxCLL/MaxFALL) is deleted in its entirety.
* Structure, serialization format (`.hdr-output` v6 / Default library v11) and bridge properties **are never moved** to avoid breakage
  Archive and preset library compatibility; preset tables `metaOn` The field is retained but has no effect.
* All instrumentation and scripts temporarily added to fix this problem have been cleared:`VideoPresenter.cpp`, `apps/veyra-qml/main.cpp`
  Restore to the author's original version (`754af6d`), and delete PresentMon and each diagnostic script/CSV in the program directory.

Retained: HDR brightness curve (curve and HDR10 PQ output are completely unaffected), VSwitch controlled restoration,
Original customizations in the list (HomePage clear button, VSlider keyStepValue).

## ⚠️ PR #19/#20 (2026-10-06) has been merged upstream, and the HDR implementation has been forked - must read before upgrading

The author merged PR #19 (HDR static tuning) and #20 (MSVC build adaptation) at **2026-10-06 15:03 UTC `main`**. 
Merge commit:`2e3d239794` (#20), `357c13679c`(#19), followed by `578d63c3a0` is the closing document submission.
**He did not write a comment, but adapted first and then merged** (Merge submission title: *Merge PR #19: adapt static HDR output tuning
to current NR/Flow contracts*) and write the process into `docs/PR19_PR20_INTEGRATION_PLAN_2026-10-06.md`. 

### What did the author change when adapting (it will affect us)

1. **Conflicts in 3 places** (catalog / PresetLibrary / VideoPresenter), resolve them one by one according to "Mainline NR/Flow format priority".
2. **HDR10 domain processing was rewritten**: He judged that "the HDR10 image output is already encoded PQ BT.2020, and the original PR is treated as linear scRGB",
   Changed to "Only when tuning, decode PQ to linear nits → map by brightness → maintain signed RGB ratio → re-encode PQ;
   scRGB is processed directly in the linear domain". **This item needs to be reviewed on our own fork** (see below).
3. **i18n Press (zh, ctx) to merge and merge**: Our merge missed the ctx of off/play, causing "close" to be translated into Close.
4. metadata: Clear according to source epoch / SDR / close, keep the optional source field in the same epoch, verify MaxFALL ≤ MaxCLL,
   If the frequency limit fails and the HRESULT is recorded, resize and resend.
5. Added 6 new acceptance scripts `scripts/acceptance/pr19-pr20-*.py`, and ran a very complete set of verifications
   (HDR 124 items, preset 482 items, GPU 23 items, 7 examples of AMD identity, true sub-process dual-layer NR+HEVC,
   The four UI exports are 60 frames each, seven-level HDR UI + true process restart recovery, etc.).

### The two sets of implementations have been forked (you must choose one of the two when upgrading, you cannot simply merge)

| project | Upstream main (after author adaptation) | This warehouse custom |
| --- | --- | --- |
| Default library version number | **11** | **12** |
| extension | **`.hdr-output`** | **`.vfg`** |
| read call | `readRendering(in,g,version>=7,version>=11)` | `readRendering(in,g,version>=7,false,false,version>=12,version>=12)` |
| HDR10 domain processing | PQ decode → linear nits → map → reencode PQ | Online linear nits domain (original implementation) |

**So the correct approach when upgrading next time (as long as the upstream is ≥ this merge) is: **

1. **The entire HDR curve/metadata/seven-speed preset is implemented in the upstream**, delete our set (otherwise two sets of curve codes and two version number schemes coexist);
2. **Only keep things that are unique to this repository and not available upstream**: Dolby Vision Profile 5 conversion (PR #13 is still on hold by the author),
   Home page clearing (PR #15 no reply), dual version switching mechanism and `tools/veyra-switch/`; 
3. The upstream version number returns to **11 + `.hdr-output`**, we no longer occupy 12; after the upgrade **Existing archives of users need to be migrated**
   (Our v12 archive cannot be read upstream, and vice versa) - Or follow the approach that the user has agreed to, set it to not migrate or reconfigure it.

### network attention

2026-10-06 Actual measurement of local **git access github.com timeout** (`Failed to connect to github.com:443`), 
`git fetch` Cannot get the upstream main; only `gh` The API channel is available (`gh pr view` / `gh api` normal).
Before pulling the new version of the source code upstream, first confirm that the network can access github.com.

### Other PR status

* **#13 (Dolby P5)**: The author gave 3 points of static review on 10-03, and we responded with fixes and evidence on the same day; there has been no new reply from the author since then.
  He clearly wrote in the integration plan that "existing PR13/14 will continue to be suspended" → **He took the initiative to suspend it, not ignored**.
* **#15 (Home page cleared)**: No reply, still OPEN.
* **#14**: We closed on our own (two chunks were dropped, the HDR part was changed to #19).

### Standard process for upgrading to the new upstream version (specified on 2026-10-06 and must be implemented accordingly)

When it comes to "the author has published a new edition, please update it", follow the steps below, **do not do more or do less**:

1. **No new directory**. Always in the current program directory (`<old project directory>\Veyra-<current version>-NVIDIA-win64-portable`) **Updated in place**.
   The user may have already downloaded the new package (e.g. `...\Veyra-2.0.x-NVIDIA-win64-portable.zip`), 
   Just unzip it directly and overwrite it into the current directory. Do not unzip it into a parallel new directory.
2. **Author's full version = direct coverage** (do not engage in complicated processes):
   * Overwrite the current directory with the new package (keep `runtime_local\`, where the FSR/XeSS runtime is available);
   * Do not manually back up one by one after overwriting - leave it to the tool in step 4 below to generate unified `.orig`. 
3. **Customized version = Re-upgrade and compile normally according to the new version**:
   `git fetch origin --tags` → `git merge v<new version>` arrive `custom` → Resolve conflicts → Compile → Run unit tests.
4. **Switch script = Generate with differences, do not copy the previous version** (Explicit request):

       python tools/veyra-switch/make_switch.py --package <program directory> --build <build directory> --repo <Source code warehouse> --apply

   It **recursively** compares three sets of products - `veyra_qml_ui.exe`, `shaders\**\*.dxil`(Including `shaders\dis\`
   Subdirectories, 44 in total: top 25 + dis 19),`qml\Veyra\**` -- **Only include truly different files into the switching set**,
   and then generate `.orig` / `.p5` backup, two copies `.cmd` and `Version switching instructions.txt`, and finally set the effective version to the customized version.
   Prerequisite: The program directory must be in the **author's original** state (just overwritten by the new version) before running.
   ⚠️ The old script only handles the top 2 shaders,`shaders\dis\` 19 of them were never included in the switch; 2.0.4 just happened to
   The problem is not exposed if the bytes are consistent (same source code + same compiler = deterministic output). Therefore, it must be measured and compared every time, and cannot be assumed.
5. **Conveniently change the program directory to the new version number** - This is part of the upgrade process and **does not require the user to mention it separately**:
   `Veyra-<new version>-NVIDIA-win64-portable`. Use hashes to check the effective file before and after the name change.
   Avoid problems along the way leaving inconsistencies. The user has confirmed that he agrees to the name change; inconsistency between the directory name and the version number will cause confusion.
   (Author’s own `GPU-PACKAGE.txt` The title always says the old version number, which is a negative example).
6. **Simplified verification** (clearly too slow):
   * Compile + run unit tests (fast);
   * File checking using hash/size (fast, no program startup);
   * **Only start the program once** to check the real material function. Do not start it again and wait for every verification step.
7. Conflict handling and pitfalls are written in this document.

> **2026-10-04 Migration**: working root from `<old project directory>` move to `<old project directory>`, the deployment target is changed to the author's NVIDIA package
> `<Old project directory>\Veyra-2.0.4-NVIDIA-win64-portable`(The baseline is still upstream v2.0.3/ `f82f649`, the same submission as this package).
> The build directory is `build-nv`, and newly opened DLSS SR / DLSS FG / NVOF.
> **2026-10-06 Upgrade to upstream v2.0.4**: The author released 2.0.4 (tag `v2.0.4`), **146 commits** compared to 2.0.3. by `git merge v2.0.4` merge into `custom`, conflicts with 5 files (i18n/catalog.json, EngineController.cpp, PresetLibrary.cpp, VideoPresenter.cpp, EffectChainTests.cpp), all resolved.
> Fallback point: tag `before-2.0.4-custom`(Complete state before merger).
> 
> ** Pitfalls encountered during merging (important, must read next time you upgrade) **: The ** version number of the default library is occupied by both sides** at the same time. Upstream 2.0.4 
> 8/9/10 was assigned to NR correction / correctionExtended / flow, and this repository used 10/11 for HDR tuning in the early stage.
> 8/9 for deleted scene-by-scene brightness management. After git automatically merges, use 10 for writing and 12 for reading, resulting in the written archive itself.
> Can’t read it back (`save()` self-test `parse` reject),`veyra_preset_library_tests` There are 20+ failures.
> Correction: The HDR tuning** of this warehouse is changed to version 12**, and the following four points must be consistent-- 
> (1) `serialize()` version calculation `tuning?12`;(2) **write** judgment of default library tuning `writeRendering(...,version>=12)`; 
> (3) **read** parameters of the default library tuning `tuning/tuningPlus = version>=12`(also no longer read extended);
> (4) The extension rules only add **7 and 12** `.vfg`(Returned to the upstream on 8/9/10, adding it will make the test unable to read based on the base path).
> The format of the chain session is the engine's own (vfg=5 / extended=6,7 / tuning=8 / tuningPlus=9, upper limit 9), which has nothing to do with the preset library and has not been changed.
> 
> **Deployment directory renamed**:`Veyra-2.0.3-NVIDIA-win64-portable` → `Veyra-2.0.4-NVIDIA-win64-portable`
> (The name was changed after upgrading the 2.0.4 content in place, and the second program directory is no longer retained). For switching scripts `%~dp0` Relative paths are not affected by name changes.
> 
> **Toggle Script Enhancements**: two `.cmd` "Running preflight" has been added (`tasklist` Detection `veyra_qml_ui.exe`). 
> Cause: The program will fail to replace the exe when it is running, and the script will go halfway (the exe has not been changed, the shader/interface has been changed), leaving an installation with **inconsistent versions**.
> and `pause` Will hang in a hidden window. Now it detects that the program is running and exits before touching any files.
> 
> Verification: Five unit tests are all green (preset_library/hdr_tuning/effect_chain/repair_contract 252/vfg_settings 331);
> Real machine playback 4K HDR10 material output `PQ-BT2020-RGB10`, metadata sending `masteringPeak=1000 maxCLL=9978`. 
> old `runtime_local\user-data-2.0.0` Clear as required (return to default settings).
> 
> **2026-10-06 Fix: The two versions must each use their own data directories** (Report: Pop-up after switching to the author version
> "The current modification has not been saved: the mode session is corrupted and overwriting of the original file has been refused").
> 
> Reason: This warehouse has extended fields for **chain session** (mode session) and occupies version 8/9 (HDR tuning),
> The data directory is the only root of all user states (chain session/UI session/interface preference/default library/last-applied).
> Common to both versions `runtime_local\user-data-2.0.0` Time: Customized version written `chain-session.v1.vfg`(Version 9,
> (more HDR tuning fields than upstream), author version `ChainSessionStore::decode` Don’t recognize these fields, the fields are misplaced →
> The parsing failed → the file was determined to be damaged → according to its security policy **deny overwriting**, so the prompt (log label `[ui-session]`, 
> Message text comes from `src/engine/PresetLibrary.cpp` of `ChainSessionStore::save()`). 
> Medium `ChainSessionStore::load()` Will give priority to `.vfg` Variations, so the author's version will definitely read the one we wrote.
> 
> Modification (**Only change the script, not the code**):`tools/veyra-switch/make_switch.py` Two copies are generated `.cmd` Bring each
> `--data-dir`, completely isolate the state:
> 
>     Customized version runtime_local\user-data-2.0.0-p5
>     Author version runtime_local\user-data-2.0.0-author
> 
> The price is that the settings of the two versions are independent - but the format is different, and they are not interoperable.
> **Be sure to start with these two.cmd**; double-click directly `veyra_qml_ui.exe` Will fall back to the shared default directory and may be triggered again.
> 
> Actual measurement: This prompt appeared 57 times in the author's version log before the repair; after the repair, this prompt occurred 0 times in the author's version and was self-built. `-author` Catalog, customized version 0 times.
> 
## Old ledger fragment (CUSTOM LEDGER, has been merged into local work notes, the original text is retained here)

> This document is a unique ledger customized for personal use. `custom` Branches are maintained together.
> The upstream author does not use this file; when merging new upstream versions in the future, this file + git submission history will be used as the basis for transplantation and customization.
> Workspace:`<old project directory>\Veyra-NRVideo`;Installation/test directory:`<Old project directory>\Veyra-2.0.4-NVIDIA-win64-portable`(Renamed with the 2.0.3 upgrade on 2026-10-04);
> Build directory:`<old project directory>\build-nv`(Ninja, points to the source code of this directory; from `<old project directory>` Copied old `build\`
> The old path is recorded in the cache and cannot be reused directly).
> Toolchain: VS2022 Community (MSVC 14.44, including CMake/Ninja); Qt 6.8.3 MSVC2022_64 in `D:\Program Files\Qt\6.8.3\msvc2022_64`; Python 3.14; git. 


---

## 2. Early structure (numbered by theme, kept as it is)

### 1. Baseline and branch models

- **Upstream repository**: https://github.com/Likely7/Veyra-NRVideo (remote name `origin`, read-only reference, not pushed)
- **gold baseline (local tag `gold`)**: current=upstream `v2.0.2`(commit 0dafc57).
  - **2026-10-04: `custom` Merged upstream `v2.0.3` (tag `v2.0.3` = 354b1c6) and the deployment is completed;
    `gold` It has not been moved yet** according to the rules. Wait for my clear instructions before moving again. `git tag -f gold`. 
  - Next time you transplant, please `--onto` Refers to the new version of the tag by then (do not use it again `gold`, which is one version behind).
  - Meaning: "Verified normal use" rollback point.
  - **Rule: Only move if I explicitly say "update to gold" `gold` Label, unauthorized advancement is prohibited. **
- **Working branch `custom`**:based on `gold`, all personal changes are in this branch, **one submission per function**, the submission information starts with [Customization] and clearly states what was changed and why.
- `main`: Tracking upstream, only used for `git fetch` Compare it later and don’t change anything directly on it.

### 2. Deliver feasibility map (important)

### No compilation required - files can be modified directly and overwritten into the installation directory to take effect
| Path (the warehouse/installation directory is the same) | content | Installation location |
| --- | --- | --- |
| `qml/Veyra/*.qml`, `qml/Veyra/*.js` | All interfaces, layouts, interactions, and Chinese copywriting in QML | `<Installation directory>/qml/Veyra/` |

> QML consists of `engine.loadFromModule("Veyra","Main")` from exe `qml/` Plain text loading (qt.conf: QmlImports=qml),
> External files take priority, so there is no need to recompile when changing qml. Installation directory verified `qml/Veyra/` There are 54 clear text files.

### Requires compilation - changes are eventually linked into `veyra_qml_ui.exe`(The author's version is 16.44 MB; the local cropped and compiled version is about 5.3 MB, due to turning off RemotePlay/Moonlight/Xbox)
- All C++ (`.cpp/.h`): engine, source, output, subtitle parsing logic, file dialog filter, etc.
- `i18n/catalog.json`:through `qt_add_resources` Compile into exe (the interface is not translated into Chinese).
- `shaders/*.hlsl`: Release version is precompiled `*.dxil`(All shaders in the installation directory are.dxil, and dxc is required to change shaders).

### 3. Confirmed technical status (relevant to requirements)

- **Media Type**:`openPath()` No extension whitelist interception is performed, and it is directly submitted to FFmpeg for detection;
  Drag and drop to open, or select "All files (*)" in the dialog box to open any format supported by FFmpeg.
  The only "invisible" limitation is turning on the dialog filter (`QmlPlayerBridge.cpp:4209`), 
  Now only listed: mp4/mkv/mov/avi/webm/ts/m2ts/jpg/jpeg/png/bmp/webp (**Changes here require compilation**).
- **Subtitle compatibility root cause**: external subtitle reading `readTextFile()` (`src/engine/Subtitles.cpp:50`)
  Only UTF-16LE BOM and UTF-8 BOM are processed, and the rest are strictly decoded according to UTF-8;
  **GBK/GB2312/Big5 subtitles without BOM will fail to be decoded (cannot be opened) or garbled** (repair requires compilation).
  External filter (`QmlPlayerBridge.cpp:3328`): srt/ass/ssa/vtt. 
- **Dolby Vision P5 (true IPT-PQ-C2 conversion implemented, submitted in Section 4 #3)**:
  - Original rejection point:`DolbyVision.h` of `route()` Only P7 and P8/P10 with compatibility layer are released, and **P5 is judged as Unsupported**.
  - Measured sample (Wednesday S02E01 Netflix WEB-DL) ffprobe conclusion: hevc **Main10 / yuv420p10le (10bit, hardware decoding available)**,
    color_range=**pc (full)**, matrix/transfer/primaries **all unknown (color hidden in RPU)**,
    DOVI profile5 level6 rpu1 el0 bl1 **compat0**. 
  - **RPU actual measurement at different time points in the same file** (t=90/600/1800/3000s):`ycc_to_rgb_matrix`, `rgb_to_lms_matrix`
    Constant throughout the film; **reshape curve refreshes scene by scene (pivots are different every time,`scene_refresh_flag=1`)**, so it must be taken frame by frame.
  - **Why "when HDR10 is on" must be greener**: The base layer of P5 is IPT-PQ-C2, not BT.2020 YCbCr. Press it BT.2020 NCL
    Full-range PQ decoding, the overall picture is greenish, and the duck turns pink (the native libplacebo is verified against the real-shot frame; the duck's true color is yellow).
  - **Correct Pipeline** (frame-by-frame RPU → Shader):
    `Base layer Y/Cb/Cr → component-wise RPU piecewise polynomial shaping → RPU ycc_to_rgb → ST2084 EOTF → RPU rgb_to_lms
     → Fixed HPE LMS → BT.2020 (the two are linearly adjacent, and the host side is combined into one matrix) → ST2084 OETF → Original HDR10/SDR link`.
  - **Accuracy Forensics**(`<Local notes>`, use ffmpeg with libplacebo in deps as the standard answer,
    `-vf libplacebo=apply_dolbyvision=1:color_trc=smpte2084` Output PQ/BT2020 pixel-by-pixel comparison):
    Exact curve **0.00067** (PQ domain mean absolute error); projected to `{1,√x,x}` Three coefficients **0.00177** (used in this implementation);
    Only do matrix without shaping 0.041; no conversion at all (the path that will be green now) - the duck turns pink and the screen turns green.
  - Constant Budget: Shader root constant cap 60 (`GpuPassUtils.h`), yuv pass was originally 32, and will be added this time.
    **28**(`12 Basic + 20 Color + 28 P5`=60, just to the top). The purpose of fitting the shaping curve with three coefficients is to fill this budget.
    Exact piecewise polynomials require constant buffer/descriptor heap modifications, which are more expensive and yield only 0.001. If we want to create a precise curve in the future,
    Look first `include/veyra/pipeline/DolbyVisionP5.h` Channel layout annotation.
  - Other profiles are not affected at all: only `dv.profile==5 && baseLayer && RPU really has color blocks` Set when
    `DolbyVisionP5::active`(i.e. in the shader `dv6.w`), otherwise take the original path.
  - **Occupying shaping (important pitfall)**: This file gives "flat" shaping to the RPU of t≈0~1.95s and t≈9.4~10s
     (luma `poly_coef=0 0`, chroma `4194304 0`, that is, constants 0 and 0.5). Applying it literally will suppress the entire frame to black;
    The actual measurement of libplacebo uses the first effective shaping in these frames (t=1 frame sets the curve of t=2, pixel-by-pixel error is 0.00032).
    The streaming decoder cannot get the future curve, so this implementation takes "**keep the last valid integer**, identity has not been used yet",
    There is only an indiscernible difference with libplacebo in the first 2 seconds (originally fading in from black).
  - hardware decoding: HEVC uses D3D11VA (supported by Main10/P010); if hardware decoding fails, the software has `fallbackToSoftware` Automatically roll back.
  - **Tested** (2026-10-03): Replace portable directory exe + `shaders/YuvToLinearRgb.dxil` Then open the MKV,
    Log appears `profile 5 base layer converted as IPT-PQ-C2` with constant forensics rows (matrix with ffprobe derived values
    consistent bit by bit), output `HDR10 RGB10 PQ/BT2020`;Place shaping is correctly ignored when broadcasting from 0:00
     (`curve=[0,0,1]` + placeholder log).

### 3.1 Is this sample a "real P5" (Conclusion and Evidence)

- **It’s a real P5**. Judgment basis: Decode the base layer according to BT.2020 NCL YCbCr ("when broadcast in HDR10") → the picture turns green,
  Duck turns pink; decode by IPT-PQ-C2 pipeline → with libplacebo (`apply_dolbyvision=1`) consistent pixel by pixel
  (t=90s frame error 0.00067). The difference between the two paths is orders of magnitude, not parameter fine-tuning.
- What makes it "unlike real DV" is that the container VUI has no color labels at all (the colors are all in the RPU), a single layer without an enhancement layer,
  The RPU shaping curve changes scene by scene and starts with a placeholder curve - these are the normal appearance of the P5.
- Want to double check for yourself:`ffprobe -read_intervals 90%+#1 -show_frames -show_entries frame=side_data_list`
  look `ycc_to_rgb_matrix` / `pivots` / `poly_coef`; `ffmpeg -vf libplacebo=apply_dolbyvision=1:
  color_trc=smpte2084` gives the standard answer.
- Comparison chart:`<Local Notes>\p5-before-after.png`(green/this fix/libplacebo triplicate).

### 3.2 Shader actual measurement (`tools/dovi_p5_probe`, a new diagnostic tool is added to this warehouse)

"The constants in the log are correct" does not mean "the picture is correct", so I added a probe that actually runs the GPU: it uses FFmpeg software decoding for one frame,
Read the same RPU, package 60 root constants according to the player's method, and load the compiled one**
`YuvToLinearRgb.dxil`(not a copy), read back the working texture after dispatch, and output scRGB linear BT.709
(1.0 = 80 nits, that is `EnhanceGraph::convertInput` results under scRGB output bits). Set the scRGB bit to bypass
Tone mapping compares the color conversion itself.

```powershell
# You need to put the deps bin into PATH (runtime FFmpeg DLL)
$env:PATH="<old project directory>\deps\ffmpeg\ffmpeg-n9.0.1-11-ge47273f4d9-win64-lgpl-shared-9.0\bin;$env:PATH"
<old project directory>\build-nv\veyra_dovi_p5_probe.exe `
  --input "<That MKV>" --time 90 --out D:\...\probe_dv.raw
<old project directory>\build-nv\veyra_dovi_p5_probe.exe `
  --input "<That MKV>" --time 90 --out D:\...\probe_nodv.raw --no-dovi # Control group
```

Restore the probe output back to PQ/BT.2020 according to the inverse transformation of the player workspace, and compare it with the libplacebo standard answer pixel by pixel
(t=90s frame, 3840×2160, 8.29 million pixels):

| run | PQ domain mean absolute error | Notes |
| --- | --- | --- |
| **Turn on P5 conversion (implemented this time)** | **0.00175** (p95 0.0038, max 0.023) | Consistent with standalone decoder |
| Turn off P5 conversion (=`--no-dovi`, that is, the behavior before the change) | **0.03957** | Green, 23 times worse |
| Highlight area (duck) average PQ RGB | shader `[0.4501,0.4592,0.4420]` vs reference `[0.4504,0.4596,0.4426]` | Almost identical channel by channel |

The control group is key: same frame, same shader, only changes `dv6.w` For one switch, the error is 23 times different - indicating that this measurement is indeed
The color conversion itself is measured, not other aspects. See visual comparison `gpu_vs_libplacebo.png`(Left=GPU actual running, right=libplacebo).

0.00175 is consistent with the "projection three coefficient 0.00177" estimated in Section 3.1, indicating that the residuals all come from the curve projection approximation and there is no implementation error.

The probe also comes with `--sdr`(Clear the scRGB bit), and run the actual BT.2390 tone mapping path under the SDR display:
`--sdr` The output is also "yellow duck + neutral wood floor", while `--sdr --no-dovi`(Behavior before change) Still green + pink duck.
Therefore, the two output routes (HDR10/SDR) requested by users have been tested, see `P5-before-after.png` Quadruptych.

#### 3.2.1 Review retesting and tool expansion (2026-10-03, after author review PR #13)

The author's review requires "tools + reproduction commands + sample information + reference decoder version + reference results" to be reviewed, so:

- The probe adds three **no GPU** modes, and the assertion can be rerun directly:`--scan <n>`(Print RPU conclusion frame by frame,
  including placeholder frames),`--history`(The same frame uses three methods: "new seek / sequential decoding from 0 / broadcast first and then retreat seek"
  Arrive, compare matrices and curves one by one),`--sdr`(see above).
- The comparison script to calculate those numbers is also in the repository:`tools/dovi_p5_probe/compare_raw.py`
   (`pq` = probe scRGB output ↔ 16-bit PQ reference;`f2` = Compare the two probe outputs to each other;`u2` = two 16-bit raws compared to each other).
- Full record: **`docs/DOLBY_VISION.md`**(Sample identification, libplacebo command, commands and results of five types of inspections,
  test results and assertion names).

Retest numbers (t=95s, see the above document for commands and reference commands; 0.00175 was measured in the first round of t=90s using another set of reference settings):

| examine | result |
| --- | --- |
| Continuous 1500 frames (about 62s) frame by frame RPU | Available 1500/1500, missing metadata 0, not supported 0, occupancy 119 (0–1.0s, 9.3–12.3s, 43.3–44.0s, 48.3–48.4s) |
| History is irrelevant (t=0.5 placeholder frame / t=95 normal frame) | Both are `history independent=1`, the parameters of the three arrival methods are completely consistent |
| HDR10 output vs libplacebo | Average absolute error **0.00354** (p95 0.015), bright area channel-by-channel difference <0.0003 |
| Same frame control group (`--no-dovi`, = behavior before change) | 0.05410, about 15 times worse |
| SDR routing (`--sdr`) | Conversions work as usual (0.034 average difference vs. control), **0% pixel overflow** (0.81% vs. control) |
| Non-P5 regression (HDR10-only files, new shader vs pre-change shader) | **99.9972% bit-by-bit identical**, all within 1 FP16 step (max 4.9e-04) |
| hardware decoding path | The player ran the same file for 20 seconds, and there was no "rejection" log. The packaging matrix and the probe value were consistent in the same frame. |
| contract test | `veyra_repair_contract_tests` **249/249** (The old assertion "P5 should be Unsupported" has been replaced by the new contract) |

**This fix overturns the original semantics**: Placeholder (flat) shaping no longer "retains the last valid curve", but **uses unit mapping**,
and `open()`/`seek()` Clear state - so that the results for the same frame are independent of the playback history (point 3 of the author's review).

### 4. Customized function registration form (added in order of submission)

| # | Function | Type (compilation-free/compilation required) | Involving documents | submit | state |
| --- | --- | --- | --- | --- | --- |
| 1 | Build adaptation: new version of MSVC wstring→UTF8, ps5SendLoginPin supplementary conditional compilation | Need to compile | src/sink/MfVideoEncoder.cpp, src/ui/QmlPlayerBridge.cpp | 617cd13 | compiled |
| 2 | Dolby Vision P5 plays HDR10 compatible (route release + color normalization) | Need to compile | include/veyra/source/DolbyVision.h, src/source/MediaFileSource.cpp | d6906b6 | **Superseded by #3** (will only open, still greenish in color) |
| 3 | Dolby Vision P5 true IPT-PQ-C2 conversion (RPU shaping + RPU matrix + HPE, frame by frame; placeholder shaping ** unit mapping **, independent of playback history) | Need to compile | include/veyra/pipeline/{FramePacket,DolbyVisionP5}.h, include/veyra/source/{DolbyVision,DolbyVisionRpu}.h, src/source/MediaFileSource.cpp, src/pipeline/EnhanceGraph.cpp, shaders/YuvToLinearRgb.hlsl | e19e586 (placeholder semantics corrected in c9b2359) | Compiled + Deployed + Log test passed |
| 4 | `tools/dovi_p5_probe` Diagnostic tool: run real dxil offline and read it back to verify P5 color (see #6 for subsequent expansion) | Requires compilation (tools only) | tools/dovi_p5_probe/main.cpp, CMakeLists.txt | See submission below | Measured: error for independent decoder 0.00175, control group 0.03957 |
| 5 | P5 review fix: **Reject** when no RPU parameter is available instead of falling back to normal YUV; only report if the conversion actually takes effect;`usable` Judgment + Contract Test | Need to compile | include/veyra/source/{DolbyVision,DolbyVisionRpu}.h, src/source/MediaFileSource.cpp, tests/unit/RepairContractTests.cpp | c9b2359 (PR #13), custom 727ee52 | compiled;`veyra_repair_contract_tests` 249/249 |
| 6 | Probe GPU-free mode (`--scan`/`--history`) + comparison script + verification record document | Requires compilation (tools only) | tools/dovi_p5_probe/{main.cpp,compare_raw.py}, docs/DOLBY_VISION.md | 78a5961, f08934b (PR #13), custom 263153d | Rerun: 1500/1500 frames available,`history independent=1`, compare scripts to reproduce the same numbers |
| 7 | Add "Clear" to the "Recent" list on the homepage: **right-aligned**, the same main button as the "Start" button on the right side of "Continue Last" (`VButton` + `primary` + `trash` icon), the right edge is aligned with "Start" pixel by pixel; confirm first and then call the existing one in the bridge. `clearRecentFiles()`, only clear history without deleting files | QML requires no compilation (i18n reuses existing "clear" entries, and there is no net addition to the directory) | qml/Veyra/HomePage.qml | 898ccd1, cf555be, 12e2f87 | Actual measurement:`start.right=1712.0`, `clear.right=1712.0`(delta 0), buttons with the same width 74.0/73.5; the confirmation box is complete; after clearing, the ui-session record 8 → 0; **Upstream PR #15** (Pure QML) |
| 8 | **HDR brightness management** (scene-by-scene adaptive: intensity/target peak/response speed/transition time; only runs on HDR output path + PQ source, measured with the existing 64×36 brightness histogram in the picture, no new pass, no readback). Default **strength 50%**, gain clip **[0.5, 3.2]** | Need to compile | include/veyra/pipeline/{HdrSceneMapping.h,EnhanceGraph.h}, include/veyra/engine/HdrBrightnessSettings.h, src/pipeline/EnhanceGraph.cpp, shaders/YuvToLinearRgb.hlsl (packaged into toneMapParams.z/w), src/ui/QmlPlayerBridge.cpp, qml/Veyra/{ProPage,SettingsPage,NodePage}.qml, i18n/catalog.json | The feature itself is in PR #14; **Slider failure fix** custom `c5ca763`, default 50% `5ab549c`(Corresponding to PR #14 `e33bfc6` repair,`2fc83e3` Clip/Default 60,`2a9f7eb` Default is 50, the three submission messages are all in Chinese) | **This function was deleted on 2026-10-04** and replaced by #9 (static curve) and #10 (static metadata): After the scene-by-scene gain is superimposed with the display's own dynamic mapping, the dark field cannot be lifted and the bright field is suppressed. |
| 9 | **Static HDR brightness curve**: Shadow lift (0.01EV) / Lift range (nit) / Mid-grey (nit) / Highlight starting point (nit) / Roll-off intensity (%) / Peak upper limit (nit). Dark lift with weight `w=saturate(1-L/range)²`, **Highlights are not affected by structure** (cannot be achieved with a single exposure); middle gray uses "power function anchored by peak value"`gamma=log(mid/peak)/log(203/peak)`, the mid-gray value changes but the peak value remains unchanged; soft compression + optional hard upper limit after highlight starting point. **Only works on preview** (PresentBlit before transfer function encoding, flags bit 16), does not touch export and work frame | Need to compile | include/veyra/engine/HdrOutputTuning.h, shaders/PresentBlit.hlsl, include/veyra/pipeline/GpuPassUtils.h (the number of root signature constants is changed to configurable), src/engine/VideoPresenter.cpp, src/engine/{EffectChain,PresetLibrary}.cpp, i nclude/veyra/engine/{EffectChain,EnhancementSettings,GraphDescription}.h, src/pipeline/EnhanceGraph.cpp, src/ui/QmlPlayerBridge.{h,cpp}, qml/Veyra/{ProPage,SettingsPage}.qml, i18n/catalog.json | f67d657 (root signature/live/deployment fixes: 5ec3c86, bbe5038) | **Deployed; tested and effective** |
| 10 | **HDR10 Static Metadata**: Master Peak / MaxCLL / MaxFALL (0 = follow source), use `IDXGISwapChain4::SetHDRMetaData` Sent to the display; only sent when the value changes, cleared when leaving HDR10, and resent after the swap chain is rebuilt; chromaticity coordinates BT.2020 + D65, master black level defaults to 0.005 nit. HDR10 metadata is static (scene-by-scene dynamics require HDR10+/DV, which is not supported by this repository), and the display is still responsible for "dynamics" | Need to compile | include/veyra/gfx/PresentSink.h, src/gfx/PresentSink.cpp, src/engine/VideoPresenter.cpp, include/veyra/engine/HdrOutputTuning.h | f67d657, a3f7e70 | Deployed; log measured `[hdr-metadata] sent masteringPeak=… maxCLL=…` |
| 11 | **Seven-level one-click preset** (Standard/Darkfield Brightening/Highlight Protection/Dark and Bright Dual Correction/Bright Environment/Dark Room Viewing/Enhanced Impact): Write all parameters of the curve + metadata at once, the current gear is highlighted, and a line of text next to it explains the purpose, and "Custom" is displayed when the slider is fine-tuned | Need to compile | src/ui/QmlPlayerBridge.cpp (default table + `applyHdrTuningPreset`), qml/Veyra/{ProPage,SettingsPage}.qml, i18n/catalog.json | 22c4abb (chips disk fix e897138, parameter relaxation bbe5038) | **Deployed; all tested 7 files are effective** |
| 12 | **Build Adaptation (separately submitted upstream PR #20)**: New version of MSVC STL rejected `std::string(wstring.begin(),wstring.end())` This narrowing construct (and the way it is written will make each `wchar_t` truncated to `char`, the non-ASCII MFT name and error message are garbled in the log), changed to `narrowUtf8()` (`WideCharToMultiByte(CP_UTF8)`) Replace 4 places;`ps5SendLoginPin` exist `VEYRA_ENABLE_REMOTEPLAY` If it is not defined, the backend is still referenced and conditional compilation is added. | Need to compile | src/sink/MfVideoEncoder.cpp, src/ui/QmlPlayerBridge.cpp | custom `617cd13`;Clean version for upstream in branch `build-msvc-compat` (`979ee3f`) | **Already submitted PR #20** (+19/-5, MERGEABLE) |
| 13 | **HDR Tuning Phase 2·Intensity Knob** (0-200%): One knob scales the entire effect, interpolating according to the neutral value of each parameter (lift/range → 0, neutral gray → 203, roll-off → 100, **highlight starting point reversed**, peak limit does not follow). Key design: What is stored in the settings is the **baseline**, and the intensity and peak values are stored next to them and are analyzed by the engine during use (`resolveHdrTuning`), so turning the knob will not cause the interface to fall out of the current gear, and the slider is always editing the benchmark. | Need to compile | include/veyra/engine/HdrOutputTuning.h, src/pipeline/EnhanceGraph.cpp, src/engine/PresetLibrary.cpp, src/ui/QmlPlayerBridge.{h,cpp}, qml/Veyra/{ProPage,SettingsPage}.qml, i18n/catalog.json, tests/unit/HdrOutputTuningTests.cpp | `539157f`, `9463f92` | Deployed; actual machine verification strength=150 is still there after restarting |
| 14 | **HDR Tuning Issue 2·Monitor Peaking**:`PresentSink::queryDisplayPeak()` read `IDXGIOutput6::GetDesc1()` Peak/full screen/black level; 7-stop highlight parameters are scaled according to the writing standard of 1000 nit **Equal scaling** ("Highlight Protection" 450→270, upper limit 600 on 600 nit screen; 900/2000 on 2000 nit screen), **Dark areas and mid-gray are deliberately not scaled** (they describe the content and viewing environment); 0 = Automatically use the system to report the value, the interface displays the three numbers reported by the system | Need to compile | include/veyra/gfx/PresentSink.h, src/gfx/PresentSink.cpp, include/veyra/engine/HdrOutputTuning.h, src/ui/QmlPlayerBridge.{h,cpp}, qml/Veyra/{ProPage,SettingsPage}.qml, i18n/catalog.json | `539157f`, `9463f92` | Deployed; actual machine verification peak=600 is still there after restarting |
| 15 | **HDR tuning phase 2·One-time analysis of the entire film**: Reuse the engine's existing 256-barrel luma histogram accumulation (zero additional overhead), with BT.2390 PQ→nit conversion,`recommendHdrPreset` Six interpretable rules; cross-thread experience `PlayerSnapshot` Released, the interface **automatically fills the progress bar** during playback** (no need to click start), and when full, it displays "Suggestions: | Need to compile | include/veyra/engine/HdrOutputTuning.h, include/veyra/pipeline/EnhanceGraph.h, src/pipeline/EnhanceGraph.cpp, include/veyra/engine/EngineController.h, src/engine/EngineController.cpp, src/ui/QmlPlayerBridge.{h,cpp}, qml/Veyra/{ProPage,SettingsPage}.qml, i18n/catalog.json | `539157f`, `9463f92` | Deployed; interface effect to be tested |

**#8's "rearmament" rule (don't change it back)**: Mapping targets are only recalculated in three situations - ① scene hard cut detected,
②The first frame after the function is turned on, ③**The setting itself changes**. Article ③ is `c5ca763` Supplement: Before that there was only
①②, so dragging the slider within the same shot is completely ineffective (one shot of the concert film takes several minutes, and the four parameters look completely inert).
The "response speed" branch just slides towards the **old goal** and never really takes effect. Current semantics:
`Response speed>0` → The target follows the measurement value in each frame (the picture follows the scene brightness);`=0` → Only jumps in these three cases
(If the measurement jitter is not followed within the same shot, the picture will not breathe). The log line is
`[hdr-brightness] sceneCut=<bool> settingsChanged=<bool> frame=… p90Nits=… gain=…`. 

**#8 Coexistence with the display’s own dynamic tone mapping (2026-10-03 conclusion, closed) **: Theoretically, it is a two-level series connection (all based on the scene
Change the brightness), but there is no conflict when turned on at the same time in actual measurement**. Therefore: no interface prompts, no "target peak" automatic alignment panel actual measurement
Peak - **This item is no longer on the to-do list** and will not need to be mentioned again in the future.

**Two QML pitfalls in #7 (don’t step on them when changing layouts)**:

1. **Do not use `RowLayout` Put "Flow + Right Align Button"**:`Flow` The implicit width of is the width of all chips,
   `RowLayout` The implicit width becomes larger → the entire column is stretched → the button falls outside the right edge of the grid and is misaligned with "Start"
   (The actual measurement is about 190px to the right).
2. **Button must be `Flow` Sibling node**: write in `Flow` internal briefing
   `Cannot specify anchors for items inside Flow` and
   `Cannot anchor to an item that isn't a parent or sibling`, and when no error is reported, it is just "queued behind chip",
   Not right aligned. Current implementation:`Item` Wrap one layer,`Flow` Anchor left/right(= button left)/top,
   button anchor `right: parent.right; rightMargin: 10`(10 = continue the right margin of the RowLayout from the last card).

**RTX Video HDR (author function): now and upstream `main` consistent. ** We have added two things here, but they have been withdrawn at the user's discretion:

1. **"HDR source also converted" switch** -- custom `95ee5cd` (PR #14 `e7879e0`), please see the beginning of §8 for the reasons for deletion;
2. **Source peaking/SDR reference white/exposure/highlight roll-off four HDR→SDR parameters** -- custom `a6f5cb2`. 
   They only serve the "HDR → SDR" direction: when the SDR source is routed to RTX Video HDR, it will not be read at all (SDR input route is
   BT.1886 / BT.709 / sRGB branches, do not touch `toneMapParams`), leaving it on the interface would only be misleading.
   `include/veyra/engine/VideoHdrSettings.h`, `shaders/HdrToSdr.hlsli`, `shaders/RgbToLinear.hlsl`
   Already consistent with upstream **byte-for-byte**; we added `include/veyra/pipeline/HdrToSdrConstants.h` deleted;
   `EnhanceGraph` The constant packaging is also returned to upstream (`toneMapParams = source peak / 203 / 0 / 0`), 
   Only the per-scene brightness management pairs are retained `z/.w` (only overwritten by the HDR output path and does not conflict with the upstream default 0/0).
   **Storage layer**: The five numbers in the preset library v7/user preset v28 are still read and verified and then discarded (the version number is no longer written out),
   Old defaults/old sessions are still readable - generated with an older version of the exe `VEYRA_PRESET_LIBRARY 7` File verified.

### 5. Transplantation process when upstream releases a new version in the future (for future self/assistant)

**2026-10-04 Record: 2.0.2 → 2.0.3 (completed according to the following process)**

* Use it in the temporary branch first `git merge v2.0.3` Audition (better than rebase for assessing conflict surfaces): 143 changes upstream
  There are **141 automatic merges** in the files, and there are only **2 files with 12 conflicts**, and they are all in the storage serialization layer - Author 2.0.3
  The same code is used to store **VFG frame generation**, but the version number conflicts with the **HDR brightness management** of this warehouse.
* Solution: Based on the new upstream structure, replay the brightness block after the VFG--
  load `v7=VFG (upstream) / v8=+Brightness / v9=+Brightness+Transition`;session `v5=VFG (upstream) / v6=+Brightness / v7=+Brightness+Transition`; 
  `writeRendering/readRendering` Merge (field order: VFG → brightness four fields → transition one field);
  The version limit still uses the version limit of this warehouse. `maxVersion` Mechanism (Editor payload passed 9 explicitly);
  `.vfg` Version detection extended to payload 7/8/9 and session 5/6/7.
  `PresetStore.cpp` Directly adopt the upstream version (the v28 block in this warehouse that "reads 5 withdrawn numbers" is discarded - v28 is now the upstream VFG quality).
* Follow the upstream and delete the self-built one `testEditorPayloadVersions`(Used by upstream 2.0.3 `testNodeEditorSession` /
  `testEditorPresetStorage` / `testEditorGlobalSettings` Refactored this part of coverage; production side `maxVersion` Repair retained).
* Verification: **Compilation passes once**;`preset_library` / `effect_chain` / `repair_contract`(251 checks) /
  `vfg_settings`(331 check, added upstream, just covers VFG serialization) / `video_hdr`(TrueHDR hardware path op=0/1/2)
  / `hdr_enhancement`(`HDR_SHADER_IDENTITY=1`) **All green**; the three smoke paths of the actual machine are normal
  (Native HDR + `[hdr-brightness] sceneCut=false settingsChanged=true gain=0.880->0.940`, 
  SDR→`[video-hdr] loaded nvngx_truehdr.dll`). 
* **Old files must be reset once**:`ui-session.v1`(v1) and `chain-session.v1`(`VEYRA_CHAIN_SESSION 5`
  =The format of this warehouse is different from the author's VFG-v5.) The new version cannot be read; the new version's approach is to **refuse to overwrite the original file** (safety).
  The two names have been renamed during the upgrade `*.pre203` Save the file, the entire user data directory is backed up in
  `<Local note>\upgrade-203\user-data-backup-203`. 
* Upstream 2.0.3 **no shader changes**, so `.p5` The dxil does not need to be updated (the batch of 2026-10-03 will be used).
* The installation directory has been renamed `Veyra-2.0.4-NVIDIA-win64-portable`(2026-10-04); The two switching scripts use `%~dp0`
  Relative paths are not affected by name changes.`Start-P5 repair version.cmd` and `Version switching instructions.txt` About "HDR film sources are also converted"
  The outdated text and the version number description of 2.0.2 have been updated (the entire section in the manual has been deleted and changed to "About HDR Source"
  Description of the new behavior: HDR video sources use native HDR + brightness management, RTX Video HDR only serves SDR video sources).
* Installation directory documentation consistency:`README.md` / `README_CN.md` / `THIRD_PARTY_NOTICES.md` Copied from repository as version 2.0.3;
  Added "Native Build Instructions.txt" to explain that this is a build of "2.0.3 source code + native customization" and indicate `package-manifest.json` /
  `release-runtime-manifest.json` Still the original files of the author's 2.0.2 release package (the program does not read them, only manual verification,
  Deliberately not changing it to avoid forging the verification information of the package released by the author).
* Legacy tips:`DialogHost.qml:528/972` of `Unable to assign [undefined] to bool` It is **upstream that has existed for a long time**
  Alarm (first appeared in the log on 2026-10-03, before the upgrade; from the properties initialization of the PS5/Xbox streaming dialog box,
  The native build does not compile streaming at all) and has nothing to do with this warehouse customization and this upgrade.


```bash
git fetch origin --tags
git rebase --onto vX.Y.Z gold custom # Resolve conflicts one by one: git add -> git rebase --continue
# I confirm that there is no problem with the new version and give clear instructions before proceeding: git tag -f gold <submit>
```

- When transplanting, check item by item against Section 4 of this document; if the upstream reconstructs the same file, first retain the upstream's new structure, and then minimize replay customization.

### 6. Delivery packaging agreement

- Compilation-free changes: only package this change `qml/` Wait for external files, keep the directory structure, and unzip it to the installation root directory to overwrite it.
- Compilation changes required: Deliver a single new `veyra_qml_ui.exe`(The local cropped version is about 5.6 MB) Covered to the installation root directory; the author's original version has been backed up as `veyra_qml_ui.exe.orig`, it can be restored if something goes wrong.
- **Shaders are also considered deliverables**: changed `shaders/*.hlsl` must be delivered at the same time `shaders/<name>.dxil`
  (When running from the exe `shaders/` Loaded in plain text, not compiled into exe).
  This time: #3 Delivery `veyra_qml_ui.exe` + `shaders/YuvToLinearRgb.dxil`, both must be covered;
  The old shader has been backed up `shaders/YuvToLinearRgb.dxil.orig`. 
  If you only replace exe but not dxil, the reading will be based on the old 32 constant layout, and the screen will be wrong; if you only replace dxil but not exe, the DV branch will never be opened.

### 6.1 One-click switching between dual versions (current situation of local installation directory)

This machine **does not compile the streaming function** (see 6.2), so keep two versions in the installation directory at the same time, use both `.cmd` Switch:

| Installation directory file | content | Hash (top 16) |
| --- | --- | --- |
| `Start-P5 repair version.cmd` | Switch to the P5 remastered version and launch it | Script, GBK encoding |
| `Start-author full version.cmd` | Switch to the author's full version and start it | Script, GBK encoding |
| `Version switching instructions.txt` | Instructions to users (UTF-8 BOM) | — |
| `veyra_qml_ui.exe` / `.p5` | P5 repair version program (**2026-10-04: upstream 2.0.3 + all customization**, including deletion of old brightness management, static curves, HDR metadata, seven-level presets, session persistence repairs) | `.p5` = `93554F4AF8B01EE5`;The effective exe will become it after restarting |
| `veyra_qml_ui.exe.orig` | The author's original program - **still the 2.0.2 original version** (we don't have a pure 2.0.3 original exe, it needs to be built separately), so "switching back to the author's full version" is equivalent to returning to 2.0.2 | `EAFB7511F00321EE` |
| `veyra_qml_ui.exe.p5prev` | Previous version of the P5 program (pure backup, not involved in switching) | `18748EB6A347AB9F` |
| `shaders\YuvToLinearRgb.dxil` / `.p5` | P5 repaired version of the shader (2026-10-03 22:0x reedited: withdrawn HDR→SDR parameterization consistent with the upstream semantics, the inner layer only retains the borrowing of P5 and brightness management) | `3AF4D82751538D21` |
| `shaders\PresentBlit_ps.dxil` / `.p5` | **The shader where the curve is located** (Added 2026-10-04). It was not deployed at one time, resulting in the curve not taking effect at all; now it has been incorporated into two switching scripts | `72D1D82B0DB74291` |
| `shaders\RgbToLinear.dxil` | RGB/packed input conversion shader - **changed this time** (withdrawn parameterization, consistent with upstream). It is not in the copy list of the switching script, so it only covers the current installation directory. | `7C971313C59CD122` |
| `shaders\YuvToLinearRgb.dxil.orig` | Author's original shader | `A23C55FAADAAAF67` |
| `shaders\YuvToLinearRgb.dxil.p5prev` | Previous version of P5 shaders (pure backup) | `A2B88E6DA2B6D43D` |
| `qml.p5\Veyra\` | P5 repair interface (**55 files**, 2026-10-04 vs. `qml\Veyra` Updated together to "Upstream 2.0.3 + customization of this warehouse", adding upstream `EffectSupport.js`) | relatively `qml.orig`(Original 2.0.2) Difference HomePage/ProPage/NodePage/SettingsPage/VSlider + all interface changes in upstream 2.0.3 |
| `qml.orig\Veyra\` | Author's original interface (54 files, byte by byte intact) | and `HEAD:qml/Veyra` The git object hash is consistent |

**Storage conventions for the second phase of HDR tuning (#13-#15)**: Two numbers (intensity, display peak) are appended to the end of the tuning segment, so load v10→**v11**, session v8→**v9**; the reading end is judged by version, old files are read as usual, and new fields remain default. This is a **add-on** upgrade and does not reuse any old number segments (lesson from feature #8: one-sided comparison `>=` This will cause the file with the next version number to be misread).

**"Whole film analysis" has been deleted (2026-10-04, user decision)**: The whole film analysis function of #15 is judged to have low marginal value after actual testing - the usage description next to the 7th file itself is a recommendation, and it requires downloading one frame every 15 frames (4K is about 16 MB/time, ~64 MB/s, and also accounts for the decoding thread), in exchange for a one-time file selection suggestion; the coverage is limited to local videos. All have been removed (interface, bridge properties, PlayerSnapshot fields, engine accumulators and download samples, analyzer classes, tests, i18n), and the playback path is back to zero overhead. **#13 Intensity Knob vs. #14 Monitor Peak Retention**, persistence is still Load v11 / Session v9.

**`YuvToLinearRgb.dxil` Accurate conclusion of the incident (2026-10-04, ascertained)**

Facts (verified using dxc):
* **The build product is correct**:`dxc -T cs_6_0 -E main -O3 -Qstrip_debug -Qstrip_reflect` Compile current
  `shaders/YuvToLinearRgb.hlsl` Get **20580 B/ `3AF4D82751538D21`**, which is completely consistent with the one issued in the installation directory;
  The path of P5 in the source code is alive (`dv6.w > 0.5 ? DoviP5ToPqBt2020(y,uv) : YuvToRgb(y,uv)`). 
* The real cause of the accident:`build-nv\shaders\` There is a copy of **18196 B / `A23C55FAADAAAF67`****Old Products**
  (Equal to the author's original version, which was brought during the upgrade and has never been reedited). I mistakenly thought that "the built product is the latest" and used it to overwrite the installation directory.
  The correct one → The user immediately sees P5 glowing green.

**Lessons (more accurate than "don't overwrite")**: When the built product is inconsistent with the released version, **first figure out which one is right**, the method is
**Delete the build product, force a rebuild**, and look at the results - rather than assuming "the build must be updated".

**Deploy dxil's executable verification**:
1. When referring to a shader, first `cmake --build build-nv --target <shader target>` Force re-editing (or delete the product and force it to be re-edited);
2. Compare hashes, known baseline:`YuvToLinearRgb.dxil` = `3AF4D82751538D21` / **20580 B**, 
   `PresentBlit_ps.dxil` = `72D1D82B0DB74291`; 
3. **After replacing any dxil, the corresponding function must be measured**: Curve → open the curve to see the picture; P5 → play a section of P5 to see if it is greenish.


### New after migration: Enable VFG (video frame interpolation)

`VfgBackend` Is a **compile time switch**:`CMakeLists.txt` There is only when `VEYRA_CUDA_DRIVER_INCLUDE_DIR/cuda.h` defined when it exists `VEYRA_HAVE_CUDA_DRIVER_HEADERS=1`,otherwise `VfgBackend.cpp` All implementations in `#else` branch,`runtimeAvailable()` Return false directly, so the interface displays VFG as unavailable.

The native system does not have CUDA Toolkit, but the sample directory of **Optical Flow SDK 5.0.7 comes with a CUDA driver API header**:
`third_party_local/nvidia/Optical_Flow_SDK_5.0.7/NvOFFRUC/NvOFFRUCSample/cudart_header/cuda.h` (771 KB, `CUDA_VERSION 11040`). Point it to this variable and reconfigure and build,`VfgBackend.cpp` Re-editing passed, confirmed by real machine probe `componentList` inside `NVIDIA VFG` of `loaded=true`. 

The runtime DLL does not require us to provide (author of the NVIDIA package `runtime/nvidia-vfg/` Bring your own `nvVFXVideoFrameGeneration.dll`(197.7 MB), `cudart64_12.dll`, `NVCVImage.dll` wait).

**VFG usage conclusion (end of actual test on 2026-10-04)**

* **Both versions are normal**: With the same material and the same settings, both the customized version and the author version of this warehouse actually submitted frame interpolation frames.
  (log `present-cost generated=true`: Customized version 11 times, author version 5 times).
* **Do not use 6X for multiples**: 4K 24fps × 6 = 144fps, over 120Hz monitor, and 380 MB shared buffer per frame;
  Actual measurement 6X triggered **48 times** `non-monotonic PTS` Timeline reset (frame interpolation was torn down just after warming up),
  And **0 times** at 2X/4X. **2X–4X** recommended.
* **How many seconds to wait after changing the settings**: Each change will rebuild the pipeline and re-warm up (in the log `epoch` increasing),
  period `generated` It is normal to be false.
* **When diagnosing frame interpolation, you must use material with an audio track**: Use pure video clips (`-an`) test will get `generated` Always 0
  False negatives - frame interpolation scheduling relies on the media clock and cannot be scheduled when the audio track is missing. This is a pitfall, and the A/B comparison was once distorted.
* **Related fixes**:`applyHdrMetadata` Originally, the master/CLL value of the source was read frame by frame, but these side data were not available in every frame.
  Causes the value to jump between the real value and the fallback value, almost every frame `SetHDRMetaData`. Changed to keep last valid value
  (sticky), the number of times the same segment is sent within 12 seconds is reduced from multiple times to **1 time**, and the message is changed to the real value
   (`maxCLL=9978 maxFALL=867`). 
* **VFG compilation switch** see the previous section:`VEYRA_CUDA_DRIVER_INCLUDE_DIR` Point to include `cuda.h` directory.

### 6.1.1 Checklist for each deployment (2026-10-04 added after two incidents, don’t miss it again)

Once you "modify the code → deploy", you must check all of the following. If one of them is missing, you may get "the function appears to be there but does not actually take effect":

1. **exe**: `build-nv\veyra_qml_ui.exe` →Installation directory `veyra_qml_ui.exe` and `.p5`. Note that the hash of the exe is different every time it is linked (there is a timestamp in the PE header/version resource). Do not use the hash to determine whether the version is consistent - just perform the copy action every time and check the file timestamp. (dxil is deterministic and can compare hashes.)
2. **dxil**: Compare first, then **according to function** to decide whether to replace. Lesson one:`PresentBlit_ps.dxil` It has not been deployed, and the curve code is not in the running program at all → what should be changed needs to be replaced. Lesson 2 (2026-10-04):`YuvToLinearRgb.dxil` The build product is **right** (20580 B/ `3AF4D82751538D21`),but `build-nv` There may be an **ancient product that has never been reprogrammed** (18196 B / author's original version) lying inside - it will turn green if you use it. So before changing, force reorganization and compare size/hash. **Whenever any dxil is replaced, the corresponding function must be measured** (curve → open the curve to see the picture; P5 → play a section of P5).
3. **QML**: `qml\Veyra` and `qml.p5\Veyra` All are consistent with the repository (55 files).
4. **moc**: changed the tape `Q_OBJECT` After the header file, delete it first `build-nv\veyra_qml_bridge_autogen` Rebuild - AUTOMOC sometimes doesn't rerun and the new properties don't exist in the exe at all.
5. **Root constants**: When adding root constants to a pass, they must be changed at the same time. `GraphicsPass::create` of `constantCount`(Default 8), otherwise the new parameters will not be passed to the shader (this is how the curve "does not take effect at all").
6. **live field**: If the new setting is nominally live (does not trigger reconstruction), it must also be in `EnhanceGraph::applySettings()` update here `desc_`,otherwise `graph.xxx()` Always returns the value when the map was created.
7. **Switch script**: After adding a customization that depends on a certain file, include the file into two `.cmd`(Example:`PresentBlit_ps.dxil`), otherwise switching back will be silently invalid.
8. **Version number**: When adding a serialized field, the "read condition of the old field" must be **interval** (such as `v>=6 && v<=7`),The ____ does not work `==` or unilateral `>=` --The latter will cause the file with the next version number to be misread, or even be judged as "session damage" and **refuse to save** (this is what the user encountered on 2026-10-04: even the NR switch cannot be saved).

There are four things to change when switching:`veyra_qml_ui.exe`, `shaders\YuvToLinearRgb.dxil`, `shaders\HdrSceneReduce.dxil`
(To use HDR brightness management, see the corresponding customization items in §8),`qml\Veyra\`(54 files).
The exe, shader, and interface must be paired, otherwise there will be mismatches such as "there are switches in the interface but the engine does not recognize them."
For scripts `copy /y` Replace the first two with `robocopy /MIR` Synchronization interface - **Sync only `qml\Veyra\` This subdirectory**,
Never treat the entire `qml\` Do `/MIR`(That will delete the ones that come with Qt. `qml\QtQuick\`, `qml\QtQml\` wait).
`.cmd` Use **GBK(936)** to write, otherwise the Chinese characters in the cmd window will be blurred; cmd.exe will parse byte by byte according to the current code page.
When changing these two files, do not save them as UTF-8.

**Cannot be overwritten while the program is running `veyra_qml_ui.exe`**(Windows occupied,`copy /y` Report
"is being used by another process"). So the order of update deployment is: just write the new build as `.p5` / `.probe.exe`, 
`veyra_qml_ui.exe` Leave it to the switching script to be overwritten at next startup; during this period, if you double-click `veyra_qml_ui.exe`
What I got was the previous version. If you really want to synchronize immediately, close the program first and then copy again.

Interface switching actual test (2026-10-03): Finished `Start-author full version.cmd` After that, the effective exe/shader/ProPage/Main.qml
The three hashes are equal to `.orig` / `.orig` / `qml.orig`;run `Start-P5 repair version.cmd` The latter three are equal to `.p5` / `.p5` / `qml.p5`. 

Actual measurement (2026-10-03):
- `Start-author full version.cmd` + That DV MKV → valid file equals `.orig`,log `route=1` (Unsupported)
  subsequently `source-state ... failed=true`, **File cannot be opened** - exactly the author's original behavior.
- `Start-P5 repair version.cmd` + Same MKV → effective file equals `.p5`,log `route=2` + P5 Convert Line +
  `[present] output=HDR10 RGB10 PQ/BT2020`, play normally.
- It currently stops at the **P5 repaired version** (for watching movies) by default.

To restore this set of switches after reinstalling the portable package: put the programs/shaders/scripts listed above back to the installation root directory,`shaders\`, and restore
`qml.p5\` and `qml.orig\` Two directories are enough (the content of the script is simple, just follow the table above, see the history of this file in git submission for the full text).

### 6.2 Why not make a "single exe full-featured version"

`VEYRA_ENABLE_REMOTEPLAY / MOONLIGHT / XBOX` Requires third-party source code and libraries that are not available on this machine:

- RemotePlay: chiaki-ng (**upstream project**, not submitted by this repository)`0e16950` + Recursive submodule + 2 patches, **also a clean copy** to
  `verify-chiaki-stage.py` Verify source; additionally Opus / OpenSSL / nanopb / Jerasure+gf-complete /
  curl / json-c / libevent / miniupnpc / SDL3 3.4.14 (static) All from the vcpkg tree, plus pkg-config.
- Moonlight: moonlight-common-c (**upstream project**, not submitted by this warehouse)`f900dd4` + Submodule enet/nanors + static OpenSSL.
- Xbox: vcpkg `x64-windows-static` libdatachannel + libjuice + usrsctp (including the author's overlay port patch).

This unit has been verified (`<user directory>`, `C:\Program Files`(x86), `D:\`Two floors,`D:\Projects`, `D:\share`, 
C:/D: top-level directory name) no vcpkg/chiaki/moonlight-common-c/libdatachannel/libjuice/
usrsctp/libcrypto.lib/libssl.lib/pkg-config.exe, also without the author's
`Veyra-2.0.0-dependency-source.zip`(538 MB); the path recorded in the author lock file is `<project directory>/deps/...`, 
This machine only has two drives: C: and D:. Therefore, the full-featured version must be connected to the Internet to download the dependent source code + install vcpkg + compile more than a dozen libraries (which takes several hours).

**Notice**:`VEYRA_ENABLE_DLSS_SR / DLSS_FG / NVOF` The three switches in this warehouse are **only declared and never used**
(After searching the entire warehouse, after excluding docs/ledger, there are only lines 53-55 of CMakeLists). It is a dead switch. It doesn’t matter whether it is turned on or off.
The only thing that really affects the function is `REMOTEPLAY / MOONLIGHT / XBOX`(This unit is OFF) and `EXPERIMENTAL_DLSSNR`(This unit is ON).

### 7. Build environment and dependency path (native, only for compilation, not into Git)

- Generator: Ninja (comes with VS); build directory `<old project directory>\build-nv`(**For new projects, please create a new build directory**,
  Copied from Veyra `build\` in cache `CMAKE_HOME_DIRECTORY` still `<old project directory>/...`, directly use the source code that will compile the old path);
  Load before configure
  `C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\Tools\Launch-VsDevShell.ps1 -Arch amd64`. 
- FFmpeg development package (header + import library, the author's patched DLL is still used during runtime):
  `<old project directory>\deps\ffmpeg\ffmpeg-n9.0.1-11-ge47273f4d9-win64-lgpl-shared-9.0`(Added `share/ffmpeg/FindFFMPEG.cmake`). 
  This package `bin\ffmpeg.exe` With **libplacebo**, it is the source of the standard answer for this verification of P5 color. Do not delete it.
- nv-codec-headers n13.0.19.0: `third_party_local/nvidia/nv-codec-headers-13.0`(including include/ffnvcodec).
- DLSS/NGX SDK **v310.7.0** (aligned to author 310.7 interface, from public github.com/NVIDIA/DLSS):
  `third_party_local/nvidia/DLSS-SDK-310.7`. 
- Optical Flow SDK **5.0.7** (installed, from NVIDIA Developer full package):
  `third_party_local/nvidia/Optical_Flow_SDK_5.0.7`(Including NvOFInterface/nvOpticalFlowCommon.h, nvOpticalFlowD3D12.h).
- FidelityFX/XeSS `third_party_local\{amd,intel}` This machine does not exist;`CMakeLists.txt` use
  `if(EXISTS ...)` Protection, if the missing part is just not compiling, configure will not fail.
- This time the actual configure(`build-nv`, Release, Ninja): 
  ```powershell
  cmake -S <old project directory>\Veyra-NRVideo -B <old project directory>\build-nv -G Ninja -DCMAKE_BUILD_TYPE=Release `
    -DVEYRA_BUILD_QML_UI=ON -DVEYRA_ENABLE_EXPERIMENTAL_DLSSNR=ON -DVEYRA_ENABLE_D3D12_DEBUG=OFF `
    -DVEYRA_ENABLE_DLSS_FG=OFF -DVEYRA_ENABLE_DLSS_SR=OFF -DVEYRA_ENABLE_NVOF=OFF `
    -DVEYRA_ENABLE_MOONLIGHT=OFF -DVEYRA_ENABLE_REMOTEPLAY=OFF -DVEYRA_ENABLE_XBOX=OFF `
    -DVEYRA_DLSS_SDK_ROOT=.../third_party_local/nvidia/DLSS-SDK-310.7 `
    -DVEYRA_NVOF_SDK_ROOT=.../third_party_local/nvidia/Optical_Flow_SDK_5.0.7 `
    -DVEYRA_FFMPEG_ROOT=<old project directory>-NV/deps/ffmpeg/ffmpeg-n9.0.1-11-ge47273f4d9-win64-lgpl-shared-9.0 `
    -DCMAKE_PREFIX_PATH="D:/Program Files/Qt/6.8.3/msvc2022_64"
  cmake --build <old project directory>\build-nv --target veyra_qml_ui -j 16
  ```
   (`D3D12_DEBUG=OFF` Align author x64-release preset; the last round of customized version is ON by default. )
- log:`<Installation directory>\logs\veyra-qml.log` Append writing is very large (>100 MB). When troubleshooting, the new part is taken based on the offset.
  Don't read the entire file into context. When you open a file containing DV you should see `[source-dovi]` Three lines: profile/route,
  Conversion instructions, constant forensics.

### 8. Customization function: HDR video source is converted to SDR first, and then RTX Video HDR is used - **Deleted on 2026-10-03**

> **Current situation: This function has been deleted** (custom `95ee5cd`, PR #14 on `e7879e0`). 
> After actual testing, I thought the effect was not good, so I changed it to **Division of labor according to film source**: SDR film source goes to RTX Video HDR, HDR film source goes to
> Native HDR10/Dolby Vision output + HDR brightness management for §4 #8.
>
> Reason for deletion (analysis conclusion, based on code): The interface contract of NGX TrueHDR is **RGBA8/sRGB input**
>  (`TrueHdrBackend.cpp` There is a hard check in it: not `R8G8B8A8_UNORM` Directly reject it, there is no parameter in it
> "Input is HDR" option), so to make it work, you must first do a "HDR → 8bit sRGB" conversion**.
> So the dynamic range at the front end of the link (input conversion) is suppressed by BT.2390 to the SDR white point and NR/super resolution/in the middle
> Frame generation is all done in the SDR space. It also undergoes 8-bit quantization before entering the model. Finally, the highlights are "guessed" by the inverse mapping of the model.
> Come back; and the network is trained on real SDR content, connecting it to HDR source is borrowing - **The effect is not good.
> It's structural, it's not that the parameters are not adjusted correctly**.
>
> What was deleted:`VideoHdrSettings::convertHdrSource` / `convertsHdrSource()`, 
> `hdrWorking()` and `convertVideoHdr()` Conditions, graph reconstruction and hot update determination, bridging
> `hdrSource` Parameters, logs and status copy,`VideoExportJob` Corresponding warnings, switches on list pages and node pages,
> i18n four copywriting, settings in test.
> **Reserved**: The four parameters of HDR→SDR (source peak/SDR reference white/exposure/highlight roll-off) - they still serve
> "HDR source → SDR output" path (the default value is bit-by-bit equal to the author's original hard-coded behavior).
> **Archive Compatibility**: The field in the preset library v7/user preset v28 continues to write 0 as a placeholder, and is discarded after verification when reading.
> Old defaults and old sessions are still readable, and the format and number of lines remain unchanged (the version number is not increased).
> Actual measurement: HDR film source `working=linear-BT709-scRGB-1=80nits`,none `[video-hdr]` run,
> The status shows "Native HDR input (RTX Video HDR only processes SDR sources)"; SDR sources still create TrueHDR normally;
> Preset bank/effects chain test all green.

The implementation and actual measurement records during the existence of the function are retained below for reference only. **Do not change it back**.

**Requirements**: The author's RTX Video HDR is only available on `!hdrInput` running, so the HDR10/Dolby Vision source uses native HDR10,
RTX Video HDR is not available. I hope that HDR video sources will also use RTX Video HDR (clearly choose "Option 1": the new parameters will apply to all
The HDR→SDR scene takes effect; the new switch is off by default; the changes are minimal and do not destroy the author’s original behavior).

**How to do it**: Instead of adding a new processing stage, let **Input Transform** first reduce HDR to SDR in this mode, and the workspace becomes
SDR, the later ready-made SDR → HDR can be run. The core only has two lines of judgment
 (`include/veyra/pipeline/EnhanceGraph.h`): 

```cpp
bool hdrWorking() const {return hdrInput&&hdrOutput&&!videoHdr.convertsHdrSource();}
bool convertVideoHdr() const {return videoHdr.enabled&&hdrOutput&&(!hdrInput||videoHdr.convertHdrSource);}
```

`hdrWorking()` Once changed to false, the input conversion will automatically do BT.2390 tone mapping, and the downstream NR/SR/frame generation/output will all remain the same.

**New parameters** (all in `VideoHdrSettings`, the default value restores the author's original hard-coded value bit by bit):

| Field | 默认 | scope | Notes |
| --- | --- | --- | --- |
| `convertHdrSource` | false | switch | HDR film sources also follow this path |
| `sourcePeakNits` | 0 | 0 or 400–4000 | 0 = Automatic (follow MaxCLL → Master → 1000) |
| `sdrWhiteNits` | 203 | 80–400 | The white spots on SDR turned out to be written to death. `203.0` |
| `exposureEv100` | 0 | −200–200 | Exposure, 1/100 EV |
| `shoulderPercent` | 100 | 50–150 | Highlight roll-off; 100 = original fixed knee point |

Exposure/Shoulder Stuffing of YUV Pass `toneMapParams.z/.w`(Originally empty, no **root constants are added**, still 60);
The 3 values of the RGB pass are appended after the palette block (`kHdrToSdrConstantCount = 3`, the pass 28→31, the upper limit of 60 is enough).
`HdrToSdr()` Add two input parameters, the default value is identity operation (`exp2(0)==1`, except 1.0, no-op clamp), so the author’s original
HDR→SDR output behavior is bit-for-bit unchanged.

**Two pitfalls I stepped on (both have been repaired and will silently fail, worth remembering)**:

1. `EngineController.cpp:192` use `sameVideoConfiguration()` Decide `settings.revision`, where we only compare
   `videoHdr.enabled`. The new switch is not among them → revision remains unchanged → take the path of "hot update parameters" → and
   `EnhanceGraph::applySettings()` Explicitly reject it (to rebuild the graph) → **The entire change is discarded, and the interface switch does not respond**.
   Repair: in `sameVideoConfiguration` inner handle `convertHdrSource` Also counts into the graph shape, and
   `requiresGraphRebuild` and `applySettings` Add one each (the former triggers a rebuild, the latter rejects hot updates).
2. `ChainSessionStore` The built-in default library is written as v7, but its decoding goes
   `PresetLibrary::parse(..., preserveLegacy=true)`, and the version limit was originally hard-coded `preserveLegacy?3:7` →
   **Verification failed every time the session was saved** (log `[ui-session] Mode session encoding verification failed and was not saved.`). Repair: give `parse`
   plus independent `maxVersion`(0 = keep original decision), chain session explicitly passes 7. Side Effect: Session written with new switch on
   The author's original version of the file cannot be read (it will return to the default and refuse to overwrite, without damaging the original file). Just turn off the switch and switch back to the author's version.

**Data compatible**:`PresetStore` Upgrade to v28,`PresetLibrary` After upgrading to v7, all fields are **appended** and can only be read in the new version.
Old presets/old settings/old sessions are still readable, and new fields fall back to their default values (off).

**There are only two places where the graph must be rebuilt** (there will be a pause of about 2 seconds): the new switch itself (to create TrueHDR functionality, change the workspace);
The 4 conversion parameters are hot updated and will not be rebuilt by dragging the slider.

**Actual measurement (2026-10-03, RTX 5080 + that DV P5 sample, using a temporary QML hook to call the same bridge function on the interface)**:

- The log appears after the hook:`[video-hdr] loaded nvngx_truehdr.dll` → `[hdr-tone-map] ... targetPeakNits=203
  exposureEv=0.00 shoulderPercent=100` → `[hdr-route] ... working=linear-BT709-SDR-relative
  output=PQ-BT2020-RGB10 toneMap=BT2390-luminance+neutral-ray-gamut-compression (HDR source converted
  for RTX Video HDR)` → `[video-hdr] evaluate 3840x2160`, that is, **HDR→SDR→RTX HDR→HDR10** full link run-through.
- **Turn on 2X frame generation and take effect at the same time**:`Applied revision=5 ... multiplier=2` + `[present-cost] generated=true`. 
- **Parameters and switches will be archived and restored after restart**: Change contrast to 199, change SDR white point to 250, restart, and the log will be
  `targetPeakNits=250` + `contrast=199` + SDR workspace, no more switching.
- **Control group (new data directory, switch off)**:`working=linear-BT709-scRGB toneMap=none`, 
  `video-hdr`/`hdr-tone-map` 0 times each, output HDR10 - consistent with the author's original behavior.
- There is no point in the log `ProPage.qml`/`NodePage.qml` QML error; only the author's original
  `DialogHost.qml:528/972/1343/1380 Unable to assign [undefined] to bool`(Both versions exist, not introduced this time).

**Known minor limitations** (Tell the user truthfully): When frame generation is turned on, the output package is fixed to HDR10 (original design by the author),
So the "HDR Output Mode" selector has no effect in this mode;`forceSdrPreview`(SDR preview) will cause the entire path to not execute;
`useHdrPreview` Still requires monitor HDR to be on.

### 9. Upstream PR and review round for Dolby Vision P5 (2026-10-03)

**Upstream status** (Be sure to read here first when deciding how to transplant in the future):

| PR | branch | content | state |
| --- | --- | --- | --- |
| [#13](https://github.com/Likely7/Veyra-NRVideo/pull/13) | `dovi-p5-fix` (6ed64e9 → c9b2359 → 78a5961 → f08934b) | #3/#4/#5/#6 of §4 of this document (P5 transformation + probe + review fix + verification record) | OPEN / MERGEABLE, replied to the author review |
| [#14](https://github.com/Likely7/Veyra-NRVideo/pull/14) | `hdr-source-route-and-brightness`(10 commits, branch tip `e7879e0`) | Build adaptation + HDR→SDR four parameters (exposure/shoulder/SDR reference white/source peak) + HDR brightness management of §4 #8 (including slider failure repair, clip 0.5–3.2, default intensity 50%) + session persistence repair; **§8’s "HDR source conversion" has been deleted according to user decision** (`e7879e0`) | OPEN / MERGEABLE; brightness and deletion of the submission information are **Chinese** (as required) |
| [#15](https://github.com/Likely7/Veyra-NRVideo/pull/15) | `home-clear-recent`(4d5802a, based on upstream `main`) | This document §4 #7: "Clear" button in the "Recent" list on the homepage (pure QML + 2 i18n, no C++) | OPEN / MERGEABLE, 1 commit, 2 files +74/−17 |

#15 Deliberately made **Pure QML** (`clearRecentFiles()` The upstream already has it), the author does not need to compile anything,
Bundle `qml/` It can be verified by overwriting the installation directory; if the upstream accepts it,`custom` #7 here becomes "already upstream".
Its content is `custom` The net result of the three submissions in #7 (898ccd1, cf555be, 12e2f87) are pressed into one submission,
In addition, re-insert the 2 i18n items in the order of the upstream directory.

Both PRs are based on upstream `main`, `custom` The corresponding implementations in are identical to them **file by file** (P5 related 4 files +
`tools/dovi_p5_probe/*` + `docs/DOLBY_VISION.md`), synchronously submitted: custom `727ee52`, `263153d`. 

**Three points from the author's review + our changes** (submitted c9b2359, synchronized to custom):

1. **Reject** when parameter is not available:`read()` Clear the status of each frame and use only the RPU of this frame for reconstruction; no RPU/the color block is empty/this decoder is used
   Unrepeatable plastic surgery method (MMR) → Stop with reasons and no longer return to ordinary YUV (that road must turn green). Status copy only by new
   `DolbyVisionP5Build::usable` Decided, **only say "convert by RPU" when actually converting.
2. `RepairContractTests` The old assertion (P5 → Unsupported) is replaced according to the new contract, and added: empty color block, mapping method not supported,
   Placeholder frames have nothing to do with playback history. Current 249/249.
3. Placeholder shaping changed to **unit mapping** + `open()/seek()` Clear status → The result of the same frame has nothing to do with the arrival mode (see §3.2.1 Actual measurement).

**Transplantation Note**:

- If the upstream merges #13: Delete lines #3-#6 in §4 of this document (replace it with "already upstream"), and keep only `custom` **increment** relative to upstream
  (There is currently no increment: the same code on both sides), and put `.p5`/`.orig`/`.p5prev` The hashes are refreshed as new builds.
- Compiling the branch #13 with the streaming option turned off also requires the QML in the first commit of #14 `#ifdef`
   (`VEYRA_ENABLE_REMOTEPLAY=OFF` hour `ps5SendLoginPin` does not compile)+ `MfVideoEncoder` wstring→UTF8;
  This machine is temporarily put on during verification and removed after verification. If the author requires merging, just move the one in #14.
- This repository **has no CI** (no `.github/workflows`, no check items will appear on the PR); all numbers are generated by the local machine.
  See the command and results `docs/DOLBY_VISION.md`. 

**To be added** (This document has not been registered yet, but `custom` Customizations that already exist in): field tables for default library v8/v9 and session v5/v6
(HDR brightness management has been registered in §4 #8, and the pitfalls of session persistence can be found in §8). Please make up for it the next time you organize your account.
