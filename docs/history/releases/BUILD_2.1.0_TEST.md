# 2.1.0 Local test build

2026-10-19 Users requested that all previous fixes (including Codex ones) be merged into main and the 2.1.0 test package be created for testing before release. Integrate branch
`claude/release-2.1.0-20261019`(working tree `E:/项目/Veyra/worktrees/release-2.1.0-20261019`), from main `1dc8c18`
(After PR64) merge in sequence:

| source | content |
|---|---|
| `codex/fullscreen-input-20261018`(Including `codex/amd-nr-044-20261018`) | Professional mode full-screen click pauses by mistake, minimalist full-screen pointer is hidden; AMD NR lmxxf 0.44 (Small / original model) |
| `claude/network-buffer-48-20261017` | #48 Network playback buffering: HLS optimal bit rate, live reconnection, interlaced damage tolerance |
| `claude/beauty-20261017`(Including `claude/aa-53-20261017`, `claude/effects-infra-20261017`) | E0 effects extension, #53 anti-aliasing, beautification (face recognition, tracking, 468-point face mesh) |
| `claude/sponsor-20261019` | Home page title "Veyra NR Video", set "Sponsored Author" page |

No merge:`codex/beauty-node-plan-20261016`(There are only program documents, which have been replaced by beauty implementation),`claude/rtss-compat-20261003`(Two copies 10-03
Planning documents, RTSS compatibility itself has already been in main),`codex/beta-latency-ab-20260918`, `codex/smooth-motion-experiment`, 
`codex/github-source-archive`(old experiments or old archives). Archive before merge: Tags `checkpoint/pre-release-2.1.0-20261019` (main 1dc8c18), 
`E:/项目/Veyra/archives/claude-release-2.1.0-20261019/{source-before.bundle,start.json}`. 

## Build

Windows x64, MSVC 14.44, CMake/Ninja, Qt 6.8.3, the option follows the last verified build of main
 (`logs/pr64-avermedia-20261019/build-20261019-094942/receipt.json`), only point the path to this working tree, and set
`VEYRA_DISPLAY_VERSION=2.1.0-test`. Project version 2.1.0 (`CMakeLists.txt`). Order:
`python E:/项目/Veyra/tmp/claude-release-2.1.0-20261019/tools/build.py [--check-clean] <targets>`, the receipt is at
`E:/项目/Veyra/logs/claude-release-2.1.0-20261019/build-*/receipt.json`. 

FFmpeg is the same as 2.0.9: PS5 slices256, dav1d, zlib subtitle patch, deinterlacing using independent LGPL avfilter-12 module
 (`deps/ffmpeg-filter-issues41-45-20261016`). 

## Package contents

Based on the two packages of 2.0.9-test that have been delivered (`test-packages/nr-sf-310916-20261017`), the runtime library bytes remain unchanged, and then put in:

- Built this time `veyra_qml_ui.exe`, all QML (including SVG / PNG for sponsored pages), shaders and documentation.
- Beauty model:`runtime/models/face_detection_yunet_2023mar.onnx` (OpenCV Zoo YuNet 47534e27, MIT, SHA256
  `8f2383e4…2fa4`)and `runtime/models/face_landmark.tflite` (MediaPipe v0.8.9, Apache-2.0, SHA256 `c603fa61…26d1`), 
  license in `licenses/`. Package inspection was originally prohibited `.onnx`, `scripts/package-qml-release.py` Only these two paths are released based on content hash.
- NVIDIA package: NR is still SF 310.9.16 (`nr-ampere`) vs. NVIDIA Original 310.8.0.0 (`nr-original`). 
- AMD package:`runtime/amd-nr` Changed from lmxxf 0.39 to Codex audited 0.44 runtime library (`deps/amd-nr-044-20261018/runtime`, 
  Small `LmxxfNrRuntime.dll` with original model `LmxxfNrRuntime-Original.dll`,according to `scripts/package-vendor-release.py` layout and rows).
  Corresponding source code `archives/amd-nr-044-20261018/lmxxf-044-corresponding-source.zip` Put it in the upper level with the package.

Pack:`python E:/项目/Veyra/tmp/claude-release-2.1.0-20261019/tools/package210.py stage|seal|cold`, that is, audited
`scripts/acceptance/test-2.0.7-package.py` Add 2.1.0 adaptation (same as 2.0.9). output
`E:/项目/Veyra/test-packages/claude-release-2.1.0-20261019`, each package `package-manifest.json`, 
`release-runtime-manifest.json` with same level `DELIVERY.json` Bind source code, EXE and ZIP. Runtime manifests are auditable and user-replaceable DLLs are not locked.
Portable operation requires complete decompression and cannot just replace the EXE.
