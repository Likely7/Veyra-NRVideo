# 2b: Background creation fails the continuous out-frame threshold

Archive before 034c2d8/checkpoint/perf-nr-2b-before-20261004. E2 only proves that parallel Create/Evaluate is safe, not seamless. The new diagnosis will copy the actual new Evaluate output of each foreground NR to its own 1920×1080 window and successfully present it, without creating pauses covered by the old enhanced output. One Core/adapter, two independent allocators/list/fence, necessary GPU dependency retention; static author pattern, not actual game or audio/video drift test.

RTX5070/616.56, Lecram F95; 3 times serial/concurrent, 60 seconds each time in the foreground, 50 times creation/evaluation/release in the background, and three-size rotation. Serial first completes 50 creations and then starts to continuously output frames for 60 seconds. Concurrent overlaps with the foreground. 6/6 passed safely, 300 created/released, all Present row sequence == new Evaluate count, no debug errors/device removal, final release of video memory is stable. The software successfully Presents and returns the median of the three rounds of intervals (ms):

| index | serial | concurrent |
|---|---:|---:|
| P50 | 15.8804 | 15.8723 |
| P95 | 31.1031 | 31.3610 |
| P99 | 32.0436 | 74.1890 |
| The median of the maximum values in each round | 181.061 | 232.528 |
| Median number of times exceeding two 60Hz intervals | 3 | 55 |

Parallel P99 increased by 131.5%, the number of times exceeding 33.333ms in three rounds was 53/55/56; the worst time was 1033.39ms. Serial also has 74.691/181.061/193.676ms spikes. Each system/DWM spike cannot be attributed entirely to Create, but the tail interval is repeatedly increased in parallel, which does not meet the original maximum interval < two frame intervals. This path does not enter the product, and no production changes need to be rolled back; diagnosis and failure evidence are retained, and it is not feasible to generalize to all future back-end strategies. 3c If there is new evidence, another revised experiment can be conducted.

Command: nr-concurrent-present.py B3a B2b-fresh-present-v1, build-cache-sr-concurrent-present-v1 exit0. The original per-frame present.csv, GPU environment, JSON, command and EXE/runtime identities are located in E:/项目/Veyra/logs/perf-nr-20261004/B2b-fresh-present-v1-* and summary; 280 second limit per process, GPU test/build serial. No physical scan or real AV drift evidence has been obtained, and seamless switching is not completed.
