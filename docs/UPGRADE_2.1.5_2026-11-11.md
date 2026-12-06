# Upgrade to 2.1.5 (customized version + author version double switching)

2026-11-11. The author releases 2.1.5, packaged in `D:\Download\DLSS5\Veyra-2.1.5-NVIDIA-win64-portable`. 

## result

- Custom branch:`test/merge-215` (`eee01fbe`),exist `test/merge-214` Based on merge `v2.1.5` (`dc6f6e1e`). 
- Deployment directory:`D:\Program\Veyra-2.1.5-NVIDIA-win64-portable`. 
- Custom exe:`1f5b20167929da0003069072bae14820ffa4a44d3b5bfa25da4bfdb1bf529895`(Ninja build).
- Author exe:`87d6b491bd3fdb793c6e3feb2a8ae0b2c9edeb3be0f392b32be4661a510509bd`(Same as author package manifest).
- Actual test of double switching: author version ↔ customized version are all started successfully, and currently stop at the customized version.
- `scripts/verify-build.ps1` Passed all: build, three unit tests (567/462/334), deployment consistency, 0 runtime ERRORs.

## Upstream 2.1.5 update (2.1.4..v2.1.5, 7 commits, 16 files)

- **Rhythm of frame generation after deduplication**: The frame generation in the picture is arranged according to the content timeline after deduplication. When reducing 40 FPS content/60 Hz capture, adjacent frames are fast and slow.
- **Abnormal capture timestamp correction**: When the driver timestamp continues to deviate from the stable callback rhythm, it is advanced according to the actual capture rhythm; the normal 59.94/60 Hz timestamp is used as usual, and the audio synchronization still reads the original time of the driver.
- The rest are release records (version number, update instructions, WeChat group QR code).

## Merges and conflicts

2 conflicts:

| document | deal with |
|---|---|
| `docs/CURRENT_STATUS.md` | Keep both sides (upstream segment first, local record last) |
| `src/engine/EngineController.cpp` | `liveLoop` lambda capture list: using upstream version 2.1.5 (`smoothAnchor` → `smoothTransportAnchor` Rename, add `captureClockCorrected`, `driverPts100ns`), and fill in the locally customized `seekDemuxDone` |

`seekDemuxDone` It is a capture variable brought by the local seek repair. It is not available in the upstream 2.1.3/2.1.4/2.1.5 and is easily lost during merging.

## Deployment and verification

- The deployment structure is the same as before:`.orig`(author)/ `.custom`(custom made),`qml.orig` / `qml.custom`,two `.cmd`, `Version switching instructions.txt`. 
- The shader difference is still 2 (`PresentBlit_ps.dxil`, `YuvToLinearRgb.dxil`). 
- User data migrated from 2.1.4:`user-data-2.0.0-p5`(8 files) with `user-data-2.0.0-author`(3 files); default library/session version numbers unchanged (bank 21/session 16), 2.1.4 archives available out of the box.
- Bilibili login status is now `%LOCALAPPDATA%\Veyra`, not affected.

## Not verified

- The capture preview changes in 2.1.5 are only reflected on the capture card (40 FPS content / 60 Hz capture / VFG 3× P99 and 1% low). This machine does not have a capture card and has not been tested;
- Local customization functions (Bilibili, DV, subtitles, buffer gating, automatic frame generation multiples) only have startup checks and have not been returned item by item.

## other

- `scripts/verify-build.ps1` The default deployment directory has been updated to 2.1.5.
- 2.1.4 The deployment directory is retained and can be rolled back.
- PR #80 has not been updated with this upgrade (the rule of only pushing code remains unchanged).
