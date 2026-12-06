# 2.1.3 Local integration and test build

User authorization merges Claude and Codex fixes into main and builds 2.1.3 tests; does not include push or GitHub release.

## Integrate

Baseline main f1f8298, archive checkpoint/pre-main-2.1.3-20261106; first integrated in codex/integrate-2.1.3-20261106.
- NR group mesh/list adjustment 259ef8f: change four axes + total amount, manual nine axes of the screen, share the original settings, and other parameters remain in place.
- Claude menu text jitter 05181bf: The software draws the opening spring and then stops after reaching the end point for the first time, without adding a new fade in or out, and without changing the GPU curve.
- Inheriting main, it already has full-screen seek, RTX30 VFG, NVENC cycle IDR, RX7000 identity/device selection, low-latency prompts, three types of RTX video super resolution and hybrid dual super resolution.
- Only WORKLOG append conflicts are resolved, records on both sides are retained; old dirty work trees are protected, Lecram, AverMedia diagnostics are not suspended, and budgets or RIFE are not restored.

## Build and Components

The project, display version and PE version are 2.1.3/2.1.3/2.1.3.0 respectively. Reuse build/claude-screen-recording-20261022, force reconfigure, concurrently 2, single time 880s, test each process no more than 300s.
The complete NVIDIA/AMD test package comes from the released 2.1.2 immutable ZIP controlled list; replaces this EXE/worker/shader/QML/i18n/document. NVIDIA has added the VideoSuperRes DLL and its 1.8.3 VSR from the same used Video Effects SDK source, and independently verified the list; AMD's private ZLUDA NVAPI must use the a7adb043... repair version, and the worker is built from the current source code. Does not include drivers, SDK, credentials, configuration, test media, PDB or test EXE.
Keep patched FFmpeg, license and corresponding source code. Record the actual component SHA and generate the package/application source code/network source code list; the test package is not authorized for public redistribution.

## Verification and delivery

QtQuick software complete suite, menu software/GPU multi-DPI, NR network-controlled GPU, settings/contract/i18n, and new runtime library short test are executed on the new package; ZIP item-by-item SHA/CRC, minimum PATH independent configuration decompression cold start and local playback. RTX5070 does not replace RTX30, RX7000/9000 real cards or physical display delayed acceptance.
Output test-packages/codex-build-2.1.3-20261106; log logs/codex-build-2.1.3-20261106; report reports/codex-build-2.1.3-20261106. The temporary and verification directories have the same task name.
This document is a plan. The actual pass, failure correction, and final source code/package identity shall be subject to the final records of FINAL.json and WORKLOG.

## 2026-11-06 Verification performed

Product source code snapshot 4fde59a, build log logs/codex-build-2.1.3-20261106/build-20261106-041552, 23 target 105.6 seconds. Main already contains Claude menu 05181bf and NR259ef8f; the branches that have not yet been merged have only two paused Lecram and AverMedia diagnostic files, which are not repaired as missing.

Software QtQuick172/0/0, menu software 150/200% 6/0 each, GPU100/150% 5/0/1 each (software-specific line skipped), NR network control GPU13/0, group 11/0; settings/presets/capabilities/interface contract/i18n, HIP device selection/worker diagnosis/cross-process GPU protocol and VFG module compatibility check passed. The nine items of the real main program NR are read back parameter by parameter, the two sets of views are switched independently, automatic and manual retention, 23 screenshots and restart recovery are all passed, without engine/QML errors; this round of NR interface fixture effect is turned off, and does not pretend to be NR inference acceptance. Screenshot viewed.

Seven groups of SR production exports each have 60 frames (four dual combinations of standard/high bit rate/streaming media and NGX/VFX), and 420 frames are aligned without misalignment; the two encodings have 270 frames each, the IDR is 0/120/240, and the original MP4 stss is 1/121/241. Report GPU-COMMANDS/SR-ALIGNMENT/NVENC-KEYFRAMES to record original commands and logs. There is no verification of 30 series, RX7000/9000 real cards or HDR new super resolution image quality.

Additional DLSS2X life cycle short test: the first independent CUDA cache first frame did not reach the 15-second threshold, and then the initialization continued, and the 8-second measurement was mixed into the startup phase, and the media speed was 0.644; the same cache hot retest was completed in 14.3 seconds, the media speed was 0.99211, and pause/seek/switch/zoom/exit passed. Preserving first failure and not reporting hot passes as cold start waits has been fixed. This is a short functional test, not a physical latency or sustained throughput commitment.

First round of packaging/fixture failure and correction: Windows PowerShell inherits PSModulePath, causing the signature module to be unloadable, and only sub-process variables are cleared according to the original rules; the new script mistakenly excludes the entire qml directory, and now only updates qml/Veyra and strictly retains the Qt module; settings/protocol testing should create the output directory by itself, and pacing requires complete parameters, which has been corrected. The first round of logs and CHECKS-FIRST are retained, and the product or acceptance assertions are not relaxed.

All commands, identities, and stage results this time can be found in reports/codex-build-2.1.3-20261106. After the package is sealed, ZIP item-by-item SHA/CRC, independent decompression, minimum PATH cold start and protection review are performed; the final package/source code SHA and actual cold start results are subject to FINAL.json/DELIVERY.json.

## 2.1.3 Packet packaging and cold start completed

Source code archive snapshot b19846a, product build snapshot 4fde59a; the two product files are completely consistent, and only the acceptance document will be supplemented for subsequent submissions. NVIDIA ZIP 725403989 bytes, AMD ZIP 716398805 bytes, PE2.1.3.0 in the package; item-by-item SHA/CRC, original Qt module/default running component identity verification passed. The application source code is 73705776 bytes, the RX7000 network source code is 29191 bytes, and the proprietary runtime library/SDK/model does not enter the source code Git. The full summary is in test-packages/codex-build-2.1.3-20261106/DELIVERY.json.

Re-decompress from two ZIPs, minimum PATH, independent data/TEMP/CUDA cache, preheat/resume are turned off, local 1080p30 playback is 8 seconds: NVIDIA12.5s exits 0/submits 209 real frames, AMD12.61s exits 0/submits 207 real frames, both engine/QML errors are empty. The running machines are all RTX5070, and the default effect is turned off; it does not equal AMD NR or real card acceptance. After verifying the decompressed copies, the recycling command was automatically approved and rejected (only blocked by policy was returned), and the two copies were still in place at verify/codex-build-2.1.3-20261106; no deletion was performed. The final package, source code, current build and test evidence are retained.

The original change summaries of 16 other working trees all match. Claude's four new menu files are only submitted, and the original bytes are retained; the only two pause branches of Lecram left in main and the AverMedia diagnostic file are not in the ancestor chain. The original release ZIP/real user configuration/shared test directory has not been replaced. Not pushed or published to GitHub. The new launcher is in the delivery directory and is set independently using tests/codex-build-2.1.3-20261106/interactive-NVIDIA or interactive-AMD. The original user settings are still in place.
