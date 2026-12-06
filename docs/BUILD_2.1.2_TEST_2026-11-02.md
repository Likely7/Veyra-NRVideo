# 2.1.2 Local main integration and test build

User authorization: Merge current fixes (including Claude) into main, build 2.1.2 for testing; does not include GitHub push or release.

## Integration scope

starting point main `8535791`. Currently 14 unsubmitted files have been preserved and submitted. `9e836ab` Then main is fast forwarded and merged without conflict. Previous branch tips such as dual super resolution/supersampling, NVIDIA low latency, RX7000, capture frame rate/audio/screen capture, frame generation rework, and VFG automatic regulation are all main ancestors, and there is no need to merge repeatedly. The latest Claude session did not continue to produce new changes after taking over.

Only Lecram's two suspended branches and the AverMedia diagnostic archive still contain independent commits and are not included in deliverable fixes; the old dirty working tree is protected in place. For complete branch/working tree status and original file SHA see `reports/codex-build-2.1.2-20261102/before.json`;The original patch and file ZIP are in the same task `archives`. pre-merge label `checkpoint/pre-main-2.1.2-20261102` Points to the original main.

New: User-selected adaptive capacity wait cap 3 ms, minimalist volume drag/keyboard/blank submission. Waiting for the **actual vertical synchronization rendering path** to take effect: automatic + VRR may also transfer to this path; normal automatic or allowed tearing will not use this queue. When outputting ≤80fps and using smooth anchors, follow the jitter and XeSS provider/stream/content de-retrieve the original path. Previously, the text "Only explicit vertical synchronization" was too narrow, and the actual path prevailed. Submission count does not equal scan display, and original on-screen estimate does not serve as proof of acceptance.

## Build and package

Project and display version 2.1.2, PE file/product version 2.1.2.0 for the main EXE. Reuse the existing Release build, concurrency 2, single time ≤900 seconds, sub-test ≤300 seconds. SDK/model does not enter the source code Git.

```powershell
python -X utf8 -B scripts/acceptance/build-recording-handoff.py --task codex-build-2.1.2-20261102 --root 'E:/项目/Veyra/worktrees/screen-recording-fix-20261022' --build-dir 'E:/项目/Veyra/build/claude-screen-recording-20261022' --reconfigure --label 2.1.2 --jobs 2 --option VEYRA_RDNA3_NETWORK_SOURCE_DIR=E:/项目/Veyra/deps/amd-rdna3-nr-20261029/prepared veyra_qml_ui veyra_amd_nr_worker veyra_live_timing_tests veyra_realtime_preview_tests veyra_presentation_worker_tests veyra_presentation_pacing_tests veyra_repair_contract_tests veyra_ui_i18n_tests veyra_effect_chain_tests veyra_nr_model_settings_tests veyra_preset_library_tests veyra_qml_quick_tests
python -X utf8 -B scripts/acceptance/package-2.1.2.py stage
python -X utf8 -B scripts/acceptance/package-2.1.2.py seal
python -X utf8 -B scripts/acceptance/package-2.1.2.py cold
```

The package uses the file-by-file manifest of released 2.1.1 as the donor and is not copied from the used application directory. Updated built EXE/worker/shaders, controlled QML/translations/descriptions. The NVIDIA package retains the existing running components; the AMD package retains the RX9000 lmxxf and adds the previously verified local RX7000 subset (RedDuke 1.3.0, 27-item list, original 310.9.16.0 network, fixed ZLUDA shim, kernel/cache/license and own host). There is no real driver/HIP SDK, and ZLUDA substitutes are not placed in the root directory of the main process; the release whitelist is not automatically expanded.

Before archiving, check each default running file hash, PE version/dependency, dual GPU package boundary, source code isolation, ZIP item-by-item SHA/size/CRC, and the actual cold boot/local playback after decompression uses independent configuration and PATH containing only system directories. RX7000/RX9000 real card inference is not replaced by the native RTX5070 cold boot.

## Corresponding source code

The source code of this application `Veyra-2.1.2-source.zip` Generated from the submitted source code snapshot of main;`Veyra-2.1.2-rdna3-network-source.zip` Contains actual prepared network source code and fixed source/modification manifest; see DELIVERY for SHA. No proprietary SDKs, DLLs, models or private configurations.

The source code corresponding to unchanged dependencies continues to use the verified fixed assets (the originals are already available locally, and large files are not copied repeatedly for testing):

- `Veyra-2.0.6-dependency-source.zip`: `4eccde6343d66e0511b641aaacc12b999e424738a383fcce268d762abb3dceb9`
- `FFmpeg-9.0.1-slices256-dav1d-zlib-source.zip`: `49db22049f072bd5448faa664aa736074dccfe6e72b4a933f673d8ae954b0bb6`
- `FFmpeg-9.0.1-deinterlace-module-source.zip`: `f993629b6587bac09d26c3b365b59f009edd01e539c79436aae7775fc4448152`
- `lmxxf-044-corresponding-source.zip`: `f83267c40fee6b36b183169e9e192089994628aa7b524357c8a0af5d4225070b`

For fixed public sources, see [2.1.1 Corresponding source code description](BUILD_2.1.1.md), the actual file is on this machine `archives/dependency-migration-cleanup-20261023/dependency-corresponding-source` and `releases` Corresponding version directory. Keep patched FFmpeg and all licenses, and don't pass off old vcpkg metadata as actual modified source code.

## Delivery record

output `E:/项目/Veyra/test-packages/codex-build-2.1.2-20261102`, NVIDIA/AMD two complete ZIPs and directly bootable directories, with application/network source code and SHA256 attached. Test results, failures and protection verification with `E:/项目/Veyra/reports/codex-build-2.1.2-20261102/FINAL.json` subject; this plan is not a certification. The official public version is still 2.1.1 and has not been pushed/released.


## 2026-11-02 Actual completion results

product snapshot `47b5e84`, main already contains merge fixes `9e836ab`. The above 12 target builds passed in 87.8 seconds; 8 combinations/settings passed, QtQuick132/0/1 was skipped, 2718 translations were missing and there were 0 placeholder issues. During VFG operation, automatic control switching, DLSS request 6X, and XeSS2X three sets of actual providers are generated and exited cleanly without D3D12 errors; this is a short test function regression, not a throughput/display delay guarantee. The CPU overlaps with QtQuick but there are no other Veyra tests in the GPU phase. Compression overlaps with the GPU and its time is not quoted for performance conclusions.

NVIDIA ZIP 676470641 bytes, 1634 payloads; AMD ZIP716404207 bytes, 2260 payloads (including 27 RX7000 subsets), main EXE SHA256 `7f9ee826282a5e86698853a833978475632b3f034e9bf76b37db2d56d7880723`, two packages of PE files/product version 2.1.2.0, ZIP by file size/SHA/CRC passed. The independent source code ZIP is 73378474 bytes, and the actual prepared network source code is 29191 bytes. The 4 unchanged dependency corresponding source code files are verified in situ one by one by SHA, and large files are not copied repeatedly.

Cold start re-decompression from the verified ZIP, minimum PATH, independent configuration, warm-up/recovery turned off: NVIDIA/AMD each exited 0 in about 10.5 seconds, local playback submitted 214/222 real frames respectively, no QML/D3D12 errors; this is still a cold start with the default effect of RTX5070 turned off, and does not pretend to be an AMD7000/9000 real card inference. After the two decompressed copies were confirmed to be completely consistent with the reserved directory by SHA, the native PowerShell deleted them, and the total logical bytes were 2623969881; no net physical recovery was measured. End-user package directory, ZIP, source code, SHA and evidence retention.

Stage Correction: Initially `py_compile` Generating a single untracked pyc caused the stage's clean source code check to be correctly rejected; after checking the absolute path, only the self-generated file was deleted, and then the stage was successful, and the source code ZIP had no pyc/test cache. The verification rules are not modified to bypass the inspection. The new 27 models/compatible components come from a fixed subset of previously authorized local research and development, and the original default running components remain unchanged; there are no newly released authorized extensions.

output root directory `E:/项目/Veyra/test-packages/codex-build-2.1.2-20261102`;Independent startup script `launch2.1.2-NVIDIA-test.cmd` / `Start 2.1.2-AMD test.cmd`,use `tests/codex-build-2.1.2-20261102/interactive-*` configuration. The original shared development run directory has also been updated, and the old real configuration and all old dirty tree protection verification can be found in FINAL. Subsequent submissions will only supplement the documentation, and the user package source code snapshot and product binary still correspond to 47b5e84; it has not been pushed/Release, and the public official version is still 2.1.1.

## 2026-11-02 Repackage: Add automatic elimination of duplicate frames and repair (Claude)

After the actual test of deduplication and repair, the user requested "merge the repair into main and then repackage 2.1.2". For fixes, see [Execution Record](DEDUP_PRECISE_2026-11-02.md): Full screen deduplication allows about 5 millionths of out-of-bounds components and deletes 64×36 discarded frames in the picture. The version is still 2.1.2 (PE 2.1.2.0).

- New packages are output to `E:/项目/Veyra/test-packages/claude-build-2.1.2-dedup-20261102`, task name `claude-build-2.1.2-dedup-20261102`. 
- `package-2.1.2.py` Increase `--task` Parameter, if not passed, it will still be the original task name.
- The first 2.1.2 package directory of the Codex above is left intact, including the files generated when the user runs it. `runtime_local/user-data-2.0.0`. 
- The steps are the same as above:`build-recording-handoff.py --task claude-build-2.1.2-dedup-20261102 ...`, then execute `package-2.1.2.py --task claude-build-2.1.2-dedup-20261102 stage|seal|cold`. 
- Contract, QtQuick, and GPU short tests continue to use the same set of Codex checks.

Actual results (2026-11-02):
- **Submit**: main `30337c8`→`a90b4a9`(Monitoring records not submitted by Codex should be submitted separately as they are) →`358be8c`(Removal and repair), fast forward and merge; the product source code snapshot is`358be8c`. 
- **Build**: 61.5 seconds for 12 targets, receipt head `358be8c`,dirty=false. Main EXE SHA256 `33d8e615666365ba…`, both packages of PE files/product versions are 2.1.2.0.
- **examine**:
  - All 8 combinations were passed; QtQuick 132/0/1 (1 item was skipped).
  - The three groups of GPU short tests (VFG switching automatic control during operation, DLSS 6X, and XeSS 2X) all exited at 0 and had no D3D12 errors. During this period, the user's own Veyra test instance was running. This was a short function test and no performance comparison was made.
- **Pack**:
  - Stage 20 seconds, two packets passed.
  - seal 147 seconds: NVIDIA ZIP 676472179 bytes/1634 items; AMD ZIP 716405735 bytes/2260 items (including 27 RX7000 subset); item size/SHA/CRC passed.
  - The source code ZIP is 73389714 bytes, and the network source code is 29191 bytes.
- **Cold start**: Re-unzip from ZIP, minimum PATH, independent configuration. NVIDIA/AMD each exited 0 in about 10.5 seconds, and local playback submitted 214/222 frames respectively, with no QML/D3D12 errors. This is still a cold start with the RTX5070's default effect turned off, and cannot replace AMD's real card inference.
- **Cleaning**: The two decompressed copies are checked SHA by SHA and then deleted. The total logical bytes are 2623978645.
- **Old package protection**: Codex’s first 2.1.2 package directory, including the 7 configuration files and 4 ZIPs generated by the user when running, are all consistent with the pre-packaging snapshot byte by byte.
- **Shared development run directory**: only replaced`veyra_presentation_pacing_tests.exe`. of which`veyra_qml_ui.exe`Occupied by the test instance currently being used by the user, it is still an earlier build of the same source code`fb1e3ad7…`. 
- **deliver**:`E:/项目/Veyra/test-packages/claude-build-2.1.2-dedup-20261102`, containing two packages of directories, ZIP, source code, SHA256, DELIVERY.json, and startup script`launch2.1.2-NVIDIA-test.cmd`/`Start 2.1.2-AMD test.cmd`(Separately configured in`tests/claude-build-2.1.2-dedup-20261102/interactive-*`). 
- receipt:`E:/项目/Veyra/reports/claude-build-2.1.2-dedup-20261102/FINAL.json`. It has not been pushed/released, and the official public version is still 2.1.1.
