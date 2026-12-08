# AMD VFG replay benchmark

Build the optional Windows Release target `veyra_amd_vfg_replay_bench` with the same dependencies as Veyra. Stage the executable alongside the corresponding app DLLs, compiled shaders and AMD VFG runtime. Supply your own 3840×2160 HDR recording. The benchmark opens an AMD D3D12 adapter and does not require a capture card.

## Timing a generated pair

```powershell
cmake --build build --config Release --target veyra_amd_vfg_replay_bench
.\veyra_amd_vfg_replay_bench.exe --graph .\runtime\amd-vfg clip.mkv 2 540 2 160 20
```

The example requests High quality (2), a 540-pixel internal short edge, and 2× generation. Medium uses quality 1. The playback graph submits frames at source PTS and checks the number and order of generated outputs. Each of the 140 measured pairs has its FG batch duration, GPU start/end ticks, queue frequency, source PTS and host arrival time on stdout. Diagnostics go to stderr. Physical presentation and input-to-display latency require a display test.

## Comparing pixels

Provide densely packed little-endian 3840×2160 `R10G10B10A2_UNORM` working frames, without headers or row padding. Use the same input for both builds. For 2×, supply at least 429 frames. At source offsets 0, 140, 280 and 420 the tool selects four pairs of endpoints and holds out the real intermediate frames.

```powershell
.\baseline\veyra_amd_vfg_replay_bench.exe --quality .\baseline\runtime\amd-vfg clip.rgb10a2 2 540 2 --save-reference outputs.rgb10a2
.\candidate\veyra_amd_vfg_replay_bench.exe --quality .\candidate\runtime\amd-vfg clip.rgb10a2 2 540 2 --compare-reference outputs.rgb10a2
```

For each generated frame the tool reports RGB sample count, absolute and squared error sums, maximum channel error and a SHA-256 fingerprint. Comparison mode includes errors against both the held-out real frame and the saved baseline output. The held-out test doubles the endpoint spacing for a 30 fps recording at 2×. Readbacks are confined to the benchmark.
