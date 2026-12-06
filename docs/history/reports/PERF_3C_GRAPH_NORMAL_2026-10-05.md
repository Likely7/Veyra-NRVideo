# 3c complete picture normal load comparison

Same B2d product EXE, M1 Natural Video, RTX5070/616.56, F95 Lecram NR, dual-layer 1080p NR, DLSS SR 4K, DLSS 2X/3X, normal process GPU priority. No additional GPU competition programs are started, and no video memory pressure is exerted. Three rounds of DIRECT normal, COMPUTE normal, and COMPUTE+DIRECT HIGH are interleaved. The 18/18 product exit and effect identity check passed; all EXE/DLL/QML tests have SHA unchanged before and after. The original settings, identities, commands, logs, timing.csv and exceptions are all retained.

| Magnification / Queue | Last layer NR rolling P95 median ms | Enhanced interval rolling mean median ms | Success software Present interval P99 median ms | Maximum interval range of three rounds ms |
|---|---:|---:|---:|---:|
| 2X DIRECTNormal | 7.363 | 21.386 | 17.2667 | 73.117–79.0399 |
| 2X COMPUTENormal | 6.595 | 19.477 | 17.2431 | 68.0892–75.5360 |
| 2X COMPUTE / HIGH PRESENT | 6.415 | 19.236 | 17.2641 | 73.0872–76.6468 |
| 3X DIRECT normal | 7.236 | 23.330 | 11.6395 | 71.7813–78.5822 |
| 3X COMPUTENormal | 6.545 | 21.542 | 11.6505 | 71.9619–76.4113 |
| 3X COMPUTE / HIGH PRESENTATION | 6.163 | 21.190 | 11.6600 | 75.9802–77.3189 |

The median reduction in the COMPUTE normal enhancement interval is 8.93% (2X)/7.66% (3X). This is not pure model arithmetic, physical display latency, or full-product speedup; the NR field is still only the last layer and cannot be multiplied by the number of layers to serve as the total time. The presentation of P99 is basically unchanged; HIGH does not have a stable presentation income, so the default of HIGH continues to be rejected.

All source frames have a skip count of 0. 2X generates expired 2 each round; 3X DIRECT each round 3, COMPUTE normal 4/4/5, HIGH 4 each round; this difference is not hidden. The maximum fragment of UI Timer is 83ms. It cannot pretend to be a rendering frame rate or prove that there is no stutter in the whole process. Most rounds still have about 98-109ms engine loop at source frame 303/304, graphSubmit is about 66-77ms; both DIRECT/COMPUTE, R0 root cause continues to be investigated.

Order:`py -3.11 -B scripts/perf/nr-graph-normal.py B2d B3c-graph-normal-v1`. Original 18 rounds:`E:/项目/Veyra/logs/perf-nr-20261004/B3c-graph-normal-v1-*`; Summary`B3c-graph-normal-v1-summary/comparison.json`, `per-run.csv`, `artifacts.json`. The current computing queue is still a candidate for test environment variables and has not been automatically expanded to AMD/VFG/FSR/XeSS/HDR/node mode; the production entry can only be retained after queue migration/backend rollback/preheating/recent instance cache acceptance.

## Production access candidates and acceptance boundaries

Automatic COMPUTE only admits the tested PCI 10DE:2F04, file 1920×1080, dual-layer non-time domain 1080p NR, Lecram selection, DLSS SR 4K, DLSS2X/3X, NVOF, SDR list map. Other devices, captures, images, HDR, VFG/FSR/XeSS, node graphs, temporal NR and other sizes retain DIRECT and do not extend support commitments with 5070 evidence. There is no new HIGH default or tampering with the runtime library/driver. This combination of evidence will need to be supplemented to expand access in the future.

The queue is only switched after the empty graph is rebuilt: first create a replacement allocator/list/timestamp resource, and after success, empty the old queue and then exchange it, retaining the same fence increment value. If it fails, the old DIRECT will be retained and cannot be reduced to no effect to pretend to be successful; if it fails to return to DIRECT, the old configuration will be restored or the report will stop. Queue changes evict the latest graph, single NR cache/warm up still uses the original DIRECT, without destroying the retained optimization. Fixed DIRECT type error when discardRecording fails to rebuild the list. The directed native frame-by-frame full-image/PTS test includes 4 round-trips, ten incompatible admissions, and queue creation failure rollbacks. The real Qt rechecks the backend switching; the results have not been passed yet.

Build v1/v3 passed. The new fixture in v2 mistakenly writes the non-existent Fsr3 enumeration, causing compilation failure. It is changed to the existing Fsr; the log build-queue-admission-v2.log is retained. The new test is only run on the E disk to isolate the profile and product, without any pressure or user application modification.

## Queue migration with real UI results

`nr-queue-migration.py B2d B3c-migration-v1`Nine groups (DIRECT/automatic/injection creation failed, three times each) passed, 864 real + 414 generated = 1278 full image SHA/size/PTS line-by-line consistent, A-A difference 0; four queue round-trips per automatic process, fence strictly incremented (final 453), D3D12 debug errors/device removal 0. Each process passed the ten incompatible access checks. Injecting E_OUTOFMEMORY only verifies the error branch and does not pretend to be a real resource exhaustion or device removal test; it does not create video memory pressure.

Real Qt: FSR3.1 `B3c-queue-ui-v3-fsr3/phase-review.json`, XeSS `B3c-queue-ui-v4-xess/result.json`, VFG `B3c-queue-ui-v5-vfg/result.json`pass. The actual queues of each group of eight stable enhancement stages are COMPUTE, DIRECT, COMPUTE, DIRECT, DIRECT, COMPUTE, DIRECT, COMPUTE, covering DLSS2 → other providers → DLSS3 → FG off → color adjustment on/off → time domain on/off and stop. All NR/SR/FG effects are truly enabled, and there are no SDK/debug/exit errors at the end. Single NR warm-up/caching has not changed admission, full R0 is still pending.

Preserve failure evidence: The v1 script writes the UI backend as fsr (actually fsr3), and the script still changes the settings after exiting, causing a failure to create the swapchain and C0000005 on exit; the crash is not reproduced after the assertion is terminated, but the exit/rebuild race column R0 is not considered fixed. v2/v4-VFG asserts that the FG is checked prematurely when two adjacent reconstructions have not completely generated frames, and instead waits for the actual 3X/stable valid state, the 18-second hard timeout does not cover up the permanent failure. The original v3-FSR receipt was misjudged according to the fixed seven queue changes: there was actually a legal COMPUTE diagram between the two UI requests, with a total of nine changes; the original false receipt was retained, and the new phase-review was independently reviewed according to the stable stage, and all eight-phase queues were correct. Original logs or receipts are not deleted/overwritten. This regression does not prove that the switch is stall-free, and the rebuild still costs about 1.6–1.9 seconds.

Conclusion: The automatic COMPUTE with limited access is retained, and about 8% of the enhanced interval income is limited to the tested combination; HIGH is not used as the default, and other devices/combinations are still DIRECT. The source code is archived node by node, and the R0 final product return is not yet complete.
