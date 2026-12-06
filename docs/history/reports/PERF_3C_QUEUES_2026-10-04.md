# 3c: compute compatibility and rendering queue priority experiment

Archive before 034c2d8/checkpoint/perf-nr-3c-before-20261004. Only experimental candidates, the default is still DIRECT/normal queue; the HIGH path is controlled by the test environment switch and is not reserved for optimization. CommandSlotRing creates a matching allocator/list based on the actual queue type and limits DIRECT/COMPUTE. It is executed after each Close is successful; it does not delete GPU dependencies or wait.

## NGX compatibility

RTX5070/616.56, original E16 and Lecram F95 NR have three direct/compute rounds each, and DLSS SR direct/compute three rounds, with a total of 18 processes and 540 frames. NR uses the existing actual snippet/Core contract; SR uses the actual DlssSrBackend, linear RGBA16F input/output and depth/motion. All Create/Evaluate/Release, Close, GPU completion and debug checks pass, and the device removes 0. Complete output frame-by-frame SHA: fresh A-A noise 0, compute difference 0, save the original pixels of the first two frames/last frame of each round. This is a proof of API/screen compatibility on the author's fixed pattern, not a proof of complete playback, NVOF concurrency or queue speed-up.

Command: nr-build.py B2d build-compute-priority-v1 veyra_ngx_compute_queue_experiment veyra_qml_ui veyra_nr_gpu_competition_load (15 steps/exit0); v2 adds frame-by-frame SHA and frame selection pixels (2 steps/exit0); nr-compute.py B2d B3c-compute-v1 (18/18). Original frames.csv/pixels/debug/commands/exe/runtime-identity/gpu-environment: E:/项目/veyra/logs/perf-nr-20261004/B3c-compute-v1-* and summary.

The official interface receives ID3D12GraphicsCommandList. It is not inferred that all command types are common. The compatibility is verified by the actual call in this round: [NVIDIA interface definition](https://github.com/NVIDIA/DLSS/blob/main/include/nvsdk_ngx.h). Correct resource status and fences must still be used across queues: [Microsoft Resource Dependency Notes](https://learn.microsoft.com/en-us/windows/win32/direct3d12/using-resource-barriers-to-synchronize-resource-states-in-direct3d-12). 

## HIGH rendering test (completed, reject default HIGH)

Independent FG DIRECT presents the queue, first CheckFeatureSupport and then Create, and read back GetDesc to record the actual Priority. The process scheduling remains normal, two NR+DLSS SR+DLSS2X/3X, and the other has its own three NR fully loaded processes; the same M1/size/runtime library/driver, three rounds of Normal/HIGH interleaving in each gear, 50 seconds steady state. nr-queue-priority.py B2d B3c-present-priority-v1 twelve groups completed, all requests actually read back 0/100, no source preview skip/device failure.

| Setting | queue | SoftwarePresent P95 | P99 | max median per round | Enhanced handling of rolling mean medians | Competition map completed/s |
|---|---|---:|---:|---:|---:|---:|
| 2X | Normal | 17.1023 | 17.3202 | 63.1653 | 27.653 | 15.8293 |
| 2X | HIGH | 17.0946 | 17.4002 | 73.4092 | 27.677 | 15.7525 |
| 3X | Normal | 11.5513 | 16.7883 | 78.4057 | 30.436 | 13.2248 |
| 3X | HIGH | 11.5418 | 16.5618 | 74.1415 | 30.587 | 13.2990 |

Each column is the median of three running statistics, ms (except for the last column), and is not a physical scan; nor does the median of a rolling P95 observation pretend to be a full-frame aggregate percentile. 2X P99+0.46%, max+16.22%; 3X P99-1.35%, max-5.44%, processing cost +0.50%. Improve the instability with magnification, reject the default HIGH, and the products are still in the normal queue. Test ENVs are reserved for unfinished compute combination comparisons and are not intended to be available performance features or release defaults. Three rounds of scope, each frame submit/load/GPU environment/build identity see the same tasks B3c-present-priority-v1-*, B3c-present-priority-v1-summary.json and B3c-present-priority-v1-comparison.json.

## Full processing graph correctness (completed, performance pending)

Archive before 0212db3/checkpoint/perf-nr-3c-graph-before-20261004. A single PreviewGpuSession adds a COMPUTE production queue that only tests ENV. There is still one device/Core/adapter; ring serves as the only signaler for the fence. EnhanceGraph's decoding, input, NVOF, GPU-DIS/AMD and rendering return dependencies all wait for the ring actual queue, and the GPU timer also queries the actual queue. DIRECT drawing/Present retains independent ring/fence; when the production output is handed over to DIRECT, the existing COMMON→PIXEL→COMMON round trip is maintained, and the waiting/life cycle is not deleted. Testing is turned off by default, and conclusions have not yet been reserved.

build-graph-compute-v1 builds product UI, load fixture and native fixture, exit0. nr-graph-queue.py B2d B3c-graph-native-v1 four groups (single NR, NR+SR, dual NR+SR+DLSS2X/3X) each direct/compute three times, a total of 24/24 passes; M1 real natural video 60 frames/process, 1440 current real output + 1062 all generated output = 2502 complete images. 2X generates 59 frames per process, 3X118, complete SHA, dimensions/subframe/PTS are consistent in each row, fresh A-A noise is 0. All D3D12 debug errors/device removal 0, Core shutdown passed. This native test only verifies the correctness of the complete graph/NVOF/generation/timestamp due to diagnostic readback serial waits and is not used for throughput gains.

CSV/full SHA/key original RGBA, identity/environment/command are all E:/项目/Veyra/logs/perf-nr-20261004/B3c-graph-native-v1-* and B3c-graph-native-v1-summary.json, the build log is in the same directory. At this stage, the source code is archived under checkpoint/perf-nr-3c-graph-candidate-20261004, and the verification receipt is E:/项目/Veyra/archives/perf-nr-20261004/3c-graph-ca ndidate/checkpoint.json; The next round requires actual Qt under load DIRECT-normal/COMPUTE-normal/COMPUTE-HIGH three rounds of staggered comparison and independent B-off. If the benefit is not established, revert the candidate. The user requested a report at the end of the current round, but the next round has not yet been started, and R0 is still pending.

## NR time-consuming review (user requests to pull test data)

Conditions: RTX5070/616.56, M1 1920×1080/30, Lecram310.8.3.0, two-layer NR internal 1080p, DLSS SR to 4K and DLSS2X/3X, time domain NR turned off. The queue rounds clearly run its own three-layer native 1080p NR stress process at the same time, and are continuously evaluated as quickly as possible, not a single player idle GPU scenario; for example, the 2X-normal-r1 start/end nvidia-smi GPU usage snapshots are all 93%. The steady state of the pressure map is completed about 13–16 times/s, each time including three NR evaluations.

| Test conditions | NR Round 1 | Round 2 | Round 3 | Enhanced handling of three-round center |
|---|---:|---:|---:|---:|
| Original baseline S4, 2X, no own competition process | 7.212 | 7.188 | 7.202 | 21.192 |
| This round of 2X, Normal, and three NR competitions | 11.365 | 11.367 | 11.374 | 27.653 |
| This round of 2X, HIGH, three NR competition | 11.385 | 11.391 | 11.328 | 27.677 |
| This round of 3X, Normal, and three NR competitions | 11.536 | 11.389 | 11.445 | 30.436 |
| This round of 3X, HIGH, three NR competition | 11.518 | 11.426 | 11.560 | 30.587 |

Unit ms. The value in each round is the median of the steady-state rolling log readings; gpuNrP95Ms is the rolling P95, enhancementProcessingMs comes from dashboard.enhancementProcessing.mean, which is the rolling mean, and the previous table was corrected to incorrectly write P95. The two cannot be added together or treated as the same quantile statistics. GpuTimer::mark writes the same GpuStage::Nr slot for each layer, so the NR field only retains the last layer snippet evaluation interval; the enhanced processing total also incorporates Flow/SR/NR/per-layer/residual/FG time interval deduplication, including each layer but not the end-to-end delay or the entire image completion envelope. The total multi-layer cost is judged by these complete indicators, and NR cannot be multiplied by the number of layers as a measurement.

The maximum reading of NR rolling P95 in all player-timing lines in twelve rounds is 11.972ms; this is not the maximum NR evaluation time frame by frame, and the steady-state median is not equal to the peak value. The complete graph-native correctness fixture includes diagnostic GPU wait/full graph readback, does not provide performance acceptance data, and its process wall clock cannot be used to infer NR time consumption.

High NR readings do exist. GPU competition is a clear condition difference. The same 97dbccb has been added on 2026-10-05...EXE has three rounds of no own pressure and a pair of confirmations, eight groups interleaved with A, details PERF_3C_NORMAL_LOAD_2026-10-05. All four wheels include abnormal NR median A/B 7.3925/7.256ms, enhanced 21.394/21.245ms; previously B normal 2X had pressure of 11.367/27.653ms, high readings fell back and no general NR regression was measured under this setting. The difference is not enough to claim continuous playback speed up. A3 has about 2.84s software submission interruption, 89 source frames are skipped, B3 has a total of 13 skips/14 generated expired, and the frame skipping in group 0 is confirmed; the root cause is unknown, the evidence is retained and tied for R0, and the continuity is not passed. Then the complete COMPUTE queue revenue is evaluated; the core reuse/caching/warming revenue is for creation or switching, and the pause revenue is for suspension, which does not mean that the NR evaluation of continuous playback is reduced.

Data export: E:/项目/Veyra/logs/perf-nr-20261004/B3c-present-priority-v1-NR-readout.csv (baseline 15 rounds + queue 12 rounds = 27 rows, missing original Leave the original indicator blank); the original baseline-M1-summary.json, B3c-present-priority-v1-summary.json and each round of player.log/timing.csv remain intact. This time we only review existing data, there are no new GPU tests or product changes.
