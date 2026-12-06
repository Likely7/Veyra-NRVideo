# RTX 30 Experimental NR is all about first launch

User authorized implementation on 2026-09-14. branch `codex/rtx30-nr-safe-defaults`, audit and archive before starting work `11977ab`. This round is only implemented and verified locally, and no new version will be released. For previous research, see [Run Component Audit](RTX30_NEURALSCREEN_AUDIT_2026-09-14.md). 

## Realization and boundaries

- The NR running version adds "RTX 30 Compatible·Experimental". The original version and RTX 40/50 Community Edition are retained, the setting enumeration is added to 2, and the existing preset meaning is not changed.
- User provided `neuralscreen-v1.8.2-full/native/nvngx_dlssnr.dll` Copy as is to ignored `runtime_local/nvidia/nr-ampere/`. SHA256 `DCC0DC2414AEDEC4A8E084647070383BE068554042587180C20C784D4772D36F`, 165840496 bytes, 310.8.0.0, signature `HashMismatch`. The DLL has not been modified, re-signed or submitted, and the Release default run file whitelist has not been expanded.
- Compatible adaptation is implemented independently, only replacing the GetProcAddress import pointer of the selected NR module itself, so that its schema query enters a dedicated wrapper. Compatible architecture values are only returned if the query is successful, the physical GPU belongs to the actual D3D12 adapter LUID, and is the Ampere architecture. Unknown handles, other queries, and other GPUs retain the original results; the system NVAPI function entry is not modified. RTX20 is not supported.
- Differences from the upstream behavioral reference: do not use the full-process NVAPI function instruction patch, do not default unknown handles to graphics card index 0; use the original graph reconstruction and GPU drain sequence, and restore the import pointer when uninstalling. The upstream worker implementation is not copied.
- Turning this option on does not unlock DLSS FG. Whether NR is successful, performance and image quality need to be tested by RTX30 users; this machine only has RTX5070.
- The default settings for first startup are NR=false, SR=false, internal FG multiplier=1, and total enhancement=false; the underlying PlayerOptions are closed synchronously. Parameters such as optical flow retain the default selections, but the fully-off state does not automatically perform enhancements due to these selections.
- Saved presets and last confirmed settings will continue to be restored without clearing personal configurations. The full effect refers to a clean first installation; if NR is turned on for existing configurations, it will not be turned off automatically for the user after the upgrade. The software also does not modify Smooth Motion in the NVIDIA App.
- Carrying bag scanning has been added to disable personal settings file checks. Subsequent releases still need to use the script whitelist and re-create clean packages; GitHub's existing 1.1.0 assets have not been replaced.

## How to operate

Start local `out/remoteplay/product-repair/veyra.exe`(The desktop "Veyra PS5 Beta" shortcut also points to it). In professional mode, select the NR running version "RTX 30 Compatible·Experimental", and then turn on NR. Simply selecting the running version will not automatically turn on the effect. For the first time on RTX30, keep the real-time file, turn off SR/FG, confirm that NR is individually valid, and then turn it on one by one.

The native components have been placed. Copying the EXE to other computers alone will not come with running components; future releases need to independently handle the source, manifest and distribution scope of new components. When this component is missing, a loading failure should be reported and the original pipeline should be restored. You cannot secretly switch to another version.

## Verify records

Evidence catalog:`logs/rtx30-defaults/`, do not submit local logs or test graphs.

1. `out/release-1.1.0-build.cmd`: The complete incremental compilation passed; later the new same-process switching test was rebuilt and passed. log `build.log`, `build-final.log`, `build-switch.log`. 
2. `veyra_repair_preset_tests.exe out/rtx30-preset-test.v1`: Default and 42 groups of old backend migration passed; newly added Ampere default round-trip, 48 groups of architecture/selected handle/query result policy check passed.
3. `veyra_ui_contract_tests.exe out/rtx30-ui-clean-test`: Passed, including the first full shutdown, saved parameter recovery and damaged configuration protection, and layout testing of four DPIs. The test parameter should be a separate new directory.
4. `veyra_nr_ampere_tests.exe runtime_local/nvidia/nr-ampere`: Real NVAPI routing/selected GPU query/unmodified system entry, three installation and uninstall passes. The RTX5070 architecture is 0x1B0, so rewrite=false; this is not evidence of Ampere’s real machine passing.
5. `veyra.exe <User 4K video> --smoke-seconds 12 --nr --nr-ampere --realtime`: The native RTX5070 created NR Feature 18 successfully (0x1, SEH=0), output 162 frames, failed=false.`ampere-play.log` Contains historical append logs, and only the current session starting at 2026-09-14T06:48:23Z is used as evidence for this time. initial `--smoke-save` It is not associated with the corresponding screenshot test switch, so no screenshot was generated this time; the following item adds actual output verification.
6. `veyra_nr_runtime_switch_tests.exe <User 4K video> logs/rtx30-defaults/switch`: In the same process, first turn off all playback, then Ampere → Original → Community → Ampere → All off, 16 assertions passed. Four real Feature 18 Creates were all 0x1/SEH0. Each time it was confirmed that the current revision has taken effect and there is an actual NR Evaluate; four 3840×2160 PNGs were saved (the files are valid and the RGB standard deviation is non-zero). This check verifies output and switching, not a judgment of image quality. Both Ampere uninstalls have restore=true, and the system architecture is not disguised.

7. `powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/gates/delivery.ps1 -Root <project root> -BuildDirectory <project root>/out/remoteplay/product-repair`:23/23 passed, 47.26 seconds. evidence `logs/delivery/e4d638da6ada4df58e208c1545a35171/result.json`. Covers true NR/NVOF, native 4K, play/pause seek, JPEG, H.264/HEVC NVENC with audio track export and cancellation. Unified access control is explicitly added `--nr`, to prevent the original NR regression from turning into a bypass test after the first default of full shutdown.

Local EXE SHA256 built:`7E3A86371544D27173195E9D6E9071B467CB6261F2E1370D2FF3AC1E69F785B5`. The original desktop PS5 test shortcut points directly to this file and does not need to be replaced again. old `Veyra.cmd` quoted `out/build/x64-release` No longer exists, and the old startup script will not be passed off as a valid entry this round. Source code scanning does not contain version-controlled DLL/LIB/PDB/EXE/ONNX; the hash of the new NR file before and after copying is consistent and is still HashMismatch.

## To be verified

The only next step is RTX30 real card acceptance: confirm NR Create/Evaluate, input and output screens, time consumption and video memory, continuous playback, and switch back to other running versions. RTX30/RTX40 real machine, new version PS5/capture real card, long-term stress or driver frame generation superposition test has not been performed. No claims are made that all 30 Series models are available, that performance is adequate, or that image quality is equivalent to official DLSS.
