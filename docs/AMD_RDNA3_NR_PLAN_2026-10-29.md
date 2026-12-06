# RX7000 NR access execution record

User 2026-10-29 authorized to join RX7000 support, including Small performance model. Baseline e7a9ae1, branch codex/amd-rdna3-nr-20261029, checkpoint/pre-amd-rdna3-nr-20261029; do not merge main, do not push/Release. Keep the RX9000 lmxxf path and do not change the actual configuration/driver/existing SDK and running components.

Uses RedDukeDev/dlss5-nr-amd-custom MIT network layer (fixed ab455d179922adc11f65675d399e1d553bf423f0), does not directly connect to the game agent, and does not introduce ReShade/OptiScaler. The network runs in an independent Veyra worker process, isolating ZLUDA/NGX/NVAPI stand-ins and NVIDIA links; D3D12 shares textures/fences, does not read back images, and does not use upstream asynchronous old residual reprojection. Each inference corresponds to the current source frame; the main image continues to use the existing NR size, HDR proxy, residual, preservation and history synthesis.

Steps: Verify dependencies and network layer contracts; implement bounded shared GPU protocol and Small/Original selection; connect existing AMD NR interface and hardware capabilities/component errors; build and CPU/D3D12/settings/QML regression; create private configuration test entry, retain source code and license/manifest/necessary evidence. Each test ≤300 seconds, build concurrency 2/≤900 seconds.

All products unify the amd-rdna3-nr-20261029 task directory under E:/项目/Veyra, reuse the build and test run directories, and do not copy the complete project. The external fixed open source source code and running components are in deps/amd-rdna3-nr-20261029; the proprietary DLL/model/compilation cache is not included in the source code Git. The final verification record is based on actual verification; this machine does not have RX7000, and the simulation contract/native D3D12 test does not pretend to be full card reasoning, image quality or performance acceptance.

## Achieve results (2026-10-30)

AMD runtime numeric ID 4 remains unchanged, RX 7000 is routed to RedDuke worker based on actual adapter, RX 9000 remains at lmxxf 0.44. File existence is not regarded as graphics card support, and FSR4 is not easily opened to 7000. Performance mode corresponds to Small (preset 2), and Close corresponds to Original (preset 1); each layer's model and percentage are saved independently, and the list and nodes share the existing editor. The internal size still complies with the existing AMD upper limit: pixels ≤ 1920 × 1080, width ≤ 2560, height ≤ 1080; manual 25–100% is supported, and excess budget will be handled according to the existing size policy. Input can be higher than 1080p, internal budget is not equal to final display size.

Each layer is an independent sub-process, and the main program does not load the ZLUDA avatar. linear RGBA16F is encoded into the RGBA16F display proxy required by the upstream through Veyra's existing parity encoding; zero depth/motion, reset per frame, existing HDR base restoration and residual/protection/history are processed by Veyra. Intensities are blended during decoding, and the network is not rebuilt repeatedly with the slider. An original 310.9.16.0 DLL hosts two models, and the worker is rebuilt when the model is cut.

GPU order: source queue signal → CUDA external semaphore wait → network enqueue → CUDA private completion fence → worker D3D12 queue wait → GPU valid mark → public done fence → source queue wait and decode. The default flow completion sequence follows the sequence used for upstream gate event synchronization; this machine cannot verify the actual driver interoperability between ZLUDA and RX7000. The initialization clearly requires native shared textures and GPU semaphore, and does not allow CPU pixel readback. The steady state does not wait for CPU GPU-completion, and the control message only confirms submission. Bounded 8-slot result queue; initialization takes up to 180 seconds and is ready only after warm-up is completed. The steady-state 5-second worker watchdog only terminates the sub-process of this layer and releases its own waiting; when there is no valid GPU mark, the output accurately retains the current source image, and old results cannot be used to pretend to be successful.

## Sources, Components and Build

For details on open source sources and modifications, see `third_party/redduke/VEYRA_ORIGIN.md`. Source code preparation:

```
python -X utf8 -B scripts/amd-nr/prepare-rdna3-source.py --out E:/项目/Veyra/deps/amd-rdna3-nr-20261029
python -X utf8 -B scripts/acceptance/build-recording-handoff.py --task codex-amd-rdna3-nr-20261029 --root E:/项目/Veyra/worktrees/screen-recording-fix-20261022 --build-dir E:/项目/Veyra/build/claude-screen-recording-20261022 --reconfigure --label 2.1.1-test --jobs 2 --option VEYRA_RDNA3_NETWORK_SOURCE_DIR=E:/项目/Veyra/deps/amd-rdna3-nr-20261029/prepared veyra_qml_ui veyra_amd_nr_worker veyra_amd_nr_test_worker veyra_rdna3_nr_contract_tests veyra_lmxxf_nr_tests veyra_repair_contract_tests veyra_effect_availability_tests veyra_nr_model_settings_tests veyra_ui_i18n_tests
```

Subsequently, only the affected targets will be rebuilt, and the final product/worker/GPU test batch will exit 0 in 6.1 seconds, log `logs/codex-amd-rdna3-nr-20261029/build-20261030-005622/compile.log`. QtQuick another target `veyra_qml_quick_tests`. There is no claim that existing compile warnings disappear.

Upstream 1.3.0 download package 502830084 bytes, SHA256 `779b7d375bbe6d2419bcbd68e3d229c84acf09c74206837cfb0e12a253da1b00`. Screened 24 components of 470,120,771 bytes, added two ZLUDA licenses and local native workers; the stager reviewed the original network Valid NVIDIA signature, version and SHA to form 27 manifests. The original model, 11 NR cores, cache and open source compatibility layer all leave E disk task deps, GPU decoding shader single column SHA; driver/HIP SDK is not copied with the package. Existing running components remain unchanged, and the official release whitelist will not be expanded. The cache in the local app is an independent writable copy, and other read-only components can be hard-linked to this task deps.

```
python -X utf8 -B E:/项目/Veyra/tmp/claude-sr-stage-20261028/stage_app.py
python -X utf8 -B scripts/amd-nr/stage-rdna3-runtime.py --dependency-root E:/项目/Veyra/deps/amd-rdna3-nr-20261029 --components E:/项目/Veyra/reports/amd-rdna3-nr-20261029/runtime-components.json --build-dir E:/项目/Veyra/build/claude-screen-recording-20261022 --app E:/项目/Veyra/tests/claude-sr-stage-20261028/app --report E:/项目/Veyra/reports/amd-rdna3-nr-20261029/staged-runtime.json
```

## Verification and failure records

Execute script `reports/amd-rdna3-nr-20261029/run.py`, GPU/CPU/lmxxf are respectively `gpu final`, `cpu final`, `lmxxf final` Run; QML starts with `qml rdna3-ui-fixed` run. Practical application fixtures `scripts/acceptance/amd-rdna3-ui.qml` by epicycle `ui.py` Mount in independent data-dir, then `--verify` Restart retest.

| examine | actual results and boundaries |
|---|---|
| D3D12 cross-process protocol, color, model coexistence, wrong order/crash/no result protection | 54 items 0 failed; clearly copy the test worker, not NR inference |
| GPU capabilities/routing/protocols | 72 items with 0 failures |
| Existing repair contract | 300 items with 0 failures |
| RX9000 lmxxf original ABI and GPU contract | 66 items 0 failed; fake provider, not RX9000 inference |
| NR settings, old configuration, Small/Original per layer, all 76 percentages and export freeze | 0 failed; not AMD exported real card acceptance |
| QtQuick | 123 passed, 0 failed, 1 item was skipped |
| Actual application list/node save and restart | Passed, no QML errors; original user configuration SHA has not changed; NVIDIA will not be misjudged as AMD available due to new components |
| translate | 2712 items, 0 missing, 0 placeholder questions |
| RTX5070 native NR+SR+DLSS 2X+Boost returns | 22.47 seconds, passed; 149 frames processed, source time rate 0.987573, clean stop |

NVIDIA's actual measurement reuses the old runner, and the real receipt is at `reports/nvidia-low-latency-20261028/gpu-native-effects-2-2-rdna3-regression.json`; The log is not disguised as a new directory. The remaining receipts are located at `reports/amd-rdna3-nr-20261029`, original log `logs/amd-rdna3-nr-20261029`, also retained on failure.

The initial compilation encountered WinRPC small macro and shared handle interface type errors, and the build passed after correction. The initial color fixture mistakenly regarded the existing 8bit parity as an identity mapping; it was changed to independent CPU golden and used the RGBA16F proxy required by the upstream. FP16 conversion rounding differences caused a round of overly tight fixtures to fail; ultimately checking encoding within 1 FP16 ULP with CPU double precision transfers, respectively, and then checking decoding with actual quantization agents, without relaxing unmarked fallback (error strictly 0). QML mock repeated the statement for the first time to automatically generate a signal, causing the test program to exit, and passed after correcting the fixture. The actual UI fixture encountered the Item's own layer attribute masking function, and the empty node graph did not add NR. The two failures were independently retained; after changing the fixture, the list/node and restart passed. The CPU runner initially failed to pass the setting output directory and passed it after filling in the parameters. The above does not modify historical failure logs or product expectations to fake passes.

## Local delivery and acceptance boundaries

Entrance:`E:/项目/Veyra/tests/amd-rdna3-nr-20261029/startRX7000-NR test.cmd`;Reuse app:`E:/项目/Veyra/tests/claude-sr-stage-20261028/app`. The entrance uses a dedicated interactive-profile, does not automatically open the media, turns off the first effect, and does not touch the real user configuration. Selected actual RX7000 adapter and AMD NR; tested with 1080p internal Small first. The target machine needs to have available HIP7 driver components (System32 or absolute HIP_PATH). If it is missing, the reason will be given; the initialization must actually import the shared resources successfully.

The current machine is RTX5070 and does not have an actual RX7000 card, so we cannot claim that the entire 7000 series has been run through. The actual inference, Small/Original image quality and performance, native HDR proxy restoration, real export, capture, VRR and long-term stability of RX7000 have not been accepted; GPU contracts or upstream data are not replaced for field verification. The original 8K final output + NR + VFG dangerous combination is not rerun. There is no merge of main, push or release; the official 2.1.1 package does not include the new features of this branch. For closing file identification, protection, cleanup and submission information, see `reports/amd-rdna3-nr-20261029/FINAL.json`. 
