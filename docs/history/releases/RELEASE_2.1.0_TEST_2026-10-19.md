# 2.1.0 Integration and test package verification (2026-10-19, Claude)

User: "All previous fixes, including those on the Codex, are merged into Main, and then the 2.1.0 test package is packaged. I do pre-release testing, and I also review the Codex here.
Is there any problem with some fixes over there. "Integration branch `claude/release-2.1.0-20261019`, the merging content and construction method can be found in [BUILD_2.1.0_TEST.md](BUILD_2.1.0_TEST.md). 
There are no GitHub Releases pushed, published, or uploaded.

## merge

four times `--no-ff` Merge, all code files are automatically merged, and conflicts are only in the recorded class files:`AGENTS.md`, `docs/WORKLOG.md`(Add new entries on both sides, keep both sides) and
`i18n/catalog.json`(Add new strings on both sides, merge by entry and use `scripts/i18n/extract.py` Rebuilt from the merged source code, 2607 items, Traditional Chinese/English/Japanese 0 missing).
An omission was found during the merge and has been filled in: #48 Changed the connection timeout prompt from 15 seconds to 40 seconds, but there are only translations of old sentences in the directory, and the English/Japanese interface will display Chinese; new
"Connection to server timed out (not completed within 40 seconds)" in three languages. AMD NR graph test rewritten literally in CMake `EnhanceGraph.cpp` A line of, the beauty branch has also changed
The file has been checked and the line still uniquely matches. Version number 2.1.0 (test package shows 2.1.0-test).

## Review Codex fixes

Read-only review, no changes to Codex code.

- **Full screen input (`codex/fullscreen-input-20261018`)**: The ownership of single/double-click on the screen is changed to be determined when pressed (whether it is in the screen or on the floating layer), the full-screen button
  It will no longer be regarded as a screen click; double-clicking to exit full screen will no longer re-judge the geometry when releasing. The pointer of the native video window shares a hidden condition with QML, only when Veyra is the front window,
  When the pointer is in the video area and not at the floating layer hollow point `SetCursor(nullptr)`, it is called only when the status changes, there is no polling, and the pointers of other programs are not moved. No issues found.
- **AMD NR 0.44 (`codex/amd-nr-044-20261018`)**: Each layer of Small/original model is undertaken by two independently compiled modules to avoid upstream module-level states from affecting each other;
  Old 0.39 modules (lack of new exports) and incomplete Small resources will be explicitly rejected and will not be silently returned; model switches are rebuilt according to topology changes, and closed layer changes are not rebuilt.
  Two points need to be noted: first, after AMD users upgrade, each layer will switch to the Small model by default (originally the original model was fixed). The screen may be different from 2.0.9, and the release notes should state this; second,
  The AMD package must carry two new modules and 0.44 resources at the same time, otherwise NR will report an error and is unavailable - this package is put in and audited according to the Codex release recipe. This machine does not have an AMD graphics card,
  HIP inference, image quality and performance are not verified (the Codex report also states this truthfully).
- **PR63 / PR64 AVerMedia audio (already in main)**: The manufacturer audio map is only available when the device path is `vid_07ca` Or the name contains AVerMedia / Live Gamer and the audio is not
  Enabled for "PCM only"; for other capture cards `vid_` The path is directly excluded and the original DirectShow process is followed, so there is no behavior change for non-AVerMedia devices. Vendor calls have SEH protection,
  Independent threads and watchdogs will wait for the callback thread to end when stopped. Bitstream decoding discards the old format samples in this callback when the channel layout changes midway to avoid mixing (an expected short interruption).
  There is no real AVerMedia card, only the fake manufacturer's module is used for verification.

## Build and return

- Build: 43 targets (application and all related tests) passed in 153 seconds,`logs/claude-release-2.1.0-20261019/build-20261019-114759`. 
- return:`tmp/claude-release-2.1.0-20261019/tools/release_sweep.py`, each group of independent processes (≤300 seconds), 58 groups in total,
  log `logs/claude-release-2.1.0-20261019/sweep-20261019-115046`: 

| scope | result |
|---|---|
| Beauty / Anti-aliasing / E0 (all use cases of the original beauty branch final inspection) | Effect chain, preset library, NR model settings, four languages, pipeline contract, color correction GPU and life cycle, video HDR, NR time domain, Qt Quick 88 items, anti-aliasing/beautification export, color slot regression and AA baseline bit-by-bit consistency, anti-aliasing GPU, face recognition 62 face comparison, beautification GPU all use cases, beautification and anti-aliasing real program interface: all passed |
| AMD NR 0.44 (Codex check) | capture format selection, interface contract, setup transaction, QML data migration, real 0.44 runtime metadata 10 items, fake runtime ABI contract, AMD shared graph, NVIDIA NR runtime switching (GTA 4K): all passed |
| PR63/PR64 (Codex check) | Carrier, bitstream, fake SDK three, fake manufacturer components and missing export, switch, IEC61937, capture audio including 5.1, color, format discovery, capabilities, waveform: all passed |
| #48 | `veyra_network_buffer_tests selftest` Pass |
| Sponsored page | Real program 6 groups (four languages, 150%, software interface) real clicks all passed |

`image-dimension` The only failure was the case of NR chunking: the test program could not be found in a path containing Chinese characters. `ngx-local.json`, and the final inspection of the beauty branch before the merger
 (`logs/claude-beauty-20261017/final-sweep-20261019-013815`) The same location, the same error, all the previous block use cases passed, it is a test environment problem.
`qml-data` The first round of testing with AMD metadata exited because the regression script pre-created a temporary directory that they requested did not exist. After correcting the script, the script was rerun and passed.
 (`sweep-20261019-115705`). 

## No verification

- AMD / Intel graphics card (AMD NR 0.44 actual inference), RTX 20/30/40, real capture card screen and AVerMedia real card, long playback and video memory.
- Beauty has only been tested on native footage; users have not seen the face grid version with real footage.

## Packaging and cold start

Local main has fast forwarded to `f3ab441`(not pushed). Package with this submission and output `E:/项目/Veyra/test-packages/claude-release-2.1.0-20261019`: 

| document | size | SHA256 first 16 digits |
|---|---|---|
| `Veyra-2.1.0-test-NVIDIA-win64-portable.zip` | 679,281,636 | `945334619e9c3718` |
| `Veyra-2.1.0-test-AMD-win64-portable.zip` | 465,924,476 | `bab4684712270aec` |
| `Veyra-2.1.0-test-source.zip`(2186 source code files) | 72,521,685 | `d7826411d3bb3c40` |

Also attached are the original dependency sources, subtitle FFmpeg sources, deinterlacing module sources and AMD lmxxf 0.44 corresponding source codes. The complete SHA is in each `.sha256` and `DELIVERY.json`. 
All packaging audits passed: the two packages were checked against the 2.0.9-test base package file by file, and only applications, QML, shaders and documents were replaced; PE version 2.1.0.0; all DLL/EXE imports
Can be parsed in the package or on the system; beauty models are checked by hash; NVIDIA SF 310.9.16 slot unchanged; AMD `runtime/amd-nr` For 0.44 Small/original model two modules
(Line 654). Cold start: The two ZIPs were re-decompressed respectively, and the GPU interface and software interface each played the GTA 4K clip for 14 seconds. The actual presentation was 398–404 frames without errors.
`cold-start.json` All passed (only verifying startup and playback, not performance testing; AMD package runs on native NVIDIA graphics card, AMD NR is not performed).
