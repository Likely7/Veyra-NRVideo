# Veyra 2.0.6

The focus this time: VFG frame generation throughput optimization, repair of results being overwritten by subsequent FSR after AMD NR is turned on, and Blackmagic/DeckLink capture compatibility. Two complete portable packages for NVIDIA/AMD are provided; the application version is the official version, and NR and community/unlocked running components continue to retain their respective experimental boundaries.

## VFG: Fix a type of bottleneck that "can’t go up even though there is room to spare"

Originally, VFG's CUDA/SDK submission work would occupy the rendering thread, and the rendering opportunity may be missed even if the GPU performance ball has margin. Submit work now goes to a capped independent worker, and each output slot explicitly distinguishes wait, success, and failure; only validly completed results participate in rendering, and the source frame is retained on failure. GPU synchronization, shutdown recycling, and offline export completion determination remain intact.

Only the NVIDIA VFG was adjusted, no changes were made to the DLSS, XeSS or FSR frame generation algorithms, nor was this data obtained by increasing the default GPU priority. The queue has a maximum of 14 tasks, covering two sets of 8X work; this is not an unbounded cache. There is still a fallback for missing runtime libraries and failed generation, and unfinished textures are not treated as successful frames.

### Match performance comparison

RTX5070 12GB / driver 616.56; GTA VI 4K30 video input, original single layer NR, internal 1080p, intensity 1, style 0, zero motion, auto-regulation/anti-flicker/SR/HDR/color correction off; VFG still handles 4K. Window 1280×800, automatic display synchronization, unlimited frame output, actual ordinary GPU priority. Each round of warm-up takes 5 seconds, statistics takes 20 seconds, and there are no concurrent GPU tasks. The following table shows the median of adjacent matching controls for the same optimization acceptance, measured as software rendering/submission FPS.

| VFG gear | Before optimization | After optimization | promote | Median CPU submission rolling P95 |
|---|---:|---:|---:|---:|
| Medium 4X | 80 FPS | 120 FPS | +50.0% | 23.450 → 1.198 ms |
| High 2X | 35.5 FPS | 60 FPS | +69.0% | 30.940 → 1.079 ms |

The same candidate program is 76.5 FPS after forcing the medium 4X back to synchronous submission, and the normal asynchronous submission is 120 FPS, supporting this bottleneck location. In a more complete matrix: low-end 2–8X reaches the corresponding 60–240 FPS target, medium 2–5X reaches 60–150 FPS, and high-end only 2X reaches 60 FPS. Higher magnification is still subject to budget constraints such as computing/bandwidth; it cannot be inferred that "high-end 8X can also run at full speed". The reduction in CPU submissions does not equate to a year-on-year reduction in inference time, screen latency, or video memory usage.

The existing optimization acceptance covers 3 groups of GPU tests with 913 checks each, 168 synchronous/asynchronous output hash consistency checks, setting 331 checks, 21 types of 720p exports and 4K NR/VFG exports, as well as switch/pause/seek/full screen/cancel/failure rollback checks. 2.0.6 also conducts a newly constructed targeted regression, and the results are shown in [Release Acceptance](RELEASE_2.0.6_ACCEPTANCE_2026-10-07.md). For detailed configuration and raw data, see [VFG report](../reports/VFG_OPTIMIZATION_REPORT_2026-10-07.md). 

## AMD NR: Repair is enabled but the screen does not change

In the "NR first processing → FSR super resolution" link, NR has normal execution records, but subsequent FSR may read the original image again, overwriting the NR results; the first frame /reset path of ordinary scaling also has the same input selection problem. Now the output of the currently completed processing stage is uniformly read, covering file playback, streaming sharing graphs and related export paths. This fix does not modify the NR model, intensity parameters, HIP runtime, or FSR algorithm.

Previously, 6 use cases for directional reproduction failed and the maximum pixel code value deviation was 156; after the repair, all 20 picture use cases passed, with a maximum deviation of 0 and D3D12 verification error of 0, including NR first, FSR, normal scaling, first frame/reset, multi-layer, motion/time history and 4K exported pictures. This evidence comes from the real FSR3.1.5 on RTX5070 and the deterministic NR provider used only for testing; **AMD HIP, FSR4.1 ML and user Xbox actual machines still need to be retested** and should not be used as substitute tests to pretend to be full card effect acceptance. For details, see [AMD Repair Report](../reports/AMD_NR_FSR_REPORT_2026-10-07.md). 

## Blackmagic / DeckLink compatible

- Completes device medium/upstream crossbar connections that Blackmagic WDM may require, without changing input routing for the user.
- Support HDYC unpacking by UYVY, and adopt BT.709 when no explicit metadata/manual override; retain explicit color setting priority.
- Negotiate the exact format returned by the device, retain VideoInfo2 scan/interleave fields, and reduce issues where the format appears to be the same but cannot be connected.
- When capture is disconnected, you can open the device/input driver properties and select the correct HDMI and other inputs; add limited-frequency black-field sampling diagnosis to help distinguish between a black picture received and no frame at all.

Source, fixed commit and LGPL notices are recorded in THIRD_PARTY_NOTICES. Existing regressions include 213 capture/COM/color checks, 124 GPU color checks, and a native USB card ~60FPS callback/reconnect check. **This unit does not have a Blackmagic card, so it cannot be confirmed that the real HDMI signal of the reporter has been restored; the two names in the list are not necessarily the two cards. ** See [ capture report for details](../reports/BLACKMAGIC_CAPTURE_REPORT_2026-10-07.md). 

## Downloads, updates and feedback

1. Select the NVIDIA or AMD complete portable package according to the graphics card, and completely unzip it in the new directory; keep 2.0.5 for easy rollback, and do not overwrite and mix the two manufacturers' packages.
2. The running components/models will not be upgraded this time; patched FFmpeg, license and corresponding dependency source code will continue to be provided with the package. Please use SHA256SUMS.txt to verify the download. For application and dependent source code, see Release independent assets; for recompilation/static dependency relinking, see [Build Instructions](BUILD_2.0.6.md). 
3. The 4 groups are full. The README and this Release update provide users with the **Communication Group 5** QR code. The picture is marked **valid until 2026-10-14**; the WeChat sponsored QR code, Discord and Ko-fi will continue to be retained.
4. Please provide feedback with graphics card/driver, input source, NR/frame generation running version, processing sequence and logs. Please hide account/session information before making your log public.

Known: NVIDIA's continued memory growth has not yet been positioned/fixed; some high-magnification VFGs still cannot reach the target frame rate; AMD's real card HIP/FSR4.1, Blackmagic real input, and the long-term stability of all devices have not been fully accepted. XeSS frame generation/node offline export is still not supported. A separate hardware decoding fallback issue in Xbox logs is not covered by this fix.

---

## English release notes

2.0.6 improves NVIDIA VFG scheduling, fixes the NR-first output handoff to FSR/scaling, and adds Blackmagic/DeckLink capture compatibility. Separate complete NVIDIA and AMD portable packages are available. The application release is stable; experimental NR/community/unlock components retain their existing status.

**VFG:** bounded worker submission removes CUDA/SDK CPU work from the presentation thread. Output slots explicitly track pending/success/failure, with source-frame fallback and complete teardown synchronization. Other frame-generation algorithms and runtime binaries are unchanged. Matched adjacent RTX5070 tests with GTA 4K30, one original NR layer at internal1080p and normal GPU priority improved Medium4X from80 to120 software-present FPS (+50.0%) and High2X from35.5 to60 (+69.0%). Median rolling CPU-submission P95 changed23.450→1.198ms and30.940→1.079ms respectively. Each run used5s warmup+20s observation, VFG at4K, no competing GPU workload. These are conditional submission measurements, not screen refresh, end-to-end latency or VRAM savings. Higher multipliers remain budget-limited. Full settings/evidence and fresh release checks are linked above.

**NR → FSR/scaling:** the later stage could read the original image despite NR executing successfully, making the NR toggle appear ineffective. Both FSR and relevant scaling/reset paths now consume the completed stage output. Six reproduced failures became20 passing graph cases with zero marker error/D3D12 validation errors. This uses real FSR3.1.5 and a deterministic test NR provider on RTX5070; AMD HIP/FSR4.1 ML and Xbox hardware confirmation remain pending. The test provider is never shipped.

**Capture:** Blackmagic WDM upstream connections, HDYC/UYVY with a BT.709 fallback, exact driver format negotiation including scan/interlace metadata, disconnected driver-property dialogs, and bounded black-frame sampling diagnostics. No local Blackmagic hardware was available; this is compatibility implementation plus regression evidence, not confirmed physical HDMI acceptance.

Extract the appropriate vendor package into a new folder. Runtime/model/codec identities and patched FFmpeg are preserved from2.0.5; application and dependency source archives, notices and checksums accompany the release. Group4 is full; the supplied Group5 QR replaces the current community QR and is valid before2026-10-14. Existing donation QR, Discord and Ko-fi remain. NVIDIA sustained VRAM growth is unresolved; higher VFG multipliers and long-running cross-device stability are not universally validated. XeSS FG/node offline export remains unsupported.
