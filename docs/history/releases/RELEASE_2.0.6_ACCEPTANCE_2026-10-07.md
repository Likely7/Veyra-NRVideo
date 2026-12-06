# Veyra 2.0.6 new build release acceptance

The starting point of the product source code is bf6e651, including VFG, Blackmagic and NR→FSR, which have been repaired; this round of production changes are only CMake digital/display version 2.0.6, and the rest are release documents/scripts/user authorized group codes. The new build uses the official 2.0.5 external dependency cache. The sourceFiles of build-product.py are hashed one by one to bind the final source code (585 inputs), and historical builds are not used to pass this pass.

## Actual operation of this round

`python -B scripts/acceptance/release-2.0.6-build.py build-product veyra_qml_ui veyra_amd_nr_graph_tests veyra_lmxxf_nr_tests veyra_effect_chain_tests veyra_vfg_gpu_tests veyra_vfg_settings_tests veyra_vfg_export_probe veyra_capture_color_tests veyra_capture_format_selection_tests veyra_hdr_color_tests`: exit0, 143.859 seconds. EXE SHA256 da832280ef32d4531844a1852cb72360dfc94b5a78cac1beb1de666225b99aa2; version resources are checked by packaged independent PE 2.0.6.0. Compilation preserves existing C4244 conversion warnings and no build errors.

`release-2.0.6-amd-tests.py amd-graph after / amd-abi abi / effect-chain units`, `release-2.0.6-tests.py prepare / units / gpu`Execute in sequence, no simultaneous GPU work, private E disk profile/TEMP. NR Figure 20 use case 0 failed, 10 markers all passed/maximum code value deviation 0/D3D12 error 0; ABI62 check, effect chain 264 PASS; capture color 213 PASS, format selection 0 failed; GPU color 124 pass=1 including HDYC/flip 709; VFG913 check/settings331 check all failed 0.

| program | Second | result |
|---|---:|---|
| veyra_amd_nr_graph_tests | 2.844 | exit0 / PASS |
| veyra_lmxxf_nr_tests | 0.516 | exit0 / PASS |
| veyra_effect_chain_tests | 0.047 | exit0 / PASS |
| veyra_capture_color_tests | 0.063 | exit0 / PASS |
| veyra_capture_format_selection_tests | 0.015 | exit0 / PASS |
| veyra_vfg_settings_tests | 0.157 | exit0 / PASS |
| veyra_hdr_color_tests | 4.813 | exit0 / PASS |
| veyra_vfg_gpu_tests | 16.046 | exit0 / PASS |

`release-2.0.6-preview.py case gta-medium4 --multiplier 4 --quality 1 --no-verbose`and`case gta-high2 --multiplier 2 --quality 2 --no-verbose`: New 2.0.6 EXE, user GTA4K30 video, single-layer original internal 1080p NR, 5 seconds warm-up + 20 seconds observation; actual GPU request/effective class2 (normal), rendering queue priority0; no contention load. All PASS/no error log, normal status, readings are software submission statistics:

| Retest this round | Median FPS | Number of samples in 1 second | Total process seconds |
|---|---:|---:|---:|
| Medium4X | 120 | 21 | 43.453 |
| High2X | 60.0 | 20 | 42.437 |

This round only confirms the normal operation of the new version, and there is no new run to modify the previous binary. +50.0%/+69.0% in the release notes comes from [VFG Optimization Report](../reports/VFG_OPTIMIZATION_REPORT_2026-10-07.md)The adjacent matching experiment (80→120/35.5→60) does not use the single value of this round to calculate the percentage; the same core source code hash can be traced. Not all graphics card, screen latency, or memory gains can be extrapolated.

`release-2.0.6-exports.py exports`: Real NVENC HEVC export 720p30 medium 4X, GTA4K30+ original 1080p NR medium 4X, both 8 source frames → 32 encoded frames, 120fps/CFR/strictly incremental PTS, duration about 8/30 seconds; 4K size 3840×2160. In addition, the cancellation and missing runtime library failed to clear and passed (the missing runtime library exit1 is expected). Read-only inherits the saved 8-frame GTA fixture and does not modify the user's original video. For details of the four outputs/ffprobe/PTS, see logs/exports/summary.json.

## Post-threshold at release stage

After the clean source code is submitted and main is merged without fast forwarding, package.py generates a total of 5 assets from both manufacturers including the complete package and application/dependency source code/verification. The load-by-load hash/ZIP CRC/PE dependency/vendor boundary must be passed; cold.py only independently decompresses the final ZIP, only the system PATH/private profile runs basic playback and checks the Qt/FFmpeg module in the package. remote.py must be approved before draft → official release is allowed. The final stage results are subject to the source-audit.json, stage-AMD/NVIDIA.json, cold-verify-results.json, verify-draft.json, verify-public.json and post-release main receipt of E:/项目/Veyra/logs/release-2.0.6-20261007/; this document is fixed before packaging and does not forge cold start/remote results that have not yet occurred.

## Boundaries, censorship and protection

NR graph uses RTX5070+real FSR3.1.5+deterministic test NR provider to verify the result delivery and cannot replace AMD HIP/FSR4.1/Xbox real cards. The test provider only stores tests and is not released with the package. Blackmagic does not have native hardware; 2.0.6 does not rerun the previous USB real card connection acceptance, nor does it claim that real HDMI has been restored. NVIDIA graphics memory continues to grow without a fix, and Xbox standalone hardware decoding fallback is not within scope.

No failures occurred in this round of automatic product testing; during the script retrieval stage, an old script file name that did not exist was read and the actual vfg-opt-export.py was used instead, which did not affect product verification. Release review and correct README English QR code alt legacy group4 to group5. Both compilation warnings and ERRORs injected by test provider faults have original logs, and ABI expected errors are not misreported as real AMD inference failures. Unexpected failures at other stages must be recorded separately and will not overwrite the original receipt.

Start baseline SHA256 ee8aab7b3484eabc90d55b59547dd5bd7934b14385ebff791c6f11b2eab3aba4; guard protects 33 other working trees/495 modified/3678 old files. newQR original byte SHA256 5cb236ce664cd523681a6a4fa83180d2ada6d9fe7209a70921a0d95d93fd62bd, double QR220, original sponsorship/Discord/Ko-fi reserved. No SDK/model new source code Git, no modification of old products/user profiles/drivers/other FG, no generation of group messages/shutdown.

The complete set of products is in the corresponding directories of E:/项目/Veyra/build, tests, logs, tmp, releases, verify, archives/release-2.0.6-20261007. The actual commands, results, logs and sources are evidenced by this plan/this acceptance and each JSON. It does not claim to be an independent reviewer or that no hardware acceptance has been performed.
