# 2026-10-10 Verified fix for local merge

The user explicitly authorizes "merging into main" after the test package is delivered. This round only merges/records locally, does not push, publish, change versions, repackage or shut down, does not delete old branches/working trees, and does not dispatch sub-Agents.

- Before main merge:`0e7018adab9b211d76dd05da40cfbaeb9d77cf2c`, working tree `E:/项目/Veyra/worktrees/main-merge-20261002`,clean.
- Actual measurement source:`codex/sr-visual-quality-20261010`, `48d8f3464d64ef5e7ee672bbca3526d1bccfca7e`, clean; main is its ancestor, with 11 commits/108 files to be merged.
- implement:`git merge --no-ff codex/sr-visual-quality-20261010 -m "Merge tested 2.0.6 subtitle, playlist, capture and settings fixes"`. 
- Function merge:`ff80a49ad199334cafb79de79a8ee1b1f66c8aee`, no conflict, the two parents are the above main/tip.`git diff --exit-code codex/sr-visual-quality-20261010 HEAD`Pass, the entire Git tree is the same.
- Only this file, AGENTS, CURRENT_STATUS, and WORKLOG will be updated in the future, and the product code/QML/shader/CMake/test/translation will not be changed; in the end, main, checkpoint, and bundle will be `E:/项目/Veyra/reports/merge-fixes-20261010/final.json` shall prevail.

Includes previously verified PGS/SUP and other subtitles and compressed Matroska support, playlist/folder import and PR31 capture audio output recovery, BMD native input and default off switch, setting swap chain retention/failure fallback, manual digital input focus, multi-language long word layout, turning off effect editing without triggering GPU reconstruction and anti-flicker settings saving. The existing HDR frame generation compatibility switch is turned off by default. SR partial/whole frame static verification, additional texture/pass, gear/exposure experiments are not combined; SR production implementation is consistent with c664a67 before this experiment, retaining earlier actual execution of gating/first frame repair.

## Practical acceptance of reuse

`E:/项目/Veyra/reports/sr-visual-quality-20261010/final.json`Actually passed=true, prepare.py rechecks the source commit, build/test/CMake receipt SHA, current build source file SHA and final portable package/source code ZIP SHA. The merge tree is exactly the same, and there are only documents in the follow-up, so there is no repeated GPU test or pretending to run it again.

- Full 16EXE build after withdrawal:`logs/sr-visual-quality-20261010/build-20261010-152739/receipt.json`;Last GUI only shows 153535 build of tags/windows resources, EXE SHA `870623fec3b265bf9f3ce0837449e90934ec47164d22eb8b484e33ee95dbfc4c`. 
- Native/no-SDK configuration and related objects:`build-20261010-153030/receipt.json`. 
- 13 sets of returns:`tests-20261010-152929/receipt.json`, SR/presenter/slider/menu/components/lifecycle/video/rollback/inactive/inactive-node/chain/contracts/hdr all passed.
- After encapsulation, there are two private configurations of GPU and software QML for GTA6 playback: each 463 real frames are submitted, exit0, and the SHA before and after the production package file is the same. This count is not a screen refresh or end-to-end latency measurement.
- test package `test-packages/fixes-20261010/Veyra-2.0.6-fixes-20261010-NVIDIA-win64-portable.zip`, 714,646,109 bytes, SHA `1350c723d56bd8aba13afbb09f959f591f1e6ce819f324e4b3fcb7dbc9103b9c`;The item-by-item SHA/CRC of file 1626 and the list of 48 running components are passed, and the original of the master package of file 1614 is maintained. The corresponding application source code/FFmpeg-dav1d-zlib source code and license are already in the same directory, and the current package remains unchanged.

Later builds from main must explicitly provide external `VEYRA_DECKLINK_SDK_DIR`; packaged for use `E:/项目/Veyra/deps/ffmpeg-subtitle-formats-20261009/installed`, keep zlib, PS5 slices256, dav1d and corresponding source code/license. Do not use native 5070 acceptance to replace AMD/BMD/feedback real card, full encoder/streaming or NV memory growth radical conclusion.

## Archive and protect

start `E:/项目/Veyra/reports/merge-fixes-20261010/prepare.py` Save immutable `archives/merge-fixes-20261010/start.json`, 46 existing working trees/495 dirty files item by item HEAD/status/SHA; only the main working tree is allowed to advance in this round. The old task start/guard/package/source code branch is maintained, and the old protection rules are not modified to allow merge.

pre-merge label `checkpoint/pre-merge-fixes-main-20261010`, source tag `checkpoint/merge-fixes-source-tip-20261010`;increment `source-before.bundle` It has been verified, including the former main and measured branches. Function merge and final main are called separately `checkpoint/merged-fixes-main-20261010` / `checkpoint/merge-fixes-main-final-20261010`, increment `source-after.bundle` Verify again. After checking the remaining 45 working trees, 495 dirty files, measured source code branches, product trees, package SHA, main clean and only four document differences, the results are in reports/final.json.
