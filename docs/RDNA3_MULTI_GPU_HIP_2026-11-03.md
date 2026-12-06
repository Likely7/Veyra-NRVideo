# RX7000 NR: When using multiple GPUs, the working process only looks at the selected graphics card (2026-11-03, Claude)

User: "Just fix it." See for troubleshooting `E:/项目/Veyra/reports/claude-rdna3-nr-field-20261103/FINDINGS.md`. 

## reason

Field machine: RX 7900 XTX (gfx1100), and Ryzen core display (gfx1036). The device sequence of HIP is core display No. 0 and independent display No. 1.

RedDukeDev/ZLUDA `b135e23` There are at least two places where HIP device number 0 is used by default:
1. **LUID reported by NVAPI**: The LUID reported is the LUID of device No. 0. Therefore, NGX rejects the graphics card architecture and returns 0xBAD00001. Codex is already in `b27c0df` repair.
2. **The stream used for clearing was built on the wrong device**:`Context::new` Build first `alloc_stream`, executed after `hipSetDevice`, so this stream is built on core display. every time `cuMemAlloc` This core graphics flow is used to clear the independent graphics memory. The field worker process exited just after NGX applied for the 108.6 MB weight.

## change

- **`include/veyra/pipeline/Rdna3HipDevices.h`(new)**:
  - read `hipDeviceProp_tR0600`:name at offset 0, LUID at offset 272, gcnArchName search by prefix.
  - Match devices by LUID. If there is no or non-unique device, it will be considered as a match failure.
  - Define the output format and parsing method of detecting child processes.
  - Start the probe subprocess: inherit only its own output pipe, with a timeout of 15 seconds.
  - use `SetEnvironmentVariableW` add `_wputenv_s` Setting `HIP_VISIBLE_DEVICES`. 
- **`src/pipeline/Rdna3NrWorker.cpp`**: 
  - Loading `amdhip64_7.dll` Called before `selectHipDevice`. It uses the same exe `--hip-probe` Mode lists devices. Only when there is more than one HIP device and the LUID of the selected adapter uniquely matches, the remaining devices will be hidden.
  - Already set outside `HIP_VISIBLE_DEVICES`, `CUDA_VISIBLE_DEVICES` or `GPU_DEVICE_ORDINAL` , the original settings are retained.
  - When the detection fails, all devices remain visible and behave the same as before, and will not exit with an error.
  - The device list and selection results are added to the log; the diagnosis phase is added `hip-device-selection`. 
- **Test**: New `tests/integration/Rdna3HipDevicesTests.cpp`, and in `CMakeLists.txt` Add target to `veyra_rdna3_hip_devices_tests`. 
- **Unchanging parts**: The main program, protocol, model, ZLUDA, translation cache, driver and configuration have not changed. worker for contract testing (`VEYRA_RDNA3_CONTRACT_WORKER`) does not include these changes.

## Verification (native RTX 5070 + AMD GPU gfx1036; no HIP 7, no RX7000)

- **Build**:`build-recording-handoff.py --task claude-rdna3-hip-visible-20261103 … --option VEYRA_RDNA3_NETWORK_SOURCE_DIR=…/prepared`, 4 targets were built and took 43.7 seconds.
  - `C4005 WIN32_LEAN_AND_MEAN` The warning already exists, it was not introduced this time.
- **`veyra_rdna3_hip_devices_tests`(Unit)**: 15 passed, 0 failed.
- **`veyra_rdna3_hip_devices_tests --hip C:\Windows\System32\amdhip64_6.dll`**: 19 passed, 0 failed.
  - Really detectable `index=0 luid=0x16583 arch=gfx1036`, this LUID is consistent with what DXGI reports, indicating that the offset of 272 is correct.
  - After setting the serial number in-process, before loading the HIP, only the selected device remains.
  - After setting a serial number out of range, the number of devices becomes 0. Description HIP on Windows does read this variable.
- **`veyra_amd_nr_worker.exe --hip-probe`**: 
  - For HIP 6: 1 device listed, exit code 0.
  - This machine does not have HIP 7: Output `load-failed-win32-126`, exit code 2.
  - If the number of parameters is incorrect, 2 will still be returned.
- **`veyra_rdna3_worker_diagnostics_tests`**: 14 passed, 0 failed.
- **Not running**:`veyra_rdna3_nr_contract_tests`. it depends on `veyra_pipeline`, and this change does not enter the contract test worker.
- **Has not been inferred on the RX7000 real card**, requires field user confirmation.

## deliver

`E:/项目/Veyra/test-packages/claude-rdna3-hip-visible-20261103/Veyra-2.1.2-RX7000-NR-multiGPU-fix2.zip`

- The SHA256 of the worker in the package is `eb012a1c…`; NVAPI still uses Codex `a7adb043…`. Also includes crash collection scripts, licenses and source code patches.
- The source code patch is based on the public v2.1.2 source code ZIP, which has been replayed and compared file by file.
- receipt:`E:/项目/Veyra/reports/claude-rdna3-hip-visible-20261103/FINAL.json`. 

branch `claude/rdna3-hip-visible-20261103` Codex based `77fcd89`, the independent work tree is `worktrees/rdna3-hip-visible-20261103`. Changes have not been committed, merged, or pushed.
