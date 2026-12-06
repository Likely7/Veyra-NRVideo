# Veyra 2.1.2

2026-11-02 · Windows x64 · Upgrade from 2.1.1

This version summarizes the functions and fixes that Claude and Codex completed after the release of 2.1.1 and merged into main. Download a complete installation-free package corresponding to the actual processing graphics card in NVIDIA or AMD, unzip and run `veyra_qml_ui.exe`. The Windows file version is 2.1.2.0.

## super resolution resolution: two new ways to play

- **Double super resolution**: Basic RTX video super resolution → reduce the first AI processing result → second RTX video super resolution. The switch is under the basic super resolution. After expansion, the second reduction ratio, target size and quality can be independently adjusted; both list and node settings can be saved and are turned off by default.
- ** Super resolution and then shrink back to **: A single RTX video super resolution to a higher resolution, and then shrink back to the original size or 2K/4K/5K/6K/7K according to linear light precise area sampling. For example, 1080p → 8K → 4K, subsequent NR, frame generation and output are processed according to the reduced size. Suspends the use of this option when dual super resolution is enabled and retains the selection.
- Ordinary single-shot 8K super resolution will continue to be retained. The new dual and supersampling processing graph checks the WDDM memory budget before creating the resource and explicitly rejects the combination if it is insufficient to avoid arbitrarily reducing the user-selected size. Image quality depends on the material and parameters, and dual super resolution is an optional experimental effect.

## NVIDIA Low Latency vs. AMD NR

- **NVIDIA low latency: off/on/on+enhancement**, directly connected to NVAPI Reflex; the original frame and the generated frame are marked separately to avoid repeated sleep in the frame generation path. User selections are saved and compatible with old low queuing configurations; XeSS uses the provider's own schedule. The actual benefits of queuing reduction vary with device and setting.
- **Added RX 7000 · RedDuke Experimental NR**: Select "RX 7000 / 9000 · AMD NR (Experimental)" for the NR version, the program is routed according to the graphics card; the performance optimization switch corresponds to Small/Original, and each layer is compatible with 25%–100% manual processing ratio, preset and session. Isolated via independent workers, separate from the lmxxf and NVIDIA paths of the RX 9000.
- AMD NR relies on HIP 7 driver components already installed on the system; the actual graphics card driver is not included in the package. RX 7000 access has completed native protocol, settings and interface verification, and real card adaptation is provided as an experimental function. Live video is synthesized to output size using internal budget-constrained inference sizes.

## frame generation, deduplication and frame rhythm

- Corrected the problem that automatic elimination of duplicate frames is too sensitive to capture tiny noise: the whole picture comparison allows a very small amount of components to exceed ±3 levels, and continues to refer to the latest truly new picture, retaining slowly changing cumulative recognition capabilities.
- Delete the extra 64×36 rough brightness judgment in the picture to prevent the calculated generated frames from being mistakenly discarded again. Corrected the duplicate filtering path for the problem that after frame generation of 30 frames of content, the performance only reaches about 45 FPS.
- The same batch of T911, 4K60 NV12, and PS5 30-frame content **5401 samples/90 seconds**: the old algorithm misjudged noise 5 times, and the new algorithm 0. In the real machine short test, 86 noisy repeated frames were correctly identified. These are results from this sample and are not guaranteed performance for all capture devices.
- Smooth source timestamps and callback presentation anchors to maintain low queuing; 60→30 capture retains the first copy of repeated images to reduce additional waiting. The interface name is unified as "Automatically eliminate duplicate frames".
- **VFG automatic regulation**: List/node frame generation quality area can be switched on and off. Under real-time 2X load, the next faster model can be selected for the current frame pair; the existing off selection remains. Model preloading requires sufficient video memory, which occupies an additional 1.9 GB at 4K.
- **Vertical synchronization jitter adaptation**: When the vertical synchronization path is valid, the output is no higher than 80 FPS, and has a smooth anchor point, the generated frame capacity waits for adjustment with the callback jitter, with an upper limit of 3 ms. Also applicable when vertical sync path is selected in automatic mode. Short test with real 60 Hz playback injected 1.9 ms jitter: DLSS generates frame submission gap of about 37.7 → 5.6 times/min, VFG mid-range about 5.6 → 2.8 times/min; this is a software submission statistic and is not equivalent to physical display frame drops or screen end-to-end delay.

## Capture, sound and daily operations

- **Screen Capture Frame Rate**: Fixed Windows Graphics Capture default 16 ms update interval conflict with high refresh desktop rhythm, improved capture rate limiting and HDR state caching. Native 60 FPS source test, old approx. 53.55/53.72 FPS, corrected approx. 60.00/59.99 FPS (capture capped at 60/120).
- **No frame generation capture delay**: The capture/screen capture is rendered directly after the GPU is ready, removing the additional hold caused by fixed first frame anchor point.
- ** capture card Dolby/DTS carrier audio**: Automatically recognizes IEC 61937 AC3/EAC3/DTS transmitted through the universal 16-bit two-channel PCM pin, decodes and mixes it into stereo, and retains the center vocal. The ordinary PCM path is maintained; the capture card is required to transparently transmit the carrier as it is.
- **F7 screenshot, F8 start/stop recording**, game mode is also available, and can be rebind in settings.
- **Minimalist volume**: Fixed fast dragging, 0%/100% endpoint difficulty dragging, and window dragging preemption; enter values and return/keyboard Enter/click blank to submit, Esc to cancel; keep the control bar and focus stable during editing.
- The bridging layer is split according to responsibilities, and the public QML panel and historical status processing are combined; the development directory, branches and document archives have unified entrances to facilitate subsequent maintenance.

## Validation and components

This time, the program built directly using Claude’s latest deduplication and repair: product submission `358be8cfe82a1563cc05fdeca34f684a0e95b6fc`, main EXE SHA256 `33d8e615666365ba84f1cfebbc6ffef4bb6c2dbaf08119bdad6648e7d9cefa44`. Only the description, QR code and packaging metadata are updated during release and compilation, while verified bytes are retained for programs, QML, shaders, runtime libraries and models.

The build passed 8 combination sync/setup checks, QtQuick **132 pass/0 fail/1 skip**, DLSS/VFG/XeSS functionality short test, and NVIDIA/AMD two-pack unpack cold boot. The main test device is RTX 5070; the basic cold boot included by AMD on this device cannot replace the RX 7000/9000 real card inference acceptance. Submitted FPS and generated frame statistics do not represent monitor scan output. The runtime identity and experimental tags can be found in the package manifest, license and [corresponding source code description]](BUILD_2.1.2.md). 

## Upgrade and keep settings

1. Exit the old version and the new version, and confirm and back up the data location in the old version "Settings → About → User Data → Open Directory".
2. It is recommended to completely unzip the 2.1.2 package of the same graphics card type to a new directory, and then unzip the old version **`runtime_local/user-data-2.0.0`** Copy to the same location in the new version; the customized data directory is subject to the software display.
3. Custom LUT copied separately **`runtime_local/luts`**. Only migrate your own data, don't move the entire old `runtime`/`runtime_local` Or the old DLL is overwritten into the new package.
4. The same graphics card type can also be overwritten and decompressed after exiting, but overwriting will not delete the old redundant components. In order to keep the component list consistent, this time the "new directory + migrated data" will be used first; the old package will be retained for easy rollback.

Download: [2.1.2 complete running package](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.1.2) · [Application and RX 7000 network corresponding source code](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.1.2-sources). Running out of the box only requires a graphics card package and does not require downloading the source code package.

---

## English — Changes since 2.1.1

- **True dual RTX Video SR:** first SR result → downsample → second SR. A switch beneath base SR expands independent second-pass controls. Off by default. Ordinary single-pass 8K remains available.
- **SR then resolve down:** render higher with RTX Video SR, then exact linear-light area-downsample to source/2K/4K/5K/6K/7K; subsequent NR/FG uses the resolved size. Paused while dual SR is active. New graphs check WDDM memory budget before allocation without silently changing requested sizes.
- **NVIDIA Low Latency:** Off / On / On + Boost, direct NVAPI Reflex with separate source/generated-frame markers and no duplicate Sleep. XeSS retains provider-owned scheduling. Settings persist and migrate.
- **Experimental RX 7000 NR:** isolated RedDuke worker, Small/Original model choice through the performance switch, per-layer 25–100% scale and saved sessions/presets. RX 9000 lmxxf and NVIDIA paths remain separate. Requires installed HIP 7 driver components; real display drivers are not bundled. RX 7000 hardware inference is offered as experimental.
- **Precise content dedup:** tolerate extremely sparse capture noise in full-frame comparison, retain the last accepted new frame as reference, and remove the coarse 64×36 discard that could throw away already-computed generated frames. The same 5401-sample / 90-second T911 4K60 NV12 PS5 sample changed from five false-new classifications to zero. 60→30 capture retains the first duplicate copy.
- **Frame pacing:** smoothed source/callback anchors while retaining low queue depth; optional VFG 2X automatic regulation can select the next faster model for a pair under load. Preloading needs free VRAM (about 1.9 GB extra at 4K). Effective VSync paths with smoothed anchors and output ≤80 FPS adapt generated-frame capacity waits to callback jitter, capped at 3 ms. A short 60 Hz replay with injected 1.9 ms jitter reduced software generated-frame submission gaps from 37.7 to 5.6/min for DLSS and 5.6 to 2.8/min for medium VFG; these are not physical scanout or end-to-end latency measurements.
- **Capture:** fix WGC's default 16 ms update cadence on high-refresh desktops (local test: ~53.55/53.72 → 60.00/59.99 FPS for a 60 FPS source at 60/120 caps), cache HDR state, and present ready no-FG capture frames without extra first-anchor holding.
- **Audio:** detect IEC 61937 AC3/EAC3/DTS on generic 16-bit stereo PCM capture pins, decode/downmix with centre dialogue retained when the card passes the carrier unchanged.
- **Controls:** rebindable F7 screenshot/F8 recording, including game mode; Cinema volume fast dragging/endpoints/focus repaired, Return/keypad Enter/click-away commit and Esc cancel. Shared QML/bridge and repository maintenance improvements.

**Build and validation:** executable PE 2.1.2.0, product commit `358be8c`, EXE SHA256 above. The tested binary/runtime/model/QML/shader bytes are preserved. Eight contract/settings groups, QtQuick 132 passed / 0 failed / 1 skipped, GPU functional checks and both clean-package cold starts passed. Most tests used RTX 5070; basic AMD-package playback there is not AMD inference certification. Experimental/community runtime identities and licences are included; no claim of official NVIDIA partnership or universal hardware validation.

**Upgrade:** close Veyra and back up the directory shown in Settings → About → User data. Prefer extracting the matching GPU package into a new folder; copy only `runtime_local/user-data-2.0.0` and your custom `runtime_local/luts` (or use the displayed custom data path). In-place overlay is possible after exit, but does not remove stale components; do not overwrite new DLLs with an entire old runtime folder. Keep the previous package for rollback. [Application and RX 7000 network source](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.1.2-sources); unchanged dependency sources are linked in [BUILD_2.1.2.md](https://github.com/Likely7/Veyra-NRVideo/blob/v2.1.2/docs/BUILD_2.1.2.md).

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
  <img src="https://raw.githubusercontent.com/Likely7/Veyra-NRVideo/main/docs/images/community/group-8-20261102.png" alt="Veyra Communication Group 8" width="220">
</p>

Left: WeChat sponsorship (voluntary, does not affect functionality); Right: Communication group 8. The group code is marked in the picture and is valid before **2026-11-09**. Please check the warehouse for updates when it expires.

Left: optional donation; right: community group 8. QR valid before 2026-11-09.

[Veyra Software Knowledge Base / Knowledge base](https://qcnv4i7tnd7l.feishu.cn/wiki/space/7688258025282358221?ccm_open_type=lark_wiki_spaceLink&open_tab_from=wiki_home): A collection of usage documents for four group chats, covering software and capture card FAQs.
