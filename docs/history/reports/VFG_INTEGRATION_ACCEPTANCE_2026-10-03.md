# VFG full range access acceptance (2026-10-03 task, 2026-10-04 local delivery)

## Implemented and actually verified

`codex/vfg-integration-20261003` Access NVIDIA Video Effects SDK 1.3.0 native VFG,
Contains 2X/3X/4X/5X/6X/7X/8X, Low/Medium/High (default Medium). List and node modes,
Presets, restart sessions, live previews, and process-isolated video exports all have access. VFG does not borrow DLSS to generate results.
The previous five field fixes and AMD NR 0.39 resources are retained; the actual machine boundaries of these features are still in the original acceptance report.

The product code uses C++ native API, D3D12/CUDA shared buffer/fence; NVENC receives GPU texture,
There are no new production path pixel readback, pass-by-pass CPU fence wait, or Python/Streamline/ReShade dependencies.
FrameBatch=8, generation pool 14, output pool 16, present/encoder descriptor is derived according to pool size;
DLSS compatibility with the original ten full-size textures remains. FG after enhancement, before OSD/subtitles, source PTS/epoch
Keep true to the lease; each subframe is saved independently and the last output is not repeated seven times.

Native: Windows x64 / RTX 5070 / driver **616.56**, not the commenter's 616.92.
All the evidence is in `E:/项目/Veyra/logs/vfg-integration-20261003`;Media/portrait/session tests in the same task.

| examine | Results and evidence |
| --- | --- |
| final product compilation | `build-product-v4.log`, MSVC/Ninja 51-step exit0, including QML, engine, native/export probes and regression |
| Native 720p | `native-720-v2.log/json`, 463 checks/0 failures, 21 combinations each of RGBA8 and RGB10A2 |
| Native 4K | `native-4k-v1.log/json`, 463 checks/0 failures, same all magnifications/quality; D3D12 debug errors=0 |
| True output and cut mirror | 8X Each group has seven different hashes, and the middle position of the moving tiles is in order; manual cut and current input byte error=0; invalid slot/9X rejected |
| Settings vs. old format | `unit-v4/summary.json`, VFG 331 checks, old PresetLibrary/RepairPreset/RepairContract/EffectChain, Qt Quick 39 items all exit0 |
| 21 authentic exports | `export-all-v2/summary.json`, 720p30, 2..8 × triple quality, NVENC HEVC; output 16..64, 60..240 fps per 8 source frames, video duration/audio track maintained |
| 2K AVI + NR + 4K SR + 8X | `combinations-v4/2k30-avi-nr-highest-sr4k-vfg8.log`, 2560×1440/30fps AVI, highest SR file, native 3840×2160 NR, 4K VFG Medium8, 24 sources + 161 generation + 7 tail hold = 192 output, 3840×2160/240fps/0.8s |
| 24/60fps, cancellation and failure | `combinations-v4/summary.json`, 24→192fps, 60→480fps; Cancel does not improve the final file; Missing SDK Export explicitly fails, impersonation is not successful |
| Actual GUI | `ui-v4/summary.json`, all magnification hot switching, 8X triple quality, pause/seek/resize/resume, node/list independent quality, two preset save and restart pass |
| worker freeze | Same as the GUI test: after starting 8X Medium, the parent process is changed to 2X Low, and the worker still outputs 64 frames/240fps; the new settings in operation are not read. |
| Missing runtime preview | `ui-v4/missing.log`, fgActive=false, fgEnabled=false, multiplier=1, 9.1667s progress continues, the warning clearly names VFG |
| Portable staging for real-time running | `ui-package-stage-v3/summary.json`, PATH is Windows only, no VFG environment variable; full magnification/quality, real DLSS6↔VFG8 switching, save and restore, missing component rollback passed; SDK passed from `runtime/nvidia-vfg` load |
| Non-default quality worker freezes | `ui-package-stage-v3/export-worker-29212.log`, the parent process starts 8X High and then changes to 2X Low, worker SDK `multiplier=8 quality=2`, output 64 frames; log `vfgQuality=2`, does not rely on the default Medium manufacturing pass |

The 21 derived head and tail padding are existing CFR strategies: N sources, (N−1)(M−1) generates, and M−1 tail holds.
Logs are counted separately; tail holds are not counted as algorithm-generated frames. The output magnification does not mean that each video image should be different from each other.

## Performance and usage boundaries

natively tested `groupWallMs` Contains CPU commit, GPU copy, final diagnostic synchronization/readback preparation,
Can't call pure model time or screen delay. 720p Medium8 is about 22.0–23.3ms/group, High8 is about 105.8–107.2ms;
4K Medium8 is about 37.0–38.5ms, High8 is about 123.8–131.0ms. The test is a synthetic moving tile short test.

Real GUI's short window submission readings (ui-v4): 2/3/4X Medium=60/90/120 times per second;
8X Low is about 241, Medium is about 118, High is about 60 and clearly shows "scheduling downshift". Window short readings include jitter,
Not physical screen FPS, stable performance guarantees, or end-to-end latency. High-end 8X can be completely generated offline; real-time playback is still performed
Existing 1X audio/PTS budget allows skipping preview enhancement opportunities or reducing build effort without logging.

The official hardware range of Windows is Ada/Blackwell (RTX40/50); this round only verifies 5070. 6X–8X is explicitly experimental.
3X/5X/7X comes from the public magnification API, which has been verified item by item and is not called the official game production file.
RGBA8/RGB10A2 bridge supports special acceptance not equal to HDR chroma; scRGB half-float is not in VFG
Native encoding range, preview turns off the effect and prompts when initialization is rejected. Video image quality AB, RTX40, 616.92,
Capture card/host VFG, long stability, VRR/physical display rhythm and screen/controller end-to-end delay have not been measured.

## Save, rollback and confrontation self-examination

Stable backend ID4, standalone vfgQuality 0..2; old ID/default and backend magnification cap retained. PresetStore28,
PresetLibrary7, ChainSession5, worker ABI8, old data defaults to Medium; new library/session
use `.vfg` Next file, old data is retained. Presets that only apply color do not override frame generation quality. Mission Freeze includes VFG quality.

The missing SDK has exposed actual bugs: the engine multiplier has been reduced to 1, and the UI is still enabled/8X.`ui-missing-diagnostic`
Record active=false/enabled=true/position=9.2; published rejection revision and press latest request on facade
Synchronize backend/magnification/quality, old rejection does not cover later selections; ui-v4 verifies that the UI is consistent with the engine.
VFG does not use external motion, and does not start additional useless optical flow even when switching from the DLSS preset of explicit OpticalFlow;
External guidance for NR/SR remains. Inaccessible runtime paths are judged by error_code, and the component page will not throw a filesystem exception.

Self-check coverage: highest subframe/pool/SRV offset, GPU handoff/post-fault signal, borrowed CUDA memory
Ownership, destruction order, distinct output, PTS/tail holds, old schema, newer UI requests and fallback on failure.
This is self-examination and real automated testing of this Agent and does not claim an independent reviewer or hardware acceptance that has not occurred.

Early failure retention: void ABI/packed enum of native-v1, private test API of product-v1,
Missing argv for unit-v1, old illegal enumeration value for unit-v2, excessive microsecond fps assertion and error log path for export-v1.
GUI ui-v1 pauses when running in parallel with Qt Quick; the GPU is drained normally and there is no evidence of stuck. Focus/key interference is inferred,
Serial ui-v2/v4 works fine. The above first failure record cannot be regarded as the final pass.

Portable staging is missing SDK for the first time: the package actually ends with `runtime/experimental` For the existing root directory, initially placed in
`runtime/nvidia/vfg` Unable to find; auto-discovered sibling rerouted `runtime/nvidia-vfg`. Independence this time
Run the test to find actual packaging errors, do not replace the final package test with development environment variable testing. Old DLSS hot swap
The test used to only check the pending setting; this has been changed to wait for the real "DLSS 6X" run tag and frame out before returning to VFG8.

## Origin and local delivery status

NVIDIA official wheel0.2.0.0/SDK1.3.0, 435809365 bytes, SHA256
`5aaf6a42bc6b6dbbf52fcb714194c994a6893cbbf7ada38bc2165a1f83e4a6fc`. 
MIT sample fixed `52011f89c1741d06b40ea312af1f20be8be9ec62`, see THIRD_PARTY_NOTICES for modification/source.
Closed source runtime differs from sample license; fourteen required DLLs are kept as-is in the local candidate `runtime/nvidia-vfg`, 
independent `vfg-runtime-manifest.json`/License, does not enter the source code Git, and does not increase the user runtime library hash lock.

Product code archive `0d891731ba6556c47563a090c5746bac803cabe4` /
`checkpoint/vfg-code-20261003`; After that, only the package assembly/acceptance scripts and documents will be repaired, and the product source files will remain unchanged.
VFG 14 DLL has been verified item by item. The original SHA256/version/Valid NVIDIA signature, the original 43 running components and patched
FFmpeg retains its existing identity. Both are group package audits, not user-replacing load locks of the runtime library.

final directory `E:/项目/Veyra/test-packages/vfg-integration-20261003/`: 

| Deliverables | Size / SHA256 |
| --- | --- |
| `Veyra-2.0.2-vfg-20261003-win64-portable.zip` | 1151602649 bytes; `8efb3189ff47f00f63672c6d5259a6be4ca004a638432a116f27db6850426ee2` |
| `Veyra-2.0.2-vfg-20261003-source.zip` | SHA256 `5e575a74e9927ab27b520c00fabd005e0310070ad2a51c736ea52d211721e7cf`;Source code snapshot `003f897f6e26141c68d708eb305179a3ce51290b` |

`vfg-package.py archive` exit0, 2077 payload files are verified one by one, using SHA256
`be4da2ff173aa74de8e2e1d5ecc73d40a23584ba8898ffd534e636a8793b3d6b`. 
The source code ZIP is physically separated from the runtime library/SDK/model; the product code in the source code snapshot is consistent with the above product archive.

`python -B scripts/acceptance/vfg-clean-smoke.py` exit0: Independently extract from the final ZIP,
Windows PATH only, None `VEYRA_VFG_RUNTIME`, actually run the VFG in the package; run/restore/missing
Passed the three stages, passed the real DLSS6↔VFG8, all gears, High8 worker freeze (parent process changed to Low2),
HEVC outputs 64 frames/240fps and retains the audio track. GPU/software renders six pages of each home/pro/node/exp/set/min,
The background alpha of the 12 screenshots is 255, and the system exits normally; the 2077 payload hashes are consistent before and after running.
evidence `logs/vfg-integration-20261003/clean-smoke/summary.json`, 
`ui-package-final/summary.json`, the screenshot is at `verify/vfg-integration-20261003/{gpu,software}-evidence`
and `tests/vfg-integration-20261003/ui-package-final`. The independent native video window in the screenshot is not controlled by
Qt grabToImage capture, does not take screenshots of the blank video area to prove the video image quality.

This report within the final ZIP retains the snapshot before packaging; the final acceptance and hash are saved in the same directory.
`Veyra-2.0.2-vfg-20261003-delivery.json` and `DELIVERY.md`, to avoid repeatedly modifying the packet to write its own hash.
The final available portable directory, ZIP, source ZIP, current build and necessary evidence retention.
The operations of deleting duplicate decompressed products in this round of tests/app and verify will be automatically approved. `blocked by policy`
Denied, not executed, no specific reasons provided; two copies withheld. Directories whose field tasks were previously rejected were not retried.

`source-isolation.json` Verify that the desktop status is the same after normalization by encoding/newline, working/index patch
The same byte by byte, the 11 untracked source code hashes are the same; main is still
`66cd3e50590766e5a654528ab61e491dc4d30c83`. Do not compare status raw bytes as equal.
This round is archived locally in an independent branch and has not been merged into main, pushed or publicly released.
