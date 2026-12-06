# Upgrade to 2.1.4 (customized version + author version double switching)

2026-11-10. The author releases 2.1.4, packaged in `D:\Download\DLSS5\Veyra-2.1.4-NVIDIA-win64-portable`. 

## result

- Custom branch:`test/merge-214` (`4bc50a2d`),exist `test/merge-213` Based on merge `v2.1.4` (`560cf8ea`). 
- Deployment directory:`D:\Program\Veyra-2.1.4-NVIDIA-win64-portable`. 
- Custom exe:`700fc56004d356cebc01ff616bf45bcf66a03adde5936c3252699487c74b4726`(Ninja build).
- Author exe:`f3201556663aca24880e172d0155207e951f4a212f59c449c495a84a8a9a750f`(Consistent with author package).
- Actual test of double switching: author version ↔ customized version are all started successfully, and currently stop at the customized version.
- Startup verification: exit code 0, no QML errors in logs, PE 2.1.4.

## Upstream 2.1.4 update (2.1.3..v2.1.4, 28 commits, 107 files)

capture card audio switching (optional VB-CABLE virtual speaker), dual super resolution mashup (DLSS SR / FSR 3.1 / RTX video super resolution, two independent contexts), NVIDIA DLAA, HDR wide color gamut recovery (DLAA/DLSS SR/FSR shared), NR inference multiplexing (auto / 1/2 / 1/3 / 1/4, optical flow alignment), frame rate card submission FPS and 1% low, color temperature cold end smoothing, volume memory, recording shortcut key filtering and long press, RTX video super resolution selection by QML content isolation cache, AMD lmxxf NR sub-process HIP pre-check.

## Merges and conflicts

6 conflicting files:

| document | deal with |
|---|---|
| `i18n/catalog.json` | script press `(zh, ctx)` Merge (v2.1.4 priority, local supplement), extract.py reconstruction: 3025 items, 0 placeholder issues, 190 missing translations (Bilibili copywriting and new items, fallback to display the original text) |
| `include/veyra/ui/QmlPlayerBridge.h` | New annotations upstream + local 5 Q_PROPERTY (auto frame generation multiples, DV following/P7 compositing/averaging) |
| `src/engine/PresetLibrary.cpp` | Version numbers are reassigned, see below |
| `tests/unit/PresetLibraryTests.cpp` | Take the upstream one `ScratchDirectory`(separate temporary directory for each run) |
| `AGENTS.md` / `docs/CURRENT_STATUS.md` | Keep both sides (upstream 2.1.4 segment first, local record last) |

### Default library and session version number (rearranged again)

Upstream 2.1.4 has taken over **library v19/v20** (DLSS/FSR second super resolution, DLAA) and **session v14/v15**, and the local "automatic frame generation multiplier" has given way from 19/14:

- Library:`autoFg ? 21 : dlaa ? 20 : anySr ? 19 : videoAi ? 18 : …`
- Session:`autoFg ? 16 : dlaa ? 15 : anySr ? 14 : videoAi ? 13 : …`
- Decoding upper limit:`version > 16`
- Inline mapping:`version>=16?21 : >=15?20 : >=14?19 : >=13?18 : >=12?17 : >=10?16 : >=9?14 : >=8?13 : 11`
- Extension: library v21 written with session v16 `.auto-fg`;load in `.dlaa`, `.dual-sr-any` Detect later `.auto-fg`(highest priority).

By the way, a gap in the upstream mapping has been corrected: upstream `version>=15?20:version>=13?18:…` There is no "Session 14 → Library 19", please add it here.

Impact: Local v19 archives of 2.1.3 are parsed as 19 (the autoFg field is written since v16), and are raised to 21/ `.auto-fg`;Old files are not overwritten.

## Build

`D:\Program\Veyra\build`(Ninja, increment),`cmake --build ... --target veyra_qml_ui -j 8`, 27 targets, no warnings (`/W4 /WX`). 

After the merger, there were two brace mismatches (`PresetLibrary.cpp` library/session save ending,`QmlPlayerBridge.h` Residual conflict mark), corrected and compiled - recorded here for reference in the next merge: Conflict block replacement must be connected `<<<<<<<` tags are replaced together.

## Deployment and verification

- The deployment structure is the same as 2.1.3:`.orig`(author)/ `.custom`(custom made),`qml.orig` / `qml.custom`,two `.cmd`, `Version switching instructions.txt`. 
- Shader differences 2:`PresentBlit_ps.dxil`, `YuvToLinearRgb.dxil`(each has `.orig` / `.custom`). 
- Double Switch: Author's Edition `f3201556…`, customized version `700fc560…`, the scripts all have rc=0 and start successfully.
- Data directory:`user-data-2.0.0-p5` / `user-data-2.0.0-author`, migrating from 2.1.3 simply copies the old directory.

## Not verified

- New features in upstream 2.1.4 (VB-CABLE capture audio, DLAA, NR inference multiplexing, mixed dual super resolution, 1% low) have not been tested;
- Real capture card, AMD real card has not been verified;
- Local customization functions (Bilibili, DV P5/P7, subtitles, buffer gating, automatic frame generation multiples) only have startup checks and have not been returned item by item.

## other

- PR #80 has not been updated with this upgrade (users require PR to only put code; if you need to refresh, please `test/merge-214` Push after removing documents).
- The old 2.1.3 deployment directory remains.

## Fixed after upgrade (2026-11-10)

Logs appear repeatedly after merging `[ERROR] [ui-session] Mode session encoding verification failed and not saved`. The root cause is not the incompatibility of old sessions, but the bug left by the rearrangement of version numbers:`PresetLibrary::parse()` of `allowedVersion` The upper limit is still 20 from the upstream, and the local library version is 21 (automatic frame generation multiple).`encode()` write 21.`decode()` refuse, so every time `ChainSessionStore::save()` All failed. After raising the upper limit to 21, the session file can be reconstructed normally and the log no longer reports errors.

At the same time, the old sessions migrated from 2.1.3 were cleared (`chain-session.v1` / `.hdr-output`), settings, playlists, and subtitle caches are retained; a new session is rebuilt by the program.
