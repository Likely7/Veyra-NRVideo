# Veyra 2.1.2 local beta

This package integrates the functions and fixes completed since the release of 2.1.1 on the current main, including the work of Claude and Codex. Not published to GitHub yet.

## This content

- True dual super resolution: After basic super resolution, the first result is reduced, and then the second super resolution is performed to independently expand the second set of parameters; a normal single 8K maintains the original capability.
- Supersampling "retract to" after super resolution: Linear light retracts to higher dimensions after super resolution, and subsequent NR/frame generation runs at the final size.
- NVIDIA low latency: off, on, on + enhanced; retains the scheduling ownership of each frame generation provider.
- RX7000 NR experimental path: RedDuke Small/Original independent worker, compatible with the internal percentage of each layer; RX9000 still uses lmxxf.
- Real-time frame generation presents anchor point smoothing, VFG automatic adjustment switch and "automatic elimination of duplicate frames" name adjustment.
- Adaptive vertical synchronization capacity waiting: When the jitter is large, wait more, the upper limit is 3ms; normal automatic/allow tearing to maintain the original path. Automatic +VRR is also subject to this rule if the vertical synchronization queue is used.
- Screen capture is ready when there is no frame generation, capture frame rate, capture carrier Dolby/DTS, F7/F8, 60→30 takes the first copy and other integrated fixes.
- Minimalist volume: Fix quick drag, 0%/100% drag, input focus, Enter/numeric keyboard Enter and click blank to submit, Esc to cancel; volume operation does not trigger window movement.
- Automatically removing duplicate frames is more accurate: sporadic noise during 4K capture no longer causes duplicate frames to be regarded as new pictures, 30-frame games maintain a stable 30 frames per second, and frame generation no longer skips frames due to this; at the same time, the rough repeated judgment in the picture that will throw away half of the frame generation in still pictures is eliminated.

## Startup and setup

1. Select the NVIDIA or AMD package according to the actual graphics card used for Veyra, completely unzip it to a new folder, and run `veyra_qml_ui.exe`. 
2. This package does not include your configuration, login information and test media, and the first-time effect is turned off by default. It is recommended to use clean settings for acceptance first; to migrate existing settings, close both programs first, and then copy the old package `runtime_local/user-data-2.0.0`;Customized LUT is copied separately `runtime_local/luts`. 
3. It is recommended to decompress in a new directory to avoid leaving old DLLs/cache in the directory, which will confuse the test results; keep the old version for easy comparison.
4. The AMD package also provides two NR experimental paths, 7000/9000. RX7000 selects an actual AMD graphics card and tests it with 1080p internal size and Small first; the target machine needs to have available HIP7 driver components. This machine test cannot replace the RX7000 real card verification.

## Acceptance criteria

The submitted FPS displayed by the application is not the number of physical screen refreshes; frame generation and display delay depend on the actual capture card and monitor performance respectively. 2.1.2 Regression results, build source code snapshots and complete component identities in `package-manifest.json`, `release-runtime-manifest.json` And recorded in the development test receipt. This local test package does not represent all graphics cards or long-term stability acceptance.
