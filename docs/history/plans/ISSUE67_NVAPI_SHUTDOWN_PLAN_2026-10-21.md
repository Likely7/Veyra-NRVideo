# #67 NR exit stuck fix

User stopped Lecram and instead fixed Likely7/Veyra-NRVideo#67. Isolated implementation from nrvideo/main 4ae285b in codex/issue67-nvapi-shutdown-20261021, archived checkpoint/pre-issue67-nvapi-shutdown-20261021; Lecram, fullscreen and other tasks remain.

## evidence and boundaries

The report is RTX3090, 616.92, SF310.9.16. After shutting down, wait 20 seconds and be terminated by watchdog. The log ends with snippet module freed, but the same report states architecture rewrite not installed. This version policy is returned earlier than NVAPI loading, archLookupSlot_ is empty, so hadAmpere=false, ClearAmpereContext is not executed. The blocking calls and cross-process legacy states identified by the author have no stack proof and cannot be used as confirmed root causes.

The old compatibility path does exist for image-by-image FreeLibrary(nvapi64.dll); SF's NR/NGX may also hold this driver module. Fix the hidden life cycle risks of loading, and record the previously undifferentiated adapter termination, core retention check, and Shutdown1 external call separately. When reproducing, the thread stack of the corresponding stage must be used, and cannot be guessed based on the last log alone.

## implement

1. Before loading the NR DLL, load it once and PIN the system NVAPI via an absolute System32 path. The first concurrent call is executed only once; subsequent calls return the borrowed handle. It will not be unloaded in the destructor, nor will it call the global NvAPI_Unload, and will not change the driver/file/model. Explicitly reject NR on loading or pinning failure and do not falsely report success.
2. The old Ampere context only borrows this handle. Failure rollback/normal uninstallation cleans up the image pointer and IAT, and still releases NR features, parameters, NR modules, NGX cores and GPU textures normally. The SF version still does not install schema overrides. Module references/video memory are not accumulated per graph.
3. Add paired logs in the shutdown phase, retain 20 seconds of protection, and do not change UI refresh, frame generation/color/capture/scheduling.
4. Actual system NVAPI concurrency/consumer release/PIN regression, old NR compatible installation/restore loop, SF/original actual video and runtime switching, shutdown and restart. Single test ≤300 seconds, build ≤900 seconds, concurrency 2; local 5070 cannot represent 3090 acceptance.

Windows PIN contract: https://learn.microsoft.com/en-us/windows/win32/api/libloaderapi/nf-libloaderapi-getmodulehandleexw (fixed module is retained until the end of the process). Only the driver module mapping is retained, NR feature/video resources are not retained, and there is no guarantee that the internal Shutdown of the third-party driver will not block.

All builds, tests, logs, temporary files and archives: E:/项目/Veyra/{build,tests,logs,tmp,reports,archives}/issue67-nvapi-shutdown-20261021. Only local repair/verification, not compatible with main/push/publish/comment/shutdown, no agent will be sent. Results supplement WORKLOG.

## Actual acceptance

2026-10-21, native RTX5070 / 616.56, independent build 7 goals passed (241.2 seconds, Ninja concurrency 2). Order:`py -3.11 -X utf8 -B E:/项目/Veyra/tmp/issue67-nvapi-shutdown-20261021/build.py`;which calls this tree `scripts/acceptance/claude-beauty-build.py --task issue67-nvapi-shutdown-20261021 --label 2.1.0-issue67 --template-cache E:/项目/Veyra/build/bilibili-2.1.0-20261019/CMakeCache.txt --parallel 2`, pass in the following table targets and veyra_qml_ui item by item.

Private run directory `E:/项目/Veyra/tests/issue67-nvapi-shutdown-20261021/app`, only borrowing the running components of the published package, the configuration is copied independently, and the real user preferences are not copied. The single test command and receipt are in `logs/issue67-nvapi-shutdown-20261021/checks-20261021-223100/receipt.json`(All paths are relative to E:/项目/Veyra). The execution script is the same task tmp/checks.py; all single tests are ≤14 seconds.

| Test target | result |
| --- | --- |
| veyra_nvapi_lifetime_tests | 8 threads first race, 512 borrows, 64 pairing load releases, PIN is still valid after additional releases, system path is correct, exit 0 |
| veyra_nr_ampere_tests | Actual old 310.8.0 module, compatible with IAT installation/restoration 3 times, repeated unload, system functions unchanged, exit 0; NR not executed in 30 series |
| veyra_nr_runtime_assertion_tests | Version/architecture policy assertion passed, SF310.9.16 still follows the real architecture |
| veyra_nr_model_settings_tests | Model switch/preset/session with AMD settings regression passed, failures=0 |
| veyra_nr_core_cache_contract_tests | Real NGX parameter capacity failed/borrowing refused/rebuilding/final shutdown passed, parameters reset to zero, deviceRemoved=0; Shutdown1 successful, 48.400ms |
| veyra_nr_runtime_switch_tests ×2 independent processes | GTA6 4K input, SF performance/old model/original switching all infer and save the actual output; NR is directly turned on and stops at 233.588ms and 201.799ms; reopen the video in the same process and stop NR again successfully, and the process exits normally 0 |

The two real video processes each load/fix NVAPI only once, complete NR uninstallation 5 times respectively, complete NGX Shutdown1 returns 4 times (35.943–43.705ms), and bypass SF architecture compatibility 4 times each; no engine-hang. The actual output of the 8 pictures is all 3840×2160 and non-black frames (only verifying that the output is valid, not claiming improvement in image quality). The SHA of both donor and private NR DLLs remains unchanged, and no runtime library bytes are changed.

Result index:`E:/项目/Veyra/reports/issue67-nvapi-shutdown-20261021/final.json`;Build log `logs/issue67-nvapi-shutdown-20261021/build-20261021-222653/`. The source changes only include the NR driver module life cycle and shutdown logs, do not increase frame-by-frame processing/waiting, and do not change the UI frequency, GPU priority or 20-second watchdog. What PIN retains is a fixed copy of the NVAPI module mapping; NR models, features, parameters, textures and NGX cores are still released, instead of retaining video memory resources to avoid problems.

During the acceptance process, a summary script failed to read the mixed encoding log according to strict UTF8 (UnicodeDecodeError); instead, the original file was retained, the ASCII stage fields were read with fault tolerance, and the summary passed without re-running or modifying the original results. The FFmpeg packet corrupt/Invalid NAL size text appeared when the video was stopped for the first time, but did not appear in the second round; both restarts were normal and the engine failed was not triggered. There are also existing swscaler d3d12 input warnings. This round does not change the decoding path, nor does it claim to repair these words.

**Limitations**: There is no RTX3090 or 616.92, the original 20-second blocking is not reproduced on this machine, and there is no dump for this user. This change is for the repair and SF path protection of identifiable uninstall risks. It cannot be claimed that the original user root cause has been confirmed or 3090 has been completely repaired. If the original machine still reappears, use the new paired logs to distinguish NR uninstallation, core device health check, and Shutdown1, and take the corresponding thread dump to avoid continuing to guess the internal behavior of the driver. The test package has not been released, the main has not been merged, the issue has not been pushed, and the issue has not been closed.
