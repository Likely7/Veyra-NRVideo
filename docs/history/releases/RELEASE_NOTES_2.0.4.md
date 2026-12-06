# Veyra 2.0.4

Official application version / Stable application release · 2026-10-06

Provides NVIDIA/AMD complete portable ZIP, application source code, complete dependency source code and SHA256SUMS. Community NR/VFG and unofficial host streams remain experimental.

## Chinese

- **NR picture control:** The total change intensity is up to 5, retaining the original effect of turning off the control; automatically adapts to styles 0/1/2 respectively, and the intensity is adjustable. Nine levels of color, brightness, highlight and time domain protection are available manually. Each layer is independent, using the same settings for lists/nodes, sessions/presets and exports.
- **Xbox recovery:** After H.264 decoding error or compressed input packet loss, clean the reference history and wait for key frames; when continuous failures occur, hardware decoding is restarted in a bounded manner for each session, and if it fails again, software decoding is rolled back; when recovery is still impossible, it is clearly ended and the reason for the failure is retained. Restore the first frame with a timeline breakpoint, and the audio is synchronized without stopping the sound.
- **UI:** The list screen and parameter panel can be dragged, memory width, double-click to restore, the video window is synchronized with the panel; the numbers next to the slider support click input, Enter/defocus confirmation, Esc to cancel; repair the minimalist floating window switching mode accidentally touching play/pause, color switch narrow column overflow, NR card spacing and export scroll bar.
- **Unified Presets:** Removed accidentally added independent frame generation presets. Check "Optical Flow and Content Rhythm" in "Save As List/Node Preset" to save the optical flow algorithm, motion estimation quality, AMD half-resolution and content rhythm; if unchecked, apply the preset and retain the current values. Supports default presets, restart, import and export, and old presets retain their original behavior.
- **Playback and performance:** Integrate proven core/single NR cache, pause multiplexing and limited queue/export scheduling, customize 0.25–4x speed, layout/full screen recovery, RTSS restart compatibility; preheating is turned off by default. When the GPU priority has no saved value, it defaults to real-time. When the system rejects it, it tries high-level and displays the actual status. The user chooses to keep it.
- ** Field fixes and subtitles: ** Capture frame skipping is no longer incorrectly reported as low source rhythm/frequent history clearing; request exit process power throttling during playback, stop recovery system policy. Restore GPU time-consuming sampling per graph reconstruction; AMD NR is no longer turned off by non-NVIDIA normalization logic. libass renders plug-in/embedded ASS special effects and font attachments, while ordinary SRT/VTT remains unchanged.

Complete NVIDIA/AMD packages are provided respectively. Both packages use the same EXE. The original bytes of running components and models are maintained, and patched FFmpeg and libass licenses are retained. Unzip the new folder and run `veyra_qml_ui.exe`, no need to download SDK or source code to run. ZIP can be decompressed using Windows or 7-Zip.

The short test of the native RTX5070 cannot replace the real Xbox/RX9070XT, RX9000 NR, RTX20/30/40, affected capture card and background system scenarios. The capture input is still about 60Hz. The original NR+4K SR+3X combination actually consumes about 55–57fps. It is not claimed that this combination will reach 60fps in this version. The hardware decoding Invalid argument trigger of the Xbox log has not been replicated on the AMD real machine, and the root cause of the recovery path repair not being equal to the driver/frame generation has been identified. Software rollback may increase CPU and decoding delays, and real-time GPU priority may affect other programs running at the same time. You can change the settings to high/normal. Optional Auto NR/coarse then fine will change the picture; HDR/Dolby PR13/14 continues to be suspended. For details, see [Integrated Acceptance](RELEASE_2.0.4_ACCEPTANCE_2026-10-05.md) and [This default correction acceptance](../reports/LIST_PRESET_FLOW_ACCEPTANCE_2026-10-06.md). 

## Optimization data / Measured improvements

Three-wheel matching comparison of native RTX5070, driver 616.56, and Lecram310.8.3.0 under normal load. The following metrics measure creation, paused editing, process GPU usage, and enhancement intervals respectively:

| Scenario/Operation | Before optimization / Before | After optimization / After | Reduce / Reduction |
|---|---:|---:|---:|
| NR warm creation / Warm NR creation | 1569.510 ms | 379.349 ms | 75.83% |
| Strictly matched single-NR reactivation / Eligible single-NR reactivation | 363.8505 ms | 3.6020 ms | 99.01% |
| Paused single-NR residual edit / Paused single-NR residual edit | 7.46140 ms | 0.76570 ms | 89.74% |
| Paused process GPU-engine utilization / Paused process GPU-engine utilization | 2.237185% | 0.010999% | 99.51% |
| Dual NR1080+SR4K+DLSS2X enhancement interval / Enhancement interval | 19.481 ms | 18.795 ms | 3.52% |

Warm creation excludes the first cold creation; the recent cache only hits when strict access and key are consistent. Pause editing statistics CPU processing including GPU completion waiting; model/source/size and other changes will be invalidated and completely recalculated. GPU utilization is a PID exclusive counter, with 24 stable samples in each of the three rounds, and cannot be equated to the entire card usage. There is no speedup when starting cold creation for the first time, the cache can retain video memory, and preheating is turned off by default.

The last set of software, Present P99, is 17.236→17.233ms, basically unchanged; the single-layer native NR is still about 6.1ms. It cannot be claimed based on this that FPS of all materials has been improved, background frame drops have been eliminated, or screen latency has been reduced. Candidates with negative returns/screen differences such as background Create, NVOF prefetching, and low resolution of the entire chain have been withdrawn. Optional Auto NR/coarse first and then fine will change the picture without mixing the same image quality as the default gain.

For complete statistics, access, negative optimization and evidence, see [2.0.4 Data Report](PERF_RELEASE_REPORT_2.0.4_2026-10-06.md)And [the final 33 groups are played normally](../reports/PERF_R0_ACCEPTANCE_2026-10-05.md). The above timings come from the archived optimized nodes and final performance candidates; officially 2.0.4 inherits its implementation and undergoes subsequent integration/preset regression, without disguising historical node timings as new graphics card-by-card tests.

## Acceptance and upgrade

Final acceptance of list preset correction: preset482 items, chain236 items, repair246 items, Qt Quick50 items, all without failure; real bridge coverage checked/unchecked, list/node application, import and export, restart/default value. True FSR3 → The two graphics packages are started from the clean decompression directory, Qt/FFmpeg is loaded by 26 modules in the package, and the ASS five events/font attachments are normal. The software return of RTX5070 cannot replace AMD, other RTX, real Xbox and user actual card acceptance.

Please select a portable ZIP according to the GPU used by Veyra, completely decompress and run veyra_qml_ui.exe in the new directory, and keep the old version for rollback. Check basic playback first, then enable the required effects. Effects and NR picture controls are not enabled by default; the old explicit save selection is retained. GPU priority can be changed to High/Normal in settings, and real-time requests may affect concurrently running programs. Qt, patched FFmpeg, libass, audited enhancements, and license are included with the package; no Python/development SDK installation is required.

For the corresponding source code and static subtitle dependency recompilation, see [BUILD_2.0.4](BUILD_2.0.4.md), including the complete application, actual patched FFmpeg source, libass and font dependency source code/recipes. The runtime identity maintains the existing approved original; the publisher manifest is used to verify distribution content, does not prevent users from replacing the DLL themselves, and does not guarantee replacement compatibility.

## English

- NR total strength reaches 5 with optional, per-layer automatic/manual picture control. Styles 0/1/2 have separate automatic defaults; nine manual controls and an amount slider are shared by sessions, presets and exports. Disabling control preserves the original residual behavior.
- Xbox decoder recovery flushes reference history after hard errors or compressed-input loss, waits for a keyframe, and permits one hardware reopen followed by one software fallback per session. Persistent failures end with a preserved error; the first recovered frame resets enhancement history.
- Professional panels are resizable and remember their width. Slider numbers accept typed values. Floating mode controls avoid unintended playback clicks; card spacing, narrow colour controls and the export scrollbar are repaired.
- The existing list/node preset dialog includes an optional optical-flow and content-cadence block. It preserves the shared backend, estimation quality, AMD half-resolution and cadence through restart, startup defaults and import/export. Unchecked fields keep their current values. The separate frame-generation preset UI was removed.
- Includes later NR performance work, custom playback rate, RTSS compatibility and fullscreen/layout repairs. Prewarming defaults off. An unset GPU scheduling preference now requests Realtime, with an explicit High fallback when refused; saved preferences remain unchanged.
- Includes capture cadence/drop recovery, measured GPU timing after graph rebuilds, AMD NR enablement and libass animated/embedded ASS subtitles with font attachments.

Choose the NVIDIA or AMD portable ZIP for the active GPU. Both use one production EXE, unchanged audited runtimes, patched FFmpeg and libass notices. Local RTX5070 regression is not actual Xbox/RX9070XT, RX9000 inference, other RTX hardware, capture-card or physical-display certification. Software decoding can add CPU/latency; GPU priority can be changed in Settings. The original demanding capture combination is not guaranteed to reach 60 processed fps. HDR/Dolby PR13/14 remain deferred.

## Additional measurement and validation notes

The table reports three-run matched ordinary-load results on RTX5070/616.56 with Lecram310.8.3.0. Creation, residual-edit processing, process GPU utilization and enhancement intervals are separate metrics. Successful software-Present P99 stayed17.236→17.233ms; native single-NR remained about6.1ms. Cold startup did not improve, cached resources can retain VRAM, and prewarming defaults off. Rejected background creation/prefetch/whole-chain candidates are absent from the final product. These results do not establish higher FPS or lower physical display latency on every GPU/source.

Final preset regression passed482 preset,236 chain,246 repair and50 Qt Quick checks, plus actual shared-preset restoration/import/export, supported FG hot switching, NR style controls and full60-frame4K HEVC export. Both portable packages used the same tested EXE and own Qt/FFmpeg modules on clean extraction. Use the appropriate GPU ZIP in a new folder, retain the old release for rollback and read [build/source instructions](BUILD_2.0.4.md) for the complete application and dependency sources. Field hardware limits above remain applicable.

## Support & feedback / Support & feedback

<p align="center">
  <a href="https://discord.gg/c9aREyMj8"><img src="https://img.shields.io/badge/Discord-Join%20Community-5865F2?style=for-the-badge&logo=discord&logoColor=white" alt="Join Veyra on Discord" height="36"></a>
  &nbsp;&nbsp;
  <a href="https://www.patreon.com/cw/Likely7" title="Patreon Home / Creator page"><img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/main/docs/images/support/patreon-home.svg" alt="Patreon Home / Creator page" height="36"></a>
  &nbsp;&nbsp;
  <a href="https://www.patreon.com/Likely7/posts/buy-me-coffee-175018110" title="Buy me a cup of coffee · US$5 / Coffee support"><img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/main/docs/images/support/patreon-coffee.svg" alt="☕ Buy me a cup of coffee · US$5 / Coffee support" height="36"></a>
</p>

<p align="center">
  Check out the author’s updates on the Patreon homepage; ☕ Click the coffee button to go directly to the US$5 sponsorship page.<br>
  Visit the creator page for updates, or open the US$5 coffee support page.
</p>

<p align="center">
  <img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v1.4.0/docs/images/1.4.0/donate-wechat.jpg" alt="WeChat Sponsored" width="220">
  &nbsp;&nbsp;&nbsp;&nbsp;
  <img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/v2.0.0/docs/images/2.0.0/community-group.png" alt="Veyra Communication Group 4" width="220">
</p>

Left: WeChat sponsorship (voluntary, does not affect functionality); right: communication group. The group code is marked in the picture and is valid before **2026-10-09**. Please check the warehouse for updates when it expires.

Left: optional donation; right: community group. QR valid before 2026-10-09.
