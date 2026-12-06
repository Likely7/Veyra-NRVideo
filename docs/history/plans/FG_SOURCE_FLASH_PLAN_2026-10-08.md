# Frame generation + source timestamp flash black troubleshooting

User provided `veyra-qml(41).log` For mobile phone recording, the report flashes black when frame generation is turned on and the source timestamp is used, but does not flash when frame generation is turned off or capture 60→30 is used. The current stage is to locate the fault; the hypothesis will not be written into a product fix until there is a reproducible root cause.

## scope and preservation

- Read-only checks real logs, recordings, current shared graph/presenter, GPU fence, and history reset; standalone diagnostics only add pixel samples and do not change frame generation algorithms, admissions, source timestamps, or display policies.
- The product base is corresponding to the current main `71723e0249a17764696796fd204a6eb69d6da276`;main document tip `dbfceab` Keep. Build from this tip `codex/fg-source-flash-20261008`, only diagnostic source files/startup scripts/logging are saved; there are no product fix merges or new release authorizations.
- The original desktop workspace, other work trees, release/candidate packages, SDK/DLL/models, drivers and user configurations are maintained. Does not dispatch agents, create stress or compete for GPU load. Test serial and single process ≤300 seconds.
- All output in `E:/项目/Veyra/{reports,tests,logs,tmp,test-packages}/fg-source-flash-20261008`. The runtime shares a read-only hard link to the original, with only one task-specific GUI run directory; configuration, cache, and log isolation.
- `pre-document-state.json` Fixed 35 original working trees/495 dirty files before creating this round of document working trees. This baseline does not pretend to be a start-up snapshot before tool troubleshooting; the preservation of previous product static libraries/source codes/candidates is based on actual builds and use case receipts as evidence.

## execution and judgment

1. Segmented by process, settings revision, frame generation backend, content pacing, distinguishing between manual rebuilds, scene switches, generated frame invalidation/expiration, and real device/Present errors.
2. Check the mobile phone video frame by frame to confirm whether the entire screen is black flash; do not infer the physical black flash duration from the 30fps video, and do not directly hard align the mobile phone creation time with the application log.
3. Independent native EXE reuses the current product static library. For 4K P010/PQ inputs that are determined to be non-black, compare source 60/spacer 30, repeat/still content, optical flow backend, and original NR paths. After Draw, only nine distribution positions are copied to the GPU, and they are read once at the end; no waiting for the CPU frame by frame.
4. If the machine does not reproduce, provide a real QML player diagnostic EXE, and simultaneously sample "enhanced original frame/generated frame into presenter's texture" and "swap chain buffer after Draw". Save source ID, epoch/revision, PTS, wall time, buffer index and commit fence. Use known black point positive examples to verify that the detection is effective.
5. The field reappears for 15-20 seconds according to the original settings and is closed. After obtaining the pixel and event CSV, positioning: the input is black → continue to check graph/provider/handover; the input is normal but the buffer is black → check blit/descriptor/resource reuse; both are normal but the field screen flashes black → check the window, mask, composition, driver and display path after submission. This last situation cannot be directly blamed on the TV or the driver.
6. After a stable recurrence, minimal repairs will be implemented and matching A/B will be performed; the software short test of the native 5070 does not replace the 5090/Magewell/LG HDR real card acceptance.

## Completion threshold

This round of diagnostic delivery requires passing the construction and startup, detecting blackfield positive examples, maintaining the original package/original working tree, and faithfully recording untested boundaries in documents. The threshold for product repair is: field recurrence → positioning → minimum repair → regression with the same settings, which is currently not met.

The current results can be found in [Troubleshooting Report](../reports/FG_SOURCE_FLASH_REPORT_2026-10-08.md). 
