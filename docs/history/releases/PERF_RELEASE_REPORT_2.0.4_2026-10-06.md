# Veyra 2.0.4 optimization data report / Performance report

This report summarizes the normal load matching controls that were performed. RTX5070, driver 616.56, NR performance sample uses Lecram 310.8.3.0; three-round median or statistical interval specified in the article. The data comes from node-by-node storage of A/B/B-off and the final 33 groups of normal playback, without additional competition load. They are not 2.0.4 commitments for all graphics cards, assets, or physical screen latencies.

| Actual test scene | Before optimization | After optimization | Changes and scope of application |
|---|---:|---:|---|
| Warm reconstruction with NR enabled (core reuse) | 1569.510 ms | 379.349 ms | The creation time is reduced by 75.83%; the first cold creation is excluded and the same device/runtime library is allowed |
| Recently single NR configuration is turned on again (real UI) | 363.8505 ms | 3.6020 ms | createMs reduced by 99.01%; only strictly hit single NR cache, including Presenter creation, excluding display-side pauses |
| Pause order NR, only change the residual parameters | 7.46140 ms | 0.76570 ms | Single processing is reduced by 89.74%; CPU processing includes GPU completion waiting, NR evaluation is reduced from 300 times to 2 times after 300 edits, and model changes are still completely recalculated |
| Maximum GPU engine utilization of this process when paused | 2.237185% | 0.010999% | Relative reduction of 99.51%; three rounds, 24 stable samples per round, by no means guaranteed GPU utilization of the entire card |
| Dual NR1080 cap + SR4K + DLSS2X | 19.481 ms | 18.795 ms | The final candidate enhancement interval was reduced by 3.52%; the same candidate DIRECT shutdown control was 19.299 ms, and queue division contributed 2.61% |

The last successful set of software, Present P99, was 17.236→17.233 ms, almost unchanged. The single-layer native NR is 6.129→6.159 ms, and there is no stable speed increase. Model inference has not been changed; the main benefits come from avoiding repeated initialization, strictly safe caching, suspending idle and limiting queue division of labor. The first cold creation is still about 1.99–2.5 seconds; reserved cores/instances may reserve video memory, which cannot be called zero cost.

Pause caching is only processed completely when verified configuration access; SR, anti-flicker, dual-layer NR, etc. are not met. The recent instance cache has not been expanded to SR/NR+SR because the corresponding output has been inconsistent. Preheating remains optional and is eventually turned off by default. Preheating experiments such as 1942 → 100 ms are not used as the default first-start revenue. Optional Auto NR/coarse then thin changes the picture by reducing the internal size and cannot be merged into the same image quality as the default speed-up data.

The background Create candidate once worsened Present P99 from 32.044 ms to 74.189 ms, exceeding 33.333 ms event 3 → 55, which has been rejected; the NVOF prefetch entire export is 1.41–5.25% slower, and has also been withdrawn. The overall revenue of native multi-layer low resolution is about 0.62–1.09%, but there are picture differences and it is not included in the product. The complete 8K export has improved by 3.91%, but has not reached the 10% target. We cannot only take the processing interval and claim that the entire target is met.

The capture field log source PTS is still about 60Hz, and the original NR+4K SR+3X combination actually consumes about 55–57fps; this time the rhythm judgment and frame drop history recovery are repaired, and there is no guarantee that this load will reach 60fps. Ordinary matrix 33/33, sourceSkipped=0, cannot prove that all root causes of background frame drop have been eliminated; the long tail of submission at about 110ms and the historical 2.8 second gap still have unresolved boundaries. Physical screen/end-to-end latency not measured.

Evidence: [Core Reuse](../reports/PERF_2A_CORE_REUSE_2026-10-04.md), [Single NR cache](../reports/PERF_2C_RECENT_CACHE_2026-10-04.md),[pause multiplexing](../reports/PERF_5C_PAUSED_NR_2026-10-04.md), [Final normal playback and return](../reports/PERF_R0_ACCEPTANCE_2026-10-05.md), [Complete execution of ledger](../reports/PERF_EXECUTION_NR_2026-10-04.md). The root directory of group-by-group logs is E:/项目/Veyra/logs/perf-nr-20261004/, and the report does not impersonate the historical node EXE as the timing of the final 2.0.4 new run.

## English

Matched ordinary-load measurements used an RTX5070, driver616.56 and Lecram310.8.3.0. Three-run medians: warm NR creation 1569.510→379.349ms (75.83% lower); actual-UI reactivation of a strictly matching single-NR cache 363.8505→3.6020ms (99.01% lower); paused single-NR residual editing 7.46140→0.76570ms (89.74% lower); this process's paused GPU-engine utilization 2.237185→0.010999% (99.51% lower). These measure different operations and cannot be combined into a playback-FPS or display-latency claim.

The final dual-NR1080+SR4K+DLSS2X candidate reduced the enhancement interval from19.481 to18.795ms (3.52%). Successful software-Present P99 stayed17.236→17.233ms. Native single-NR timing remained about6.1ms. Cold startup did not improve; prewarming defaults off. Cache retention can retain VRAM and has strict eligibility/invalidation rules. Optional reduced-resolution modes alter the image and are reported separately.

Rejected background creation, NVOF prefetch and low-resolution whole-chain candidates were removed. Capture-card, Xbox/AMD hardware, other RTX models, physical display latency and background long-session behavior are not established by these local results. See the linked original reports for exact configurations, failed candidates and measurement limits.
