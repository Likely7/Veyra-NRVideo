# Veyra 2.1.1 local delivery acceptance (2026-10-26)

Two complete NVIDIA/AMD Release configuration portable ZIPs have been completed. The versions/PE are both 2.1.1/2.1.1.0. They are not main, not pushed, and not publicly released. The menu retains the 2.0.7 pop-up animation, only the first layout is advanced; the repair of AMD native HDR and SDR proxy NR restoration is introduced. The product logic will not be modified in this round.

## actual execution

- python -X utf8 -B scripts/acceptance/build-recording-handoff.py --task codex-build-2.1.1-resume-20261026 --root current E disk tree --build-dir E:/项目/Veyra/build/claude-screen-recording-20261022 --reconfigure --label 2.1.1 --jobs 2. The application and 11 targeted targets passed in 26.1 seconds; the complete targets/hash are in the logs of the same task/build-20261026-224756/receipt.json.
- python -X utf8 -B E:/项目/Veyra/tmp/codex-build-2.1.1-resume-20261026/run-checks.py: 12 groups all exit0, QML117 passed/0 failed/1 skipped, 2674 translations/0 missing translation and placeholder issues. Including effects chain, asynchronous display query, UI, Repair, rendering, preview, configuration and preset regression.
- python -X utf8 -B scripts/acceptance/package-2.1.1.py stage|seal|cold --task codex-build-2.1.1-resume-20261026, the three stages were successful in sequence. Controlled 2.1.0 donor is verified file by file, NVIDIA50/AMD654 runtime lines are maintained, the signature/version is the same, the PE version/dependency closure/model boundary is passed; the actual newly compiled HDR AMD two shaders are included in the package. The ZIP full file SHA and CRC were successful, and 2292 files of the application source code were reviewed; the unchanged dependency source code is provided with the directory.
- From ZIP decompression, isolated PATH/private configuration, NVIDIA D3D12/software interface actually rendered 284/290 frames, AMD package D3D12/software interface 289/289 frames respectively, four exit0/no QML run errors. The AMD package only checks basic playback and packaging dependencies on the local NVIDIA graphics card, not HIP inference acceptance.

## evidence and boundaries

The current main EXE SHA is completely consistent with the menu/HDR acceptance, de07548373b8bd308d9af8865b06bb9551aa507761225ea35e574142b356db6a; the image source code is also the same as the VMenu hash. Following the clear boundaries of the original real NVIDIA HDR+NR/AMD fake provider map test, we will not repeat the claim that a new real card capture has been made; RX9000 HIP native HDR is still waiting for the real card. The reason for the T911/3080's outage after enhancement has not been determined and has not been repaired; 4K approximately 53fps has not been repaired, the original CV710/3090 still needs to be retested, and the long-term video memory/real VRR has not yet been expanded for acceptance. There is no first stoppage of new instrumentation.

The 603 old refs and 100 other working tree HEADs remain unchanged, and main is still 68def10. The corresponding source code snapshot is 89116ba, and the product build receipt is 2c0c82f. There is no difference between the two product codes. This report is a post-package acceptance record and does not include the verified ZIP/source code snapshot.

Automatic approval rejects the operation of "prepare to clean up the old stage and accept the decompression copy script", and only gives blocked by policy; there is no actual script generation/deletion, and retry is not bypassed. The decompressed copies of the old stage, new stage and verify are retained and recorded in cleanup-blocked.json. The original cleaning and interception status of this machine's original build remains unchanged.

Delivery directory: E:\项目\Veyra\test-packages\codex-build-2.1.1-resume-20261026

Final evidence: E:\项目\Veyra\reports\codex-build-2.1.1-resume-20261026\FINAL.json

NVIDIA: Veyra-2.1.1-NVIDIA-win64-portable.zip, 679560249 bytes, SHA256 e3d78f91b4c2669108f2c22c1d491d17f3bfdc73b2dbda8f9eba823d5f32b451

AMD: Veyra-2.1.1-AMD-win64-portable.zip, 466204342 bytes, SHA256 5153e97be26c03062b8596462fbede41b700f354799df02875bad3bf5d895f15

