# 2a: NGX core reconstruction baseline and reuse experiment

## Actual measurement before optimization (A)

Starting point product source code `8cdc612120cbf23ba116a33c3cb0a53e2043f718`; Actual product EnhanceGraph, RTX5070/616.56/Lecram NR SHA256 F95FEB54137EA11979F9B4EC4F00AFD84B5C98A5624D3388FBF6A87714A39FCC. The first three frames of M1 are fixed, 20 reconstructions per round, and each set of three independent rounds. CPU create/destroy includes necessary GPU waiting, and pixels are read back outside the timing period; there is no actual Present and cannot be regarded as the maximum rendering interval of the interface.

| Group | Creating the median of three rounds takes ms | Median range of each round ms |
|---|---:|---:|
| NR open (only open during switch alternation) | 1569.935 | 1561.335–1577.420 |
| NR off (off only) | 39.020 | 38.791–39.377 |
| SR switch (NR always on) | 1411.975 | 1395.785–1561.080 |
| NR layer number 1/2/3 | 1462.380 | 1459.055–1490.710 |
| NR size native/720/480 | 1351.520 | 1350.655–1352.670 |

Four groups total 240 reconstructions/720 source frame processing: 12/12 native exit0, D3D12 debug error0, the device is normal, and the actual NR/SR Evaluate number is consistent with the configuration. Each group saves 20 complete RGBA images in each round; the corresponding images of r1/r2/r3 with the same configuration are exactly the same byte by byte (80/80 images, repeated comparisons twice, all have 0 differences). This is the noise floor for subsequent candidate outputs, and "close" cannot be used instead of identical.

Original evidence:`E:/项目/Veyra/logs/perf-nr-20261004/A-rebuild-v1-summary.json`,each `A-rebuild-v1-{nr,sr,layers,sizes}-r{1,2,3}/` rebuild.csv, engine.log, console.log, result.json and frame-0..19.rgba in. native EXE SHA256 `2d71772f8d59bf063f2b48504ce6e1f4430566f5e815547d7b0bf42a56305e27`; `nr-build.py A build-A-rebuild-v1 veyra_nr_rebuild_benchmark`, `nr-rebuild.py A A-rebuild-v1` Both exit0. Transmit memory data is kept in CSV and does not mix DXGI per-process usage with nvidia-smi full card usage.

## Candidate range

First, only keep the NGX core under the same device, the same runtime, the same NR module and the same frame generation configuration; functions and parameters are still released. Device removal, initialization failure, runtime/frame generation configuration changes, or unreleased parameters clear the core. The Ada/Ampere patch session will keep the original process intact and will be expanded after the real card is verified. Candidates must support the same binary `VEYRA_TEST_DISABLE_NGX_CORE_REUSE=1` In contrast, the sequence of parameter destruction and final core shutdown must be checkable.

The candidate places the core owner in the device session of the EngineController, and the Graph uses shared borrowing; there is only one copy of the cache, and the next prepare is rejected when the borrower has not released it. All parameters of the old graph are retained only after they are released and the device is normal. Normal Graph consumers are not enabled by default. The NR adapter is still loaded/released on every rebuild, whether it is allowed to re-Init_Ext while retaining the core must be tested. benchmark tests with explicit cache injection, B-off the same EXE environment switch; final shutdown occurs before device destruction. The benefits have not yet been measured at this time; the above times are all pre-optimization data.

## First candidate A/B/B-off results

`fbaffeb10158d3bea63f53b1d913b18182e694f1`, a new 479 steps to build exit0. Four groups of 20 times each × three rounds, B12/12, the same B EXE closed cache 12/12 is effective; a total of A/B/B-off720 reconstructions. The following table excludes the first cold creation of each process, takes the median of each round of warm creation, and then takes the median of the three rounds; when NR is on, only take the 39ms of the basic player to avoid mixing in.

| Group | A ms | B ms | B-off ms | Decrease to A |
|---|---:|---:|---:|---:|
| NR open | 1569.510 | 386.758 | 1563.090 | 75.36% |
| SR switch | 1409.580 | 415.158 | 1580.430 | 70.55% |
| 1/2/3 floors | 1456.600 | 544.314 | 1701.260 | 62.63% |
| Native/720/480 | 1348.730 | 403.039 | 1596.630 | 70.12% |

The complete output of 240 pictures round by round is the same for A, and the B-off 240 pictures are also the same; A repeats itself consistently. There is no PSNR tolerance used to mask pixel differences, the same pixel mathematically has PSNR=∞, SSIM=1; this is not a video encoding export comparison that has not yet been performed. Each round of Core Init/Shutdown: NR group A and B-off 10/10, other groups 20/20, all groups B 1/1, liveParameters=0, missing parameter warning 0, debug0, equipment normal. evidence `B2a-rebuild-v1-comparison.json` and three sets of original directories.

Limitations: B’s first cold creation is still about 1.99–2.50 seconds; multi-layer warm creation P95 is still about 0.7–0.85 seconds, and cannot be claimed to be less than 0.6 seconds overall. B-off SR/number of layers/size is slower than the earlier running A, retaining the original range; native v1 that does not adopt second-by-second frequency cannot be attributed to the CPU/GPU clock, and the difference is not used to inflate revenue. NR opening group isomorphism comparison 1563ms is consistent with 1569ms.

Core reservation will retain the internal resources of the runtime library. The DXGI usage after the SR group releases the graph is about 605MiB, and the A/B-off final cycle is about 175MiB. Additional cache must be clearly reported; the cache usage of other groups is lower. Within 20 times, B's growth per cycle is less than A, which does not claim that all video memory is completely released. The final Core close memory and life cycle rejection check will be added later. The real UI/export/other GPU acceptance has not yet been done.

## Revised version retesting and retention decision

product revisions `3e28be0b94a855b32006f4fa72d9cf67584ab9c8` Establish a healthy state for the function release, parameters destroy and SEH: any failures are not cached, initialization earlier than Core borrow failure also clears the old cache.`B2a-rebuild-v2` and the same binary `B2a-rebuild-v2-off` Each passed 12/12; each group is still 20 times × three rounds, and the 240 complete outputs saved are the same as A, with zero missing parameters, zero D3D12 debug error, and normal equipment.

| Group (excluding first cold creation) | A ms | B-v2 ms | B-v2-off ms | Decrease to A |
|---|---:|---:|---:|---:|
| NR open | 1569.510 | 379.349 | 1388.100 | 75.83% |
| SR switch | 1409.580 | 405.504 | 1399.670 | 71.23% |
| 1/2/3 floors | 1456.600 | 515.900 | 1493.650 | 64.58% |
| Native/720/480 | 1348.730 | 377.124 | 1354.940 | 72.04% |

original control `E:/项目/Veyra/logs/perf-nr-20261004/B2a-rebuild-v2-comparison.json`;The sequential data and graphics card automatic frequency/power are saved in rebuild.csv and meters.json in the corresponding directories. There is about 12% difference between B-off and the NR group of earlier A, and the median of the three rounds of other groups is close; the difference in machine status is not counted as cache revenue. Relative to the B-off of the same revised EXE, the four groups still decreased by 72.67%, 71.03%, 65.46%, and 72.17%.

The final DXGI usage of this process after the Core is closed is the same in the three rounds: NR 139501568 bytes, SR 141803520, number of layers 141344768, and size 163143680. During the SR retention period, approximately 605MiB dropped to 135.2MiB; the remaining usage of the driver and other graphics resources is not called a leak, nor is it called all reset to zero.

Real Qt/Engine interface `B2a-core-ui-v3` All 20 requests from each of the six groups were approved. NR/SR/layer number/size were actually reconstructed 20/20/26/20 times respectively, and Core was Init/Shutdown 1/1; multiple independent attributes of layer editing caused intermediate reconstruction, and 26 times were clearly recorded. Creating median/maximum ms of 226.246/450.883 (switch mix), 436.756/473.378, 545.669/744.298, 384.465/407.519 respectively. The FG switch and NR runtime switch are still fully reopened on 21/21, with a median of 1478.256/1506.613ms. This UI single set of data is used for life cycle verification, and the performance benefits are based on three rounds of native comparison; the 200ms status observation does not pretend to be the actual Present interval. The v2 interface experiment once automatically turned on FG due to the magnification attribute, which was retained as an additional 2X combination and was not mixed into v3 non-FG conclusions.

Actual SDK lifecycle rejection check `B2a-core-contract-v2` exit0: active borrower prevents second core initialization; 65th time after 64 real parameter allocation triggers caller capacity rejection and invalidates cache; old core cannot be reused after all 64 parameters are destroyed; initialization test fails to clear old cache; subsequent normal initialization/shutdown succeeds. This test is a controlled error injection, not a measured TDR or SDK hardware anomaly.

Decision: Keep the 2a implementation and close the entrance with EXE, mark "Native Engine/image verification passed, pending R0 export and full product return". The speed is not increased during the first startup, and the maximum number of layers is still more than 0.6s. Only the native RTX5070 path is verified; the Ada/Ampere patch session continues the original process, and the AMD/other RTX real cards and devices are restored after being removed and not verified. The entire proposal may not be completed in advance.
