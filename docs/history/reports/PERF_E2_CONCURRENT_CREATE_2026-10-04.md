# E2 Parallel NR creation experiment on the same device

## in conclusion

On the native RTX5070/616.56 and the default Lecram runtime, the old Feature in the same NGX core/NR adapter session continues to Evaluate, and at the same time, the background thread creates, Evaluates, and releases another Feature. This round of stress testing can be completed without SEH, D3D12 errors or device removal. This result cannot be used to prove that two independent Init/Shutdown/IAT sessions can be parallelized; Product 2b must share the same session and cannot directly initialize two old structure graphs at the same time.

Concurrency safety does not mean that switching is pause-free. The maximum front-end Evaluate completion interval of the short test is 108.7962ms, and the maximum interval of three 240-second stress tests is 110.5127/110.4173/115.9049ms, which is significantly larger than the 33.3ms of two frames at 60fps. The current experiment uses the diagnosis path of waiting one after another, not the actual Present; 2b also requires real output and command slot/queue scheduling evidence, and cannot directly write "seamless".

## Experiments and actual measurements

`tests/perf/NrConcurrentCreateExperiment.cpp`Call the product library. The frontend is 1920×1080; the background rotates 1280×720, 1920×1080, and 960×540. The parameter block is allocated before starting the thread to avoid concurrent writing of the current CoreHost tracking array. Independent allocator/list and **independent fence/event/timeline**, share the same D3D12 device/direct queue and single adapter/IAT owner. All return values/SEH/HRESULT are retained; main/backend image resources and history are independent.

| run | Frontend Evaluate times | BackendCreate/Evaluate/Release | Maximum foreground completion interval ms | debug/device error |
|---|---:|---:|---:|---:|
| Serial control 12 seconds | 629 | 10/10/10 | 66.9154 | 0 |
| Concurrent short test 12 seconds | 651 | 10/10/10 | 108.7962 | 0 |
| Concurrency 240 seconds, round 1 | 13,614 | 50/50/50 | 110.5127 | 0 |
| Concurrency 240 seconds, round 2 | 13,606 | 50/50/50 | 110.4173 | 0 |
| Concurrency 240 seconds, round 3 | 13,607 | 50/50/50 | 115.9049 | 0 |

The long test is **three independent processes of 4 minutes each, totaling 12 minutes**, not 10 consecutive minutes at a time; the upper limit of each process is 280 seconds, which is in line with the current 300-second test limit. After the release of the three long tests, the DXGI usage is 92,545,024 bytes, and the serial/concurrent short tests are also the same value; after the starting point is initialized, it is 35,815,424 bytes. The difference cannot be arbitrarily called a leak or claimed to be all reset to zero. After the release in the background loop, the video memory remains occupied by the same main Feature, and there is no linear growth with 50 creations.

The SHA of the static input front-end output after 30 times of preheating is different from that after different subsequent times of Evaluate, but the SHA of each run of 30 times of preheating is the same. This suggests that NR has historical dependence, and it cannot be inferred from "the source pixels are the same" that the Evaluate results will be the same again; 1a requires a fixed number of times/A-A noise floor and multiplexing comparison. This experiment does not directly attribute this historical change to concurrency errors.

## Reproducible evidence and boundaries

- build-E2-v1.log, `nr-build.py E1 build-E2-v1 veyra_nr_concurrent_create_experiment` exit0. 
- `nr-e2.py E2-v1`After completing 5 groups, driver/native exits 0; summary is in console/engine/background.csv/result.json and before/after.rgba of each group.`E:/项目/Veyra/logs/perf-nr-20261004/E2-v1*`. 
- EXE SHA256 `3a2c90318c9e9524b027173f82b075cfc2136d89af0d40e0172d2219f3bee68b`. 
- NR SHA256 `f95feb54137ea11979f9b4ec4f00afd84b5c98a5624d3388fbf6a87714a39fcc`. 

Not tested on original/Ampere/SF-v2, HDR, SR/DLSSG hybrid concurrency, true Present/audio/video, native image quality or other GPUs. 2b can only continue the experiment according to the single-session design that has been verified by this machine, and the original path needs to be used as a fallback.
