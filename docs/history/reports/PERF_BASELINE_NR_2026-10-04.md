# Baseline A before optimization (2026-10-04, continued to be supplemented)

## Fixed identity and method

Product source code `8cdc612120cbf23ba116a33c3cb0a53e2043f718`, including undisclosed RTSS restart, subtitles, custom speedup, UI hot path and professional layout/full screen recovery fixes. Documentation submission on new build `37bc0c090918566f7ebebc9f5edb24ba60c5f5a3`; Product C++/QML unchanged. RTX5070, the actual driver is **616.56**, which is not the same as the 616.92 of another user's machine. Window 1280×800, GPU interface; NR time domain anti-flicker is turned off, low latency is turned off, and the settings are consistent for each round.

- EXE SHA256: `b7081f0e6045bc791105bc80de364247e169e3522891ef50cf9f62bbbfc10eb4`. 
- NR defaults to Lecram310.8.3.0, HashMismatch community original bytes:`f95feb54137ea11979f9b4ec4f00afd84b5c98a5624d3388fbf6a87714a39fcc`. 
- M1 GTA6 1920×1080/30, 60 seconds source:`03b2a0dc7f682a2c70ae65809d4db69c725a95f49e60116b6e9da2e2ae4610c8`. 
- Build:`nr-build.py A build-A-v1 veyra_qml_ui veyra_nr_video_quality_probe veyra_export_probe`, step 476 exit0.
- Measurement:`nr-series.py A`, each of the five groups has three rounds of real product normal exit/PASS, 50-second steady-state request, and statistical position of 10–48 seconds of rolling log observation. Each group reports the three-round median and range of the "rolling observation median per round", **not the overall P95 for all frames**. Software submission/GPU timestamp/CPU Timer are not physical display refreshes or end-to-end delays.

## M1 three-wheel baseline

Units are ms; brackets are three rounds of minimum – maximum. The differences in existing settings are recorded here, and there is no benefit from this round of optimization**.

| Setting | enhancementProcessingMs | loggpuNrP95Ms | loggpuSrP95Ms | Log gpuResidualP95Ms |
|---|---:|---:|---:|---:|
| S1 single NR, 1920×1080 | 7.7145 (7.6845–7.723) | 7.0645 (7.036–7.086) | 0 | 0.057 |
| S2-720 single NR, 1280×720 | 4.6975 (4.683–4.707) | 4.246 (4.1805–4.269) | 0 | 0.057 |
| S3 NR real-time 1080+DLSS SR 4K | 11.3565 (11.347–11.377) | 7.156 (7.135–7.281) | 3.634 (3.629–3.652) | 0.536 |
| S4 two NR real-time 1080+DLSS SR 4K+DLSS FG2X | 21.192 (21.173–21.204) | 7.202 (7.188–7.212) | 3.692 (3.667–3.783) | 0.895 |
| S5 currently has three layers of 480/720/native combination | 14.372 (13.59–14.377) | 7.233 (6.626–7.257) | 0 | 0.262 |

The existing gpuNrP95 field cannot be directly used as the total time consumption of multi-layer NR; subsequent judgments are based on independent layer timing and the ready time of the entire chain. The median scroll count of all previewSkipped is 0; the median of S4 expiredGenerated is 2. It cannot be claimed that the frame generation has not expired. The second round of S5 is about 5.4% faster, and all original data and frequency records are retained. Subsequent S5 gains smaller than this magnitude cannot be confirmed by a single test. Different settings have different automatic GPU frequencies (approximately 2370–2880MHz), and there is no forced frequency locking or user driver modification.

The original UI does not have an accurate 50% gear, and 720p is 66.7% of the input dimension and 44.4% of the pixels. Different sizes of each layer have been implemented, and S5 is not counted as a new function.

## Original evidence and storage

`E:/项目/Veyra/logs/perf-nr-20261004/baseline-M1-summary.json` Save all 15 rounds of paths and SHA; each directory contains player.log, console.log, meters.json, timing.csv, result.json and driver.log, all of which pass the exit/effect validation check.

Complete A directory:`E:/项目/Veyra/test-packages/perf-nr-20261004/Veyra-2.0.3-perf-baseline-A-NVIDIA-win64-portable`, 1542 payload, independent manifest check SHA; the new EXE/QML is independent and relies only on hard links and immutable original bytes. All QML is consistent with the starting point 8cdc file-by-file text, and there is no test Loader. This directory is the same as the one with test Loader`tests/perf-nr-20261004/app-A`separate.

The current M1 baseline has been completed; 4K, black borders, rhythm, 8K export, switch/pause baselines will be completed before the corresponding node product changes. Real consoles, other GPUs, physical display events, and external Magpie references have not yet been tested; synthetic footage or current M1 conclusions may not be passed off as acceptance of these.
